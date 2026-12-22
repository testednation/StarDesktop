#pragma once
// ---- 4.82.0 slice 2: CAB Quantum decoder (compression type 2) ----
// Clean-room native C++ decoder for Microsoft Cabinet Quantum folders:
// LZ77 matches over a 2^10..2^21-byte window, coded with a 16-bit
// bit-plus-follow arithmetic coder over adaptive frequency models
// (7-entry selector, four 64-entry literal models, position-slot models
// for match lengths 3 / 4 / 5+, and a 27-entry length-slot model for
// 5..259-byte matches). Written from the public Quantum format
// description (Matthew Russotto, "Quantum compression format": models,
// slot tables, CAB framing) and the Microsoft Cabinet format's folder /
// CFDATA structure. No libmspack code was copied or consulted; the
// implementation was verified black-box against cabextract 1.11
// (libmspack) as a reference decoder: a from-spec Quantum encoder in
// the test harness produced .cab files that cabextract extracts
// byte-exact, and this decoder reproduces the same originals
// byte-exact on those fixtures (see V482QuantumSelfTest below; the
// embedded fixtures are a subset of the harness set, which also
// covered every window size 10..21, every position slot, all match
// lengths 5..259, window-edge offsets up to 2 MiB, and multi-block
// folders).
//
// Block / folder semantics (what the caller must pass):
//  - One call decodes ONE whole CAB folder, from its first byte.
//    Quantum state (adaptive models + LZ window) persists across the
//    folder's CFDATA blocks; only the arithmetic coder restarts at
//    each block boundary. A folder continued from a previous cabinet,
//    or a CFDATA block split across cabinets, must be joined by the
//    caller before calling -- there is no mid-folder resume.
//  - blocks[i] is the payload of the i-th CFDATA record of the folder,
//    in order: exactly the cbData bytes after the 8-byte CFDATA header
//    (plus any per-data reserve bytes, which the caller skips), NOT
//    concatenated with neighbouring blocks. Block boundaries matter:
//    the arithmetic coder is re-initialised from each block's first
//    16 bits, and no match may cross a block's uncompressed boundary.
//  - Each block decompresses to at most 32768 bytes (cbUncomp). In a
//    well-formed cabinet every block except the folder's last has
//    cbUncomp == 32768. The Quantum482Block form takes each block's
//    cbUncomp explicitly (preferred; the caller already parsed it);
//    the pair form derives them from expectedSize under that rule.
//  - expectedSize is the folder's total uncompressed size, i.e. the
//    sum of the blocks' cbUncomp values. It must match exactly.
//  - windowBits is (tcomp >> 8) & 0x1F from the CFFOLDER typeCompress
//    field, valid range 10..21. The caller checks (tcomp & 0x0F) == 2
//    (Quantum); the compression-level bits (tcomp >> 4) & 0x0F do not
//    affect decoding and are ignored here.
//  - The LZ window starts zero-filled, and a match may reference bytes
//    before the folder start (reading those zeros) up to the window
//    size -- this matches reference-decoder (cabextract) behaviour on
//    such streams. Matches with offset > window size, matches that
//    would cross the current block's uncompressed end, truncated
//    blocks, bad window bits, and size mismatches all fail: the
//    function returns false and out is cleared (never partial).
//  - Bits are read MSB-first within each byte. A block normally
//    contains every bit the decoder reads (including its 16-bit
//    lookahead) plus zero padding to a byte boundary; up to 8 bits of
//    zero-fill past the block end are tolerated, more is truncation
//    and fails. Trailing padding bytes in a block are ignored.
//  - The arithmetic stream has no integrity check of its own: a
//    bit-flip inside a block can decode to wrong bytes of the right
//    length. Callers that need corruption detection should verify
//    the CFDATA checksums (when present) before trusting the output.
//  - Output is bounded by expectedSize; callers should apply their
//    own folder-size cap before calling (this decoder allocates
//    expectedSize plus the window, at most 2 MiB).
//
// Parent integration:
//  - #include "feat_v482_quantum.h" before feat_v477_formats.h /
//    feat_v481_index.h (or anywhere before the call sites). No
//    dependencies beyond the C++ standard library and STAdd/STCheck.
//  - feat_v477_formats.h Arc477Cab: accept compression == 2 (with
//    10 <= windowBits <= 21), collect the folder's CFDATA payloads and
//    cbUncomp values in the existing block walk, decode the folder
//    with Quantum482DecodeBlocks, and emit the bytes through the
//    existing Arc477FolderSink in one Emit (apply the existing
//    extracted-size cap to the cbUncomp sum before decoding).
//  - feat_v481_index.h V481ExtractCabBytes: same, feeding the
//    collecting sink; V481QuantumSupported() can then return true and
//    Quantum folders stop counting as skippedUnsupported.
//  - Self-test: call V482QuantumSelfTest() next to V481IndexSelfTest()
//    in RunSelfTest. Host test: g++ -DQUANTUM482_HOST_TEST -x c++
//    feat_v482_quantum.h -o /tmp/q482test && /tmp/q482test

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#ifdef QUANTUM482_HOST_TEST
#include <cstdio>
static int g_q482HostFailures = 0;
static void STAdd(const std::wstring& s) {
    for (wchar_t c : s) std::putchar(c < 128 ? (char)c : '?');
    std::putchar('\n');
}
static void STCheck(bool ok, const std::wstring& what,
                    const std::wstring& detail) {
    if (!ok) ++g_q482HostFailures;
    STAdd(std::wstring(ok ? L"  [ ok ] " : L"  [FAIL] ") + what +
          (detail.empty() ? L"" : L"  -  " + detail));
}
#else
static void STAdd(const std::wstring& s);
static void STCheck(bool ok, const std::wstring& what,
                    const std::wstring& detail);
#endif

// One CFDATA block of a Quantum folder: payload bytes + cbUncomp.
struct Quantum482Block {
    const unsigned char* data;
    size_t len;
    uint32_t uncompLen;
};

// Decode a whole Quantum folder from its CFDATA blocks (see header
// comment for exact semantics). On failure returns false, out cleared.
static bool Quantum482DecodeBlocks(
    int windowBits, const std::vector<Quantum482Block>& blocks,
    std::vector<unsigned char>& out, uint64_t expectedSize);

// Same, deriving each block's uncompressed size from expectedSize
// (32768 per block except the last). Prefer the form above when the
// caller has the real cbUncomp values.
static bool Quantum482DecodeBlocks(
    int windowBits,
    const std::vector<std::pair<const unsigned char*, size_t>>& blocks,
    std::vector<unsigned char>& out, uint64_t expectedSize);

// Convenience for a folder consisting of a single CFDATA block
// (expectedSize <= 32768). For larger folders the block boundaries
// cannot be recovered from concatenated bytes, so this fails rather
// than guessing; use Quantum482DecodeBlocks there.
static bool Quantum482Decode(int windowBits, const unsigned char* in,
                             size_t inLen,
                             std::vector<unsigned char>& out,
                             uint64_t expectedSize);

static void V482QuantumSelfTest();

// ------------------------------------------------------------- internals
// Adaptive model: entries sorted most-frequent first, each with a
// cumulative frequency (frequency of all entries after it); a sentinel
// entry with cumulative frequency 0 terminates the table, so entry i's
// frequency is cum[i] - cum[i+1] and cum[0] is the total. Every symbol
// starts with frequency 1. After a symbol is coded, cum[0..index] each
// gain 8 (the symbol's frequency and the total grow by 8). When the
// total exceeds 3800 the frequencies are halved; every fourth such
// halving at first, then every fiftieth, instead reorders the table by
// halved frequency (exchange sort, not stable) so frequent symbols
// move to the front, where the arithmetic coder gives them the
// highest part of the interval.
struct Quantum482Model {
    int n = 0;                 // real entries (sentinel at index n)
    uint16_t sym[65];
    uint16_t cum[66];
    int timeToReorder = 4;

    void Init(int start, int entries) {
        n = entries;
        timeToReorder = 4;
        for (int i = 0; i < n; ++i) {
            sym[i] = (uint16_t)(start + i);
            cum[i] = (uint16_t)(n - i);
        }
        cum[n] = 0;
    }
    void Update(int idx) {
        for (int i = 0; i <= idx; ++i) cum[i] = (uint16_t)(cum[i] + 8);
        if (cum[0] <= 3800) return;
        if (--timeToReorder == 0) {
            // Halve frequencies (rounding up) and reorder by them.
            uint16_t freq[64];
            for (int i = 0; i < n; ++i)
                freq[i] = (uint16_t)(((cum[i] - cum[i + 1]) + 1) >> 1);
            for (int i = 0; i + 1 < n; ++i)
                for (int j = i + 1; j < n; ++j)
                    if (freq[i] < freq[j]) {
                        uint16_t tf = freq[i]; freq[i] = freq[j]; freq[j] = tf;
                        uint16_t ts = sym[i]; sym[i] = sym[j]; sym[j] = ts;
                    }
            cum[n] = 0;
            for (int i = n - 1; i >= 0; --i)
                cum[i] = (uint16_t)(cum[i + 1] + freq[i]);
            timeToReorder = 50;
        } else {
            // Halve cumulative frequencies in place, keeping every
            // entry's frequency at least 1.
            for (int i = n - 1; i >= 0; --i) {
                cum[i] = (uint16_t)(cum[i] >> 1);
                if (cum[i] <= cum[i + 1])
                    cum[i] = (uint16_t)(cum[i + 1] + 1);
            }
        }
    }
};

// Position slots: match offset = base[slot] + extraBits + 1.
// Length slots (selector 6): match length = 5 + base[slot] + extraBits.
static const uint32_t kQuantum482PosBase[42] = {
    0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192,
    256, 384, 512, 768, 1024, 1536, 2048, 3072, 4096, 6144, 8192,
    12288, 16384, 24576, 32768, 49152, 65536, 98304, 131072, 196608,
    262144, 393216, 524288, 786432, 1048576, 1572864
};
static const unsigned char kQuantum482PosExtra[42] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
    7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 14, 14,
    15, 15, 16, 16, 17, 17, 18, 18, 19, 19
};
static const uint32_t kQuantum482LenBase[27] = {
    0, 1, 2, 3, 4, 5, 6, 8, 10, 12, 14, 18, 22, 26, 30, 38,
    46, 54, 62, 78, 94, 110, 126, 158, 190, 222, 254
};
static const unsigned char kQuantum482LenExtra[27] = {
    0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
    3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
};

struct Quantum482BitReader {
    const unsigned char* data = nullptr;
    size_t len = 0;            // bytes
    size_t bitPos = 0;
    int overrunBits = 0;       // zero bits supplied past the block end
    bool ok = true;

    void Init(const unsigned char* d, size_t n) {
        data = d; len = n; bitPos = 0; overrunBits = 0; ok = true;
    }
    int GetBit() {
        int bit = 0;
        if (bitPos < len * 8) {
            bit = (data[bitPos >> 3] >> (7 - (bitPos & 7))) & 1;
        } else if (++overrunBits > 8) {
            ok = false;        // truncated block (see header comment)
        }
        ++bitPos;
        return bit;
    }
    uint32_t ReadBits(int n) {
        uint32_t v = 0;
        for (int i = 0; i < n; ++i) v = (v << 1) | (uint32_t)GetBit();
        return v;
    }
};

// Arithmetic decoder state for one block. L/H are the current interval
// [L, H] within 16 bits; C is the next 16 stream bits (lookahead).
struct Quantum482Arith {
    Quantum482BitReader* reader = nullptr;
    uint32_t L = 0, H = 0xFFFF, C = 0;
    bool ok = true;

    void Init(Quantum482BitReader* r) {
        reader = r;
        L = 0; H = 0xFFFF; C = 0; ok = true;
        for (int i = 0; i < 16; ++i) C = (C << 1) | (uint32_t)r->GetBit();
        if (!r->ok) ok = false;
    }
    // Decode one symbol from a model; -1 on corrupt/truncated input.
    int GetSymbol(Quantum482Model& model) {
        if (!ok) return -1;
        if (C < L || C > H) { ok = false; return -1; }
        uint32_t total = model.cum[0];
        uint32_t range = H - L + 1;
        uint32_t freq = ((C - L + 1) * total - 1) / range;
        int idx = 0;
        while (idx + 1 < model.n && freq < model.cum[idx + 1]) ++idx;
        if (freq >= model.cum[idx] || freq < model.cum[idx + 1]) {
            ok = false;
            return -1;
        }
        int symbol = model.sym[idx];
        H = L + (model.cum[idx] * range) / total - 1;
        L = L + (model.cum[idx + 1] * range) / total;
        // Renormalise: shift out agreed top bits, with the E3
        // (underflow) mapping when the interval straddles the middle.
        for (;;) {
            if ((L & 0x8000) == (H & 0x8000)) {
                // agreed bit: plain shift below
            } else if ((L & 0x4000) && !(H & 0x4000)) {
                C ^= 0x4000;
                L &= 0x3FFF;
                H |= 0x4000;
            } else {
                break;
            }
            L = (L << 1) & 0xFFFF;
            H = ((H << 1) | 1) & 0xFFFF;
            C = ((C << 1) | (uint32_t)reader->GetBit()) & 0xFFFF;
            if (!reader->ok) { ok = false; return -1; }
        }
        model.Update(idx);
        return symbol;
    }
};

