#include "ampsurd/CabIrModel.h"

#include "ampsurd/CaptureAnalyzer.h" // fft

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>

namespace ampsurd
{
namespace
{
constexpr double kPi = 3.14159265358979323846;

// (kind, Hz, dB, Q) - the owner's models, copied from make_irs.py (AMPSURD_IRs v6)
enum Kind { peak, hp, lp, ls, hs };
struct Stage { Kind kind; double f0, gain, q; };
using Stages = std::vector<Stage>;

const Stages& speaker(int s)
{
    static const Stages v30 { { hp, 72, 0, 1.0 }, { peak, 110, 2.0, 1.2 }, { peak, 280, 1.5, 0.9 }, { peak, 650, 1.0, 1.0 },
                              { peak, 1400, 0.5, 2.0 }, { peak, 2600, 3.0, 1.6 }, { peak, 4200, 1.0, 3.0 }, { peak, 5800, -5.0, 4.0 },
                              { peak, 7000, 1.0, 4.0 }, { lp, 8500, 0, 0.75 } };
    static const Stages dv77 { { hp, 82, 0, 1.0 }, { peak, 125, 2.0, 1.3 }, { peak, 320, 1.0, 1.0 }, { peak, 750, -0.5, 1.0 },
                               { peak, 1800, 0.5, 2.0 }, { peak, 3200, 3.0, 1.6 }, { peak, 5000, 0.5, 3.0 }, { peak, 6500, -4.0, 4.0 },
                               { lp, 9000, 0, 0.75 } };
    static const Stages swamp { { hp, 68, 0, 1.1 }, { peak, 100, 3.0, 1.1 }, { peak, 250, 2.0, 0.9 }, { peak, 600, 0.5, 1.2 },
                                { peak, 1200, 1.0, 1.8 }, { peak, 2400, 2.5, 1.6 }, { peak, 4500, 1.0, 2.5 }, { peak, 6000, -4.0, 4.0 },
                                { lp, 8500, 0, 0.75 } };
    return s == 0 ? v30 : s == 1 ? dv77 : swamp;
}

const Stages& mic(int m)
{
    static const Stages sm57 { { hp, 60, 0, 0.7 }, { ls, 180, 2.0, 0.7 }, { peak, 5600, 2.5, 1.6 }, { lp, 13000, 0, 0.7 } };
    static const Stages md421 { { ls, 150, 3.0, 0.7 }, { peak, 4500, 2.0, 1.4 }, { lp, 14000, 0, 0.7 } };
    static const Stages r121 { { ls, 160, 3.0, 0.7 }, { peak, 300, 1.0, 1.0 }, { hs, 5000, -4.0, 0.7 }, { lp, 11000, 0, 0.7 } };
    return m == 0 ? sm57 : m == 1 ? md421 : r121;
}

const Stages kPosition { { hs, 4000, -2.0, 0.7 }, { peak, 500, 0.8, 0.8 } };
const Stages kVoicing { { hp, 65, 0, 0.8 }, { peak, 110, -2.0, 1.0 }, { peak, 300, 1.5, 0.8 }, { peak, 600, 1.5, 1.0 },
                        { peak, 1000, -1.2, 1.6 }, { peak, 3000, -1.0, 1.0 }, { peak, 4500, -1.5, 1.5 },
                        { lp, 11000, 0, 0.6 }, { lp, 11000, 0, 0.6 } };

// numpy default_rng(crc32("<speaker>-<mic>")).normal(0, 1, 60) / max |.| - precomputed (row order)
static const double kRipple[9][60] = {
    { // BRIT 30 + DYN
      -0.19463774586974908, 0.23046464430945204, 0.14273089158139815, 1.0, -0.4852443433597465, 0.24440038157313965, 0.8456367216362974, -0.03313025941926583, 0.22959470981847555, -0.8021048725783164, -0.34337584423336887, -0.4235670575283893, -0.5566078456844942, -0.6454133781682793, -0.3458192285220892, -0.4950542977695866, 0.24968375111291222, -0.4649852506972926, -0.47429752184580404, 0.026192576620114674, -0.21318941590094392, -0.1562764711372756, -0.221579207055436, -0.9406530730879227, -0.3602574955081971, 0.3918732224472422, 0.28412081361363806, -0.2815149184712885, -0.4270135672480824, -0.628642204569363, -0.6801417395229264, 0.23326861641503402, -0.5148781451159824, 0.9677190198354083, -0.4585609790124302, 0.1650802486261863, 0.3111515059276899, 0.11012936672861348, 0.01730947356807323, 0.6046697698441275, 0.559576386256497, 0.1414729287781457, 0.3722158857806261, -0.8338273132472451, 0.02597958686587573, 0.23490503748609984, -0.14129136795243677, 0.0014234542373940942, 0.5643942531585137, -0.39346349505435396, 0.04958299151317922, -0.7781412847193027, -0.22830820033385413, -0.5717637635620497, -0.016606178678726723, 0.058029195291440926, 0.13214285559586014, 0.38755116475703394, 0.30487977440629055, 0.7783266806956323 },
    { // BRIT 30 + DYN WIDE
      0.06580655407453387, 0.5455916799390094, 0.10661557072095114, -0.10941509888315347, -0.08957742770263345, 0.7184077571410965, -0.014315813002421355, -0.42503029903559447, 0.10105346446942524, -0.07662607401914735, 0.034477991705822365, 0.12061331064927762, 0.058864443547734145, 0.00989062301388386, -0.03118660415261547, 0.5472676766649919, -0.1863965375277687, 0.32430394594859174, 0.19642388151948806, 1.0, -0.0725380311932615, 0.5563304678377107, -0.050014943316397935, -0.23711500241443947, -0.8071446880358961, -0.16203082788554984, -0.6413211485096013, -0.18716181097306234, 0.06645288185222403, 0.2725262219041016, 0.09856428985509999, 0.415912930170998, 0.6215596199390184, -0.333756110890612, -0.3954163889237856, 0.09590987975415516, -0.5966647735501942, -0.1901491827961064, -0.10063721791939313, 0.061215730929094436, -0.14121186718193812, 0.28709501565159956, 0.2811156392821691, -0.14484859633708524, 0.63486951395447, 0.35418961179989933, -0.38142295719149855, 0.17947457049675591, -0.09994427209281538, -0.15092136927247368, -0.21938815265999886, 0.25474208315904096, -0.37603433009320003, -0.8513839690130716, 0.43399582731986686, -0.17506603149729028, 0.4333102642117652, -0.06306804132600807, -0.29891066417039436, -0.5499754807109407 },
    { // BRIT 30 + RIBBON
      0.16298952698794186, -0.7276106623704973, 0.5956363244165371, -0.42088268638026693, -0.16658953036086518, -0.10988205123424245, 0.2236044567017577, 0.531531403026459, -0.7655712351906826, -0.019839762765235414, -0.09599521925077503, -0.6502287428349256, -0.14483750365343567, -0.9499107320168644, 0.4644851721060781, 0.6851177348983518, 0.4788126485522355, -0.005177639168756842, -0.421550016292441, -0.02894258525118612, 0.26176819256933587, -0.7441842431196136, -0.3133259093359791, -0.05938452452175214, 0.02999759521324672, -0.3675410433842303, -0.43090143166292727, -0.20282097272861818, -0.14202018041210868, 0.15321537109444974, 0.5971010436141801, 0.1108147976949968, 0.46232964753235983, 0.0011212294519586173, 0.5564784144814748, 0.5258387990095071, 0.8097142596096873, 0.06505702040008905, 0.56120819285689, 0.013437623245464209, 0.028321519119928553, -0.09163590866742517, -0.526415757602327, -0.7915937554072531, 0.8181328208362044, -0.35513141570584417, -0.28351671483535135, 0.30217957429370773, 0.05371374041941741, 0.4479709549480395, -0.18889504799462592, 0.15351284514177746, 0.46423380816453685, -0.502158624859193, 0.17800593835132708, 1.0, 0.6592512576838743, 0.7040058411122486, 0.07801652333085576, 0.7480751368993794 },
    { // HEAVY 77 + DYN
      0.7065777340949175, 0.1540546343864672, -0.012905042665888686, 1.0, -0.3493262419829916, 0.07080305712846646, 0.10001054589793412, -0.2735310105433592, -0.2328192922333096, 0.13993675050114404, -0.1230349475064133, 0.16392098018400306, -0.2348132875340148, -0.5939387464353488, 0.3093185238829569, -0.004577354133611466, 0.4517324961693941, -0.5281054459393646, -0.07695306186145817, -0.299020533299713, 0.11392268481368373, -0.2096848954339593, 0.3087965866945221, 0.9717886274866019, -0.12531176760209164, -0.6057169109945735, 0.3548493796699909, 0.35572351820905024, 0.6128094672203508, 0.6112323474215696, -0.28631884060700713, -0.32019664865565195, 0.1170943971155022, -0.6617013961265323, 0.6791272470051206, -0.595388919340197, 0.2200641382326655, 0.12019614434056534, -0.03429363223126644, 0.07594260915679892, -0.183993910927895, 0.021830616065962594, -0.1639053416427541, -0.27779118887850857, 0.6186763337337648, -0.255735300618451, -0.6909410599773615, -0.04152290951825591, 0.19747001012001886, -0.3876055161868172, -0.11060796068727066, -0.2433650794309355, 0.1675361693891466, 0.5925835723883139, 0.11445298998808962, 0.2079280534240541, -0.35653259133532383, -0.18300302263062718, 0.1377934455297032, 0.12273660999480626 },
    { // HEAVY 77 + DYN WIDE
      0.49349653917380554, -0.1433763624141506, 0.3850477016375207, -0.9185932965399974, -0.5907973313757575, 0.7200184336167678, -0.6684280636302803, 0.17766499439756336, 0.18847207993815787, 0.6578261929125473, -0.06680942098947232, -0.41167160358734944, -0.7546813043461585, -0.4450585623510736, 0.7163140804782503, -0.4891193597540374, -0.2374718804412349, -0.06925040801796159, -0.605497294734263, -0.8186740692641296, -0.08506997465903615, 0.45690973555449277, 0.16543307438438443, -0.5237940063638986, 0.5461530615480902, -0.03344265601701195, -0.001092390844682191, -0.3440423507389063, 0.71875459950261, 0.1971475698861853, 0.6605907173031967, 0.44641223559282506, -0.38690214313511906, 0.4932336396390818, 0.07703719623398989, -0.29427073417478455, -0.22783401878173612, 0.1753499383724211, 0.6422352558185395, -0.3511406756917153, -0.6384115481228835, 0.8022323743612674, -0.017553526031760303, -0.19395429330231723, 0.03365492379975899, -0.7447658301281448, 0.3986669719369786, -0.5646050276436464, 0.3616124270555871, -0.1009051539314172, 0.6579605424665056, 1.0, -0.3234717571128207, -0.4050636914092225, 0.8221288882743806, -0.3946597131255258, 0.024410762443059508, 0.44351200576539224, 0.28207859635500815, 0.9897077515042493 },
    { // HEAVY 77 + RIBBON
      0.14381748315183593, -0.29348241409670306, -0.31571682880620106, -0.25163837219440693, 0.5510434672472535, -0.03795520980183954, -0.02981859122244244, -0.03558067066115375, 0.3328084669048996, -0.5448291905581885, -0.40173683460638593, 0.1620682806051244, 0.36070608835923545, 0.10941333174658562, -0.8115346182696125, -0.38895126530400437, 0.23185247986340107, -0.9735606494176667, -0.09247714172830811, -1.0, -0.4971700339293331, -0.11881271273339872, -0.08742188114133143, 0.21215402249754906, 0.2351138173986068, -0.016371421268509947, -0.1998415674456297, 0.17341881744431817, 0.13409400237719096, 0.07260247093601188, 0.47771670404108535, -0.4856935134334183, 0.2419257720618581, -0.03641072852603274, 0.8168025570280569, -0.020309343188018518, 0.16446836181399277, -0.06124554440738578, -0.045760013629096014, 0.17659076661796877, -0.4918306547136607, -0.03279722248595718, -0.06351502689305276, -0.33938356897654376, 0.14834789231431392, 0.1698353883555188, -0.04210290283796753, -0.15052341370270458, -0.08317462504077601, 0.039942423363818015, 0.02626005492479926, -0.05327401917309466, -0.03690146320923299, -0.14570794707237777, -0.8414270627905666, -0.36417591932178706, -0.22715213700181203, -0.2868940476055655, -0.4808794456992092, -0.07046565601631552 },
    { // BAYOU + DYN
      -0.33701459316572147, -0.13819547606266727, 0.5646541158121628, -0.4873711343266548, 0.9674069808330105, 0.5344821239665879, -0.2990702636565801, 0.4782511303170308, 0.09625728604497415, -0.37218708510627857, -0.05514602713497029, 0.49444669332417546, -0.06931689680605747, -0.44375038367876757, 0.026541560453052438, -0.13640796878968198, -0.5089567432247921, 0.41197175735551456, -0.19713046030094333, -0.2096200925782083, 0.251223574948601, 0.6942790152659305, 0.04164704478552286, 0.0204913589030845, 0.054847489575417754, 0.4985361975898939, -0.2580997702312432, -0.603823522619905, 0.01023767294235572, -0.1882328036275978, -0.2598674860424076, -0.021449741522409936, -0.13874656619206804, -0.6002465225385819, -0.11967988143070342, 0.24522301220986117, 0.3424469679471719, -0.32008961189054985, 0.27415363662802983, -0.2141342752073481, -0.197403592665065, -0.07077413848540269, -0.14722530453765917, -0.29086955580107315, -0.3911718517536792, 0.1863686326258717, 0.1126052564853688, -0.1352813691401958, -0.5677149664868566, -0.015024259638655392, -0.15214707241197137, 0.24826315451418351, 0.01350319183955135, -0.4216677316304608, 1.0, 0.09200107650357117, 0.42192293998616986, 0.074655039677186, -0.09369718591203983, 0.1208129678545922 },
    { // BAYOU + DYN WIDE
      6.562821848075324e-05, -0.37040521207306204, 0.5230397716101389, 0.019008004786171005, 0.6950817564846706, -0.4631689403249122, -0.3336714308842958, -0.6474682293561975, -0.17162907310890324, -1.0, 0.2071830034429613, 0.1028482439497062, -0.15045284434244457, 0.6049729579543929, 0.5528056418320731, 0.05180643015120584, -0.32318240803079773, 0.0632378091286306, 0.30214086135521057, 0.22528898628122854, 0.35656868324075675, 0.991638749582222, -0.5828243169922073, -0.21669436435088382, 0.24986250623617637, -0.9041472642999531, -0.09761709746417738, 0.1821902275212354, -0.3404995957850035, -0.6676292167871435, -0.6894029384118187, 0.25618263541713465, 0.4663139198163257, -0.14087699789342462, -0.2986084138464203, -0.6058384114871396, -0.022691240659779118, -0.10662563970845002, -0.42529256978043734, 0.32734704404023207, 0.6141967680854865, -0.9989754138884361, -0.507808029050421, 0.20126913192713936, 0.48299234455365087, 0.33779899731432483, -0.16894362102223207, -0.17240769131907627, 0.9434381367218638, 0.13318769896846078, 0.25496112874003707, -0.098334808549476, -0.010934398364785604, -0.036216728917454886, 0.34051263727764824, 0.08825758920006511, 0.42768336543557306, 0.15618676627230849, -0.4220095946784004, 0.11495565993801199 },
    { // BAYOU + RIBBON
      -0.7013090762738713, 1.0, 0.1265785182808405, 0.25674750446967565, 0.15765961101877343, -0.31982437426021426, 0.0764608377920031, 0.2830659886245389, 0.2587365413998541, -0.24898400475327395, 0.07646968485404224, 0.09235068661466073, -0.8322522614573327, 0.009755678518491786, 0.10399643776847292, -0.1540435970909969, 0.3071997143991973, -0.7662571891653545, 0.7232833784304304, -0.08715471370133143, -0.14661476259663392, -0.7337493411942773, 0.14173829409514488, 0.36272552044485346, -0.009299564897028082, 0.16908110894433995, -0.4822493708301565, 0.20024287904750923, 0.1657731744332677, -0.26840201123955953, 0.6357775417706806, 0.27808599694914776, -0.08421188680444984, 0.2087485857126804, 0.23158710459143245, -0.30657816624419476, 0.9759487449787418, 0.005966404330991549, 0.20979149081020917, 0.08391898180006557, -0.6582664401773826, 0.3664843435147977, 0.4786862866598021, -0.5365433295838704, -0.25924640731496273, 0.1334838677958742, 0.2949394253109506, -0.10965587764276383, 0.13872221456189643, 0.5859103589490215, 0.7723745216189686, 0.5217210334418765, 0.7102765404140201, 0.8723986025622467, -0.21368543499370474, -0.40197909498218454, 0.1355356514423813, 0.4029433812419424, -0.5871652762294545, 0.4869175530089559 }
};


Stages positionStages(double r)
{
    const double cap = 2.5 * std::exp(-(r / 18.0) * (r / 18.0));
    return { { peak, 5000, cap, 2.0 },
             { hs, 3500, -0.05 * r, 0.7 },
             { lp, 16000.0 * std::pow(2.0, -r / 45.0), 0, 0.6 },
             { peak, 300, 0.03 * r, 0.8 },
             { peak, 9000.0 * std::pow(2.0, -r / 60.0), -3.0 * std::min(1.0, r / 30.0), 3.0 } };
}

// RBJ biquad (as make_irs.py) -> |H| in dB added to `db` over `freqs`
void addResponseDb(const Stages& stages, const std::vector<double>& freqs, double fs, std::vector<double>& db)
{
    for (const auto& st : stages)
    {
        const double A = std::pow(10.0, st.gain / 40.0), w = 2.0 * kPi * st.f0 / fs;
        const double a = std::sin(w) / (2.0 * st.q), c = std::cos(w);
        double b0, b1, b2, d0, d1, d2;
        switch (st.kind)
        {
            case peak: b0 = 1 + a * A; b1 = -2 * c; b2 = 1 - a * A; d0 = 1 + a / A; d1 = -2 * c; d2 = 1 - a / A; break;
            case hp: b0 = (1 + c) / 2; b1 = -(1 + c); b2 = (1 + c) / 2; d0 = 1 + a; d1 = -2 * c; d2 = 1 - a; break;
            case lp: b0 = (1 - c) / 2; b1 = 1 - c; b2 = (1 - c) / 2; d0 = 1 + a; d1 = -2 * c; d2 = 1 - a; break;
            case ls:
            {
                const double sq = 2 * std::sqrt(A) * a;
                b0 = A * ((A + 1) - (A - 1) * c + sq); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - sq);
                d0 = (A + 1) + (A - 1) * c + sq; d1 = -2 * ((A - 1) + (A + 1) * c); d2 = (A + 1) + (A - 1) * c - sq;
                break;
            }
            default: // hs
            {
                const double sq = 2 * std::sqrt(A) * a;
                b0 = A * ((A + 1) + (A - 1) * c + sq); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - sq);
                d0 = (A + 1) - (A - 1) * c + sq; d1 = 2 * ((A - 1) - (A + 1) * c); d2 = (A + 1) - (A - 1) * c - sq;
                break;
            }
        }
        for (size_t i = 0; i < freqs.size(); ++i)
        {
            const double om = 2.0 * kPi * freqs[i] / fs;
            const std::complex<double> z1 = std::polar(1.0, -om), z2 = z1 * z1;
            const auto h = (b0 + b1 * z1 + b2 * z2) / (d0 + d1 * z1 + d2 * z2);
            db[i] += 20.0 * std::log10(std::max(std::abs(h), 1e-9));
        }
    }
}

