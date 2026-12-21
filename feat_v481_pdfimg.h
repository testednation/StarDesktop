#pragma once
// ---- 4.81.0 slice B: PDF image filters (CCITTFaxDecode / DCTDecode /
// JPXDecode / JBIG2Decode) + Windows.Media.Ocr text path ----
// Designed to be #included AFTER feat_v477_formats.h (which includes
// feat_v478_formats.h), but deliberately self-contained: it uses no
// feat_v477 helpers, so it also host-compiles standalone (g++ + a /tmp
// main with STCheck/STAdd stubs) and could be included before it.
// No new link dependencies: GDI+ (gdiplus.lib, already linked) decodes
// DCT; WIC is reached through CoCreateInstance with hand-written GUIDs
// (no windowscodecs.lib); WinRT OCR is reached through combase.dll
// loaded at runtime with hand-written ABI vtables/GUIDs taken from the
// vendored winrt/impl headers (no windowsapp.lib / runtimeobject.lib
// needed by this file; build.bat links runtimeobject.lib anyway).
//
// Honest status per filter:
//  - CCITTFaxDecode: DONE. Clean-room T.4 MH (1D), T.4 MR (2D with
//    EOL+tag) and T.6 MMR (pure 2D) decoder from the ITU code tables.
//    K semantics follow ISO 32000 (NOT the slice brief, which had them
//    swapped): K < 0 = Group 4 / T.6 pure 2D, K = 0 = Group 3 1D,
//    K > 0 = Group 3 2D (MR). Columns/Rows/BlackIs1/EncodedByteAlign/
//    EndOfLine/EndOfBlock honoured. Output is 1bpp, MSB first,
//    bit 1 = black ink. BlackIs1 only declares the sample polarity of
//    the PDF image (1 = black sample vs 1 = white sample); fax white/
//    black runs are ink, so the ink-normalised output does not change
//    with it -- PdfImageOut::sampleBlackIs1 records it for callers who
//    want raw samples (invert the bits when it is false).
//    Verify-or-fail: invalid code, run past Columns, or a stream that
//    ends mid-row (or before Rows rows) returns failure, never a
//    partial/garbage bitmap. An explicit EOL ending a short row pads
//    the rest of that row white (standard fax behaviour). The T.4/T.6
//    uncompressed-mode and extension codes are detected and reported
//    as unsupported rather than decoded (real PDF encoders do not emit
//    them); everything else in T.4/T.6 is decoded.
//  - DCTDecode: DONE via GDI+ Bitmap::FromStream on the JPEG bytes
//    (SOI signature required). Output 32bpp BGRA. CMYK/Adobe APP14
//    JPEGs decode but GDI+ colour handling there is approximate; a
//    note is set when the dict ColorSpace mentions CMYK.
//  - JPXDecode: PARTIAL by design. Windows ships no JPEG 2000 WIC
//    codec, so this probes WIC at runtime (CreateDecoderFromStream):
//    if a third-party codec is installed the image is decoded to
//    BGRA, otherwise it returns unsupported with that reason. JP2 box
//    and raw codestream signatures are recognised; anything else is
//    reported corrupt, not unsupported.
//  - JBIG2Decode: NOT DONE, detection only. A full JBIG2 decoder
//    (arithmetic coder, symbol dictionaries, Huffman tables, generic/
//    text/halftone regions) is far larger than this slice; faking it
//    would produce garbage text. The stream is recognised, its
//    segment headers are walked best-effort (1-byte segment numbers,
//    the embedded-PDF norm) to report segment count/types, and it
//    returns unsupported with that detail. JBIG2Globals is noted when
//    the dict references it.
//  - OCR text: Windows.Media.Ocr via raw WinRT ABI (the vendored
//    winrt/ tree has impl/Windows.Media.Ocr.*.h ABI definitions but
//    no top-level Windows.Media.Ocr.h projection, so the projection
//    is hand-rolled here from those ABI tables). Runtime-checked:
//    no combase, no activation, or no recognizer language for the
//    user profile -> clean "unavailable" with reason, never a crash.
//    Decoded images without OCR yield no text (that is inherent);
//    Pdf481ImageFilterToContent turns OCR text into a synthetic
//    "<FEFF...> Tj" content stream so the existing PdfContentText
//    grep path picks it up, and returns empty content (success) when
//    there is no OCR text so the image object simply contributes
//    nothing -- it never aborts the page's other text (the existing
//    per-object `continue` in UltraGrepPdf477Ex already guaranteed
//    that; embedded text-layer extraction via Tj/TJ + ToUnicode was
//    already present and is untouched).

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#if defined(_WIN32)
#include <windows.h>
#include <objidl.h>      // IStream for gdiplus.h under WIN32_LEAN_AND_MEAN
#include <gdiplus.h>
#include <wincodec.h>    // interface declarations only; GUIDs are ours
#endif

// Self-test reporting (defined in main.cpp, after the include point).
static void STCheck(bool ok, const std::wstring& what,
                    const std::wstring& detail);
static void STAdd(const std::wstring& s);

// ------------------------------------------------------------------ types
struct PdfImageParams {
    long long width = 0;            // /Width  (0 = absent)
    long long height = 0;           // /Height (0 = absent)
    long long bitsPerComponent = 0; // /BitsPerComponent
    std::string colorSpace;         // /ColorSpace name, "" if absent/array
    // CCITTFaxDecode DecodeParms (defaults per ISO 32000):
    long long k = 0;                // /K
    bool endOfLine = false;         // /EndOfLine
    bool encodedByteAlign = false;  // /EncodedByteAlign
    long long columns = 0;          // /Columns (0 = absent; spec dflt 1728)
    long long rows = 0;             // /Rows (0 = absent/unknown)
    bool endOfBlock = true;         // /EndOfBlock
    bool blackIs1 = false;          // /BlackIs1
    bool hasJbig2Globals = false;   // /JBIG2Globals present in parms
};

struct PdfImageOut {
    bool ok = false;
    bool unsupported = false;   // recognised filter, cannot decode here
    std::string reason;         // why ok==false (or extra detail)
    std::string note;           // non-fatal detail when ok==true
    int width = 0;
    int height = 0;
    enum Format { kNone, kMono1, kGray8, kBgra8 } format = kNone;
    int stride = 0;             // bytes per row in `pixels`
    std::vector<unsigned char> pixels;
    bool sampleBlackIs1 = false;  // CCITT only: PDF sample polarity
};

// ------------------------------------------------------- dict mini-parser
// Just enough for image dicts; independent of feat_v477 helpers.
static bool Pdf481IsWs(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' ||
           c == '\0';
}
static bool Pdf481IsDelim(char c) {
    return Pdf481IsWs(c) || c == '(' || c == ')' || c == '<' || c == '>' ||
           c == '[' || c == ']' || c == '{' || c == '}' || c == '/' ||
           c == '%';
}
static size_t Pdf481FindName(const std::string& s, const char* key,
                             size_t from = 0) {
    size_t klen = strlen(key);
    size_t at = from;
    while ((at = s.find(key, at)) != std::string::npos) {
        size_t after = at + klen;
        if (after >= s.size() || Pdf481IsDelim(s[after])) return at;
        at = after;
    }
    return std::string::npos;
}
static bool Pdf481DictInt(const std::string& dict, const char* key,
                          long long& out) {
    size_t at = Pdf481FindName(dict, key);
    if (at == std::string::npos) return false;
    const char* p = dict.c_str() + at + strlen(key);
    while (*p && Pdf481IsWs(*p)) ++p;
    if (!((*p >= '0' && *p <= '9') || *p == '-' || *p == '+')) return false;
    out = strtoll(p, nullptr, 10);
    return true;
}
static bool Pdf481DictBool(const std::string& dict, const char* key,
                           bool& out) {
    size_t at = Pdf481FindName(dict, key);
    if (at == std::string::npos) return false;
    size_t i = at + strlen(key);
    while (i < dict.size() && Pdf481IsWs(dict[i])) ++i;
    if (dict.compare(i, 4, "true") == 0 &&
        (i + 4 >= dict.size() || Pdf481IsDelim(dict[i + 4]))) {
        out = true; return true;
    }
    if (dict.compare(i, 5, "false") == 0 &&
        (i + 5 >= dict.size() || Pdf481IsDelim(dict[i + 5]))) {
        out = false; return true;
    }
    return false;
}
static bool Pdf481DictName(const std::string& dict, const char* key,
                           std::string& out) {
    size_t at = Pdf481FindName(dict, key);
    if (at == std::string::npos) return false;
    size_t i = at + strlen(key);
    while (i < dict.size() && Pdf481IsWs(dict[i])) ++i;
    if (i >= dict.size() || dict[i] != '/') return false;
    size_t j = i + 1;
    while (j < dict.size() && !Pdf481IsDelim(dict[j])) ++j;
    out = dict.substr(i + 1, j - i - 1);
    return !out.empty();
}
// Balanced << ... >> starting at s[at]; literal strings may contain >>.
static bool Pdf481ExtractDict(const std::string& s, size_t at,
                              std::string& out) {
    if (at + 1 >= s.size() || s[at] != '<' || s[at + 1] != '<') return false;
    int depth = 0;
    for (size_t i = at; i < s.size();) {
        if (s[i] == '(') {
            int nest = 1;
            ++i;
            while (i < s.size() && nest > 0) {
                if (s[i] == '\\') { i += 2; continue; }
                if (s[i] == '(') ++nest;
                else if (s[i] == ')') --nest;
                ++i;
            }
            continue;
        }
        if (i + 1 < s.size() && s[i] == '<' && s[i + 1] == '<') {
            ++depth; i += 2; continue;
        }
        if (i + 1 < s.size() && s[i] == '>' && s[i + 1] == '>') {
            --depth; i += 2;
            if (depth == 0) { out = s.substr(at, i - at); return true; }
            continue;
        }
        ++i;
    }
    return false;
}
// Fill PdfImageParams from a stream dict. DecodeParms may be a dict, an
// array of dicts/nulls (first dict wins -- image filter is last in the
// chain, but writers put its parms in the matching slot; with a single
// image filter there is only one non-null entry in practice), or absent.
// Abbreviated inline-image keys (/W /H /BPC /CS) are honoured.
static void Pdf481ParseImageDict(const std::string& dict,
                                 PdfImageParams& p) {
    p = PdfImageParams();
    if (!Pdf481DictInt(dict, "/Width", p.width))
        Pdf481DictInt(dict, "/W", p.width);
    if (!Pdf481DictInt(dict, "/Height", p.height))
        Pdf481DictInt(dict, "/H", p.height);
    if (!Pdf481DictInt(dict, "/BitsPerComponent", p.bitsPerComponent))
        Pdf481DictInt(dict, "/BPC", p.bitsPerComponent);
    if (!Pdf481DictName(dict, "/ColorSpace", p.colorSpace))
        Pdf481DictName(dict, "/CS", p.colorSpace);
    size_t dpat = Pdf481FindName(dict, "/DecodeParms");
    if (dpat == std::string::npos) dpat = Pdf481FindName(dict, "/DP");
    if (dpat == std::string::npos) return;
    size_t at = dict.find("<<", dpat);
    if (at == std::string::npos) return;
    std::string parms;
    if (!Pdf481ExtractDict(dict, at, parms)) return;
    Pdf481DictInt(parms, "/K", p.k);
    Pdf481DictBool(parms, "/EndOfLine", p.endOfLine);
    Pdf481DictBool(parms, "/EncodedByteAlign", p.encodedByteAlign);
    Pdf481DictInt(parms, "/Columns", p.columns);
    Pdf481DictInt(parms, "/Rows", p.rows);
    Pdf481DictBool(parms, "/EndOfBlock", p.endOfBlock);
    Pdf481DictBool(parms, "/BlackIs1", p.blackIs1);
    p.hasJbig2Globals =
        Pdf481FindName(parms, "/JBIG2Globals") != std::string::npos;
}