static bool Quantum482DecodeBlocks(
    int windowBits, const std::vector<Quantum482Block>& blocks,
    std::vector<unsigned char>& out, uint64_t expectedSize) {
    out.clear();
    if (windowBits < 10 || windowBits > 21) return false;
    if (expectedSize > 0x7FFFFFFFULL) return false;
    uint64_t sum = 0;
    for (const Quantum482Block& b : blocks) {
        if (b.uncompLen > 32768) return false;
        if (b.len > 0 && b.data == nullptr) return false;
        if (b.uncompLen > 0 && b.len == 0) return false;
        sum += b.uncompLen;
    }
    if (sum != expectedSize) return false;
    if (expectedSize == 0) return true;   // empty folder

    try {
        const size_t windowSize = (size_t)1 << windowBits;
        const size_t windowMask = windowSize - 1;
        std::vector<unsigned char> window(windowSize, 0);
        size_t winPos = 0;
        std::vector<unsigned char> result;
        result.reserve((size_t)expectedSize);

        const int slots = windowBits * 2;   // position slots in window
        Quantum482Model selector, literal[4], pos3, pos4, posLong, lenLong;
        selector.Init(0, 7);
        for (int i = 0; i < 4; ++i) literal[i].Init(64 * i, 64);
        pos3.Init(0, slots < 24 ? slots : 24);
        pos4.Init(0, slots < 36 ? slots : 36);
        posLong.Init(0, slots);
        lenLong.Init(0, 27);

        for (const Quantum482Block& block : blocks) {
            if (block.uncompLen == 0) continue;   // no-op padding block
            Quantum482BitReader reader;
            reader.Init(block.data, block.len);
            Quantum482Arith arith;
            arith.Init(&reader);   // coder restarts; models/window persist
            uint32_t produced = 0;
            while (produced < block.uncompLen) {
                int sel = arith.GetSymbol(selector);
                if (sel < 0) return false;
                if (sel < 4) {
                    int lit = arith.GetSymbol(literal[sel]);
                    if (lit < 0) return false;
                    unsigned char byte = (unsigned char)lit;
                    window[winPos] = byte;
                    winPos = (winPos + 1) & windowMask;
                    result.push_back(byte);
                    ++produced;
                    continue;
                }
                uint32_t length;
                int slot;
                if (sel == 4 || sel == 5) {
                    length = (uint32_t)(sel - 1);          // 3 or 4
                    slot = arith.GetSymbol(sel == 4 ? pos3 : pos4);
                    if (slot < 0) return false;
                } else {                                   // sel == 6
                    int lenSlot = arith.GetSymbol(lenLong);
                    if (lenSlot < 0) return false;
                    length = 5 + kQuantum482LenBase[lenSlot] +
                             reader.ReadBits(kQuantum482LenExtra[lenSlot]);
                    if (!reader.ok) return false;
                    slot = arith.GetSymbol(posLong);
                    if (slot < 0) return false;
                }
                uint32_t offset = kQuantum482PosBase[slot] +
                                  reader.ReadBits(kQuantum482PosExtra[slot]) + 1;
                if (!reader.ok) return false;
                if (offset == 0 || offset > windowSize) return false;
                if (length > block.uncompLen - produced) return false;
                for (uint32_t i = 0; i < length; ++i) {
                    unsigned char byte =
                        window[(winPos + windowSize - offset) & windowMask];
                    window[winPos] = byte;
                    winPos = (winPos + 1) & windowMask;
                    result.push_back(byte);
                }
                produced += length;
            }
            if (!reader.ok || !arith.ok) return false;
        }
        if (result.size() != expectedSize) return false;
        out = std::move(result);
        return true;
    } catch (...) {
        out.clear();
        return false;
    }
}

static bool Quantum482DecodeBlocks(
    int windowBits,
    const std::vector<std::pair<const unsigned char*, size_t>>& blocks,
    std::vector<unsigned char>& out, uint64_t expectedSize) {
    out.clear();
    if (blocks.empty()) return expectedSize == 0;
    if (expectedSize > (uint64_t)blocks.size() * 32768ULL) return false;
    std::vector<Quantum482Block> withSizes;
    withSizes.reserve(blocks.size());
    uint64_t remaining = expectedSize;
    for (size_t i = 0; i < blocks.size(); ++i) {
        uint32_t uncomp;
        if (i + 1 < blocks.size()) {
            if (remaining < 32768) return false;
            uncomp = 32768;
        } else {
            if (remaining > 32768) return false;
            uncomp = (uint32_t)remaining;
        }
        remaining -= uncomp;
        withSizes.push_back({blocks[i].first, blocks[i].second, uncomp});
    }
    return Quantum482DecodeBlocks(windowBits, withSizes, out, expectedSize);
}

static bool Quantum482Decode(int windowBits, const unsigned char* in,
                             size_t inLen,
                             std::vector<unsigned char>& out,
                             uint64_t expectedSize) {
    out.clear();
    if (expectedSize > 32768) return false;
    if (expectedSize == 0) return windowBits >= 10 && windowBits <= 21;
    std::vector<Quantum482Block> one = {{in, inLen, (uint32_t)expectedSize}};
    return Quantum482DecodeBlocks(windowBits, one, out, expectedSize);
}

// ------------------------------------------------------------- self-test
// Fixtures below were produced by a from-spec Quantum encoder in the
// test harness and validated byte-exact against cabextract 1.11
// (reference decoder) before embedding; expected plaintext is
// regenerated here from the same deterministic formulas. Compressed
// blocks are octal-escaped string literals, one per CFDATA block.
// fixture tiny: 1 block(s), lens [10]
static const char kQ482_tiny_0[] =
    "\321\141\142\176\032\137\050\360\000\000"
    ;
