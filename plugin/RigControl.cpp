// AmpsurdProcessor, part 2: undo / redo and A/B compare, MIDI footswitches / controllers, preset packs.
// Everything here runs on the message thread, except the MIDI queue written by processBlock().

#include "PluginProcessor.h"
#include "SafeFile.h"

#include <BinaryData.h>

#include <algorithm>

#include <cstring>

namespace
{
const juce::Identifier kSlots { "SLOTS" }, kPath { "path" }, kIrPath { "irPath" };

void setParamValue(juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float value)
{
    if (auto* p = apvts.getParameter(id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(value));
        p->endChangeGesture();
    }
}

juce::PropertiesFile::Options settingsOptions()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "AMPSURD";
    o.filenameSuffix = ".settings";
    o.osxLibrarySubFolder = "Application Support";
    return o;
}

constexpr int kMaxUndo = 50;
constexpr double kSettleMs = 400.0;
} // namespace

// =============================================================================================
// Undo / redo, A/B
// =============================================================================================
juce::uint64 AmpsurdProcessor::stateHash() const
{
    // FNV-1a over every parameter value and the capture / IR files: cheap enough for 30 Hz
    juce::uint64 h = 1469598103934665603ull;
    auto mix = [&h](const void* data, size_t n) {
        const auto* b = static_cast<const unsigned char*>(data);
        for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ull; }
    };
    for (auto* p : getParameters())
    {
        const float v = p->getValue();
        mix(&v, sizeof(v));
    }
    for (int s = 0; s < kNumSlots; ++s)
    {
        const auto a = getSlotStatus(s).path.toStdString(), b = getIrStatus(s).path.toStdString();
        mix(a.data(), a.size());
        mix("|", 1);
        mix(b.data(), b.size());
        mix("|", 1);
        for (int k = 0; k < kNumPedals; ++k)
        {
            const auto c = getPedalStatus(s, k).path.toStdString();
            mix(c.data(), c.size());
            mix("|", 1);
        }
    }
    return h;
}

void AmpsurdProcessor::trackUndo(double now)
{
    if (resetUndo.exchange(false))
    {
        undoStack.clear();
        redoStack.clear();
        auto dropSound = [](std::vector<char>& v) { v.erase(std::remove(v.begin(), v.end(), 'S'), v.end()); };
        dropSound(undoOrder);
        dropSound(redoOrder);
        committedState = {};
    }
    const auto h = stateHash();
    if (!committedState.isValid())
    {
        committedState = createStateTree();
        committedHash = pendingHash = h;
        return;
    }
    if (h == committedHash) { pendingHash = h; return; }
    if (h != pendingHash) { pendingHash = h; pendingSince = now; return; }
    if (now - pendingSince < kSettleMs || mixGestureSlot >= 0 || irPreview.load()) return; // still moving / only listening

    undoStack.push_back(committedState);
    undoOrder.push_back('S');
    if ((int) undoStack.size() > kMaxUndo)
    {
        undoStack.erase(undoStack.begin());
        const auto first = std::find(undoOrder.begin(), undoOrder.end(), 'S');
        if (first != undoOrder.end()) undoOrder.erase(first);
    }
    redoStack.clear();
    redoOrder.clear();
    if (player) player->clearRedo();
    committedState = createStateTree();
    committedHash = h;
}

void AmpsurdProcessor::applySnapshot(const juce::ValueTree& t)
{
    restoreState(t, getCurrentPresetFile());
    committedState = t.createCopy();
    committedHash = pendingHash = stateHash();
}

void AmpsurdProcessor::notePlayerStep()
{
    undoOrder.push_back('P');
    redoOrder.clear();
    redoStack.clear();
}

void AmpsurdProcessor::undo()
{
    // an EQ copy that was not pasted is the newest thing to take back (owner 2026-10-28)
    if (eqClip.source >= 0) { clearEqClipboard(); return; }
    while (!undoOrder.empty())
    {
        if (undoOrder.back() == 'S')
        {
            undoOrder.pop_back();
            if (undoStack.empty()) continue; // out of step: skip
            redoStack.push_back(createStateTree());
            const auto t = undoStack.back();
            undoStack.pop_back();
            applySnapshot(t);
            redoOrder.push_back('S');
            return;
        }
        if (player == nullptr || !player->canUndo()) { undoOrder.pop_back(); continue; }
        if (!player->undo()) return; // recording: not now
        undoOrder.pop_back();
        redoOrder.push_back('P');
        return;
    }
}

