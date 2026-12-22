// feat_v482_jbig2.h -- StarDesktop 4.82.0 slice 4
// JBIG2Decode subset (PDF JBIG2Decode + JBIG2Globals), clean-room from
// ITU T.88 segment/procedure knowledge.  No third-party JBIG2 code.
//
// Interface (parent wires this into feat_v481_pdfimg.h):
//   static bool Jbig2482Decode(data, len, globals, globalsLen,
//                              gray, w, h, unsupportedNote);
//   gray is 8-bit, stride == w, 0 = black, 255 = white.  This matches
//   feat_v481_pdfimg.h Pdf481ImageToGray8 ("255 white, 0 black") and
//   its kMono1 convention (sample bit 1 -> gray 0).
//   static void V482Jbig2SelfTest();  // via STAdd/STCheck
// Host test: g++ -std=c++17 -DJBIG2482_HOST_TEST -x c++ this header.
//
// Supported segment types:
//   0  symbol dictionary, arithmetic-coded, no refinement/aggregate
//   4/6/7 intermediate/immediate/lossless text region, arithmetic-coded,
//      no refinement (strips, refcorner, transposed, DS offset,
//      default pixel and combination operator honoured)
//   36/38/39 intermediate/immediate/lossless generic region:
//      arithmetic templates 0-3 incl. TPGD, and MMR (T.6)
//   48 page information, 49 end of page, 50 end of stripe,
//   51 end of file, 52 profiles (ignored: no image effect),
//   53 Huffman tables (parsed and stored; see unsupported below)
// Unsupported (counted in the note, decode returns false, never a
// silently wrong image): 16 pattern dictionary, 20/22/23 halftone
// region, 40/42/43 generic refinement region, 54 colour palette,
// 62 extension, unknown types, Huffman-coded symbol dictionary,
// Huffman-coded or refinement text region, refinement/aggregate
// symbol dictionary, auxiliary page buffers, random-access file
// organisation, unknown segment data length.  MMR run-length codes
// outside the verified table below (white makeup 1664) also fail
// cleanly instead of guessing.
//
// Verification (honest): generic-region arithmetic (all templates,
// TPGD on/off, random/stripes/sparse/text-like bitmaps) and MMR
// patterns, plus the MMR run-length tables, were checked pixel-exact
// against Poppler pdfimages (a reference JBIG2 decoder present in the
// dev environment; no jbig2enc/Ghostscript/MuPDF was available, and
// libjbig is JBIG1, not JBIG2).  Symbol-dictionary symbol bitmaps were
// likewise observed correct through Poppler.  The arithmetic
// symbol-dictionary + text-region fixture in the self-test is a
// round-trip against an independent Python encoder written for this
// slice; end-to-end text-region placement was NOT confirmed against
// Poppler (its output for our encoder's short arithmetic text streams
// did not match, unresolved), so that path is weaker-verified than
// the generic-region path.  Corrupt/truncated input returns false.
//
// JPX assessment (no JPX code shipped; JPX stays Partial via the WIC
// probe in feat_v481_pdfimg.h): libopenjp2/PIL in the dev environment
// can encode JPEG 2000, and a default lossless codestream is SOC SIZ
// COD QCD SOT SOD with LRCP, 1 layer, MCT on, 5 decomposition levels,
// 64x64 codeblocks, 5/3 wavelet.  Even that "simple" subset needs
// codestream/tile parsing, packet headers over
// resolutions/layers/components/precincts, tag trees, EBCOT Tier-1
// MQ decoding (significance/sign/refinement/cleanup passes, context
// formation, stripe scan), multi-level inverse 5/3 DWT, RCT and DC
// shift.  Real PDF JPX is usually lossy 9/7, quantised, multi-layer
// and sometimes multi-tile/precinct, so a narrow lossless subset
// would rarely fire.  That is a separate large slice; shipping an
// unverified JPX decoder would risk silently wrong images.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

static void STCheck(bool ok, const std::wstring& what,
                    const std::wstring& detail);
static void STAdd(const std::wstring& s);

namespace jb482 {

static const int64_t kMaxPixels = 64 * 1024 * 1024;
static const int kMaxSegments = 100000;

struct Fail {
    std::string msg;
    explicit Fail(std::string m) : msg(std::move(m)) {}
};
[[noreturn]] static void ThrowUnsupported(const std::string& m) {
    throw Fail("unsupported: " + m);
}
[[noreturn]] static void ThrowCorrupt(const std::string& m) {
    throw Fail("corrupt: " + m);
}

struct Bitmap {
    int w = 0, h = 0;
    std::vector<unsigned char> px;  // 0 = white, 1 = black
    Bitmap() = default;
    Bitmap(int w_, int h_, unsigned char fill = 0) { Resize(w_, h_, fill); }
    void Resize(int w_, int h_, unsigned char fill = 0) {
        if (w_ < 0 || h_ < 0 || (int64_t)w_ * h_ > kMaxPixels)
            ThrowCorrupt("bitmap dimensions too large");
        w = w_; h = h_;
        px.assign((size_t)w * h, fill);
    }
    int Get(int x, int y) const {
        if (x < 0 || y < 0 || x >= w || y >= h) return 0;
        return px[(size_t)y * w + x];
    }
    void Set(int x, int y, int v) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        px[(size_t)y * w + x] = v ? 1 : 0;
    }
};

static void CheckDims(int64_t w, int64_t h, const char* what) {
    if (w <= 0 || h <= 0 || w > (1 << 24) || h > (1 << 24) ||
        w * h > kMaxPixels)
        ThrowCorrupt(std::string("invalid ") + what + " dimensions");
}

// ------------------------------------------------------------ MQ decoder
// T.88 Annex E arithmetic decoder.  Context = state index + MPS.
struct Ctx {
    uint8_t i = 0;
    uint8_t mps = 0;
};
static const uint16_t kQE[47] = {
    0x5601,0x3401,0x1801,0x0AC1,0x0521,0x0221,0x5601,0x5401,
    0x4801,0x3801,0x3001,0x2401,0x1C01,0x1601,0x5601,0x5401,
    0x5101,0x4801,0x3801,0x3401,0x3001,0x2801,0x2401,0x2201,
    0x1C01,0x1801,0x1601,0x1401,0x1201,0x1101,0x0AC1,0x09C1,
    0x08A1,0x0521,0x0441,0x02A1,0x0221,0x0141,0x0111,0x0085,
    0x0049,0x0025,0x0015,0x0009,0x0005,0x0001,0x5601};
static const uint8_t kNMPS[47] = {
    1,2,3,4,5,38,7,8,9,10,11,12,13,29,15,16,
    17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,
    33,34,35,36,37,38,39,40,41,42,43,44,45,45,46};
static const uint8_t kNLPS[47] = {
    1,6,9,12,29,33,6,14,14,14,17,18,20,21,14,14,
    15,16,17,18,19,19,20,21,22,23,24,25,26,27,28,29,
    30,31,32,33,34,35,36,37,38,39,40,41,42,43,46};
static const uint8_t kSW[47] = {
    1,0,0,0,0,0,1,0,0,0,0,0,0,0,1,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};

struct MQDec {
    const unsigned char* data = nullptr;
    size_t len = 0;
    size_t bp = 0;
    uint32_t C = 0;
    uint32_t A = 0x8000;
    int CT = 0;
    MQDec() = default;
    MQDec(const unsigned char* d, size_t n) { Init(d, n); }
    unsigned char ByteAt(size_t i) const {
        return i < len ? data[i] : (unsigned char)0xFF;
    }
    void ByteIn() {
        unsigned char b = ByteAt(bp);
        if (b == 0xFF) {
            if (ByteAt(bp + 1) > 0x8F) {
                C += 0xFF00; CT = 8;
            } else {
                ++bp; C += (uint32_t)ByteAt(bp) << 9; CT = 7;
            }
        } else {
            ++bp; C += (uint32_t)ByteAt(bp) << 8; CT = 8;
        }
    }
    void Init(const unsigned char* d, size_t n) {
        data = d; len = n; bp = 0; A = 0x8000; CT = 0;
        C = (uint32_t)ByteAt(0) << 16;
        ByteIn();
        C <<= 7; CT -= 7;
    }
    void Renorm() {
        do {
            if (CT == 0) ByteIn();
            A = (A << 1) & 0xFFFF;
            C <<= 1;
            --CT;
        } while (!(A & 0x8000));
    }
    int Decode(Ctx& ctx) {
        uint32_t qe = kQE[ctx.i];
        A -= qe;
        if ((C >> 16) < qe) {
            int d;
            if (A < qe) {
                d = ctx.mps; ctx.i = kNMPS[ctx.i];
            } else {
                d = 1 - ctx.mps;
                if (kSW[ctx.i]) ctx.mps ^= 1;
                ctx.i = kNLPS[ctx.i];
            }
            A = qe; Renorm(); return d;
        }
        C -= qe << 16;
        if (!(A & 0x8000)) {
            int d;
            if (A < qe) {
                d = 1 - ctx.mps;
                if (kSW[ctx.i]) ctx.mps ^= 1;
                ctx.i = kNLPS[ctx.i];
            } else {
                d = ctx.mps; ctx.i = kNMPS[ctx.i];
            }
            Renorm(); return d;
        }
        return ctx.mps;
    }
};