double interpClamped(double x, const double* xs, const double* ys, int n)
{
    if (x <= xs[0]) return ys[0];
    if (x >= xs[n - 1]) return ys[n - 1];
    const int i = (int) (std::upper_bound(xs, xs + n, x) - xs) - 1;
    const double t = (x - xs[i]) / (xs[i + 1] - xs[i]);
    return ys[i] + t * (ys[i + 1] - ys[i]);
}

std::string num(double v, int decimals)
{
    char b[32];
    std::snprintf(b, sizeof b, "%.*f", decimals, v);
    return b;
}
// 47.0 -> "47", 47.5 -> "47.5"
std::string mmText(double mm)
{
    const double r = std::round(mm * 10.0) / 10.0;
    return std::abs(r - std::round(r)) < 1e-9 ? num(r, 0) : num(r, 1);
}
} // namespace

std::mutex CabIrModel::cacheMutex;
std::shared_ptr<const CabIrModel::RateCache> CabIrModel::lastCache;

const char* CabIrModel::speakerName(int s) { static const char* n[] { "BRIT 30", "HEAVY 77", "BAYOU" }; return n[std::clamp(s, 0, 2)]; }
const char* CabIrModel::micName(int m) { static const char* n[] { "DYN", "DYN WIDE", "RIBBON" }; return n[std::clamp(m, 0, 2)]; }
const char* CabIrModel::speakerFileTag(int s) { static const char* n[] { "BRIT30", "HEAVY77", "BAYOU" }; return n[std::clamp(s, 0, 2)]; }
const char* CabIrModel::micFileTag(int m) { static const char* n[] { "DYN", "DYNWIDE", "RIBBON" }; return n[std::clamp(m, 0, 2)]; }

