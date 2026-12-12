// SafeFile: see SafeFile.h.
#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#else
 #include <cerrno>
 #include <cstdio>
 #include <cstring>
 #include <fcntl.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif

#include "SafeFile.h"

namespace ampsurd::files
{
namespace
{
juce::String capitalised(const juce::String& s) { return s.isEmpty() ? s : s.substring(0, 1).toUpperCase() + s.substring(1); }

int longestName(const juce::String& path)
{
    int longest = 0;
    for (const auto& part : juce::StringArray::fromTokens(path, "\\/", ""))
        longest = juce::jmax(longest, part.length());
    return longest;
}

#if defined(_WIN32)
// "\\?\C:\..." or "\\?\UNC\server\share\..." - Windows then takes paths up to ~32 000 characters.
std::wstring longForm(const juce::File& f)
{
    auto p = f.getFullPathName().replaceCharacter('/', '\\');
    if (p.startsWith("\\\\?\\")) return p.toWideCharPointer();
    if (p.startsWith("\\\\")) return (juce::String("\\\\?\\UNC\\") + p.substring(2)).toWideCharPointer();
    return (juce::String("\\\\?\\") + p).toWideCharPointer();
}

juce::String windowsText(int code)
{
    wchar_t* buf = nullptr;
    const auto n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                                  (DWORD) code, 0, (LPWSTR) &buf, 0, nullptr);
    juce::String s = n > 0 && buf != nullptr ? juce::String(buf).trim() : juce::String();
    if (buf != nullptr) LocalFree(buf);
    return s;
}

// An output stream on a Windows file opened with its long form (JUCE's FileOutputStream uses the plain path).
struct LongOutputStream final : juce::OutputStream
{
    HANDLE h = INVALID_HANDLE_VALUE;
    juce::int64 pos = 0;
    int code = 0;
    bool ok = true;
    explicit LongOutputStream(const juce::File& f)
    {
        h = CreateFileW(longForm(f).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) { code = (int) GetLastError(); ok = false; }
    }
    ~LongOutputStream() override { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
    void close()
    {
        if (h == INVALID_HANDLE_VALUE) return;
        if (!FlushFileBuffers(h) && ok) { code = (int) GetLastError(); ok = false; }
        CloseHandle(h);
        h = INVALID_HANDLE_VALUE;
    }
    void flush() override {}
    bool setPosition(juce::int64 p) override
    {
        LARGE_INTEGER li; li.QuadPart = p;
        if (h == INVALID_HANDLE_VALUE || !SetFilePointerEx(h, li, nullptr, FILE_BEGIN)) return false;
        pos = p;
        return true;
    }
    juce::int64 getPosition() override { return pos; }
    bool write(const void* data, size_t n) override
    {
        if (h == INVALID_HANDLE_VALUE || !ok) return false;
        auto* p = static_cast<const char*>(data);
        while (n > 0)
        {
            const DWORD chunk = (DWORD) juce::jmin<size_t>(n, 1 << 24);
            DWORD done = 0;
            if (!WriteFile(h, p, chunk, &done, nullptr) || done != chunk) { code = (int) GetLastError(); ok = false; return false; }
            p += chunk; n -= chunk; pos += chunk;
        }
        return true;
    }
};
#else
struct LongOutputStream final : juce::OutputStream
{
    FILE* fp = nullptr;
    juce::int64 pos = 0;
    int code = 0;
    bool ok = true;
    explicit LongOutputStream(const juce::File& f)
    {
        const int fd = ::open(f.getFullPathName().toRawUTF8(), O_WRONLY | O_CREAT | O_EXCL, 0666); // never over an existing file
        if (fd >= 0) fp = ::fdopen(fd, "wb");
        if (fp == nullptr) { code = errno; ok = false; if (fd >= 0) ::close(fd); }
    }
    ~LongOutputStream() override { if (fp != nullptr) std::fclose(fp); }
    void close()
    {
        if (fp == nullptr) return;
        if ((std::fflush(fp) != 0 || fsync(fileno(fp)) != 0) && ok) { code = errno; ok = false; }
        if (std::fclose(fp) != 0 && ok) { code = errno; ok = false; }
        fp = nullptr;
    }
    void flush() override {}
    bool setPosition(juce::int64 p) override
    {
        if (fp == nullptr || fseeko(fp, (off_t) p, SEEK_SET) != 0) return false;
        pos = p;
        return true;
    }
    juce::int64 getPosition() override { return pos; }
    bool write(const void* data, size_t n) override
    {
        if (fp == nullptr || !ok) return false;
        if (std::fwrite(data, 1, n, fp) != n) { code = errno; ok = false; return false; }
        pos += (juce::int64) n;
        return true;
    }
};
#endif

bool moveOver(const juce::File& from, const juce::File& to, int& code)
{
#if defined(_WIN32)
    if (MoveFileExW(longForm(from).c_str(), longForm(to).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    code = (int) GetLastError();
    return false;
#else
    if (std::rename(from.getFullPathName().toRawUTF8(), to.getFullPathName().toRawUTF8()) == 0) return true;
    code = errno;
    return false;
#endif
}

juce::String hexName()
{
    return juce::String::toHexString((juce::int64) juce::Random::getSystemRandom().nextInt64()).substring(0, 8);
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
bool existsLong(const juce::File& f)
{
#if defined(_WIN32)
    return GetFileAttributesW(longForm(f).c_str()) != INVALID_FILE_ATTRIBUTES;
#else
    return f.exists();
#endif
}

juce::int64 sizeLong(const juce::File& f)
{
#if defined(_WIN32)
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (!GetFileAttributesExW(longForm(f).c_str(), GetFileExInfoStandard, &d)) return -1;
    return ((juce::int64) d.nFileSizeHigh << 32) | (juce::int64) d.nFileSizeLow;
#else
    return f.existsAsFile() ? f.getSize() : -1;
#endif
}

bool readLong(const juce::File& f, juce::MemoryBlock& out)
{
#if defined(_WIN32)
    auto h = CreateFileW(longForm(f).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(h, &size) != 0;
    if (ok)
    {
        out.setSize((size_t) size.QuadPart);
        DWORD done = 0;
        ok = size.QuadPart == 0 || (ReadFile(h, out.getData(), (DWORD) size.QuadPart, &done, nullptr) && done == (DWORD) size.QuadPart);
    }
    CloseHandle(h);
    return ok;
#else
    return f.loadFileAsData(out);
#endif
}

bool deleteLong(const juce::File& f)
{
#if defined(_WIN32)
    const auto w = longForm(f);
    const auto a = GetFileAttributesW(w.c_str());
    if (a == INVALID_FILE_ATTRIBUTES) return true;
    if ((a & FILE_ATTRIBUTE_DIRECTORY) != 0) return RemoveDirectoryW(w.c_str()) != 0;
    if ((a & FILE_ATTRIBUTE_READONLY) != 0) SetFileAttributesW(w.c_str(), a & ~(DWORD) FILE_ATTRIBUTE_READONLY);
    return DeleteFileW(w.c_str()) != 0;
#else
    if (f.isDirectory()) return rmdir(f.getFullPathName().toRawUTF8()) == 0;
    return !f.exists() || f.deleteFile();
#endif
}

bool createDirectoryLong(const juce::File& dir)
{
#if defined(_WIN32)
    if (existsLong(dir)) return true;
    const auto parent = dir.getParentDirectory();
    if (parent != dir && !createDirectoryLong(parent)) return false;
    return CreateDirectoryW(longForm(dir).c_str(), nullptr) != 0 || GetLastError() == ERROR_ALREADY_EXISTS;
#else
    return dir.createDirectory().wasOk();
#endif
}

// ---------------------------------------------------------------------------------------------------------------------
juce::String explainWriteError(const juce::File& target, int code, const juce::String& what)
{
    const auto path = target.getFullPathName();
    const auto parent = target.getParentDirectory();
    const juce::String head = "Could not save " + what + ": ";
    auto msg = [&](const juce::String& why, const juce::String& todo) { return head + why + "\n\n" + path + "\n\n" + todo; };
    const auto tooLong = [&] {
        return msg("the path is too long for this drive (" + juce::String(path.length()) + " characters, the longest name "
                       + juce::String(longestName(path)) + ")",
                   "Choose a shorter file name or a folder nearer the top of the drive. A single name can have at most 255 characters.");
    };
    const auto missing = [&] {
        return msg("the folder does not exist", "Choose an existing folder, or create it first. (Was it renamed, moved or on a drive that is not connected?)");
    };
    const auto inUse = [&] {
        return msg("the file is open in another program", "Close it there (or wait until it has finished copying / syncing), then try again - or save under another name.");
    };
    const auto full = [&] { return msg("the drive is full", "Free some space on the drive, or save somewhere else."); };

#if defined(_WIN32)
    switch (code)
    {
        case ERROR_FILENAME_EXCED_RANGE: return tooLong();
        case ERROR_INVALID_NAME:
            return longestName(path) > 255 ? tooLong()
                                           : msg("the name is not allowed by Windows", "Leave out the characters \\ / : * ? \" < > | and names like CON or NUL.");
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
            return existsLong(parent) ? tooLong() : missing();
        case ERROR_SHARING_VIOLATION:
        case ERROR_LOCK_VIOLATION:
            return inUse();
        case ERROR_DISK_FULL:
        case ERROR_HANDLE_DISK_FULL:
            return full();
        case ERROR_WRITE_PROTECT:
            return msg("the drive is write-protected", "Save to another drive or folder.");
        case ERROR_ACCESS_DENIED:
        case ERROR_PRIVILEGE_NOT_HELD:
        {
            const auto w = longForm(target);
            const auto a = GetFileAttributesW(w.c_str());
            if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0)
                return msg("a folder with this name is already there", "Choose another name.");
            if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY) != 0)
                return msg("the existing file is read-only", "Save under another name, or clear \"Read-only\" in the file's Properties.");
            if (a != INVALID_FILE_ATTRIBUTES)
            {
                auto h = CreateFileW(w.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                const auto e = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
                if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
                if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION) return inUse();
            }
            return msg("Windows does not allow AMPSURD to write in this folder",
                       "Choose a folder in Documents, or check the folder's permissions. Windows Security's \"Controlled folder access\" "
                       "(Ransomware protection) can block it too - allow AMPSURD (or your DAW) there.");
        }
        default: break;
    }
    const auto text = windowsText(code);
    return msg("Windows error " + juce::String(code) + (text.isNotEmpty() ? " (" + text + ")" : juce::String()),
               "Try another folder or file name. If it keeps failing, send us this message.");
#else
    switch (code)
    {
        case ENAMETOOLONG: return tooLong();
        case ENOENT:
        case ENOTDIR: return parent.isDirectory() ? tooLong() : missing();
        case EBUSY:
        case ETXTBSY: return inUse();
        case ENOSPC:
       #ifdef EDQUOT
        case EDQUOT:
       #endif
            return full();
        case EROFS: return msg("the drive is read-only", "Save to another drive or folder.");
        case EISDIR: return msg("a folder with this name is already there", "Choose another name.");
        case EACCES:
        case EPERM:
       #if JUCE_MAC
            return msg("macOS does not allow AMPSURD to write in this folder",
                       "Choose a folder in Documents, or allow AMPSURD (or your DAW) in System Settings -> Privacy & Security -> "
                       "Files and Folders. A locked file (Get Info -> Locked) cannot be replaced either.");
       #else
            return msg("there is no permission to write in this folder", "Choose another folder, or check its permissions.");
       #endif
        default: break;
    }
    return msg(juce::String(std::strerror(code)) + " (error " + juce::String(code) + ")",
               "Try another folder or file name. If it keeps failing, send us this message.");
#endif
}

bool writeSafely(const juce::File& target, const std::function<bool(juce::OutputStream&)>& writer, juce::String& error, const juce::String& what)
{
    const auto parent = target.getParentDirectory();
    if (!existsLong(parent))
    {
        error = explainWriteError(target,
                               #if defined(_WIN32)
                                  ERROR_PATH_NOT_FOUND,
                               #else
                                  ENOENT,
                               #endif
                                  what);
        return false;
    }
    // The temporary file sits next to the target (same drive: the move is a rename, the folder's permissions apply)
    // under a short name, opened in the long form - its own path length never matters.
    juce::File tmp;
    for (int i = 0; i < 20 && (tmp == juce::File() || existsLong(tmp)); ++i)
        tmp = parent.getChildFile(".~ampsurd-" + hexName() + ".tmp");
    int code = 0;
    {
        LongOutputStream os(tmp);
        if (!os.ok) { error = explainWriteError(target, os.code, what); return false; }
        const bool wrote = writer(os) && os.ok;
        os.close();
        if (!wrote || !os.ok)
        {
            deleteLong(tmp);
            error = os.code != 0 ? explainWriteError(target, os.code, what)
                                 : "Could not save " + what + ": its contents could not be made (a file it includes may be missing or "
                                   "unreadable).\n\n" + target.getFullPathName();
            return false;
        }
    }
    if (!moveOver(tmp, target, code))
    {
        deleteLong(tmp);
        error = explainWriteError(target, code, what);
        return false;
    }
    return true;
}

bool writeXmlSafely(const juce::File& target, const juce::XmlElement& xml, juce::String& error, const juce::String& what)
{
    return writeSafely(target, [&xml](juce::OutputStream& os) { xml.writeTo(os); return true; }, error, what);
}
} // namespace ampsurd::files