// fixture mixed45k: 2 block(s), lens [5104, 1767]
static const char kQ482_mixed45k_0[] =
    "\305\145\125\357\120\047\026\047\073\224\171\356\005\041\115\256\125\062\174\342\016\212\032\264\050\364\123\337\341\051\016\326\306\274\003\321\102\274\240\146\160\152\130\030\255\356\363\166\223\036\356\074\141\364\063\375\004\040\261\150\210\117\347\056\306\023\164\046\247\346\046\336\223\155\302\334\113\223\001\136\005\243\030\342\160\143\102\104\316\327\001\024\014\372\110\241"
    "\221\355\076\015\034\116\262\226\162\254\100\326\264\100\170\217\063\274\307\064\005\036\101\206\137\276\026\046\325\054\365\041\117\375\067\352\267\124\252\310\251\256\166\064\263\265\027\372\345\370\311\067\044\214\166\300\005\255\342\314\203\307\251\023\056\012\076\265\052\123\146\130\021\004\254\032\375\355\353\377\335\213\246\077\054\155\373\036\004\235\125\115\243\125\310\213"
    "\352\132\057\037\331\021\057\056\140\047\026\253\264\213\346\247\231\271\362\253\012\335\151\137\175\256\037\125\172\111\167\100\375\217\226\347\252\062\147\246\341\223\321\041\364\140\265\077\205\252\255\354\033\253\175\112\317\374\220\326\373\066\334\142\152\366\246\225\345\113\054\176\243\321\122\332\017\150\353\336\053\152\242\002\051\331\057\034\322\341\273\063\163\207\372\200"
    "\175\273\333\037\325\141\312\224\063\017\177\124\117\236\237\065\304\112\004\210\343\260\140\002\054\363\024\266\102\003\145\022\067\267\061\341\044\374\300\053\154\156\022\210\220\363\137\346\342\010\247\064\067\077\157\001\257\100\202\355\144\360\277\043\104\040\226\316\145\162\247\140\113\333\311\101\306\213\177\320\343\001\315\000\124\344\115\122\266\170\174\254\012\257\305\323"
    "\271\201\066\262\137\143\333\224\045\312\122\210\303\361\166\171\125\262\254\044\036\366\024\212\360\137\172\076\007\043\313\336\261\354\042\356\241\364\372\055\273\206\201\322\264\232\026\364\337\121\212\353\036\270\040\106\133\133\335\116\350\036\121\050\333\171\364\206\263\377\166\014\171\147\063\130\373\040\111\232\176\263\117\353\201\073\307\015\217\115\127\353\240\100\302\234"
    "\240\271\244\131\001\257\205\301\072\257\252\157\112\107\321\321\114\264\042\300\323\137\335\016\225\202\356\315\202\330\041\146\112\360\277\351\340\034\141\001\140\250\261\031\216\364\206\142\324\326\272\346\144\221\356\340\333\334\121\001\221\363\040\232\370\366\325\150\122\144\227\124\325\304\377\104\352\176\022\007\053\007\032\102\163\362\172\066\140\253\074\025\175\253\354\065"
    "\172\145\156\042\103\214\011\262\015\177\135\036\064\122\236\076\306\005\222\120\105\133\106\147\233\370\172\311\321\046\156\231\074\155\034\001\315\236\242\373\005\057\002\110\040\270\362\072\161\145\257\036\364\140\114\052\072\330\370\246\110\143\354\041\123\144\320\144\337\204\250\311\244\113\103\307\146\376\052\032\230\265\014\027\311\136\045\206\222\306\241\000\254\012\165\346"
    "\253\135\066\166\353\371\004\330\310\126\015\122\341\124\335\242\127\117\167\235\151\012\270\306\043\272\010\235\070\006\012\022\114\223\126\211\003\025\365\010\247\303\202\020\135\113\356\327\217\007\027\150\366\070\102\222\123\064\034\376\327\265\050\262\114\212\214\024\224\213\110\023\013\360\147\033\010\026\371\314\331\016\360\256\162\063\066\363\121\140\224\371\117\301\226\317"
    "\345\321\046\377\126\172\345\247\133\046\250\164\063\062\027\061\141\047\017\324\133\065\052\203\170\051\076\357\104\345\305\276\373\320\065\231\143\263\255\144\207\333\132\260\304\246\220\061\035\370\133\172\335\127\241\056\100\000\332\001\022\365\226\344\226\244\256\376\023\171\212\050\347\214\334\001\236\314\363\155\162\135\176\140\040\324\343\344\352\276\245\244\351\161\353\322"
    "\177\347\311\274\376\356\017\125\302\305\100\111\076\274\173\256\070\337\053\242\266\037\224\061\327\046\225\335\056\123\313\075\070\220\016\222\032\203\372\376\022\022\307\232\101\207\310\014\324\236\037\052\322\235\063\263\263\245\103\117\221\232\371\015\030\144\211\370\253\026\027\132\377\033\344\261\336\243\335\202\360\326\006\215\172\154\164\161\177\245\040\264\101\101\140\321"
    "\107\241\145\211\200\227\335\046\101\170\000\302\200\364\221\144\251\143\047\250\010\231\360\215\113\244\131\044\010\371\206\205\203\250\076\232\113\333\371\220\202\213\177\166\356\245\041\173\231\034\225\336\142\164\134\374\371\171\067\300\052\107\362\262\366\311\335\345\204\000\032\011\115\267\066\217\267\166\077\353\257\010\321\030\070\157\262\136\253\261\057\124\211\021\010\072"
    "\257\144\006\073\306\157\332\044\350\346\241\320\034\371\101\165\062\100\030\013\237\031\055\160\134\316\252\356\066\337\000\222\250\001\130\223\307\320\005\361\242\260\341\222\114\343\217\100\121\041\126\361\106\175\075\011\301\247\206\073\034\075\256\344\172\345\061\201\217\375\166\025\166\117\306\305\230\021\314\046\312\037\064\077\142\033\066\020\152\176\250\037\126\176\316\221"
    "\177\125\304\020\343\274\016\072\313\356\355\063\227\112\235\272\030\065\052\373\150\174\015\232\003\323\023\235\032\100\152\160\062\205\166\017\075\035\327\375\211\127\101\260\066\013\252\327\055\140\047\150\264\226\065\355\071\255\127\224\245\115\025\131\334\011\350\224\274\271\006\122\212\245\251\325\210\072\054\011\062\210\070\161\031\114\113\141\320\272\300\071\006\143\050\131"
    "\346\252\073\016\355\175\021\022\344\053\336\007\376\330\222\352\336\124\301\225\027\252\301\364\316\025\061\125\165\205\012\325\261\250\265\062\375\227\020\075\113\056\230\023\237\120\003\105\365\021\270\100\164\164\323\223\352\253\361\116\026\254\214\032\311\236\306\245\252\252\042\300\340\330\375\306\016\002\017\022\360\254\210\201\121\017\033\376\167\036\212\314\274\071\300\264"
    "\112\110\166\366\153\162\306\233\342\203\127\242\225\020\266\011\352\141\276\366\056\044\337\153\237\003\206\254\032\066\146\155\310\140\236\336\101\313\024\114\165\172\234\327\025\145\315\017\162\374\270\167\035\357\147\127\042\101\177\062\103\077\060\026\130\320\013\112\354\062\053\357\017\123\363\105\176\375\366\025\035\000\235\005\102\024\362\263\211\231\241\044\065\372\062\072"
    "\255\013\346\274\363\052\301\016\125\150\153\061\001\057\110\237\151\344\034\372\337\005\136\367\210\106\221\330\252\135\350\140\047\157\017\172\271\357\240\120\112\152\004\224\223\032\115\130\242\357\143\331\206\246\022\163\123\360\333\004\321\023\024\077\105\207\102\345\140\051\372\377\005\005\160\050\165\033\107\306\266\110\243\207\136\051\304\211\371\343\031\352\171\173\020\215"
    "\312\052\332\305\001\077\257\003\030\153\050\214\217\171\002\007\051\006\004\056\351\345\114\265\214\055\236\211\176\135\351\370\102\371\321\317\003\124\321\103\140\162\003\141\302\121\100\121\260\365\301\332\140\264\255\172\237\317\127\257\045\006\272\306\231\035\016\005\103\060\036\250\010\357\137\123\246\067\160\202\176\241\104\271\370\347\047\070\203\344\227\017\043\341\154\341"
    "\017\160\047\113\064\246\327\125\150\044\047\050\035\035\146\140\153\161\060\103\265\337\047\313\051\014\046\276\036\020\202\143\216\006\066\156\073\162\143\276\317\215\123\102\255\330\140\103\107\303\106\112\254\170\153\057\367\112\366\137\340\352\106\220\333\037\061\343\336\151\337\100\025\000\070\007\042\134\177\215\011\323\342\226\331\307\160\031\371\205\116\017\057\001\114\256"
    "\154\315\165\342\200\112\276\312\231\074\110\227\367\200\120\050\350\330\155\205\265\275\127\340\237\067\237\142\003\374\257\314\327\254\032\117\076\115\262\206\370\375\100\353\215\325\134\137\364\137\122\041\067\071\014\020\074\135\073\253\213\321\010\172\036\261\112\320\135\257\304\056\261\032\152\055\101\257\355\261\377\012\315\361\021\112\240\222\172\017\156\216\337\271\071\075"
    "\122\000\031\170\334\277\001\323\033\240\274\211\214\030\344\137\173\277\350\034\021\250\021\315\154\133\072\272\211\006\161\074\367\376\242\304\075\032\100\364\130\146\001\031\142\312\034\125\116\012\014\214\374\376\325\154\264\152\040\343\373\127\161\167\157\351\376\031\244\063\336\263\160\154\144\341\013\072\314\142\314\172\010\060\043\257\034\332\161\017\304\321\243\160\355\063"
    "\001\163\027\333\122\275\234\111\345\004\024\300\220\036\265\257\046\120\143\031\032\164\165\350\306\356\171\257\022\051\202\011\260\162\216\161\315\345\310\362\043\152\024\371\101\050\177\110\153\134\333\102\125\177\200\043\222\340\317\317\164\324\366\232\011\070\255\314\307\147\000\147\300\120\032\330\164\137\210\134\152\250\150\336\240\012\166\202\124\076\155\104\343\014\201\063"
    "\176\362\130\270\074\000\354\370\221\026\200\340\100\255\160\276\303\202\303\362\165\356\006\304\352\225\131\364\001\075\041\320\034\360\222\026\035\221\360\245\220\225\050\317\330\277\336\020\215\021\005\157\051\046\116\022\362\072\031\063\206\000\377\244\271\102\034\140\275\153\133\227\003\007\211\046\202\174\123\015\354\116\053\144\332\213\310\125\140\252\352\174\307\127\324\203"
    "\312\377\157\023\217\205\067\147\121\251\344\222\041\207\136\227\020\052\353\342\274\242\220\211\246\347\262\173\324\075\231\014\264\112\315\162\333\364\224\021\066\233\315\075\207\223\150\112\312\332\227\230\354\010\047\316\123\326\176\241\322\022\145\216\133\026\221\245\361\274\000\373\354\345\243\331\061\141\343\163\366\334\271\361\176\266\342\073\225\342\304\057\304\214\206\376"
    "\216\207\052\012\022\325\046\023\232\372\250\073\062\005\153\311\251\245\006\056\041\074\332\300\146\373\037\310\215\374\132\122\072\346\041\027\057\254\342\056\130\133\271\201\260\357\233\151\260\233\322\100\000\020\331\057\355\324\373\014\163\077\205\155\103\326\041\302\347\173\347\005\365\125\301\124\100\225\222\364\370\072\253\171\145\324\103\071\002\247\254\161\007\353\010\071"
    "\070\252\347\243\237\102\270\035\231\254\004\260\005\100\116\356\250\040\363\244\062\357\231\025\211\310\032\336\213\303\151\173\202\245\144\166\052\213\102\367\176\070\115\240\030\231\133\201\107\273\072\250\007\373\104\062\161\032\355\071\070\037\353\203\031\314\135\023\210\015\007\343\350\125\073\056\052\047\312\256\354\152\236\311\254\051\144\137\223\055\375\072\007\177\122\074"
    "\006\144\232\126\357\305\005\206\052\133\041\360\136\146\335\331\106\006\027\162\310\156\124\006\370\050\247\135\153\317\126\113\075\355\370\104\346\354\375\040\126\144\024\252\375\232\015\351\241\252\204\056\224\174\124\173\035\031\211\260\262\317\067\002\352\050\173\017\064\305\135\343\302\211\067\265\133\266\025\336\322\004\263\074\063\340\321\024\313\344\252\011\204\361\336\354"
    "\305\203\232\045\140\146\303\311\236\017\166\265\272\323\042\005\355\265\156\212\102\165\053\313\021\105\255\301\337\263\227\172\066\022\243\274\032\367\010\235\256\120\245\034\235\300\315\203\042\324\347\265\255\256\326\211\245\123\354\146\335\020\256\261\056\220\014\266\107\345\162\075\316\214\347\032\175\054\211\017\077\001\044\233\375\130\045\160\362\244\324\201\243\157\223\046"
    "\260\233\120\127\162\340\025\211\060\302\130\205\220\204\061\173\051\151\043\010\333\151\024\260\036\034\344\327\216\125\026\034\053\270\036\102\161\077\111\207\057\035\346\170\307\135\170\165\011\057\117\303\046\173\073\310\253\347\055\067\365\210\246\357\272\373\252\255\372\072\114\167\052\000\252\201\127\206\143\255\157\363\154\020\125\302\252\064\367\270\147\236\255\243\345\145"
    "\041\057\001\062\013\300\331\253\242\007\025\030\234\057\105\025\366\052\047\062\233\124\325\142\260\251\175\256\020\072\251\320\345\040\262\236\066\176\241\075\006\100\056\334\241\077\271\020\262\304\127\254\214\105\106\267\116\312\243\046\137\057\152\371\042\356\142\237\345\367\314\256\323\207\231\350\252\011\230\254\236\331\230\053\124\007\276\123\214\200\343\267\122\225\215\351"
    "\246\263\141\123\263\212\375\141\125\106\263\076\241\166\144\235\217\250\217\133\333\155\177\066\015\213\104\133\121\227\214\132\141\145\341\363\002\245\343\230\110\045\060\261\050\144\241\337\216\064\057\105\114\263\176\102\314\072\173\356\215\032\220\043\244\354\377\023\343\212\207\126\130\076\244\333\351\055\150\002\154\364\313\225\107\302\155\014\066\200\231\142\102\274\201\370"
    "\260\305\330\052\323\002\103\251\104\031\227\316\167\136\030\205\234\252\127\256\160\116\223\021\236\331\166\365\221\250\202\241\264\377\352\140\037\243\212\300\041\314\257\355\370\205\071\170\375\271\170\070\074\223\353\315\115\052\347\067\017\145\331\266\201\273\117\317\152\140\261\104\150\377\173\173\161\013\270\262\312\357\064\072\152\262\150\137\057\025\347\344\023\263\034\235"
    "\373\124\320\331\005\017\320\204\023\152\252\347\141\126\251\061\060\056\054\065\017\144\257\262\265\227\305\133\157\357\022\261\307\014\036\056\120\026\105\006\375\134\117\131\123\066\344\035\173\342\021\120\251\375\307\373\373\230\156\017\132\211\264\032\133\146\371\253\256\104\250\215\012\215\065\310\164\065\140\027\215\371\001\001\073\372\040\256\372\057\311\343\054\156\162\131"
    "\372\152\174\100\027\301\171\213\362\320\135\305\070\106\235\337\315\172\316\111\011\075\045\035\024\226\360\313\251\345\073\371\161\040\245\344\030\103\135\252\261\060\072\274\240\104\223\337\264\251\150\115\300\342\243\352\324\306\137\256\332\167\144\276\322\332\000\346\055\157\240\355\361\354\275\360\337\335\216\220\222\152\153\325\114\130\374\117\141\073\350\052\151\247\135\220"
    "\336\124\105\021\175\254\021\237\131\375\055\022\270\370\044\263\240\111\061\346\330\231\360\247\026\134\261\033\034\372\103\104\221\277\251\003\347\166\016\114\111\036\233\027\055\021\216\066\072\342\216\165\240\253\222\310\032\107\006\276\343\315\116\174\144\164\034\015\273\306\131\140\263\330\160\265\166\021\237\341\010\250\250\237\311\145\124\163\002\212\330\175\303\062\143\004"
    "\352\117\110\253\160\137\242\120\031\065\270\135\243\231\076\313\263\306\012\152\236\101\144\356\020\040\045\063\270\142\331\162\246\111\126\205\253\231\100\214\021\136\020\153\362\321\353\222\113\123\032\341\244\017\356\150\223\017\151\175\065\360\325\137\314\217\357\202\273\172\266\375\023\040\010\366\004\312\211\103\007\127\202\246\001\044\325\157\377\315\246\263\072\202\266\176"
    "\015\253\341\264\013\246\055\376\201\272\276\066\217\015\261\040\073\101\117\042\264\021\161\111\352\357\277\211\133\377\246\240\136\014\307\200\350\135\254\303\013\175\064\310\052\021\046\130\173\315\053\074\300\051\301\233\144\011\210\344\201\356\310\113\346\242\155\245\213\377\025\065\113\321\077\013\130\133\375\135\230\263\230\316\062\174\363\352\226\205\030\305\234\275\161\112"
    "\051\134\054\001\364\240\152\221\070\064\227\177\156\304\054\033\032\041\010\075\347\376\310\073\147\070\022\267\153\260\001\136\323\002\012\006\213\247\174\205\337\221\174\230\065\004\022\222\163\034\141\140\146\000\274\203\126\041\156\261\024\231\246\065\323\074\375\152\065\141\136\021\344\351\301\056\214\266\354\335\166\253\156\151\027\307\210\310\202\316\202\301\077\300\044\135"
    "\314\021\035\036\310\257\060\135\274\114\363\033\261\301\333\175\316\235\150\223\344\237\343\117\240\227\203\100\206\170\143\002\221\355\324\177\033\037\330\102\273\270\124\172\020\021\306\222\173\304\037\123\331\153\206\120\250\265\051\347\154\017\326\037\255\305\346\152\302\040\044\352\315\200\237\270\227\344\117\164\107\335\063\313\330\276\132\111\052\275\041\105\363\132\144\131"
    "\031\172\322\142\150\046\207\331\366\243\322\110\055\136\223\245\057\051\306\317\333\371\243\036\207\276\110\037\105\152\221\335\216\001\114\076\226\036\041\175\254\263\277\367\363\200\222\170\055\317\215\364\133\016\032\202\325\114\054\110\132\336\042\052\104\075\304\133\375\154\267\056\136\077\346\227\151\116\212\137\242\145\041\317\056\222\323\316\022\232\167\047\105\372\010\157"
    "\174\362\216\235\150\321\033\265\017\146\310\063\113\206\167\244\337\132\135\043\365\030\366\311\014\131\132\275\257\003\033\276\121\107\131\106\032\303\055\174\044\320\225\000\304\025\074\032\253\241\267\152\121\045\201\111\325\145\237\022\005\260\272\301\236\324\044\173\136\024\200\161\126\220\053\012\217\371\113\125\244\313\342\120\271\221\113\105\010\165\054\150\167\170\301\344"
    "\142\356\026\100\151\034\056\262\353\006\074\316\243\010\316\133\164\112\104\071\252\331\213\102\365\355\173\177\061\004\325\223\066\321\272\062\053\323\020\025\127\312\047\052\377\030\332\267\035\012\161\272\114\377\024\017\317\050\113\153\061\337\351\346\031\336\004\376\345\054\270\132\024\110\217\141\115\011\124\034\307\054\357\347\213\207\321\023\003\034\106\213\365\133\327\202"
    "\240\162\035\214\270\070\356\341\005\312\141\262\070\171\130\011\240\315\023\143\033\011\172\162\203\122\153\336\005\363\021\214\325\113\013\227\252\134\001\373\355\275\126\200\032\213\066\327\144\351\312\312\233\137\177\217\106\020\130\134\255\352\370\250\116\140\367\171\366\101\152\306\356\060\025\304\203\032\272\155\167\102\076\264\352\103\017\264\321\134\301\346\037\343\374\042"
    "\123\011\370\003\014\007\227\242\112\026\376\040\233\175\217\161\251\301\067\100\005\056\005\015\041\331\303\320\061\074\377\112\145\234\265\035\103\235\324\300\147\045\201\056\061\254\030\321\012\006\255\224\104\032\177\060\206\273\202\240\057\334\266\345\132\105\374\344\073\010\261\101\042\363\312\177\124\336\153\363\173\006\104\320\305\060\257\035\147\376\355\212\147\260\163\114"
    "\115\166\334\022\346\205\107\006\046\123\373\131\106\120\332\155\071\164\315\053\201\145\302\315\151\016\125\212\266\024\261\222\013\337\037\025\047\003\315\044\040\125\067\312\074\254\040\217\043\153\235\134\114\064\220\156\073\035\175\314\161\240\011\145\352\254\026\133\205\370\264\067\075\132\112\116\315\021\156\076\251\123\062\107\010\171\356\112\346\353\165\154\011\051\011\344"
    "\154\102\321\202\240\246\260\004\071\121\151\221\276\254\007\162\274\045\103\214\357\163\014\235\277\221\077\203\020\267\032\106\110\106\036\021\257\115\315\353\051\214\053\370\116\222\364\000\174\002\011\047\347\272\342\265\333\226\116\353\243\106\276\351\023\270\031\263\216\331\154\113\247\300\134\154\345\007\060\345\036\243\351\031\005\124\276\023\007\300\372\275\076\310\160\164"
    "\362\210\065\213\060\022\262\123\016\301\071\212\211\122\061\176\346\346\022\151\113\021\305\054\250\250\252\030\373\046\002\304\141\075\261\024\107\326\103\165\271\207\005\273\157\302\377\161\276\243\340\056\010\204\353\342\136\014\113\200\236\163\162\136\105\126\244\106\210\115\213\341\246\201\100\355\154\075\013\140\176\213\125\345\041\222\070\374\045\261\300\370\230\377\037\025"
    "\120\006\301\343\120\014\011\213\356\110\100\003\162\163\217\316\045\200\007\011\345\366\017\170\114\227\172\153\062\064\372\346\367\154\213\315\326\166\002\316\276\003\103\214\106\360\345\072\215\075\024\166\020\327\203\224\303\267\374\246\206\371\203\123\151\107\155\374\030\153\275\244\202\156\110\064\046\303\027\045\301\212\375\111\377\040\070\355\105\114\243\275\365\354\165\116"
    "\302\360\013\363\244\020\155\207\273\343\336\105\023\342\142\011\062\240\072\024\132\101\036\127\103\240\172\343\165\367\253\216\342\066\101\340\262\107\010\272\360\316\253\120\273\070\171\240\234\003\307\110\365\044\035\101\341\043\002\076\365\376\310\144\051\110\340\241\163\143\114\362\310\151\027\276\330\306\262\133\044\224\160\010\010\133\114\163\301\323\360\036\317\065\064\030"
    "\251\043\262\247\342\322\107\306\271\127\314\024\131\324\075\200\237\342\131\242\201\033\304\134\127\173\357\137\104\376\051\331\347\260\171\133\111\200\120\051\270\137\112\146\367\152\373\213\033\356\106\031\353\164\277\160\126\141\100\311\255\357\253\346\371\060\111\270\240\000\370\107\271\335\166\024\377\116\100\346\341\262\265\135\371\237\371\261\330\113\004\024\116\123\234\221"
    "\200\313\156\232\135\124\216\335\041\022\074\257\360\007\364\337\206\266\305\023\067\374\077\346\114\312\306\034\052\340\154\037\133\256\260\030\104\110\070\206\237\250\046\262\161\354\363\260\164\101\226\106\064\004\137\355\125\341\351\132\240\174\127\334\017\241\201\075\242\227\053\217\040\010\265\323\170\205\346\057\354\353\070\040\027\253\005\062\135\367\253\357\247\115\261\052"
    "\352\026\302\120\206\221\030\237\135\206\316\126\006\357\371\176\314\053\314\251\361\030\313\324\003\056\031\241\340\225\204\237\050\327\100\103\000\271\022\206\025\256\212\146\256\045\134\355\262\235\114\370\105\242\323\015\007\011\121\062\243\254\357\146\005\207\257\200\143\121\042\020\161\356\047\320\210\146\266\044\341\111\251\021\126\104\363\153\157\005\350\222\222\112\151\271"
    "\240\216\207\034\043\014\071\371\343\360\115\230\027\346\226\164\241\105\037\257\377\340\333\307\254\363\316\371\327\312\142\067\261\005\001\034\044\134\250\313\203\140\154\053\117\131\276\102\154\124\353\041\006\121\260\123\112\307\072\360\127\377\345\265\213\070\043\273\376\142\321\035\140\342\345\221\332\111\027\160\243\172\202\244\202\032\237\072\027\127\306\305\200\311\314\200"
    "\044\037\070\256\334\100\345\055\152\044\302\125\376\163\041\127\236\145\367\000\273\273\151\266\070\331\125\276\167\112\227\150\342\177\355\162\252\220\037\235\233\154\336\315\063\247\151\143\233\305\264\013\360\172\323\256\357\060\234\162\031\233\330\305\302\101\254\333\207\353\043\031\353\222\043\200\055\311\200\031\346\146\220\307\263\156\143\247\277\237\123\011\131\313\042\331"
    "\250\261\245\237\260\061\123\344\036\134\000\112\300\002\150\000"
    ;