// ------------------------------------------------------------- bit stream
struct Pdf481BitReader {
    const unsigned char* data = nullptr;
    size_t size = 0;        // bytes
    size_t bitPos = 0;
    Pdf481BitReader() = default;
    Pdf481BitReader(const unsigned char* d, size_t n) : data(d), size(n) {}
    size_t RemainingBits() const {
        return size * 8 > bitPos ? size * 8 - bitPos : 0;
    }
    int PeekBit(size_t ahead) const {
        size_t at = bitPos + ahead;
        if (at >= size * 8) return -1;
        return (data[at / 8] >> (7 - (at % 8))) & 1;
    }
    int ReadBit() {
        int b = PeekBit(0);
        if (b >= 0) ++bitPos;
        return b;
    }
    void AlignByte() { bitPos = (bitPos + 7) & ~(size_t)7; }
    // EOL is 000000000001; fill bits are extra zeros before it. No MH or
    // 2D code has 11 leading zeros, so this is unambiguous.
    bool AtEol() const {
        size_t zeros = 0;
        while (PeekBit(zeros) == 0) ++zeros;
        return zeros >= 11 && PeekBit(zeros) == 1;
    }
    bool ConsumeEol() {
        if (!AtEol()) return false;
        while (PeekBit(0) == 0) ++bitPos;
        ++bitPos;   // the 1
        return true;
    }
    bool RemainingAllZero() const {
        for (size_t i = bitPos; i < size * 8; ++i)
            if ((data[i / 8] >> (7 - (i % 8))) & 1) return false;
        return true;
    }
};
struct Pdf481BitWriter {
    std::string bytes;
    int used = 0;   // bits used in last byte
    void Bit(int b) {
        if (used == 0) bytes.push_back('\0');
        if (b) bytes.back() = (char)(bytes.back() | (1 << (7 - used)));
        used = (used + 1) & 7;
    }
    void Code(const char* bits) {
        for (; *bits; ++bits) Bit(*bits == '1');
    }
    void AlignByte() { while (used) Bit(0); }
};

// ------------------------------------------------------------ MH tables
// ITU T.4 Table 1/2/3 run-length codes, written from the specification
// and verified code-by-code against libtiff-encoded fixtures (every
// terminating, makeup and common-makeup code, plus Group 3/Group 4
// strips at 128 and 1728 columns) in the slice-B test harness.
// Index = run length. Terminating codes cover 0..63; makeup codes cover
// multiples of 64 up to 1728 per colour, plus common makeup 1792..2560.
static const char* const kPdf481WhiteTerm[64] = {
    "00110101","000111","0111","1000","1011","1100","1110","1111",
    "10011","10100","00111","01000","001000","000011","110100","110101",
    "101010","101011","0100111","0001100","0001000","0010111","0000011",
    "0000100","0101000","0101011","0010011","0100100","0011000",
    "00000010","00000011","00011010","00011011","00010010","00010011",
    "00010100","00010101","00010110","00010111","00101000","00101001",
    "00101010","00101011","00101100","00101101","00000100","00000101",
    "00001010","00001011","01010010","01010011","01010100","01010101",
    "00100100","00100101","01011000","01011001","01011010","01011011",
    "01001010","01001011","00110010","00110011","00110100"
};
static const char* const kPdf481BlackTerm[64] = {
    "0000110111","010","11","10","011","0011","0010","00011",
    "000101","000100","0000100","0000101","0000111","00000100",
    "00000111","000011000","0000010111","0000011000","0000001000",
    "00001100111","00001101000","00001101100","00000110111",
    "00000101000","00000010111","00000011000","000011001010",
    "000011001011","000011001100","000011001101","000001101000",
    "000001101001","000001101010","000001101011","000011010010",
    "000011010011","000011010100","000011010101","000011010110",
    "000011010111","000001101100","000001101101","000011011010",
    "000011011011","000001010100","000001010101","000001010110",
    "000001010111","000001100100","000001100101","000001010010",
    "000001010011","000000100100","000000110111","000000111000",
    "000000100111","000000101000","000001011000","000001011001",
    "000000101011","000000101100","000001011010","000001100110",
    "000001100111"
};
// Makeup codes, index = run/64 - 1 (64..1728).
static const char* const kPdf481WhiteMakeup[27] = {
    "11011","10010","010111","0110111","00110110","00110111","01100100",
    "01100101","01101000","01100111","011001100","011001101","011010010",
    "011010011","011010100","011010101","011010110","011010111",
    "011011000","011011001","011011010","011011011","010011000",
    "010011001","010011010","011000","010011011"
};
static const char* const kPdf481BlackMakeup[27] = {
    "0000001111","000011001000","000011001001","000001011011",
    "000000110011","000000110100","000000110101","0000001101100",
    "0000001101101","0000001001010","0000001001011","0000001001100",
    "0000001001101","0000001110010","0000001110011","0000001110100",
    "0000001110101","0000001110110","0000001110111","0000001010010",
    "0000001010011","0000001010100","0000001010101","0000001011010",
    "0000001011011","0000001100100","0000001100101"
};
// Common makeup codes (both colours), index = run/64 - 28 (1792..2560).
static const char* const kPdf481CommonMakeup[13] = {
    "00000001000","00000001100","00000001101","000000010010",
    "000000010011","000000010100","000000010101","000000010110",
    "000000010111","000000011100","000000011101","000000011110",
    "000000011111"
};
struct Pdf481MhEntry { int run; bool makeup; };
static const Pdf481MhEntry* Pdf481MhTable(bool black) {
    // [len 1..13][code] flattened; run = -1 = no such code.
    static Pdf481MhEntry tables[2][14 * 8192];
    static bool ready = false;
    if (!ready) {
        for (int c = 0; c < 2; ++c)
            for (auto& e : tables[c]) e = { -1, false };
        auto add = [&](int colour, const char* bits, int run, bool makeup) {
            int len = (int)strlen(bits);
            int code = 0;
            for (const char* p = bits; *p; ++p)
                code = (code << 1) | (*p == '1');
            tables[colour][len * 8192 + code] = { run, makeup };
        };
        for (int i = 0; i < 64; ++i) {
            add(0, kPdf481WhiteTerm[i], i, false);
            add(1, kPdf481BlackTerm[i], i, false);
        }
        for (int i = 0; i < 27; ++i) {
            add(0, kPdf481WhiteMakeup[i], (i + 1) * 64, true);
            add(1, kPdf481BlackMakeup[i], (i + 1) * 64, true);
        }
        for (int i = 0; i < 13; ++i) {
            add(0, kPdf481CommonMakeup[i], (i + 28) * 64, true);
            add(1, kPdf481CommonMakeup[i], (i + 28) * 64, true);
        }
        ready = true;
    }
    return tables[black ? 1 : 0];
}
// Decode one MH run. Returns 1 ok, 0 corrupt/truncated, -1 = EOL found
// (consumed) where a run was expected, i.e. the row ended early.
static int Pdf481DecodeRun(Pdf481BitReader& br, bool black, int& runOut) {
    const Pdf481MhEntry* table = Pdf481MhTable(black);
    runOut = 0;
    bool anyMakeup = false;
    for (;;) {
        if (br.AtEol()) {
            br.ConsumeEol();
            return anyMakeup ? 0 : -1;   // EOL after makeup = corrupt
        }
        int code = 0;
        bool matched = false;
        for (int len = 1; len <= 13; ++len) {
            int bit = br.ReadBit();
            if (bit < 0) return 0;
            code = (code << 1) | bit;
            Pdf481MhEntry e = table[len * 8192 + code];
            if (e.run >= 0) {
                runOut += e.run;
                if (runOut > 1000000) return 0;
                if (!e.makeup) return 1;
                anyMakeup = true;
                matched = true;
                break;
            }
        }
        if (!matched) return 0;
    }
}
static void Pdf481EncodeRun(Pdf481BitWriter& bw, bool black, int run) {
    const char* const* term = black ? kPdf481BlackTerm : kPdf481WhiteTerm;
    const char* const* makeup =
        black ? kPdf481BlackMakeup : kPdf481WhiteMakeup;
    while (run >= 64) {
        int chunk = run >= 2560 ? 2560 : (run / 64) * 64;
        if (chunk >= 1792)
            bw.Code(kPdf481CommonMakeup[chunk / 64 - 28]);
        else
            bw.Code(makeup[chunk / 64 - 1]);
        run -= chunk;
    }
    bw.Code(term[run]);
}