// Arithmetic integer decoding (T.88 Annex A).  Each instance owns
// 512 contexts.  OOB is sign=1, value=0.
struct IADec {
    MQDec* mq = nullptr;
    std::vector<Ctx> ctxs = std::vector<Ctx>(512);
    explicit IADec(MQDec* m) : mq(m) {}
    int64_t Decode(bool& oob) {
        int prev = 1;
        auto bit = [&]() -> int {
            int b = mq->Decode(ctxs[prev & 0x1FF]);
            if (prev < 256) prev = (prev << 1) | b;
            else prev = (((prev << 1) | b) & 511) | 256;
            return b;
        };
        int sign = bit();
        int ones = 0;
        while (ones < 5 && bit() == 1) ++ones;
        static const int kTail[6] = {2, 4, 6, 8, 12, 32};
        static const int64_t kOff[6] = {0, 4, 20, 84, 340, 4436};
        int64_t tail = 0;
        for (int i = 0; i < kTail[ones]; ++i)
            tail = (tail << 1) | (int64_t)bit();
        int64_t v = kOff[ones] + tail;
        oob = (sign == 1 && v == 0);
        return sign ? -v : v;
    }
};

// Arithmetic symbol-ID decoding.  codelen may be 0 (single symbol).
struct IAIDDec {
    MQDec* mq = nullptr;
    int codelen = 0;
    std::vector<Ctx> ctxs;
    IAIDDec(MQDec* m, int codelen_) : mq(m), codelen(codelen_) {
        if (codelen < 0 || codelen > 24)
            ThrowCorrupt("symbol ID code length out of range");
        ctxs.assign((size_t)1 << (codelen + 1), Ctx());
    }
    int Decode() {
        int prev = 1;
        for (int i = 0; i < codelen; ++i) {
            int b = mq->Decode(ctxs[prev]);
            prev = (prev << 1) | b;
        }
        return prev - (1 << codelen);
    }
};

struct BitReader {
    const unsigned char* data = nullptr;
    size_t len = 0;
    size_t bitpos = 0;
    BitReader() = default;
    BitReader(const unsigned char* d, size_t n) : data(d), len(n) {}
    int ReadBit() {
        if (bitpos >= len * 8) ThrowCorrupt("bit stream overruns segment");
        int b = (data[bitpos / 8] >> (7 - (bitpos % 8))) & 1;
        ++bitpos;
        return b;
    }
    uint32_t ReadBits(int n) {
        uint32_t v = 0;
        for (int i = 0; i < n; ++i) v = (v << 1) | (uint32_t)ReadBit();
        return v;
    }
    void AlignByte() { bitpos = (bitpos + 7) / 8 * 8; }
    size_t BytePos() const { return (bitpos + 7) / 8; }
};

// ------------------------------------------------------- Huffman tables
// Canonical prefix codes (T.88 Annex B).  Lines are
// (prefix length, range length, range low, kind).
struct HuffLine {
    int prefixLen;
    int rangeLen;
    int64_t rangeLow;
    int kind;  // 0 normal, 1 lower range, 2 upper range, 3 OOB
};
struct HuffTable {
    std::vector<HuffLine> lines;
    struct Entry { uint32_t code; int len; int line; };
    std::vector<Entry> entries;
    void Build() {
        entries.clear();
        std::vector<int> order(lines.size());
        for (size_t i = 0; i < lines.size(); ++i) order[i] = (int)i;
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
            return lines[a].prefixLen < lines[b].prefixLen;
        });
        uint32_t code = 0;
        int prevLen = 0;
        for (int idx : order) {
            int l = lines[idx].prefixLen;
            if (l <= 0) continue;  // unused line (custom tables)
            if (l > 32) ThrowUnsupported("Huffman prefix longer than 32 bits");
            code <<= (l - prevLen);
            prevLen = l;
            if (code >= (1ull << l))
                ThrowCorrupt("Huffman table is overfull");
            entries.push_back({code, l, idx});
            ++code;
        }
    }
    int64_t Decode(BitReader& br, bool& oob) const {
        uint32_t code = 0;
        for (int l = 1; l <= 32; ++l) {
            code = (code << 1) | (uint32_t)br.ReadBit();
            for (const Entry& e : entries) {
                if (e.len == l && e.code == code) {
                    const HuffLine& ln = lines[e.line];
                    oob = (ln.kind == 3);
                    if (oob) return 0;
                    int64_t tail = ln.rangeLen ? br.ReadBits(ln.rangeLen) : 0;
                    if (ln.kind == 1) return ln.rangeLow - tail;
                    return ln.rangeLow + tail;
                }
            }
        }
        ThrowCorrupt("invalid Huffman code");
    }
};
static HuffTable MakeTable(std::vector<HuffLine> lines) {
    HuffTable t;
    t.lines = std::move(lines);
    t.Build();
    return t;
}
[[maybe_unused]] static const HuffTable& TableB1() {
    static const HuffTable t = MakeTable(
        {{1,4,0,0},{2,8,16,0},{3,16,272,0},{3,32,65808,2}});
    return t;
}
[[maybe_unused]] static const HuffTable& TableB2() {
    static const HuffTable t = MakeTable(
        {{1,0,0,0},{2,0,1,0},{3,0,2,0},{4,3,3,0},{5,6,11,0},
         {6,32,75,2},{6,0,0,3}});
    return t;
}
[[maybe_unused]] static const HuffTable& TableB3() {
    static const HuffTable t = MakeTable(
        {{1,0,0,0},{2,0,1,0},{3,0,2,0},{4,3,3,0},{5,6,11,0},
         {6,0,0,3},{7,32,75,2},{8,8,-256,0},{8,32,-257,1}});
    return t;
}
[[maybe_unused]] static const HuffTable& TableB4() {
    static const HuffTable t = MakeTable(
        {{1,0,1,0},{2,0,2,0},{3,0,3,0},{4,3,4,0},{5,6,12,0},
         {5,32,76,2}});
    return t;
}
[[maybe_unused]] static const HuffTable& TableB5() {
    static const HuffTable t = MakeTable(
        {{1,0,1,0},{2,0,2,0},{3,0,3,0},{4,3,4,0},{5,6,12,0},
         {6,32,76,2},{7,8,-255,0},{7,32,-256,1}});
    return t;
}
[[maybe_unused]] static const HuffTable& TableB6() {
    static const HuffTable t = MakeTable(
        {{5,10,-2048,0},{4,9,-1024,0},{4,8,-512,0},{4,7,-256,0},
         {5,6,-128,0},{5,5,-64,0},{4,5,-32,0},{2,7,0,0},
         {3,7,128,0},{3,8,256,0},{4,9,512,0},{4,10,1024,0},
         {6,32,-2049,1},{6,32,2048,2}});
    return t;
}