void AmpsurdProcessor::redo()
{
    while (!redoOrder.empty())
    {
        if (redoOrder.back() == 'S')
        {
            redoOrder.pop_back();
            if (redoStack.empty()) continue;
            undoStack.push_back(createStateTree());
            const auto t = redoStack.back();
            redoStack.pop_back();
            applySnapshot(t);
            undoOrder.push_back('S');
            return;
        }
        if (player == nullptr || !player->canRedo()) { redoOrder.pop_back(); continue; }
        if (!player->redo()) return;
        redoOrder.pop_back();
        undoOrder.push_back('P');
        return;
    }
}

void AmpsurdProcessor::selectAb(int which)
{
    which = juce::jlimit(0, 1, which);
    if (which == abCurrent) return;
    abStates[(size_t) abCurrent] = createStateTree();
    abCurrent = which;
    if (!abStates[(size_t) which].isValid()) // first visit: starts as a copy of the other rig
        abStates[(size_t) which] = abStates[(size_t) (1 - which)].createCopy();
    restoreState(abStates[(size_t) which], getCurrentPresetFile()); // becomes an undo step via trackUndo
}

void AmpsurdProcessor::copyAbToOther()
{
    abStates[(size_t) (1 - abCurrent)] = createStateTree();
}

// =============================================================================================
// EQ clipboard
// =============================================================================================
void AmpsurdProcessor::copyEq(int target)
{
    if (target < 0 || target >= kNumEqTargets) return;
    // normalised values: every EQ uses the same parameter ranges, so a paste is exact
    auto norm = [this](const juce::String& id) { auto* p = params.getParameter(id); return p != nullptr ? p->getValue() : 0.0f; };
    eqClip.eqOn = norm(slotParamId(target, "eqOn"));
    eqClip.bands = norm(slotParamId(target, "bands"));
    eqClip.out = norm(slotParamId(target, "eqOut"));
    for (int b = 0; b < kNumBands; ++b)
    {
        eqClip.freq[(size_t) b] = norm(bandParamId(target, b, "freq"));
        eqClip.gain[(size_t) b] = norm(bandParamId(target, b, "gain"));
        eqClip.q[(size_t) b] = norm(bandParamId(target, b, "q"));
    }
    eqClip.source = target;
    eqClip.pasted = 0;
    eqClip.copiedAt = juce::Time::getMillisecondCounterHiRes();
}

bool AmpsurdProcessor::pasteEq(int target)
{
    if (eqClip.source < 0 || target < 0 || target >= kNumEqTargets || target == eqClip.source) return false;
    // all values at once: the EQ glides to them (smoothed like any EQ move); trackUndo makes it one step
    auto set = [this](const juce::String& id, float v) {
        if (auto* p = params.getParameter(id)) { p->beginChangeGesture(); p->setValueNotifyingHost(v); p->endChangeGesture(); }
    };
    set(slotParamId(target, "bands"), eqClip.bands);
    set(slotParamId(target, "eqOut"), eqClip.out);
    for (int b = 0; b < kNumBands; ++b)
    {
        set(bandParamId(target, b, "freq"), eqClip.freq[(size_t) b]);
        set(bandParamId(target, b, "gain"), eqClip.gain[(size_t) b]);
        set(bandParamId(target, b, "q"), eqClip.q[(size_t) b]);
    }
    set(slotParamId(target, "eqOn"), eqClip.eqOn);
    clearEqClipboard(); // one paste per copy: every EQ shows COPY again (owner 2026-10-28)
    return true;
}

// =============================================================================================
// EQ presets
// =============================================================================================
juce::File AmpsurdProcessor::getEqPresetFolder()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("AMPSURD").getChildFile("EQ");
}

