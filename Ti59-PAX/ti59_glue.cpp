// ti59_glue.cpp — tenke C API nad jadrem Calc-U-59 (tinue/Calc-U, GPL-3.0) pro PAX frontend ti59.c.
// Jadro: products/calc-u-59/core TI59Machine + TMC0501 + ROM + RAM + SolidStateRomModule (beze zmen).
// Logika podle core/TIMachine.cpp: klavesy (TIKeys.hpp), takty (32 na vahu instrukce), obnova RAM az po startu
// firmwaru (scanLoop z TIRomRanges.hpp), segmenty displeje (TISegments.hpp), modul a jeho zapojeni.
#include "TI59Machine.hpp"
#include "SolidStateRomModule.hpp"
#include "TIRomRanges.hpp"
#include "PrinterPinOut.hpp"
#include <cstring>
#include <new>

extern "C" {
extern const unsigned short ti59_rom[6144], ti58c_rom[6144];
extern const unsigned char ti59_const[1024], ti58c_const[1024];
extern const int ti_nmod;
extern const unsigned char *const ti_mod_data[];
}

namespace {
TI59Machine *g_m = nullptr;
SolidStateRomModule *g_mod = nullptr;
MachineVariant g_var = MachineVariant::TI59;
long g_rate = 455000;
long g_debt = 0;                         // takty dluzne z minula (instrukce nekonci presne na hranici)
bool g_restore = false;
unsigned char g_rram[120 * 16];
int g_rpart = 0;
constexpr int kLineBits[6] = {0, 1, 2, 3, 5, 6};   // TIKeys.hpp kTIKeyLineBits
constexpr int kTicksPerWeight = 32;
const uint8_t kDigitSeg[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
uint8_t segmentsFor(uint8_t digit, uint8_t ctrl, bool suppressed){
    if (suppressed) return 0;
    switch (ctrl){
        case 0: case 1: case 8: case 9: return kDigitSeg[(digit & 0xF) % 10];
        case 2: return 0x22;            // "
        case 4: return 0x20;            // '
        case 5: return 0x63;            // stupen
        case 6: return 0x40;            // minus
        default: return 0;
    }
}
}

// ======================= tiskarna PC-100C =======================
// Protokol podle core/PC100C.cpp (Calc-U): 20znakovy buffer plneny zprava, mnemotechniky funkci, PRT.GO tiskne
// radek (Busy 4165 instrukci), PRT.FEED pul radku (1370), KP na D0 = tiskarna pritomna, TRACE na D15.
// Misto papiru na obrazovce jde hotovy radek (20 kodu znaku, zleva) do fronty pro termotiskarnu PAXu.
extern "C" const unsigned char ti_prn_font[64][7] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},  // 00: space
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},  // 01: 0
    {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},  // 02: 1
    {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F},  // 03: 2
    {0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E},  // 04: 3
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02},  // 05: 4
    {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},  // 06: 5
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E},  // 07: 6
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},  // 10: 7
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E},  // 11: 8
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},  // 12: 9
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11},  // 13: A
    {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E},  // 14: B
    {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E},  // 15: C
    {0x1E, 0x09, 0x09, 0x09, 0x09, 0x09, 0x1E},  // 16: D
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F},  // 17: E
    {0x00, 0x00, 0x00, 0x0F, 0x00, 0x00, 0x00},  // 20: -
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10},  // 21: F
    {0x0E, 0x11, 0x10, 0x10, 0x13, 0x11, 0x0F},  // 22: G
    {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11},  // 23: H
    {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E},  // 24: I
    {0x01, 0x01, 0x01, 0x01, 0x01, 0x11, 0x0E},  // 25: J
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11},  // 26: K
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F},  // 27: L
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11},  // 30: M
    {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11},  // 31: N
    {0x1F, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1F},  // 32: O
    {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10},  // 33: P
    {0x0E, 0x11, 0x11, 0x11, 0x15, 0x13, 0x0F},  // 34: Q
    {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11},  // 35: R
    {0x0E, 0x11, 0x10, 0x0E, 0x01, 0x11, 0x0E},  // 36: S
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},  // 37: T
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18},  // 40: .
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},  // 41: U
    {0x11, 0x11, 0x11, 0x0A, 0x0A, 0x04, 0x04},  // 42: V
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A},  // 43: W
    {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11},  // 44: X
    {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04},  // 45: Y
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F},  // 46: Z
    {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00},  // 47: +
    {0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x00},  // 50: x(mul)
    {0x00, 0x0A, 0x04, 0x1F, 0x04, 0x0A, 0x00},  // 51: *
    {0x0F, 0x08, 0x08, 0x08, 0x08, 0x18, 0x08},  // 52: Square Root
    {0x00, 0x01, 0x0E, 0x1A, 0x0A, 0x0A, 0x0A},  // 53: Pi
    {0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0E},  // 54: e
    {0x01, 0x02, 0x04, 0x04, 0x04, 0x02, 0x01},  // 55: (
    {0x04, 0x02, 0x01, 0x01, 0x01, 0x02, 0x04},  // 56: )
    {0x00, 0x00, 0x00, 0x18, 0x18, 0x08, 0x10},  // 57: ,
    {0x04, 0x0E, 0x15, 0x04, 0x04, 0x04, 0x04},  // 60: up attow
    {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03},  // 61: %
    {0x04, 0x06, 0x04, 0x00, 0x04, 0x0C, 0x04},  // 62: Exchange
    {0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00},  // 63: /
    {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00},  // 64: =
    {0x06, 0x06, 0x06, 0x00, 0x00, 0x00, 0x00},  // 65: "
    {0x11, 0x0A, 0x04, 0x0A, 0x11, 0x00, 0x00},  // 66: x lifted
    {0x1F, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11},  // 67: x overline
    {0x1C, 0x02, 0x0C, 0x10, 0x1E, 0x00, 0x00},  // 70: Squared
    {0x0E, 0x11, 0x11, 0x02, 0x04, 0x00, 0x04},  // 71: ?
    {0x00, 0x04, 0x00, 0x1F, 0x00, 0x04, 0x00},  // 72: div
    {0x04, 0x0A, 0x0A, 0x0A, 0x04, 0x00, 0x04},  // 73: !
    {0x1F, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x1F},  // 74: ||
    {0x00, 0x00, 0x00, 0x00, 0x04, 0x0A, 0x15},  // 75: tri-up
    {0x1F, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A},  // 76: Capital pi
    {0x1F, 0x08, 0x04, 0x02, 0x04, 0x08, 0x1F},  // 77: Sigma
};
namespace {
// ASCII znaky sady tiskarny (kCharacters z PC100CPaper.cpp, jen jednoznakove ASCII) -> kod
const char kPrnAscii[64] = { ' ','0','1','2','3','4','5','6','7','8','9','A','B','C','D','E',
    '-','F','G','H','I','J','K','L','M','N','O','P','Q','R','S','T', '.','U','V','W','X','Y','Z','+','x','*',0,0,'e','(',')',',',
    0,'%',0,'/','=','\'',0,0,0,'?',0,'!',0,0,0,0 };
uint8_t prnCharToCode(char c){ for (int i = 0; i < 64; i++) if (kPrnAscii[i] == c) return (uint8_t)i; return 0; }
const struct { uint8_t code; char str[4]; } PRN_STR[] = {
    {0x00,"   "},{0x11," = "},{0x12," - "},{0x13," + "},{0x16," / "},{0x17," x "},{0x1A,"xsY"},{0x1B,"Y^x"},
    {0x21,"CLR"},{0x22,"INV"},{0x23,"DPT"},{0x26,"CE "},{0x27,"+/-"},{0x2D,"EE "},{0x31,"e^x"},{0x33,"x^2"},
    {0x36,"1/x"},{0x3C,"sX "},{0x3D,"X_Y"},{0x51,"LNX"},{0x53,"PRM"},{0x54," % "},{0x56,"COS"},{0x57,"SIN"},
    {0x5D,"TAN"},{0x61,"SUM"},{0x66,"STO"},{0x67,"pi "},{0x68,"RCL"},{0x69,"S+ "},{0x70,"ERR"},{0x71," { "},
    {0x72," ) "},{0x73,"LRN"},{0x74,"RUN"},{0x76,"HLT"},{0x78,"STP"},{0x7A,"GTO"},{0x7C,"IF "},{0x00,""} };
struct PrnLine { uint8_t type; uint8_t codes[20]; };       // type 1 = radek textu, 2 = posun papiru
class PaxPrinter final : public PrinterPinOut {
public:
    bool trace = false;
    uint8_t d12 = 0;                                       // PRINT (bit 2) a ADV (bit 0) na tiskarne
    PrnLine q[64]; int qh = 0, qt = 0;
    void instructionCycle() override { if (busy_ > 0 && --busy_ == 0 && pending_) push(1, pend_); }
    bool busy() const override { return busy_ > 0; }
    uint8_t keyLines(PrinterPad p) const override {
        switch (p){ case PrinterPad::D0: return 1u << 2; case PrinterPad::D12: return d12; case PrinterPad::D15: return trace ? (1u << 2) : 0; }
        return 0;
    }
    void word(PrinterWord w, uint16_t kr) override {
        switch (w){
            case PrinterWord::Out:
                if (ready_){ uint8_t slot = ptr_ % 20; buf_[slot] = (kr >> 4) & 0x3F; ptr_ = slot + 1; }
                break;
            case PrinterWord::Func:
                if (ready_){
                    uint8_t code = (kr >> 4) & 0x7F;
                    for (int i = 0; PRN_STR[i].str[0]; i++) if (code == PRN_STR[i].code){
                        for (int k = 3; k > 0;){ --k; uint8_t slot = ptr_ % 20; buf_[slot] = prnCharToCode(PRN_STR[i].str[k]); ptr_ = slot + 1; }
                        break;
                    }
                }
                break;
            case PrinterWord::Clear: std::memset(buf_, 0, sizeof buf_); ptr_ = 0; ready_ = true; break;
            case PrinterWord::Step: if (ready_){ uint8_t slot = ptr_ % 20; buf_[slot] = 0; ptr_ = slot + 1; } break;
            case PrinterWord::Go:
                if (ready_){
                    if (busy_ > 0 && pending_){ push(1, pend_); break; }     // GO behem tisku: probihajici skonci, novy se ignoruje
                    for (int i = 19; i >= 0; --i) pend_[19 - i] = buf_[i];
                    pending_ = true; busy_ = 4165;
                }
                break;
            case PrinterWord::Feed:
                if (pending_) push(1, pend_);
                { uint8_t z[20] = {0}; push(2, z); }
                busy_ = 1370;
                break;
        }
    }
    void operation(){ std::memset(buf_, 0, sizeof buf_); ptr_ = 0; ready_ = false; if (pending_) push(1, pend_); busy_ = 0; d12 = 0; }
private:
    void push(uint8_t type, const uint8_t *c){
        if (type == 1) pending_ = false;                  // radek dotisknut
        int n = (qh + 1) & 63; if (n == qt) return;      // fronta plna
        q[qh].type = type; std::memcpy(q[qh].codes, c, 20); qh = n;
    }
    uint8_t buf_[20]{}, pend_[20]{}, ptr_ = 0;
    bool ready_ = false, pending_ = false;
    uint32_t busy_ = 0;
};
PaxPrinter *g_prn = nullptr;
}