static const char kQ482_mixed45k_1[] =
    "\074\320\142\113\267\164\233\350\160\015\347\325\105\363\223\361\152\207\257\326\211\043\251\364\360\275\207\302\271\201\063\211\033\205\025\023\333\317\302\054\347\350\121\206\357\310\362\132\235\001\233\030\122\067\062\032\351\033\003\331\012\117\277\142\063\231\111\365\364\133\212\023\346\331\167\344\313\357\271\031\005\233\077\110\244\337\353\120\020\252\113\331\274\057\041\127"
    "\045\023\227\336\301\020\052\207\326\075\067\344\061\154\124\336\031\072\016\322\175\141\307\342\213\207\124\266\160\204\302\352\131\245\214\356\371\303\110\213\034\272\114\014\370\305\074\111\034\012\043\244\223\353\346\040\214\072\107\004\376\066\210\246\207\010\016\206\313\041\003\023\312\346\037\062\230\016\303\073\061\323\162\233\001\277\010\063\270\042\050\333\015\036\112\311"
    "\050\007\375\115\000\074\377\146\277\045\263\146\021\266\074\341\364\076\315\151\032\232\207\230\114\113\251\146\105\127\111\141\357\200\036\076\072\247\312\045\015\212\120\001\210\076\132\244\023\133\265\331\121\143\231\220\217\266\016\206\234\350\020\311\127\231\200\171\346\153\124\267\141\017\111\241\151\350\362\014\226\064\301\033\023\175\120\026\133\265\133\131\177\151\070\173"
    "\241\070\231\003\251\040\132\027\076\113\152\124\207\055\126\237\153\032\347\142\007\131\122\352\012\134\155\074\135\214\254\346\132\262\101\124\155\345\105\214\015\014\052\361\153\073\137\037\235\216\240\304\114\337\251\372\262\373\062\312\120\203\116\157\331\270\030\362\175\130\366\364\064\223\340\332\354\351\071\165\354\242\124\143\004\171\036\056\377\275\157\136\035\253\161\027"
    "\113\244\034\277\344\030\124\160\125\270\204\115\120\115\013\145\054\330\342\150\035\203\253\100\221\142\123\171\302\252\041\217\336\351\270\336\241\032\066\336\001\141\203\157\002\267\223\174\230\165\030\203\207\036\206\225\261\266\224\302\276\016\000\204\330\176\263\220\162\232\314\375\332\232\050\273\324\276\322\034\236\016\346\373\074\033\211\116\345\265\322\065\025\303\075\331"
    "\127\055\126\122\273\302\200\021\301\160\122\270\375\012\041\373\226\114\137\310\020\334\176\264\153\106\152\011\012\217\126\260\153\226\300\272\225\135\237\050\307\034\272\214\002\001\054\311\025\010\110\013\060\174\355\304\353\225\224\076\155\034\235\226\235\317\200\264\050\323\317\003\214\176\054\015\007\314\352\205\277\156\316\245\201\226\154\357\031\112\272\305\244\377\236\203"
    "\103\361\123\024\077\374\001\271\214\071\272\232\324\106\360\355\013\005\012\145\043\223\336\241\046\124\144\324\264\146\007\223\324\114\012\252\367\060\023\214\376\350\361\115\243\310\163\362\224\160\254\120\133\065\050\031\337\121\370\265\127\344\331\345\315\065\170\313\361\161\251\307\257\306\357\177\041\127\046\054\143\226\342\252\155\117\355\311\053\072\342\207\114\177\062\073"
    "\257\116\222\230\153\156\152\321\350\134\030\061\077\315\357\062\373\277\041\257\022\221\360\200\211\070\201\275\160\167\027\005\067\375\112\177\370\030\030\326\327\214\006\026\075\221\241\221\172\221\222\321\227\104\102\267\164\033\207\200\342\220\341\211\325\165\312\002\300\156\311\107\351\244\027\101\366\175\065\264\227\043\335\112\114\100\077\051\267\211\103\062\137\135\070\320"
    "\065\272\010\121\316\052\272\020\204\063\041\066\044\320\262\157\373\060\047\015\032\000\307\005\217\360\101\226\170\135\110\272\006\136\026\330\042\067\137\072\016\117\054\352\054\310\115\146\270\106\237\225\226\025\000\242\251\027\330\275\145\204\333\002\203\243\314\106\230\274\231\341\042\322\271\335\174\071\214\355\220\215\061\102\166\264\250\377\106\141\001\212\074\277\252\207"
    "\203\251\336\071\214\174\315\363\363\154\331\274\307\264\220\137\366\235\117\312\156\227\173\046\371\110\252\170\156\311\105\241\024\341\067\165\131\111\370\071\045\112\200\073\222\114\037\163\237\212\257\015\344\025\022\330\204\264\242\000\135\324\316\320\113\210\027\364\076\260\222\175\021\234\351\256\216\333\164\366\367\200\361\071\155\350\241\055\276\267\056\175\250\366\336\117"
    "\034\070\336\201\177\261\204\036\276\260\227\004\325\234\137\351\342\235\331\107\334\337\110\306\366\054\036\113\150\032\160\243\041\060\304\214\071\023\106\043\352\021\340\041\333\236\306\360\120\210\020\255\254\133\137\253\254\051\061\336\352\217\355\001\007\143\372\126\117\373\116\005\201\007\045\223\241\001\162\141\135\021\255\032\127\241\325\345\173\312\066\216\272\006\143\255"
    "\147\366\015\016\056\263\205\365\234\140\175\006\266\316\104\025\130\025\170\130\001\353\126\222\002\134\170\375\263\341\203\025\263\041\121\334\276\034\127\270\263\306\060\107\236\322\326\050\305\234\001\070\074\026\354\016\067\113\133\216\117\025\274\076\335\144\271\266\020\173\231\026\023\121\277\344\043\060\301\343\153\221\170\237\251\202\254\125\101\216\156\240\154\162\113\303"
    "\343\331\003\124\257\041\112\043\123\311\232\171\266\262\214\022\140\301\073\304\103\117\143\275\354\304\033\267\060\257\137\077\353\121\012\200\333\371\135\365\262\104\315\317\367\316\035\365\367\146\320\314\145\212\214\301\042\125\354\022\064\005\012\023\330\052\256\116\015\124\017\211\226\157\005\314\106\327\106\012\062\353\375\104\214\077\365\146\164\206\325\012\346\350\343\022"
    "\034\216\110\360\245\271\233\125\363\303\072\037\272\023\101\276\237\130\260\227\164\047\002\246\365\325\063\040\213\140\003\353\045\157\344\320\247\105\036\027\001\362\025\226\135\234\206\112\230\272\045\371\147\301\250\143\201\347\157\207\301\145\353\021\015\237\141\273\005\367\351\135\316\354\137\261\072\350\150\111\124\364\321\351\322\100\004\150\203\063\127\120\125\040\326\065"
    "\366\036\245\315\106\033\271\112\242\356\062\057\175\016\104\143\105\012\335\365\005\237\230\252\234\177\271\313\262\367\034\026\142\225\074\022\103\004\135\210\113\262\134\014\300\064\204\252\073\065\041\252\341\255\076\071\012\261\270\131\317\130\042\053\352\111\340\060\303\356\046\005\201\251\154\245\221\376\052\152\313\031\203\031\105\164\307\316\025\325\252\062\033\157\114\317"
    "\247\057\346\057\251\071\017\127\102\301\115\270\230\235\234\120\234\217\336\020\053\251\211\116\173\034\110\100\362\235\232\230\327\353\165\011\002\272\124\341\173\332\075\132\234\173\345\072\025\122\323\353\114\077\214\374\026\011\376\334\316\362\151\171\330\065\246\256\215\005\126\366\053\252\152\010\241\322\161\270\013\103\053\317\254\153\131\104\136\212\034\267\370\043\014\355"
    "\370\240\115\366\366\361\376\022\242\004\076\065\252\142\067\070\102\151\147\027\177\343\260\000\145\355\334\166\231\302\013\270\353\160\075\346\025\207\240\305\020\151\266\354\376\322\202\334\216\056\133\346\051\065\276\015\006\151\337\356\022\367\062\156\320\062\067\252\122\360\022\153\222\225\143\075\207\076\011\007\230\031\266\100\335\314\066\012\351\306\356\345\204\106\347\065"
    "\155\373\137\171\322\251\277\000\010\070\357\164\226\131\276\325\037\273\147\336\036\221\253\350\014\354\330\007\157\343\016\006\310\163\374\060\153\270\046\131\202\124\261\154\350\041\211\141\327\300\350\126\240\364\062\112\014\361\211\326\124\041\316\036\114\057\014\142\347\121\256\335\234\134\031\200\157\276\152\071\000\030\241\346\215\344\330\071\337\323\314\066\012\275\120\125"
    "\052\161\120\230\016\304\143\035\215\006\154\377\206\140\366\264\345\074\225\334\016\066\137\264\365\125\223\261\024\031\004\026\034\266\320\130\000\070\000"
    ;