juce::Array<juce::File> AmpsurdProcessor::listEqPresets()
{
    auto files = getEqPresetFolder().findChildFiles(juce::File::findFiles, false, "*.ampsurdeq");
    std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b) {
        return a.getFileNameWithoutExtension().compareNatural(b.getFileNameWithoutExtension()) < 0;
    });
    return files;
}

namespace
{
// embedded factory EQ presets: BinaryData entries "*.ampsurdeq" (plugin/assets/eq)
std::unique_ptr<juce::XmlElement> factoryEq(const juce::String& name)
{
    for (int k = 0; k < BinaryData::namedResourceListSize; ++k)
    {
        const juce::String file(BinaryData::originalFilenames[k]);
        if (!file.endsWithIgnoreCase(".ampsurdeq") || file.upToLastOccurrenceOf(".", false, false) != name) continue;
        int size = 0;
        if (const char* data = BinaryData::getNamedResource(BinaryData::namedResourceList[k], size))
            return juce::parseXML(juce::String::fromUTF8(data, size));
    }
    return nullptr;
}
} // namespace

juce::StringArray AmpsurdProcessor::listFactoryEqPresets()
{
    juce::StringArray names;
    for (int k = 0; k < BinaryData::namedResourceListSize; ++k)
    {
        const juce::String file(BinaryData::originalFilenames[k]);
        if (file.endsWithIgnoreCase(".ampsurdeq")) names.add(file.upToLastOccurrenceOf(".", false, false));
    }
    names.sortNatural();
    return names;
}

bool AmpsurdProcessor::saveEqPreset(int target, const juce::File& file, juce::String* error) const
{
    if (target < 0 || target >= kNumEqTargets) return false;
    auto value = [this](const juce::String& id) {
        auto* p = params.getParameter(id);
        return p != nullptr ? p->convertFrom0to1(p->getValue()) : 0.0f;
    };
    juce::XmlElement xml("AMPSURD_EQ");
    xml.setAttribute("version", 1);
    xml.setAttribute("eqOn", value(slotParamId(target, "eqOn")) > 0.5f ? 1 : 0);
    xml.setAttribute("bands", juce::roundToInt(value(slotParamId(target, "bands"))));
    xml.setAttribute("volume", value(slotParamId(target, "eqOut"))); // VOLUME (older presets: 0 dB)
    for (int b = 0; b < kNumBands; ++b)
    {
        auto* e = xml.createNewChildElement("BAND");
        e->setAttribute("freq", value(bandParamId(target, b, "freq")));
        e->setAttribute("gain", value(bandParamId(target, b, "gain")));
        e->setAttribute("q", value(bandParamId(target, b, "q")));
    }
    ampsurd::files::createDirectoryLong(file.getParentDirectory());
    juce::String err;
    const bool ok = ampsurd::files::writeXmlSafely(file, xml, err, "the EQ preset");
    if (!ok && error != nullptr) *error = err;
    return ok;
}

bool AmpsurdProcessor::applyEqPreset(int target, const juce::XmlElement& xml)
{
    if (target < 0 || target >= kNumEqTargets || !xml.hasTagName("AMPSURD_EQ")) return false;
    // all values at once (one undo step, the EQ glides to them), as PASTE
    auto set = [this](const juce::String& id, double v) {
        if (auto* p = params.getParameter(id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1((float) v));
            p->endChangeGesture();
        }
    };
    set(slotParamId(target, "bands"), xml.getIntAttribute("bands", kNumBands));
    set(slotParamId(target, "eqOut"), xml.getDoubleAttribute("volume", 0.0));
    int b = 0;
    for (auto* e : xml.getChildWithTagNameIterator("BAND"))
    {
        if (b >= kNumBands) break;
        set(bandParamId(target, b, "freq"), e->getDoubleAttribute("freq", 1000.0));
        set(bandParamId(target, b, "gain"), e->getDoubleAttribute("gain", 0.0));
        set(bandParamId(target, b, "q"), e->getDoubleAttribute("q", 0.7));
        ++b;
    }
    set(slotParamId(target, "eqOn"), xml.getIntAttribute("eqOn", 1) != 0 ? 1.0 : 0.0);
    return b > 0;
}