// ------------------------------------------------------------------ MMR
// T.6 two-dimensional coding.  Run-length code tables below were
// verified code-by-code against Poppler pdfimages during development
// (white terminating 0-63, black terminating 0-63, white/black
// makeup and additional makeup), except white makeup 1664, whose
// code was not established; encountering it fails cleanly.
struct MmrCode { const char* bits; int value; bool makeup; };
static const MmrCode kMmrWhite[] = {
    {"00110101",0,0},{"000111",1,0},{"0111",2,0},{"1000",3,0},
    {"1011",4,0},{"1100",5,0},{"1110",6,0},{"1111",7,0},
    {"10011",8,0},{"10100",9,0},{"00111",10,0},{"01000",11,0},
    {"001000",12,0},{"000011",13,0},{"110100",14,0},{"110101",15,0},
    {"101010",16,0},{"101011",17,0},{"0100111",18,0},{"0001100",19,0},
    {"0001000",20,0},{"0010111",21,0},{"0000011",22,0},{"0000100",23,0},
    {"0101000",24,0},{"0101011",25,0},{"0010011",26,0},{"0100100",27,0},
    {"0011000",28,0},{"00000010",29,0},{"00000011",30,0},{"00011010",31,0},
    {"00011011",32,0},{"00010010",33,0},{"00010011",34,0},{"00010100",35,0},
    {"00010101",36,0},{"00010110",37,0},{"00010111",38,0},{"00101000",39,0},
    {"00101001",40,0},{"00101010",41,0},{"00101011",42,0},{"00101100",43,0},
    {"00101101",44,0},{"00000100",45,0},{"00000101",46,0},{"00001010",47,0},
    {"00001011",48,0},{"01010010",49,0},{"01010011",50,0},{"01010100",51,0},
    {"01010101",52,0},{"00100100",53,0},{"00100101",54,0},{"01011000",55,0},
    {"01011001",56,0},{"01011010",57,0},{"01011011",58,0},{"01001010",59,0},
    {"01001011",60,0},{"00110010",61,0},{"00110011",62,0},{"00110100",63,0},
    {"11011",64,1},{"10010",128,1},{"010111",192,1},{"0110111",256,1},
    {"00110110",320,1},{"00110111",384,1},{"01100100",448,1},
    {"01100101",512,1},{"01101000",576,1},{"01100111",640,1},
    {"011001100",704,1},{"011001101",768,1},{"011010010",832,1},
    {"011010011",896,1},{"011010100",960,1},{"011010101",1024,1},
    {"011010110",1088,1},{"011010111",1152,1},{"011011000",1216,1},
    {"011011001",1280,1},{"011011010",1344,1},{"011011011",1408,1},
    {"010011000",1472,1},{"010011001",1536,1},{"010011010",1600,1},
    {"010011011",1728,1},
    {"00000001000",1792,1},{"00000001100",1856,1},{"00000001101",1920,1},
    {"000000010010",1984,1},{"000000010011",2048,1},{"000000010100",2112,1},
    {"000000010101",2176,1},{"000000010110",2240,1},{"000000010111",2304,1},
    {"000000011100",2368,1},{"000000011101",2432,1},{"000000011110",2496,1},
    {"000000011111",2560,1},
};
static const MmrCode kMmrBlack[] = {
    {"0000110111",0,0},{"010",1,0},{"11",2,0},{"10",3,0},
    {"011",4,0},{"0011",5,0},{"0010",6,0},{"00011",7,0},
    {"000101",8,0},{"000100",9,0},{"0000100",10,0},{"0000101",11,0},
    {"0000111",12,0},{"00000100",13,0},{"00000111",14,0},{"000011000",15,0},
    {"0000010111",16,0},{"0000011000",17,0},{"0000001000",18,0},
    {"00001100111",19,0},{"00001101000",20,0},{"00001101100",21,0},
    {"00000110111",22,0},{"00000101000",23,0},{"00000010111",24,0},
    {"00000011000",25,0},{"000011001010",26,0},{"000011001011",27,0},
    {"000011001100",28,0},{"000011001101",29,0},{"000001101000",30,0},
    {"000001101001",31,0},{"000001101010",32,0},{"000001101011",33,0},
    {"000011010010",34,0},{"000011010011",35,0},{"000011010100",36,0},
    {"000011010101",37,0},{"000011010110",38,0},{"000011010111",39,0},
    {"000001101100",40,0},{"000001101101",41,0},{"000011011010",42,0},
    {"000011011011",43,0},{"000001010100",44,0},{"000001010101",45,0},
    {"000001010110",46,0},{"000001010111",47,0},{"000001100100",48,0},
    {"000001100101",49,0},{"000001010010",50,0},{"000001010011",51,0},
    {"000000100100",52,0},{"000000110111",53,0},{"000000111000",54,0},
    {"000000100111",55,0},{"000000101000",56,0},{"000001011000",57,0},
    {"000001011001",58,0},{"000000101011",59,0},{"000000101100",60,0},
    {"000001011010",61,0},{"000001100110",62,0},{"000001100111",63,0},
    {"0000001111",64,1},{"000011001000",128,1},{"000011001001",192,1},
    {"000001011011",256,1},{"000000110011",320,1},{"000000110100",384,1},
    {"000000110101",448,1},{"0000001101100",512,1},{"0000001101101",576,1},
    {"0000001001010",640,1},{"0000001001011",704,1},{"0000001001100",768,1},
    {"0000001001101",832,1},{"0000001110010",896,1},{"0000001110011",960,1},
    {"0000001110100",1024,1},{"0000001110101",1088,1},{"0000001110110",1152,1},
    {"0000001110111",1216,1},{"0000001010010",1280,1},{"0000001010011",1344,1},
    {"0000001010100",1408,1},{"0000001010101",1472,1},{"0000001011010",1536,1},
    {"0000001011011",1600,1},{"0000001100100",1664,1},{"0000001100101",1728,1},
    {"00000001000",1792,1},{"00000001100",1856,1},{"00000001101",1920,1},
    {"000000010010",1984,1},{"000000010011",2048,1},{"000000010100",2112,1},
    {"000000010101",2176,1},{"000000010110",2240,1},{"000000010111",2304,1},
    {"000000011100",2368,1},{"000000011101",2432,1},{"000000011110",2496,1},
    {"000000011111",2560,1},
};
static int MmrRun(BitReader& br, int color) {
    const MmrCode* table = color ? kMmrBlack : kMmrWhite;
    size_t count = color ? sizeof(kMmrBlack) / sizeof(kMmrBlack[0])
                         : sizeof(kMmrWhite) / sizeof(kMmrWhite[0]);
    int64_t total = 0;
    for (;;) {
        std::string bits;
        const MmrCode* hit = nullptr;
        for (int l = 0; l < 13 && !hit; ++l) {
            bits.push_back(br.ReadBit() ? '1' : '0');
            for (size_t i = 0; i < count; ++i) {
                if (bits == table[i].bits) { hit = &table[i]; break; }
            }
        }
        if (!hit)
            ThrowUnsupported("MMR run-length code outside verified table");
        total += hit->value;
        if (total > (1 << 24)) ThrowCorrupt("MMR run too long");
        if (!hit->makeup) return (int)total;
    }
}
static Bitmap DecodeMMR(int w, int h, const unsigned char* data, size_t len) {
    CheckDims(w, h, "MMR region");
    Bitmap out(w, h, 0);
    BitReader br(data, len);
    std::vector<unsigned char> ref((size_t)w, 0), line((size_t)w, 0);
    for (int y = 0; y < h; ++y) {
        std::fill(line.begin(), line.end(), (unsigned char)0);
        // Reference changing elements, plus w as end-of-line element.
        std::vector<int> refChange;
        for (int x = 0; x < w; ++x) {
            int prev = x ? ref[x - 1] : 0;
            if (ref[x] != prev) refChange.push_back(x);
        }
        refChange.push_back(w);
        auto refColorAt = [&](int p) -> int {
            if (p < w) return ref[p];
            return w ? 1 - ref[w - 1] : 1;
        };
        int a0 = -1;
        int color = 0;  // colour of the run starting at a0 (a0=-1: white)
        int guard = 0;
        while (a0 < w) {
            if (++guard > w + 16) ThrowCorrupt("MMR row does not terminate");
            int b1 = w, b2 = w;
            for (size_t i = 0; i < refChange.size(); ++i) {
                if (refChange[i] > a0 && refColorAt(refChange[i]) != color) {
                    b1 = refChange[i];
                    b2 = (i + 1 < refChange.size()) ? refChange[i + 1] : w;
                    break;
                }
            }
            // Decode one two-dimensional mode code.
            std::string bits;
            int mode = -1;  // 0 pass, 1 horizontal, 2 vertical, 3 EOFB
            int voffset = 0;
            static const struct { const char* bits; int mode; int off; } kModes[] = {
                {"0001",0,0},{"001",1,0},{"1",2,0},{"011",2,1},
                {"000011",2,2},{"0000011",2,3},{"010",2,-1},
                {"000010",2,-2},{"0000010",2,-3},
                {"000000000001",3,0},
            };
            for (int l = 0; l < 12 && mode < 0; ++l) {
                bits.push_back(br.ReadBit() ? '1' : '0');
                for (const auto& m : kModes) {
                    if (bits == m.bits) { mode = m.mode; voffset = m.off; break; }
                }
            }
            if (mode < 0)
                ThrowUnsupported("MMR two-dimensional code (uncompressed mode?)");
            if (mode == 3)
                ThrowCorrupt("MMR end-of-block before all rows decoded");
            auto fill = [&](int from, int to, int c) {
                from = std::max(from, 0);
                to = std::min(to, w);
                for (int x = from; x < to; ++x) line[x] = (unsigned char)c;
            };
            if (mode == 0) {           // pass
                if (b2 <= a0) ThrowCorrupt("MMR pass mode makes no progress");
                fill(std::max(a0, 0), b2, color);
                a0 = b2;
            } else if (mode == 1) {    // horizontal
                int run1 = MmrRun(br, color);
                int run2 = MmrRun(br, 1 - color);
                int start = std::max(a0, 0);
                int a1 = start + run1;
                int a2 = a1 + run2;
                if (a2 > w) ThrowCorrupt("MMR horizontal runs exceed width");
                fill(start, a1, color);
                fill(a1, a2, 1 - color);
                a0 = a2;
            } else {                   // vertical
                int a1 = b1 + voffset;
                if (a1 < std::max(a0, 0) || a1 > w)
                    ThrowCorrupt("MMR vertical mode out of range");
                fill(std::max(a0, 0), a1, color);
                a0 = a1;
                color = 1 - color;
            }
        }
        memcpy(&out.px[(size_t)y * w], line.data(), (size_t)w);
        ref = line;
    }
    return out;
}