extern "C" {

// variant: 0 TI-59, 1 TI-58, 2 TI-58C; module: index do ti_mod_data, -1 = zadny
int ti_init(int variant, int module){
    delete g_m; g_m = nullptr;
    delete g_mod; g_mod = nullptr;
    g_var = variant == 2 ? MachineVariant::TI58C : variant == 1 ? MachineVariant::TI58 : MachineVariant::TI59;
    g_rate = variant == 2 ? 394000 : variant == 1 ? 384000 : 455000;
    g_m = new (std::nothrow) TI59Machine(g_var);
    if (!g_m) return 0;
    if (g_var == MachineVariant::TI58C){ g_m->loadROM(ti58c_rom, 6144); g_m->loadConstants(ti58c_const, 1024); }
    else { g_m->loadROM(ti59_rom, 6144); g_m->loadConstants(ti59_const, 1024); }
    static const unsigned char zero[120 * 16] = {0};
    g_m->deserialiseRAM(zero);
    if (module >= 0 && module < ti_nmod) g_mod = new (std::nothrow) SolidStateRomModule(ti_mod_data[module], SolidStateRomModule::kBytes);
    const uint8_t d0 = hasConstantMemory(g_var) ? 10 : 0;
    g_m->wire(TiConnectors{g_prn, d0, g_mod});
    g_m->reset();
    g_debt = 0; g_restore = false;
    return 1;
}
long ti_rate(void){ return g_rate; }
// Reset (jako tlacitko/vypinac): firmware pri startu maze RAM -> obsah RAM se po startu vrati
void ti_reset(int keep_memory){
    if (!g_m) return;
    if (keep_memory && !g_restore){ g_m->serialiseRAM(g_rram); g_rpart = g_m->partitionProgramRegs(); g_restore = true; }
    g_m->reset();
    if (g_mod) g_mod->operation();
    if (g_prn) g_prn->operation();
}
int ti_key_ready(void){ return g_m && !g_restore && romRanges(g_var).scanLoop.contains(g_m->pc()); }
// emulace `ticks` taktu (455 kHz u TI-59)
void ti_run(long ticks){
    if (!g_m) return;
    const PcRange scan = romRanges(g_var).scanLoop;
    long want = ticks - g_debt, done = 0;
    while (done < want){
        uint32_t r = g_m->step();
        done += (long)(r & TI59Machine::kWeightMask) * kTicksPerWeight;
        if (g_restore && scan.contains(g_m->pc())){
            g_m->deserialiseRAM(g_rram);
            g_m->setPartitionProgramRegs(g_rpart);
            g_restore = false;
        }
    }
    g_debt = done - want;
}
// klavesa: radek 1-9 (shora), sloupec 1-5 (zleva) = kod klavesy radek*10+sloupec
void ti_key(int row, int col, int down){
    if (!g_m || row < 1 || row > 9 || col < 1 || col > 5) return;
    if (down) g_m->pressKey(kLineBits[col], row); else g_m->releaseKey(kLineBits[col], row);
}
// displej: index 0 = vpravo. seg: bity A-G (0x01 = A nahore ... 0x40 = G stred), dp 0/1, jas 0..255
void ti_display(unsigned char seg[12], unsigned char dp[12], unsigned char bright[12]){
    if (!g_m) return;
    DisplaySnapshot d = g_m->takeDisplay();
    for (int i = 0; i < 12; i++){
        seg[i] = segmentsFor(d.digits[i], d.ctrl[i], (d.suppressedMask >> i) & 1u);
        dp[i] = d.dpDuty[i] > 0.5f;            // stredni stridu: zbytky z predchozich snimku nesviti
        float b = d.digitDuty[i]; if (b < 0) b = 0; if (b > 1) b = 1;
        bright[i] = (unsigned char)(b * 255);
    }
}
// pamet programu a registru (120 x 16 nibble) + deleni (Op 17) - pro ulozeni mezi spustenimi
void ti_ram_get(unsigned char *buf, int *part){ if (!g_m) return; g_m->serialiseRAM(buf); *part = g_m->partitionProgramRegs(); }
// vratit po startu firmwaru (jako TIMachine::reset s m_restore)
void ti_ram_restore(const unsigned char *buf, int part){ std::memcpy(g_rram, buf, sizeof g_rram); g_rpart = part; g_restore = true; }
// tiskarna: pripojit / odpojit (pred ti_init nebo za behu), TRACE, tlacitka PRINT / ADV na tiskarne
void ti_printer(int on){
    if (on && !g_prn) g_prn = new (std::nothrow) PaxPrinter();
    else if (!on && g_prn){ delete g_prn; g_prn = nullptr; }
    if (g_m) g_m->wire(TiConnectors{g_prn, (uint8_t)(hasConstantMemory(g_var) ? 10 : 0), g_mod});
}
void ti_printer_trace(int on){ if (g_prn) g_prn->trace = on != 0; }
void ti_printer_button(int adv, int down){ if (!g_prn) return; uint8_t bit = adv ? 1 : 4; g_prn->d12 = down ? (g_prn->d12 | bit) : (g_prn->d12 & ~bit); }
// dalsi vytisteny radek: 1 = text (codes[20] zleva, znaky viz ti_prn_font), 2 = posun papiru, 0 = nic
int ti_printer_take(unsigned char codes[20]){
    if (!g_prn || g_prn->qt == g_prn->qh) return 0;
    PrnLine &l = g_prn->q[g_prn->qt]; std::memcpy(codes, l.codes, 20); int t = l.type;
    g_prn->qt = (g_prn->qt + 1) & 63;
    return t;
}
int ti_running_program(void){ return g_m && (g_m->snapshotCPU().fB & 1); }

}