CabPoint CabIrModel::clamp(CabPoint p)
{
    if (!std::isfinite(p.row)) p.row = 0.0;
    if (!std::isfinite(p.mm)) p.mm = kMinMm;
    p.row = std::clamp(p.row, 0.0, (double) (kRows - 1));
    p.mm = std::clamp(p.mm, kMinMm, kMaxMm);
    if (p.rowB >= 0)
    {
        p.row = std::round(p.row);
        p.rowB = std::clamp(p.rowB, 0, kRows - 1);
        p.mmB = std::isfinite(p.mmB) ? std::clamp(p.mmB, kMinMm, kMaxMm) : p.mm;
        p.t = std::isfinite(p.t) ? std::clamp(p.t, 0.0, 1.0) : 0.0;
    }
    if (p.hasLayout)
    {
        if (!isValidOrder(p.order)) p.order = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
        for (auto& o : p.offset) o = ((o % kPeriod) + kPeriod) % kPeriod; // a row repeats every kPeriod boxes (there and back)
        p.x = std::isfinite(p.x) ? std::clamp(p.x, 0.0, (double) (kColumns - 1)) : 0.0;
        p.y = std::isfinite(p.y) ? std::clamp(p.y, 0.0, (double) (kRows - 1)) : 0.0;
    }
    return p;
}