bool AmpsurdProcessor::loadEqPreset(int target, const juce::File& file)
{
    const auto xml = juce::parseXML(file);
    return xml != nullptr && applyEqPreset(target, *xml);
}

bool AmpsurdProcessor::loadFactoryEqPreset(int target, const juce::String& name)
{
    const auto xml = factoryEq(name);
    return xml != nullptr && applyEqPreset(target, *xml);
}

// =============================================================================================
// AMPSURD tones (one amp: capture + pedals + IR + its EQs and levels)
// =============================================================================================
namespace
{
// the amp's own parameters, without what belongs to the rig (its share, place and alignment)
bool isToneParam(const juce::String& suffix)
{
    for (auto* rig : { "mix", "mute", "solo", "pan", "align", "time", "phase", "player2" })
        if (suffix == rig) return false;
    return true;
}
} // namespace

juce::File AmpsurdProcessor::getToneFolder()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("AMPSURD").getChildFile("Tones");
}

juce::Array<juce::File> AmpsurdProcessor::listTones()
{
    auto files = getToneFolder().findChildFiles(juce::File::findFiles, true, "*.ampsurdtone");
    std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b) {
        return a.getFileNameWithoutExtension().compareNatural(b.getFileNameWithoutExtension()) < 0;
    });
    return files;
}

juce::File AmpsurdProcessor::toneClipboardFile()
{
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("AMPSURD_copied_tone.ampsurdtone");
}

bool AmpsurdProcessor::hasCopiedTone() { return toneClipboardFile().existsAsFile(); }

juce::String AmpsurdProcessor::copiedToneName()
{
    const auto f = toneClipboardFile().getSiblingFile("AMPSURD_copied_tone.txt");
    return hasCopiedTone() && f.existsAsFile() ? f.loadFileAsString().trim() : juce::String();
}

bool AmpsurdProcessor::copyTone(int slot, juce::String& error) const
{
    if (!saveTone(slot, toneClipboardFile(), error)) return false;
    toneClipboardFile().getSiblingFile("AMPSURD_copied_tone.txt").replaceWithText(getSlotStatus(slot).fileName);
    return true;
}

bool AmpsurdProcessor::pasteTone(int slot, juce::String& error)
{
    if (!hasCopiedTone()) { error = "Nothing copied yet - right-click an amp and choose Copy tone."; return false; }
    return loadTone(slot, toneClipboardFile(), error);
}

bool AmpsurdProcessor::saveTone(int slot, const juce::File& file, juce::String& error) const
{
    const auto st = getSlotStatus(slot);
    if (st.state != SlotState::loaded && st.state != SlotState::loading) { error = "This slot has no capture."; return false; }
    juce::XmlElement xml("AMPSURD_TONE");
    xml.setAttribute("version", 1);
    xml.setAttribute("name", file.getFileNameWithoutExtension());
    xml.setAttribute("capture", st.path);
    xml.setAttribute("ir", getIrStatus(slot).path);
    for (int k = 0; k < kNumPedals; ++k) xml.setAttribute("pedal" + juce::String(k + 1), getPedalStatus(slot, k).path);
    // the amp's parameters (s1_eco, s1_b3_gain, s1_ir_eqOn, s1_ped1Level ...) without the slot number
    const juce::String prefix = "s" + juce::String(slot + 1) + "_";
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*>(p))
            if (rp->paramID.startsWith(prefix) && isToneParam(rp->paramID.substring(prefix.length())))
            {
                auto* e = xml.createNewChildElement("PARAM");
                e->setAttribute("id", rp->paramID.substring(prefix.length()));
                e->setAttribute("value", rp->convertFrom0to1(rp->getValue()));
            }
    ampsurd::files::createDirectoryLong(file.getParentDirectory());
    return ampsurd::files::writeXmlSafely(file, xml, error, "the tone");
}