// fixture bin8k: 1 block(s), lens [8354]
static const char kQ482_bin8k_0[] =
    "\331\326\277\121\063\273\123\154\065\060\265\022\264\345\021\014\116\012\224\121\215\366\032\174\140\261\304\266\152\367\367\164\261\114\274\113\012\141\356\232\270\053\113\060\042\326\366\106\043\123\124\377\205\060\004\144\375\114\140\376\270\213\161\127\214\304\232\073\266\042\130\235\132\156\020\034\227\163\352\244\122\250\044\221\275\125\050\077\036\103\205\321\251\270\110\141"
    "\120\010\254\353\361\270\201\165\261\243\236\266\114\251\026\100\103\304\365\140\112\046\233\035\067\157\306\104\306\217\303\056\015\030\334\136\140\316\303\331\201\324\140\333\333\162\247\334\361\336\311\330\175\071\124\034\131\166\265\271\232\100\112\027\222\360\127\366\055\130\103\171\032\351\133\063\215\105\001\231\245\373\363\135\124\357\111\305\132\223\223\066\254\112\227\362"
    "\065\350\034\045\051\252\244\063\046\010\132\276\040\120\056\343\001\205\046\325\370\217\143\060\034\302\142\114\262\056\251\060\066\136\307\235\145\246\023\344\073\375\155\056\024\167\303\075\250\166\201\033\056\023\276\177\002\210\142\347\216\224\343\002\157\020\206\002\217\316\336\241\127\003\370\370\045\205\211\211\211\170\330\111\216\132\110\220\036\103\240\344\073\313\176\151"
    "\341\213\135\130\202\074\246\347\213\117\074\302\351\201\336\056\246\155\364\117\117\113\333\245\210\262\033\144\150\325\164\071\005\144\136\044\255\111\354\141\004\123\304\330\220\173\371\267\015\052\316\262\040\116\224\216\027\014\072\322\314\342\100\270\337\277\273\205\314\375\337\013\035\303\001\001\301\243\155\316\236\061\000\173\017\102\124\160\137\017\046\056\003\025\250\235"
    "\302\030\200\301\222\112\244\020\276\050\167\316\203\373\263\266\126\333\012\036\001\327\352\102\173\001\054\210\205\045\105\016\073\377\322\357\024\232\323\070\000\304\042\334\010\301\277\263\171\226\202\260\231\340\357\027\164\146\341\100\036\213\321\125\274\352\173\243\072\347\172\322\362\375\337\144\235\367\056\267\213\032\224\110\161\334\140\350\172\222\124\154\313\265\276\377"
    "\262\340\023\341\123\156\170\207\302\364\374\213\306\331\067\257\076\074\003\137\007\154\314\023\060\244\263\340\247\311\241\342\005\062\131\116\005\045\143\250\040\005\250\007\250\002\244\111\152\337\306\040\242\344\113\105\077\211\337\141\304\327\342\336\027\066\225\071\164\166\203\100\256\333\037\173\201\247\212\063\014\362\024\056\010\112\335\165\052\100\277\046\324\327\365\167"
    "\305\323\020\241\341\141\317\236\335\377\070\077\216\230\307\346\371\210\321\303\367\100\350\136\215\366\054\053\354\146\103\361\325\212\333\247\105\051\272\011\127\345\324\160\011\173\126\261\152\114\063\370\033\056\115\261\224\073\331\320\343\000\162\054\060\271\164\023\252\266\006\200\353\056\266\314\043\156\266\142\206\245\261\256\233\244\172\044\336\255\017\014\005\246\124\015"
    "\233\131\125\124\356\253\225\313\001\102\231\171\001\333\337\005\332\305\016\110\363\312\253\240\254\351\251\124\107\127\312\236\127\354\316\076\010\210\354\361\124\226\337\335\361\126\321\113\054\200\277\333\256\317\174\323\047\025\333\374\150\246\145\077\123\357\037\056\134\166\305\030\311\367\231\133\254\310\321\021\307\066\204\131\170\027\065\037\255\133\220\257\102\247\022\325"
    "\125\241\160\116\207\001\213\051\163\132\315\356\026\323\122\205\105\005\367\021\371\366\070\270\000\006\025\305\112\370\251\301\166\110\300\250\036\107\236\260\142\272\115\201\264\212\117\146\041\233\026\265\336\114\022\053\117\036\322\235\034\075\004\170\243\343\233\375\321\275\200\213\373\041\276\326\224\311\174\374\145\341\243\314\303\047\250\305\247\271\172\162\215\353\347\265"
    "\214\066\321\310\165\176\027\372\216\116\045\267\302\213\245\122\352\333\306\370\046\321\136\013\276\011\076\054\011\151\026\322\257\127\107\165\103\301\161\243\147\041\311\253\026\256\015\365\125\042\104\321\252\350\056\344\135\365\077\122\373\214\317\322\056\067\156\021\137\216\013\013\305\012\234\233\267\243\036\027\221\313\315\214\310\126\177\224\353\133\367\010\257\014\071\345"
    "\033\106\040\146\013\166\172\251\020\125\115\202\112\170\375\176\235\015\322\344\070\105\156\366\164\170\374\341\362\336\342\040\205\364\304\372\376\174\104\324\151\024\103\004\313\323\336\277\275\146\301\317\342\250\264\010\376\204\137\320\072\351\365\302\356\340\237\151\147\021\236\342\057\172\372\167\251\244\057\300\320\125\175\100\100\333\003\334\374\372\254\140\172\303\030\116"
    "\257\111\235\077\060\250\073\173\376\303\275\172\073\124\311\341\221\204\360\251\331\366\275\046\125\234\246\123\020\174\033\151\273\104\066\327\207\052\305\123\122\366\365\236\357\264\070\057\362\125\166\214\036\267\272\055\204\304\127\212\333\050\035\227\233\117\041\236\067\257\122\275\257\064\253\011\037\306\351\161\345\042\246\274\014\267\064\052\100\111\164\366\041\025\206\252"
    "\001\043\257\036\210\160\126\140\127\062\223\265\102\002\031\355\300\160\270\374\217\107\071\072\064\104\005\154\377\126\232\020\102\216\243\123\345\056\346\044\341\046\004\241\105\214\024\034\251\230\232\065\227\353\172\102\230\227\246\213\035\350\102\130\211\206\326\275\366\075\371\111\372\164\357\053\323\372\154\076\247\035\345\274\144\220\312\132\327\277\007\175\242\275\354\321"
    "\316\343\157\045\273\041\037\061\374\305\275\146\066\240\054\140\127\110\011\261\332\254\377\116\330\031\243\021\040\103\133\264\066\010\276\172\325\302\207\246\341\332\301\223\165\312\330\164\263\076\117\340\320\323\075\360\263\116\344\264\054\251\302\251\164\143\132\263\215\301\162\354\253\330\355\337\277\060\176\051\064\244\205\354\261\271\262\063\347\160\234\200\040\321\317\254"
    "\072\147\350\164\321\025\070\143\211\240\326\371\366\354\030\356\331\022\030\224\377\311\141\052\302\140\107\301\245\323\347\044\313\275\165\320\142\133\350\142\237\210\065\307\167\152\333\032\156\076\131\333\302\171\372\157\036\046\176\142\325\340\144\235\367\104\370\043\361\365\033\226\025\160\227\056\022\111\054\114\221\337\267\263\161\036\027\164\244\222\151\230\350\154\043\236"
    "\233\253\073\375\035\075\332\246\051\200\300\277\156\223\247\323\015\000\005\046\135\104\042\340\052\242\255\016\305\031\364\211\153\252\110\152\044\072\105\154\023\351\165\023\212\311\372\243\006\352\333\167\124\111\260\170\052\225\235\102\317\320\136\330\016\145\207\264\145\102\251\166\204\005\072\036\325\012\316\040\355\306\164\200\012\300\352\237\236\232\121\366\266\151\001\120"
    "\063\325\166\330\321\320\072\203\253\376\267\206\317\015\004\000\016\076\173\173\154\246\115\147\315\245\306\355\150\365\314\342\165\120\256\107\111\233\222\027\157\265\123\171\241\025\376\143\071\303\270\016\254\034\120\233\245\013\044\207\005\371\306\006\261\266\111\341\025\003\241\130\304\327\124\112\000\354\104\174\306\256\066\342\052\364\034\223\240\253\150\121\275\252\032\034"
    "\212\033\055\060\374\144\266\342\237\155\236\054\316\030\314\355\032\276\071\253\272\146\166\147\201\366\115\337\157\246\167\306\076\001\120\366\164\117\301\241\157\053\156\200\263\376\230\302\326\140\215\320\203\117\325\302\135\170\166\101\112\201\024\242\126\136\337\076\267\025\104\221\172\104\033\125\152\270\271\323\035\130\106\125\007\131\251\263\366\356\161\222\301\162\213\255"
    "\021\331\126\344\371\310\253\015\273\163\267\120\121\143\203\130\025\173\237\044\001\333\273\213\375\272\120\112\102\224\260\230\355\043\125\012\324\056\330\131\041\373\302\343\301\030\271\337\171\172\133\353\042\121\127\031\321\272\060\103\317\241\377\142\304\005\232\042\045\375\151\303\153\224\244\337\245\362\220\271\156\233\060\242\277\264\201\361\172\325\042\272\361\264\155\044"
    "\026\360\263\237\262\361\134\043\236\034\045\307\243\117\173\053\043\355\004\331\027\111\351\333\045\330\051\067\333\063\061\357\312\053\073\067\266\071\002\130\070\320\065\165\321\377\105\076\131\324\355\113\332\030\005\322\307\175\003\343\263\171\054\203\300\016\051\101\316\362\364\206\254\152\351\160\156\172\034\071\036\345\173\037\015\372\277\205\032\111\013\123\340\234\277\351"
    "\216\370\327\371\011\061\316\246\046\364\215\114\056\143\160\342\331\162\337\116\100\064\151\157\274\372\272\042\241\023\331\045\055\143\212\353\031\105\142\331\073\011\373\003\303\026\076\325\170\303\224\052\053\220\355\270\103\137\315\242\225\301\052\204\243\327\321\330\113\310\333\103\265\311\152\102\243\004\160\274\003\275\113\272\001\017\225\324\073\105\311\132\304\373\252\200"
    "\367\217\073\262\231\145\206\226\307\120\242\224\044\333\232\136\264\116\010\075\274\317\030\022\320\346\336\146\077\153\063\151\216\232\052\201\047\352\221\165\170\104\207\266\077\233\362\147\037\377\204\006\267\022\246\331\037\371\223\323\137\222\065\141\045\144\323\236\103\046\105\052\377\226\173\221\372\113\130\351\012\154\205\262\303\344\125\105\104\050\121\130\057\365\077\146"
    "\316\334\333\125\326\141\120\127\122\157\262\370\355\300\034\062\334\062\272\352\054\055\021\154\241\065\101\035\137\167\127\264\121\336\325\032\275\003\104\301\322\011\021\371\175\352\312\101\200\175\131\121\056\137\223\232\023\035\051\165\235\242\344\221\152\307\237\045\130\151\134\276\322\251\042\332\155\342\053\373\272\012\262\253\115\303\367\071\055\053\005\012\205\071\304\103"
    "\205\116\066\355\065\023\332\060\067\024\324\333\314\234\144\151\104\222\363\050\117\054\270\005\117\355\150\176\074\232\315\350\006\213\003\077\307\225\262\316\250\013\110\255\260\042\045\133\246\133\244\154\302\215\146\301\156\210\317\045\047\230\266\017\066\150\351\327\263\030\061\165\210\304\220\077\361\022\021\203\271\121\362\043\276\007\174\230\362\301\147\361\366\053\370\150"
    "\350\131\152\201\060\350\202\120\152\066\277\310\050\062\044\317\243\045\336\251\272\224\216\365\125\072\047\365\317\072\045\011\242\145\377\176\054\172\271\276\352\202\171\246\051\274\071\230\125\145\071\156\244\336\024\042\006\232\312\000\060\354\013\070\301\364\103\217\000\201\070\267\122\224\320\261\170\166\013\154\111\006\330\376\242\116\163\042\265\216\125\003\040\346\376\025"
    "\204\241\005\273\133\364\142\220\053\046\316\361\016\367\300\015\121\310\352\206\100\233\135\010\320\162\201\014\134\212\054\130\163\124\131\303\211\260\076\331\322\131\100\011\214\271\120\160\101\270\136\201\075\230\031\021\101\064\322\326\215\061\153\101\221\015\300\365\167\310\374\064\222\347\040\360\315\216\203\311\103\227\312\334\256\001\155\000\162\013\354\250\215\014\041\207"
    "\043\007\345\055\335\020\225\144\311\230\204\355\047\306\343\104\043\221\250\130\253\205\000\250\002\372\300\037\361\112\333\260\007\221\173\051\204\010\005\276\311\273\174\345\237\276\127\134\105\177\135\356\047\102\367\017\123\177\066\241\157\033\351\216\265\265\224\110\340\255\274\261\063\354\116\161\352\106\017\242\252\015\050\042\064\141\073\076\200\110\350\342\136\113\160\120"
    "\365\263\317\005\145\053\022\175\235\313\354\157\214\072\020\127\122\333\303\156\153\172\042\006\211\151\315\077\140\034\311\202\374\002\313\260\030\154\230\120\131\272\304\014\020\022\136\237\113\175\341\264\021\137\123\102\370\324\161\233\220\301\345\300\073\176\170\253\176\171\032\252\256\217\311\043\121\237\273\361\241\311\225\045\166\240\360\122\240\033\173\116\242\214\343\336"
    "\370\344\312\315\175\275\350\223\332\317\155\107\074\123\223\325\077\131\010\154\151\310\144\062\273\023\214\027\235\260\057\314\010\026\022\123\360\232\317\130\311\252\147\342\123\173\215\231\034\265\103\205\314\236\235\273\065\143\173\251\174\252\016\220\323\264\221\331\334\031\376\201\103\377\022\336\331\002\024\036\060\155\334\156\220\064\143\335\002\016\276\132\010\257\345\127"
    "\075\027\003\335\305\005\376\162\005\247\136\305\327\212\312\024\045\053\203\361\174\030\244\022\301\240\153\321\032\222\154\141\376\026\167\276\344\143\154\241\206\246\314\117\112\372\106\303\074\077\020\304\154\036\014\122\344\212\311\154\120\366\075\240\200\106\352\300\215\150\200\375\155\330\205\167\251\077\074\100\027\160\122\100\265\235\220\123\243\267\376\125\060\263\211\303"
    "\356\333\155\355\016\153\222\360\105\145\006\306\064\366\042\241\002\125\063\352\314\242\262\357\173\233\273\264\271\017\362\040\377\045\022\147\357\251\227\063\366\015\074\272\116\100\306\226\127\351\211\004\372\013\126\144\045\277\266\336\277\304\205\257\221\375\346\314\012\354\231\250\251\115\144\301\205\017\251\105\260\241\106\031\034\146\103\323\125\132\217\230\042\224\153\015"
    "\305\150\161\030\300\270\136\076\215\067\357\137\202\145\222\346\143\232\044\200\021\211\301\374\174\231\066\360\235\266\077\162\060\035\330\372\214\200\227\052\135\072\113\256\041\206\161\265\045\015\121\105\055\253\350\112\171\077\234\161\202\105\104\046\356\035\265\176\350\005\215\354\124\346\100\167\350\055\251\126\332\125\230\073\303\014\247\301\012\313\057\132\057\345\100\037"
    "\034\224\176\062\051\164\357\062\315\146\346\343\167\042\046\354\254\246\246\117\061\315\054\334\205\242\347\052\340\306\241\047\374\107\262\251\130\061\226\035\372\026\253\132\362\317\040\162\307\257\037\301\266\020\374\335\162\051\164\053\316\023\065\317\115\066\001\133\140\111\342\266\213\221\026\325\024\374\170\037\346\234\366\111\160\061\261\246\254\114\274\113\166\331\073\222"
    "\145\247\216\130\231\040\301\265\013\250\211\006\125\376\223\170\355\352\260\262\250\214\066\340\076\353\067\042\021\046\111\146\320\042\167\176\225\025\070\271\253\350\204\140\116\176\221\130\233\247\235\004\114\303\007\037\016\333\072\312\306\210\207\313\103\100\236\105\102\366\302\212\230\174\372\212\017\124\353\064\377\344\317\301\375\201\010\010\333\030\032\206\354\341\162\353"
    "\216\362\330\022\227\252\073\351\121\237\111\315\114\327\360\176\003\314\202\261\226\226\077\314\201\306\267\117\331\142\177\252\027\210\065\121\332\173\141\037\015\261\140\231\042\263\154\020\325\063\055\201\007\136\331\075\242\361\306\257\371\154\272\115\120\367\212\052\304\103\041\000\201\057\326\362\234\034\013\331\125\101\002\017\137\160\152\142\165\071\006\331\314\006\176\162"
    "\016\301\051\265\320\247\336\024\375\020\256\302\074\272\143\061\174\012\074\230\030\010\154\235\100\147\114\362\362\146\364\247\204\101\246\360\153\115\157\277\237\066\240\252\060\025\242\115\156\253\320\170\136\307\334\077\236\331\375\104\377\221\177\370\355\322\352\006\160\122\365\317\060\221\267\057\256\065\277\136\100\056\107\141\155\061\002\372\264\252\105\344\217\234\271\325"
    "\011\245\117\305\341\077\302\237\277\264\017\004\104\166\273\354\157\265\213\035\257\232\155\362\162\265\361\205\144\351\113\242\050\365\022\042\214\374\244\176\242\331\174\376\034\022\113\317\335\172\227\246\025\112\175\241\213\072\276\063\270\372\007\366\352\340\355\345\376\007\205\374\352\067\231\070\325\112\356\072\314\032\022\045\357\045\043\176\144\104\270\353\106\357\000\223"
    "\072\373\355\271\071\175\056\015\151\154\147\352\147\273\274\000\066\223\076\163\371\233\377\217\325\356\125\305\005\073\150\173\043\167\341\366\164\015\016\244\267\360\305\020\161\006\055\245\172\251\257\276\114\076\004\357\040\224\207\033\363\256\205\324\223\241\266\167\326\304\175\203\101\260\075\030\166\356\163\223\243\251\334\340\231\073\061\271\031\133\053\230\342\360\155\303"
    "\100\013\237\125\076\323\076\211\025\370\160\253\347\003\334\152\000\204\122\306\006\333\323\274\146\313\061\275\270\237\274\247\144\102\015\120\052\032\103\333\315\304\021\035\157\301\230\114\205\373\124\206\037\132\052\301\337\065\313\277\277\114\204\114\355\060\100\246\161\100\330\117\151\315\075\252\032\201\105\115\254\052\074\262\155\004\334\245\344\310\264\337\374\110\116\346"
    "\053\320\365\057\114\266\211\025\124\132\230\344\150\222\142\202\273\151\134\024\057\075\005\111\066\361\246\007\207\310\360\363\127\317\246\147\026\060\124\375\067\164\130\052\306\230\346\323\373\267\154\053\127\305\025\242\164\040\343\242\344\031\015\227\276\145\060\233\020\065\017\263\106\202\264\222\147\142\160\126\137\264\346\223\067\320\046\053\370\366\344\023\055\377\003\011"
    "\035\227\307\234\115\326\350\025\266\203\164\105\046\117\201\124\140\227\111\373\157\304\105\126\110\320\237\262\010\265\176\226\207\107\011\351\274\265\327\177\133\141\344\210\347\152\310\115\013\255\176\324\154\125\335\100\102\312\334\261\366\256\004\015\167\225\255\332\154\001\157\271\226\260\053\070\267\121\163\043\144\105\305\323\143\356\006\044\233\124\317\244\150\137\140\045"
    "\006\276\025\300\114\001\306\263\052\341\250\013\024\157\113\041\035\203\315\051\277\034\353\252\025\240\217\064\270\256\077\263\371\146\307\230\246\053\055\225\245\164\304\212\274\201\026\104\376\136\250\247\111\267\103\001\215\331\232\215\310\224\127\147\331\201\112\167\372\331\332\332\305\125\032\136\207\205\205\162\201\313\225\056\244\071\105\256\067\135\376\227\353\027\303\151"
    "\360\331\045\026\277\362\255\132\367\272\076\102\236\147\101\376\235\043\155\137\063\140\320\271\235\123\105\151\257\025\237\222\231\364\261\230\144\161\257\117\175\321\061\020\263\064\332\006\172\341\051\251\337\030\105\106\056\052\075\340\366\361\170\353\206\000\103\113\166\231\151\270\220\022\367\144\025\072\310\012\254\171\047\261\011\062\136\302\206\376\356\141\011\204\233\320"
    "\237\035\320\044\237\174\124\076\162\303\022\164\165\340\000\353\065\013\331\111\353\240\320\167\021\053\202\310\052\174\034\205\353\226\305\142\313\044\345\067\253\106\034\026\177\277\020\321\330\257\034\040\204\347\327\010\073\202\346\044\307\335\272\061\072\041\310\041\006\332\302\142\044\116\343\002\260\271\256\165\014\212\152\376\141\337\257\233\206\140\272\012\240\232\123\320"
    "\224\046\320\330\105\171\136\010\251\145\014\242\225\050\347\052\342\003\335\145\107\034\324\177\365\235\077\374\036\175\376\372\256\163\313\224\274\141\245\132\266\365\272\100\252\373\310\274\235\063\120\066\272\341\261\337\051\063\324\045\250\320\116\024\264\323\164\172\064\004\003\051\203\153\117\354\114\254\166\215\116\015\325\207\014\222\311\211\132\362\142\137\224\257\036\313"
    "\327\252\015\154\141\211\165\347\164\065\261\235\324\156\100\205\135\313\120\060\262\153\062\166\257\224\331\065\122\177\356\246\075\246\243\266\176\113\237\070\102\313\005\042\365\171\216\157\160\042\306\142\344\134\033\315\230\271\263\044\254\212\237\325\223\221\034\074\215\071\236\107\223\177\306\217\051\150\043\162\075\244\161\315\225\217\334\252\121\001\171\016\164\250\335\177"
    "\032\042\175\275\007\353\034\065\210\155\365\366\137\223\317\302\051\021\203\372\237\023\043\235\232\332\111\267\026\144\261\237\112\366\043\124\111\316\264\201\112\013\026\046\271\116\312\107\045\217\126\335\115\272\255\152\353\262\025\257\205\026\245\124\325\312\161\114\047\365\076\002\105\377\330\214\311\261\120\233\233\242\231\341\077\315\207\072\312\255\044\331\040\300\047\335"
    "\002\312\076\075\344\152\262\000\303\257\256\040\135\134\207\363\250\236\372\142\067\125\016\076\301\307\200\071\010\255\105\313\147\236\236\272\142\261\215\066\164\364\140\374\356\134\060\332\260\272\007\222\136\361\223\325\170\143\147\353\155\113\337\262\075\037\102\014\200\275\205\360\206\114\200\121\373\216\036\172\156\002\164\324\264\113\343\103\113\350\141\113\067\363\370\065"
    "\342\360\022\151\060\002\052\347\246\030\272\175\166\375\267\157\252\315\073\202\070\343\101\135\276\317\021\211\341\047\304\122\150\160\043\361\300\157\022\326\315\264\177\375\331\146\222\274\053\216\305\267\005\315\120\364\176\162\164\130\167\027\315\215\042\121\025\125\337\360\200\224\243\020\242\114\273\203\355\007\041\352\145\201\025\076\171\002\267\136\022\012\232\365\322\021"
    "\313\112\262\256\255\113\152\045\366\157\001\023\170\120\251\035\232\033\112\104\321\217\350\172\253\053\211\125\127\117\343\306\014\130\057\361\205\022\171\311\163\035\165\030\315\021\143\172\050\300\113\375\037\032\143\146\261\034\014\204\345\175\361\007\377\260\222\061\053\040\361\335\041\051\376\300\076\265\152\130\213\221\052\336\275\347\247\147\124\331\204\353\252\340\203\250"
    "\015\150\202\155\266\326\237\224\122\203\344\240\221\122\213\372\016\110\253\131\345\272\145\355\336\140\124\025\375\112\361\041\356\304\137\165\165\221\250\125\111\341\271\077\165\316\326\344\325\061\362\250\153\004\334\201\256\366\365\362\133\004\061\067\142\303\071\165\277\227\162\267\142\051\137\203\163\036\326\253\042\234\010\273\327\314\232\052\347\023\205\176\353\060\206\353"
    "\123\351\247\247\063\126\045\372\166\104\177\007\003\313\136\304\321\201\233\231\113\270\051\311\376\366\121\227\367\260\137\370\103\377\140\054\050\215\242\211\247\366\255\224\257\163\304\302\321\011\252\253\264\116\057\370\161\244\021\377\227\016\047\233\247\063\261\112\305\061\316\277\220\015\343\052\271\126\241\232\211\064\074\175\373\052\022\161\366\243\033\212\071\202\271\365"
    "\103\213\074\306\374\345\353\313\257\023\027\163\275\223\077\254\120\103\112\337\354\261\216\113\261\327\210\326\103\331\342\316\115\232\024\261\105\157\316\274\013\266\365\257\140\113\176\013\244\065\221\070\216\315\273\073\312\173\036\235\017\125\216\376\250\110\326\242\334\307\166\276\356\243\044\346\241\255\035\074\247\111\027\206\347\027\053\172\004\324\230\251\121\227\320\127"
    "\140\126\115\130\173\314\171\235\100\133\375\200\013\246\257\153\151\134\125\251\070\272\061\046\134\314\367\313\250\011\331\242\240\133\364\254\076\102\021\177\130\200\154\051\353\371\266\046\222\153\201\300\236\335\057\362\261\166\067\015\216\234\104\255\027\211\271\024\151\265\215\053\142\074\132\056\052\116\367\255\377\217\115\114\257\323\305\043\051\050\255\205\100\024\107\113"
    "\213\052\341\155\016\206\047\304\150\363\074\343\235\306\057\377\326\342\040\315\271\057\225\162\261\210\115\243\045\173\052\221\140\365\150\021\330\022\374\276\226\171\070\146\176\222\103\335\212\020\225\171\172\142\330\034\351\030\326\207\225\300\073\223\211\011\176\077\051\040\134\102\000\026\271\240\217\001\262\366\303\102\024\005\171\074\345\075\302\062\006\325\350\241\227\161"
    "\204\205\232\304\235\135\121\040\205\045\112\010\373\102\034\113\133\310\077\370\145\035\376\217\164\357\171\135\003\207\307\344\153\235\202\121\154\002\213\017\242\027\022\314\146\063\006\227\275\266\200\313\100\052\176\041\335\341\331\242\127\225\162\041\110\305\255\262\121\257\157\343\050\010\330\334\101\341\112\333\275\063\160\011\047\152\344\152\232\137\025\372\322\035\246\214"
    "\267\140\075\270\005\353\160\032\004\252\031\206\366\222\373\340\153\044\131\172\070\317\202\344\126\164\350\344\344\056\362\146\247\110\032\275\241\051\357\120\151\020\361\045\040\101\370\214\062\274\027\221\224\365\041\174\153\053\266\247\103\000\364\020\232\205\151\027\207\236\010\036\116\275\225\320\357\034\263\011\255\250\044\076\070\310\271\263\263\226\172\152\376\375\155\202"
    "\302\072\047\203\253\366\001\322\134\140\352\377\042\151\041\261\160\173\033\320\246\050\322\324\013\226\043\221\035\123\254\377\277\356\215\231\170\075\247\161\217\203\244\230\363\305\303\017\263\000\342\024\113\220\354\047\054\266\253\317\232\057\101\330\176\337\316\252\224\167\072\261\156\041\245\214\027\034\243\223\266\215\177\024\201\371\211\344\226\213\375\313\156\202\361\217"
    "\050\063\232\075\340\134\202\160\142\216\076\274\361\072\360\204\275\104\352\055\037\004\124\006\355\224\313\213\021\026\046\232\306\026\335\003\344\136\317\322\130\043\121\360\105\016\124\211\012\264\234\122\355\154\355\167\137\157\273\135\066\025\244\053\235\014\243\143\010\211\075\204\340\062\106\372\354\010\121\235\233\244\276\171\037\121\256\315\162\257\047\152\037\355\056\220"
    "\014\277\116\046\204\271\112\277\123\257\206\027\322\171\105\223\040\203\265\114\130\170\364\275\161\212\046\043\225\002\022\204\333\376\314\046\051\357\312\217\154\366\215\041\022\014\074\262\035\105\024\036\370\374\343\057\347\067\364\324\257\331\060\153\077\207\022\237\154\323\351\360\001\065\265\223\066\167\110\372\104\273\220\107\216\375\061\156\350\025\070\136\056\366\223\020"
    "\275\330\322\317\163\160\214\302\250\312\372\253\275\071\115\331\117\276\341\321\272\021\304\314\352\071\007\100\257\252\054\024\326\021\074\033\372\147\311\164\143\337\226\003\036\335\253\136\373\021\252\324\027\034\163\060\070\227\027\011\245\335\374\067\033\103\000\371\032\362\011\165\360\340\375\077\377\206\307\212\275\325\046\023\242\066\055\051\033\162\177\211\077\012\117\115"
    "\377\324\016\016\044\261\316\112\210\322\267\224\100\326\147\165\211\340\016\174\367\167\052\326\006\071\101\344\234\026\140\373\063\322\176\371\167\051\244\237\372\066\021\115\122\141\317\264\073\262\371\214\263\121\354\202\114\222\313\000\044\343\310\307\177\127\364\035\012\112\317\025\146\372\201\373\115\137\116\163\126\030\131\201\261\307\372\267\013\142\100\073\364\057\023\165"
    "\075\121\124\276\263\046\144\126\267\176\247\325\101\175\272\312\152\254\256\205\156\026\214\261\367\202\102\317\125\046\222\150\046\232\272\050\215\252\267\015\045\156\174\025\255\123\255\201\167\335\331\242\243\300\223\247\264\207\000\033\172\146\052\320\174\166\365\377\254\015\174\236\233\044\075\261\053\072\015\026\252\373\054\102\276\130\166\032\130\123\073\237\335\075\044\063"
    "\314\130\003\345\306\371\324\127\127\137\327\262\150\106\061\011\307\327\365\052\041\246\067\323\067\377\243\303\104\303\163\330\167\011\127\064\057\207\344\232\235\053\106\330\311\244\160\021\022\034\007\004\101\242\120\246\072\220\205\146\316\242\275\243\041\321\071\177\267\267\037\150\260\334\152\316\274\075\364\025\231\101\133\042\160\267\250\276\336\336\203\345\243\262\257\014"
    "\062\234\025\331\140\376\167\213\263\007\021\076\271\157\101\355\015\326\133\225\205\326\023\124\042\114\072\054\326\305\121\034\300\027\220\333\171\277\323\377\214\015\337\331\005\105\123\347\362\165\125\076\327\123\250\107\337\032\257\166\004\100\062\015\224\150\145\065\160\226\052\105\263\352\201\377\226\230\363\372\130\267\305\023\230\271\144\243\132\123\054\243\066\166\340\311"
    "\062\236\234\153\042\276\301\122\222\261\112\133\247\013\215\300\220\124\320\171\075\107\215\074\210\324\121\343\041\017\354\117\202\135\102\306\056\027\152\134\261\334\307\246\351\120\050\175\151\233\375\066\172\170\033\057\256\133\166\035\056\171\302\057\233\332\355\102\375\212\230\163\104\333\143\071\031\306\267\171\142\070\066\174\353\347\230\056\113\167\323\225\035\067\207\247"
    "\062\344\170\100\361\137\375\154\055\250\242\324\321\276\271\103\014\374\320\113\035\044\151\007\123\303\005\351\312\336\222\101\334\054\342\305\203\154\242\342\237\042\123\030\263\250\302\315\045\106\246\322\163\163\366\371\375\021\332\162\243\371\232\021\226\122\342\170\253\261\126\355\073\121\351\062\254\252\053\107\320\167\231\047\143\316\311\015\030\152\047\026\360\351\251\136"
    "\262\135\067\137\152\307\256\227\171\105\055\044\175\006\055\136\104\232\125\246\334\302\037\123\244\046\066\325\267\075\024\055\002\003\117\002\124\323\314\163\367\052\250\146\307\047\221\121\062\104\354\217\344\246\315\354\112\156\201\264\036\265\100\032\360\166\352\214\372\050\225\035\342\153\325\002\231\103\373\330\016\201\347\254\146\154\132\235\102\326\164\025\330\307\131\222"
    "\256\324\143\315\154\022\117\021\201\327\041\376\216\331\364\077\176\071\020\273\121\337\164\156\371\114\361\330\052\072\322\351\246\252\100\065\170\175\342\353\011\304\364\073\256\105\077\255\237\157\303\223\002\240\316\241\106\163\374\326\111\326\072\140\105\126\231\275\243\202\320\044\351\113\237\244\164\325\254\075\323\343\212\040\377\100\272\106\362\317\344\045\255\007\342\026"
    "\342\114\207\214\274\150\241\164\077\157\140\130\124\010\003\223\324\145\150\365\064\346\154\366\111\242\062\207\363\057\175\301\244\340\170\231\037\200\243\175\354\044\214\065\153\217\321\173\341\363\301\073\313\121\306\330\274\007\140\317\302\054\111\160\061\013\075\322\016\124\037\206\160\345\235\252\153\051\125\113\221\171\336\015\367\072\030\137\242\151\371\133\364\306\163\052"
    "\247\364\274\104\130\276\037\336\020\347\251\174\326\125\171\304\366\371\310\270\376\041\117\077\132\012\177\250\223\374\130\150\243\265\072\023\334\176\146\065\260\030\246\375\174\253\371\044\272\060\052\260\342\366\160\245\231\035\007\364\127\064\363\000\354\356\016\276\162\067\007\016\116\264\176\026\061\040\314\047\265\037\277\267\072\076\113\373\373\323\354\174\303\117\372\367"
    "\020\334\326\356\060\146\047\047\214\245\143\217\242\137\071\141\051\031\205\166\031\131\300\006\002\025\017\001\350\310\142\025\033\242\277\064\057\352\267\261\133\160\360\136\135\341\067\016\361\274\177\012\250\104\025\365\271\021\334\003\041\243\361\036\106\243\025\211\215\343\104\354\240\046\112\014\253\232\130\313\325\370\146\367\211\377\213\064\373\357\227\314\150\046\016\070"
    "\105\011\002\375\063\351\356\267\130\262\347\111\252\217\343\216\212\265\207\212\027\235\367\346\003\256\210\241\077\077\163\025\021\012\254\172\007\166\337\056\365\155\261\350\076\263\246\003\350\116\373\031\100\031\216\160\070\236\224\035\072\237\062\225\147\013\172\156\322\346\075\030\227\157\033\146\072\143\122\041\354\166\335\231\052\034\206\064\362\106\105\050\053\057\136\142"
    "\034\351\035\301\206\024\232\000\230\350\215\102\351\216\135\004\303\131\101\227\041\365\137\361\035\244\367\376\134\305\224\167\017\360\257\122\363\067\104\217\254\304\253\247\276\230\204\365\267\347\357\060\201\131\260\213\375\367\032\370\145\003\053\001\374\024\050\036\372\072\360\020\160\300\030\164\224\062\314\035\316\134\020\353\261\037\002\105\311\001\047\037\112\316\350\023"
    "\145\125\174\302\103\162\023\205\341\236\031\233\341\241\150\251\255\322\171\302\167\024\010\171\265\376\245\114\307\344\154\100\313\325\106\020\354\141\267\126\112\201\012\033\323\006\361\016\210\340\071\042\101\052\210\250\354\026\016\232\351\015\323\214\250\175\342\016\032\034\364\240\007\320\060\356\225\106\135\237\166\132\126\063\321\361\123\112\253\123\131\162\355\106\150\243"
    "\016\271\003\112\205\213\347\355\057\023\007\340\104\037\267\130\160\237\332\050\326\107\344\066\063\155\256\210\131\212\175\317\054\354\266\004\221\071\341\307\030\224\346\151\221\040\202\320\244\105\127\261\144\210\134\225\235\250\205\116\210\304\027\314\053\263\116\013\363\377\060\120\214\133\324\306\050\155\026\262\146\040\246\311\043\323\005\205\235\353\052\252\116\111\342\074"
    "\070\351\007\300\174\124\244\247\250\002\202\200\234\217\356\302\135\070\265\113\153\256\053\277\121\336\223\144\056\350\005\323\200\273\332\277\301\271\347\076\127\312\170\002\251\136\156\374\122\157\113\122\153\312\341\152\377\221\133\200\010\023\042\372\332\340\160\026\010\276\027\006\117\163\071\256\336\032\013\030\240\275\126\012\000\007\224\151\000\340\017\235\213\307\316\051"
    "\117\317\306\077\266\250\034\201\127\214\257\261\254\304\076\317\313\054\115\154\357\255\320\156\312\324\063\253\060\315\333\223\212\061\146\155\013\051\222\337\006\177\172\313\245\334\071\122\311\301\042\212\126\254\006\170\245\251\253\232\117\132\076\120\272\013\161\060\354\034\050\321\355\376\135\145\135\253\113\145\167\050\054\241\245\347\232\202\143\201\364\262\030\264\114\110"
    "\046\376\325\242\230\010\241\361\176\173\057\143\034\340\214\151\320\377\324\276\211\006\026\334\127\126\326\123\370\061\110\365\333\056\150\237\307\150\367\143\227\117\205\165\237\342\344\006\051\371\107\054\156\046\234\155\322\240\247\173\226\272\071\122\202\013\170\276\276\235\212\256\360\161\055\376\110\376\266\043\112\013\230\213\332\201\104\077\012\034\061\056\057\365\313\345"
    "\057\044\020\353\305\213\236\054\071\367\204\040\067\111\013\134\370\232\371\061\121\156\377\021\117\042\365\352\111\163\254\271\351\307\272\160\322\120\257\222\141\362\112\000\064\027\366\111\215\104\106\247\371\151\075\244\026\303\245\321\332\242\275\045\227\123\165\274\323\206\013\310\364\006\300\146\362\075\371\174\076\327\010\150\142\206\251\306\307\152\200\321\263\146\340\200"
    "\027\151\031\212\330\325\234\342\126\272\130\110\312\301\331\371\137\102\141\367\025\207\335\224\050\013\235\243\200\336\106\253\142\156\130\341\260\062\276\316\121\040\071\230\254\277\244\112\236\102\316\123\262\101\302\276\226\063\242\354\354\150\042\147\130\131\060\266\252\104\266\277\205\241\263\313\173\325\324\374\131\164\110\372\042\053\253\307\154\103\050\154\040\044\224\140"
    "\074\011\312\072\241\251\367\225\371\334\277\271\103\075\006\124\303\216\002\365\251\044\247\342\326\221\137\136\006\275\141\267\253\016\175\247\065\243\065\126\243\302\140\127\347\237\120\252\170\222\075\100\125\134\352\267\051\302\003\273\250\037\345\165\047\014\362\051\074\130\113\126\101\341\243\264\037\112\257\160\017\364\161\156\312\120\334\363\140\272\144\037\100\046\125\024"
    "\175\065\242\071\351\150\305\067\243\115\265\214\217\173\050\046\143\124\366\277\126\375\240\050\232\240\142\007\316\056\337\043\260\341\006\025\156\252\333\154\056\245\001\257\304\026\031\014\254\335\231\056\163\205\021\132\274\072\160\266\203\035\314\222\310\050\021\214\104\127\027\056\160\013\112\247\112\222\171\077\215\243\334\336\251\073\211\013\356\257\053\046\302\226\133\026"
    "\242\015\175\132\220\071\254\203\126\057\303\263\227\223\043\137\051\051\022\046\273\332\237\237\007\045\156\214\032\346\220\212\225\104\041\122\112\252\112\325\343\344\217\036\260\267\210\016\332\276\005\173\163\325\032\072\232\134\005\157\231\065\037\371\115\207\257\253\202\347\026\330\325\346\245\263\076\076\165\306\257\320\077\320\373\277\255\201\104\137\073\164\001\273\132\052"
    "\056\360\136\163\257\264\134\007\047\373\257\313\357\222\337\162\253\031\332\101\016\213\251\315\101\041\227\044\252\236\303\135\137\163\162\212\116\250\225\244\374\041\164\053\122\034\242\116\067\123\017\356\166\275\106\274\257\240\301\211\137\303\314\072\223\017\042\120\220\030\226\076\233\132\155\114\054\165\001\005\361\331\155\354\167\121\272\220\004\251\314\261\171\066\125\320"
    "\260\173\063\111\142\314\257\343\004\371\332\030\326\345\234\077\123\157\164\375\246\260\345\361\076\327\014\010\073\047\320\153\241\033\347\365\270\133\322\205\104\326\335\375\363\272\176\012\211\035\071\267\177\314\153\110\227\211\123\021\164\151\131\067\007\120\003\101\320\151\203\012\162\014\241\323\267\071\000\357\064\264\050\034\155\326\330\315\116\141\033\010\135\276\201\232"
    "\044\360\160\121\212\020\352\236\041\010\357\073\006\051\354\307\326\040\003\277\010\113\311\224\314\374\016\374\153\211\056\315\321\377\104\040\234\144\332\160\366\202\113\211\164\272\240\005\035\202\073\244\364\231\231\276\162\320\302\007\267\077\100\034\352\011\223\270\201\135\146\124\034\037\354\357\374\052\072\301\347\174\207\345\030\136\254\173\262\002\120\150\326\240\034\064"
    "\000\000"
    ;