bool CabIrModel::isValidOrder(const std::array<int, 9>& order)
{
    std::array<bool, 9> seen {};
    for (int r : order)
    {
        if (r < 0 || r >= kRows || seen[(size_t) r]) return false;
        seen[(size_t) r] = true;
    }
    return true;
}

double CabIrModel::mmOnMap(int offset, double x)
{
    // position index along the row: 0..20..0.. (period 40), linear between box centres
    const double period = kPeriod, half = kColumns - 1;
    double q = std::fmod(x - offset, period);
    if (q < 0.0) q += period;
    const double idx = q <= half ? q : period - q;
    return kMinMm + kStepMm * idx;
}

CabPoint CabIrModel::atMap(const std::array<int, 9>& order, const std::array<int, 9>& offset, double x, double y)
{
    CabPoint p;
    p.hasLayout = true;
    p.order = order;
    p.offset = offset;
    p.x = x;
    p.y = y;
    p = clamp(p);
    const int d0 = std::min((int) std::floor(p.y), kRows - 1), d1 = std::min(d0 + 1, kRows - 1);
    double t = p.y - d0;
    if (t < 1e-9 || d0 == d1) t = 0.0;
    p.row = p.order[(size_t) d0];
    p.mm = mmOnMap(p.offset[(size_t) d0], p.x);
    p.rowB = p.order[(size_t) d1];
    p.mmB = mmOnMap(p.offset[(size_t) d1], p.x);
    p.t = t;
    return p;
}