bool AmpsurdProcessor::loadTone(int slot, const juce::File& file, juce::String& error)
{
    const auto xml = juce::parseXML(file);
    if (xml == nullptr || !xml->hasTagName("AMPSURD_TONE")) { error = "This is not an AMPSURD tone file."; return false; }
    const auto captureRef = xml->getStringAttribute("capture");
    const auto capture = resolveFileRef(captureRef, file);
    if (!capture.existsAsFile()) { error = "The capture of this tone was not found:\n" + captureRef; return false; }

    // pedals first: the loader thread then measures the amp with them
    for (int k = 0; k < kNumPedals; ++k)
    {
        const auto ref = xml->getStringAttribute("pedal" + juce::String(k + 1));
        const auto cur = getPedalStatus(slot, k);
        if (ref.isEmpty()) { if (cur.state != SlotState::empty) removePedal(slot, k); continue; }
        const auto f = resolveFileRef(ref, file);
        if (f.existsAsFile())
        {
            if (!((cur.state == SlotState::loaded || cur.state == SlotState::loading) && juce::File(cur.path) == f)) loadPedal(slot, k, f);
        }
        else
        {
            removePedal(slot, k);
            setPedalStatus(slot, k, { SlotState::missing, ref, fileNameOfRef(ref).upToLastOccurrenceOf(".", false, false), "Pedal file not found:\n" + ref });
        }
    }
    const auto cur = getSlotStatus(slot);
    if (!((cur.state == SlotState::loaded || cur.state == SlotState::loading) && juce::File(cur.path) == capture))
        loadCapture(slot, capture);

    // the amp's settings (after loadCapture, which sets ECO to the default for a new file; a changed ECO reloads)
    const juce::String prefix = "s" + juce::String(slot + 1) + "_";
    for (auto* e : xml->getChildWithTagNameIterator("PARAM"))
    {
        const auto id = e->getStringAttribute("id");
        if (id.isEmpty() || !isToneParam(id)) continue;
        if (auto* p = params.getParameter(prefix + id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1((float) e->getDoubleAttribute("value")));
            p->endChangeGesture();
        }
    }

    // cabinet IR: an AMPSURD IR, a file, or none
    const auto irRef = xml->getStringAttribute("ir");
    ampsurd::CabPoint cp;
    if (irRef.isEmpty()) { if (getIrStatus(slot).state != IrState::none) removeIr(slot); }
    else if (ampsurd::CabIrModel::fromRef(irRef.toStdString(), cp)) loadCabIr(slot, cp);
    else if (const auto f = resolveFileRef(irRef, file); f.existsAsFile()) loadIr(slot, f);
    else
    {
        removeIr(slot);
        setIrStatus(slot, { IrState::missing, irRef, fileNameOfRef(irRef).upToLastOccurrenceOf(".", false, false), "IR file not found:\n" + irRef });
    }
    return true;
}

// =============================================================================================
// Moving amps between slots
// =============================================================================================
void AmpsurdProcessor::swapSlots(int a, int b)
{
    if (a == b || a < 0 || b < 0 || a >= kNumSlots || b >= kNumSlots) return;
    auto t = createStateTree();
    const juce::String pa = "s" + juce::String(a + 1) + "_", pb = "s" + juce::String(b + 1) + "_";
    for (auto child : t)
    {
        if (!child.hasType("PARAM")) continue;
        const auto id = child.getProperty("id").toString();
        if (id.startsWith(pa)) child.setProperty("id", pb + id.substring(pa.length()), nullptr);
        else if (id.startsWith(pb)) child.setProperty("id", pa + id.substring(pb.length()), nullptr);
        else if (id.startsWith("frankAmp")) // Frankenstein sections keep their amp
        {
            const int v = juce::roundToInt((double) child.getProperty("value"));
            if (v == a) child.setProperty("value", b, nullptr);
            else if (v == b) child.setProperty("value", a, nullptr);
        }
    }
    if (auto slots = t.getChildWithName(kSlots); slots.isValid())
        for (auto slot : slots)
        {
            const int idx = (int) slot.getProperty("index");
            if (idx == a + 1) slot.setProperty("index", b + 1, nullptr);
            else if (idx == b + 1) slot.setProperty("index", a + 1, nullptr);
        }
    restoreState(t, getCurrentPresetFile()); // one undo step, like any other change
}