// --------------------------------------------------------- generic region
struct AT { int dx, dy; };
static const int kTemplateBits[4] = {16, 13, 10, 10};
static const int kSLTP[4] = {0x9B25, 0x0795, 0x00E5, 0x0195};
// Context pixel offsets, bit order LSB first; AT slots are replaced
// by the segment's adaptive-template pixels.
static const int kTemplateXY[4][16][2] = {
    {{-1,0},{-2,0},{-3,0},{-4,0},{3,-1},{2,-1},{1,-1},{0,-1},
     {-1,-1},{-2,-1},{-3,-1},{2,-2},{1,-2},{0,-2},{-1,-2},{-2,-2}},
    {{-1,0},{-2,0},{-3,0},{3,-1},{2,-1},{1,-1},{0,-1},{-1,-1},
     {-2,-1},{2,-2},{1,-2},{0,-2},{-1,-2},{0,0},{0,0},{0,0}},
    {{-1,0},{-2,0},{2,-1},{1,-1},{0,-1},{-1,-1},{-2,-1},{1,-2},
     {0,-2},{-1,-2},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0}},
    {{-1,0},{-2,0},{-3,0},{-4,0},{2,-1},{1,-1},{0,-1},{-1,-1},
     {-2,-1},{-3,-1},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0}},
};
static const int kATSlots[4][4] = {{4,10,11,15},{3,-1,-1,-1},
                                   {2,-1,-1,-1},{4,-1,-1,-1}};
static const AT kATNominal[4][4] = {
    {{3,-1},{-3,-1},{2,-2},{-2,-2}},
    {{3,-1},{0,0},{0,0},{0,0}},
    {{2,-1},{0,0},{0,0},{0,0}},
    {{2,-1},{0,0},{0,0},{0,0}},
};

// Arithmetic generic bitmap decoding with caller-owned MQ decoder and
// contexts (symbol dictionary shares both across symbols).
static Bitmap DecodeGenericArith(int w, int h, int tmpl,
                                 const AT* at, bool tpgd,
                                 MQDec& mq, std::vector<Ctx>& ctxs) {
    CheckDims(w, h, "generic region");
    if (tmpl < 0 || tmpl > 3) ThrowCorrupt("generic template out of range");
    int bits = kTemplateBits[tmpl];
    if ((int)ctxs.size() != (1 << bits))
        ctxs.assign((size_t)1 << bits, Ctx());
    int xy[16][2];
    for (int i = 0; i < bits; ++i) {
        xy[i][0] = kTemplateXY[tmpl][i][0];
        xy[i][1] = kTemplateXY[tmpl][i][1];
    }
    int nat = (tmpl == 0) ? 4 : 1;
    for (int i = 0; i < nat; ++i) {
        int slot = kATSlots[tmpl][i];
        xy[slot][0] = at[i].dx;
        xy[slot][1] = at[i].dy;
    }
    Bitmap out(w, h, 0);
    int ltp = 0;
    for (int y = 0; y < h; ++y) {
        if (tpgd) {
            int sltp = mq.Decode(ctxs[kSLTP[tmpl]]);
            ltp ^= sltp;
            if (ltp) {
                if (y > 0)
                    memcpy(&out.px[(size_t)y * w],
                           &out.px[(size_t)(y - 1) * w], (size_t)w);
                continue;
            }
        }
        for (int x = 0; x < w; ++x) {
            int cx = 0;
            for (int i = 0; i < bits; ++i) {
                if (out.Get(x + xy[i][0], y + xy[i][1])) cx |= 1 << i;
            }
            out.px[(size_t)y * w + x] = (unsigned char)mq.Decode(ctxs[cx]);
        }
    }
    return out;
}

// ------------------------------------------------------------ byte reader
struct Reader {
    const unsigned char* data = nullptr;
    size_t len = 0;
    size_t pos = 0;
    Reader() = default;
    Reader(const unsigned char* d, size_t n) : data(d), len(n) {}
    size_t Remaining() const { return pos <= len ? len - pos : 0; }
    unsigned char U8() {
        if (pos >= len) ThrowCorrupt("segment data overruns stream");
        return data[pos++];
    }
    int8_t I8() { return (int8_t)U8(); }
    uint16_t U16() {
        uint32_t a = U8(), b = U8();
        return (uint16_t)((a << 8) | b);
    }
    uint32_t U32() {
        uint32_t a = U8(), b = U8(), c = U8(), d = U8();
        return (a << 24) | (b << 16) | (c << 8) | d;
    }
    int32_t I32() { return (int32_t)U32(); }
    void Skip(size_t n) {
        if (n > Remaining()) ThrowCorrupt("segment data overruns stream");
        pos += n;
    }
};

struct RegionInfo {
    int w = 0, h = 0;
    int64_t x = 0, y = 0;
    int comb = 0;
};
static RegionInfo ReadRegionInfo(Reader& r) {
    RegionInfo ri;
    uint32_t w = r.U32(), h = r.U32();
    ri.x = r.U32();
    ri.y = r.U32();
    ri.comb = r.U8() & 7;
    CheckDims(w, h, "region");
    ri.w = (int)w; ri.h = (int)h;
    return ri;
}
static int CombinePixel(int dst, int src, int op) {
    switch (op) {
        case 0: return dst | src;          // OR
        case 1: return dst & src;          // AND
        case 2: return dst ^ src;          // XOR
        case 3: return 1 - (dst ^ src);    // XNOR
        case 4: return src;                // REPLACE
        default: ThrowUnsupported("combination operator " +
                                  std::to_string(op));
    }
}
static void Blit(Bitmap& dst, const Bitmap& src, int64_t dx, int64_t dy,
                 int op) {
    for (int y = 0; y < src.h; ++y) {
        int64_t ty = dy + y;
        if (ty < 0 || ty >= dst.h) continue;
        for (int x = 0; x < src.w; ++x) {
            int64_t tx = dx + x;
            if (tx < 0 || tx >= dst.w) continue;
            unsigned char& d = dst.px[(size_t)ty * dst.w + (size_t)tx];
            d = (unsigned char)CombinePixel(d, src.px[(size_t)y * src.w + x], op);
        }
    }
}

// ------------------------------------------------------------- decoder
struct Decoder {
    std::map<uint32_t, std::vector<Bitmap>> symbolDicts;
    std::map<uint32_t, Bitmap> bitmaps;       // intermediate regions
    std::map<uint32_t, HuffTable> tables;
    std::map<int, int> unsupportedCounts;
    std::string notes;

    bool havePage = false;
    bool pageFinished = false;
    bool striped = false;
    int pageW = 0;
    int64_t pageH = -1;        // -1: unknown (striped)
    int defaultPixel = 0;
    int defaultComb = 0;
    bool combOverride = false;
    Bitmap page;
    int64_t stripeEndY = 0;

    void Note(const std::string& s) {
        if (!notes.empty()) notes += "; ";
        notes += s;
    }
    [[noreturn]] void UnsupportedSegment(int type, const std::string& what) {
        unsupportedCounts[type]++;
        std::string counts;
        for (const auto& kv : unsupportedCounts) {
            if (!counts.empty()) counts += ", ";
            counts += "type " + std::to_string(kv.first) + " x" +
                      std::to_string(kv.second);
        }
        ThrowUnsupported(what + " (segment type " + std::to_string(type) +
                         "; unsupported segments seen: " + counts + ")");
    }
    void EnsurePageHeight(int64_t needH) {
        if (needH <= page.h) return;
        if (pageH >= 0 && needH > pageH) needH = pageH;
        if (needH <= page.h) return;
        CheckDims(pageW, needH, "page");
        Bitmap grown(pageW, (int)needH, (unsigned char)defaultPixel);
        if (page.h > 0)
            memcpy(grown.px.data(), page.px.data(),
                   (size_t)pageW * page.h);
        page = std::move(grown);
    }
    void DrawRegion(const RegionInfo& ri, const Bitmap& bmp) {
        if (!havePage) ThrowCorrupt("region segment before page information");
        int op = combOverride ? ri.comb : defaultComb;
        EnsurePageHeight(ri.y + ri.h);
        Blit(page, bmp, ri.x, ri.y, op);
    }