CabPoint CabIrModel::onDefaultMap(CabPoint simple)
{
    simple = clamp(simple);
    if (simple.hasLayout) return simple;
    return atMap({ 0, 1, 2, 3, 4, 5, 6, 7, 8 }, {}, (simple.mm - kMinMm) / kStepMm, simple.row);
}

std::string CabIrModel::describe(CabPoint p)
{
    p = clamp(p);
    if (p.rowB >= 0)
    {
        auto combo = [](int r) { return std::string(speakerName(speakerOfRow(r))) + " + " + micName(micOfRow(r)); };
        const int ra = (int) p.row;
        if (p.t < 0.005 || (ra == p.rowB && std::abs(p.mm - p.mmB) < 0.05)) return combo(ra) + ", " + mmText(p.mm) + " mm";
        if (p.t > 0.995) return combo(p.rowB) + ", " + mmText(p.mmB) + " mm";
        const int pa = (int) std::lround((1.0 - p.t) * 100.0), pb = 100 - pa;
        if (std::abs(p.mm - p.mmB) < 0.05 && speakerOfRow(ra) == speakerOfRow(p.rowB))
            return std::string(speakerName(speakerOfRow(ra))) + " + " + std::to_string(pa) + " % " + micName(micOfRow(ra)) + " / "
                 + std::to_string(pb) + " % " + micName(micOfRow(p.rowB)) + ", " + mmText(p.mm) + " mm";
        if (std::abs(p.mm - p.mmB) < 0.05)
            return std::to_string(pa) + " % " + combo(ra) + " / " + std::to_string(pb) + " % " + combo(p.rowB) + ", " + mmText(p.mm) + " mm";
        return std::to_string(pa) + " % " + combo(ra) + " " + mmText(p.mm) + " mm / " + std::to_string(pb) + " % " + combo(p.rowB) + " "
             + mmText(p.mmB) + " mm";
    }
    const int r0 = (int) std::floor(p.row), r1 = std::min(r0 + 1, kRows - 1);
    const double t = p.row - r0;
    auto combo = [](int r) { return std::string(speakerName(speakerOfRow(r))) + " + " + micName(micOfRow(r)); };
    std::string s;
    if (t < 0.005 || r0 == r1) s = combo(r0);
    else if (t > 0.995) s = combo(r1);
    else
    {
        const int pa = (int) std::lround((1.0 - t) * 100.0), pb = 100 - pa;
        if (speakerOfRow(r0) == speakerOfRow(r1))
            s = std::string(speakerName(speakerOfRow(r0))) + " + " + std::to_string(pa) + " % " + micName(micOfRow(r0)) + " / "
              + std::to_string(pb) + " % " + micName(micOfRow(r1));
        else
            s = std::to_string(pa) + " % " + combo(r0) + " / " + std::to_string(pb) + " % " + combo(r1);
    }
    return s + ", " + mmText(p.mm) + " mm";
}