// =============================================================================================
// MIDI
// =============================================================================================
const std::vector<AmpsurdProcessor::MidiAction>& AmpsurdProcessor::midiActions()
{
    static const std::vector<MidiAction> actions = [] {
        std::vector<MidiAction> a {
            { "presetNext", "Next preset" }, { "presetPrev", "Previous preset" }, { "abSwitch", "A / B" },
            { "bypass", "Bypass" }, { "gateOn", "Gate on / off" }, { "frankOn", "Create Frankenstein on / off" },
            { "fxD1On", "Delay 1 on / off" }, { "fxD2On", "Delay 2 on / off" }, { "fxRevOn", "Reverb on / off" },
            { "fxFlOn", "Flanger on / off" }, { "pitchOn", "Pitch on / off" }, { "tunerMute", "Mute while tuning" },
        };
        for (int s = 1; s <= kNumSlots; ++s)
            a.push_back({ "s" + juce::String(s) + "_mute", "Amp " + juce::String(s) + " mute" });
        for (int s = 1; s <= kNumSlots; ++s)
            a.push_back({ "s" + juce::String(s) + "_solo", "Amp " + juce::String(s) + " solo" });
        a.push_back({ "input", "Input level (controller)", true });
        a.push_back({ "output", "Output level (controller / expression pedal)", true });
        for (int s = 1; s <= kNumSlots; ++s)
            a.push_back({ "s" + juce::String(s) + "_drive", "Amp " + juce::String(s) + " input (controller)", true });
        return a;
    }();
    return actions;
}

int AmpsurdProcessor::getMidiCcFor(const juce::String& id) const
{
    for (const auto& [cc, act] : midiMap)
        if (act == id) return cc;
    return -1;
}

void AmpsurdProcessor::startMidiLearn(const juce::String& id)
{
    midiLearnAction = id;
    midiStatus = "MIDI learn: press the footswitch / move the controller";
    midiStatusAt = juce::Time::getMillisecondCounterHiRes() + 1e9; // stays until learned / cancelled
}

void AmpsurdProcessor::clearMidiAssignments()
{
    midiMap.clear();
    midiLearnAction.clear();
    saveMidiSettings();
}

void AmpsurdProcessor::setProgramChangeOn(bool on)
{
    midiProgramChange = on;
    saveMidiSettings();
}

void AmpsurdProcessor::setFootswitchLatching(bool on)
{
    midiLatching = on;
    saveMidiSettings();
}

juce::String AmpsurdProcessor::getMidiStatus() const
{
    if (midiLearnAction.isNotEmpty())
    {
        for (const auto& a : midiActions())
            if (a.id == midiLearnAction) return "MIDI learn \"" + a.name + "\": press the footswitch / move the controller";
    }
    return juce::Time::getMillisecondCounterHiRes() - midiStatusAt < 3000.0 ? midiStatus : juce::String();
}

void AmpsurdProcessor::loadMidiSettings()
{
    juce::PropertiesFile pf(settingsOptions());
    midiProgramChange = pf.getBoolValue("midiProgramChange", true);
    midiLatching = pf.getBoolValue("midiLatching", false);
    midiMap.clear();
    for (const auto& item : juce::StringArray::fromTokens(pf.getValue("midiMap"), ";", ""))
    {
        const int cc = item.upToFirstOccurrenceOf("=", false, false).getIntValue();
        const auto act = item.fromFirstOccurrenceOf("=", false, false);
        if (cc >= 0 && cc < 128 && act.isNotEmpty()) midiMap[cc] = act;
    }
    lastCcValue.fill(-1);
}

void AmpsurdProcessor::saveMidiSettings() const
{
    juce::StringArray items;
    for (const auto& [cc, act] : midiMap) items.add(juce::String(cc) + "=" + act);
    juce::PropertiesFile pf(settingsOptions());
    pf.setValue("midiMap", items.joinIntoString(";"));
    pf.setValue("midiProgramChange", midiProgramChange);
    pf.setValue("midiLatching", midiLatching);
    pf.saveIfNeeded();
}

void AmpsurdProcessor::selectPresetByIndex(int index)
{
    const auto files = listPresets();
    if (index < 0 || index >= files.size()) return;
    loadPreset(files[index]);
    midiStatus = "Preset " + juce::String(index + 1) + ": " + files[index].getFileNameWithoutExtension();
    midiStatusAt = juce::Time::getMillisecondCounterHiRes();
}