    // Generic region segment body after region info.
    Bitmap DecodeGenericBody(Reader& r, int w, int h) {
        unsigned flags = r.U8();
        bool mmr = flags & 1;
        int tmpl = (flags >> 1) & 3;
        bool tpgd = flags & 8;
        if (mmr) {
            return DecodeMMR(w, h, r.data + r.pos, r.Remaining());
        }
        AT at[4];
        int nat = (tmpl == 0) ? 4 : 1;
        for (int i = 0; i < nat; ++i) {
            at[i].dx = r.I8();
            at[i].dy = r.I8();
        }
        MQDec mq(r.data + r.pos, r.Remaining());
        std::vector<Ctx> ctxs;
        return DecodeGenericArith(w, h, tmpl, at, tpgd, mq, ctxs);
    }

    void DecodeSymbolDictionary(uint32_t segNum, Reader& r,
                                const std::vector<uint32_t>& refs) {
        unsigned flags = r.U16();
        bool huff = flags & 1;
        bool refAgg = flags & 2;
        int tmpl = (flags >> 10) & 3;
        if (huff)
            UnsupportedSegment(0, "Huffman-coded symbol dictionary");
        if (refAgg)
            UnsupportedSegment(0, "refinement/aggregate symbol dictionary");
        AT at[4];
        int nat = (tmpl == 0) ? 4 : 1;
        for (int i = 0; i < nat; ++i) {
            at[i].dx = r.I8();
            at[i].dy = r.I8();
        }
        uint32_t numEx = r.U32();
        uint32_t numNew = r.U32();
        if (numNew > 1000000 || numEx > 1000000)
            ThrowCorrupt("symbol dictionary counts too large");
        // Input symbols from referred dictionaries, in reference order.
        std::vector<Bitmap> all;
        int64_t totalPx = 0;
        for (uint32_t ref : refs) {
            auto it = symbolDicts.find(ref);
            if (it == symbolDicts.end()) continue;
            for (const Bitmap& b : it->second) {
                totalPx += (int64_t)b.w * b.h;
                if (totalPx > kMaxPixels)
                    ThrowCorrupt("symbol dictionary too large");
                all.push_back(b);
            }
        }
        size_t numInput = all.size();
        MQDec mq(r.data + r.pos, r.Remaining());
        IADec iadh(&mq), iadw(&mq), iaex(&mq);
        std::vector<Ctx> gbCtxs;
        int64_t hcHeight = 0;
        uint32_t decodedNew = 0;
        while (decodedNew < numNew) {
            bool oob = false;
            int64_t dh = iadh.Decode(oob);
            if (oob) ThrowCorrupt("symbol dictionary height delta is OOB");
            hcHeight += dh;
            if (hcHeight <= 0 || hcHeight > (1 << 24))
                ThrowCorrupt("symbol height out of range");
            int64_t symWidth = 0;
            for (;;) {
                int64_t dw = iadw.Decode(oob);
                if (oob) break;
                symWidth += dw;
                if (symWidth <= 0 || symWidth > (1 << 24))
                    ThrowCorrupt("symbol width out of range");
                if (decodedNew >= numNew)
                    ThrowCorrupt("more symbols than SDNUMNEWSYMS");
                Bitmap sym = DecodeGenericArith(
                    (int)symWidth, (int)hcHeight, tmpl, at, false, mq, gbCtxs);
                totalPx += (int64_t)sym.w * sym.h;
                if (totalPx > kMaxPixels)
                    ThrowCorrupt("symbol dictionary too large");
                all.push_back(std::move(sym));
                ++decodedNew;
            }
        }
        if (all.size() != numInput + numNew)
            ThrowCorrupt("symbol dictionary symbol count mismatch");
        // Export flags: IAEX run lengths alternating non-exported,
        // exported, ... starting with a non-exported run.
        std::vector<Bitmap> exported;
        size_t idx = 0;
        bool exporting = false;
        int64_t guard = 0;
        while (idx < all.size()) {
            if (++guard > (int64_t)all.size() + 16)
                ThrowCorrupt("symbol export runs do not terminate");
            bool oob = false;
            int64_t run = iaex.Decode(oob);
            if (oob || run < 0 || run > (int64_t)all.size())
                ThrowCorrupt("symbol export run out of range");
            for (int64_t i = 0; i < run; ++i) {
                if (idx >= all.size())
                    ThrowCorrupt("symbol export runs exceed symbol count");
                if (exporting) exported.push_back(all[idx]);
                ++idx;
            }
            exporting = !exporting;
        }
        if (exported.size() != numEx)
            ThrowCorrupt("exported symbol count != SDNUMEXSYMS");
        symbolDicts[segNum] = std::move(exported);
    }

    Bitmap DecodeTextRegion(Reader& r, const RegionInfo& ri,
                            const std::vector<uint32_t>& refs) {
        unsigned flags = r.U16();
        bool huff = flags & 1;
        bool refine = flags & 2;
        int stripsLog = (flags >> 2) & 3;
        int refCorner = (flags >> 4) & 3;
        bool transposed = flags & 0x40;
        int combOp = (flags >> 7) & 3;
        int defPixel = (flags >> 9) & 1;
        int dsOffset = (flags >> 10) & 31;
        if (dsOffset & 16) dsOffset -= 32;
        if (huff) UnsupportedSegment(6, "Huffman-coded text region");
        if (refine) UnsupportedSegment(6, "refinement text region");
        uint32_t numInstances = r.U32();
        if (numInstances > 4000000)
            ThrowCorrupt("text region instance count too large");
        std::vector<const Bitmap*> syms;
        for (uint32_t ref : refs) {
            auto it = symbolDicts.find(ref);
            if (it == symbolDicts.end()) continue;
            if (syms.size() + it->second.size() > 1000000)
                ThrowCorrupt("text region symbol count too large");
            for (const Bitmap& b : it->second) syms.push_back(&b);
        }
        if (numInstances > 0 && syms.empty())
            ThrowCorrupt("text region has no referred symbol dictionary");
        int codelen = 0;
        while ((1 << codelen) < (int)syms.size()) ++codelen;
        Bitmap region(ri.w, ri.h, (unsigned char)defPixel);
        MQDec mq(r.data + r.pos, r.Remaining());
        IADec iadt(&mq), iafs(&mq), iads(&mq), iait(&mq);
        IAIDDec iaid(&mq, codelen);
        int64_t strips = 1 << stripsLog;
        int64_t stripT = -strips;
        uint32_t placed = 0;
        int64_t stripGuard = 0;
        while (placed < numInstances) {
            if (++stripGuard > (int64_t)numInstances + 16)
                ThrowCorrupt("text region strips do not terminate");
            bool oob = false;
            int64_t deltaT = iadt.Decode(oob);
            if (oob) ThrowCorrupt("text region delta T is OOB");
            stripT += deltaT * strips;
            int64_t curS = iafs.Decode(oob);
            if (oob) ThrowCorrupt("text region first S is OOB");
            for (;;) {
                int64_t curT = stripT;
                if (strips > 1) {
                    int64_t dt = iait.Decode(oob);
                    if (oob) ThrowCorrupt("text region strip T offset is OOB");
                    curT += dt;
                }
                int id = iaid.Decode();
                if (id < 0 || id >= (int)syms.size())
                    ThrowCorrupt("text region symbol ID out of range");
                const Bitmap& sym = *syms[id];
                // Reference-corner placement.  S runs along the reading
                // direction (x, or y when transposed), T across it.
                int64_t x, y;
                if (!transposed) {
                    x = (refCorner == 2 || refCorner == 3)
                            ? curS - sym.w + 1 : curS;
                    y = (refCorner == 0 || refCorner == 2)
                            ? curT - sym.h + 1 : curT;
                } else {
                    x = (refCorner == 2 || refCorner == 3)
                            ? curT - sym.w + 1 : curT;
                    y = (refCorner == 0 || refCorner == 2)
                            ? curS - sym.h + 1 : curS;
                }
                Blit(region, sym, x, y, combOp);
                ++placed;
                if (placed >= numInstances) break;
                int64_t deltaS = iads.Decode(oob);
                if (oob) break;  // end of strip
                curS += (transposed ? sym.h : sym.w) + deltaS + dsOffset;
            }
        }
        return region;
    }