std::string CabIrModel::fileName(CabPoint p)
{
    p = clamp(p);
    if (p.rowB >= 0)
    {
        auto tag = [](int r) { return std::string(speakerFileTag(speakerOfRow(r))) + "-" + micFileTag(micOfRow(r)); };
        auto pos = [](double mm) {
            const double r = std::round(mm * 10.0) / 10.0;
            std::string s = std::abs(r - std::round(r)) < 1e-9 ? num(r, 0) : num(r, 1);
            if (r < 100.0) s = (r < 10.0 ? "00" : "0") + s;
            return "P" + s + "mm";
        };
        const int ra = (int) p.row;
        if (p.t < 0.005 || (ra == p.rowB && std::abs(p.mm - p.mmB) < 0.05)) return "AMPSURD-412-" + tag(ra) + "-" + pos(p.mm);
        if (p.t > 0.995) return "AMPSURD-412-" + tag(p.rowB) + "-" + pos(p.mmB);
        if (std::abs(p.mm - p.mmB) < 0.05) // as the simple form between rows
            return "AMPSURD-412-" + tag(ra) + "+" + tag(p.rowB) + "-" + std::to_string((int) std::lround(p.t * 100.0)) + "-" + pos(p.mm);
        return "AMPSURD-412-" + tag(ra) + "-" + pos(p.mm) + "+" + tag(p.rowB) + "-" + pos(p.mmB) + "-" + std::to_string((int) std::lround(p.t * 100.0));
    }
    const int r0 = (int) std::floor(p.row), r1 = std::min(r0 + 1, kRows - 1);
    const double t = p.row - r0;
    auto tag = [](int r) { return std::string(speakerFileTag(speakerOfRow(r))) + "-" + micFileTag(micOfRow(r)); };
    std::string combo = t < 0.005 ? tag(r0) : t > 0.995 ? tag(r1) : tag(r0) + "+" + tag(r1) + "-" + std::to_string((int) std::lround(t * 100.0));
    const double r = std::round(p.mm * 10.0) / 10.0;
    std::string pos = std::abs(r - std::round(r)) < 1e-9 ? num(r, 0) : num(r, 1);
    if (r < 100.0) pos = (r < 10.0 ? "00" : "0") + pos;
    return "AMPSURD-412-" + combo + "-P" + pos + "mm";
}

std::string CabIrModel::toRef(CabPoint p)
{
    p = clamp(p);
    if (p.rowB < 0 && !p.hasLayout) return "ampsurd-ir2:" + num(p.row, 4) + "," + num(p.mm, 3);
    if (p.rowB < 0) // a simple point with a map: written as the equal pair
    {
        const int r0 = (int) std::floor(p.row), r1 = std::min(r0 + 1, kRows - 1);
        p.t = p.row - r0;
        p.row = r0;
        p.rowB = r1;
        p.mmB = p.mm;
    }
    std::string s = "ampsurd-ir4:" + num(p.row, 0) + "," + num(p.mm, 3) + "," + std::to_string(p.rowB) + "," + num(p.mmB, 3) + "," + num(p.t, 4);
    if (p.hasLayout)
    {
        s += ";" + num(p.x, 4) + "," + num(p.y, 4) + ";";
        for (int i = 0; i < kRows; ++i) s += (i ? "," : "") + std::to_string(p.order[(size_t) i]);
        s += ";";
        for (int i = 0; i < kRows; ++i) s += (i ? "," : "") + std::to_string(p.offset[(size_t) i]);
    }
    return s;
}