// ---------------------------------------------------------- CCITT decode
// 2D mode codes (T.4 Table 4 / T.6): pass, horizontal, vertical offsets.
enum Pdf481Mode2D {
    kPdf481Pass, kPdf481Horizontal, kPdf481Vertical,
    kPdf481ModeFail, kPdf481ModeEol, kPdf481ModeUnsupported
};
static Pdf481Mode2D Pdf481DecodeMode2D(Pdf481BitReader& br, int& offset,
                                       std::string& reason) {
    if (br.AtEol()) { br.ConsumeEol(); return kPdf481ModeEol; }
    struct Entry { const char* bits; Pdf481Mode2D mode; int offset; };
    static const Entry kEntries[] = {
        { "1", kPdf481Vertical, 0 },
        { "011", kPdf481Vertical, 1 }, { "010", kPdf481Vertical, -1 },
        { "001", kPdf481Horizontal, 0 },
        { "0001", kPdf481Pass, 0 },
        { "000011", kPdf481Vertical, 2 }, { "000010", kPdf481Vertical, -2 },
        { "0000011", kPdf481Vertical, 3 }, { "0000010", kPdf481Vertical, -3 },
        { "0000001111", kPdf481ModeUnsupported, 0 },  // extension
        { "0000001000", kPdf481ModeUnsupported, 0 },  // uncompressed entry
    };
    std::string got;
    for (int len = 1; len <= 10; ++len) {
        int bit = br.ReadBit();
        if (bit < 0) { reason = "CCITT stream truncated in 2D code"; return kPdf481ModeFail; }
        got.push_back(bit ? '1' : '0');
        bool prefix = false;
        for (const Entry& e : kEntries) {
            if (got == e.bits) {
                offset = e.offset;
                if (e.mode == kPdf481ModeUnsupported)
                    reason = "CCITT extension/uncompressed mode not decoded";
                return e.mode;
            }
            if (strncmp(e.bits, got.c_str(), got.size()) == 0) prefix = true;
        }
        if (!prefix) {
            reason = "CCITT invalid 2D code";
            return kPdf481ModeFail;
        }
    }
    reason = "CCITT invalid 2D code";
    return kPdf481ModeFail;
}
// Changing elements of a row: positions where a new colour run starts.
// The imaginary element before the line is white, so a black first pixel
// is a changing element at 0; a white first pixel is not.
static std::vector<std::pair<int, int>> Pdf481Changing(
        const std::vector<unsigned char>& row) {
    std::vector<std::pair<int, int>> out;
    int prev = 0;
    for (int x = 0; x < (int)row.size(); ++x) {
        if (row[x] != prev) out.push_back({ x, row[x] });
        prev = row[x];
    }
    return out;
}
// One 1D (MH) row. row is pre-sized W, values 0 white / 1 black.
static bool Pdf481DecodeRow1D(Pdf481BitReader& br, int w,
                              std::vector<unsigned char>& row,
                              bool& hitEol, std::string& reason) {
    hitEol = false;
    int x = 0;
    bool black = false;
    while (x < w) {
        int run = 0;
        int r = Pdf481DecodeRun(br, black, run);
        if (r < 0) {   // EOL: row ended early, pad white
            hitEol = true;
            for (; x < w; ++x) row[x] = 0;
            return true;
        }
        if (r == 0) {
            reason = "CCITT corrupt/truncated MH run";
            return false;
        }
        if (run > w - x) {
            reason = "CCITT run exceeds Columns";
            return false;
        }
        for (int i = 0; i < run; ++i) row[x++] = black ? 1 : 0;
        black = !black;
    }
    return true;
}
// One 2D (MR/MMR) row against reference row `ref`.
// a0 = start index of the current (uncoded) run, a0colour its colour;
// a1 = start of next run. b1 = first reference changing element to the
// right of a0 whose colour differs from a0colour (a changing element
// at 0 counts on line start, where a0 is the imaginary element before
// the first pixel); b2 = the next changing element after b1.
static bool Pdf481DecodeRow2D(Pdf481BitReader& br, int w,
                              const std::vector<unsigned char>& ref,
                              std::vector<unsigned char>& row,
                              bool& hitEol, std::string& reason,
                              bool& unsupported) {
    hitEol = false;
    unsupported = false;
    std::vector<std::pair<int, int>> ch = Pdf481Changing(ref);
    int a0 = 0;
    int a0colour = 0;
    bool first = true;
    auto fill = [&](int from, int to, int colour) {
        for (int x = from; x < to && x < w; ++x) row[x] = (unsigned char)colour;
    };
    while (a0 < w) {
        int b1 = w, b2 = w;
        for (size_t i = 0; i < ch.size(); ++i) {
            if ((ch[i].first > a0 || (a0 == 0 && ch[i].first == 0)) &&
                ch[i].second != a0colour) {
                b1 = ch[i].first;
                if (i + 1 < ch.size()) b2 = ch[i + 1].first;
                break;
            }
        }
        int offset = 0;
        Pdf481Mode2D mode = Pdf481DecodeMode2D(br, offset, reason);
        if (mode == kPdf481ModeFail) return false;
        if (mode == kPdf481ModeUnsupported) { unsupported = true; return false; }
        if (mode == kPdf481ModeEol) {
            hitEol = true;
            fill(a0, w, 0);
            return true;
        }
        if (mode == kPdf481Pass) {
            if (b2 <= a0) { reason = "CCITT pass mode with no progress"; return false; }
            fill(a0, b2, a0colour);
            a0 = b2;
        } else if (mode == kPdf481Vertical) {
            int a1 = b1 + offset;
            if (a1 > w || a1 < a0 || (a1 == a0 && !first)) {
                reason = "CCITT vertical mode out of range";
                return false;
            }
            fill(a0, a1, a0colour);
            a0 = a1;
            a0colour = !a0colour;
        } else {   // horizontal: MH run in a0colour, then opposite
            int r1 = 0, r2 = 0;
            if (Pdf481DecodeRun(br, a0colour == 1, r1) != 1 ||
                Pdf481DecodeRun(br, a0colour == 0, r2) != 1) {
                reason = "CCITT corrupt/truncated horizontal runs";
                return false;
            }
            int a1 = a0 + r1;
            int a2 = a1 + r2;
            if (a2 > w || a2 <= a0) {
                reason = "CCITT horizontal runs exceed Columns";
                return false;
            }
            fill(a0, a1, a0colour);
            fill(a1, a2, !a0colour);
            a0 = a2;
        }
        first = false;
    }
    return true;
}
static bool Pdf481DecodeCcitt(const PdfImageParams& p,
                              const std::string& data, size_t cap,
                              PdfImageOut& out) {
    long long cols = p.columns > 0 ? p.columns
                     : p.width > 0 ? p.width : 1728;
    if (cols <= 0 || cols > 100000) {
        out.reason = "CCITT Columns out of range";
        return false;
    }
    int w = (int)cols;
    long long rowsExpected = p.rows > 0 ? p.rows
                             : p.height > 0 ? p.height : 0;
    if (rowsExpected > 100000) {
        out.reason = "CCITT Rows out of range";
        return false;
    }
    int stride = (w + 7) / 8;
    Pdf481BitReader br((const unsigned char*)data.data(), data.size());
    // Row coding for the next row: MR and 1D start 1D, MMR is pure 2D.
    bool next2D = p.k < 0;
    if (p.k >= 0 && br.AtEol()) {          // leading EOL (+ MR tag)
        br.ConsumeEol();
        if (p.k > 0) {
            int tag = br.ReadBit();
            if (tag < 0) { out.reason = "CCITT truncated after leading EOL"; return false; }
            next2D = tag == 0;
        }
    }
    std::vector<unsigned char> pixels;
    std::vector<unsigned char> prev((size_t)w, 0);   // imaginary white ref
    long long decoded = 0;
    for (;;) {
        if (rowsExpected > 0 && decoded >= rowsExpected) break;
        if (decoded > 0 && p.encodedByteAlign) br.AlignByte();
        if (br.RemainingBits() == 0 || br.RemainingAllZero()) break;
        if (br.AtEol()) break;   // RTC (T.4) / EOFB (T.6) / stray EOL
        if (decoded == 0 && p.encodedByteAlign) br.AlignByte();
        std::vector<unsigned char> row((size_t)w, 0);
        bool hitEol = false;
        std::string reason;
        bool ok;
        if (next2D) {
            bool unsupported = false;
            ok = Pdf481DecodeRow2D(br, w, prev, row, hitEol, reason,
                                   unsupported);
            if (!ok && unsupported) out.unsupported = true;
        } else {
            ok = Pdf481DecodeRow1D(br, w, row, hitEol, reason);
        }
        if (!ok) { out.reason = reason; return false; }
        if (pixels.size() + (size_t)stride > cap ||
            pixels.size() + (size_t)stride > (size_t)256 * 1024 * 1024) {
            out.reason = "CCITT image exceeds size cap";
            return false;
        }
        size_t base = pixels.size();
        pixels.resize(base + (size_t)stride, 0);
        for (int x = 0; x < w; ++x)
            if (row[x])
                pixels[base + x / 8] |= (unsigned char)(1 << (7 - (x % 8)));
        prev = row;
        ++decoded;
        if (rowsExpected > 0 && decoded >= rowsExpected) break;
        if (hitEol) {
            // The EOL that ended the row doubles as the boundary; an MR
            // tag bit still follows it.
            if (p.k > 0) {
                int tag = br.ReadBit();
                if (tag < 0) break;
                next2D = tag == 0;
            }
            continue;
        }
        if (p.k > 0) {
            if (br.AtEol()) {
                br.ConsumeEol();
                int tag = br.ReadBit();
                if (tag < 0) break;
                next2D = tag == 0;
            } else if (!p.endOfLine) {
                int tag = br.ReadBit();   // tag without EOL (rare writers)
                if (tag < 0) break;
                next2D = tag == 0;
            } else if (br.RemainingBits() == 0 || br.RemainingAllZero()) {
                break;
            } else {
                out.reason = "CCITT MR row not terminated by EOL";
                return false;
            }
        } else if (p.k == 0) {
            if (br.AtEol()) br.ConsumeEol();   // row terminator; RTC is
            // caught as an EOL at the next row start.
        }
        // K < 0 (MMR): rows are back to back; EOFB caught at row start.
    }
    if (decoded == 0) {
        out.reason = "CCITT stream contains no rows";
        return false;
    }
    if (rowsExpected > 0 && decoded < rowsExpected) {
        out.reason = "CCITT stream truncated: " +
                     std::to_string(decoded) + " of " +
                     std::to_string(rowsExpected) + " rows";
        return false;
    }
    out.ok = true;
    out.width = w;
    out.height = (int)decoded;
    out.format = PdfImageOut::kMono1;
    out.stride = stride;
    out.pixels = std::move(pixels);
    out.sampleBlackIs1 = p.blackIs1;
    if (p.width > 0 && p.width != w)
        out.note = "Columns differs from Width; Columns used";
    return true;
}