// fixture run_mix: 1 block(s), lens [396]
static const char kQ482_run_mix_0[] =
    "\332\110\230\046\126\176\033\026\107\031\233\350\333\305\131\040\347\276\156\377\204\175\227\226\210\114\134\246\321\076\044\345\222\175\356\033\114\176\261\050\263\041\177\123\165\235\161\153\301\131\313\272\072\046\063\116\150\127\210\042\203\124\067\347\274\164\202\341\227\317\277\324\045\260\157\024\132\353\373\275\355\340\371\331\223\113\260\025\312\321\103\224\235\330\016\342"
    "\306\320\012\324\371\342\043\176\131\054\026\352\022\347\014\322\031\035\154\244\071\354\151\011\336\262\320\230\143\067\133\136\037\302\071\105\051\221\131\370\152\277\072\076\360\230\124\142\156\103\346\014\037\156\064\315\270\134\350\224\230\057\064\072\173\152\374\233\374\303\317\323\050\175\004\064\133\215\352\134\101\046\267\155\002\236\276\300\205\205\121\172\270\116\070\013"
    "\335\233\347\176\331\374\250\376\163\311\056\307\026\166\326\141\324\215\266\107\340\017\064\135\212\123\106\350\125\023\227\221\226\061\107\027\155\011\133\342\263\104\105\104\154\005\323\210\132\311\220\327\140\225\201\122\330\261\201\003\024\316\217\126\234\103\167\075\050\335\124\264\253\370\075\141\075\245\352\357\263\325\352\004\351\067\344\301\041\067\326\257\176\023\143\113"
    "\174\210\304\376\111\274\053\220\352\362\274\223\040\212\045\033\072\200\023\155\005\060\023\362\072\111\057\253\324\203\250\337\137\262\241\231\275\246\165\245\001\247\304\267\262\222\010\241\017\220\202\150\130\263\353\155\203\260\365\261\020\142\076\041\343\061\177\000\024\275\202\246\023\307\124\150\341\000\226\377\211\376\277\377\376\173\362\277\133\366\377\027\372\377\157\377"
    "\364\377\177\333\377\377\257\327\360\000\071\370"
    ;