namespace
{
std::vector<double> numbers(const std::string& s)
{
    std::vector<double> v;
    size_t i = 0;
    while (i <= s.size())
    {
        const size_t j = s.find(',', i);
        const auto part = s.substr(i, j == std::string::npos ? std::string::npos : j - i);
        char* end = nullptr;
        const double d = std::strtod(part.c_str(), &end);
        if (part.empty() || end == part.c_str() || !std::isfinite(d)) return {};
        v.push_back(d);
        if (j == std::string::npos) break;
        i = j + 1;
    }
    return v;
}
} // namespace

bool CabIrModel::fromRef(const std::string& ref, CabPoint& p)
{
    static const std::string prefix3 = "ampsurd-ir3:", prefix4 = "ampsurd-ir4:";
    const bool v3 = ref.compare(0, prefix3.size(), prefix3) == 0;
    if (v3 || ref.compare(0, prefix4.size(), prefix4) == 0)
    {
        std::vector<std::string> parts;
        auto rest = ref.substr(prefix3.size());
        for (size_t i = 0;;)
        {
            const size_t j = rest.find(';', i);
            parts.push_back(rest.substr(i, j == std::string::npos ? std::string::npos : j - i));
            if (j == std::string::npos) break;
            i = j + 1;
        }
        const auto pair = numbers(parts[0]);
        if (pair.size() != 5) return false;
        CabPoint q;
        q.row = std::round(pair[0]);
        q.mm = pair[1];
        q.rowB = (int) std::lround(pair[2]);
        q.mmB = pair[3];
        q.t = pair[4];
        if (parts.size() == 4)
        {
            const auto xy = numbers(parts[1]), ord = numbers(parts[2]), off = numbers(parts[3]);
            if (xy.size() == 2 && ord.size() == (size_t) kRows && off.size() == (size_t) kRows)
            {
                q.hasLayout = true;
                q.x = xy[0];
                q.y = xy[1];
                for (int i = 0; i < kRows; ++i)
                {
                    q.order[(size_t) i] = (int) std::lround(ord[(size_t) i]);
                    q.offset[(size_t) i] = (int) std::lround(off[(size_t) i]);
                }
                if (v3) // the 16-box map (25 .. 100 mm, every 30 boxes) -> the 21-box map (0 .. 100, every 40)
                {
                    // the point moves 5 boxes right (25 mm is now the 6th box); each row keeps the position it
                    // showed at the point: old place q along its row (0..29, position index q or 30 - q) -> q + 5
                    // on the new row (index q + 5 or 35 - q, 5 more = the same mm); offset = x - q (whole boxes)
                    for (int i = 0; i < kRows; ++i)
                    {
                        const double qOld = std::fmod(std::fmod(q.x - q.offset[(size_t) i], 30.0) + 30.0, 30.0);
                        q.offset[(size_t) i] = (int) std::lround(q.x - qOld);
                    }
                    q.x += 5.0;
                }
            }
        }
        p = clamp(q);
        return true;
    }
    static const std::string prefix = "ampsurd-ir2:", oldPrefix = "ampsurd-ir:";
    const bool old = ref.compare(0, oldPrefix.size(), oldPrefix) == 0;
    if (!old && ref.compare(0, prefix.size(), prefix) != 0) return false;
    const auto rest = ref.substr(old ? oldPrefix.size() : prefix.size());
    const auto comma = rest.find(',');
    if (comma == std::string::npos) return false;
    char* end = nullptr;
    const double row = std::strtod(rest.c_str(), &end);
    const double mm = std::strtod(rest.c_str() + comma + 1, &end);
    if (!std::isfinite(row) || !std::isfinite(mm)) return false;
    double r = row;
    if (old) // old mic order (row % 3 = DYN, DYN WIDE, RIBBON): same speaker, nearest mic
    {
        const int oldRow = std::clamp((int) std::lround(row), 0, kRows - 1);
        r = rowOf(oldRow / kMics, oldRow % kMics);
    }
    p = clamp({ r, mm });
    return true;
}