// ---------------------------------------------------------- CCITT encode
// Test-fixture encoder (also a reference for the mode-choice rules the
// decoder expects). Rows are 0 white / 1 black, all width w.
static void Pdf481EncodeRow1D(Pdf481BitWriter& bw,
                              const std::vector<unsigned char>& row) {
    int w = (int)row.size();
    int x = 0;
    bool black = false;
    for (;;) {
        int run = 0;
        while (x + run < w && (row[x + run] != 0) == black) ++run;
        Pdf481EncodeRun(bw, black, run);
        x += run;
        if (x >= w) break;
        black = !black;
    }
}
static void Pdf481EncodeRow2D(Pdf481BitWriter& bw,
                              const std::vector<unsigned char>& ref,
                              const std::vector<unsigned char>& row) {
    int w = (int)row.size();
    std::vector<std::pair<int, int>> chRef = Pdf481Changing(ref);
    std::vector<std::pair<int, int>> chRow = Pdf481Changing(row);
    auto nextChange = [&](int after, int& pos) {
        pos = w;
        for (auto& c : chRow)
            if (c.first > after) { pos = c.first; return; }
    };
    int a0 = 0;
    int a0colour = 0;
    while (a0 < w) {
        int a1, a2;
        // a1 = end of current run (next changing element, or a0 itself
        // when the row starts with the opposite colour).
        if (a0 < w && row[a0] != a0colour) a1 = a0;
        else nextChange(a0, a1);
        nextChange(a1, a2);
        int b1 = w, b2 = w;
        for (size_t i = 0; i < chRef.size(); ++i) {
            if ((chRef[i].first > a0 || (a0 == 0 && chRef[i].first == 0)) &&
                chRef[i].second != a0colour) {
                b1 = chRef[i].first;
                if (i + 1 < chRef.size()) b2 = chRef[i + 1].first;
                break;
            }
        }
        if (b2 < a1) {
            bw.Code("0001");   // pass
            a0 = b2;
        } else if (abs(a1 - b1) <= 3) {
            static const char* const kVert[7] = {
                "0000010", "000010", "010", "1", "011", "000011", "0000011"
            };
            bw.Code(kVert[a1 - b1 + 3]);
            a0 = a1;
            a0colour = !a0colour;
        } else {
            bw.Code("001");    // horizontal
            Pdf481EncodeRun(bw, a0colour == 1, a1 - a0);
            Pdf481EncodeRun(bw, a0colour == 0, a2 - a1);
            a0 = a2;
        }
    }
}
// Encode a bitmap as a PDF CCITTFaxDecode stream with the given parms.
// MR pattern: 1D row, then K 2D rows, repeating (K from parms, min 1).
static std::string Pdf481EncodeCcitt(
        const std::vector<std::vector<unsigned char>>& rows,
        const PdfImageParams& p) {
    Pdf481BitWriter bw;
    int h = (int)rows.size();
    if (h == 0) return "";
    int w = (int)rows[0].size();
    std::vector<unsigned char> prev((size_t)w, 0);
    auto eol = [&]() { bw.Code("000000000001"); };
    if (p.k >= 0 && p.endOfLine) {
        eol();
        if (p.k > 0) bw.Bit(1);   // first row 1D
    }
    int since1D = 0;
    for (int y = 0; y < h; ++y) {
        if (p.encodedByteAlign) bw.AlignByte();
        bool use2D = p.k < 0 || (p.k > 0 && since1D > 0);
        if (use2D) Pdf481EncodeRow2D(bw, prev, rows[y]);
        else Pdf481EncodeRow1D(bw, rows[y]);
        prev = rows[y];
        bool last = y == h - 1;
        if (p.k == 0) {
            if (p.endOfLine) eol();
        } else if (p.k > 0) {
            ++since1D;
            if (since1D > p.k) since1D = 0;
            bool nextIs1D = since1D == 0;
            if (p.endOfLine) eol();
            bw.Bit(nextIs1D ? 1 : 0);
            if (last && p.endOfBlock) {
                // RTC: five more EOL+tag (six total incl. the one above
                // only when it carried tag 1; decoder stops at the
                // second consecutive EOL either way).
                if (p.encodedByteAlign) bw.AlignByte();
                for (int i = 0; i < 5; ++i) { eol(); bw.Bit(1); }
            }
        } else {
            if (last && p.endOfBlock) { if (p.encodedByteAlign) bw.AlignByte(); eol(); eol(); }   // EOFB
        }
    }
    bw.AlignByte();
    return bw.bytes;
}

// --------------------------------------------------------------- DCT/JPX
#if defined(_WIN32)
struct Pdf481ComInit {
    bool uninit = false;
    Pdf481ComInit() {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        uninit = hr == S_OK || hr == S_FALSE;
    }
    ~Pdf481ComInit() { if (uninit) CoUninitialize(); }
};
static IStream* Pdf481StreamFromBytes(const std::string& data) {
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, data.size());
    if (!hg) return nullptr;
    void* mem = GlobalLock(hg);
    if (!mem) { GlobalFree(hg); return nullptr; }
    memcpy(mem, data.data(), data.size());
    GlobalUnlock(hg);
    IStream* stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(hg, TRUE, &stream))) {
        GlobalFree(hg);
        return nullptr;
    }
    return stream;
}
#endif
static bool Pdf481DecodeDct(const PdfImageParams& p, const std::string& data,
                            size_t cap, PdfImageOut& out) {
    if (data.size() < 4 || (unsigned char)data[0] != 0xFF ||
        (unsigned char)data[1] != 0xD8) {
        out.reason = "DCTDecode stream is not a JPEG (no SOI marker)";
        return false;
    }
#if !defined(_WIN32)
    (void)p; (void)cap;
    out.unsupported = true;
    out.reason = "DCTDecode needs GDI+ (Windows) in this build";
    return false;
#else
    Pdf481ComInit com;
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) {
        out.reason = "GDI+ startup failed";
        return false;
    }
    bool ok = false;
    IStream* stream = Pdf481StreamFromBytes(data);
    if (stream) {
        Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromStream(stream, FALSE);
        if (bmp && bmp->GetLastStatus() == Gdiplus::Ok) {
            int w = (int)bmp->GetWidth();
            int h = (int)bmp->GetHeight();
            if (w > 0 && h > 0 && w <= 100000 && h <= 100000 &&
                (size_t)w * (size_t)h * 4 <= cap &&
                (size_t)w * (size_t)h <= (size_t)100 * 1000 * 1000) {
                Gdiplus::Rect rect(0, 0, w, h);
                Gdiplus::BitmapData bd;
                if (bmp->LockBits(&rect, Gdiplus::ImageLockModeRead,
                                  PixelFormat32bppARGB, &bd) == Gdiplus::Ok) {
                    out.pixels.resize((size_t)w * h * 4);
                    for (int y = 0; y < h; ++y) {
                        const unsigned char* src =
                            (const unsigned char*)bd.Scan0 +
                            (ptrdiff_t)y * bd.Stride;
                        memcpy(&out.pixels[(size_t)y * w * 4], src,
                               (size_t)w * 4);
                    }
                    bmp->UnlockBits(&bd);
                    out.ok = true;
                    out.width = w;
                    out.height = h;
                    out.format = PdfImageOut::kBgra8;
                    out.stride = w * 4;
                    ok = true;
                    if (p.width > 0 && (p.width != w || p.height != h))
                        out.note = "JPEG dimensions differ from dict Width/Height";
                    if (p.colorSpace.find("CMYK") != std::string::npos)
                        out.note += out.note.empty() ? "" : "; ";
                    if (p.colorSpace.find("CMYK") != std::string::npos)
                        out.note += "CMYK JPEG via GDI+ (colour approximate)";
                } else {
                    out.reason = "GDI+ could not lock JPEG pixels";
                }
            } else {
                out.reason = "JPEG dimensions out of range / over cap";
            }
        } else {
            out.reason = "GDI+ could not decode JPEG stream";
        }
        delete bmp;
        stream->Release();
    } else {
        out.reason = "could not create stream for JPEG bytes";
    }
    Gdiplus::GdiplusShutdown(token);
    return ok;