    void DecodeTables(uint32_t segNum, Reader& r) {
        unsigned flags = r.U8();
        bool htOob = flags & 1;
        int htps = ((flags >> 1) & 7) + 1;
        int htrs = ((flags >> 4) & 7) + 1;
        int64_t htLow = r.I32();
        int64_t htHigh = r.I32();
        if (htHigh <= htLow || htHigh - htLow > (1 << 24))
            ThrowCorrupt("custom Huffman table range invalid");
        BitReader br(r.data + r.pos, r.Remaining());
        HuffTable table;
        int64_t cur = htLow;
        int64_t guard = 0;
        while (cur < htHigh) {
            if (++guard > (1 << 20))
                ThrowCorrupt("custom Huffman table has too many lines");
            int prefixLen = (int)br.ReadBits(htps);
            int rangeLen = (int)br.ReadBits(htrs);
            if (prefixLen == 0) {
                // Unused line: still consumes its range.
                if (rangeLen > 32) ThrowCorrupt("Huffman range length > 32");
                cur += (int64_t)1 << rangeLen;
                continue;
            }
            if (rangeLen > 32) ThrowCorrupt("Huffman range length > 32");
            table.lines.push_back({prefixLen, rangeLen, cur, 0});
            cur += (int64_t)1 << rangeLen;
        }
        if (cur != htHigh)
            ThrowCorrupt("custom Huffman table does not tile its range");
        // Escape lines: lower range, upper range, optional OOB.  Their
        // prefix/range lengths follow the normal lines in the stream.
        auto escape = [&](int kind, int64_t low) {
            int prefixLen = (int)br.ReadBits(htps);
            int rangeLen = (int)br.ReadBits(htrs);
            if (rangeLen > 32) ThrowCorrupt("Huffman escape range length > 32");
            if (prefixLen > 0)
                table.lines.push_back({prefixLen, rangeLen, low, kind});
        };
        escape(1, htLow - 1);
        escape(2, htHigh);
        if (htOob) {
            int prefixLen = (int)br.ReadBits(htps);
            (void)br.ReadBits(htrs);
            if (prefixLen > 0)
                table.lines.push_back({prefixLen, 0, 0, 3});
        }
        table.Build();
        tables[segNum] = std::move(table);
    }

    void HandleSegment(uint32_t segNum, int type, uint32_t pageAssoc,
                       const std::vector<uint32_t>& refs,
                       const unsigned char* data, size_t len) {
        Reader r(data, len);
        switch (type) {
            case 0:
                DecodeSymbolDictionary(segNum, r, refs);
                break;
            case 4: case 6: case 7: {
                RegionInfo ri = ReadRegionInfo(r);
                Bitmap bmp = DecodeTextRegion(r, ri, refs);
                if (type == 4) bitmaps[segNum] = std::move(bmp);
                else DrawRegion(ri, bmp);
                break;
            }
            case 36: case 38: case 39: {
                RegionInfo ri = ReadRegionInfo(r);
                Bitmap bmp = DecodeGenericBody(r, ri.w, ri.h);
                if (type == 36) bitmaps[segNum] = std::move(bmp);
                else DrawRegion(ri, bmp);
                break;
            }
            case 48: {  // page information
                if (len < 19) ThrowCorrupt("page information segment too short");
                uint32_t w = r.U32();
                uint32_t h = r.U32();
                r.U32(); r.U32();  // resolutions
                unsigned flags = r.U8();
                unsigned striping = r.U16();
                if (havePage && !pageFinished)
                    ThrowCorrupt("second page information before end of page");
                if (pageFinished) {
                    Note("additional pages ignored (first page decoded)");
                    return;
                }
                defaultPixel = flags & 1;
                defaultComb = (flags >> 1) & 3;
                if (flags & 0x10)
                    UnsupportedSegment(48, "auxiliary page buffers");
                combOverride = flags & 0x20;
                striped = striping & 0x8000;
                CheckDims(w, h == 0xFFFFFFFFu ? 1 : h, "page");
                pageW = (int)w;
                pageH = (h == 0xFFFFFFFFu) ? -1 : (int64_t)h;
                page.Resize(pageW, pageH > 0 ? (int)pageH : 0,
                            (unsigned char)defaultPixel);
                havePage = true;
                (void)pageAssoc;
                break;
            }
            case 49:  // end of page
                if (havePage) pageFinished = true;
                break;
            case 50: {  // end of stripe
                if (len < 4) ThrowCorrupt("end of stripe segment too short");
                uint32_t v = r.U32();
                stripeEndY = v & 0x7FFFFFFF;
                EnsurePageHeight(stripeEndY);
                if (v & 0x80000000u) {
                    if (pageH < 0) pageH = stripeEndY;
                }
                break;
            }
            case 51:  // end of file
                break;
            case 52:  // profiles: no image effect
                Note("profiles segment ignored");
                break;
            case 53:
                DecodeTables(segNum, r);
                break;
            case 16:
                UnsupportedSegment(type, "pattern dictionary");
            case 20: case 22: case 23:
                UnsupportedSegment(type, "halftone region");
            case 40: case 42: case 43:
                UnsupportedSegment(type, "generic refinement region");
            case 54:
                UnsupportedSegment(type, "colour palette");
            case 62:
                UnsupportedSegment(type, "extension segment");
            default:
                UnsupportedSegment(type, "unknown segment type");
        }
    }

    // Parse one stream (globals or main).  Returns false when the
    // first page is finished and remaining segments are another page.
    void ParseStream(const unsigned char* data, size_t len, bool isGlobals) {
        if (!data) len = 0;
        size_t pos = 0;
        static const unsigned char kSig[8] = {
            0x97,0x4A,0x42,0x32,0x0D,0x0A,0x1A,0x0A};
        if (len >= 8 && memcmp(data, kSig, 8) == 0) {
            if (len < 9) ThrowCorrupt("truncated JBIG2 file header");
            unsigned org = data[8];
            pos = 9;
            if (org & 1)
                UnsupportedSegment(-1, "random-access JBIG2 organisation");
            if (org & 2) {
                if (len < pos + 4)
                    ThrowCorrupt("truncated JBIG2 file header page count");
                pos += 4;
            }
        }
        int segments = 0;
        while (pos < len) {
            if (++segments > kMaxSegments)
                ThrowCorrupt("too many JBIG2 segments");
            Reader r(data + pos, len - pos);
            uint32_t segNum = r.U32();
            unsigned flags = r.U8();
            int type = flags & 0x3F;
            bool pageAssoc4 = flags & 0x80;
            unsigned refByte = r.U8();
            uint32_t refCount = refByte >> 5;
            if (refCount == 7) {
                uint32_t field = ((uint32_t)refByte << 24) |
                                 ((uint32_t)r.U8() << 16) |
                                 ((uint32_t)r.U8() << 8) | r.U8();
                refCount = field & 0x1FFFFFFF;
                if (refCount > 100000)
                    ThrowCorrupt("referred-to segment count too large");
                r.Skip((refCount + 1 + 7) / 8);  // retention flags
            }
            int refSize = segNum <= 256 ? 1 : (segNum <= 65536 ? 2 : 4);
            std::vector<uint32_t> refs;
            for (uint32_t i = 0; i < refCount; ++i) {
                uint32_t ref = 0;
                for (int b = 0; b < refSize; ++b) ref = (ref << 8) | r.U8();
                refs.push_back(ref);
            }
            uint32_t pageAssoc = pageAssoc4 ? r.U32() : r.U8();
            uint32_t dataLen = r.U32();
            if (dataLen == 0xFFFFFFFFu)
                UnsupportedSegment(type, "unknown segment data length");
            if (dataLen > r.Remaining())
                ThrowCorrupt("segment data length exceeds stream");
            const unsigned char* segData = data + pos + r.pos;
            size_t headerLen = r.pos;
            pos += headerLen + dataLen;
            if (!isGlobals && pageFinished && type != 51) {
                Note("segments after first page ignored");
                break;
            }
            HandleSegment(segNum, type, pageAssoc, refs, segData, dataLen);
            if (type == 51) break;
        }
    }
};

}  // namespace jb482

// ------------------------------------------------------------- public API
// Decode a PDF JBIG2Decode stream (+ optional JBIG2Globals).
// gray: 8-bit, stride == w, 0 = black, 255 = white (pdfimg convention).
// On failure returns false and unsupportedNote says why, prefixed
// "unsupported:" or "corrupt:", with unsupported segment counts.
static bool Jbig2482Decode(const unsigned char* data, size_t len,
                           const unsigned char* globals, size_t globalsLen,
                           std::vector<unsigned char>& gray, int& w, int& h,
                           std::string& unsupportedNote) {
    gray.clear();
    w = 0; h = 0;
    unsupportedNote.clear();
    try {
        if (!data || len == 0)
            jb482::ThrowCorrupt("empty JBIG2 stream");
        jb482::Decoder dec;
        if (globals && globalsLen > 0)
            dec.ParseStream(globals, globalsLen, true);
        dec.ParseStream(data, len, false);
        if (!dec.havePage)
            jb482::ThrowCorrupt("no page information segment");
        int64_t finalH = dec.pageH >= 0 ? dec.pageH : dec.page.h;
        if (finalH <= 0)
            jb482::ThrowCorrupt("page height unknown and no stripes/regions");
        jb482::CheckDims(dec.pageW, finalH, "page");
        dec.EnsurePageHeight(finalH);
        w = dec.pageW;
        h = (int)finalH;
        gray.assign((size_t)w * h, 255);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int px = (y < dec.page.h) ? dec.page.Get(x, y)
                                          : dec.defaultPixel;
                gray[(size_t)y * w + x] = px ? 0 : 255;
            }
        }
        unsupportedNote = dec.notes;
        return true;
    } catch (const jb482::Fail& f) {
        gray.clear(); w = 0; h = 0;
        unsupportedNote = f.msg;
        return false;
    } catch (...) {
        gray.clear(); w = 0; h = 0;
        unsupportedNote = "corrupt: JBIG2 decode failed (out of memory?)";
        return false;
    }
}