std::shared_ptr<const CabIrModel::RateCache> CabIrModel::cacheFor(double fs)
{
    std::lock_guard<std::mutex> lock(cacheMutex);
    if (lastCache != nullptr && lastCache->fs == fs) return lastCache;
    auto c = std::make_shared<RateCache>();
    c->fs = fs;
    const int bins = kFftSize / 2 + 1;
    c->freqs.resize((size_t) bins);
    for (int i = 0; i < bins; ++i) c->freqs[(size_t) i] = (double) i * fs / kFftSize; // numpy rfftfreq
    c->freqs[0] = 1.0;
    // cone ripple knots: linspace(log2 20, log2 24000, 60)
    std::array<double, 60> knots {};
    for (int k = 0; k < 60; ++k) knots[(size_t) k] = std::log2(20.0) + (std::log2(24000.0) - std::log2(20.0)) * k / 59.0;
    for (int row = 0; row < kRows; ++row)
    {
        auto& db = c->rowDb[(size_t) row];
        db.assign((size_t) bins, 0.0);
        addResponseDb(speaker(speakerOfRow(row)), c->freqs, fs, db);
        addResponseDb(mic(micOfRow(row)), c->freqs, fs, db);
        addResponseDb(kPosition, c->freqs, fs, db);
        addResponseDb(kVoicing, c->freqs, fs, db);
        for (int i = 0; i < bins; ++i)
        {
            const double lf = std::log2(std::max(c->freqs[(size_t) i], 20.0));
            const double rip = interpClamped(lf, knots.data(), kRipple[speakerOfRow(row) * kMics + micOfRow(row)], 60);
            const double weight = std::clamp((lf - std::log2(1500.0)) / 2.0, 0.0, 1.0);
            db[(size_t) i] += 1.5 * rip * weight * 1.5; // the table is already divided by max |vals|
        }
    }
    c->refPositionDb.assign((size_t) bins, 0.0);
    addResponseDb(positionStages(25.0), c->freqs, fs, c->refPositionDb);
    lastCache = c;
    return c;
}

std::vector<double> CabIrModel::make(CabPoint p, double fs)
{
    p = clamp(p);
    const auto c = cacheFor(fs);
    const int bins = kFftSize / 2 + 1;
    const bool pair = p.rowB >= 0;
    const int r0 = pair ? (int) p.row : (int) std::floor(p.row), r1 = pair ? p.rowB : std::min(r0 + 1, kRows - 1);
    const double t = pair ? p.t : p.row - r0;
    std::vector<double> db((size_t) bins, 0.0);
    addResponseDb(positionStages(p.mm), c->freqs, fs, db);
    if (pair && p.mmB != p.mm) // two positions: each row at its own one, blended in dB
    {
        std::vector<double> dbB((size_t) bins, 0.0);
        addResponseDb(positionStages(p.mmB), c->freqs, fs, dbB);
        for (int i = 0; i < bins; ++i) db[(size_t) i] = (1.0 - t) * db[(size_t) i] + t * dbB[(size_t) i];
    }
    for (int i = 0; i < bins; ++i)
    {
        const auto k = (size_t) i;
        db[k] += (1.0 - t) * c->rowDb[(size_t) r0][k] + t * c->rowDb[(size_t) r1][k] - c->refPositionDb[k];
        if (c->freqs[k] > 20000.0) db[k] -= 40.0;
    }
    // minimum phase (real cepstrum, folded), as make_irs.py
    std::vector<std::complex<double>> a((size_t) kFftSize);
    for (int i = 0; i < bins; ++i)
        a[(size_t) i] = std::log(std::max(std::pow(10.0, db[(size_t) i] / 20.0), 1e-9));
    for (int i = bins; i < kFftSize; ++i) a[(size_t) i] = a[(size_t) (kFftSize - i)];
    CaptureAnalyzer::fft(a, true);
    for (int i = 0; i < kFftSize; ++i)
    {
        const double cep = a[(size_t) i].real();
        const double w = i == 0 || i == kFftSize / 2 ? 1.0 : i < kFftSize / 2 ? 2.0 : 0.0;
        a[(size_t) i] = cep * w;
    }
    CaptureAnalyzer::fft(a, false);
    for (auto& v : a) v = std::exp(v);
    CaptureAnalyzer::fft(a, true);
    std::vector<double> ir((size_t) kIrLength);
    for (int i = 0; i < kIrLength; ++i) ir[(size_t) i] = a[(size_t) i].real();
    const int fade = 256; // np.hanning(512)[256:]
    for (int i = 0; i < fade; ++i)
        ir[(size_t) (kIrLength - fade + i)] *= 0.5 - 0.5 * std::cos(2.0 * kPi * (fade + i) / (2.0 * fade - 1.0));
    return ir;
}

// The original set's level: each IR at unit energy, then one common gain so the loudest peak of the original 144
// (25 .. 100 mm) is -1 dBFS - the same gain also for 0 .. 20 mm (added 0.9.31), so the original files stay as they were.
double CabIrModel::exportGain(double rate)
{
    static std::mutex m;
    static std::map<double, double> cache;
    {
        std::lock_guard<std::mutex> l(m);
        if (auto it = cache.find(rate); it != cache.end()) return it->second;
    }
    double peak = 0.0;
    for (int row = 0; row < kRows; ++row)
        for (double mm = kSetMinMm; mm <= kMaxMm + 1e-9; mm += kStepMm)
        {
            const auto ir = make({ (double) row, mm }, rate);
            double e = 0.0, pk = 0.0;
            for (double v : ir) { e += v * v; pk = std::max(pk, std::abs(v)); }
            peak = std::max(peak, pk / std::sqrt(e));
        }
    const double g = std::pow(10.0, -1.0 / 20.0) / peak;
    std::lock_guard<std::mutex> l(m);
    cache[rate] = g;
    return g;
}

} // namespace ampsurd