// fixture winedge10: 1 block(s), lens [51]
static const char kQ482_winedge10_0[] =
    "\314\216\173\041\074\103\237\054\312\014\062\014\253\025\146\365\033\333\213\222\005\024\004\137\152\100\035\023\306\046\047\124\050\030\223\172\201\302\156\126\150\113\146\062\067\277\307\144\253\000\000"
    ;
// fixture largeoff21: 3 block(s), lens [62, 10, 16]
static const char kQ482_largeoff21_0[] =
    "\314\216\173\041\074\103\237\054\312\014\062\014\253\025\146\365\033\333\213\222\005\024\004\137\152\100\035\023\306\046\047\124\050\030\223\172\201\316\311\264\365\263\364\123\133\107\370\167\036\225\323\371\046\335\213\360\071\071\223\200\000\040"
    ;
static const char kQ482_largeoff21_1[] =
    "\034\237\222\212\221\342\110\000\003\000"
    ;
static const char kQ482_largeoff21_2[] =
    "\051\227\314\376\206\226\324\221\157\112\233\360\030\000\000\000"
    ;
// fixture sel5max: 9 block(s), lens [22, 6, 5, 5, 5, 5, 5, 5, 8]
static const char kQ482_sel5max_0[] =
    "\314\216\173\041\074\170\202\244\075\260\214\257\266\107\356\343\041\320\265\100\000\340"
    ;
static const char kQ482_sel5max_1[] =
    "\123\144\166\100\000\014"
    ;
static const char kQ482_sel5max_2[] =
    "\117\300\000\000\014"
    ;
static const char kQ482_sel5max_3[] =
    "\114\256\000\000\060"
    ;
static const char kQ482_sel5max_4[] =
    "\140\230\000\000\140"
    ;
static const char kQ482_sel5max_5[] =
    "\135\032\000\000\300"
    ;
static const char kQ482_sel5max_6[] =
    "\156\002\000\000\300"
    ;
static const char kQ482_sel5max_7[] =
    "\152\077\000\000\300"
    ;
static const char kQ482_sel5max_8[] =
    "\377\140\277\343\377\377\000\000"
    ;
// fixture sel4max: 1 block(s), lens [18]
static const char kQ482_sel4max_0[] =
    "\314\216\173\045\257\001\245\211\101\341\213\027\242\314\314\007\376\000"
    ;
// fixture all_lengths: 2 block(s), lens [894, 288]
static const char kQ482_all_lengths_0[] =
    "\331\256\216\231\355\370\037\237\135\050\045\372\224\226\136\312\320\172\122\144\361\122\235\015\115\273\077\257\237\272\106\234\316\037\211\156\251\103\240\253\361\355\353\250\231\173\131\246\153\066\162\120\317\161\002\064\000\135\217\145\144\373\101\373\263\341\136\325\033\060\075\256\247\375\142\343\034\030\354\133\072\161\170\022\125\017\331\341\113\156\321\015\247\125\077\016"
    "\121\214\231\333\356\041\255\322\054\021\273\115\354\262\226\057\136\336\112\043\224\364\163\363\042\001\243\033\365\324\310\176\067\243\041\210\273\026\314\202\045\035\344\113\042\051\165\103\323\123\062\125\004\055\316\160\134\154\110\141\116\133\156\124\125\304\102\373\164\362\337\002\345\116\274\346\040\044\374\275\101\177\322\277\222\000\376\343\224\270\242\317\073\046\116\066"
    "\242\027\267\014\267\063\333\044\145\344\174\101\000\160\171\115\034\352\353\131\115\253\210\231\140\075\042\276\006\042\134\117\134\026\146\376\170\365\154\316\035\062\044\014\177\166\033\302\013\361\071\377\366\120\000\267\260\246\076\165\124\100\373\162\217\234\217\025\111\371\312\006\244\005\132\323\342\335\031\034\063\015\070\237\225\052\141\170\037\146\311\320\045\213\034\205"
    "\204\334\174\012\112\104\002\332\074\023\212\120\117\314\005\363\040\112\066\012\172\300\221\070\056\306\002\211\301\073\140\054\030\021\061\201\177\301\156\240\011\150\202\217\002\211\202\162\120\024\242\013\012\004\166\013\332\100\103\250\051\130\020\174\023\146\001\134\020\133\340\107\360\112\160\002\203\020\103\320\027\114\023\160\020\064\012\330\027\134\027\112\200\113\004\025"
    "\224\011\343\004\044\005\355\202\263\002\137\004\350\100\024\211\005\331\101\051\301\124\200\202\240\207\201\047\301\021\270\004\154\101\177\100\202\260\123\300\130\050\051\140\117\170\056\044\001\101\104\027\022\202\164\301\046\200\245\250\046\260\043\234\020\020\011\122\012\365\005\126\013\170\012\032\010\370\024\274\025\261\200\051\361\005\150\100\254\060\121\020\024\352\011\266"
    "\004\227\004\144\001\146\101\012\201\166\301\123\001\026\202\277\001\067\301\056\140\011\134\040\205\110\023\103\005\002\002\254\240\241\140\124\160\100\300\056\110\042\050\024\330\042\160\022\350\041\160\041\370\042\375\000\105\204\021\340\201\174\060\134\240\047\252\012\266\005\327\004\024\002\374\202\016\201\175\202\127\001\146\202\147\002\027\202\335\020\002\207\004\025\001\101"
    "\110\060\126\110\012\242\202\210\300\273\070\052\220\010\151\004\305\001\071\140\216\300\126\150\054\270\020\274\024\040\012\361\004\331\002\151\202\112\002\335\101\075\201\065\301\036\001\036\101\116\201\116\301\047\001\167\101\147\201\027\301\015\370\001\022\204\023\130\201\012\030\041\104\005\044\240\204\140\124\316\012\250\005\262\101\031\100\243\130\051\260\026\032\013\056\005"
    "\127\202\270\002\064\101\062\100\235\060\103\100\123\250\041\260\046\270\044\300\043\144\021\350\020\354\022\360\025\164\020\370\023\174\020\322\000\040\020\101\125\010\025\341\202\072\100\102\312\012\203\002\154\340\231\100\041\222\013\312\005\132\301\143\001\174\320\135\160\043\074\024\240\011\121\005\362\005\131\202\105\001\175\101\056\300\232\340\237\000\207\040\217\240\111\260"
    "\127\300\127\320\135\360\043\360\121\214\000\056\160\202\201\020\042\043\202\206\100\126\050\056\046\005\001\301\034\200\115\244\022\324\013\005\202\073\001\042\320\103\160\047\274\024\040\010\342\013\022\004\031\202\332\002\245\101\135\201\055\301\003\000\277\040\277\240\101\260\126\000\147\051\006\010\274\001\140\143\073\040\237\107\141\135\050\375\215\351\377\140\064\175\333\353"
    "\275\337\151\321\072\201\212\235\264\262\172\171\374\205\037\001\022\121\257\156\047\145\007\226\070\103\364\200\000\000"
    ;