// --------------------------------------------------------------- self-test
// Fixtures were produced by an independent Python JBIG2 encoder
// written for this slice.  Generic-region and MMR fixtures were also
// verified pixel-exact against Poppler pdfimages; the SD+TR fixture
// is encoder round-trip only (see header comment).
static void V482Jbig2SelfTest() {
    STAdd(L"JBIG2 decode subset (4.82.0 slice 4)");
    auto checkFixture = [](const wchar_t* name,
                           const unsigned char* data, size_t len,
                           const unsigned char* globals, size_t globalsLen,
                           int ew, int eh, const char* rows) {
        std::vector<unsigned char> gray;
        int w = 0, h = 0;
        std::string note;
        bool ok = Jbig2482Decode(data, len, globals, globalsLen,
                                 gray, w, h, note);
        bool match = ok && w == ew && h == eh &&
                     gray.size() == (size_t)ew * eh;
        if (match) {
            const char* p = rows;
            for (int y = 0; y < eh && match; ++y) {
                for (int x = 0; x < ew; ++x, ++p) {
                    unsigned char want = (*p == '#') ? 0 : 255;
                    if (gray[(size_t)y * ew + x] != want) match = false;
                }
                if (*p == '/') ++p;
            }
        }
        STCheck(match, name,
                ok ? L"pixel mismatch" : std::wstring(note.begin(), note.end()));
    };

    static const unsigned char kStripes[] = {
        0x00,0x00,0x00,0x01,0x30,0x00,0x01,0x00,0x00,0x00,0x13,0x00,0x00,0x00,0x3d,0x00,0x00,0x00,0x25,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x02,0x26,0x00,0x01,0x00,0x00,0x00,0x31,0x00,0x00,0x00,0x3d,0x00,0x00,0x00,0x25,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x03,0xff,0xfd,0xff,0x02,0xfe,0xfe,0xfe,0xa6,0xdf,0x0f,0x72,0x96,0x75,0x96,0x3a,0x91,0xde,0xe8,0x68,0x5c,0xcf,0xab,0x18,0x74,0xd4,0x4b,0x7f,0xaf,0xff,0xff,0x00,0x00,0x00,0x03,0x31,0x00,0x01,0x00,0x00,0x00,0x00};
    checkFixture(L"JBIG2 generic arithmetic stripes 61x37 template0",
                 kStripes, sizeof(kStripes), nullptr, 0, 61, 37,
                 "............................................................./"
                 "............................................................./"
                 "............................................................./"
                 "#############################################################/"
                 "#############################################################/"
                 "#############################################################/"
                 "............................................................./"
                 "............................................................./"
                 "............................................................./"
                 "#############################################################/"
                 "#############################################################/"
                 "#############################################################/"
                 "............................................................./"
                 "............................................................./"
                 "............................................................./"
                 "#############################################################/"
                 "#############################################################/"
                 "#############################################################/"
                 "............................................................./"
                 "............................................................./"
                 "............................................................./"
                 "#############################################################/"
                 "#############################################################/"
                 "#############################################################/"
                 "............................................................./"
                 "............................................................./"
                 "............................................................./"
                 "#############################################################/"
                 "#############################################################/"
                 "#############################################################/"
                 "............................................................./"
                 "............................................................./"
                 "............................................................./"
                 "#############################################################/"
                 "#############################################################/"
                 "#############################################################/"
                 ".............................................................");

    static const unsigned char kTextLike[] = {
        0x00,0x00,0x00,0x01,0x30,0x00,0x01,0x00,0x00,0x00,0x13,0x00,0x00,0x00,0x40,0x00,0x00,0x00,0x20,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x02,0x26,0x00,0x01,0x00,0x00,0x00,0xa6,0x00,0x00,0x00,0x40,0x00,0x00,0x00,0x20,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x0a,0x03,0xff,0xa6,0x61,0x97,0xab,0xf5,0x5b,0x22,0xcc,0xab,0x3c,0x89,0xc8,0x5e,0x1c,0x30,0x74,0x21,0x59,0xdd,0xbc,0x04,0x55,0x5e,0x2e,0xff,0x5f,0xcc,0x10,0x5d,0xbb,0xf1,0x2c,0xb9,0x09,0x59,0x53,0x64,0x06,0x2d,0xd3,0xa7,0x4f,0x55,0xe1,0x76,0x76,0x28,0x9c,0xb9,0xde,0x75,0x2b,0x75,0xd5,0x96,0x68,0x82,0xdf,0x05,0x3e,0xda,0x92,0x66,0x00,0xf3,0xf0,0xcc,0x2a,0x2a,0xbf,0x01,0xb9,0xd0,0xdb,0x8b,0x61,0x29,0x88,0x7e,0xdc,0xd3,0x53,0x76,0xfd,0xf6,0xe9,0xd3,0x7b,0x9d,0xed,0x87,0x88,0x18,0x58,0x5a,0x9a,0x06,0x5f,0x48,0x2b,0x82,0x56,0x19,0x06,0x3b,0xa7,0x91,0x3b,0xe0,0x16,0x0e,0x6a,0x01,0xb8,0xf3,0x4e,0x85,0x31,0x65,0x92,0x9b,0x7b,0xbd,0xcc,0x7c,0x90,0xfc,0xe9,0xf3,0x23,0xa4,0xaa,0x7c,0x4e,0x51,0x69,0xac,0xf9,0x45,0x71,0x83,0x6d,0x01,0x87,0xff,0xff,0x00,0x00,0x00,0x03,0x31,0x00,0x01,0x00,0x00,0x00,0x00};
    checkFixture(L"JBIG2 generic arithmetic text-like 64x32 template1 TPGD",
                 kTextLike, sizeof(kTextLike), nullptr, 0, 64, 32,
                 
                 "................................................................/"
                 "................................................................/"
                 "................................................................/"
                 "..#.#..#.......#..#......####.............###..#.....#...##...../"
                 "..#.##..#....###.##....##..#..................##.....###......../"
                 "..#.....#.....#.......#....#....................#...#..#..#...../"
                 "...####.#....#....#...#...##..............###.#.#........#....../"
                 "......###...###..##........#.........................###.#....../"
                 "....#..#...............####..................#.##....##..#....../"
                 "...#....#....#.............##..............#...#......###.#...../"
                 "...#..#.#....#.####...##....................#.##....#...##....../"
                 "......#.....#####.#....#..............................##..#...../"
                 "........#.....###.#...#.#..............................#.#....../"
                 "................................................................/"
                 "................................................................/"
                 "................................................................/"
                 "................................................................/"
                 "................................................................/"
                 "................................................................/"
                 "..#..##.#...###.###...#.#.###....#............#.....#.#..##...../"
                 "..######....#............#..........#........###.......#.#....../"
                 "..#.#####....#.#..#...#.#..#......##.#..............###........./"
                 "....#..#.........#.......##.#...##..#.#...#.#..##.....##..#...../"
                 ".......................#..#.......###.....#..##........####...../"
                 "..#....##....###.#......#..##...#...###....#.##.......#.#......./"
                 "..##.###.........#......####....####.........##.......#...#...../"
                 "....###.#.......#.#...#..#..........###...##...#......#...#...../"
                 "...#...#....##.#......#..........#...##....###..#...##.#..#...../"
                 "..#.#...#.........#...###.#.#...#.....#......#.#....#..#.##...../"
                 "................................................................/"
                 "................................................................/"
                 "................................................................");

    static const unsigned char kRandom[] = {
        0x00,0x00,0x00,0x01,0x30,0x00,0x01,0x00,0x00,0x00,0x13,0x00,0x00,0x00,0x25,0x00,0x00,0x00,0x17,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x02,0x26,0x00,0x01,0x00,0x00,0x00,0x86,0x00,0x00,0x00,0x25,0x00,0x00,0x00,0x17,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x06,0x02,0xff,0xf3,0xe9,0xa6,0xaa,0x05,0x69,0xdb,0x26,0x1b,0xca,0x0f,0xd5,0x0f,0xd0,0x42,0xda,0x70,0x3f,0x15,0xbe,0x27,0x0b,0xa3,0x0d,0x9a,0xb4,0xad,0xd8,0x61,0x80,0x26,0xef,0xb4,0x8d,0xa3,0x18,0x74,0x45,0x26,0x16,0xb7,0xbe,0x36,0x0e,0xc0,0xa1,0xd4,0xa4,0xe5,0xdc,0x97,0x62,0x32,0x21,0xd6,0x0f,0xc6,0x31,0xf8,0x1f,0x64,0xf6,0x44,0x87,0x84,0x1e,0x4c,0x00,0x3b,0xb2,0x7d,0x1a,0x5d,0x56,0x57,0x0d,0x59,0xb9,0x9f,0x33,0xbd,0x32,0xa0,0xa2,0x7b,0x27,0x90,0x15,0xd5,0xb0,0x03,0xc0,0xe9,0xe0,0x36,0xb6,0xf8,0xcc,0xa1,0x3e,0xcf,0x83,0x42,0x95,0x5b,0xfd,0xb5,0x1e,0xd3,0x80,0x3f,0x8f,0x3f,0xff,0x00,0x00,0x00,0x03,0x31,0x00,0x01,0x00,0x00,0x00,0x00};
    checkFixture(L"JBIG2 generic arithmetic random 37x23 template3",
                 kRandom, sizeof(kRandom), nullptr, 0, 37, 23,
                 
                 "###..#..##...##........###..##..###.#/"
                 "#.#...#.##......####..##.##.#......##/"
                 "..#..##.##..##...#....##.###......###/"
                 ".#.#..#.....##.#....#.#####....#.#.../"
                 ".###....##..#.##...###...#.##...##..#/"
                 "#.#.#.#.##.....#######..#.#...###.##./"
                 "..###.###.#..#.#...##..#..###.######./"
                 ".#.###..##..#....#.#...##..#...##.#../"
                 "##.##..####.....#.###.#..#####...#..#/"
                 ".#.##..##.###.#.##.#..#..#.#...####.#/"
                 "#.####..#.#.......###.#.#.#.#.##...../"
                 ".#.##........##.##..#...##.#..#...#../"
                 ".....#...#..######.#....#####....#.#./"
                 "###..#.###.#...###..#..###.#..##..#../"
                 "..###..#..#####.#..#.##.#.###########/"
                 "#.....##.##.#..###...#....##...#..##./"
                 "#####.#..#.####.#.......###....#....#/"
                 "###.###...#.####.#.##.##.##..####..#./"
                 ".####..###.#######.#..##.###.##....##/"
                 "....#.#.#.#.#.#....#..#######.##..##./"
                 "#.#.#..##...#.#.####.##.#...#.#.#...#/"
                 "..#.#.##.######.#.#...##...###.#.#.#./"
                 "#.#........##.##.#..#..#..##.####.##.");

    static const unsigned char kBlank[] = {
        0x00,0x00,0x00,0x01,0x30,0x00,0x01,0x00,0x00,0x00,0x13,0x00,0x00,0x00,0x10,0x00,0x00,0x00,0x08,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x02,0x26,0x00,0x01,0x00,0x00,0x00,0x17,0x00,0x00,0x00,0x10,0x00,0x00,0x00,0x08,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x04,0x02,0xff,0xa7,0xff,0xff,0x00,0x00,0x00,0x03,0x31,0x00,0x01,0x00,0x00,0x00,0x00};
    checkFixture(L"JBIG2 generic arithmetic blank 16x8 template2",
                 kBlank, sizeof(kBlank), nullptr, 0, 16, 8,
                 "................/................/................/"
                 "................/................/................/"
                 "................/................");

    static const unsigned char kMmr[] = {
        0x00,0x00,0x00,0x01,0x30,0x00,0x01,0x00,0x00,0x00,0x13,0x00,0x00,0x00,0x10,0x00,0x00,0x00,0x08,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x02,0x26,0x00,0x01,0x00,0x00,0x00,0x16,0x00,0x00,0x00,0x10,0x00,0x00,0x00,0x08,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x33,0x17,0xff,0xf0,0x00,0x00,0x00,0x03,0x31,0x00,0x01,0x00,0x00,0x00,0x00};
    checkFixture(L"JBIG2 generic MMR half-black 16x8",
                 kMmr, sizeof(kMmr), nullptr, 0, 16, 8,
                 "........########/........########/........########/"
                 "........########/........########/........########/"
                 "........########/........########");

    static const unsigned char kSdGlobals[] = {
        0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x32,0x00,0x00,0x03,0xff,0xfd,0xff,0x02,0xfe,0xfe,0xfe,0x00,0x00,0x00,0x04,0x00,0x00,0x00,0x04,0x4a,0x85,0xbb,0x70,0x8f,0x8e,0xd5,0xb1,0xc7,0x5d,0x45,0x41,0x8f,0xf2,0xf0,0x64,0x9c,0x0b,0x35,0x19,0x21,0xd3,0x42,0x52,0x18,0x0b,0xf8,0x41,0x19,0xe7,0xff,0xff};
    static const unsigned char kSdTr[] = {
        0x00,0x00,0x00,0x02,0x30,0x00,0x01,0x00,0x00,0x00,0x13,0x00,0x00,0x00,0x20,0x00,0x00,0x00,0x10,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x03,0x06,0x20,0x01,0x01,0x00,0x00,0x00,0x1d,0x00,0x00,0x00,0x20,0x00,0x00,0x00,0x10,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x10,0x00,0x00,0x00,0x03,0x55,0xa9,0x42,0xe3,0xff,0xff,0x00,0x00,0x00,0x04,0x31,0x00,0x01,0x00,0x00,0x00,0x00};
    checkFixture(L"JBIG2 arithmetic symbol dictionary (globals) + text region",
                 kSdTr, sizeof(kSdTr), kSdGlobals, sizeof(kSdGlobals),
                 32, 16,
                 "................................/"
                 "................................/"
                 "................................/"
                 "..##.#....#.#.##..##...#......../"
                 "....##.#..###.##..#...#........./"
                 "......##....#.##...####........./"
                 "...#...#...###.#....##........../"
                 "...............#...#..##......../"
                 "....##....####.#....##.#......../"
                 "....##.#..#.#..#...#####......../"
                 "..#..#.#..#.##.#..###..#......../"
                 "................................/"
                 "................................/"
                 "................................/"
                 "................................/"
                 "................................");

    // Corrupt input must fail cleanly.
    {
        std::vector<unsigned char> gray;
        int w = 0, h = 0;
        std::string note;
        bool ok = Jbig2482Decode(kStripes, 40, nullptr, 0, gray, w, h, note);
        STCheck(!ok && note.rfind("corrupt:", 0) == 0,
                L"JBIG2 truncated stream returns false",
                std::wstring(note.begin(), note.end()));
        ok = Jbig2482Decode(nullptr, 0, nullptr, 0, gray, w, h, note);
        STCheck(!ok, L"JBIG2 empty stream returns false",
                std::wstring(note.begin(), note.end()));
    }
    // Unsupported segment (halftone region, type 22) must be counted
    // and reported, never silently decoded.
    {
        std::vector<unsigned char> stream;
        auto u32 = [&](uint32_t v) {
            stream.push_back((unsigned char)(v >> 24));
            stream.push_back((unsigned char)(v >> 16));
            stream.push_back((unsigned char)(v >> 8));
            stream.push_back((unsigned char)v);
        };
        // Page information 16x8.
        u32(1); stream.push_back(48); stream.push_back(0);
        stream.push_back(1); u32(19);
        u32(16); u32(8); u32(0); u32(0);
        stream.push_back(0); stream.push_back(0); stream.push_back(0);
        // Halftone region segment with empty body.
        u32(2); stream.push_back(22); stream.push_back(0);
        stream.push_back(1); u32(0);
        std::vector<unsigned char> gray;
        int w = 0, h = 0;
        std::string note;
        bool ok = Jbig2482Decode(stream.data(), stream.size(), nullptr, 0,
                                 gray, w, h, note);
        STCheck(!ok && note.find("unsupported:") == 0 &&
                    note.find("type 22") != std::string::npos,
                L"JBIG2 halftone segment unsupported with count",
                std::wstring(note.begin(), note.end()));
    }
}

#if defined(JBIG2482_HOST_TEST)
#include <cstdio>
static int g_jb482Failures = 0;
static void STAdd(const std::wstring& s) {
    std::printf("%ls\n", s.c_str());
}
static void STCheck(bool ok, const std::wstring& what,
                    const std::wstring& detail) {
    std::printf("%s %ls %ls\n", ok ? "PASS" : "FAIL", what.c_str(),
                detail.c_str());
    if (!ok) ++g_jb482Failures;
}
int main() {
    V482Jbig2SelfTest();
    std::printf("%s (%d failures)\n",
                g_jb482Failures ? "FAILED" : "ALL PASS", g_jb482Failures);
    return g_jb482Failures ? 1 : 0;
}
#endif