void AmpsurdProcessor::stepPreset(int delta)
{
    const auto files = listPresets();
    if (files.isEmpty()) return;
    const int cur = files.indexOf(getCurrentPresetFile());
    const int n = files.size();
    const int next = cur < 0 ? (delta > 0 ? 0 : n - 1) : ((cur + delta) % n + n) % n;
    selectPresetByIndex(next);
}

void AmpsurdProcessor::applyMidiAction(const juce::String& id, int cc, int value)
{
    const auto* action = [&]() -> const MidiAction* {
        for (const auto& a : midiActions())
            if (a.id == id) return &a;
        return nullptr;
    }();
    if (action == nullptr) return;

    const int last = lastCcValue[(size_t) cc];
    lastCcValue[(size_t) cc] = value;
    if (action->continuous)
    {
        if (auto* p = params.getParameter(id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost((float) value / 127.0f);
            p->endChangeGesture();
        }
        return;
    }
    // momentary footswitch: one press = 127 then 0 on release -> act on the press only
    // latching footswitch: alternates 127 / 0 -> every change is a press; on / off follow the value
    const bool press = midiLatching ? value != last : (value >= 64 && last < 64);
    if (!press) return;
    midiStatus = action->name;
    midiStatusAt = juce::Time::getMillisecondCounterHiRes();

    if (id == "presetNext") { stepPreset(1); return; }
    if (id == "presetPrev") { stepPreset(-1); return; }
    if (id == "abSwitch") { selectAb(1 - abCurrent); midiStatus = abCurrent == 0 ? "A" : "B"; return; }

    auto* p = params.getParameter(id);
    if (p == nullptr) return;
    const bool on = midiLatching ? value >= 64 : p->getValue() < 0.5f;
    if (id == "frankOn") { setFrankenstein(on); return; }
    setParamValue(params, id, on ? 1.0f : 0.0f);
    midiStatus = action->name + (on ? ": on" : ": off");
}

void AmpsurdProcessor::handleMidiEvents()
{
    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    midiFifo.prepareToRead(midiFifo.getNumReady(), start1, size1, start2, size2);
    std::vector<MidiEvent> events;
    for (int i = 0; i < size1; ++i) events.push_back(midiEvents[(size_t) (start1 + i)]);
    for (int i = 0; i < size2; ++i) events.push_back(midiEvents[(size_t) (start2 + i)]);
    midiFifo.finishedRead(size1 + size2);

    for (const auto& e : events)
    {
        if (e.type == 1)
        {
            if (midiProgramChange && midiLearnAction.isEmpty()) selectPresetByIndex(e.number);
            continue;
        }
        const int cc = juce::jlimit(0, 127, e.number);
        if (midiLearnAction.isNotEmpty())
        {
            for (auto it = midiMap.begin(); it != midiMap.end();)
                it = it->second == midiLearnAction ? midiMap.erase(it) : std::next(it);
            midiMap[cc] = midiLearnAction;
            for (const auto& a : midiActions())
                if (a.id == midiLearnAction) midiStatus = "CC " + juce::String(cc) + " -> " + a.name;
            midiStatusAt = juce::Time::getMillisecondCounterHiRes();
            midiLearnAction.clear();
            lastCcValue[(size_t) cc] = e.value; // the learning press itself does not act
            saveMidiSettings();
            continue;
        }
        if (const auto it = midiMap.find(cc); it != midiMap.end())
            applyMidiAction(it->second, cc, e.value);
        else
            lastCcValue[(size_t) cc] = e.value;
    }
}

// =============================================================================================
// Preset packs
// =============================================================================================
juce::File AmpsurdProcessor::getPacksFolder() const
{
    return getPresetFolder().getParentDirectory().getChildFile("Packs");
}

bool AmpsurdProcessor::exportPack(const juce::File& packFileIn, juce::String& error)
{
    const auto packFile = packFileIn.withFileExtension(".ampsurdpack");
    const auto name = packFile.getFileNameWithoutExtension();
    auto state = createStateTree();
    state.setProperty("presetName", name, nullptr);

    juce::ZipFile::Builder zip;
    juce::StringArray used, lines;
    auto addFile = [&](const juce::String& path) -> juce::String {
        const juce::File f(path);
        if (!juce::File::isAbsolutePath(path) || !f.existsAsFile()) return {};
        juce::String entry = f.getFileName();
        for (int k = 2; used.contains(entry, true); ++k)
            entry = f.getFileNameWithoutExtension() + " (" + juce::String(k) + ")" + f.getFileExtension();
        used.add(entry);
        zip.addFile(f, 9, entry);
        lines.add("  " + entry);
        return entry;
    };
    // the preset refers to its files by name only (no folders from this computer)
    if (auto slots = state.getChildWithName(kSlots); slots.isValid())
        for (auto slot : slots)
        {
            for (const auto& id : { kPath, kIrPath, juce::Identifier("pedal1Path"), juce::Identifier("pedal2Path") })
            {
                const auto path = slot.getProperty(id).toString();
                if (path.isEmpty() || path.startsWith("ampsurd-ir")) continue; // AMPSURD IRs are calculated, not files
                const auto entry = addFile(path);
                if (entry.isEmpty()) { error = "File not found: " + path; return false; }
                slot.setProperty(id, entry, nullptr);
            }
        }

    const auto xml = state.createXml();
    if (xml == nullptr) { error = "Could not write the preset."; return false; }
    juce::MemoryOutputStream presetData;
    xml->writeTo(presetData);
    zip.addEntry(new juce::MemoryInputStream(presetData.getMemoryBlock(), true), 9, name + ".ampsurd", juce::Time::getCurrentTime());

    juce::String readme;
    readme << "AMPSURD preset pack: " << name << "\r\n\r\n"
           << "Import: AMPSURD -> preset menu -> Import pack... It is unpacked into Documents\\AMPSURD\\Packs\\" << name
           << " and loaded.\r\n\r\nFiles:\r\n  " << name << ".ampsurd (the preset)\r\n" << lines.joinIntoString("\r\n") << "\r\n\r\n"
           << "The captures (.nam) and IRs remain under their creators' licences. Share a pack only when the\r\n"
           << "licences of all files in it allow it.\r\n";
    auto readmeBlock = juce::MemoryBlock(readme.toRawUTF8(), readme.getNumBytesAsUTF8());
    zip.addEntry(new juce::MemoryInputStream(readmeBlock, true), 9, "README.txt", juce::Time::getCurrentTime());

    // through a short temporary file + a long-path move (a 249-character pack path failed with JUCE's TemporaryFile)
    return ampsurd::files::writeSafely(packFile, [&zip](juce::OutputStream& os) { return zip.writeToStream(os, nullptr); }, error, "the pack");
}

bool AmpsurdProcessor::importPack(const juce::File& packFile, juce::String& error)
{
    juce::ZipFile zip(packFile);
    if (zip.getNumEntries() == 0) { error = "This is not an AMPSURD pack (or it is empty)."; return false; }
    int presetEntry = -1;
    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        const auto n = zip.getEntry(i)->filename;
        if (n.containsAnyOf("/\\") || n.startsWith(".")) { error = "The pack contains folders - not an AMPSURD pack."; return false; }
        if (n.endsWithIgnoreCase(".ampsurd")) presetEntry = i;
    }
    if (presetEntry < 0) { error = "The pack contains no preset."; return false; }

    auto dest = getPacksFolder().getChildFile(juce::File::createLegalFileName(packFile.getFileNameWithoutExtension()));
    for (int k = 2; dest.exists(); ++k)
        dest = getPacksFolder().getChildFile(juce::File::createLegalFileName(packFile.getFileNameWithoutExtension()) + " " + juce::String(k));
    if (!dest.createDirectory()) { error = "Could not create " + dest.getFullPathName(); return false; }
    if (const auto r = zip.uncompressTo(dest, false); r.failed()) { error = r.getErrorMessage(); return false; }
    const auto preset = dest.getChildFile(zip.getEntry(presetEntry)->filename);
    if (!loadPreset(preset)) { error = "The preset in the pack could not be read."; return false; }
    return true;
}