static const char kQ482_all_lengths_1[] =
    "\230\001\230\027\271\073\317\352\302\104\133\176\315\064\244\024\355\355\146\275\137\150\055\165\033\167\343\244\035\324\254\314\122\223\041\342\225\235\211\235\007\170\167\257\175\347\240\222\144\344\064\174\013\040\301\035\262\021\333\040\227\272\262\207\013\370\325\146\152\016\346\051\106\012\015\077\147\112\002\347\114\223\246\304\261\220\075\131\351\337\006\124\006\334\111\305"
    "\124\265\234\050\365\274\347\163\313\026\014\374\241\040\204\106\107\072\246\140\123\021\335\123\240\035\064\032\322\326\033\026\240\177\025\226\140\314\145\301\050\333\015\315\051\232\020\230\155\272\345\145\216\016\110\331\216\305\007\050\047\177\224\104\125\113\121\047\130\065\234\221\374\063\175\353\222\324\050\316\332\334\130\331\361\177\052\117\143\150\310\230\347\265\110\315"
    "\050\345\363\076\144\377\376\074\312\046\372\063\277\010\241\252\010\050\132\065\343\001\250\126\142\244\253\060\042\234\254\272\120\010\205\043\140\162\327\026\263\301\161\111\326\024\134\372\061\243\173\001\341\104\163\366\316\004\060\343\105\377\313\101\106\247\376\015\342\327\365\101\061\022\012\223\006\246\212\261\152\323\032\102\103\300\117\164\026\336\005\137\202\000\000\020"
    ;
// fixture prestart: 1 block(s), lens [10]
static const char kQ482_prestart_0[] =
    "\010\227\272\040\067\303\250\200\000\000"
    ;
// fixture crossing: 2 block(s), lens [66, 8]
static const char kQ482_crossing_0[] =
    "\314\216\173\041\074\103\237\054\312\014\062\014\253\025\146\365\033\333\213\222\005\024\004\137\152\100\035\023\306\046\047\124\050\030\223\172\201\312\113\271\357\027\165\305\100\171\313\034\262\174\215\217\365\246\111\275\353\164\311\156\020\041\000\037\376\000"
    ;
static const char kQ482_crossing_1[] =
    "\363\035\344\005\111\204\000\000"
    ;

namespace {

struct Q482TestLcg {
    uint32_t s;
    explicit Q482TestLcg(uint32_t seed) : s(seed) {}
    uint32_t Next() {
        s = s * 1664525u + 1013904223u;
        return s >> 16;
    }
};

std::vector<unsigned char> Q482TestText(size_t n) {
    static const char* kWords[] = {
        "the", "quantum", "cabinet", "folder", "window", "arithmetic",
        "model", "selector", "literal", "match", "offset", "length",
        "stream", "block", "decoder", "encoder", "archive", "format",
        "symbol", "frequency"
    };
    Q482TestLcg rng(0x12345678u);
    std::vector<unsigned char> out;
    while (out.size() < n) {
        const char* w = kWords[rng.Next() % 20];
        for (const char* p = w; *p; ++p) out.push_back((unsigned char)*p);
        out.push_back(rng.Next() % 16 == 0 ? (unsigned char)'\n'
                                           : (unsigned char)' ');
    }
    out.resize(n);
    return out;
}

std::vector<unsigned char> Q482TestBinary(size_t n, uint32_t seed) {
    Q482TestLcg rng(seed);
    std::vector<unsigned char> out;
    out.reserve(n);
    for (size_t i = 0; i < n; ++i)
        out.push_back((unsigned char)((rng.Next() >> 8) & 0xFF));
    return out;
}

// Segment + '.' filler + segment again at position == offset (+ "END!").
std::vector<unsigned char> Q482TestOffsetData(size_t offset) {
    std::vector<unsigned char> seg = Q482TestBinary(64, 0xABCDEF01u);
    seg.resize(32);
    std::vector<unsigned char> out = seg;
    while (out.size() < offset) out.push_back((unsigned char)'.');
    out.insert(out.end(), seg.begin(), seg.end());
    const char* tail = "END!";
    for (int i = 0; i < 4; ++i) out.push_back((unsigned char)tail[i]);
    return out;
}

// Short segment + '.' filler + segment at position == offset (+ 'Z').
std::vector<unsigned char> Q482TestSelData(size_t length, size_t offset) {
    std::vector<unsigned char> seg = Q482TestBinary(64, 0xABCDEF01u);
    seg.resize(length);
    std::vector<unsigned char> out = seg;
    while (out.size() < offset) out.push_back((unsigned char)'.');
    out.insert(out.end(), seg.begin(), seg.end());
    out.push_back((unsigned char)'Z');
    return out;
}

std::vector<unsigned char> Q482TestAllLengthsData() {
    std::vector<unsigned char> pat = Q482TestBinary(259, 0x77778888u);
    std::vector<unsigned char> out = pat;
    size_t pos = 259;
    for (size_t length = 5; length <= 259; ++length) {
        if ((pos % 32768) + length > 32768) {
            while (pos % 32768 != 0) { out.push_back((unsigned char)'.'); ++pos; }
            out.insert(out.end(), pat.begin(), pat.end());
            pos += 259;
        }
        for (size_t i = 0; i < length; ++i)
            out.push_back(out[out.size() - 259]);
        pos += length;
    }
    return out;
}

typedef std::pair<const unsigned char*, size_t> Q482TestBlockRef;
#define Q482_BLK(name) \
    Q482TestBlockRef((const unsigned char*)name, sizeof(name) - 1)

bool Q482TestFixture(int windowBits,
                     const std::vector<Q482TestBlockRef>& blocks,
                     const std::vector<unsigned char>& expected) {
    std::vector<unsigned char> out;
    if (!Quantum482DecodeBlocks(windowBits, blocks, out, expected.size()))
        return false;
    if (out != expected) return false;
    // Same folder through the explicit-cbUncomp form.
    std::vector<Quantum482Block> sized;
    size_t remaining = expected.size();
    for (size_t i = 0; i < blocks.size(); ++i) {
        uint32_t uncomp = (i + 1 < blocks.size())
                              ? 32768u
                              : (uint32_t)remaining;
        remaining -= uncomp;
        sized.push_back({blocks[i].first, blocks[i].second, uncomp});
    }
    out.clear();
    return Quantum482DecodeBlocks(windowBits, sized, out, expected.size()) &&
           out == expected;
}

}  // namespace

static void V482QuantumSelfTest() {
    STAdd(L"Quantum CAB decoder (4.82.0)");
    {
        std::vector<unsigned char> expected = {'Q', 'u', 'a', 'n',
                                               't', 'u', 'm', '!'};
        STCheck(Q482TestFixture(10, {Q482_BLK(kQ482_tiny_0)}, expected),
                L"4.82.0 quantum tiny literal block", L"");
        std::vector<unsigned char> out;
        STCheck(Quantum482Decode(10, (const unsigned char*)kQ482_tiny_0,
                                 sizeof(kQ482_tiny_0) - 1, out, 8) &&
                    out == expected,
                L"4.82.0 quantum single-block convenience", L"");
        // Trailing padding bytes in a block are ignored.
        std::vector<unsigned char> padded(
            (const unsigned char*)kQ482_tiny_0,
            (const unsigned char*)kQ482_tiny_0 + sizeof(kQ482_tiny_0) - 1);
        padded.insert(padded.end(), 4, (unsigned char)0);
        STCheck(Quantum482Decode(10, padded.data(), padded.size(), out, 8) &&
                    out == expected,
                L"4.82.0 quantum trailing zero padding tolerated", L"");
    }
    {
        // 45 KB of generated text over two blocks (models and window
        // persist, arithmetic coder restarts; planted repeat at the
        // second block's start matches back into the first block).
        std::vector<unsigned char> expected = Q482TestText(45000);
        std::copy(expected.begin() + 1000, expected.begin() + 1064,
                  expected.begin() + 32768);
        STCheck(Q482TestFixture(
                    18, {Q482_BLK(kQ482_mixed45k_0), Q482_BLK(kQ482_mixed45k_1)},
                    expected),
                L"4.82.0 quantum multi-block text (window 2^18)", L"");
    }
    STCheck(Q482TestFixture(12, {Q482_BLK(kQ482_bin8k_0)},
                            Q482TestBinary(8192, 0x9E3779B9u)),
            L"4.82.0 quantum binary literals (model reorder)", L"");
    {
        std::vector<unsigned char> expected(5000, (unsigned char)'A');
        for (int i = 0; i < 3000; ++i) {
            expected.push_back((unsigned char)'A');
            expected.push_back((unsigned char)'B');
        }
        for (int r = 0; r < 20; ++r)
            for (int i = 0; i < 256; ++i) expected.push_back((unsigned char)i);
        STCheck(Q482TestFixture(10, {Q482_BLK(kQ482_run_mix_0)}, expected),
                L"4.82.0 quantum runs / max-length matches", L"");
    }
    STCheck(Q482TestFixture(10, {Q482_BLK(kQ482_winedge10_0)},
                            Q482TestOffsetData(1024)),
            L"4.82.0 quantum match at window edge (offset 1024, 2^10)", L"");
    STCheck(Q482TestFixture(
                21,
                {Q482_BLK(kQ482_largeoff21_0), Q482_BLK(kQ482_largeoff21_1),
                 Q482_BLK(kQ482_largeoff21_2)},
                Q482TestOffsetData(70000)),
            L"4.82.0 quantum large offset 70000 (window 2^21)", L"");
    STCheck(Q482TestFixture(15, {Q482_BLK(kQ482_sel4max_0)},
                            Q482TestSelData(3, 4096)),
            L"4.82.0 quantum length-3 match at max offset 4096", L"");
    STCheck(Q482TestFixture(
                21,
                {Q482_BLK(kQ482_sel5max_0), Q482_BLK(kQ482_sel5max_1),
                 Q482_BLK(kQ482_sel5max_2), Q482_BLK(kQ482_sel5max_3),
                 Q482_BLK(kQ482_sel5max_4), Q482_BLK(kQ482_sel5max_5),
                 Q482_BLK(kQ482_sel5max_6), Q482_BLK(kQ482_sel5max_7),
                 Q482_BLK(kQ482_sel5max_8)},
                Q482TestSelData(4, 262144)),
            L"4.82.0 quantum length-4 match at max offset 262144", L"");
    STCheck(Q482TestFixture(
                15,
                {Q482_BLK(kQ482_all_lengths_0), Q482_BLK(kQ482_all_lengths_1)},
                Q482TestAllLengthsData()),
            L"4.82.0 quantum all match lengths 5..259", L"");
    {
        // Match referencing before the folder start reads the
        // zero-filled window (reference-decoder behaviour).
        std::vector<unsigned char> expected(100, (unsigned char)0);
        const char* hello = "hello";
        for (int i = 0; i < 5; ++i) expected.push_back((unsigned char)hello[i]);
        STCheck(Q482TestFixture(10, {Q482_BLK(kQ482_prestart_0)}, expected),
                L"4.82.0 quantum pre-start match reads zero window", L"");
    }
    {
        std::vector<unsigned char> out = {1, 2, 3};
        STCheck(Quantum482DecodeBlocks(
                    10, std::vector<Q482TestBlockRef>(), out, 0) &&
                    out.empty(),
                L"4.82.0 quantum empty folder", L"");
    }
    // Corrupt / invalid inputs must fail with out cleared.
    {
        std::vector<unsigned char> out;
        auto failsCleared = [&out](bool ok) { return !ok && out.empty(); };
        out = {9, 9, 9};
        STCheck(failsCleared(Quantum482Decode(
                    9, (const unsigned char*)kQ482_tiny_0,
                    sizeof(kQ482_tiny_0) - 1, out, 8)),
                L"4.82.0 quantum rejects window bits 9", L"");
        out = {9, 9, 9};
        STCheck(failsCleared(Quantum482Decode(
                    22, (const unsigned char*)kQ482_tiny_0,
                    sizeof(kQ482_tiny_0) - 1, out, 8)),
                L"4.82.0 quantum rejects window bits 22", L"");
        out = {9, 9, 9};
        STCheck(failsCleared(Quantum482DecodeBlocks(
                    18,
                    std::vector<Q482TestBlockRef>{
                        Q482TestBlockRef(
                            (const unsigned char*)kQ482_mixed45k_0,
                            (sizeof(kQ482_mixed45k_0) - 1) / 2),
                        Q482_BLK(kQ482_mixed45k_1)},
                    out, 45000)),
                L"4.82.0 quantum rejects truncated block", L"");
        out = {9, 9, 9};
        STCheck(failsCleared(Quantum482DecodeBlocks(
                    18,
                    std::vector<Q482TestBlockRef>{Q482_BLK(kQ482_mixed45k_0),
                                                  Q482_BLK(kQ482_mixed45k_1)},
                    out, 44000)),
                L"4.82.0 quantum rejects expected-size mismatch", L"");
        out = {9, 9, 9};
        STCheck(failsCleared(Quantum482Decode(
                    18, (const unsigned char*)kQ482_mixed45k_0,
                    sizeof(kQ482_mixed45k_0) - 1, out, 45000)),
                L"4.82.0 quantum single-block form rejects >32KB folder",
                L"");
        // Stream whose match crosses the 32 KB block boundary
        // (cabextract rejects this stream too).
        out = {9, 9, 9};
        STCheck(failsCleared(Quantum482DecodeBlocks(
                    15,
                    std::vector<Q482TestBlockRef>{Q482_BLK(kQ482_crossing_0),
                                                  Q482_BLK(kQ482_crossing_1)},
                    out, 32803)),
                L"4.82.0 quantum rejects match crossing block boundary",
                L"");
        out = {9, 9, 9};
        std::vector<Quantum482Block> badUncomp = {
            {(const unsigned char*)kQ482_tiny_0, sizeof(kQ482_tiny_0) - 1,
             32769}};
        STCheck(failsCleared(
                    Quantum482DecodeBlocks(10, badUncomp, out, 32769)),
                L"4.82.0 quantum rejects cbUncomp > 32768", L"");
        out = {9, 9, 9};
        STCheck(failsCleared(Quantum482Decode(10, nullptr, 0, out, 8)),
                L"4.82.0 quantum rejects missing block data", L"");
    }
}

#undef Q482_BLK

#ifdef QUANTUM482_HOST_TEST
#ifndef QUANTUM482_NO_MAIN
int main() {
    V482QuantumSelfTest();
    std::printf("%s (%d failure(s))\n",
                g_q482HostFailures == 0 ? "ALL OK" : "FAILURES",
                g_q482HostFailures);
    return g_q482HostFailures == 0 ? 0 : 1;
}
#endif
#endif