#endif
}
static bool Pdf481DecodeJpx(const PdfImageParams& p, const std::string& data,
                            size_t cap, PdfImageOut& out) {
    static const unsigned char kJp2Sig[12] = {
        0x00,0x00,0x00,0x0C,0x6A,0x50,0x20,0x20,0x0D,0x0A,0x87,0x0A
    };
    bool jp2 = data.size() >= 12 &&
               memcmp(data.data(), kJp2Sig, 12) == 0;
    bool codestream = data.size() >= 2 &&
                      (unsigned char)data[0] == 0xFF &&
                      (unsigned char)data[1] == 0x4F;
    if (!jp2 && !codestream) {
        out.reason = "JPXDecode stream has neither JP2 signature nor "
                     "JPEG 2000 codestream marker";
        return false;
    }
#if !defined(_WIN32)
    (void)p; (void)cap;
    out.unsupported = true;
    out.reason = "JPXDecode: no JPEG 2000 codec available in this build";
    return false;
#else
    // Probe WIC: Windows ships no JPEG 2000 codec, but a third-party
    // codec, if installed, will be found by CreateDecoderFromStream.
    // GUIDs written out so no windowscodecs.lib is needed.
    static const GUID kClsidWicFactory = {
        0xCACAF262,0x9370,0x4615,{0xA1,0x3B,0x9F,0x55,0x39,0xDA,0x4C,0x0A} };
    static const GUID kIidWicFactory = {
        0xEC5EC8A9,0xC395,0x4314,{0x9C,0x77,0x54,0xD7,0xA9,0x35,0xFF,0x70} };
    static const GUID kFmt32bppBgra = {
        0x6FDDC324,0x4E03,0x4BFE,{0xB1,0x85,0x3D,0x77,0x76,0x8D,0xC9,0x10} };
    Pdf481ComInit com;
    IWICImagingFactory* factory = nullptr;
    HRESULT hr = CoCreateInstance(kClsidWicFactory, nullptr,
                                  CLSCTX_INPROC_SERVER, kIidWicFactory,
                                  (void**)&factory);
    if (FAILED(hr) || !factory) {
        out.unsupported = true;
        out.reason = "JPXDecode: WIC imaging factory unavailable";
        return false;
    }
    bool ok = false;
    IStream* stream = Pdf481StreamFromBytes(data);
    IWICBitmapDecoder* decoder = nullptr;
    if (stream)
        hr = factory->CreateDecoderFromStream(
            stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
    else
        hr = E_OUTOFMEMORY;
    if (FAILED(hr) || !decoder) {
        out.unsupported = true;
        out.reason = "JPXDecode: no JPEG 2000 WIC codec installed "
                     "(Windows ships none)";
    } else {
        IWICBitmapFrameDecode* frame = nullptr;
        IWICFormatConverter* conv = nullptr;
        UINT w = 0, h = 0;
        if (SUCCEEDED(decoder->GetFrame(0, &frame)) &&
            SUCCEEDED(frame->GetSize(&w, &h)) && w > 0 && h > 0 &&
            w <= 100000 && h <= 100000 &&
            (size_t)w * h * 4 <= cap &&
            SUCCEEDED(factory->CreateFormatConverter(&conv)) &&
            SUCCEEDED(conv->Initialize(frame, kFmt32bppBgra,
                                       WICBitmapDitherTypeNone, nullptr,
                                       0.0, WICBitmapPaletteTypeCustom))) {
            out.pixels.resize((size_t)w * h * 4);
            if (SUCCEEDED(conv->CopyPixels(nullptr, w * 4,
                                           (UINT)out.pixels.size(),
                                           out.pixels.data()))) {
                out.ok = true;
                out.width = (int)w;
                out.height = (int)h;
                out.format = PdfImageOut::kBgra8;
                out.stride = (int)w * 4;
                ok = true;
            } else {
                out.reason = "JPXDecode: WIC codec failed copying pixels";
            }
        } else {
            out.reason = "JPXDecode: WIC codec failed decoding frame";
        }
        if (conv) conv->Release();
        if (frame) frame->Release();
        decoder->Release();
    }
    if (stream) stream->Release();
    factory->Release();
    (void)p;
    return ok;
#endif
}

// ---------------------------------------------------------------- JBIG2
// Detection only (see header comment). Best-effort segment walk with
// 1-byte segment numbers; reports what was found, never fabricates a
// bitmap.
static bool Pdf481DecodeJbig2(const PdfImageParams& p,
                              const std::string& data, PdfImageOut& out) {
    out.unsupported = true;
    static const unsigned char kSig[8] = {
        0x97,0x4A,0x42,0x32,0x0D,0x0A,0x1A,0x0A
    };
    size_t at = 0;
    bool fileHeader = data.size() >= 8 && memcmp(data.data(), kSig, 8) == 0;
    if (fileHeader) at = 9;   // signature + organisation byte
    static const char* const kTypeNames[] = {
        "symbol dictionary", "intermediate text region",
        "immediate text region", "immediate lossless text region",
        "pattern dictionary", "intermediate halftone region",
        "immediate halftone region", "immediate lossless halftone region",
        "intermediate generic region", "immediate generic region",
        "immediate lossless generic region",
        "intermediate generic refinement region",
        "immediate generic refinement region",
        "immediate lossless generic refinement region",
        "page information", "end of page", "end of stripe",
        "end of file", "profiles", "tables", "colour palette",
        "extension"
    };
    // Segment type values are sparse (0-7,16-26,38-40,48-53,62); map the
    // common ones for the report.
    auto typeName = [&](int t) -> const char* {
        switch (t) {
        case 0: return kTypeNames[0];
        case 4: return kTypeNames[1];
        case 6: return kTypeNames[2];
        case 7: return kTypeNames[3];
        case 16: return kTypeNames[4];
        case 20: return kTypeNames[5];
        case 22: return kTypeNames[6];
        case 23: return kTypeNames[7];
        case 36: return kTypeNames[8];
        case 38: return kTypeNames[9];
        case 39: return kTypeNames[10];
        case 40: return kTypeNames[11];
        case 42: return kTypeNames[12];
        case 43: return kTypeNames[13];
        case 48: return kTypeNames[14];
        case 49: return kTypeNames[15];
        case 50: return kTypeNames[16];
        case 51: return kTypeNames[17];
        case 52: return kTypeNames[18];
        case 53: return kTypeNames[19];
        case 62: return kTypeNames[21];
        default: return "unknown type";
        }
    };
    int segments = 0;
    std::string types;
    bool walkOk = data.size() > at;
    while (walkOk && at < data.size()) {
        size_t start = at;
        if (at + 2 > data.size()) { walkOk = false; break; }
        ++at;   // segment number (1 byte assumed)
        unsigned flags = (unsigned char)data[at++];
        int type = flags & 0x3F;
        bool pageAssoc4 = (flags & 0x80) != 0;
        if (at >= data.size()) { walkOk = false; break; }
        unsigned refByte = (unsigned char)data[at++];
        unsigned refCount = refByte >> 5;
        if (refCount == 7) {
            if (at + 4 > data.size()) { walkOk = false; break; }
            refCount = ((unsigned)(unsigned char)data[at] << 24) |
                       ((unsigned)(unsigned char)data[at + 1] << 16) |
                       ((unsigned)(unsigned char)data[at + 2] << 8) |
                       (unsigned char)data[at + 3];
            refCount &= 0x1FFFFFFF;
            at += 4 + (refCount + 7) / 8;
        }
        at += refCount;                    // referred-to segment numbers
        at += pageAssoc4 ? 4 : 1;          // page association
        if (at + 4 > data.size()) { walkOk = false; break; }
        uint32_t len = ((uint32_t)(unsigned char)data[at] << 24) |
                       ((uint32_t)(unsigned char)data[at + 1] << 16) |
                       ((uint32_t)(unsigned char)data[at + 2] << 8) |
                       (unsigned char)data[at + 3];
        at += 4;
        if (len == 0xFFFFFFFFu) { walkOk = false; break; }  // unknown len
        if (at + len > data.size()) { walkOk = false; break; }
        at += len;
        ++segments;
        if (types.find(typeName(type)) == std::string::npos) {
            if (!types.empty()) types += ", ";
            types += typeName(type);
        }
        if (type == 51) break;             // end of file
        if (at == start) { walkOk = false; break; }
        if (segments > 100000) { walkOk = false; break; }
    }
    out.reason = "JBIG2Decode not implemented (full JBIG2 decoder out of "
                 "slice scope); detected ";
    out.reason += fileHeader ? "JBIG2 file header, " : "embedded JBIG2, ";
    if (segments > 0) {
        out.reason += std::to_string(segments) + " segment(s): " + types;
        if (!walkOk) out.reason += " (segment walk stopped early)";
    } else {
        out.reason += "segment walk failed (multi-byte segment numbers?)";
    }
    if (p.hasJbig2Globals) out.reason += "; JBIG2Globals present";
    return false;
}

// ------------------------------------------------------------ public API
static bool Pdf481IsImageFilter(const std::string& filter) {
    return filter == "CCITTFaxDecode" || filter == "CCF" ||
           filter == "DCTDecode" || filter == "DCT" ||
           filter == "JPXDecode" || filter == "JBIG2Decode";
}
// Decode one PDF image stream (filter already the last in its chain;
// `data` is the still-filter-encoded bytes after any earlier filters
// and decryption). Returns out.ok; on failure out.reason says why and
// out.unsupported distinguishes "recognised but cannot decode here"
// from corrupt data.
static bool PdfDecodeImageStream(const std::string& filter,
                                 const PdfImageParams& params,
                                 const std::string& data, size_t cap,
                                 PdfImageOut& out) {
    out = PdfImageOut();
    if (cap == 0) cap = 64 * 1024 * 1024;
    if (filter == "CCITTFaxDecode" || filter == "CCF")
        return Pdf481DecodeCcitt(params, data, cap, out);
    if (filter == "DCTDecode" || filter == "DCT")
        return Pdf481DecodeDct(params, data, cap, out);
    if (filter == "JPXDecode")
        return Pdf481DecodeJpx(params, data, cap, out);
    if (filter == "JBIG2Decode")
        return Pdf481DecodeJbig2(params, data, out);
    out.unsupported = true;
    out.reason = "not an image filter handled here: " + filter;
    return false;
}
static bool PdfDecodeImageStream(const std::string& filter,
                                 const std::string& dict,
                                 const std::string& data, size_t cap,
                                 PdfImageOut& out) {
    PdfImageParams params;
    Pdf481ParseImageDict(dict, params);
    return PdfDecodeImageStream(filter, params, data, cap, out);
}
// 8-bit grayscale copy (255 white, 0 black), stride = width.
static bool Pdf481ImageToGray8(const PdfImageOut& img,
                               std::vector<unsigned char>& gray) {
    if (!img.ok || img.width <= 0 || img.height <= 0) return false;
    gray.assign((size_t)img.width * img.height, 255);
    for (int y = 0; y < img.height; ++y) {
        const unsigned char* src =
            img.pixels.data() + (size_t)y * img.stride;
        unsigned char* dst = gray.data() + (size_t)y * img.width;
        if (img.format == PdfImageOut::kMono1) {
            for (int x = 0; x < img.width; ++x)
                dst[x] = (src[x / 8] >> (7 - (x % 8))) & 1 ? 0 : 255;
        } else if (img.format == PdfImageOut::kGray8) {
            memcpy(dst, src, (size_t)img.width);
        } else if (img.format == PdfImageOut::kBgra8) {
            for (int x = 0; x < img.width; ++x) {
                int b = src[x * 4], g = src[x * 4 + 1], r = src[x * 4 + 2];
                dst[x] = (unsigned char)((r * 299 + g * 587 + b * 114) / 1000);
            }
        } else {
            return false;
        }
    }
    return true;
}

// ------------------------------------------------------------------- OCR
// Windows.Media.Ocr through raw WinRT ABI. Vtable order and GUIDs are
// from the vendored winrt/impl/Windows.Media.Ocr.0.h,
// Windows.Graphics.Imaging.0.h and Windows.Storage.Streams.0.h (the
// tree has no top-level Windows.Media.Ocr.h projection header).
// combase.dll is loaded at runtime: no new link dependency, and on a
// system without WinRT/OCR language packs this reports unavailable.
#if defined(_WIN32)
struct Pdf481Inspectable {
    virtual HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) = 0;
    virtual ULONG STDMETHODCALLTYPE AddRef() = 0;
    virtual ULONG STDMETHODCALLTYPE Release() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetIids(ULONG*, IID**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetRuntimeClassName(void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetTrustLevel(int*) = 0;
};
struct Pdf481OcrEngineStatics : Pdf481Inspectable {
    virtual HRESULT STDMETHODCALLTYPE get_MaxImageDimension(UINT32*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AvailableRecognizerLanguages(void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsLanguageSupported(void*, boolean*) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryCreateFromLanguage(void*, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryCreateFromUserProfileLanguages(void**) = 0;
};
struct Pdf481OcrEngine : Pdf481Inspectable {
    virtual HRESULT STDMETHODCALLTYPE RecognizeAsync(void*, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_RecognizerLanguage(void**) = 0;
};
struct Pdf481OcrResult : Pdf481Inspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Lines(void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_TextAngle(void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Text(void**) = 0;   // HSTRING
};
struct Pdf481BufferFactory : Pdf481Inspectable {
    virtual HRESULT STDMETHODCALLTYPE Create(UINT32, void**) = 0;
};
struct Pdf481Buffer : Pdf481Inspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Capacity(UINT32*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Length(UINT32*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Length(UINT32) = 0;
};
struct Pdf481SoftwareBitmapStatics : Pdf481Inspectable {
    virtual HRESULT STDMETHODCALLTYPE Copy(void*, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Convert(void*, INT32, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ConvertWithAlpha(void*, INT32, INT32, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateCopyFromBuffer(void*, INT32, INT32, INT32, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateCopyWithAlphaFromBuffer(void*, INT32, INT32, INT32, INT32, void**) = 0;
};
struct Pdf481AsyncInfo : Pdf481Inspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Id(UINT32*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Status(INT32*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_ErrorCode(HRESULT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Cancel() = 0;
    virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};
struct Pdf481AsyncOperation : Pdf481Inspectable {
    virtual HRESULT STDMETHODCALLTYPE put_Completed(void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Completed(void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResults(void**) = 0;
};
struct Pdf481BufferByteAccess : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Buffer(BYTE**) = 0;
};
struct Pdf481Combase {
    HMODULE mod = nullptr;
    HRESULT (WINAPI* RoInitialize)(int) = nullptr;
    HRESULT (WINAPI* RoGetActivationFactory)(void*, REFIID, void**) = nullptr;
    HRESULT (WINAPI* WindowsCreateString)(const WCHAR*, UINT32, void**) = nullptr;
    HRESULT (WINAPI* WindowsDeleteString)(void*) = nullptr;
    const WCHAR* (WINAPI* WindowsGetStringRawBuffer)(void*, UINT32*) = nullptr;
    bool Load(std::string& reason) {
        if (mod) return true;
        mod = LoadLibraryW(L"combase.dll");
        if (!mod) { reason = "OCR unavailable: combase.dll not present"; return false; }
        RoInitialize = (decltype(RoInitialize))GetProcAddress(mod, "RoInitialize");
        RoGetActivationFactory = (decltype(RoGetActivationFactory))
            GetProcAddress(mod, "RoGetActivationFactory");
        WindowsCreateString = (decltype(WindowsCreateString))
            GetProcAddress(mod, "WindowsCreateString");
        WindowsDeleteString = (decltype(WindowsDeleteString))
            GetProcAddress(mod, "WindowsDeleteString");
        WindowsGetStringRawBuffer = (decltype(WindowsGetStringRawBuffer))
            GetProcAddress(mod, "WindowsGetStringRawBuffer");
        if (!RoInitialize || !RoGetActivationFactory || !WindowsCreateString ||
            !WindowsDeleteString || !WindowsGetStringRawBuffer) {
            reason = "OCR unavailable: combase.dll missing WinRT entry points";
            return false;
        }
        return true;
    }
    // Activation factory / statics for a runtime class.
    HRESULT Factory(const WCHAR* className, REFIID iid, void** out) {
        void* hstr = nullptr;
        HRESULT hr = WindowsCreateString(
            className, (UINT32)wcslen(className), &hstr);
        if (FAILED(hr)) return hr;
        hr = RoGetActivationFactory(hstr, iid, out);
        WindowsDeleteString(hstr);
        return hr;
    }
};
static Pdf481Combase& Pdf481CombaseInst() {
    static Pdf481Combase inst;
    return inst;
}
// Create an OcrEngine for the user profile languages. Caller releases
// engine and statics. maxDim receives OcrEngine.MaxImageDimension.
static bool Pdf481CreateOcrEngine(Pdf481OcrEngine*& engine,
                                  Pdf481OcrEngineStatics*& statics,
                                  UINT32& maxDim, std::string& reason) {
    engine = nullptr;
    statics = nullptr;
    maxDim = 10000;
    Pdf481Combase& cb = Pdf481CombaseInst();
    if (!cb.Load(reason)) return false;
    HRESULT hr = cb.RoInitialize(1 /* RO_INIT_MULTITHREADED */);
    if (FAILED(hr) && hr != (HRESULT)0x80010106 /* RPC_E_CHANGED_MODE */) {
        reason = "OCR unavailable: RoInitialize failed";
        return false;
    }
    static const GUID kIidOcrStatics = {
        0x5BFFA85A,0x3384,0x3540,{0x99,0x40,0x69,0x91,0x20,0xD4,0x28,0xA8} };
    hr = cb.Factory(L"Windows.Media.Ocr.OcrEngine", kIidOcrStatics,
                    (void**)&statics);
    if (FAILED(hr) || !statics) {
        reason = "OCR unavailable: Windows.Media.Ocr activation failed";
        return false;
    }
    UINT32 md = 0;
    if (SUCCEEDED(statics->get_MaxImageDimension(&md)) && md > 0) maxDim = md;
    hr = statics->TryCreateFromUserProfileLanguages((void**)&engine);
    if (FAILED(hr) || !engine) {
        reason = "OCR unavailable: no recognizer language installed for "
                 "the user profile";
        statics->Release();
        statics = nullptr;
        return false;
    }
    return true;
}
#endif  // _WIN32
// Is Windows.Media.Ocr usable right now? (Probe result is not cached:
// language packs can be installed while the shell runs.)
static bool Pdf481OcrAvailable(std::string& reason) {
#if !defined(_WIN32)
    reason = "OCR unavailable: Windows.Media.Ocr needs Windows";
    return false;
#else
    Pdf481OcrEngine* engine = nullptr;
    Pdf481OcrEngineStatics* statics = nullptr;
    UINT32 maxDim = 0;
    if (!Pdf481CreateOcrEngine(engine, statics, maxDim, reason))
        return false;
    engine->Release();
    statics->Release();
    reason.clear();
    return true;
#endif
}
// OCR one decoded image. Returns true with `text` (possibly empty when
// the image contains no recognisable text); false + reason when OCR is
// unavailable or the call failed. Never throws across the ABI.
static bool PdfImageOcrText(const PdfImageOut& img, std::wstring& text,
                            std::string& reason) {
    text.clear();
    reason.clear();
    if (!img.ok || img.width <= 0 || img.height <= 0) {
        reason = "OCR: no decoded image";
        return false;
    }
#if !defined(_WIN32)
    reason = "OCR unavailable: Windows.Media.Ocr needs Windows";
    return false;
#else
    Pdf481OcrEngine* engine = nullptr;
    Pdf481OcrEngineStatics* statics = nullptr;
    UINT32 maxDim = 10000;
    if (!Pdf481CreateOcrEngine(engine, statics, maxDim, reason))
        return false;
    bool ok = false;
    Pdf481Buffer* buffer = nullptr;
    Pdf481Inspectable* bitmap = nullptr;
    Pdf481AsyncOperation* asyncOp = nullptr;
    Pdf481OcrResult* result = nullptr;
    do {
        // Scale: OCR likes larger text; respect MaxImageDimension.
        int scaleUp = img.height < 150 ? 3 : img.height < 300 ? 2 : 1;
        int w = img.width * scaleUp;
        int h = img.height * scaleUp;
        while ((w > (int)maxDim || h > (int)maxDim) && scaleUp > 1) {
            --scaleUp;
            w = img.width * scaleUp;
            h = img.height * scaleUp;
        }
        int step = 1;
        while (w / step > (int)maxDim || h / step > (int)maxDim) ++step;
        w /= step;
        h /= step;
        if (w <= 0 || h <= 0) { reason = "OCR: image too large"; break; }
        std::vector<unsigned char> gray;
        if (!Pdf481ImageToGray8(img, gray)) {
            reason = "OCR: unsupported pixel format";
            break;
        }
        // BGRA buffer at the scaled size (nearest neighbour).
        size_t byteCount = (size_t)w * h * 4;
        Pdf481Combase& cb = Pdf481CombaseInst();
        static const GUID kIidBufferFactory = {
            0x71AF914D,0xC10F,0x484B,{0xBC,0x50,0x14,0xBC,0x62,0x3B,0x3A,0x27} };
        static const GUID kIidBufferByteAccess = {
            0x905A0FEF,0xBC53,0x11DF,{0x8C,0x49,0x00,0x1E,0x4F,0xC6,0x86,0xDA} };
        static const GUID kIidBitmapStatics = {
            0xDF0385DB,0x672F,0x4A9D,{0x80,0x6E,0xC2,0x44,0x2F,0x34,0x3E,0x86} };
        static const GUID kIidAsyncInfo = {
            0x00000036,0x0000,0x0000,{0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46} };
        Pdf481BufferFactory* bufFactory = nullptr;
        HRESULT hr = cb.Factory(L"Windows.Storage.Streams.Buffer",
                                kIidBufferFactory, (void**)&bufFactory);
        if (FAILED(hr) || !bufFactory) {
            reason = "OCR: Buffer activation failed";
            break;
        }
        hr = bufFactory->Create((UINT32)byteCount, (void**)&buffer);
        bufFactory->Release();
        if (FAILED(hr) || !buffer) { reason = "OCR: Buffer create failed"; break; }
        Pdf481BufferByteAccess* access = nullptr;
        hr = buffer->QueryInterface(kIidBufferByteAccess, (void**)&access);
        if (FAILED(hr) || !access) { reason = "OCR: IBufferByteAccess missing"; break; }
        BYTE* dst = nullptr;
        hr = access->Buffer(&dst);
        access->Release();
        if (FAILED(hr) || !dst) { reason = "OCR: buffer bytes unavailable"; break; }
        for (int y = 0; y < h; ++y) {
            int sy = (int)((long long)y * img.height / h);
            for (int x = 0; x < w; ++x) {
                int sx = (int)((long long)x * img.width / w);
                unsigned char g = gray[(size_t)sy * img.width + sx];
                BYTE* px = dst + ((size_t)y * w + x) * 4;
                px[0] = px[1] = px[2] = g;
                px[3] = 255;
            }
        }
        buffer->put_Length((UINT32)byteCount);
        Pdf481SoftwareBitmapStatics* bmpStatics = nullptr;
        hr = cb.Factory(L"Windows.Graphics.Imaging.SoftwareBitmap",
                        kIidBitmapStatics, (void**)&bmpStatics);
        if (FAILED(hr) || !bmpStatics) {
            reason = "OCR: SoftwareBitmap activation failed";
            break;
        }
        hr = bmpStatics->CreateCopyFromBuffer(
            buffer, 87 /* BitmapPixelFormat.Bgra8 */, w, h,
            (void**)&bitmap);
        bmpStatics->Release();
        if (FAILED(hr) || !bitmap) {
            reason = "OCR: SoftwareBitmap create failed";
            break;
        }
        hr = engine->RecognizeAsync(bitmap, (void**)&asyncOp);
        if (FAILED(hr) || !asyncOp) {
            reason = "OCR: RecognizeAsync failed";
            break;
        }
        Pdf481AsyncInfo* info = nullptr;
        hr = asyncOp->QueryInterface(kIidAsyncInfo, (void**)&info);
        if (FAILED(hr) || !info) {
            reason = "OCR: IAsyncInfo missing";
            break;
        }
        INT32 status = 0;   // 0 Started, 1 Completed, 2 Canceled, 3 Error
        for (int waited = 0; waited < 30000; waited += 10) {
            if (FAILED(info->get_Status(&status))) { status = 3; break; }
            if (status != 0) break;
            Sleep(10);
        }
        info->Release();
        if (status != 1) {
            reason = status == 0 ? "OCR: timed out after 30 s"
                                 : "OCR: recognition failed";
            break;
        }
        hr = asyncOp->GetResults((void**)&result);
        if (FAILED(hr) || !result) {
            reason = "OCR: GetResults failed";
            break;
        }
        void* hstr = nullptr;
        hr = result->get_Text(&hstr);
        if (FAILED(hr)) { reason = "OCR: OcrResult.Text failed"; break; }
        if (hstr) {
            UINT32 len = 0;
            const WCHAR* raw = cb.WindowsGetStringRawBuffer(hstr, &len);
            if (raw && len) text.assign(raw, raw + len);
            cb.WindowsDeleteString(hstr);
        }
        ok = true;
    } while (false);
    if (result) result->Release();
    if (asyncOp) asyncOp->Release();
    if (bitmap) bitmap->Release();
    if (buffer) buffer->Release();
    engine->Release();
    statics->Release();
    return ok;
#endif
}
// Integration helper for Pdf477DecodeStreamData: decode an image stream
// and return synthetic content-stream text ("<FEFF...> Tj") carrying
// the OCR result, so the existing PdfContentText grep finds it.
// Returns true when the image decoded (content may be empty: no OCR
// text / OCR unavailable -- the image contributes nothing, other text
// is unaffected); false + reason when the stream is corrupt or the
// filter is unsupported here (caller skips just this object).
static bool Pdf481ImageFilterToContent(const std::string& filter,
                                       const std::string& dict,
                                       const std::string& data, size_t cap,
                                       std::string& content,
                                       std::string& reason) {
    content.clear();
    reason.clear();
    PdfImageOut img;
    if (!PdfDecodeImageStream(filter, dict, data, cap, img)) {
        reason = img.reason;
        return false;
    }
    std::wstring text;
    std::string ocrReason;
    if (!PdfImageOcrText(img, text, ocrReason) || text.empty()) {
        reason = ocrReason;
        return true;
    }
    static const char* const kHex = "0123456789ABCDEF";
    content = "<FEFF";
    auto put16 = [&](uint32_t v) {
        for (int shift = 12; shift >= 0; shift -= 4)
            content.push_back(kHex[(v >> shift) & 0xF]);
    };
    for (wchar_t wc : text) {
        uint32_t cp = (uint32_t)wc;
        if (cp >= 0xD800 && cp <= 0xDFFF) { put16(cp); continue; }
        if (cp > 0xFFFF) {
            cp -= 0x10000;
            put16(0xD800 + (cp >> 10));
            put16(0xDC00 + (cp & 0x3FF));
        } else {
            put16(cp);
        }
    }
    content += "> Tj\n";
    return true;
}

// -------------------------------------------------------------- self-test
static std::vector<std::vector<unsigned char>> Pdf481TestBitmap(
        int w, int h, int kind) {
    std::vector<std::vector<unsigned char>> rows(
        (size_t)h, std::vector<unsigned char>((size_t)w, 0));
    uint32_t rng = 0x481481u;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            bool black = false;
            switch (kind) {
            case 0: black = false; break;                    // all white
            case 1: black = true; break;                     // all black
            case 2: black = ((x / 4) + (y / 4)) % 2 == 0; break;  // checker
            case 3:   // text-like: glyph-ish bars on text lines
                black = (y % 10 < 7) && ((x * 7 + y * 13) % 17 < 9) &&
                        (x % 23 < 18);
                break;
            default:  // deterministic pseudo-random (run-rich)
                rng = rng * 1664525u + 1013904223u;
                black = ((rng >> 24) % 5) < 2;
                break;
            }
            rows[y][x] = black ? 1 : 0;
        }
    return rows;
}
static bool Pdf481BitmapMatches(
        const PdfImageOut& img,
        const std::vector<std::vector<unsigned char>>& rows) {
    if (!img.ok || img.format != PdfImageOut::kMono1) return false;
    int h = (int)rows.size();
    int w = h ? (int)rows[0].size() : 0;
    if (img.width != w || img.height != h) return false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int bit = (img.pixels[(size_t)y * img.stride + x / 8] >>
                       (7 - (x % 8))) & 1;
            if (bit != rows[y][x]) return false;
        }
    return true;
}
static void V481PdfSelfTest() {
    STAdd(L"PDF image filters (4.81.0 slice B)");
    struct Case { const wchar_t* name; PdfImageParams p; int w, h, kind; };
    auto base = [](long long k, bool eol, bool align) {
        PdfImageParams p;
        p.k = k;
        p.endOfLine = eol;
        p.encodedByteAlign = align;
        return p;
    };
    std::vector<Case> cases;
    cases.push_back({ L"CCITT T.4 1D (K=0, EOL) checkerboard",
                      base(0, true, false), 128, 32, 2 });
    cases.push_back({ L"CCITT T.4 1D (K=0, no EOL) text-like",
                      base(0, false, false), 200, 40, 3 });
    cases.push_back({ L"CCITT T.4 MR 2D (K=2) text-like",
                      base(2, true, false), 200, 40, 3 });
    cases.push_back({ L"CCITT T.6 MMR (K=-1) checkerboard",
                      base(-1, false, false), 128, 32, 2 });
    cases.push_back({ L"CCITT T.6 MMR (K=-1) pseudo-random odd width",
                      base(-1, false, false), 37, 11, 4 });
    cases.push_back({ L"CCITT T.4 MR byte-aligned (K=1)",
                      base(1, true, true), 90, 20, 3 });
    cases.push_back({ L"CCITT T.6 byte-aligned all white",
                      base(-1, false, true), 1728, 4, 0 });
    cases.push_back({ L"CCITT T.4 1D all black wide (makeup runs)",
                      base(0, true, false), 1728, 3, 1 });
    cases.push_back({ L"CCITT T.6 all black wide (makeup runs)",
                      base(-1, false, false), 1728, 3, 1 });
    for (const Case& c : cases) {
        auto rows = Pdf481TestBitmap(c.w, c.h, c.kind);
        PdfImageParams p = c.p;
        p.width = c.w;
        p.height = c.h;
        p.columns = c.w;
        p.rows = c.h;
        std::string data = Pdf481EncodeCcitt(rows, p);
        PdfImageOut img;
        bool ok = PdfDecodeImageStream("CCITTFaxDecode", p, data,
                                       64 * 1024 * 1024, img);
        STCheck(ok && Pdf481BitmapMatches(img, rows), c.name,
                ok ? L"" : std::wstring(img.reason.begin(), img.reason.end()));
        // BlackIs1 flips sample polarity only; ink output is identical.
        PdfImageParams p2 = p;
        p2.blackIs1 = true;
        PdfImageOut img2;
        bool ok2 = PdfDecodeImageStream("CCITTFaxDecode", p2, data,
                                        64 * 1024 * 1024, img2);
        STCheck(ok2 && img2.sampleBlackIs1 &&
                    Pdf481BitmapMatches(img2, rows),
                std::wstring(c.name) + L" [BlackIs1]", L"");
        // Rows/Height absent: decode to EOFB/RTC/data end.
        PdfImageParams p3 = p;
        p3.rows = 0;
        p3.height = 0;
        PdfImageOut img3;
        bool ok3 = PdfDecodeImageStream("CCITTFaxDecode", p3, data,
                                        64 * 1024 * 1024, img3);
        STCheck(ok3 && Pdf481BitmapMatches(img3, rows),
                std::wstring(c.name) + L" [no Rows]", L"");
    }
    // Dict parsing + dict overload.
    {
        auto rows = Pdf481TestBitmap(64, 8, 3);
        PdfImageParams p = base(-1, false, false);
        p.columns = 64;
        p.rows = 8;
        std::string data = Pdf481EncodeCcitt(rows, p);
        std::string dict =
            "<< /Type /XObject /Subtype /Image /Width 64 /Height 8 "
            "/ColorSpace /DeviceGray /BitsPerComponent 1 "
            "/Filter /CCITTFaxDecode /DecodeParms << /K -1 /Columns 64 "
            "/Rows 8 /BlackIs1 true >> /Length 123 >>";
        PdfImageOut img;
        bool ok = PdfDecodeImageStream("CCITTFaxDecode", dict, data,
                                       64 * 1024 * 1024, img);
        STCheck(ok && img.sampleBlackIs1 && Pdf481BitmapMatches(img, rows),
                L"CCITT via stream dict parsing", L"");
        std::string content, reason;
        bool handled = Pdf481ImageFilterToContent(
            "CCITTFaxDecode", dict, data, 64 * 1024 * 1024, content, reason);
        STCheck(handled,
                L"image filter -> synthetic content handled (OCR or empty)",
                content.empty() ? L"no OCR text" : L"OCR text present");
    }
    // Corrupt / truncated streams must fail, never yield a bitmap.
    {
        auto rows = Pdf481TestBitmap(128, 32, 3);
        PdfImageParams p = base(-1, false, false);
        p.columns = 128;
        p.rows = 32;
        std::string data = Pdf481EncodeCcitt(rows, p);
        PdfImageOut img;
        std::string truncated = data.substr(0, data.size() / 2);
        STCheck(!PdfDecodeImageStream("CCITTFaxDecode", p, truncated,
                                      64 * 1024 * 1024, img) && !img.ok,
                L"CCITT truncated MMR stream fails", L"");
        // Extension code in 2D mode: detected, reported unsupported.
        Pdf481BitWriter bw;
        bw.Code("0000001111");
        bw.AlignByte();
        STCheck(!PdfDecodeImageStream("CCITTFaxDecode", p, bw.bytes,
                                      64 * 1024 * 1024, img) &&
                    !img.ok && img.unsupported,
                L"CCITT extension-mode stream reported unsupported", L"");
        // Run longer than Columns in 1D mode: corrupt.
        PdfImageParams pover = base(0, true, false);
        pover.columns = 128;
        pover.rows = 1;
        Pdf481BitWriter bw2;
        bw2.Code("000000000001");          // EOL
        Pdf481EncodeRun(bw2, false, 2560); // white run >> Columns
        bw2.AlignByte();
        STCheck(!PdfDecodeImageStream("CCITTFaxDecode", pover, bw2.bytes,
                                      64 * 1024 * 1024, img) && !img.ok,
                L"CCITT run exceeding Columns fails", L"");
        PdfImageParams p1 = base(0, true, false);
        p1.columns = 128;
        p1.rows = 32;
        std::string data1 = Pdf481EncodeCcitt(rows, p1);
        STCheck(!PdfDecodeImageStream(
                    "CCITTFaxDecode", p1, data1.substr(0, data1.size() / 3),
                    64 * 1024 * 1024, img) && !img.ok,
                L"CCITT truncated 1D stream fails", L"");
    }
    // DCT: tiny embedded JPEG fixture (24x16 gradient, generated for
    // this test; bytes live in code, no binary file in the repo).
    {
        static const unsigned char kJpeg[] = {
            0xff,0xd8,0xff,0xe0,0x00,0x10,0x4a,0x46,0x49,0x46,0x00,0x01,
            0x01,0x00,0x00,0x01,0x00,0x01,0x00,0x00,0xff,0xdb,0x00,0x43,
            0x00,0x03,0x02,0x02,0x03,0x02,0x02,0x03,0x03,0x03,0x03,0x04,
            0x03,0x03,0x04,0x05,0x08,0x05,0x05,0x04,0x04,0x05,0x0a,0x07,
            0x07,0x06,0x08,0x0c,0x0a,0x0c,0x0c,0x0b,0x0a,0x0b,0x0b,0x0d,
            0x0e,0x12,0x10,0x0d,0x0e,0x11,0x0e,0x0b,0x0b,0x10,0x16,0x10,
            0x11,0x13,0x14,0x15,0x15,0x15,0x0c,0x0f,0x17,0x18,0x16,0x14,
            0x18,0x12,0x14,0x15,0x14,0xff,0xdb,0x00,0x43,0x01,0x03,0x04,
            0x04,0x05,0x04,0x05,0x09,0x05,0x05,0x09,0x14,0x0d,0x0b,0x0d,
            0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,
            0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,
            0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,
            0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,0x14,
            0x14,0x14,0xff,0xc0,0x00,0x11,0x08,0x00,0x10,0x00,0x18,0x03,
            0x01,0x22,0x00,0x02,0x11,0x01,0x03,0x11,0x01,0xff,0xc4,0x00,
            0x1f,0x00,0x00,0x01,0x05,0x01,0x01,0x01,0x01,0x01,0x01,0x00,
            0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x02,0x03,0x04,0x05,
            0x06,0x07,0x08,0x09,0x0a,0x0b,0xff,0xc4,0x00,0xb5,0x10,0x00,
            0x02,0x01,0x03,0x03,0x02,0x04,0x03,0x05,0x05,0x04,0x04,0x00,
            0x00,0x01,0x7d,0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,
            0x31,0x41,0x06,0x13,0x51,0x61,0x07,0x22,0x71,0x14,0x32,0x81,
            0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,0x24,
            0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,
            0x26,0x27,0x28,0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,
            0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4a,0x53,0x54,0x55,0x56,
            0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6a,
            0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,
            0x87,0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,
            0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,
            0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,0xc6,
            0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,
            0xda,0xe1,0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,
            0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,0xf9,0xfa,0xff,0xc4,0x00,
            0x1f,0x01,0x00,0x03,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,
            0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x02,0x03,0x04,0x05,
            0x06,0x07,0x08,0x09,0x0a,0x0b,0xff,0xc4,0x00,0xb5,0x11,0x00,
            0x02,0x01,0x02,0x04,0x04,0x03,0x04,0x07,0x05,0x04,0x04,0x00,
            0x01,0x02,0x77,0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,
            0x06,0x12,0x41,0x51,0x07,0x61,0x71,0x13,0x22,0x32,0x81,0x08,
            0x14,0x42,0x91,0xa1,0xb1,0xc1,0x09,0x23,0x33,0x52,0xf0,0x15,
            0x62,0x72,0xd1,0x0a,0x16,0x24,0x34,0xe1,0x25,0xf1,0x17,0x18,
            0x19,0x1a,0x26,0x27,0x28,0x29,0x2a,0x35,0x36,0x37,0x38,0x39,
            0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4a,0x53,0x54,0x55,
            0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,
            0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x82,0x83,0x84,
            0x85,0x86,0x87,0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,
            0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,0xa8,0xa9,0xaa,
            0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,
            0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,
            0xd8,0xd9,0xda,0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,
            0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,0xf9,0xfa,0xff,0xda,0x00,
            0x0c,0x03,0x01,0x00,0x02,0x11,0x03,0x11,0x00,0x3f,0x00,0xf9,
            0x13,0x44,0xf8,0x55,0xf7,0x7f,0x73,0xfa,0x57,0xa0,0x68,0x9f,
            0x0a,0x7e,0xef,0xee,0x7f,0x4a,0xfa,0x23,0x44,0xf8,0x55,0xf7,
            0x7f,0x73,0xfa,0x57,0xa0,0x68,0x9f,0x0a,0xbe,0xef,0xee,0xbf,
            0x4a,0xf7,0xf1,0xfc,0x61,0xbf,0xbc,0x7c,0x0f,0x08,0xf1,0xef,
            0xc3,0xef,0x9f,0x3b,0xe8,0x9f,0x0a,0x7e,0xef,0xee,0x7f,0x4a,
            0x2b,0xec,0x8d,0x13,0xe1,0x57,0xdd,0xfd,0xcf,0xe9,0x45,0x7c,
            0x0d,0x7e,0x30,0xf7,0xfe,0x23,0xfa,0xe3,0x2a,0xe3,0xdf,0xf6,
            0x65,0xef,0x9f,0xff,0xd9,
        };
        std::string data((const char*)kJpeg, sizeof(kJpeg));
        PdfImageParams p;
        p.width = 24;
        p.height = 16;
        p.colorSpace = "DeviceRGB";
        PdfImageOut img;
        bool ok = PdfDecodeImageStream("DCTDecode", p, data,
                                       64 * 1024 * 1024, img);
#if defined(_WIN32)
        STCheck(ok && img.width == 24 && img.height == 16 &&
                    img.format == PdfImageOut::kBgra8 &&
                    img.pixels.size() == (size_t)24 * 16 * 4,
                L"DCTDecode JPEG via GDI+ (24x16 BGRA)",
                ok ? L"" : std::wstring(img.reason.begin(), img.reason.end()));
#else
        STCheck(!ok && img.unsupported,
                L"DCTDecode reports GDI+/Windows requirement off-Windows",
                L"");
#endif
        PdfImageOut bad;
        STCheck(!PdfDecodeImageStream("DCTDecode", p, "not a jpeg",
                                      64 * 1024 * 1024, bad) && !bad.ok,
                L"DCTDecode non-JPEG stream fails", L"");
    }
    // JPX / JBIG2: recognised, honest unsupported (JPX decodes only if
    // a third-party WIC JPEG 2000 codec happens to be installed).
    {
        static const unsigned char kJp2Sig[12] = {
            0x00,0x00,0x00,0x0C,0x6A,0x50,0x20,0x20,0x0D,0x0A,0x87,0x0A
        };
        std::string data((const char*)kJp2Sig, 12);
        data.append(64, '\0');
        PdfImageOut img;
        bool ok = PdfDecodeImageStream("JPXDecode", PdfImageParams(), data,
                                       64 * 1024 * 1024, img);
        STCheck(ok || (img.unsupported &&
                       img.reason.find("JPEG 2000") != std::string::npos),
                L"JPXDecode decodes via WIC codec or reports none installed",
                std::wstring(img.reason.begin(), img.reason.end()));
        // Minimal JBIG2: one page-information segment (type 48).
        std::string jbig2;
        jbig2.push_back('\x01');        // segment number
        jbig2.push_back('\x30');        // flags: type 48, 1-byte page assoc
        jbig2.push_back('\x00');        // referred-to count 0
        jbig2.push_back('\x01');        // page 1
        jbig2.append("\x00\x00\x00\x13", 4);   // data length 19
        jbig2.append(19, '\0');
        PdfImageParams jp;
        jp.hasJbig2Globals = true;
        PdfImageOut jimg;
        bool jok = PdfDecodeImageStream("JBIG2Decode", jp, jbig2,
                                        64 * 1024 * 1024, jimg);
        STCheck(!jok && jimg.unsupported &&
                    jimg.reason.find("JBIG2") != std::string::npos &&
                    jimg.reason.find("page information") != std::string::npos,
                L"JBIG2Decode detected, unsupported with segment report",
                std::wstring(jimg.reason.begin(), jimg.reason.end()));
    }
    // OCR availability + call path returns cleanly either way.
    {
        std::string reason;
        bool avail = Pdf481OcrAvailable(reason);
        STAdd(std::wstring(L"  [info] Windows.Media.Ocr ") +
              (avail ? L"available" : L"unavailable") +
              (reason.empty() ? L""
                              : L" - " + std::wstring(reason.begin(),
                                                      reason.end())));
        auto rows = Pdf481TestBitmap(200, 40, 3);
        PdfImageParams p = base(-1, false, false);
        p.columns = 200;
        p.rows = 40;
        PdfImageOut img;
        PdfDecodeImageStream("CCITTFaxDecode", p,
                             Pdf481EncodeCcitt(rows, p),
                             64 * 1024 * 1024, img);
        std::wstring text;
        std::string ocrReason;
        bool ocrOk = PdfImageOcrText(img, text, ocrReason);
        STCheck(ocrOk || !ocrReason.empty(),
                L"OCR call path returns text or a reason, never crashes",
                ocrOk ? std::to_wstring(text.size()) + L" chars"
                      : std::wstring(ocrReason.begin(), ocrReason.end()));
    }
}
