#pragma once
// ---- 4.77.0: content grep for PDF object/xref streams + Standard-handler
// encryption, legacy Office (OLE2/CFB .doc/.xls/.ppt), and archives
// (CAB, 7z, RAR, TAR, GZIP, XZ). Included AFTER feat_v475_search.h; reuses
// its inflate, PDF CMap/content-text, grep sinks and texty-entry check.
// No new dependencies: MD5, RC4, AES-128 and LZMA/LZMA2 below are
// self-contained clean-room implementations (no BCrypt, no extra libs).
// 4.78.0 slice A adds feat_v478_formats.h (pure SHA-2/AES-256/LZW/BZip2/
// BCJ/BCJ2/7zAES/LZX primitives, host-tested standalone) and wires it in:
// PDF AES-256 R5/R6 + LZWDecode + Type3 CharProcs text, BZip2, CAB LZX
// (incl. Intel E8), 7z BZip2/BCJ/BCJ2/7zAES, multi-member gzip, XZ BCJ.
//
// Password plumbing: there is no password field in UltraGrepOpts and the
// search dispatch supplies none, so passwords are read from the registry
// under HKCU\Software\StarDesktop: "PdfPassword" / "ArchivePassword"
// (specific) falling back to "SearchPassword" (shared). An explicitly
// supplied password argument still wins; the empty password is always
// tried for PDFs (many "encrypted" PDFs open with it). 7zAES uses the
// archive password. Values are stored by the user in plain text in the
// registry -- that is their choice; nothing is written by this code.
//
// Honest limits (also in the parity docs):
//  - PDF: files >256 MB fall back to the 4.76 streaming path (no ObjStm /
//    decryption there). Non-Standard handlers and R7/AES-GCM are reported
//    not-supported via UltraGrepPdf477Ex status, not guessed. Password
//    SASLprep is approximated (UTF-8, truncate to 127 bytes; no NFKC /
//    prohibited-character mapping). DCT/JPX/CCITT/JBIG2 image streams are
//    not decoded. Type3 text comes from Tj/TJ inside glyph CharProcs
//    mapped through the font's ToUnicode/Differences; glyphs drawn purely
//    as paths yield no text.
//  - Legacy Office: encrypted .doc/.xls/.ppt are not decrypted. .doc text
//    comes from the piece table (CLX) with a text-run fallback; .xls from
//    BIFF SST/LABEL records; .ppt from text atoms. Formatting is ignored.
//  - Archives: CAB Quantum folders and multi-cabinet continuations are
//    skipped; 7z PPMd folders are skipped (all other common coders incl.
//    BZip2/BCJ/BCJ2/7zAES decode); RAR compressed entries are skipped
//    (stored only, RAR4+RAR5); XZ checksums are sized/skipped, not
//    verified. Only text-like entries are grepped (UltraEntryTexty),
//    total extracted per archive is capped at 8 GiB and a >200:1
//    expansion past 100 MB aborts that entry/folder.
#include "feat_v478_formats.h"

// Optional in-process archive password (set by a future password prompt
// or by the self-test); tried before registry values. UTF-8.
static std::string& Fmt478ArchivePasswordOverride() {
    static std::string value;
    return value;
}
// Password candidates in try-order: explicit argument first (if non-empty),
// then the specific registry value, then the shared one, then "" for PDF
// (empty user password). Duplicates removed. Returned as UTF-8.
static std::vector<std::string> Fmt478PasswordCandidates(
        bool pdf, const std::string& supplied) {
    std::vector<std::string> out;
    auto add = [&](const std::string& pw) {
        if (std::find(out.begin(), out.end(), pw) == out.end())
            out.push_back(pw);
    };
    if (!supplied.empty()) add(supplied);
    if (!pdf && !Fmt478ArchivePasswordOverride().empty())
        add(Fmt478ArchivePasswordOverride());
    std::wstring specific = RegGetStr(pdf ? L"PdfPassword"
                                          : L"ArchivePassword");
    if (!specific.empty()) add(StToUtf8(specific));
    std::wstring shared = RegGetStr(L"SearchPassword");
    if (!shared.empty()) add(StToUtf8(shared));
    if (supplied.empty() && out.empty()) add("");
    else if (pdf) add("");
    return out;
}
// SASLprep PDF password preparation (ISO 32000-2 / RFC 4013), 4.82.0:
// map (non-ASCII space -> space, commonly-mapped-to-nothing removed),
// NFKC via Windows NormalizeString (dynamic Normaliz.dll; absent ->
// unnormalized fallback), prohibited-output check (controls, private
// use, non-characters, surrogates, inappropriate plain-text), then
// UTF-8 truncated to 127 bytes without splitting a sequence. If the
// password contains prohibited characters RFC 4013 says reject; we
// return the unprepped password instead so a writer that did not prep
// can still be unlocked (labelled, never silently altered).
static std::string Fmt478PdfPasswordPrep(const std::string& password) {
    auto trunc127 = [](std::string v) {
        if (v.size() <= 127) return v;
        size_t n = 127;
        while (n > 0 && ((BYTE)v[n] & 0xC0) == 0x80) --n;
        return v.substr(0, n);
    };
    std::wstring w = StFromUtf8(password);
    if (w.empty() && !password.empty()) return trunc127(password);
    std::wstring mapped;
    for (wchar_t c : w) {
        if (c == 0x00A0 || (c >= 0x2000 && c <= 0x200B) || c == 0x202F ||
            c == 0x205F || c == 0x3000) { mapped += L' '; continue; }
        if (c == 0x00AD || c == 0x1806 || c == 0x200C || c == 0x200D ||
            c == 0xFEFF || (c >= 0xFE00 && c <= 0xFE0F)) continue;
        mapped += c;
    }
    typedef int (WINAPI* NormalizeStringFn)(int, LPCWSTR, int, LPWSTR, int);
    static NormalizeStringFn normalize = []() -> NormalizeStringFn {
        HMODULE m = LoadLibraryW(L"Normaliz.dll");
        return m ? (NormalizeStringFn)GetProcAddress(m, "NormalizeString")
                 : nullptr;
    }();
    std::wstring norm = mapped;
    if (normalize && !mapped.empty()) {
        const int kNormalizationKC = 5;
        int need = normalize(kNormalizationKC, mapped.c_str(),
                             (int)mapped.size(), nullptr, 0);
        if (need > 0) {
            std::wstring buf((size_t)need, L'\0');
            int got = normalize(kNormalizationKC, mapped.c_str(),
                                (int)mapped.size(), buf.data(), need);
            if (got > 0) { buf.resize((size_t)got); norm = buf; }
        }
    }
    for (size_t i = 0; i < norm.size(); ++i) {
        uint32_t cp = norm[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < norm.size() &&
            norm[i + 1] >= 0xDC00 && norm[i + 1] <= 0xDFFF) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (norm[i + 1] - 0xDC00);
            ++i;
        }
        bool prohibited =
            cp < 0x20 || (cp >= 0x7F && cp <= 0xA0) ||
            (cp >= 0xD800 && cp <= 0xDFFF) ||
            (cp >= 0xE000 && cp <= 0xF8FF) ||
            (cp >= 0xF0000 && cp <= 0xFFFFD) ||
            (cp >= 0x100000 && cp <= 0x10FFFD) ||
            (cp & 0xFFFE) == 0xFFFE ||
            (cp >= 0xFDD0 && cp <= 0xFDEF) ||
            (cp >= 0xFFF9 && cp <= 0xFFFD) ||
            (cp >= 0x2FF0 && cp <= 0x2FFB) ||
            (cp >= 0x0340 && cp <= 0x0341) ||
            (cp >= 0x200E && cp <= 0x200F) ||
            (cp >= 0x202A && cp <= 0x202E) ||
            (cp >= 0x206A && cp <= 0x206F);
        if (prohibited) return trunc127(password);
    }
    return trunc127(StToUtf8(norm));
}
static void STCheck(bool, const std::wstring&, const std::wstring&);
static void V482SaslSelfTest() {
    // U+00A0 -> space, U+00AD removed, fullwidth A (U+FF21) NFKC -> A,
    // ligature fi (U+FB01) NFKC -> fi (when NormalizeString present).
    std::string in = StToUtf8(L"a\u00A0b\u00ADc\uFF21\uFB01");
    std::string out = Fmt478PdfPasswordPrep(in);
    bool ok = out == "a bcAfi" || out == StToUtf8(L"a bc\uFF21\uFB01");
    std::string longPw(200, 'x');
    ok = ok && Fmt478PdfPasswordPrep(longPw).size() == 127;
    ok = ok && Fmt478PdfPasswordPrep("plain") == "plain";
    STCheck(ok, L"4.82.0 SASLprep NFKC/map/truncate PDF password prep",
            StFromUtf8(out));
}

// ------------------------------------------------------------------ common
template <typename T> static T Fmt477Min(T a, T b) { return a < b ? a : b; }
template <typename T> static T Fmt477Max(T a, T b) { return a > b ? a : b; }
static uint16_t Fmt477Rd16(const BYTE* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t Fmt477Rd32(const BYTE* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}
static uint64_t Fmt477Rd64(const BYTE* p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = (v << 8) | p[i];
    return v;
}
static uint32_t Fmt477Rd32BE(const BYTE* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
static void Fmt477Wr16(std::string& s, size_t at, uint16_t v) {
    s[at] = (char)(v & 0xFF); s[at + 1] = (char)(v >> 8);
}
static void Fmt477Wr32(std::string& s, size_t at, uint32_t v) {
    for (int i = 0; i < 4; ++i) s[at + i] = (char)((v >> (8 * i)) & 0xFF);
}
static void Fmt477Put16(std::string& s, uint16_t v) {
    s.push_back((char)(v & 0xFF)); s.push_back((char)(v >> 8));
}
static void Fmt477Put32(std::string& s, uint32_t v) {
    for (int i = 0; i < 4; ++i) s.push_back((char)((v >> (8 * i)) & 0xFF));
}
static void Fmt477Put64(std::string& s, uint64_t v) {
    for (int i = 0; i < 8; ++i) s.push_back((char)((v >> (8 * i)) & 0xFF));
}
static uint32_t Fmt477Crc32(const BYTE* data, size_t len, uint32_t crc = 0xFFFFFFFFu) {
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = true;
    }
    for (size_t i = 0; i < len; ++i)
        crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}
static uint32_t Fmt477Adler32(const BYTE* data, size_t len) {
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < len; ++i) {
        a = (a + data[i]) % 65521;
        b = (b + a) % 65521;
    }
    return (b << 16) | a;
}
// Grep a wide text blob; returns true on hit.
static bool Fmt477GrepWide(const std::wstring& text, const std::wstring& needle,
                           const UltraGrepOpts& opts, int& outLine,
                           std::wstring& outSnippet) {
    if (text.empty()) return false;
    return GrepInText(text, needle, opts, outLine, outSnippet);
}
// Feed raw entry bytes through the streaming grep sink in chunks.
static bool Fmt477GrepBytes(const BYTE* data, size_t len, const std::wstring& needle,
                            const UltraGrepOpts& opts, int& outLine,
                            std::wstring& outSnippet) {
    GrepSink sink(needle, opts, false);
    size_t at = 0;
    while (at < len) {
        size_t n = Fmt477Min(len - at, (size_t)65536);
        if (!sink.Write(data + at, n)) break;
        at += n;
    }
    if (sink.binary) return false;
    if (sink.Finish()) {
        outLine = sink.Line();
        outSnippet = sink.Snippet();
        return true;
    }
    return false;
}
static bool Fmt477RatioBomb(ULONGLONG compSize, ULONGLONG uncompSize) {
    return uncompSize > 100ULL * 1024 * 1024 && compSize > 0 &&
           uncompSize / compSize > 200;
}
static const ULONGLONG kFmt477MaxExtracted = 8ULL * 1024 * 1024 * 1024;

// Inflate with a preset dictionary (MSZIP blocks may reference the previous
// 32 KB). Reuses feat_v475's Huffman/InflateBits; `out` receives only the
// newly decoded bytes. Returns false on corrupt input / ceiling.
static bool Fmt477InflateRawDict(const BYTE* data, size_t size, const std::string& dict,
                                 std::string& out, size_t maxOut) {
    static const uint16_t kLenBase[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
    static const uint8_t kLenExtra[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const uint16_t kDistBase[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
    static const uint8_t kDistExtra[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
    InflateBits b{ data, size };
    out = dict.size() > 32768 ? dict.substr(dict.size() - 32768) : dict;
    size_t base = out.size();
    for (;;) {
        int bfinal = b.Bits(1);
        int btype = b.Bits(2);
        if (bfinal < 0 || btype < 0) return false;
        if (btype == 0) {
            b.bitbuf = 0; b.bitcnt = 0;
            if (b.pos + 4 > size) return false;
            unsigned len = data[b.pos] | (data[b.pos + 1] << 8);
            unsigned nlen = data[b.pos + 2] | (data[b.pos + 3] << 8);
            b.pos += 4;
            if (len != (~nlen & 0xFFFFu) || b.pos + len > size) return false;
            out.append((const char*)data + b.pos, len);
            b.pos += len;
            if (out.size() - base > maxOut) return false;
        } else {
            Huffman lit, dist;
            if (btype == 1) {
                uint8_t ll[288], dd[32];
                for (int i = 0; i < 144; ++i) ll[i] = 8;
                for (int i = 144; i < 256; ++i) ll[i] = 9;
                for (int i = 256; i < 280; ++i) ll[i] = 7;
                for (int i = 280; i < 288; ++i) ll[i] = 8;
                for (int i = 0; i < 32; ++i) dd[i] = 5;
                if (!lit.Build(ll, 288) || !dist.Build(dd, 32)) return false;
            } else if (btype == 2) {
                int hlit = b.Bits(5), hdist = b.Bits(5), hclen = b.Bits(4);
                if (hlit < 0 || hdist < 0 || hclen < 0) return false;
                hlit += 257; hdist += 1; hclen += 4;
                static const uint8_t kOrder[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
                uint8_t clen[19] = {};
                for (int i = 0; i < hclen; ++i) {
                    int v = b.Bits(3);
                    if (v < 0) return false;
                    clen[kOrder[i]] = (uint8_t)v;
                }
                Huffman ch;
                if (!ch.Build(clen, 19)) return false;
                uint8_t lengths[288 + 32] = {};
                int total = hlit + hdist, i = 0;
                while (i < total) {
                    int sym = ch.Decode(b);
                    if (sym < 0) return false;
                    if (sym < 16) lengths[i++] = (uint8_t)sym;
                    else if (sym == 16) {
                        if (i == 0) return false;
                        int rep = b.Bits(2); if (rep < 0) return false;
                        rep += 3;
                        uint8_t prev = lengths[i - 1];
                        while (rep-- > 0 && i < total) lengths[i++] = prev;
                    } else if (sym == 17) {
                        int rep = b.Bits(3); if (rep < 0) return false;
                        rep += 3;
                        while (rep-- > 0 && i < total) lengths[i++] = 0;
                    } else {
                        int rep = b.Bits(7); if (rep < 0) return false;
                        rep += 11;
                        while (rep-- > 0 && i < total) lengths[i++] = 0;
                    }
                }
                if (!lit.Build(lengths, hlit) || !dist.Build(lengths + hlit, hdist)) return false;
            } else return false;
            for (;;) {
                int sym = lit.Decode(b);
                if (sym < 0) return false;
                if (sym < 256) {
                    out.push_back((char)sym);
                    if (out.size() - base > maxOut) return false;
                } else if (sym == 256) {
                    break;
                } else {
                    int li = sym - 257;
                    if (li >= 29) return false;
                    int len = kLenBase[li];
                    if (kLenExtra[li]) {
                        int e = b.Bits(kLenExtra[li]);
                        if (e < 0) return false;
                        len += e;
                    }
                    int dsym = dist.Decode(b);
                    if (dsym < 0 || dsym >= 30) return false;
                    int d = kDistBase[dsym];
                    if (kDistExtra[dsym]) {
                        int e = b.Bits(kDistExtra[dsym]);
                        if (e < 0) return false;
                        d += e;
                    }
                    if ((size_t)d > out.size()) return false;
                    if (out.size() - base + (size_t)len > maxOut) return false;
                    size_t from = out.size() - (size_t)d;
                    for (int k = 0; k < len; ++k) out.push_back(out[from + (size_t)k]);
                }
            }
        }
        if (bfinal) break;
    }
    out.erase(0, base);
    return true;
}

// ------------------------------------------------------------------ MD5
struct Fmt477Md5 {
    uint32_t a = 0x67452301, b = 0xEFCDAB89, c = 0x98BADCFE, d = 0x10325476;
    uint64_t total = 0;
    BYTE buf[64];
    size_t bufLen = 0;
    static uint32_t RotL(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }
    void Block(const BYTE* p) {
        static const uint32_t kK[64] = {
            0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,
            0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
            0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,
            0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
            0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,
            0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
            0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,
            0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391 };
        static const int kS[64] = {
            7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,
            5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,
            4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,
            6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21 };
        uint32_t m[16];
        for (int i = 0; i < 16; ++i) m[i] = Fmt477Rd32(p + 4 * i);
        uint32_t A = a, B = b, C = c, D = d;
        for (int i = 0; i < 64; ++i) {
            uint32_t f;
            int g;
            if (i < 16)      { f = (B & C) | (~B & D); g = i; }
            else if (i < 32) { f = (D & B) | (~D & C); g = (5 * i + 1) & 15; }
            else if (i < 48) { f = B ^ C ^ D;          g = (3 * i + 5) & 15; }
            else             { f = C ^ (B | ~D);       g = (7 * i) & 15; }
            uint32_t tmp = D;
            D = C; C = B;
            B = B + RotL(A + f + kK[i] + m[g], kS[i]);
            A = tmp;
        }
        a += A; b += B; c += C; d += D;
    }
    void Update(const BYTE* data, size_t len) {
        total += len;
        while (len > 0) {
            size_t take = Fmt477Min(len, sizeof(buf) - bufLen);
            memcpy(buf + bufLen, data, take);
            bufLen += take; data += take; len -= take;
            if (bufLen == sizeof(buf)) { Block(buf); bufLen = 0; }
        }
    }
    void Update(const std::string& s) { Update((const BYTE*)s.data(), s.size()); }
    std::string Final() {
        uint64_t bits = total * 8;
        BYTE pad = 0x80;
        Update(&pad, 1);
        BYTE zero = 0;
        while (bufLen != 56) Update(&zero, 1);
        BYTE lenb[8];
        for (int i = 0; i < 8; ++i) lenb[i] = (BYTE)(bits >> (8 * i));
        // Feed length without disturbing `total` bookkeeping further.
        for (int i = 0; i < 8; ++i) {
            buf[bufLen++] = lenb[i];
            if (bufLen == sizeof(buf)) { Block(buf); bufLen = 0; }
        }
        std::string out;
        uint32_t v[4] = { a, b, c, d };
        for (int i = 0; i < 4; ++i)
            for (int k = 0; k < 4; ++k) out.push_back((char)(v[i] >> (8 * k)));
        return out;
    }
};
static std::string Fmt477Md5Of(const std::string& s) {
    Fmt477Md5 m; m.Update(s); return m.Final();
}

// ------------------------------------------------------------------ RC4
static std::string Fmt477Rc4(const std::string& key, const std::string& data) {
    BYTE s[256];
    for (int i = 0; i < 256; ++i) s[i] = (BYTE)i;
    int j = 0;
    for (int i = 0; i < 256; ++i) {
        j = (j + s[i] + (BYTE)key[i % key.size()]) & 0xFF;
        BYTE t = s[i]; s[i] = s[j]; s[j] = t;
    }
    std::string out = data;
    int a = 0, b = 0;
    for (size_t i = 0; i < out.size(); ++i) {
        a = (a + 1) & 0xFF;
        b = (b + s[a]) & 0xFF;
        BYTE t = s[a]; s[a] = s[b]; s[b] = t;
        out[i] = (char)((BYTE)out[i] ^ s[(s[a] + s[b]) & 0xFF]);
    }
    return out;
}

// ------------------------------------------------------------------ AES-128
// S-boxes are generated from the GF(2^8) definition, so no large tables.
struct Fmt477Aes128 {
    // Shared immutable S-box tables; round keys are per-instance so parallel
    // greps cannot race on them.
    static BYTE GfMul(BYTE a, BYTE b) {
        BYTE r = 0;
        while (b) {
            if (b & 1) r ^= a;
            a = (BYTE)((a << 1) ^ ((a & 0x80) ? 0x1B : 0));
            b >>= 1;
        }
        return r;
    }
    struct Tables {
        BYTE sbox[256], invSbox[256];
        Tables() {
            for (int i = 0; i < 256; ++i) {
                BYTE inv = 0;
                if (i) {
                    for (int j = 1; j < 256; ++j)
                        if (GfMul((BYTE)i, (BYTE)j) == 1) { inv = (BYTE)j; break; }
                }
                BYTE v = inv;
                v ^= (BYTE)((inv << 1) | (inv >> 7));
                v ^= (BYTE)((inv << 2) | (inv >> 6));
                v ^= (BYTE)((inv << 3) | (inv >> 5));
                v ^= (BYTE)((inv << 4) | (inv >> 4));
                v ^= 0x63;
                sbox[i] = v;
                invSbox[v] = (BYTE)i;
            }
        }
    };
    static const Tables& T() { static const Tables t; return t; }
    const BYTE* sbox = T().sbox;
    const BYTE* invSbox = T().invSbox;
    BYTE rk[11][16];
    void SetKey(const BYTE* key) {   // 16 bytes
        memcpy(rk[0], key, 16);
        static const BYTE kRcon[10] = { 1,2,4,8,16,32,64,128,27,54 };
        for (int round = 1; round < 11; ++round) {
            BYTE t[4] = { rk[round - 1][13], rk[round - 1][14],
                          rk[round - 1][15], rk[round - 1][12] };
            for (int i = 0; i < 4; ++i) t[i] = sbox[t[i]];
            t[0] ^= kRcon[round - 1];
            for (int i = 0; i < 4; ++i) rk[round][i] = rk[round - 1][i] ^ t[i];
            for (int i = 4; i < 16; ++i)
                rk[round][i] = rk[round - 1][i] ^ rk[round][i - 4];
        }
    }
    // State is column-major: st[col*4+row], matching FIPS-197 input order.
    void EncryptBlock(const BYTE* in, BYTE* out) const {
        BYTE st[16];
        for (int i = 0; i < 16; ++i) st[i] = in[i] ^ rk[0][i];
        for (int round = 1; round < 11; ++round) {
            for (int i = 0; i < 16; ++i) st[i] = sbox[st[i]];
            BYTE t[16];
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c)
                    t[c * 4 + r] = st[((c + r) & 3) * 4 + r];   // ShiftRows
            memcpy(st, t, 16);
            if (round < 10) {   // MixColumns
                for (int c = 0; c < 4; ++c) {
                    BYTE* x = st + c * 4;
                    BYTE a0 = x[0], a1 = x[1], a2 = x[2], a3 = x[3];
                    x[0] = GfMul(a0, 2) ^ GfMul(a1, 3) ^ a2 ^ a3;
                    x[1] = a0 ^ GfMul(a1, 2) ^ GfMul(a2, 3) ^ a3;
                    x[2] = a0 ^ a1 ^ GfMul(a2, 2) ^ GfMul(a3, 3);
                    x[3] = GfMul(a0, 3) ^ a1 ^ a2 ^ GfMul(a3, 2);
                }
            }
            for (int i = 0; i < 16; ++i) st[i] ^= rk[round][i];
        }
        memcpy(out, st, 16);
    }
    void DecryptBlock(const BYTE* in, BYTE* out) const {
        BYTE st[16];
        for (int i = 0; i < 16; ++i) st[i] = in[i] ^ rk[10][i];
        for (int round = 9; round >= 0; --round) {
            BYTE t[16];
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c)
                    t[c * 4 + r] = st[((c - r) & 3) * 4 + r];   // InvShiftRows
            for (int i = 0; i < 16; ++i) st[i] = invSbox[t[i]];
            for (int i = 0; i < 16; ++i) st[i] ^= rk[round][i];
            if (round > 0) {   // InvMixColumns
                for (int c = 0; c < 4; ++c) {
                    BYTE* x = st + c * 4;
                    BYTE a0 = x[0], a1 = x[1], a2 = x[2], a3 = x[3];
                    x[0] = GfMul(a0, 14) ^ GfMul(a1, 11) ^ GfMul(a2, 13) ^ GfMul(a3, 9);
                    x[1] = GfMul(a0, 9) ^ GfMul(a1, 14) ^ GfMul(a2, 11) ^ GfMul(a3, 13);
                    x[2] = GfMul(a0, 13) ^ GfMul(a1, 9) ^ GfMul(a2, 14) ^ GfMul(a3, 11);
                    x[3] = GfMul(a0, 11) ^ GfMul(a1, 13) ^ GfMul(a2, 9) ^ GfMul(a3, 14);
                }
            }
        }
        memcpy(out, st, 16);
    }
};
// AES-128-CBC decrypt with PKCS#7 unpad; data = IV(16) + ciphertext.
static bool Fmt477Aes128CbcDecrypt(const std::string& key, const std::string& data,
                                   std::string& out) {
    if (key.size() < 16 || data.size() < 32 || ((data.size() - 16) & 15)) return false;
    Fmt477Aes128 aes;
    aes.SetKey((const BYTE*)key.data());
    // Build into a local: callers may decrypt in place (out aliases data).
    std::string result;
    const BYTE* prev = (const BYTE*)data.data();
    for (size_t at = 16; at < data.size(); at += 16) {
        BYTE blk[16];
        aes.DecryptBlock((const BYTE*)data.data() + at, blk);
        for (int i = 0; i < 16; ++i) result.push_back((char)(blk[i] ^ prev[i]));
        prev = (const BYTE*)data.data() + at;
    }
    BYTE pad = (BYTE)result.back();
    if (pad < 1 || pad > 16 || pad > result.size()) return false;
    for (size_t i = result.size() - pad; i < result.size(); ++i)
        if ((BYTE)result[i] != pad) return false;
    result.resize(result.size() - pad);
    out = std::move(result);
    return true;
}
static std::string Fmt477Aes128CbcEncrypt(const std::string& key, const std::string& iv,
                                          const std::string& plain) {
    Fmt477Aes128 aes;
    aes.SetKey((const BYTE*)key.data());
    std::string data = plain;
    BYTE pad = (BYTE)(16 - (data.size() & 15));
    data.append(pad, (char)pad);
    std::string out = iv.substr(0, 16);
    const BYTE* prev = (const BYTE*)out.data();
    for (size_t at = 0; at < data.size(); at += 16) {
        BYTE blk[16], enc[16];
        for (int i = 0; i < 16; ++i) blk[i] = (BYTE)data[at + i] ^ prev[i];
        aes.EncryptBlock(blk, enc);
        out.append((const char*)enc, 16);
        prev = (const BYTE*)out.data() + out.size() - 16;
    }
    return out;
}

// ------------------------------------------------------------------ PDF 4.77
// Status codes for UltraGrepPdf477Ex.
enum Pdf477Status {
    kPdf477Searched = 0,        // parsed (encrypted or not) and searched
    kPdf477WrongPassword = 1,   // Standard handler, password did not authenticate
    kPdf477Unsupported = 2,     // AES-256 R5/R6, non-Standard handler, ...
    kPdf477ParseFailed = 3,     // not a PDF / too large / unreadable: use old path
};

struct Pdf477Object {
    int num = 0;
    int gen = 0;
    std::string dict;        // text before "stream" (or whole embedded object)
    std::string stream;      // raw (still encrypted/filtered) stream bytes
    bool hasStream = false;
    bool fromObjStm = false;
    int lengthRef = -1;   // /Length N G R: resolve after the scan
};

static bool Pdf477IsWs(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\0';
}
static bool Pdf477IsDelim(char c) {
    return Pdf477IsWs(c) || c == '(' || c == ')' || c == '<' || c == '>' ||
           c == '[' || c == ']' || c == '{' || c == '}' || c == '/' || c == '%';
}
// Find "/Key" as a name token (not a prefix of a longer name) at/after `from`.
static size_t Pdf477FindName(const std::string& s, const char* key, size_t from = 0) {
    size_t klen = strlen(key);
    size_t at = from;
    while ((at = s.find(key, at)) != std::string::npos) {
        size_t after = at + klen;
        if (after >= s.size() || Pdf477IsDelim(s[after])) return at;
        at = after;
    }
    return std::string::npos;
}
// Parse an integer value after "/Key" (skipping whitespace). False if absent.
static bool Pdf477DictInt(const std::string& dict, const char* key, long long& out) {
    size_t at = Pdf477FindName(dict, key);
    if (at == std::string::npos) return false;
    const char* p = dict.c_str() + at + strlen(key);
    while (*p && Pdf477IsWs(*p)) ++p;
    if (!isdigit((BYTE)*p) && *p != '-' && *p != '+') return false;
    out = strtoll(p, nullptr, 10);
    return true;
}
// Parse "/Key /Name" -> "Name".
static bool Pdf477DictName(const std::string& dict, const char* key, std::string& out) {
    size_t at = Pdf477FindName(dict, key);
    if (at == std::string::npos) return false;
    size_t i = at + strlen(key);
    while (i < dict.size() && Pdf477IsWs(dict[i])) ++i;
    if (i >= dict.size() || dict[i] != '/') return false;
    size_t j = i + 1;
    while (j < dict.size() && !Pdf477IsDelim(dict[j])) ++j;
    out = dict.substr(i + 1, j - i - 1);
    return !out.empty();
}
// Parse "/Key N G R" -> N.
static bool Pdf477DictRef(const std::string& dict, const char* key, int& outObj) {
    size_t at = Pdf477FindName(dict, key);
    if (at == std::string::npos) return false;
    const char* p = dict.c_str() + at + strlen(key);
    char* end = nullptr;
    long n = strtol(p, &end, 10);
    if (end == p) return false;
    p = end;
    long g = strtol(p, &end, 10);
    if (end == p) return false;
    p = end;
    while (*p && Pdf477IsWs(*p)) ++p;
    if (*p != 'R') return false;
    (void)g;
    outObj = (int)n;
    return true;
}
// Extract a balanced << ... >> dictionary starting at s[at]=='<'.
static bool Pdf477ExtractDict(const std::string& s, size_t at, std::string& out,
                              size_t* afterOut = nullptr) {
    if (at + 1 >= s.size() || s[at] != '<' || s[at + 1] != '<') return false;
    int depth = 0;
    size_t i = at;
    while (i < s.size()) {
        if (s[i] == '(') {   // literal string: skip (may contain >>)
            size_t j = i;
            PdfLiteralString(s, j);
            i = j;
            continue;
        }
        if (i + 1 < s.size() && s[i] == '<' && s[i + 1] == '<') { ++depth; i += 2; continue; }
        if (i + 1 < s.size() && s[i] == '>' && s[i + 1] == '>') {
            --depth; i += 2;
            if (depth == 0) {
                out = s.substr(at, i - at);
                if (afterOut) *afterOut = i;
                return true;
            }
            continue;
        }
        ++i;
    }
    return false;
}
// First << >> dict at/after `from`.
static bool Pdf477FirstDict(const std::string& s, size_t from, std::string& out) {
    size_t at = s.find("<<", from);
    if (at == std::string::npos) return false;
    return Pdf477ExtractDict(s, at, out);
}
// Parse a PDF string (literal or hex) at s[i]; advances i past it.
static bool Pdf477ParseStringAt(const std::string& s, size_t& i, std::string& out) {
    while (i < s.size() && Pdf477IsWs(s[i])) ++i;
    if (i >= s.size()) return false;
    if (s[i] == '(') { out = PdfLiteralString(s, i); return true; }
    if (s[i] == '<' && i + 1 < s.size() && s[i + 1] != '<') {
        size_t gt = s.find('>', i);
        if (gt == std::string::npos) return false;
        PdfHexToBytes(s.substr(i + 1, gt - i - 1), out);
        i = gt + 1;
        return true;
    }
    return false;
}
// Parse "/Key (string)" or "/Key <hex>".
static bool Pdf477DictString(const std::string& dict, const char* key, std::string& out) {
    size_t at = Pdf477FindName(dict, key);
    if (at == std::string::npos) return false;
    size_t i = at + strlen(key);
    return Pdf477ParseStringAt(dict, i, out);
}

// ---- stream filters (after decryption) ----
static bool Pdf477ApplyPredictor(const std::string& in, long long predictor,
                                 long long columns, std::string& out) {
    if (predictor <= 1) { out = in; return true; }
    size_t cols = columns > 0 ? (size_t)columns : 1;
    if (predictor == 2) {   // TIFF, 8 bpc, 1 component (xref/ObjStm norm)
        if (in.size() % cols) return false;
        out = in;
        for (size_t r = 0; r < out.size(); r += cols)
            for (size_t c = 1; c < cols; ++c)
                out[r + c] = (char)((BYTE)out[r + c] + (BYTE)out[r + c - 1]);
        return true;
    }
    if (predictor >= 10) {  // PNG: each row prefixed with a filter byte
        size_t rowLen = cols + 1;
        if (in.size() % rowLen) return false;
        out.clear();
        out.reserve(in.size());
        std::string prev(cols, '\0');
        for (size_t r = 0; r < in.size(); r += rowLen) {
            BYTE filter = (BYTE)in[r];
            std::string row = in.substr(r + 1, cols);
            for (size_t c = 0; c < cols; ++c) {
                BYTE a = c ? (BYTE)row[c - 1] : 0;
                BYTE b = (BYTE)prev[c];
                BYTE cc = c ? (BYTE)prev[c - 1] : 0;
                BYTE v = (BYTE)row[c];
                switch (filter) {
                case 0: break;
                case 1: v = (BYTE)(v + a); break;
                case 2: v = (BYTE)(v + b); break;
                case 3: v = (BYTE)(v + (a + b) / 2); break;
                case 4: {
                    int p = a + b - cc;
                    int pa = abs(p - a), pb = abs(p - b), pc = abs(p - cc);
                    BYTE pr = (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : cc);
                    v = (BYTE)(v + pr);
                    break;
                }
                default: return false;
                }
                row[c] = (char)v;
            }
            out += row;
            prev = row;
        }
        return true;
    }
    return false;
}
static bool Pdf481IsImageFilter(const std::string& filter);   // 4.81.0 feat_v481_pdfimg.h
static bool Pdf481ImageFilterToContent(const std::string& filter,
                                       const std::string& dict,
                                       const std::string& data, size_t cap,
                                       std::string& content, std::string& reason,
                                       const std::string& jbig2Globals = "");
static thread_local std::string g_pdf482Jbig2Globals;   // 4.82.0
static bool Pdf477DecodeStreamData(const std::string& dict, const std::string& raw,
                                   std::string& out, size_t cap) {
    // Filter list: /Filter /Name or /Filter [/A /B]; DecodeParms likewise
    // (only the first parms dict is honoured, which covers Flate+predictor).
    std::vector<std::string> filters;
    size_t fat = Pdf477FindName(dict, "/Filter");
    if (fat != std::string::npos) {
        size_t i = fat + 7;
        while (i < dict.size() && Pdf477IsWs(dict[i])) ++i;
        if (i < dict.size() && dict[i] == '[') {
            size_t close = dict.find(']', i);
            if (close == std::string::npos) close = dict.size();
            size_t j = i;
            while (j < close) {
                if (dict[j] == '/') {
                    size_t k = j + 1;
                    while (k < close && !Pdf477IsDelim(dict[k])) ++k;
                    filters.push_back(dict.substr(j + 1, k - j - 1));
                    j = k;
                } else ++j;
            }
        } else if (i < dict.size() && dict[i] == '/') {
            size_t k = i + 1;
            while (k < dict.size() && !Pdf477IsDelim(dict[k])) ++k;
            filters.push_back(dict.substr(i + 1, k - i - 1));
        }
    }
    long long predictor = 1, columns = 1, earlyChange = 1;
    size_t dpat = Pdf477FindName(dict, "/DecodeParms");
    if (dpat == std::string::npos) dpat = Pdf477FindName(dict, "/DP");
    if (dpat != std::string::npos) {
        std::string parms;
        if (Pdf477FirstDict(dict, dpat, parms)) {
            Pdf477DictInt(parms, "/Predictor", predictor);
            Pdf477DictInt(parms, "/Columns", columns);
            Pdf477DictInt(parms, "/EarlyChange", earlyChange);
        }
    }
    std::string cur = raw;
    for (size_t fi = 0; fi < filters.size(); ++fi) {
        const std::string& f = filters[fi];
        std::string next;
        if (f == "FlateDecode" || f == "Fl") {
            if (!InflateZlib((const BYTE*)cur.data(), cur.size(), next, cap) &&
                !InflateRaw((const BYTE*)cur.data(), cur.size(), next, cap))
                return false;
            if (!Pdf477ApplyPredictor(next, predictor, columns, cur)) return false;
            predictor = 1;
        } else if (f == "ASCIIHexDecode" || f == "AHx") {
            std::string hex;
            for (char c : cur) { if (c == '>') break; hex.push_back(c); }
            PdfHexToBytes(hex, cur);
        } else if (f == "ASCII85Decode" || f == "A85") {
            size_t i = 0;
            if (cur.size() >= 2 && cur[0] == '<' && cur[1] == '~') i = 2;
            uint32_t val = 0;
            int count = 0;
            next.clear();
            for (; i < cur.size(); ++i) {
                char c = cur[i];
                if (c == '~') break;
                if (Pdf477IsWs(c)) continue;
                if (c == 'z' && count == 0) { next.append(4, '\0'); continue; }
                if (c < '!' || c > 'u') return false;
                val = val * 85 + (uint32_t)(c - '!');
                if (++count == 5) {
                    for (int k = 3; k >= 0; --k)
                        next.push_back((char)(val >> (8 * k)));
                    val = 0; count = 0;
                }
                if (next.size() > cap) return false;
            }
            if (count > 1) {
                for (int k = count; k < 5; ++k) val = val * 85 + 84;
                for (int k = 3; k >= 5 - count; --k)
                    next.push_back((char)(val >> (8 * k)));
            }
            cur = next;
        } else if (f == "RunLengthDecode" || f == "RL") {
            next.clear();
            size_t i = 0;
            while (i < cur.size()) {
                BYTE n = (BYTE)cur[i++];
                if (n == 128) break;
                if (n < 128) {
                    size_t take = Fmt477Min((size_t)n + 1, cur.size() - i);
                    next.append(cur, i, take);
                    i += take;
                } else {
                    if (i >= cur.size()) return false;
                    next.append(257 - n, cur[i++]);
                }
                if (next.size() > cap) return false;
            }
            cur = next;
        } else if (f == "LZWDecode" || f == "LZW") {
            if (!Fmt478LzwDecode((const uint8_t*)cur.data(), cur.size(),
                                 earlyChange != 0, next, cap))
                return false;
            if (!Pdf477ApplyPredictor(next, predictor, columns, cur))
                return false;
            predictor = 1;
        } else if (f == "Crypt" || f == "Identity") {
            // Decryption already happened before filter decoding (see
            // Pdf477DecodedStream); a Crypt filter here is the identity
            // crypt filter or already satisfied. Pass through.
        } else if (Pdf481IsImageFilter(f)) {   // 4.81.0 CCITT/DCT (+JPX probe, JBIG2 detect)
            if (fi + 1 != filters.size()) return false;   // image filter must be last
            std::string reason;
            if (!Pdf481ImageFilterToContent(f, dict, cur, cap, next, reason,
                                            g_pdf482Jbig2Globals))
                return false;   // corrupt/unsupported: skip just this object
            cur = next;
        } else {
            return false;
        }
        if (cur.size() > cap) return false;
    }
    out = cur;
    return true;
}

// ---- Standard security handler (V1/V2/V4 R2-R4, V5 R5/R6 AES-256) ----
struct Pdf477Crypt {
    bool present = false;
    bool unsupported = false;
    int v = 0, r = 0;
    int keyLen = 5;                 // bytes
    long long p = 0;
    std::string o, u, id0;
    std::string oe, ue, perms;      // V5 R5/R6 entries
    bool encryptMetadata = true;
    std::string stmFilter, strFilter;   // V4 crypt filter names ("" = StdCF)
    std::string stmCfm, strCfm;         // None/V1/V2/AESV2/AESV3
    std::string fileKey;            // set once authenticated
    bool authenticated = false;
};
static const char* Pdf477Padding() {
    static const char kPad[32] = {
        '\x28','\xBF','\x4E','\x5E','\x4E','\x75','\x8A','\x41',
        '\x64','\x00','\x4E','\x56','\xFF','\xFA','\x01','\x08',
        '\x2E','\x2E','\x00','\xB6','\xD0','\x68','\x3E','\x80',
        '\x2F','\x0C','\xA9','\xFE','\x64','\x53','\x69','\x7A' };
    return kPad;
}
static std::string Pdf477PadPassword(const std::string& pwd) {
    std::string out = pwd.substr(0, 32);
    out.append(Pdf477Padding(), 32 - out.size());
    return out;
}
// Algorithm 3.2: encryption key from a (user) password.
static std::string Pdf477ComputeKey(const Pdf477Crypt& c, const std::string& pwd) {
    Fmt477Md5 m;
    m.Update(Pdf477PadPassword(pwd));
    m.Update(c.o);
    BYTE pb[4];
    uint32_t pv = (uint32_t)(int32_t)c.p;
    for (int i = 0; i < 4; ++i) pb[i] = (BYTE)(pv >> (8 * i));
    m.Update(pb, 4);
    m.Update(c.id0);
    if (c.r >= 4 && !c.encryptMetadata) {
        const BYTE ff[4] = { 0xFF, 0xFF, 0xFF, 0xFF };
        m.Update(ff, 4);
    }
    std::string digest = m.Final();
    if (c.r >= 3) {
        for (int i = 0; i < 50; ++i)
            digest = Fmt477Md5Of(digest.substr(0, (size_t)c.keyLen));
    }
    return digest.substr(0, (size_t)c.keyLen);
}
static bool Pdf477AuthUser(const Pdf477Crypt& c, const std::string& pwd,
                           std::string& keyOut) {
    std::string key = Pdf477ComputeKey(c, pwd);
    if (c.r == 2) {
        std::string expect = Fmt477Rc4(key, std::string(Pdf477Padding(), 32));
        if (expect != c.u.substr(0, 32)) return false;
    } else {
        Fmt477Md5 m;
        m.Update((const BYTE*)Pdf477Padding(), 32);
        m.Update(c.id0);
        std::string val = Fmt477Rc4(key, m.Final());
        for (int i = 1; i <= 19; ++i) {
            std::string k = key;
            for (char& ch : k) ch = (char)((BYTE)ch ^ (BYTE)i);
            val = Fmt477Rc4(k, val);
        }
        if (val != c.u.substr(0, 16)) return false;
    }
    keyOut = key;
    return true;
}
// Algorithm 3.7: try the password as the owner password.
static bool Pdf477AuthOwner(const Pdf477Crypt& c, const std::string& pwd,
                            std::string& keyOut) {
    std::string digest = Fmt477Md5Of(Pdf477PadPassword(pwd));
    if (c.r >= 3) {
        for (int i = 0; i < 50; ++i) digest = Fmt477Md5Of(digest);
    }
    std::string ownerKey = digest.substr(0, (size_t)c.keyLen);
    std::string userPad;
    if (c.r == 2) {
        userPad = Fmt477Rc4(ownerKey, c.o.substr(0, 32));
    } else {
        userPad = c.o.substr(0, 32);
        for (int i = 19; i >= 0; --i) {
            std::string k = ownerKey;
            for (char& ch : k) ch = (char)((BYTE)ch ^ (BYTE)i);
            userPad = Fmt477Rc4(k, userPad);
        }
    }
    // userPad is the padded user password; authenticate with it directly
    // (padding an already-padded 32-byte value is a no-op in ComputeKey
    // only if we pass all 32 bytes, which PadPassword preserves).
    return Pdf477AuthUser(c, userPad, keyOut);
}
// V5 R5/R6 authentication (ISO 32000-2 Algorithms 11/12): validate the
// password against /U (user) or /O (owner, with /U as user data), unwrap
// the file key from /UE or /OE (AES-256-CBC, zero IV, no padding), then
// validate /Perms (AES-256-ECB: P little-endian, 0xFF x4, 'T'/'F' for
// EncryptMetadata, "adb", 4 ignored bytes).
static bool Pdf477AuthAes256(const Pdf477Crypt& c, const std::string& rawPwd,
                             std::string& keyOut) {
    std::string pwd = Fmt478PdfPasswordPrep(rawPwd);
    std::string zeroIv(16, '\0');
    auto tryEntry = [&](const std::string& entry, const std::string& wrapped,
                        const std::string& udata) -> bool {
        if (entry.size() < 48 || wrapped.size() < 32) return false;
        std::string hash = Fmt478PdfHashR5R6(pwd, entry.substr(32, 8),
                                             udata, c.r);
        if (hash != entry.substr(0, 32)) return false;
        std::string keyHash = Fmt478PdfHashR5R6(pwd, entry.substr(40, 8),
                                                udata, c.r);
        return Fmt478AesCbcDecrypt(keyHash, zeroIv, wrapped.substr(0, 32),
                                   false, keyOut);
    };
    if (!tryEntry(c.u, c.ue, "") &&
        !tryEntry(c.o, c.oe, c.u.substr(0, 48)))
        return false;
    if (c.perms.size() >= 16) {
        std::string plain;
        if (!Fmt478AesCbcDecrypt(keyOut, zeroIv, c.perms.substr(0, 16),
                                 false, plain))
            return false;
        uint32_t pval = (uint32_t)(int32_t)c.p;
        bool ok = plain.size() == 16 &&
                  (BYTE)plain[0] == (BYTE)pval &&
                  (BYTE)plain[1] == (BYTE)(pval >> 8) &&
                  (BYTE)plain[2] == (BYTE)(pval >> 16) &&
                  (BYTE)plain[3] == (BYTE)(pval >> 24) &&
                  (BYTE)plain[4] == 0xFF && (BYTE)plain[5] == 0xFF &&
                  (BYTE)plain[6] == 0xFF && (BYTE)plain[7] == 0xFF &&
                  plain[8] == (c.encryptMetadata ? 'T' : 'F') &&
                  plain[9] == 'a' && plain[10] == 'd' && plain[11] == 'b';
        if (!ok) return false;
    }
    return keyOut.size() == 32;
}
static std::string Pdf477ObjectKey(const Pdf477Crypt& c, int objNum, int gen,
                                   bool aes) {
    Fmt477Md5 m;
    m.Update(c.fileKey);
    BYTE b[5] = { (BYTE)objNum, (BYTE)(objNum >> 8), (BYTE)(objNum >> 16),
                  (BYTE)gen, (BYTE)(gen >> 8) };
    m.Update(b, 5);
    if (aes) m.Update(std::string("sAlT"));
    std::string digest = m.Final();
    size_t n = Fmt477Min((size_t)c.keyLen + 5, (size_t)16);
    return digest.substr(0, n);
}
// Decrypt one string/stream payload for an object. `isStream` picks the
// V4 crypt filter; Identity/None passes through.
static bool Pdf477DecryptObjectData(const Pdf477Crypt& c, int objNum, int gen,
                                    bool isStream, const std::string& in,
                                    std::string& out) {
    if (!c.present) { out = in; return true; }
    std::string cfm = isStream ? c.stmCfm : c.strCfm;
    if (cfm.empty() && c.v >= 5) cfm = "AESV3";
    if (c.v >= 4) {
        if (cfm == "None" || cfm == "Identity") { out = in; return true; }
        if (cfm == "AESV2") {
            return Fmt477Aes128CbcDecrypt(
                Pdf477ObjectKey(c, objNum, gen, true), in, out);
        }
        if (cfm == "AESV3") {
            // AES-256-CBC with the file key directly; first 16 bytes of
            // the string/stream are the IV, PKCS#7 padding at the end.
            if (in.size() < 32 || (in.size() & 15)) return false;
            return Fmt478AesCbcDecrypt(c.fileKey, in.substr(0, 16),
                                       (const uint8_t*)in.data() + 16,
                                       in.size() - 16, true, out);
        }
        // "V1"/"V2"/"" fall through to RC4 below.
    }
    out = Fmt477Rc4(Pdf477ObjectKey(c, objNum, gen, false), in);
    return true;
}

// Parse "N G obj" at a position where data[pos] is a digit; returns header
// length or 0. The caller scans for candidate starts.
static size_t Pdf477ObjHeaderAt(const std::string& data, size_t pos,
                               int& objNum, int& gen) {
    const char* p = data.c_str() + pos;
    char* end = nullptr;
    long n = strtol(p, &end, 10);
    if (end == p || n < 0 || n > 100000000) return 0;
    const char* q = end;
    if (!Pdf477IsWs(*q)) return 0;
    long g = strtol(q, &end, 10);
    if (end == q || g < 0 || g > 65535) return 0;
    q = end;
    while (*q && Pdf477IsWs(*q)) ++q;
    if (strncmp(q, "obj", 3) != 0) return 0;
    if (q[3] && !Pdf477IsDelim(q[3])) return 0;
    objNum = (int)n;
    gen = (int)g;
    return (size_t)(q + 3 - p);
}

struct Pdf477Doc {
    std::unordered_map<int, Pdf477Object> objects;
    std::string trailerDict;    // classic trailer or xref-stream dict
    Pdf477Crypt crypt;
    // xref-stream entries: objNum -> (type, field2, field3)
    std::unordered_map<int, std::tuple<int, long long, long long>> xrefEntries;
};

// Scan all physical indirect objects. Stream extents use /Length when it is
// a direct integer (so binary stream data containing "endstream"/"obj" does
// not confuse the scan); otherwise search for endstream.
static void Pdf477ScanObjects(const std::string& data, Pdf477Doc& doc) {
    size_t pos = 0;
    while (pos < data.size()) {
        // Find next candidate "N G obj" at a line-ish boundary.
        size_t found = std::string::npos;
        int objNum = 0, gen = 0;
        size_t headerLen = 0;
        for (size_t i = pos; i < data.size(); ++i) {
            if (!isdigit((BYTE)data[i])) continue;
            if (i > 0 && !Pdf477IsWs(data[i - 1]) && data[i - 1] != '>' &&
                data[i - 1] != ']')
                continue;
            size_t hl = Pdf477ObjHeaderAt(data, i, objNum, gen);
            if (hl) { found = i; headerLen = hl; break; }
        }
        if (found == std::string::npos) break;
        size_t bodyStart = found + headerLen;
        // Locate stream/endobj. The dict (if any) precedes "stream".
        size_t streamAt = data.find("stream", bodyStart);
        size_t endobjAt = data.find("endobj", bodyStart);
        Pdf477Object obj;
        obj.num = objNum;
        obj.gen = gen;
        size_t nextPos;
        bool looksStream = false;
        if (streamAt != std::string::npos &&
            (endobjAt == std::string::npos || streamAt < endobjAt)) {
            // "stream" must be a keyword: preceded by ws/dict end and
            // followed by EOL, and not the tail of "endstream".
            bool kw = !(streamAt >= 3 && data.compare(streamAt - 3, 3, "end") == 0);
            size_t after = streamAt + 6;
            if (kw && after < data.size() &&
                (data[after] == '\r' || data[after] == '\n'))
                looksStream = true;
        }
        if (looksStream) {
            obj.dict = data.substr(bodyStart, streamAt - bodyStart);
            size_t dataStart = streamAt + 6;
            if (dataStart < data.size() && data[dataStart] == '\r') ++dataStart;
            if (dataStart < data.size() && data[dataStart] == '\n') ++dataStart;
            long long length = -1;
            bool haveLen = Pdf477DictInt(obj.dict, "/Length", length) &&
                           length >= 0 && dataStart + (size_t)length <= data.size();
            if (haveLen) {
                // "/Length N G R" is an indirect reference, not a length:
                // the first integer is the length object's number.
                size_t lat = Pdf477FindName(obj.dict, "/Length");
                const char* p = obj.dict.c_str() + lat + 7;
                char* end = nullptr;
                strtoll(p, &end, 10);
                p = end;
                long gen2 = strtol(p, &end, 10);
                if (end != p) {
                    p = end;
                    while (*p && Pdf477IsWs(*p)) ++p;
                    if (*p == 'R') {
                        obj.lengthRef = (int)length;
                        haveLen = false;
                        (void)gen2;
                    }
                }
            }
            size_t dataEnd;
            if (haveLen) {
                dataEnd = dataStart + (size_t)length;
            } else {
                size_t e = data.find("endstream", dataStart);
                if (e == std::string::npos) break;
                dataEnd = e;
                while (dataEnd > dataStart &&
                       (data[dataEnd - 1] == '\n' || data[dataEnd - 1] == '\r'))
                    --dataEnd;
            }
            obj.stream = data.substr(dataStart, dataEnd - dataStart);
            obj.hasStream = true;
            size_t e = data.find("endobj", dataEnd);
            nextPos = (e == std::string::npos) ? data.size() : e + 6;
        } else {
            if (endobjAt == std::string::npos) break;
            obj.dict = data.substr(bodyStart, endobjAt - bodyStart);
            nextPos = endobjAt + 6;
        }
        // Later revisions win (incremental updates append newer objects).
        doc.objects[objNum] = std::move(obj);
        pos = nextPos;
    }
    // Resolve indirect /Length references now that all objects are known:
    // the endstream search may have over-read into following bytes.
    for (auto& kv : doc.objects) {
        Pdf477Object& obj = kv.second;
        if (obj.lengthRef < 0 || !obj.hasStream) continue;
        auto it = doc.objects.find(obj.lengthRef);
        if (it == doc.objects.end()) continue;
        long long len = strtoll(it->second.dict.c_str(), nullptr, 10);
        if (len >= 0 && (size_t)len < obj.stream.size())
            obj.stream.resize((size_t)len);
    }
}

// Parse xref streams (their dict doubles as trailer) and classic trailers.
static void Pdf477ParseTrailers(const std::string& data, Pdf477Doc& doc) {
    // Classic trailers: last one wins, but keep /Encrypt//ID from any.
    size_t pos = 0;
    while ((pos = data.find("trailer", pos)) != std::string::npos) {
        std::string dict;
        if (Pdf477FirstDict(data, pos + 7, dict)) {
            if (doc.trailerDict.empty() ||
                Pdf477FindName(dict, "/Encrypt") != std::string::npos ||
                Pdf477FindName(doc.trailerDict, "/Encrypt") == std::string::npos)
                doc.trailerDict = dict;
        }
        pos += 7;
    }
    // Xref streams: objects whose dict has /Type /XRef. Their stream is
    // never encrypted. Parse /W + /Index entries.
    for (auto& kv : doc.objects) {
        Pdf477Object& obj = kv.second;
        if (!obj.hasStream) continue;
        std::string type;
        if (!Pdf477DictName(obj.dict, "/Type", type) || type != "XRef") continue;
        if (Pdf477FindName(obj.dict, "/Encrypt") != std::string::npos ||
            doc.trailerDict.empty())
            doc.trailerDict = obj.dict;
        // /W [a b c]
        long long w[3] = { 0, 0, 0 };
        size_t wat = Pdf477FindName(obj.dict, "/W");
        if (wat == std::string::npos) continue;
        {
            const char* p = obj.dict.c_str() + wat + 2;
            for (int i = 0; i < 3; ++i) {
                char* end = nullptr;
                // skip '[' and whitespace
                while (*p && !isdigit((BYTE)*p) && *p != '-') ++p;
                w[i] = strtoll(p, &end, 10);
                if (end == p) break;
                p = end;
            }
        }
        if (w[0] < 0 || w[0] > 8 || w[1] < 0 || w[1] > 8 || w[2] < 0 || w[2] > 8)
            continue;
        // /Index [first count ...], default [0 /Size]
        std::vector<std::pair<long long, long long>> index;
        size_t iat = Pdf477FindName(obj.dict, "/Index");
        if (iat != std::string::npos) {
            size_t close = obj.dict.find(']', iat);
            const char* p = obj.dict.c_str() + iat + 6;
            const char* limit = close == std::string::npos
                                    ? obj.dict.c_str() + obj.dict.size()
                                    : obj.dict.c_str() + close;
            while (p < limit) {
                while (p < limit && !isdigit((BYTE)*p) && *p != '-') ++p;
                if (p >= limit) break;
                char* end = nullptr;
                long long first = strtoll(p, &end, 10);
                if (end == p) break;
                p = end;
                while (p < limit && !isdigit((BYTE)*p) && *p != '-') ++p;
                long long count = strtoll(p, &end, 10);
                if (end == p) break;
                p = end;
                index.push_back({ first, count });
            }
        }
        if (index.empty()) {
            long long size = 0;
            Pdf477DictInt(obj.dict, "/Size", size);
            index.push_back({ 0, size });
        }
        std::string decoded;
        if (!Pdf477DecodeStreamData(obj.dict, obj.stream, decoded,
                                    256 * 1024 * 1024))
            continue;
        size_t entryLen = (size_t)(w[0] + w[1] + w[2]);
        if (entryLen == 0) continue;
        size_t at = 0;
        for (auto& range : index) {
            for (long long i = 0; i < range.second; ++i) {
                if (at + entryLen > decoded.size()) break;
                const BYTE* e = (const BYTE*)decoded.data() + at;
                at += entryLen;
                long long f[3] = { 0, 0, 0 };
                size_t off = 0;
                for (int k = 0; k < 3; ++k) {
                    long long v = 0;
                    for (long long b = 0; b < w[k]; ++b)
                        v = (v << 8) | e[off++];
                    f[k] = v;
                }
                int type = w[0] == 0 ? 1 : (int)f[0];
                int num = (int)(range.first + i);
                doc.xrefEntries[num] = std::make_tuple(type, f[1], f[2]);
            }
        }
    }
}

// Resolve the encryption dictionary (direct in trailer or indirect object)
// and the document ID, then authenticate with the supplied password
// (user first, then owner; empty string is a real attempt).
static void Pdf477SetupCrypt(Pdf477Doc& doc, const std::string& password) {
    Pdf477Crypt& c = doc.crypt;
    std::string encDict;
    int encObj = -1;
    if (Pdf477DictRef(doc.trailerDict, "/Encrypt", encObj)) {
        auto it = doc.objects.find(encObj);
        if (it != doc.objects.end()) encDict = it->second.dict;
    } else {
        size_t at = Pdf477FindName(doc.trailerDict, "/Encrypt");
        if (at != std::string::npos)
            Pdf477FirstDict(doc.trailerDict, at, encDict);
    }
    if (encDict.empty()) return;   // not encrypted
    c.present = true;
    std::string filter;
    if (Pdf477DictName(encDict, "/Filter", filter) && filter != "Standard") {
        c.unsupported = true;
        return;
    }
    long long v = 0, r = 0, length = 40, p = 0;
    Pdf477DictInt(encDict, "/V", v);
    Pdf477DictInt(encDict, "/R", r);
    Pdf477DictInt(encDict, "/Length", length);
    Pdf477DictInt(encDict, "/P", p);
    c.v = (int)v;
    c.r = (int)r;
    c.p = p;
    c.keyLen = c.v >= 2 ? (int)(length / 8) : 5;
    if (c.keyLen < 5) c.keyLen = 5;
    if (c.keyLen > 16 && c.v < 5) c.keyLen = 16;
    if (c.v >= 5) c.keyLen = 32;
    Pdf477DictString(encDict, "/O", c.o);
    Pdf477DictString(encDict, "/U", c.u);
    Pdf477DictString(encDict, "/OE", c.oe);
    Pdf477DictString(encDict, "/UE", c.ue);
    Pdf477DictString(encDict, "/Perms", c.perms);
    if (Pdf477FindName(encDict, "/EncryptMetadata") != std::string::npos) {
        size_t at = Pdf477FindName(encDict, "/EncryptMetadata");
        c.encryptMetadata =
            encDict.compare(at, 30, "/EncryptMetadata false") != 0 &&
            encDict.find("false", at) > at + 20;
        // Simpler exact check:
        std::string tail = encDict.substr(at, 32);
        c.encryptMetadata = tail.find("false") == std::string::npos;
    }
    // Document ID: /ID [<first> <second>] in trailer/xref dict.
    {
        size_t at = Pdf477FindName(doc.trailerDict, "/ID");
        if (at != std::string::npos) {
            size_t i = at + 3;
            while (i < doc.trailerDict.size() && doc.trailerDict[i] != '<' &&
                   doc.trailerDict[i] != '(')
                ++i;
            if (i < doc.trailerDict.size() &&
                (i + 1 >= doc.trailerDict.size() || doc.trailerDict[i + 1] != '<'))
                Pdf477ParseStringAt(doc.trailerDict, i, c.id0);
        }
    }
    bool aes256 = c.v >= 5 || c.r >= 5;
    if (aes256) {
        // Only V5 R5/R6 AESV3 (or Identity) is supported; R7/AES-GCM and
        // other V>=6 schemes stay honestly not-supported.
        if (c.v != 5 || (c.r != 5 && c.r != 6) || c.o.size() < 48 ||
            c.u.size() < 48 || c.oe.size() < 32 || c.ue.size() < 32) {
            c.unsupported = true;
            return;
        }
    } else if (c.r < 2 || c.r > 4 || c.o.size() < 32 || c.u.size() < 32) {
        c.unsupported = true;
        return;
    }
    // V4/V5 crypt filters.
    if (c.v >= 4) {
        Pdf477DictName(encDict, "/StmF", c.stmFilter);
        Pdf477DictName(encDict, "/StrF", c.strFilter);
        auto cfmFor = [&](const std::string& name) -> std::string {
            if (name.empty() || name == "Identity") return "Identity";
            size_t cfAt = Pdf477FindName(encDict, "/CF");
            if (cfAt == std::string::npos) return "";
            std::string cfDict;
            if (!Pdf477FirstDict(encDict, cfAt, cfDict)) return "";
            size_t nameAt = Pdf477FindName(cfDict, ("/" + name).c_str());
            if (nameAt == std::string::npos) return "";
            std::string sub;
            if (!Pdf477FirstDict(cfDict, nameAt, sub)) return "";
            std::string cfm;
            Pdf477DictName(sub, "/CFM", cfm);
            return cfm;
        };
        c.stmCfm = cfmFor(c.stmFilter);
        c.strCfm = cfmFor(c.strFilter);
        auto cfmKnown = [&](const std::string& cfm) {
            return cfm.empty() || cfm == "None" || cfm == "Identity" ||
                   cfm == "V1" || cfm == "V2" ||
                   (aes256 ? cfm == "AESV3" : cfm == "AESV2");
        };
        if (!cfmKnown(c.stmCfm) || !cfmKnown(c.strCfm)) {
            c.unsupported = true;
            return;
        }
    }
    for (const std::string& candidate :
         Fmt478PasswordCandidates(true, password)) {
        std::string key;
        bool ok = aes256
            ? Pdf477AuthAes256(c, candidate, key)
            : (Pdf477AuthUser(c, candidate, key) ||
               Pdf477AuthOwner(c, candidate, key));
        if (ok) {
            c.fileKey = key;
            c.authenticated = true;
            break;
        }
    }
}

// Decrypt (if needed) + filter-decode one object's stream.
static bool Pdf477DecodedStream(const Pdf477Doc& doc, const Pdf477Object& obj,
                                std::string& out) {
    if (!obj.hasStream) return false;
    std::string type;
    bool isXRef = Pdf477DictName(obj.dict, "/Type", type) && type == "XRef";
    std::string raw = obj.stream;
    if (doc.crypt.present && !isXRef) {
        if (!Pdf477DecryptObjectData(doc.crypt, obj.num, obj.gen, true, raw, raw))
            return false;
    }
    // 4.82.0: resolve /JBIG2Globals N G R for JBIG2Decode images.
    g_pdf482Jbig2Globals.clear();
    size_t gat = Pdf477FindName(obj.dict, "/JBIG2Globals");
    if (gat != std::string::npos) {
        int gnum = atoi(obj.dict.c_str() + gat + 13);
        auto git = doc.objects.find(gnum);
        if (gnum > 0 && git != doc.objects.end() && git->second.hasStream) {
            std::string graw = git->second.stream;
            if (!doc.crypt.present ||
                Pdf477DecryptObjectData(doc.crypt, git->second.num,
                                        git->second.gen, true, graw, graw)) {
                std::string gdec;
                if (Pdf477DecodeStreamData(git->second.dict, graw, gdec,
                                           64 * 1024 * 1024))
                    g_pdf482Jbig2Globals = gdec;
            }
        }
    }
    bool ok = Pdf477DecodeStreamData(obj.dict, raw, out, 64 * 1024 * 1024);
    g_pdf482Jbig2Globals.clear();
    return ok;
}

// Expand object streams: embedded objects join doc.objects (they never have
// streams of their own). Strings inside were encrypted only as part of the
// ObjStm stream, which Pdf477DecodedStream already handled.
static void Pdf477ExpandObjStms(Pdf477Doc& doc) {
    std::vector<int> objStmNums;
    for (auto& kv : doc.objects) {
        std::string type;
        if (kv.second.hasStream &&
            Pdf477DictName(kv.second.dict, "/Type", type) && type == "ObjStm")
            objStmNums.push_back(kv.first);
    }
    // Also honour xref-stream type-2 entries pointing at an ObjStm we may
    // have missed by /Type (some writers omit it): the target object is
    // treated as an object stream if it has /N and /First.
    for (auto& kv : doc.xrefEntries) {
        if (std::get<0>(kv.second) != 2) continue;
        int host = (int)std::get<1>(kv.second);
        auto it = doc.objects.find(host);
        if (it == doc.objects.end() || !it->second.hasStream) continue;
        long long n = 0, first = 0;
        if (Pdf477DictInt(it->second.dict, "/N", n) &&
            Pdf477DictInt(it->second.dict, "/First", first) &&
            std::find(objStmNums.begin(), objStmNums.end(), host) == objStmNums.end())
            objStmNums.push_back(host);
    }
    for (int hostNum : objStmNums) {
        Pdf477Object host = doc.objects[hostNum];   // copy: map may grow
        long long n = 0, first = 0;
        if (!Pdf477DictInt(host.dict, "/N", n) ||
            !Pdf477DictInt(host.dict, "/First", first) || n < 0 || n > 1000000 ||
            first < 0)
            continue;
        std::string decoded;
        if (!Pdf477DecodedStream(doc, host, decoded)) continue;
        if ((size_t)first > decoded.size()) continue;
        // Header: N pairs of "objNum offset" in the first /First bytes.
        std::vector<std::pair<int, size_t>> entries;
        const char* p = decoded.c_str();
        const char* limit = decoded.c_str() + (size_t)first;
        for (long long i = 0; i < n && p < limit; ++i) {
            char* end = nullptr;
            long num = strtol(p, &end, 10);
            if (end == p) break;
            p = end;
            long off = strtol(p, &end, 10);
            if (end == p) break;
            p = end;
            entries.push_back({ (int)num, (size_t)first + (size_t)off });
        }
        for (size_t i = 0; i < entries.size(); ++i) {
            size_t begin = entries[i].second;
            size_t end = (i + 1 < entries.size()) ? entries[i + 1].second
                                                  : decoded.size();
            if (begin > decoded.size() || end > decoded.size() || end < begin)
                continue;
            int num = entries[i].first;
            if (doc.objects.count(num)) continue;   // physical copy wins
            Pdf477Object embedded;
            embedded.num = num;
            embedded.gen = 0;
            embedded.dict = decoded.substr(begin, end - begin);
            embedded.fromObjStm = true;
            doc.objects[num] = std::move(embedded);
        }
    }
}

// Decrypted string values from every object dict (metadata, annotations,
// form values...). Encrypt-dict and trailer strings are never encrypted and
// are excluded by only scanning object bodies; ObjStm-embedded strings were
// already decrypted with their host stream.
static std::wstring Pdf477StringText(const Pdf477Doc& doc, int encryptObjNum) {
    std::wstring out;
    for (auto& kv : doc.objects) {
        const Pdf477Object& obj = kv.second;
        if (obj.num == encryptObjNum) continue;
        std::string type;
        if (Pdf477DictName(obj.dict, "/Type", type) &&
            (type == "XRef" || type == "ObjStm"))
            continue;
        const std::string& s = obj.dict;
        size_t i = 0;
        while (i < s.size()) {
            if (i + 1 < s.size() && ((s[i] == '<' && s[i + 1] == '<') ||
                                     (s[i] == '>' && s[i + 1] == '>'))) {
                i += 2;
                continue;
            }
            if (s[i] == '(' || (s[i] == '<' && i + 1 < s.size() &&
                                s[i + 1] != '<')) {
                // Skip hex strings that are really dict/array punctuation:
                // a '<' immediately after '<<' was handled by the check.
                std::string raw;
                size_t at = i;
                if (!Pdf477ParseStringAt(s, at, raw)) { ++i; continue; }
                i = at;
                if (raw.empty() || raw.size() > 65536) continue;
                std::string plain = raw;
                if (doc.crypt.present && !obj.fromObjStm) {
                    if (!Pdf477DecryptObjectData(doc.crypt, obj.num, obj.gen,
                                                 false, raw, plain))
                        continue;
                }
                // PDF text strings: UTF-16BE with BOM, else PDFDocEncoding
                // (close enough to Latin-1 for grep purposes).
                if (plain.size() >= 2 && (BYTE)plain[0] == 0xFE &&
                    (BYTE)plain[1] == 0xFF)
                    out += PdfUtf16BeToWide(plain.substr(2));
                else
                    for (BYTE ch : plain)
                        if (ch >= 0x20 || ch == '\n' || ch == '\t')
                            out.push_back((wchar_t)ch);
                out.push_back(L'\n');
                if (out.size() > 4 * 1024 * 1024) return out;
            } else {
                ++i;
            }
        }
    }
    return out;
}

// Type3 fonts: glyph identity text. Page content codes already decode
// through the font ToUnicode when present, and Tj/TJ inside CharProc
// streams is picked up by the generic content-stream pass; what is
// missing is the glyphs themselves when there is no ToUnicode (or the
// page never shows every glyph): map each CharProcs glyph name through
// /Encoding /Differences to its code, then to Unicode via ToUnicode, or
// via the glyph name itself (/A, /uni0041, /u0041). Glyphs drawn purely
// as paths with opaque names yield nothing -- documented limit.
static std::wstring Pdf477Type3Text(
        const Pdf477Doc& doc,
        const std::unordered_map<int, std::string>& decodedStreams,
        const std::unordered_map<int, PdfCMap>& fontObjCMap,
        const std::unordered_map<std::string, PdfCMap>& fontMaps,
        const PdfCMap* merged) {
    std::wstring out;
    for (auto& kv : doc.objects) {
        const std::string& dict = kv.second.dict;
        std::string subtype;
        if (!Pdf477DictName(dict, "/Subtype", subtype) || subtype != "Type3")
            continue;
        // /Encoding /Differences [code /name /name code /name ...]
        std::unordered_map<std::string, int> nameToCode;
        std::unordered_map<int, std::string> codeToName;
        size_t dat = Pdf477FindName(dict, "/Differences");
        if (dat != std::string::npos) {
            size_t i = dict.find('[', dat);
            size_t close = i == std::string::npos ? i : dict.find(']', i);
            if (i != std::string::npos && close != std::string::npos) {
                int code = 0;
                size_t j = i + 1;
                while (j < close) {
                    if (dict[j] == '/') {
                        size_t k = j + 1;
                        while (k < close && !Pdf477IsDelim(dict[k])) ++k;
                        std::string glyphName =
                            dict.substr(j + 1, k - j - 1);
                        nameToCode[glyphName] = code;
                        codeToName[code] = glyphName;
                        ++code;
                        j = k;
                    } else if (isdigit((BYTE)dict[j])) {
                        code = atoi(dict.c_str() + j);
                        while (j < close && isdigit((BYTE)dict[j])) ++j;
                    } else ++j;
                }
            }
        }
        const PdfCMap* cmap = nullptr;
        auto cmIt = fontObjCMap.find(kv.first);
        if (cmIt != fontObjCMap.end()) cmap = &cmIt->second;
        size_t cat = Pdf477FindName(dict, "/CharProcs");
        if (cat == std::string::npos) continue;
        std::string charProcs;
        int charProcsObj = -1;
        if (Pdf477DictRef(dict, "/CharProcs", charProcsObj)) {
            auto it = doc.objects.find(charProcsObj);
            if (it != doc.objects.end()) charProcs = it->second.dict;
        } else {
            Pdf477FirstDict(dict, cat, charProcs);
        }
        if (charProcs.empty()) continue;
        // Glyph entries in code order so multi-glyph words stay readable.
        std::vector<std::pair<int, std::string>> glyphs;
        for (size_t i = 0; i < charProcs.size(); ++i) {
            if (charProcs[i] != '/') continue;
            size_t k = i + 1;
            while (k < charProcs.size() && !Pdf477IsDelim(charProcs[k])) ++k;
            std::string name = charProcs.substr(i + 1, k - i - 1);
            const char* p = charProcs.c_str() + k;
            while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
            if (!isdigit((BYTE)*p)) { i = k; continue; }
            int procObj = atoi(p);
            auto codeIt = nameToCode.find(name);
            int code = codeIt == nameToCode.end() ? 100000 + procObj
                                                  : codeIt->second;
            glyphs.push_back({ code, name });
            // Tj/TJ text inside the glyph procedure itself.
            auto stIt = decodedStreams.find(procObj);
            if (stIt != decodedStreams.end()) {
                std::wstring inner =
                    PdfContentText(stIt->second, fontMaps, merged);
                if (!inner.empty()) {
                    out += inner;
                    out.push_back(L'\n');
                }
            }
            i = k;
        }
        (void)glyphs;
        std::vector<int> codes;
        for (auto& cn : codeToName) codes.push_back(cn.first);
        std::sort(codes.begin(), codes.end());
        for (int code : codes) {
            std::string name = codeToName[code];
            bool mapped = false;
            if (cmap) {
                auto it = cmap->map.find((uint32_t)code);
                if (it != cmap->map.end()) {
                    out += it->second;
                    mapped = true;
                }
            }
            if (mapped) continue;
            // Strip variant suffix (/e.alt -> e) for name-based mapping.
            size_t dot = name.find('.');
            if (dot != std::string::npos) name = name.substr(0, dot);
            if (name.size() == 1) {
                out.push_back((wchar_t)(BYTE)name[0]);
            } else if (name.rfind("uni", 0) == 0 && name.size() >= 7) {
                for (size_t at = 3; at + 4 <= name.size(); at += 4) {
                    unsigned v = (unsigned)strtoul(
                        name.substr(at, 4).c_str(), nullptr, 16);
                    if (v) out.push_back((wchar_t)v);
                }
            } else if (name.size() >= 5 && name[0] == 'u') {
                unsigned v = (unsigned)strtoul(name.c_str() + 1, nullptr, 16);
                if (v && v < 0x110000) {
                    if (v < 0x10000) out.push_back((wchar_t)v);
                    else {
                        v -= 0x10000;
                        out.push_back((wchar_t)(0xD800 + (v >> 10)));
                        out.push_back((wchar_t)(0xDC00 + (v & 0x3FF)));
                    }
                }
            }
        }
        out.push_back(L'\n');
        if (out.size() > 1024 * 1024) break;
    }
    return out;
}
static bool UltraGrepPdf477Ex(const std::wstring& path, const std::wstring& needle,
                              const UltraGrepOpts& opts, int& outLine,
                              std::wstring& outSnippet,
                              const std::string& password, int& status) {
    outLine = 0;
    outSnippet.clear();
    status = kPdf477ParseFailed;
    if (needle.empty()) { status = kPdf477Searched; return true; }
    std::string data;
    if (!ReadWholeFileCapped(path, data, 256 * 1024 * 1024)) return false;
    if (data.find("%PDF-") == std::string::npos ||
        data.find("%PDF-") > 1024)
        return false;
    Pdf477Doc doc;
    Pdf477ScanObjects(data, doc);
    if (doc.objects.empty()) return false;
    Pdf477ParseTrailers(data, doc);
    Pdf477SetupCrypt(doc, password);
    if (doc.crypt.present && doc.crypt.unsupported) {
        status = kPdf477Unsupported;
        return false;
    }
    if (doc.crypt.present && !doc.crypt.authenticated) {
        status = kPdf477WrongPassword;
        return false;
    }
    Pdf477ExpandObjStms(doc);
    int encryptObjNum = -1;
    Pdf477DictRef(doc.trailerDict, "/Encrypt", encryptObjNum);

    // Decode every stream once; collect CMaps (incl. ToUnicode streams
    // referenced from ObjStm-embedded font dicts) and content text.
    std::unordered_map<int, std::string> decodedStreams;
    PdfCMap merged;
    std::unordered_map<int, PdfCMap> cmapByObj;
    for (auto& kv : doc.objects) {
        if (!kv.second.hasStream) continue;
        std::string type;
        if (Pdf477DictName(kv.second.dict, "/Type", type) &&
            (type == "XRef" || type == "ObjStm"))
            continue;
        std::string decoded;
        if (!Pdf477DecodedStream(doc, kv.second, decoded)) continue;
        PdfCMap cm;
        if (PdfParseCMap(decoded, cm)) {
            for (auto& e : cm.map) merged.map[e.first] = e.second;
            if (cm.codeBytes > merged.codeBytes) merged.codeBytes = cm.codeBytes;
            cmapByObj[kv.first] = cm;
        }
        decodedStreams[kv.first] = std::move(decoded);
    }
    // Font wiring: font object (possibly ObjStm-embedded) -> /ToUnicode ref;
    // resource name /Fx -> font object ref, from any dict in the file.
    std::unordered_map<int, PdfCMap> fontObjCMap;
    for (auto& kv : doc.objects) {
        int tuObj = -1;
        if (Pdf477DictRef(kv.second.dict, "/ToUnicode", tuObj)) {
            auto it = cmapByObj.find(tuObj);
            if (it != cmapByObj.end()) fontObjCMap[kv.first] = it->second;
        }
    }
    std::unordered_map<std::string, PdfCMap> fontMaps;
    for (auto& kv : doc.objects) {
        const std::string& s = kv.second.dict;
        for (size_t i = 0; i + 1 < s.size(); ++i) {
            if (s[i] != '/') continue;
            size_t j = i + 1;
            while (j < s.size() && (isalnum((BYTE)s[j]) || s[j] == '+' ||
                   s[j] == '-' || s[j] == '_' || s[j] == '.'))
                ++j;
            if (j == i + 1) continue;
            const char* p = s.c_str() + j;
            while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
            if (!isdigit((BYTE)*p)) { i = j; continue; }
            int objNum = atoi(p);
            while (isdigit((BYTE)*p)) ++p;
            while (*p == ' ') ++p;
            if (!isdigit((BYTE)*p)) { i = j; continue; }
            while (isdigit((BYTE)*p)) ++p;
            while (*p == ' ') ++p;
            if (*p != 'R') { i = j; continue; }
            auto it = fontObjCMap.find(objNum);
            if (it != fontObjCMap.end())
                fontMaps[s.substr(i, j - i)] = it->second;
            i = j;
        }
    }
    status = kPdf477Searched;
    // Content streams in object order (close enough to page order for grep).
    std::vector<int> order;
    for (auto& kv : decodedStreams) order.push_back(kv.first);
    std::sort(order.begin(), order.end());
    WideStreamGrep grep(needle, opts);
    for (int num : order) {
        const std::string& st = decodedStreams[num];
        if (st.find("beginbfchar") != std::string::npos ||
            st.find("beginbfrange") != std::string::npos)
            continue;
        std::wstring text = PdfContentText(
            st, fontMaps, merged.map.empty() ? nullptr : &merged);
        if (!text.empty() && !grep.Feed(text + L"\n")) break;
    }
    if (grep.Finish()) {
        outLine = grep.outLine;
        outSnippet = grep.snippet;
        return true;
    }
    // Type3 glyph identity + CharProc text.
    {
        std::wstring type3 = Pdf477Type3Text(
            doc, decodedStreams, fontObjCMap, fontMaps,
            merged.map.empty() ? nullptr : &merged);
        if (!type3.empty() &&
            Fmt477GrepWide(type3, needle, opts, outLine, outSnippet))
            return true;
    }
    // Decrypted strings (title/author/annotations/form fields).
    std::wstring strings = Pdf477StringText(doc, encryptObjNum);
    return Fmt477GrepWide(strings, needle, opts, outLine, outSnippet);
}
static bool UltraGrepPdf477(const std::wstring& path, const std::wstring& needle,
                            const UltraGrepOpts& opts, int& outLine,
                            std::wstring& outSnippet,
                            const std::string& password) {
    int status = kPdf477ParseFailed;
    return UltraGrepPdf477Ex(path, needle, opts, outLine, outSnippet, password,
                             status);
}

// ------------------------------------------------------------------ OLE2/CFB
struct Ofc477Entry {
    std::wstring name;
    int type = 0;              // 0 empty, 1 storage, 2 stream, 5 root
    uint32_t startSector = 0;
    uint64_t size = 0;
};
struct Ofc477Cfb {
    std::string data;
    size_t sectorSize = 512;
    size_t miniSectorSize = 64;
    uint32_t miniCutoff = 4096;
    std::vector<uint32_t> fat;
    std::vector<uint32_t> miniFat;
    std::vector<Ofc477Entry> entries;
    std::string miniStream;    // root entry chain, for mini sectors
    bool ok = false;

    const BYTE* Sector(uint32_t id) const {
        size_t at = (size_t)(id + 1) * sectorSize;
        if (at + sectorSize > data.size()) return nullptr;
        return (const BYTE*)data.data() + at;
    }
    // Follow a FAT chain; stops at ENDOFCHAIN/free/out-of-range/loop.
    std::string ReadChain(uint32_t start, uint64_t wantSize) const {
        std::string out;
        uint32_t sid = start;
        size_t guard = fat.size() + 1;
        while (sid < 0xFFFFFFFAu && guard-- > 0) {
            const BYTE* sec = Sector(sid);
            if (!sec) break;
            size_t take = sectorSize;
            if (wantSize && out.size() + take > wantSize)
                take = (size_t)(wantSize - out.size());
            out.append((const char*)sec, take);
            if (wantSize && out.size() >= wantSize) break;
            if (sid >= fat.size()) break;
            sid = fat[sid];
        }
        if (wantSize && out.size() > wantSize) out.resize((size_t)wantSize);
        return out;
    }
    std::string ReadMiniChain(uint32_t start, uint64_t wantSize) const {
        std::string out;
        uint32_t sid = start;
        size_t guard = miniFat.size() + 1;
        while (sid < 0xFFFFFFFAu && guard-- > 0) {
            size_t at = (size_t)sid * miniSectorSize;
            if (at >= miniStream.size()) break;
            size_t take = Fmt477Min(miniSectorSize, miniStream.size() - at);
            if (wantSize && out.size() + take > wantSize)
                take = (size_t)(wantSize - out.size());
            out.append(miniStream, at, take);
            if (wantSize && out.size() >= wantSize) break;
            if (sid >= miniFat.size()) break;
            sid = miniFat[sid];
        }
        if (wantSize && out.size() > wantSize) out.resize((size_t)wantSize);
        return out;
    }
    const Ofc477Entry* Find(const wchar_t* name) const {
        for (const auto& e : entries)
            if (e.type == 2 && _wcsicmp(e.name.c_str(), name) == 0) return &e;
        return nullptr;
    }
    bool Stream(const Ofc477Entry& e, std::string& out) const {
        if (e.size > 512ULL * 1024 * 1024) return false;
        out = (e.size < miniCutoff && e.type != 5)
                  ? ReadMiniChain(e.startSector, e.size)
                  : ReadChain(e.startSector, e.size);
        return out.size() >= Fmt477Min<uint64_t>(e.size, 1) || e.size == 0;
    }
    bool StreamByName(const wchar_t* name, std::string& out) const {
        const Ofc477Entry* e = Find(name);
        return e && Stream(*e, out);
    }
};

static bool Ofc477ParseCfb(const std::wstring& path, Ofc477Cfb& cfb) {
    // Legacy Office files are read whole (512 MB cap); streams inside are
    // then sliced without further I/O.
    if (!ReadWholeFileCapped(path, cfb.data, 512 * 1024 * 1024)) return false;
    const BYTE* d = (const BYTE*)cfb.data.data();
    static const BYTE kSig[8] = { 0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1 };
    if (cfb.data.size() < 512 || memcmp(d, kSig, 8) != 0) return false;
    uint16_t sectorShift = Fmt477Rd16(d + 30);
    uint16_t miniShift = Fmt477Rd16(d + 32);
    if (sectorShift < 7 || sectorShift > 16 || miniShift > 12) return false;
    cfb.sectorSize = (size_t)1 << sectorShift;
    cfb.miniSectorSize = (size_t)1 << miniShift;
    uint32_t numFat = Fmt477Rd32(d + 44);
    uint32_t firstDir = Fmt477Rd32(d + 48);
    cfb.miniCutoff = Fmt477Rd32(d + 56);
    uint32_t firstMiniFat = Fmt477Rd32(d + 60);
    uint32_t numMiniFat = Fmt477Rd32(d + 64);
    uint32_t firstDifat = Fmt477Rd32(d + 68);
    uint32_t numDifat = Fmt477Rd32(d + 72);
    // Collect FAT sector ids: 109 in the header, then DIFAT chain.
    std::vector<uint32_t> fatSectors;
    for (int i = 0; i < 109; ++i) {
        uint32_t sid = Fmt477Rd32(d + 76 + 4 * i);
        if (sid < 0xFFFFFFFAu) fatSectors.push_back(sid);
    }
    uint32_t difatSid = firstDifat;
    for (uint32_t i = 0; i < numDifat && difatSid < 0xFFFFFFFAu; ++i) {
        const BYTE* sec = cfb.Sector(difatSid);
        if (!sec) break;
        size_t per = cfb.sectorSize / 4 - 1;
        for (size_t k = 0; k < per; ++k) {
            uint32_t sid = Fmt477Rd32(sec + 4 * k);
            if (sid < 0xFFFFFFFAu) fatSectors.push_back(sid);
        }
        difatSid = Fmt477Rd32(sec + cfb.sectorSize - 4);
    }
    if (numFat && fatSectors.size() > numFat) fatSectors.resize(numFat);
    for (uint32_t sid : fatSectors) {
        const BYTE* sec = cfb.Sector(sid);
        if (!sec) continue;
        for (size_t k = 0; k < cfb.sectorSize / 4; ++k)
            cfb.fat.push_back(Fmt477Rd32(sec + 4 * k));
    }
    if (cfb.fat.empty()) return false;
    // MiniFAT chain (via FAT).
    {
        uint32_t sid = firstMiniFat;
        size_t guard = Fmt477Min<size_t>(numMiniFat ? numMiniFat : cfb.fat.size(),
                                         cfb.fat.size() + 1);
        while (sid < 0xFFFFFFFAu && guard-- > 0) {
            const BYTE* sec = cfb.Sector(sid);
            if (!sec) break;
            for (size_t k = 0; k < cfb.sectorSize / 4; ++k)
                cfb.miniFat.push_back(Fmt477Rd32(sec + 4 * k));
            if (sid >= cfb.fat.size()) break;
            sid = cfb.fat[sid];
        }
    }
    // Directory chain: 128-byte entries (tree links ignored; a flat scan
    // finds every stream, which is all grep needs).
    std::string dir = cfb.ReadChain(firstDir, 0);
    for (size_t at = 0; at + 128 <= dir.size(); at += 128) {
        const BYTE* e = (const BYTE*)dir.data() + at;
        uint16_t nameLen = Fmt477Rd16(e + 64);   // bytes incl. NUL
        int type = e[66];
        if (type == 0 || nameLen < 2 || nameLen > 64) continue;
        Ofc477Entry entry;
        entry.type = type;
        for (size_t i = 0; i + 1 < nameLen && i + 1 < 64; i += 2) {
            wchar_t wc = (wchar_t)(e[i] | (e[i + 1] << 8));
            if (wc) entry.name.push_back(wc);
        }
        entry.startSector = Fmt477Rd32(e + 116);
        entry.size = Fmt477Rd64(e + 120);
        if (sectorShift == 9) entry.size &= 0xFFFFFFFFu;   // v3: high dword 0
        cfb.entries.push_back(std::move(entry));
    }
    if (cfb.entries.empty()) return false;
    for (const auto& e : cfb.entries) {
        if (e.type == 5) {
            cfb.miniStream = cfb.ReadChain(e.startSector, e.size);
            break;
        }
    }
    cfb.ok = true;
    return true;
}

// Windows-1252-ish single byte -> wide (0x80-0x9F punctuation mapped).
static wchar_t Ofc477AnsiChar(BYTE c) {
    static const wchar_t kHi[32] = {
        0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
        0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178 };
    if (c >= 0x80 && c < 0xA0) return kHi[c - 0x80];
    return (wchar_t)c;
}
static std::wstring Ofc477AnsiToWide(const BYTE* p, size_t n) {
    std::wstring out;
    out.reserve(n);
    for (size_t i = 0; i < n; ++i) out.push_back(Ofc477AnsiChar(p[i]));
    return out;
}
static std::wstring Ofc477Utf16ToWide(const BYTE* p, size_t bytes) {
    std::wstring out;
    out.reserve(bytes / 2);
    for (size_t i = 0; i + 1 < bytes; i += 2)
        out.push_back((wchar_t)(p[i] | (p[i + 1] << 8)));
    return out;
}
// Fallback: printable UTF-16LE and ANSI runs from a binary stream.
static std::wstring Ofc477TextRuns(const std::string& data) {
    std::wstring out;
    // UTF-16LE runs (even and odd alignment).
    for (int align = 0; align < 2; ++align) {
        std::wstring run;
        for (size_t i = (size_t)align; i + 1 < data.size(); i += 2) {
            wchar_t wc = (wchar_t)((BYTE)data[i] | ((BYTE)data[i + 1] << 8));
            bool printable = (wc >= 0x20 && wc < 0xD800) || wc == L'\n' ||
                             wc == L'\t' || wc == L'\r';
            if (printable && wc != 0xFFFD) {
                run.push_back(wc);
            } else {
                if (run.size() >= 4) { out += run; out.push_back(L'\n'); }
                run.clear();
            }
            if (out.size() > 8 * 1024 * 1024) return out;
        }
        if (run.size() >= 4) { out += run; out.push_back(L'\n'); }
    }
    // ANSI runs.
    {
        std::wstring run;
        for (BYTE c : data) {
            if ((c >= 0x20 && c < 0x7F) || c == '\n' || c == '\t') {
                run.push_back((wchar_t)c);
            } else {
                if (run.size() >= 4) { out += run; out.push_back(L'\n'); }
                run.clear();
            }
            if (out.size() > 8 * 1024 * 1024) break;
        }
        if (run.size() >= 4) { out += run; out.push_back(L'\n'); }
    }
    return out;
}

// ---- .doc: FIB + CLX piece table ----
static std::wstring Ofc477DocText(const Ofc477Cfb& cfb) {
    std::string wd;
    if (!cfb.StreamByName(L"WordDocument", wd) || wd.size() < 154) return L"";
    const BYTE* d = (const BYTE*)wd.data();
    if (Fmt477Rd16(d) != 0xA5EC) return Ofc477TextRuns(wd);
    uint16_t flags = Fmt477Rd16(d + 10);
    if (flags & 0x0100) return L"";   // fEncrypted: not decrypted (honest)
    bool whichTbl = (flags & 0x0200) != 0;
    std::string table;
    if (!cfb.StreamByName(whichTbl ? L"1Table" : L"0Table", table) &&
        !cfb.StreamByName(whichTbl ? L"0Table" : L"1Table", table))
        return Ofc477TextRuns(wd);
    // FibRgFcLcb: cbRgFcLcb at 152, pairs from 154; Clx is pair 33.
    uint16_t cbRgFcLcb = Fmt477Rd16(d + 152);
    if (cbRgFcLcb <= 33 || wd.size() < 154 + 34 * 8) return Ofc477TextRuns(wd);
    uint32_t fcClx = Fmt477Rd32(d + 154 + 33 * 8);
    uint32_t lcbClx = Fmt477Rd32(d + 154 + 33 * 8 + 4);
    if (lcbClx == 0 || fcClx >= table.size()) return Ofc477TextRuns(wd);
    size_t clxEnd = Fmt477Min(table.size(), (size_t)fcClx + lcbClx);
    size_t at = fcClx;
    std::wstring out;
    while (at < clxEnd) {
        BYTE kind = (BYTE)table[at++];
        if (kind == 0x01) {   // Prc: skip grpprl
            if (at + 2 > clxEnd) break;
            uint16_t cb = Fmt477Rd16((const BYTE*)table.data() + at);
            at += 2 + cb;
            continue;
        }
        if (kind != 0x02) break;   // Pcdt expected
        if (at + 4 > clxEnd) break;
        uint32_t lcb = Fmt477Rd32((const BYTE*)table.data() + at);
        at += 4;
        size_t plcEnd = Fmt477Min(clxEnd, at + (size_t)lcb);
        if (plcEnd <= at) break;
        // PlcPcd: (n+1) CPs (u32) + n PCDs (8 bytes) => lcb = 4 + 12n.
        if (lcb < 4 || ((lcb - 4) % 12) != 0) break;
        size_t n = (lcb - 4) / 12;
        const BYTE* plc = (const BYTE*)table.data() + at;
        for (size_t i = 0; i < n; ++i) {
            uint32_t cp0 = Fmt477Rd32(plc + 4 * i);
            uint32_t cp1 = Fmt477Rd32(plc + 4 * (i + 1));
            if (cp1 <= cp0 || cp1 - cp0 > 100000000) continue;
            const BYTE* pcd = plc + 4 * (n + 1) + 8 * i;
            uint32_t fc = Fmt477Rd32(pcd + 2);
            bool compressed = (fc & 0x40000000u) != 0;
            fc &= 0x3FFFFFFFu;
            size_t chars = cp1 - cp0;
            if (compressed) {
                size_t off = fc / 2;
                if (off >= wd.size()) continue;
                size_t take = Fmt477Min(chars, wd.size() - off);
                out += Ofc477AnsiToWide((const BYTE*)wd.data() + off, take);
            } else {
                if (fc >= wd.size()) continue;
                size_t take = Fmt477Min(chars * 2, wd.size() - fc);
                out += Ofc477Utf16ToWide((const BYTE*)wd.data() + fc, take);
            }
            if (out.size() > 64 * 1024 * 1024) return out;
        }
        break;   // one Pcdt
    }
    if (out.empty()) return Ofc477TextRuns(wd);
    // Word control chars -> readable separators (0x0D para, 0x07 cell...).
    for (wchar_t& wc : out) {
        if (wc == 0x0D || wc == 0x0B || wc == 0x0C) wc = L'\n';
        else if (wc < 0x20 && wc != L'\t') wc = L' ';
    }
    return out;
}

// ---- .xls: BIFF SST / LABEL / LABELSST / RSTRING / STRING ----
struct Ofc477SstCursor {
    // Segments: SST payload followed by CONTINUE payloads. Character data
    // crossing a segment boundary is preceded by a fresh grbit byte in the
    // next segment; all other data simply continues.
    std::vector<std::pair<const BYTE*, size_t>> segs;
    size_t seg = 0, at = 0;
    bool Eof() const { return seg >= segs.size(); }
    int ReadByte() {
        while (seg < segs.size() && at >= segs[seg].second) { ++seg; at = 0; }
        if (seg >= segs.size()) return -1;
        return segs[seg].first[at++];
    }
    bool ReadBytes(BYTE* dst, size_t n) {
        for (size_t i = 0; i < n; ++i) {
            int b = ReadByte();
            if (b < 0) return false;
            dst[i] = (BYTE)b;
        }
        return true;
    }
    bool ReadU16(uint16_t& v) {
        BYTE b[2];
        if (!ReadBytes(b, 2)) return false;
        v = Fmt477Rd16(b);
        return true;
    }
    bool ReadU32(uint32_t& v) {
        BYTE b[4];
        if (!ReadBytes(b, 4)) return false;
        v = Fmt477Rd32(b);
        return true;
    }
    void Skip(size_t n) { BYTE tmp[64]; while (n) { size_t t = Fmt477Min(n, sizeof(tmp)); if (!ReadBytes(tmp, t)) return; n -= t; } }
    // Read `chars` characters; highByte may flip at a CONTINUE boundary.
    std::wstring ReadChars(size_t chars, bool highByte) {
        std::wstring out;
        out.reserve(chars);
        size_t done = 0;
        while (done < chars) {
            while (seg < segs.size() && at >= segs[seg].second) {
                ++seg; at = 0;
                if (seg < segs.size()) {
                    int grbit = ReadByte();   // continuation option flags
                    if (grbit >= 0) highByte = (grbit & 1) != 0;
                }
            }
            if (seg >= segs.size()) break;
            size_t avail = segs[seg].second - at;
            size_t want = chars - done;
            if (highByte) {
                size_t take = Fmt477Min(want, avail / 2);
                for (size_t i = 0; i < take; ++i) {
                    const BYTE* p = segs[seg].first + at + 2 * i;
                    out.push_back((wchar_t)(p[0] | (p[1] << 8)));
                }
                at += take * 2;
                done += take;
                if (take == 0) {
                    // Single dangling byte: consume via byte reads (the
                    // char itself may straddle the boundary in odd files).
                    int lo = ReadByte();
                    if (lo < 0) break;
                    int hi = ReadByte();
                    if (hi < 0) break;
                    out.push_back((wchar_t)(lo | (hi << 8)));
                    ++done;
                }
            } else {
                size_t take = Fmt477Min(want, avail);
                out += Ofc477AnsiToWide(segs[seg].first + at, take);
                at += take;
                done += take;
            }
        }
        return out;
    }
};
// One XLUnicodeRichExtendedString from the SST cursor.
static bool Ofc477SstString(Ofc477SstCursor& cur, std::wstring& out) {
    uint16_t cch = 0;
    if (!cur.ReadU16(cch)) return false;
    int grbit = cur.ReadByte();
    if (grbit < 0) return false;
    uint16_t cRun = 0;
    uint32_t cbExt = 0;
    if (grbit & 0x08) { if (!cur.ReadU16(cRun)) return false; }
    if (grbit & 0x04) { if (!cur.ReadU32(cbExt)) return false; }
    out = cur.ReadChars(cch, (grbit & 1) != 0);
    cur.Skip((size_t)cRun * 4 + cbExt);
    return true;
}
// XLUnicodeString inside a single record payload (no CONTINUE handling).
static std::wstring Ofc477BiffString(const BYTE* p, size_t len, bool cch16) {
    if (len < (cch16 ? 3u : 2u)) return L"";
    size_t cch = cch16 ? Fmt477Rd16(p) : p[0];
    size_t at = cch16 ? 2 : 1;
    BYTE grbit = p[at++];
    if (grbit & 1) {
        size_t take = Fmt477Min(cch * 2, len - at);
        return Ofc477Utf16ToWide(p + at, take);
    }
    size_t take = Fmt477Min(cch, len - at);
    return Ofc477AnsiToWide(p + at, take);
}

struct Ofc477XlsResult {
    std::vector<std::pair<std::wstring, std::wstring>> cells;  // (sheet, text)
};
static Ofc477XlsResult Ofc477XlsParse(const std::string& wb) {
    Ofc477XlsResult res;
    std::vector<std::wstring> sheetNames;
    std::vector<std::wstring> sst;
    const BYTE* d = (const BYTE*)wb.data();
    // First pass: BOUNDSHEET names + SST (with CONTINUEs).
    for (size_t at = 0; at + 4 <= wb.size();) {
        uint16_t type = Fmt477Rd16(d + at);
        uint16_t len = Fmt477Rd16(d + at + 2);
        size_t payload = at + 4;
        if (payload + len > wb.size()) break;
        if (type == 0x0085 && len >= 8) {   // BOUNDSHEET
            sheetNames.push_back(Ofc477BiffString(d + payload + 6, len - 6, false));
        } else if (type == 0x00FC) {        // SST + following CONTINUEs
            Ofc477SstCursor cur;
            cur.segs.push_back({ d + payload, len });
            size_t next = payload + len;
            while (next + 4 <= wb.size() && Fmt477Rd16(d + next) == 0x003C) {
                uint16_t clen = Fmt477Rd16(d + next + 2);
                if (next + 4 + clen > wb.size()) break;
                cur.segs.push_back({ d + next + 4, clen });
                next += 4 + clen;
            }
            uint32_t total = 0, unique = 0;
            cur.ReadU32(total);
            cur.ReadU32(unique);
            if (unique > 4000000) unique = 4000000;
            sst.reserve(unique);
            for (uint32_t i = 0; i < unique; ++i) {
                std::wstring s;
                if (!Ofc477SstString(cur, s)) break;
                sst.push_back(std::move(s));
            }
        }
        at = payload + len;
    }
    // Second pass: label cells, tracking the current sheet substream.
    int sheetIdx = -1;
    for (size_t at = 0; at + 4 <= wb.size();) {
        uint16_t type = Fmt477Rd16(d + at);
        uint16_t len = Fmt477Rd16(d + at + 2);
        size_t payload = at + 4;
        if (payload + len > wb.size()) break;
        const BYTE* p = d + payload;
        std::wstring sheet = (sheetIdx >= 0 &&
                              sheetIdx < (int)sheetNames.size())
                                 ? sheetNames[sheetIdx]
                                 : L"Workbook";
        switch (type) {
        case 0x0809:   // BOF: worksheet substreams advance the sheet index
            if (len >= 4 && Fmt477Rd16(p + 2) == 0x0010) ++sheetIdx;
            break;
        case 0x00FD:   // LABELSST
            if (len >= 10) {
                uint32_t isst = Fmt477Rd32(p + 6);
                if (isst < sst.size())
                    res.cells.push_back({ sheet, sst[isst] });
            }
            break;
        case 0x0204:   // LABEL (BIFF7/8 inline ANSI)
            if (len >= 8) {
                uint16_t cch = Fmt477Rd16(p + 6);
                size_t take = Fmt477Min((size_t)cch, (size_t)len - 8);
                res.cells.push_back({ sheet, Ofc477AnsiToWide(p + 8, take) });
            }
            break;
        case 0x00D6:   // RSTRING
            if (len >= 9) {
                uint16_t cch = Fmt477Rd16(p + 6);
                size_t take = Fmt477Min((size_t)cch, (size_t)len - 9);
                res.cells.push_back({ sheet, Ofc477AnsiToWide(p + 9, take) });
            }
            break;
        case 0x0207:   // STRING (formula result)
            res.cells.push_back({ sheet, Ofc477BiffString(p, len, true) });
            break;
        default:
            break;
        }
        at = payload + len;
        if (res.cells.size() > 2000000) break;
    }
    // No label cells but an SST exists (e.g. truncated sheet records):
    // still grep the shared strings.
    if (res.cells.empty())
        for (auto& s : sst) res.cells.push_back({ L"Workbook", s });
    return res;
}

// ---- .ppt: text atoms, recursive record walk ----
static void Ofc477PptWalk(const BYTE* d, size_t len, int depth,
                          std::vector<std::wstring>& texts) {
    if (depth > 32) return;
    size_t at = 0;
    while (at + 8 <= len) {
        uint16_t verInst = Fmt477Rd16(d + at);
        uint16_t type = Fmt477Rd16(d + at + 2);
        uint32_t recLen = Fmt477Rd32(d + at + 4);
        size_t payload = at + 8;
        if (payload + recLen > len) break;
        int ver = verInst & 0x0F;
        if (type == 0x0FA0) {          // TextCharsAtom (UTF-16LE)
            texts.push_back(Ofc477Utf16ToWide(d + payload, recLen));
        } else if (type == 0x0FA8) {   // TextBytesAtom (ANSI)
            texts.push_back(Ofc477AnsiToWide(d + payload, recLen));
        } else if (type == 0x0FBA) {   // CString (UTF-16LE)
            texts.push_back(Ofc477Utf16ToWide(d + payload, recLen));
        } else if (ver == 0x0F) {      // container: recurse
            Ofc477PptWalk(d + payload, recLen, depth + 1, texts);
        }
        at = payload + recLen;
        if (texts.size() > 100000) return;
    }
}

static bool UltraGrepLegacyOffice477(const std::wstring& path,
                                     const std::wstring& needle,
                                     const UltraGrepOpts& opts, int& outLine,
                                     std::wstring& outSnippet,
                                     std::wstring& matchWhere) {
    outLine = 0;
    outSnippet.clear();
    matchWhere.clear();
    if (needle.empty()) return true;
    Ofc477Cfb cfb;
    if (!Ofc477ParseCfb(path, cfb)) return false;
    std::wstring ext = ExtOf(path);
    if (ext == L".doc") {
        std::wstring text = Ofc477DocText(cfb);
        if (Fmt477GrepWide(text, needle, opts, outLine, outSnippet)) {
            matchWhere = L"WordDocument";
            return true;
        }
        return false;
    }
    if (ext == L".xls") {
        std::string wb;
        if (!cfb.StreamByName(L"Workbook", wb) &&
            !cfb.StreamByName(L"Book", wb))
            return false;
        // FilePass record (0x002F) right after the workbook BOF means the
        // workbook is encrypted; BIFF text would be ciphertext.
        if (wb.size() >= 8 && Fmt477Rd16((const BYTE*)wb.data()) == 0x0809) {
            size_t bofLen = Fmt477Rd16((const BYTE*)wb.data() + 2);
            size_t next = 4 + bofLen;
            if (next + 4 <= wb.size() &&
                Fmt477Rd16((const BYTE*)wb.data() + next) == 0x002F)
                return false;
        }
        Ofc477XlsResult res = Ofc477XlsParse(wb);
        WideStreamGrep grep(needle, opts);
        for (auto& cell : res.cells) {
            if (cell.second.empty()) continue;
            if (!grep.Feed(cell.second + L"\n")) {
                matchWhere = cell.first;
                break;
            }
        }
        if (grep.Finish()) {
            outLine = grep.outLine;
            outSnippet = grep.snippet;
            if (matchWhere.empty() && !res.cells.empty())
                matchWhere = res.cells.front().first;
            return true;
        }
        // Fallback: text runs over the workbook stream.
        if (Fmt477GrepWide(Ofc477TextRuns(wb), needle, opts, outLine, outSnippet)) {
            matchWhere = L"Workbook";
            return true;
        }
        return false;
    }
    if (ext == L".ppt") {
        std::string ppt;
        if (!cfb.StreamByName(L"PowerPoint Document", ppt)) return false;
        std::vector<std::wstring> texts;
        Ofc477PptWalk((const BYTE*)ppt.data(), ppt.size(), 0, texts);
        WideStreamGrep grep(needle, opts);
        for (auto& t : texts) {
            if (t.empty()) continue;
            if (!grep.Feed(t + L"\n")) break;
        }
        if (grep.Finish()) {
            outLine = grep.outLine;
            outSnippet = grep.snippet;
            matchWhere = L"PowerPoint Document";
            return true;
        }
        if (texts.empty() &&
            Fmt477GrepWide(Ofc477TextRuns(ppt), needle, opts, outLine, outSnippet)) {
            matchWhere = L"PowerPoint Document";
            return true;
        }
        return false;
    }
    return false;
}

// ------------------------------------------------------------------ LZMA
// Clean-room LZMA1/LZMA2 decoder (range coder + probability models per the
// public LZMA format description). Output is pushed to a sink in chunks;
// only the dictionary window (capped at 64 MB) plus one chunk is retained.
struct Arc477Sink {
    virtual ~Arc477Sink() {}
    virtual bool Write(const BYTE* buf, size_t len) = 0;   // false = stop
    ULONGLONG total = 0;
    ULONGLONG limit = kFmt477MaxExtracted;
    bool overLimit = false;
    bool Emit(const BYTE* buf, size_t len) {
        total += len;
        if (total > limit) { overLimit = true; return false; }
        return Write(buf, len);
    }
};
struct Arc477Lzma {
    static const int kNumStates = 12;
    static const int kNumPosStatesMax = 16;   // 1 << pb, pb <= 4
    int lc = 3, lp = 0, pb = 2;
    uint32_t dictSize = 1 << 23;
    // Probability models (init 1024 = 0.5 in 11-bit fixed point).
    std::vector<uint16_t> litProbs;           // 0x300 << (lc+lp)
    uint16_t isMatch[kNumStates][kNumPosStatesMax];
    uint16_t isRep[kNumStates];
    uint16_t isRepG0[kNumStates];
    uint16_t isRepG1[kNumStates];
    uint16_t isRepG2[kNumStates];
    uint16_t isRepLong[kNumStates][kNumPosStatesMax];
    uint16_t posSlot[4][64];
    uint16_t specPos[114];
    uint16_t alignProbs[16];
    struct LenCoder {
        uint16_t choice, choice2;
        uint16_t low[kNumPosStatesMax][8];
        uint16_t mid[kNumPosStatesMax][8];
        uint16_t high[256];
    };
    LenCoder lenCoder, repLenCoder;
    int state = 0;
    uint32_t rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0;
    std::string buf;          // dictionary history + unflushed output
    ULONGLONG totalOut = 0;   // bytes since dictionary reset (posState)
    Arc477Sink* sink = nullptr;
    bool sinkStopped = false;
    // Range decoder state for the current chunk.
    const BYTE* in = nullptr;
    size_t inLen = 0, inPos = 0;
    uint32_t range = 0, code = 0;
    bool inError = false;

    bool SetProps(int lc_, int lp_, int pb_, uint32_t dictSize_) {
        if (lc_ < 0 || lc_ > 4 || lp_ < 0 || lp_ > 4 || pb_ < 0 || pb_ > 4 ||
            lc_ + lp_ > 4)
            return false;
        lc = lc_; lp = lp_; pb = pb_;
        dictSize = dictSize_ ? dictSize_ : 4096;
        if (dictSize > 64u * 1024 * 1024) dictSize = 64u * 1024 * 1024;
        litProbs.assign((size_t)0x300 << (lc + lp), 1024);
        return true;
    }
    // 7z/LZMA1 props: one lc/lp/pb byte + dictionary size u32le.
    bool SetPropsByte(BYTE b, uint32_t dictSize_) {
        if (b >= 225) return false;
        int pb_ = b / 45;
        int rem = b % 45;
        int lp_ = rem / 9;
        int lc_ = rem % 9;
        return SetProps(lc_, lp_, pb_, dictSize_);
    }
    void ResetState() {
        state = 0;
        rep0 = rep1 = rep2 = rep3 = 0;
        auto init = [](uint16_t* p, size_t n) {
            for (size_t i = 0; i < n; ++i) p[i] = 1024;
        };
        init(&isMatch[0][0], kNumStates * kNumPosStatesMax);
        init(isRep, kNumStates);
        init(isRepG0, kNumStates);
        init(isRepG1, kNumStates);
        init(isRepG2, kNumStates);
        init(&isRepLong[0][0], kNumStates * kNumPosStatesMax);
        init(&posSlot[0][0], 4 * 64);
        init(specPos, 114);
        init(alignProbs, 16);
        for (LenCoder* c : { &lenCoder, &repLenCoder }) {
            c->choice = c->choice2 = 1024;
            init(&c->low[0][0], kNumPosStatesMax * 8);
            init(&c->mid[0][0], kNumPosStatesMax * 8);
            init(c->high, 256);
        }
        for (auto& p : litProbs) p = 1024;
    }
    void ResetDict() {
        buf.clear();
        totalOut = 0;
    }
    BYTE NextByte() {
        if (inPos >= inLen) { inError = true; return 0; }
        return in[inPos++];
    }
    void Normalize() {
        if (range < 0x01000000u) {
            range <<= 8;
            code = (code << 8) | NextByte();
        }
    }
    int DecodeBit(uint16_t& prob) {
        uint32_t bound = (range >> 11) * prob;
        int bit;
        if (code < bound) {
            range = bound;
            prob = (uint16_t)(prob + ((2048 - prob) >> 5));
            bit = 0;
        } else {
            code -= bound;
            range -= bound;
            prob = (uint16_t)(prob - (prob >> 5));
            bit = 1;
        }
        Normalize();
        return bit;
    }
    int DecodeTree(uint16_t* probs, int bits) {
        int m = 1;
        for (int i = 0; i < bits; ++i) m = (m << 1) + DecodeBit(probs[m]);
        return m - (1 << bits);
    }
    int DecodeTreeReverse(uint16_t* probs, int bits) {
        int m = 1, val = 0;
        for (int i = 0; i < bits; ++i) {
            int bit = DecodeBit(probs[m]);
            m = (m << 1) + bit;
            val |= bit << i;
        }
        return val;
    }
    uint32_t DecodeDirectBits(int bits) {
        uint32_t val = 0;
        for (int i = 0; i < bits; ++i) {
            range >>= 1;
            int bit = 0;
            if (code >= range) { code -= range; bit = 1; }
            val = (val << 1) | (uint32_t)bit;
            Normalize();
        }
        return val;
    }
    int DecodeLength(LenCoder& c, int posState) {
        if (!DecodeBit(c.choice))
            return DecodeTree(c.low[posState], 3);
        if (!DecodeBit(c.choice2))
            return 8 + DecodeTree(c.mid[posState], 3);
        return 16 + DecodeTree(c.high, 8);
    }
    bool FlushIfNeeded(bool force) {
        size_t keep = dictSize;
        if (!force && buf.size() <= keep + (1u << 20)) return true;
        if (buf.size() <= keep && !force) return true;
        size_t emit = force ? buf.size() : buf.size() - keep;
        if (emit == 0) return true;
        bool ok = sink->Emit((const BYTE*)buf.data(), emit);
        buf.erase(0, emit);
        if (!ok) sinkStopped = true;
        return ok;
    }
    bool PutByte(BYTE b) {
        buf.push_back((char)b);
        ++totalOut;
        if (buf.size() > (size_t)dictSize + (1u << 20)) return FlushIfNeeded(false);
        return true;
    }
    // Decode one LZMA stream/chunk: exactly `outSize` bytes unless an end
    // marker comes first (outSize may be UINT64_MAX then). Returns false on
    // corrupt input; sink stop is reported via sinkStopped, not failure.
    bool DecodeChunk(const BYTE* data, size_t len, ULONGLONG outSize,
                     bool flushAtEnd = true) {
        in = data;
        inLen = len;
        inPos = 0;
        inError = false;
        range = 0xFFFFFFFFu;
        code = 0;
        for (int i = 0; i < 5; ++i) code = (code << 8) | NextByte();
        if (inError) return false;
        ULONGLONG produced = 0;
        while (produced < outSize) {
            int posState = (int)(totalOut & ((1u << pb) - 1));
            if (!DecodeBit(isMatch[state][posState])) {
                // Literal.
                BYTE prev = buf.empty() ? 0 : (BYTE)buf.back();
                size_t litIdx = (((size_t)(totalOut & ((1u << lp) - 1))) << lc) +
                                (lc ? (prev >> (8 - lc)) : 0);
                uint16_t* probs = &litProbs[litIdx * 0x300];
                int symbol = 1;
                if (state >= 7) {
                    // Matched literal after a rep match.
                    if (rep0 >= buf.size() && totalOut > 0) return false;
                    BYTE matchByte = buf.empty()
                                         ? 0
                                         : (BYTE)buf[buf.size() - 1 - rep0];
                    while (symbol < 0x100) {
                        int matchBit = (matchByte >> 7) & 1;
                        matchByte = (BYTE)(matchByte << 1);
                        int bit = DecodeBit(
                            probs[0x100 + (matchBit << 8) + symbol]);
                        symbol = (symbol << 1) | bit;
                        if (matchBit != bit) break;
                    }
                }
                while (symbol < 0x100)
                    symbol = (symbol << 1) | DecodeBit(probs[symbol]);
                if (!PutByte((BYTE)(symbol - 0x100))) return true;
                ++produced;
                state = state < 4 ? 0 : (state < 10 ? state - 3 : state - 6);
                continue;
            }
            // Match.
            uint32_t len;
            if (DecodeBit(isRep[state])) {
                if (totalOut == 0) return false;   // rep with empty dict
                if (!DecodeBit(isRepG0[state])) {
                    if (!DecodeBit(isRepLong[state][posState])) {
                        state = state < 7 ? 9 : 11;
                        len = 1;   // short rep
                        if (rep0 >= buf.size()) return false;
                        if (!PutByte((BYTE)buf[buf.size() - 1 - rep0]))
                            return true;
                        ++produced;
                        continue;
                    }
                } else {
                    uint32_t dist;
                    if (!DecodeBit(isRepG1[state])) {
                        dist = rep1;
                    } else {
                        if (!DecodeBit(isRepG2[state])) {
                            dist = rep2;
                        } else {
                            dist = rep3;
                            rep3 = rep2;
                        }
                        rep2 = rep1;
                    }
                    rep1 = rep0;
                    rep0 = dist;
                }
                len = (uint32_t)DecodeLength(repLenCoder, posState) + 2;
                state = state < 7 ? 8 : 11;
            } else {
                rep3 = rep2;
                rep2 = rep1;
                rep1 = rep0;
                len = (uint32_t)DecodeLength(lenCoder, posState);
                int lenState = len < 3 ? (int)len : 3;
                state = state < 7 ? 7 : 10;
                int slot = DecodeTree(posSlot[lenState], 6);
                if (slot < 4) {
                    rep0 = (uint32_t)slot;
                } else {
                    int numDirectBits = (slot >> 1) - 1;
                    uint64_t dist = (uint64_t)(2 + (slot & 1)) << numDirectBits;
                    if (slot >= 14) {
                        dist += (uint64_t)DecodeDirectBits(numDirectBits - 4) << 4;
                        dist += (uint32_t)DecodeTreeReverse(alignProbs, 4);
                    } else {
                        // specPos index base may be -1 (slot 4): the tree
                        // root slot is never stored, indices start at +1.
                        int base = (int)dist - slot - 1;
                        int m = 1, val = 0;
                        for (int i = 0; i < numDirectBits; ++i) {
                            int bit = DecodeBit(specPos[base + m]);
                            m = (m << 1) + bit;
                            val |= bit << i;
                        }
                        dist += (uint32_t)val;
                    }
                    if (dist == 0xFFFFFFFFull) {
                        // End marker.
                        return FlushIfNeeded(flushAtEnd) || sinkStopped;
                    }
                    if (dist > 0xFFFFFFFFull) return false;
                    rep0 = (uint32_t)dist;
                }
                len += 2;
            }
            if (rep0 >= buf.size()) return false;   // distance past history
            if (produced + len > outSize && outSize != ~0ULL) {
                // Encoder promised outSize; a longer match is corrupt
                // (except end-marker streams where outSize is unknown).
                if (produced + len > outSize + 273) return false;
                len = (uint32_t)Fmt477Min<ULONGLONG>(len, outSize - produced);
            }
            for (uint32_t i = 0; i < len; ++i) {
                if (!PutByte((BYTE)buf[buf.size() - 1 - rep0])) return true;
                ++produced;
            }
            if (inError && produced < outSize) {
                // Input exhausted mid-stream: only OK if we are done.
                if (inPos > inLen) return false;
            }
        }
        return FlushIfNeeded(flushAtEnd) || sinkStopped;
    }
    // LZMA2 stream (7z coder 0x21 / XZ filter 0x21). dictSize from props.
    bool DecodeLzma2(const BYTE* data, size_t len) {
        size_t at = 0;
        bool needDictReset = true;
        while (at < len) {
            BYTE control = data[at++];
            if (control == 0x00) return FlushIfNeeded(true) || sinkStopped;
            if (control == 0x01 || control == 0x02) {
                if (at + 2 > len) return false;
                size_t size = ((size_t)data[at] << 8) + data[at + 1] + 1;
                at += 2;
                if (at + size > len) return false;
                if (control == 0x01) { ResetDict(); needDictReset = false; }
                if (needDictReset) return false;
                for (size_t i = 0; i < size; ++i)
                    if (!PutByte(data[at + i])) return true;
                at += size;
                continue;
            }
            if (control < 0x80) return false;
            if (at + 4 > len) return false;
            size_t unpacked = (((size_t)control & 0x1F) << 16) +
                              ((size_t)data[at] << 8) + data[at + 1] + 1;
            size_t packed = ((size_t)data[at + 2] << 8) + data[at + 3] + 1;
            at += 4;
            int reset = (control >> 5) & 3;
            if (reset >= 2) {
                if (at >= len) return false;
                BYTE props = data[at++];
                if (props >= 225) return false;
                int pb_ = props / 45, rem = props % 45;
                if (!SetProps(rem % 9, rem / 9, pb_, dictSize)) return false;
            }
            if (reset >= 1) ResetState();
            if (reset == 3) { ResetDict(); needDictReset = false; }
            if (needDictReset) return false;
            if (at + packed > len) return false;
            // flushAtEnd=false: dictionary history must survive into the
            // next chunk; PutByte still trims/flushes past dictSize+1 MB.
            if (!DecodeChunk(data + at, packed, unpacked, false)) return false;
            if (sinkStopped) return true;
            at += packed;
        }
        return false;   // missing end marker
    }
};

// ------------------------------------------------------------------ archives
// Routes a solid folder's decompressed bytes into per-file grep sinks.
// Files are (name, size); size ~0ULL = unknown (rest of folder).
struct Arc477FolderSink : Arc477Sink {
    struct Part {
        std::wstring name;
        ULONGLONG size;
        bool texty;
    };
    std::vector<Part> parts;
    size_t cur = 0;
    ULONGLONG curLeft = 0;
    std::wstring needle;
    UltraGrepOpts opts;
    GrepSink* grep = nullptr;
    bool found = false;
    int outLine = 0;
    std::wstring outSnippet, matchWhere;
    Arc477FolderSink(const std::wstring& n, const UltraGrepOpts& o)
        : needle(n), opts(o) {}
    ~Arc477FolderSink() { delete grep; }
    void Begin() {
        cur = 0;
        Advance();
    }
    void Advance() {
        delete grep;
        grep = nullptr;
        while (cur < parts.size()) {
            curLeft = parts[cur].size;
            if (parts[cur].texty) {
                grep = new GrepSink(needle, opts, false);
                return;
            }
            if (curLeft == ~0ULL) { cur = parts.size(); return; }
            // Non-texty part: skip its bytes in Write().
            return;
        }
    }
    bool FinishPart() {
        if (grep && grep->Finish()) {
            found = true;
            outLine = grep->Line();
            outSnippet = grep->Snippet();
            matchWhere = parts[cur].name;
            return true;
        }
        return false;
    }
    bool Write(const BYTE* buf, size_t len) override {
        size_t at = 0;
        while (at < len && cur < parts.size()) {
            size_t take = curLeft == ~0ULL
                              ? len - at
                              : (size_t)Fmt477Min<ULONGLONG>(curLeft, len - at);
            if (grep && take) {
                if (!grep->Write(buf + at, take) && grep->Found()) {
                    found = true;
                    outLine = grep->Line();
                    outSnippet = grep->Snippet();
                    matchWhere = parts[cur].name;
                    return false;
                }
            }
            at += take;
            if (curLeft != ~0ULL) {
                curLeft -= take;
                if (curLeft == 0) {
                    if (FinishPart()) return false;
                    ++cur;
                    Advance();
                }
            }
        }
        return !found;
    }
    // Call after the folder is fully decoded.
    bool Finish() {
        if (found) return true;
        if (cur < parts.size() && grep) return FinishPart();
        return false;
    }
};
// Simple collecting sink (bounded by Arc477Sink::limit).
struct Arc477CollectSink : Arc477Sink {
    std::string data;
    bool Write(const BYTE* buf, size_t len) override {
        data.append((const char*)buf, len);
        return true;
    }
};
// GrepSink adapter so inflate/LZMA output can feed a plain text grep.
struct Arc477GrepSinkAdapter : Arc477Sink {
    GrepSink grep;
    Arc477GrepSinkAdapter(const std::wstring& n, const UltraGrepOpts& o)
        : grep(n, o, false) {}
    bool Write(const BYTE* buf, size_t len) override {
        return grep.Write(buf, len);
    }
};

// Incremental TAR parser sink (ustar, pax path/size, GNU longname).
// Used for .tar files (fed from disk) and .tgz/.tar.gz/.tar.xz (fed from
// the decompressor), so entry data is never held whole.
struct Arc477TarSink : Arc477Sink {
    std::wstring needle;
    UltraGrepOpts opts;
    std::string header;          // accumulating 512-byte block
    enum State { kHeader, kData, kPad } state = kHeader;
    ULONGLONG dataLeft = 0, padLeft = 0;
    std::wstring curName, nextName;   // nextName from pax/gnu longname
    ULONGLONG nextSize = ~0ULL;
    char curType = '0';
    GrepSink* grep = nullptr;
    bool found = false;
    int outLine = 0;
    std::wstring outSnippet, matchWhere;
    int zeroBlocks = 0;
    Arc477TarSink(const std::wstring& n, const UltraGrepOpts& o)
        : needle(n), opts(o) {}
    ~Arc477TarSink() { delete grep; }
    static ULONGLONG ParseOctal(const BYTE* p, size_t n) {
        if (n && (p[0] & 0x80)) {   // base-256
            ULONGLONG v = p[0] & 0x7F;
            for (size_t i = 1; i < n; ++i) v = (v << 8) | p[i];
            return v;
        }
        ULONGLONG v = 0;
        for (size_t i = 0; i < n; ++i) {
            if (p[i] >= '0' && p[i] <= '7') v = v * 8 + (p[i] - '0');
            else if (v || p[i] != ' ' && p[i] != 0) {
                if (p[i] == ' ' || p[i] == 0) break;
            }
        }
        return v;
    }
    static std::string FieldStr(const BYTE* p, size_t n) {
        size_t len = 0;
        while (len < n && p[len]) ++len;
        return std::string((const char*)p, len);
    }
    bool FinishEntry() {
        if (grep && grep->Finish()) {
            found = true;
            outLine = grep->Line();
            outSnippet = grep->Snippet();
            matchWhere = curName;
            return true;
        }
        delete grep;
        grep = nullptr;
        return false;
    }
    void ParseHeader() {
        const BYTE* h = (const BYTE*)header.data();
        bool allZero = true;
        for (int i = 0; i < 512; ++i) if (h[i]) { allZero = false; break; }
        if (allZero) {
            ++zeroBlocks;
            state = kHeader;
            dataLeft = 0;
            return;
        }
        zeroBlocks = 0;
        std::string name = FieldStr(h, 100);
        std::string prefix = FieldStr(h + 345, 155);
        if (!prefix.empty() &&
            (memcmp(h + 257, "ustar", 5) == 0))
            name = prefix + "/" + name;
        curName = nextName.empty() ? StFromUtf8(name) : nextName;
        ULONGLONG size = ParseOctal(h + 124, 12);
        if (nextSize != ~0ULL) size = nextSize;
        curType = (char)h[156];
        nextName.clear();
        nextSize = ~0ULL;
        dataLeft = size;
        padLeft = (512 - (size % 512)) % 512;
        bool regular = curType == '0' || curType == '\0' || curType == '7';
        bool meta = curType == 'x' || curType == 'g' || curType == 'L' ||
                    curType == 'K';
        delete grep;
        grep = nullptr;
        if (regular && UltraEntryTexty(curName, false))
            grep = new GrepSink(needle, opts, false);
        else if (meta)
            metaData.clear();
        state = dataLeft ? kData : (padLeft ? kPad : kHeader);
        if (!dataLeft && !padLeft && grep) FinishEntry();
    }
    std::string metaData;
    void ParseMeta() {
        if (curType == 'L') {
            std::string name = metaData.c_str();
            nextName = StFromUtf8(name);
        } else if (curType == 'x' || curType == 'g') {
            // pax records: "<len> key=value\n"
            size_t at = 0;
            while (at < metaData.size()) {
                size_t sp = metaData.find(' ', at);
                if (sp == std::string::npos) break;
                int recLen = atoi(metaData.c_str() + at);
                if (recLen <= 0 || at + (size_t)recLen > metaData.size()) break;
                std::string rec = metaData.substr(sp + 1, recLen - (sp - at) - 1);
                while (!rec.empty() && rec.back() == '\n') rec.pop_back();
                size_t eq = rec.find('=');
                if (eq != std::string::npos) {
                    std::string key = rec.substr(0, eq);
                    std::string val = rec.substr(eq + 1);
                    if (key == "path") nextName = StFromUtf8(val);
                    else if (key == "size")
                        nextSize = strtoull(val.c_str(), nullptr, 10);
                }
                at += (size_t)recLen;
            }
        }
        metaData.clear();
    }
    bool Write(const BYTE* buf, size_t len) override {
        size_t at = 0;
        while (at < len) {
            if (found) return false;
            if (state == kHeader) {
                size_t take = Fmt477Min(len - at, 512 - header.size());
                header.append((const char*)buf + at, take);
                at += take;
                if (header.size() == 512) {
                    ParseHeader();
                    header.clear();
                    if (found) return false;
                }
            } else if (state == kData) {
                size_t take = (size_t)Fmt477Min<ULONGLONG>(dataLeft, len - at);
                if (grep) {
                    if (!grep->Write(buf + at, take) && grep->Found()) {
                        found = true;
                        outLine = grep->Line();
                        outSnippet = grep->Snippet();
                        matchWhere = curName;
                        return false;
                    }
                } else if (curType == 'x' || curType == 'g' ||
                           curType == 'L' || curType == 'K') {
                    if (metaData.size() < 1024 * 1024)
                        metaData.append((const char*)buf + at, take);
                }
                at += take;
                dataLeft -= take;
                if (dataLeft == 0) {
                    if (curType == 'x' || curType == 'g' || curType == 'L' ||
                        curType == 'K')
                        ParseMeta();
                    else if (FinishEntry())
                        return false;
                    state = padLeft ? kPad : kHeader;
                }
            } else {   // kPad
                size_t take = (size_t)Fmt477Min<ULONGLONG>(padLeft, len - at);
                at += take;
                padLeft -= take;
                if (padLeft == 0) state = kHeader;
            }
        }
        return !found;
    }
    bool Finish() {
        if (found) return true;
        if (state == kData || grep) return FinishEntry();
        return false;
    }
};

// Feed a whole file through a sink in chunks (TAR).
static bool Arc477FeedFile(const std::wstring& path, Arc477Sink& sink) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN,
                           nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    std::vector<BYTE> buf(1 << 20);
    bool ok = true;
    for (;;) {
        DWORD rd = 0;
        if (!ReadFile(f, buf.data(), (DWORD)buf.size(), &rd, nullptr)) {
            ok = false;
            break;
        }
        if (rd == 0) break;
        if (!sink.Emit(buf.data(), rd)) break;
    }
    CloseHandle(f);
    return ok;
}

// BZIP2: whole file (capped like CAB/7z/XZ) through the clean-room
// decoder; concatenated streams and CRCs are handled inside.
static bool Arc477Bzip2(const std::wstring& path, Arc477Sink& sink) {
    std::string data;
    if (!ReadWholeFileCapped(path, data, 512 * 1024 * 1024)) return false;
    bool stopped = false;
    bool ok = Fmt478Bzip2Decode(
        (const uint8_t*)data.data(), data.size(),
        [&](const uint8_t* buf, size_t len) {
            return sink.Emit(buf, len);
        }, stopped);
    return ok || stopped;
}

// GZIP: multi-member. The streaming inflater does not report exact input
// consumption, so member boundaries are located by validating candidate
// ends (EOF, or a following 1F 8B 08 header) against the member trailer
// CRC32/ISIZE after inflating. Files up to 512 MB take this path; larger
// files fall back to streaming the first member only (documented limit).
static bool Arc477GzipMemberHeader(const std::string& data, size_t at,
                                   size_t& dataStart,
                                   std::wstring& innerName) {
    const BYTE* d = (const BYTE*)data.data();
    if (at + 18 > data.size() || d[at] != 0x1F || d[at + 1] != 0x8B ||
        d[at + 2] != 8)
        return false;
    BYTE flg = d[at + 3];
    size_t p = at + 10;
    if (flg & 0x04) {   // FEXTRA
        if (p + 2 > data.size()) return false;
        size_t xlen = Fmt477Rd16(d + p);
        p += 2 + xlen;
    }
    if (flg & 0x08) {   // FNAME
        size_t start = p;
        while (p < data.size() && d[p]) ++p;
        if (p >= data.size()) return false;
        innerName = StFromUtf8(
            std::string((const char*)d + start, p - start));
        ++p;
    }
    if (flg & 0x10) {   // FCOMMENT
        while (p < data.size() && d[p]) ++p;
        if (p >= data.size()) return false;
        ++p;
    }
    if (flg & 0x02) p += 2;   // FHCRC
    if (p > data.size()) return false;
    dataStart = p;
    return true;
}
static bool Arc477Gzip(const std::wstring& path, Arc477Sink& sink,
                       std::wstring& innerName) {
    std::string data;
    if (ReadWholeFileCapped(path, data, 512 * 1024 * 1024)) {
        const BYTE* d = (const BYTE*)data.data();
        size_t at = 0;
        bool anyMember = false;
        while (at < data.size()) {
            size_t dataStart = 0;
            std::wstring memberName;
            if (!Arc477GzipMemberHeader(data, at, dataStart, memberName))
                break;
            // Candidate member ends: EOF first (single-member common
            // case), then each following gzip magic. A candidate is
            // accepted only if inflate succeeds and the trailer
            // CRC32/ISIZE match the inflated bytes.
            std::vector<size_t> candidates;
            candidates.push_back(data.size());
            for (size_t q = dataStart + 8; q + 3 <= data.size() &&
                                          candidates.size() < 65; ++q) {
                if (d[q] == 0x1F && d[q + 1] == 0x8B && d[q + 2] == 8)
                    candidates.push_back(q);
            }
            bool memberOk = false;
            for (size_t cand : candidates) {
                if (cand < dataStart + 8) continue;
                size_t deflateLen = cand - 8 - dataStart;
                uint32_t crc = Fmt477Rd32(d + cand - 8);
                uint32_t isize = Fmt477Rd32(d + cand - 4);
                if (Fmt477RatioBomb(deflateLen, isize)) continue;
                ULONGLONG remaining = sink.limit > sink.total
                                          ? sink.limit - sink.total
                                          : 0;
                size_t cap = (size_t)Fmt477Min<ULONGLONG>(
                    remaining, 1024ULL * 1024 * 1024);
                std::string out;
                if (!InflateRaw(d + dataStart, deflateLen, out, cap))
                    continue;
                if ((uint32_t)out.size() != isize) continue;
                if ((Fmt477Crc32((const BYTE*)out.data(), out.size()) ^
                     0xFFFFFFFFu) != crc)
                    continue;
                if (!memberName.empty()) innerName = memberName;
                anyMember = true;
                memberOk = true;
                at = cand;
                if (!out.empty() &&
                    !sink.Emit((const BYTE*)out.data(), out.size()))
                    return true;   // sink stopped (hit / limit)
                break;
            }
            if (!memberOk) break;
        }
        return anyMember;
    }
    // >512 MB fallback: stream the first member only.
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE |
                               FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING,
                           FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER fileSize = {};
    GetFileSizeEx(f, &fileSize);
    BYTE hdr[10];
    DWORD rd = 0;
    if (!ReadFile(f, hdr, 10, &rd, nullptr) || rd < 10 || hdr[0] != 0x1F ||
        hdr[1] != 0x8B || hdr[2] != 8) {
        CloseHandle(f);
        return false;
    }
    BYTE flg = hdr[3];
    auto readByte = [&]() -> int {
        BYTE b = 0;
        DWORD r = 0;
        if (!ReadFile(f, &b, 1, &r, nullptr) || r != 1) return -1;
        return b;
    };
    if (flg & 0x04) {
        int lo = readByte(), hi = readByte();
        if (lo < 0 || hi < 0) { CloseHandle(f); return false; }
        LARGE_INTEGER skip = {};
        skip.QuadPart = lo | (hi << 8);
        SetFilePointerEx(f, skip, nullptr, FILE_CURRENT);
    }
    if (flg & 0x08) {
        std::string name;
        int b;
        while ((b = readByte()) > 0) name.push_back((char)b);
        innerName = StFromUtf8(name);
    }
    if (flg & 0x10) {
        int b;
        while ((b = readByte()) > 0) {}
    }
    if (flg & 0x02) { readByte(); readByte(); }
    LARGE_INTEGER cur = {};
    SetFilePointerEx(f, cur, &cur, FILE_CURRENT);
    ULONGLONG compLeft = fileSize.QuadPart > cur.QuadPart
                             ? (ULONGLONG)(fileSize.QuadPart - cur.QuadPart)
                             : 0;
    struct SinkAdapter : InflateSink {
        Arc477Sink& inner;
        explicit SinkAdapter(Arc477Sink& s) : inner(s) {}
        bool Write(const BYTE* buf, size_t len) override {
            return inner.Emit(buf, len);
        }
    } adapter(sink);
    FileBoundedSource src(f, compLeft);
    ULONGLONG produced = 0;
    int r = InflateStreamRaw(src, adapter, sink.limit, &produced);
    CloseHandle(f);
    return r >= 0;
}

// ---- CAB ----
static bool Arc477Cab(const std::wstring& path, const std::wstring& needle,
                      const UltraGrepOpts& opts, int& outLine,
                      std::wstring& outSnippet, std::wstring& matchWhere) {
    std::string data;
    if (!ReadWholeFileCapped(path, data, 512 * 1024 * 1024)) return false;
    const BYTE* d = (const BYTE*)data.data();
    if (data.size() < 36 || memcmp(d, "MSCF", 4) != 0) return false;
    uint32_t coffFiles = Fmt477Rd32(d + 16);
    uint16_t cFolders = Fmt477Rd16(d + 26);
    uint16_t cFiles = Fmt477Rd16(d + 28);
    uint16_t flags = Fmt477Rd16(d + 30);
    size_t at = 36;
    uint16_t cbCFHeader = 0, cbCFFolder = 0, cbCFData = 0;
    if (flags & 0x0004) {
        if (at + 4 > data.size()) return false;
        cbCFHeader = Fmt477Rd16(d + at);
        cbCFFolder = d[at + 2];
        cbCFData = d[at + 3];
        at += 4 + cbCFHeader;
    }
    auto skipZ = [&]() {
        while (at < data.size() && d[at]) ++at;
        ++at;
    };
    if (flags & 0x0001) { skipZ(); skipZ(); }   // prev cabinet/disk
    if (flags & 0x0002) { skipZ(); skipZ(); }   // next cabinet/disk
    struct Folder { uint32_t coff; uint16_t cData; uint16_t type; };
    std::vector<Folder> folders;
    for (int i = 0; i < cFolders; ++i) {
        if (at + 8 > data.size()) return false;
        folders.push_back({ Fmt477Rd32(d + at), Fmt477Rd16(d + at + 4),
                            Fmt477Rd16(d + at + 6) });
        at += 8 + cbCFFolder;
    }
    struct FileEnt {
        uint32_t size, uoff;
        uint16_t folder;
        std::wstring name;
    };
    std::vector<FileEnt> files;
    at = coffFiles;
    for (int i = 0; i < cFiles; ++i) {
        if (at + 16 > data.size()) return false;
        FileEnt fe;
        fe.size = Fmt477Rd32(d + at);
        fe.uoff = Fmt477Rd32(d + at + 4);
        fe.folder = Fmt477Rd16(d + at + 8);
        uint16_t attribs = Fmt477Rd16(d + at + 14);
        at += 16;
        size_t nameStart = at;
        while (at < data.size() && d[at]) ++at;
        std::string rawName((const char*)d + nameStart, at - nameStart);
        ++at;
        fe.name = (attribs & 0x80) ? StFromUtf8(rawName)
                                   : Ofc477AnsiToWide(
                                         (const BYTE*)rawName.data(),
                                         rawName.size());
        files.push_back(std::move(fe));
    }
    ULONGLONG extractedTotal = 0;
    for (size_t fi = 0; fi < folders.size(); ++fi) {
        const Folder& folder = folders[fi];
        int compression = folder.type & 0x1F;
        int lzxWindowBits = (folder.type >> 8) & 0x1F;
        if (compression != 0 && compression != 1 && compression != 2 &&
            compression != 3)
            continue;
        if (compression == 3 && (lzxWindowBits < 15 || lzxWindowBits > 21))
            continue;
        if (compression == 2 && (lzxWindowBits < 10 || lzxWindowBits > 21))
            continue;   // Quantum window bits 10..21
        // Parts in this folder, ordered by uncompressed offset.
        std::vector<const FileEnt*> mine;
        for (auto& fe : files)
            if (fe.folder == fi) mine.push_back(&fe);
        if (mine.empty()) continue;
        std::sort(mine.begin(), mine.end(),
                  [](const FileEnt* a, const FileEnt* b) {
                      return a->uoff < b->uoff;
                  });
        bool anyTexty = false;
        for (auto* fe : mine)
            if (UltraEntryTexty(fe->name, false)) anyTexty = true;
        if (!anyTexty) continue;
        Arc477FolderSink sink(needle, opts);
        ULONGLONG cursor = 0;
        for (auto* fe : mine) {
            if (fe->uoff > cursor) {
                sink.parts.push_back({ L"", fe->uoff - cursor, false });
                cursor = fe->uoff;
            }
            sink.parts.push_back(
                { fe->name, fe->size, UltraEntryTexty(fe->name, false) });
            cursor = fe->uoff + fe->size;
        }
        sink.limit = kFmt477MaxExtracted - extractedTotal;
        sink.Begin();
        size_t datAt = folder.coff;
        std::string history;   // MSZIP dictionary (previous 32 KB)
        Fmt478Lzx lzx;
        if (compression == 3) lzx.Reset(lzxWindowBits, true);
        bool folderOk = true;
        if (compression == 2) {
            // Quantum (4.82.0): arithmetic coder restarts per CFDATA
            // block, models/window persist — decode whole folder.
            std::vector<Quantum482Block> qblocks;
            ULONGLONG qTotal = 0;
            size_t qAt = folder.coff;
            for (int blk = 0; blk < folder.cData && folderOk; ++blk) {
                if (qAt + 8 > data.size()) { folderOk = false; break; }
                uint16_t cbData = Fmt477Rd16(d + qAt + 4);
                uint16_t cbUncomp = Fmt477Rd16(d + qAt + 6);
                size_t payload = qAt + 8 + cbCFData;
                if (payload + cbData > data.size()) { folderOk = false; break; }
                qblocks.push_back({ d + payload, cbData, cbUncomp });
                qTotal += cbUncomp;
                qAt = payload + cbData;
            }
            std::vector<unsigned char> qout;
            if (folderOk && qTotal <= sink.limit &&
                Quantum482DecodeBlocks(lzxWindowBits, qblocks, qout, qTotal))
                sink.Emit(qout.data(), qout.size());
            else folderOk = false;
        }
        for (int blk = 0; compression != 2 && blk < folder.cData; ++blk) {
            if (datAt + 8 > data.size()) { folderOk = false; break; }
            uint16_t cbData = Fmt477Rd16(d + datAt + 4);
            uint16_t cbUncomp = Fmt477Rd16(d + datAt + 6);
            size_t payload = datAt + 8 + cbCFData;
            if (payload + cbData > data.size()) { folderOk = false; break; }
            if (compression == 0) {
                if (!sink.Emit(d + payload, cbData)) break;
                history.append((const char*)d + payload, cbData);
            } else if (compression == 3) {
                // LZX: each CFDATA block is one frame (32 KB uncompressed
                // except the last); decoder state carries across frames.
                bool stopped = false;
                bool ok = lzx.DecodeFrame(
                    d + payload, cbData, cbUncomp,
                    [&](const uint8_t* buf, size_t len) {
                        return sink.Emit(buf, len);
                    }, stopped);
                if (!ok) { folderOk = false; break; }
                if (stopped) break;
            } else {
                // MSZIP: 'CK' + raw DEFLATE, up to 32 KB out per block.
                if (cbData < 2 || d[payload] != 'C' || d[payload + 1] != 'K') {
                    folderOk = false;
                    break;
                }
                std::string out;
                if (!Fmt477InflateRawDict(d + payload + 2, cbData - 2, history,
                                          out, 32768 + 1024)) {
                    folderOk = false;
                    break;
                }
                if (cbUncomp && out.size() != cbUncomp) {
                    // Tolerate: some writers pad; trust decoded bytes.
                }
                history += out;
                if (!sink.Emit((const BYTE*)out.data(), out.size())) break;
            }
            if (history.size() > 32768)
                history.erase(0, history.size() - 32768);
            datAt = payload + cbData;
            if (sink.found) break;
        }
        extractedTotal += sink.total;
        if (sink.found || (folderOk && sink.Finish())) {
            outLine = sink.outLine;
            outSnippet = sink.outSnippet;
            matchWhere = sink.matchWhere;
            return true;
        }
        if (extractedTotal >= kFmt477MaxExtracted) break;
    }
    return false;
}

// ---- RAR4 / RAR5 stored entries ----
static bool Arc477Rar(const std::wstring& path, const std::wstring& needle,
                      const UltraGrepOpts& opts, int& outLine,
                      std::wstring& outSnippet, std::wstring& matchWhere) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN,
                           nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER fileSize = {};
    GetFileSizeEx(f, &fileSize);
    BYTE sig[8];
    DWORD rd = 0;
    if (!ReadFile(f, sig, 8, &rd, nullptr) || rd < 7 ||
        memcmp(sig, "Rar!\x1A\x07", 6) != 0) {
        CloseHandle(f);
        return false;
    }
    bool rar5 = rd >= 8 && sig[6] == 0x01 && sig[7] == 0x00;
    ULONGLONG extractedTotal = 0;
    auto seekTo = [&](ULONGLONG pos) {
        LARGE_INTEGER p = {};
        p.QuadPart = (LONGLONG)pos;
        SetFilePointerEx(f, p, nullptr, FILE_BEGIN);
    };
    auto tell = [&]() -> ULONGLONG {
        LARGE_INTEGER cur = {};
        SetFilePointerEx(f, cur, &cur, FILE_CURRENT);
        return (ULONGLONG)cur.QuadPart;
    };
    // Grep a stored entry whose data starts at the current file position.
    auto grepStored = [&](ULONGLONG size, const std::wstring& name) -> bool {
        GrepSink sink(needle, opts, false);
        ULONGLONG left = size;
        std::vector<BYTE> buf(1 << 20);
        while (left > 0) {
            DWORD want = (DWORD)Fmt477Min<ULONGLONG>(buf.size(), left);
            DWORD got = 0;
            if (!ReadFile(f, buf.data(), want, &got, nullptr) || got == 0)
                break;
            left -= got;
            extractedTotal += got;
            if (extractedTotal > kFmt477MaxExtracted) return false;
            if (!sink.Write(buf.data(), got)) break;
        }
        if (sink.Finish()) {
            outLine = sink.Line();
            outSnippet = sink.Snippet();
            matchWhere = name;
            return true;
        }
        return false;
    };
    bool hit = false;
    if (!rar5) {
        seekTo(7);
        for (;;) {
            ULONGLONG blockStart = tell();
            BYTE hdr[7];
            if (!ReadFile(f, hdr, 7, &rd, nullptr) || rd < 7) break;
            uint8_t type = hdr[2];
            uint16_t flags = Fmt477Rd16(hdr + 3);
            uint16_t headSize = Fmt477Rd16(hdr + 5);
            if (headSize < 7) break;
            ULONGLONG addSize = 0;
            if (flags & 0x8000) {
                BYTE b[4];
                if (!ReadFile(f, b, 4, &rd, nullptr) || rd < 4) break;
                addSize = Fmt477Rd32(b);
            }
            if (type == 0x74) {   // file header
                BYTE fh[25];
                if (!ReadFile(f, fh, 25, &rd, nullptr) || rd < 25) break;
                ULONGLONG packSize = Fmt477Rd32(fh);
                ULONGLONG unpSize = Fmt477Rd32(fh + 4);
                uint8_t method = fh[18];
                uint16_t nameSize = Fmt477Rd16(fh + 19);
                size_t fixed = 7 + (flags & 0x8000 ? 4 : 0) + 25;
                if (flags & 0x0100) {   // high pack/unp sizes
                    BYTE b[8];
                    if (!ReadFile(f, b, 8, &rd, nullptr) || rd < 8) break;
                    packSize |= (ULONGLONG)Fmt477Rd32(b) << 32;
                    unpSize |= (ULONGLONG)Fmt477Rd32(b + 4) << 32;
                    fixed += 8;
                }
                std::string rawName(nameSize, '\0');
                if (nameSize &&
                    (!ReadFile(f, &rawName[0], nameSize, &rd, nullptr) ||
                     rd != nameSize))
                    break;
                bool isDir = (flags & 0xE000) == 0xE000;
                bool encrypted = (flags & 0x0004) != 0;
                std::wstring name;
                if (flags & 0x0200) {
                    // Unicode name: ANSI part, NUL, encoded part. Decode
                    // the encoded form (RAR's byte-wise UTF-16 packing).
                    size_t nul = rawName.find('\0');
                    std::string ansi = nul == std::string::npos
                                           ? rawName
                                           : rawName.substr(0, nul);
                    name = Ofc477AnsiToWide((const BYTE*)ansi.data(),
                                            ansi.size());
                    if (nul != std::string::npos && nul + 1 < rawName.size()) {
                        std::wstring uni;
                        size_t i = nul + 1;
                        BYTE high = (BYTE)rawName[i++];
                        int flagBits = 0, flagByte = 0;
                        size_t ansiAt = 0;
                        bool okUni = true;
                        while (i < rawName.size()) {
                            if (flagBits == 0) {
                                flagByte = (BYTE)rawName[i++];
                                flagBits = 8;
                            }
                            flagBits -= 2;
                            int kind = (flagByte >> flagBits) & 3;
                            if (kind == 0) {
                                if (ansiAt >= ansi.size()) { okUni = false; break; }
                                uni.push_back((wchar_t)(BYTE)ansi[ansiAt++]);
                            } else if (kind == 1) {
                                if (i >= rawName.size()) { okUni = false; break; }
                                uni.push_back((wchar_t)((BYTE)rawName[i++] |
                                                        (high << 8)));
                            } else if (kind == 2) {
                                if (i + 1 >= rawName.size()) { okUni = false; break; }
                                uni.push_back((wchar_t)((BYTE)rawName[i] |
                                              ((BYTE)rawName[i + 1] << 8)));
                                i += 2;
                            } else {
                                if (i >= rawName.size()) { okUni = false; break; }
                                int len = (BYTE)rawName[i++];
                                for (int k = 0; k < len + 2; ++k) {
                                    if (ansiAt >= ansi.size()) { okUni = false; break; }
                                    uni.push_back((wchar_t)((BYTE)ansi[ansiAt++] |
                                                            (high << 8)));
                                }
                                if (!okUni) break;
                            }
                        }
                        if (okUni && !uni.empty()) name = uni;
                    }
                } else {
                    name = Ofc477AnsiToWide((const BYTE*)rawName.data(),
                                            rawName.size());
                }
                ULONGLONG dataStart = blockStart + headSize;
                if (!isDir && !encrypted && method == 0x30 &&
                    UltraEntryTexty(name, false) &&
                    !Fmt477RatioBomb(packSize, unpSize)) {
                    seekTo(dataStart);
                    if (grepStored(Fmt477Min(packSize, unpSize), name)) {
                        hit = true;
                        break;
                    }
                }
                seekTo(dataStart + packSize);
                if (dataStart + packSize >= (ULONGLONG)fileSize.QuadPart) break;
            } else {
                if (type == 0x7B) break;   // end archive
                seekTo(blockStart + headSize + addSize);
                if (blockStart + headSize + addSize >=
                    (ULONGLONG)fileSize.QuadPart)
                    break;
            }
        }
    } else {
        // RAR5: vint-encoded headers.
        seekTo(8);
        auto readVint = [&](uint64_t& v) -> bool {
            v = 0;
            int shift = 0;
            for (;;) {
                BYTE b = 0;
                DWORD got = 0;
                if (!ReadFile(f, &b, 1, &got, nullptr) || got != 1)
                    return false;
                v |= (uint64_t)(b & 0x7F) << shift;
                shift += 7;
                if (!(b & 0x80)) return true;
                if (shift > 63) return false;
            }
        };
        for (;;) {
            ULONGLONG blockStart = tell();
            BYTE crc[4];
            if (!ReadFile(f, crc, 4, &rd, nullptr) || rd < 4) break;
            uint64_t headerSize = 0;
            if (!readVint(headerSize) || headerSize > 16 * 1024 * 1024) break;
            ULONGLONG headerStart = tell();
            uint64_t type = 0, hflags = 0, extraSize = 0, dataSize = 0;
            if (!readVint(type) || !readVint(hflags)) break;
            if (hflags & 0x0001) { if (!readVint(extraSize)) break; }
            if (hflags & 0x0002) { if (!readVint(dataSize)) break; }
            if (type == 5) break;   // end of archive
            if (type == 2 || type == 3) {   // file / service
                uint64_t fileFlags = 0, unpSize = 0, attribs = 0;
                if (!readVint(fileFlags) || !readVint(unpSize) ||
                    !readVint(attribs))
                    break;
                if (fileFlags & 0x0002) {   // mtime u32
                    BYTE b[4];
                    if (!ReadFile(f, b, 4, &rd, nullptr) || rd < 4) break;
                }
                if (fileFlags & 0x0004) {   // crc u32
                    BYTE b[4];
                    if (!ReadFile(f, b, 4, &rd, nullptr) || rd < 4) break;
                }
                uint64_t compInfo = 0, hostOs = 0, nameLen = 0;
                if (!readVint(compInfo) || !readVint(hostOs) ||
                    !readVint(nameLen) || nameLen > 65536)
                    break;
                std::string rawName((size_t)nameLen, '\0');
                if (nameLen &&
                    (!ReadFile(f, &rawName[0], (DWORD)nameLen, &rd, nullptr) ||
                     rd != nameLen))
                    break;
                std::wstring name = StFromUtf8(rawName);
                int method = (int)((compInfo >> 7) & 7);
                bool isDir = (fileFlags & 0x0001) != 0;
                ULONGLONG dataStart = headerStart + headerSize;
                if (type == 2 && !isDir && method == 0 &&
                    UltraEntryTexty(name, false) &&
                    !Fmt477RatioBomb(dataSize, unpSize)) {
                    seekTo(dataStart);
                    if (grepStored(Fmt477Min<ULONGLONG>(dataSize, unpSize),
                                   name)) {
                        hit = true;
                        break;
                    }
                }
                seekTo(dataStart + dataSize);
                if (dataStart + dataSize >= (ULONGLONG)fileSize.QuadPart) break;
            } else {
                seekTo(headerStart + headerSize + dataSize);
                if (headerStart + headerSize + dataSize >=
                    (ULONGLONG)fileSize.QuadPart)
                    break;
            }
            (void)blockStart;
            (void)extraSize;
        }
    }
    CloseHandle(f);
    return hit;
}

// ---- 7z ----
struct Arc4777zReader {
    const BYTE* d;
    size_t len, at = 0;
    bool error = false;
    BYTE Byte() {
        if (at >= len) { error = true; return 0; }
        return d[at++];
    }
    uint64_t Num() {   // 7z variable-length uint64
        BYTE first = Byte();
        uint64_t value = 0;
        BYTE mask = 0x80;
        for (int i = 0; i < 8; ++i) {
            if (!(first & mask)) {
                value |= (uint64_t)(first & (mask - 1)) << (8 * i);
                return value;
            }
            value |= (uint64_t)Byte() << (8 * i);
            mask >>= 1;
        }
        return value;
    }
    void Skip(size_t n) {
        if (at + n > len) { error = true; at = len; }
        else at += n;
    }
    bool BoolBits(std::vector<bool>& out, size_t count) {
        BYTE cur = 0;
        int mask = 0;
        for (size_t i = 0; i < count; ++i) {
            if (mask == 0) { cur = Byte(); mask = 0x80; }
            out.push_back((cur & mask) != 0);
            mask >>= 1;
        }
        return !error;
    }
};
struct Arc4777zCoder {
    std::vector<BYTE> id;
    uint64_t numIn = 1, numOut = 1;
    std::vector<BYTE> props;
};
struct Arc4777zFolder {
    std::vector<Arc4777zCoder> coders;
    std::vector<uint64_t> unpackSizes;   // per coder output stream
    uint64_t packedSize = 0;
    uint64_t totalIn = 0, totalOut = 0;
    std::vector<std::pair<uint64_t, uint64_t>> bindPairs;
    std::vector<uint64_t> packedStreamIdx;
    uint64_t UnpackSize() const {
        // The folder's output is the one output stream not bound as input.
        std::vector<bool> bound(totalOut, false);
        for (auto& bp : bindPairs)
            if (bp.second < totalOut) bound[(size_t)bp.second] = true;
        for (uint64_t i = 0; i < totalOut && i < unpackSizes.size(); ++i)
            if (!bound[(size_t)i]) return unpackSizes[(size_t)i];
        return unpackSizes.empty() ? 0 : unpackSizes.back();
    }
};
struct Arc4777zStreams {
    uint64_t packPos = 0;
    std::vector<uint64_t> packSizes;
    std::vector<Arc4777zFolder> folders;
    std::vector<uint64_t> numUnpackStreams;   // per folder (default 1)
    std::vector<uint64_t> subSizes;           // per sub-stream, if present
    bool hasSubSizes = false;
};
static bool Arc4777zParseStreams(Arc4777zReader& r, Arc4777zStreams& out) {
    for (;;) {
        BYTE id = r.Byte();
        if (r.error) return false;
        if (id == 0x00) return true;   // kEnd
        if (id == 0x06) {              // kPackInfo
            out.packPos = r.Num();
            uint64_t numPack = r.Num();
            for (;;) {
                BYTE sub = r.Byte();
                if (sub == 0x00) break;
                if (sub == 0x09) {     // kSize
                    for (uint64_t i = 0; i < numPack; ++i)
                        out.packSizes.push_back(r.Num());
                } else if (sub == 0x0A) {   // kCRC
                    BYTE allDefined = r.Byte();
                    std::vector<bool> defined;
                    if (!allDefined) r.BoolBits(defined, (size_t)numPack);
                    for (uint64_t i = 0; i < numPack; ++i)
                        if (allDefined || defined[(size_t)i]) r.Skip(4);
                } else return false;
                if (r.error) return false;
            }
        } else if (id == 0x07) {       // kUnpackInfo
            if (r.Byte() != 0x0B) return false;   // kFolder
            uint64_t numFolders = r.Num();
            if (numFolders > 100000) return false;
            BYTE external = r.Byte();
            if (external != 0) return false;      // folders in packed data: rare
            for (uint64_t fi = 0; fi < numFolders; ++fi) {
                Arc4777zFolder folder;
                uint64_t numCoders = r.Num();
                if (numCoders == 0 || numCoders > 16) return false;
                for (uint64_t ci = 0; ci < numCoders; ++ci) {
                    Arc4777zCoder coder;
                    BYTE mainByte = r.Byte();
                    size_t idSize = mainByte & 0x0F;
                    for (size_t k = 0; k < idSize; ++k)
                        coder.id.push_back(r.Byte());
                    if (mainByte & 0x10) {
                        coder.numIn = r.Num();
                        coder.numOut = r.Num();
                    }
                    if (mainByte & 0x20) {
                        uint64_t propsSize = r.Num();
                        if (propsSize > 1024) return false;
                        for (uint64_t k = 0; k < propsSize; ++k)
                            coder.props.push_back(r.Byte());
                    }
                    folder.totalIn += coder.numIn;
                    folder.totalOut += coder.numOut;
                    folder.coders.push_back(std::move(coder));
                }
                uint64_t numBind = folder.totalOut - 1;
                for (uint64_t i = 0; i < numBind; ++i) {
                    uint64_t inIdx = r.Num();
                    uint64_t outIdx = r.Num();
                    folder.bindPairs.push_back({ inIdx, outIdx });
                }
                uint64_t numPacked = folder.totalIn - numBind;
                if (numPacked == 1) {
                    // Implicit: the one unbound input stream.
                    std::vector<bool> bound(folder.totalIn, false);
                    for (auto& bp : folder.bindPairs)
                        if (bp.first < folder.totalIn)
                            bound[(size_t)bp.first] = true;
                    for (uint64_t i = 0; i < folder.totalIn; ++i)
                        if (!bound[(size_t)i])
                            folder.packedStreamIdx.push_back(i);
                } else {
                    for (uint64_t i = 0; i < numPacked; ++i)
                        folder.packedStreamIdx.push_back(r.Num());
                }
                out.folders.push_back(std::move(folder));
            }
            if (r.Byte() != 0x0C) return false;   // kCodersUnpackSize
            for (auto& folder : out.folders)
                for (uint64_t i = 0; i < folder.totalOut; ++i)
                    folder.unpackSizes.push_back(r.Num());
            for (;;) {
                BYTE sub = r.Byte();
                if (sub == 0x00) break;
                if (sub == 0x0A) {   // kCRC (folder digests)
                    BYTE allDefined = r.Byte();
                    std::vector<bool> defined;
                    if (!allDefined)
                        r.BoolBits(defined, out.folders.size());
                    for (size_t i = 0; i < out.folders.size(); ++i)
                        if (allDefined || defined[i]) r.Skip(4);
                } else return false;
                if (r.error) return false;
            }
        } else if (id == 0x08) {       // kSubStreamsInfo
            out.numUnpackStreams.assign(out.folders.size(), 1);
            for (;;) {
                BYTE sub = r.Byte();
                if (sub == 0x00) break;
                if (sub == 0x0D) {     // kNumUnpackStream
                    for (size_t i = 0; i < out.folders.size(); ++i)
                        out.numUnpackStreams[i] = r.Num();
                } else if (sub == 0x09) {   // kSize: all but last per folder
                    out.hasSubSizes = true;
                    for (size_t i = 0; i < out.folders.size(); ++i)
                        for (uint64_t k = 1; k < out.numUnpackStreams[i]; ++k)
                            out.subSizes.push_back(r.Num());
                } else if (sub == 0x0A) {   // kCRC
                    uint64_t total = 0;
                    for (uint64_t n : out.numUnpackStreams) total += n;
                    BYTE allDefined = r.Byte();
                    std::vector<bool> defined;
                    if (!allDefined) r.BoolBits(defined, (size_t)total);
                    for (uint64_t i = 0; i < total; ++i)
                        if (allDefined || defined[(size_t)i]) r.Skip(4);
                } else return false;
                if (r.error) return false;
            }
        } else {
            return false;
        }
        if (r.error) return false;
    }
}
// Decode one 7z coder. Inputs are the coder's input streams in order
// (BCJ2 has four; everything else here has one). Output goes to `target`.
// `password` is the UTF-8 archive password for 7zAES.
static bool Arc4777zDecodeCoder(
        const Arc4777zCoder& coder,
        const std::vector<std::pair<const BYTE*, size_t>>& inputs,
        uint64_t outSize, Arc477Sink& target,
        const std::string& password) {
    auto idIs = [&](std::initializer_list<BYTE> id) {
        return coder.id.size() == id.size() &&
               memcmp(coder.id.data(), id.begin(), id.size()) == 0;
    };
    if (inputs.empty()) return false;
    const BYTE* in = inputs[0].first;
    size_t inLen = inputs[0].second;
    if (idIs({ 0x00 })) {   // Copy
        return target.Emit(in, inLen) || target.overLimit;
    }
    if (idIs({ 0x03, 0x01, 0x01 })) {   // LZMA
        if (coder.props.size() < 5) return false;
        Arc477Lzma lzma;
        uint32_t dict = Fmt477Rd32(coder.props.data() + 1);
        if (!lzma.SetPropsByte(coder.props[0], dict)) return false;
        lzma.ResetState();
        lzma.ResetDict();
        lzma.sink = &target;
        return lzma.DecodeChunk(in, inLen, outSize);
    }
    if (idIs({ 0x21 })) {   // LZMA2
        if (coder.props.empty()) return false;
        BYTE p = coder.props[0];
        uint32_t dict;
        if (p == 40) dict = 0xFFFFFFFFu;
        else if (p > 40) return false;
        else dict = (2u | (p & 1)) << (p / 2 + 11);
        Arc477Lzma lzma;
        if (!lzma.SetProps(3, 0, 2, dict)) return false;
        lzma.ResetState();
        lzma.ResetDict();
        lzma.sink = &target;
        return lzma.DecodeLzma2(in, inLen);
    }
    if (idIs({ 0x03 })) {   // Delta
        if (coder.props.empty()) return false;
        int delta = coder.props[0] + 1;
        std::vector<BYTE> state(delta, 0);
        std::string out;
        out.resize(inLen);
        for (size_t i = 0; i < inLen; ++i) {
            BYTE v = (BYTE)(in[i] + state[i % delta]);
            out[i] = (char)v;
            state[i % delta] = v;
        }
        return target.Emit((const BYTE*)out.data(), out.size());
    }
    if (idIs({ 0x04, 0x01, 0x08 })) {   // Deflate
        std::string out;
        size_t cap = outSize ? (size_t)Fmt477Min<uint64_t>(
                                   outSize, 512ULL * 1024 * 1024)
                             : 512 * 1024 * 1024;
        if (!InflateRaw(in, inLen, out, cap)) return false;
        return target.Emit((const BYTE*)out.data(), out.size());
    }
    if (idIs({ 0x04, 0x02, 0x02 })) {   // BZip2
        bool stopped = false;
        bool ok = Fmt478Bzip2Decode(
            in, inLen,
            [&](const uint8_t* buf, size_t len) {
                return target.Emit(buf, len);
            }, stopped);
        return ok || stopped;
    }
    if (idIs({ 0x03, 0x03, 0x01, 0x03 })) {   // BCJ x86
        uint32_t startPos = 0;
        if (coder.props.size() >= 4)
            startPos = Fmt477Rd32(coder.props.data());
        std::string out((const char*)in, inLen);
        Fmt478BcjX86Decode((uint8_t*)out.data(), out.size(), startPos,
                           false);
        return target.Emit((const BYTE*)out.data(), out.size());
    }
    if (idIs({ 0x03, 0x03, 0x01, 0x1B })) {   // BCJ2
        if (inputs.size() != 4) return false;
        bool stopped = false;
        bool ok = Fmt478Bcj2Decode(
            inputs[0].first, inputs[0].second,
            inputs[1].first, inputs[1].second,
            inputs[2].first, inputs[2].second,
            inputs[3].first, inputs[3].second, outSize,
            [&](const uint8_t* buf, size_t len) {
                return target.Emit(buf, len);
            }, stopped);
        return ok || stopped;
    }
    if (idIs({ 0x06, 0xF1, 0x07, 0x01 })) {   // 7zAES
        Fmt4787zAesProps props;
        if (!Fmt4787zAesParseProps(coder.props, props)) return false;
        // Password as UTF-16LE without BOM/terminator.
        std::wstring wide = StFromUtf8(password);
        std::string pw16;
        for (wchar_t wc : wide) {
            pw16.push_back((char)(wc & 0xFF));
            pw16.push_back((char)((wc >> 8) & 0xFF));
        }
        std::string key = Fmt4787zAesKey(pw16, props);
        std::string plain;
        if (!Fmt478AesCbcDecrypt(key, props.iv, in, inLen, false, plain))
            return false;
        if (outSize && plain.size() > outSize) plain.resize((size_t)outSize);
        return target.Emit((const BYTE*)plain.data(), plain.size());
    }
    // PPMd (03 04 01) and anything else: unsupported, skip folder honestly.
    return false;
}
// Decode one 7z folder as a coder graph: packed input streams (sizes in
// packedStreamIdx order) feed coders, bind pairs connect coder outputs to
// other coders' inputs, and the one unbound output goes to the sink.
// This covers linear chains (LZMA2+BCJ, 7zAES+LZMA2, ...) and BCJ2's
// four-input shape. Intermediate streams are collected (512 MB cap each).
// When the folder contains 7zAES, password candidates from the registry
// (ArchivePassword, then SearchPassword) are tried in turn; output is
// buffered so a wrong password cannot pollute the grep sink.
static bool Arc4777zDecodeFolder(const Arc4777zFolder& folder,
                                 const BYTE* packed,
                                 const std::vector<uint64_t>& packedSizes,
                                 Arc477Sink& sink) {
    bool hasAes = false;
    for (auto& coder : folder.coders)
        if (coder.id.size() == 4 && coder.id[0] == 0x06 &&
            coder.id[1] == 0xF1 && coder.id[2] == 0x07 &&
            coder.id[3] == 0x01)
            hasAes = true;
    std::vector<std::string> passwords =
        hasAes ? Fmt478PasswordCandidates(false, "")
               : std::vector<std::string>{ "" };
    for (const std::string& password : passwords) {
        // Stream index -> coder index, and per-coder stream bases.
        std::vector<size_t> inCoder, outCoder, inBase, outBase;
        for (size_t i = 0; i < folder.coders.size(); ++i) {
            inBase.push_back(inCoder.size());
            outBase.push_back(outCoder.size());
            for (uint64_t k = 0; k < folder.coders[i].numIn; ++k)
                inCoder.push_back(i);
            for (uint64_t k = 0; k < folder.coders[i].numOut; ++k)
                outCoder.push_back(i);
        }
        if (inCoder.size() != folder.totalIn ||
            outCoder.size() != folder.totalOut)
            return false;
        // Input stream sources: packed blob slices or coder outputs.
        struct Source {
            bool ready = false;
            bool isPacked = false;
            const BYTE* ptr = nullptr;
            size_t len = 0;
            std::string owned;   // coder output feeding this input
        };
        std::vector<Source> inputs(folder.totalIn);
        size_t packedAt = 0;
        for (size_t k = 0; k < folder.packedStreamIdx.size(); ++k) {
            uint64_t idx = folder.packedStreamIdx[k];
            uint64_t size = k < packedSizes.size() ? packedSizes[k] : 0;
            if (idx >= inputs.size()) return false;
            inputs[(size_t)idx].ready = true;
            inputs[(size_t)idx].isPacked = true;
            inputs[(size_t)idx].ptr = packed + packedAt;
            inputs[(size_t)idx].len = (size_t)size;
            packedAt += (size_t)size;
        }
        // Bound inputs wait for their producer coder.
        std::vector<int> inputProducer(folder.totalIn, -1);
        std::vector<bool> outputBound(folder.totalOut, false);
        for (auto& bp : folder.bindPairs) {
            if (bp.first >= folder.totalIn || bp.second >= folder.totalOut)
                return false;
            inputProducer[(size_t)bp.first] =
                (int)outCoder[(size_t)bp.second];
            outputBound[(size_t)bp.second] = true;
        }
        // Buffer final output when trying passwords.
        Arc477CollectSink buffered;
        buffered.limit = 512ULL * 1024 * 1024;
        Arc477Sink& finalSink = hasAes ? (Arc477Sink&)buffered : sink;
        std::vector<bool> coderDone(folder.coders.size(), false);
        size_t doneCount = 0;
        bool failed = false;
        while (doneCount < folder.coders.size() && !failed) {
            bool progressed = false;
            for (size_t ci = 0; ci < folder.coders.size() && !failed;
                 ++ci) {
                if (coderDone[ci]) continue;
                const Arc4777zCoder& coder = folder.coders[ci];
                std::vector<std::pair<const BYTE*, size_t>> coderInputs;
                bool ready = true;
                for (uint64_t k = 0; k < coder.numIn; ++k) {
                    Source& src = inputs[inBase[ci] + (size_t)k];
                    if (!src.ready) { ready = false; break; }
                    coderInputs.push_back(
                        src.isPacked
                            ? std::make_pair(src.ptr, src.len)
                            : std::make_pair(
                                  (const BYTE*)src.owned.data(),
                                  src.owned.size()));
                }
                if (!ready) continue;
                if (coder.numOut != 1) { failed = true; break; }
                uint64_t outStream = outBase[ci];
                uint64_t outSize = outStream < folder.unpackSizes.size()
                                       ? folder.unpackSizes[(size_t)outStream]
                                       : 0;
                bool isFinal = !outputBound[(size_t)outStream];
                Arc477CollectSink collect;
                collect.limit = 512ULL * 1024 * 1024;
                Arc477Sink& target =
                    isFinal ? finalSink : (Arc477Sink&)collect;
                if (!Arc4777zDecodeCoder(coder, coderInputs, outSize,
                                         target, password) &&
                    !target.overLimit) {
                    failed = true;
                    break;
                }
                if (target.overLimit) return false;
                coderDone[ci] = true;
                ++doneCount;
                progressed = true;
                if (!isFinal) {
                    // Hand the collected output to bound input(s).
                    for (auto& bp : folder.bindPairs) {
                        if (bp.second != outStream) continue;
                        Source& dst = inputs[(size_t)bp.first];
                        dst.owned = collect.data;
                        dst.ready = true;
                        dst.isPacked = false;
                    }
                }
            }
            if (!progressed) failed = true;
        }
        if (failed) continue;   // try next password candidate
        if (hasAes) {
            if (!buffered.data.empty() &&
                !sink.Emit((const BYTE*)buffered.data.data(),
                           buffered.data.size()) &&
                sink.overLimit)
                return false;
        }
        return true;
    }
    return false;
}
struct Arc4777zFile {
    std::wstring name;
    bool hasStream = true;
    bool isDir = false;
};
static bool Arc4777z(const std::wstring& path, const std::wstring& needle,
                     const UltraGrepOpts& opts, int& outLine,
                     std::wstring& outSnippet, std::wstring& matchWhere) {
    std::string data;
    if (!ReadWholeFileCapped(path, data, 512 * 1024 * 1024)) return false;
    const BYTE* d = (const BYTE*)data.data();
    static const BYTE kSig[6] = { '7', 'z', 0xBC, 0xAF, 0x27, 0x1C };
    if (data.size() < 32 || memcmp(d, kSig, 6) != 0) return false;
    uint64_t nextHeaderOff = Fmt477Rd64(d + 12);
    uint64_t nextHeaderSize = Fmt477Rd64(d + 20);
    size_t headerAt = 32 + (size_t)nextHeaderOff;
    if (headerAt + nextHeaderSize > data.size() || nextHeaderSize == 0)
        return false;
    std::string header(data, headerAt, (size_t)nextHeaderSize);
    // Unwrap encoded headers (header itself packed in a folder).
    for (int depth = 0; depth < 3; ++depth) {
        Arc4777zReader r{ (const BYTE*)header.data(), header.size() };
        BYTE id = r.Byte();
        if (id != 0x17) break;   // not kEncodedHeader
        Arc4777zStreams streams;
        if (!Arc4777zParseStreams(r, streams)) return false;
        if (streams.folders.size() != 1 || streams.packSizes.empty())
            return false;
        size_t packedAt = 32 + (size_t)streams.packPos;
        size_t packedLen = 0;
        for (uint64_t ps : streams.packSizes) packedLen += (size_t)ps;
        if (packedAt + packedLen > data.size()) return false;
        Arc477CollectSink collect;
        collect.limit = 256ULL * 1024 * 1024;
        if (!Arc4777zDecodeFolder(streams.folders[0], d + packedAt,
                                  streams.packSizes, collect))
            return false;
        header = std::move(collect.data);
    }
    Arc4777zReader r{ (const BYTE*)header.data(), header.size() };
    if (r.Byte() != 0x01) return false;   // kHeader
    Arc4777zStreams streams;
    std::vector<Arc4777zFile> files;
    for (;;) {
        BYTE id = r.Byte();
        if (r.error) return false;
        if (id == 0x00) break;
        if (id == 0x04) {   // kMainStreamsInfo
            if (!Arc4777zParseStreams(r, streams)) return false;
        } else if (id == 0x05) {   // kFilesInfo
            uint64_t numFiles = r.Num();
            if (numFiles > 1000000) return false;
            files.assign((size_t)numFiles, Arc4777zFile());
            for (;;) {
                BYTE prop = r.Byte();
                if (r.error) return false;
                if (prop == 0x00) break;
                uint64_t propSize = r.Num();
                size_t propEnd = r.at + (size_t)propSize;
                if (propEnd > header.size()) return false;
                if (prop == 0x11) {   // kName
                    BYTE external = r.Byte();
                    if (external != 0) return false;
                    for (uint64_t i = 0; i < numFiles; ++i) {
                        std::wstring name;
                        for (;;) {
                            if (r.at + 2 > header.size()) return false;
                            wchar_t wc = (wchar_t)Fmt477Rd16(
                                (const BYTE*)header.data() + r.at);
                            r.at += 2;
                            if (!wc) break;
                            name.push_back(wc);
                        }
                        files[(size_t)i].name = name;
                    }
                } else if (prop == 0x0E) {   // kEmptyStream
                    std::vector<bool> bits;
                    r.BoolBits(bits, (size_t)numFiles);
                    for (uint64_t i = 0; i < numFiles; ++i)
                        files[(size_t)i].hasStream = !bits[(size_t)i];
                } else if (prop == 0x0F) {   // kEmptyFile
                    size_t count = 0;
                    for (auto& f : files) if (!f.hasStream) ++count;
                    std::vector<bool> bits;
                    r.BoolBits(bits, count);
                    size_t k = 0;
                    for (auto& f : files)
                        if (!f.hasStream) f.isDir = !bits[k++];
                } else if (prop == 0x15) {   // kWinAttrib
                    BYTE allDefined = r.Byte();
                    std::vector<bool> defined;
                    if (!allDefined) r.BoolBits(defined, (size_t)numFiles);
                    for (uint64_t i = 0; i < numFiles; ++i) {
                        if (allDefined || defined[(size_t)i]) {
                            uint32_t attr = 0;
                            if (r.at + 4 <= header.size())
                                attr = Fmt477Rd32(
                                    (const BYTE*)header.data() + r.at);
                            r.Skip(4);
                            if (attr & 0x10) files[(size_t)i].isDir = true;
                        }
                    }
                }
                r.at = propEnd;
                r.error = false;
            }
        } else {
            return false;
        }
    }
    // Map files with streams onto folders/sub-streams in order.
    std::vector<size_t> streamFiles;
    for (size_t i = 0; i < files.size(); ++i)
        if (files[i].hasStream && !files[i].isDir) streamFiles.push_back(i);
    if (streams.numUnpackStreams.empty())
        streams.numUnpackStreams.assign(streams.folders.size(), 1);
    size_t packIdx = 0;
    size_t fileIdx = 0;
    size_t subSizeIdx = 0;
    ULONGLONG extractedTotal = 0;
    for (size_t fi = 0; fi < streams.folders.size(); ++fi) {
        Arc4777zFolder& folder = streams.folders[fi];
        uint64_t numSub = fi < streams.numUnpackStreams.size()
                              ? streams.numUnpackStreams[fi]
                              : 1;
        uint64_t folderPacked = 0;
        for (size_t k = 0; k < folder.packedStreamIdx.size(); ++k) {
            if (packIdx < streams.packSizes.size())
                folderPacked += streams.packSizes[packIdx++];
        }
        folder.packedSize = folderPacked;
        // This folder's files and their unpack sizes.
        struct PartInfo { size_t file; uint64_t size; };
        std::vector<PartInfo> parts;
        uint64_t folderUnpack = folder.UnpackSize();
        uint64_t assigned = 0;
        for (uint64_t s = 0; s < numSub; ++s) {
            if (fileIdx >= streamFiles.size()) break;
            uint64_t size;
            if (s + 1 < numSub && streams.hasSubSizes &&
                subSizeIdx < streams.subSizes.size()) {
                size = streams.subSizes[subSizeIdx++];
            } else if (s + 1 == numSub) {
                size = folderUnpack >= assigned ? folderUnpack - assigned : 0;
            } else {
                size = ~0ULL;   // unknown split: rest of folder
            }
            assigned += size == ~0ULL ? 0 : size;
            parts.push_back({ streamFiles[fileIdx++], size });
            if (size == ~0ULL) break;
        }
        size_t packedAt;
        // Packed data offset from cumulative packed sizes of prior folders:
        {
            uint64_t off = streams.packPos;
            size_t idx = 0;
            for (size_t k = 0; k < fi; ++k)
                for (size_t j = 0;
                     j < streams.folders[k].packedStreamIdx.size(); ++j)
                    if (idx < streams.packSizes.size())
                        off += streams.packSizes[idx++];
            packedAt = 32 + (size_t)off;
        }
        if (parts.empty()) continue;
        bool anyTexty = false;
        for (auto& p : parts)
            if (UltraEntryTexty(files[p.file].name, false)) anyTexty = true;
        if (!anyTexty) continue;
        if (Fmt477RatioBomb(folderPacked, folderUnpack)) continue;
        if (packedAt + folderPacked > data.size()) continue;
        Arc477FolderSink sink(needle, opts);
        for (auto& p : parts)
            sink.parts.push_back({ files[p.file].name, p.size,
                                   UltraEntryTexty(files[p.file].name,
                                                   false) });
        sink.limit = kFmt477MaxExtracted - extractedTotal;
        sink.Begin();
        {
            std::vector<uint64_t> folderPackSizes;
            size_t idx = 0;
            for (size_t k = 0; k < fi; ++k)
                idx += streams.folders[k].packedStreamIdx.size();
            for (size_t k = 0; k < folder.packedStreamIdx.size(); ++k)
                if (idx + k < streams.packSizes.size())
                    folderPackSizes.push_back(streams.packSizes[idx + k]);
            Arc4777zDecodeFolder(folder, d + packedAt, folderPackSizes,
                                 sink);
        }
        extractedTotal += sink.total;
        if (sink.found || sink.Finish()) {
            outLine = sink.outLine;
            outSnippet = sink.outSnippet;
            matchWhere = sink.matchWhere;
            return true;
        }
        if (extractedTotal >= kFmt477MaxExtracted) break;
    }
    return false;
}

// ---- XZ (LZMA2 with Delta / x86 BCJ filter chains; CRC32/CRC64/SHA-256
// block checks verified, other check types sized and skipped) ----
static uint64_t Arc477XzCrc64(const BYTE* data, size_t len,
                              uint64_t crc = 0xFFFFFFFFFFFFFFFFULL) {
    static uint64_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint64_t i = 0; i < 256; ++i) {
            uint64_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? (0xC96C5795D7870F42ULL ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = true;
    }
    for (size_t i = 0; i < len; ++i)
        crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}
// Sink wrapper computing the XZ block check over uncompressed bytes.
struct Arc477XzCheckSink : Arc477Sink {
    Arc477Sink& inner;
    int checkType;
    uint32_t crc32 = 0xFFFFFFFFu;
    uint64_t crc64 = 0xFFFFFFFFFFFFFFFFULL;
    Fmt478Sha256 sha;
    Arc477XzCheckSink(Arc477Sink& s, int type) : inner(s), checkType(type) {}
    bool Write(const BYTE* buf, size_t len) override {
        if (checkType == 1) crc32 = Fmt477Crc32(buf, len, crc32);
        else if (checkType == 4) crc64 = Arc477XzCrc64(buf, len, crc64);
        else if (checkType == 10) sha.Update(buf, len);
        return inner.Emit(buf, len);
    }
    bool Verify(const BYTE* check, size_t checkSize) {
        if (checkType == 0) return true;
        if (checkType == 1)
            return checkSize == 4 &&
                   (crc32 ^ 0xFFFFFFFFu) == Fmt477Rd32(check);
        if (checkType == 4)
            return checkSize == 8 &&
                   (crc64 ^ 0xFFFFFFFFFFFFFFFFULL) == Fmt477Rd64(check);
        if (checkType == 10)
            return checkSize == 32 &&
                   memcmp(sha.Final().data(), check, 32) == 0;
        return true;   // reserved check types: sized/skipped, not verified
    }
};
static bool Arc477XzReadVli(const BYTE* d, size_t len, size_t& at,
                            uint64_t& value) {
    value = 0;
    int shift = 0;
    for (int i = 0; i < 9; ++i) {
        if (at >= len) return false;
        BYTE b = d[at++];
        value |= (uint64_t)(b & 0x7F) << shift;
        shift += 7;
        if (!(b & 0x80)) return true;
    }
    return false;
}
static bool Arc477Xz(const std::wstring& path, Arc477Sink& sink) {
    std::string data;
    if (!ReadWholeFileCapped(path, data, 512 * 1024 * 1024)) return false;
    const BYTE* d = (const BYTE*)data.data();
    static const BYTE kMagic[6] = { 0xFD, '7', 'z', 'X', 'Z', 0x00 };
    size_t at = 0;
    bool anyBlock = false;
    while (at + 12 <= data.size()) {
        if (memcmp(d + at, kMagic, 6) != 0) break;
        // Stream header: magic(6) + flags(2) + crc32(4). Check type is
        // flags[1] & 0x0F (0 none, 1 CRC32, 4 CRC64, 10 SHA-256).
        int checkType = d[at + 7] & 0x0F;
        size_t checkSize = checkType == 0 ? 0 : (4u << ((checkType - 1) / 3));
        at += 12;
        for (;;) {
            if (at >= data.size()) return anyBlock;
            BYTE blockHeaderSizeByte = d[at];
            if (blockHeaderSizeByte == 0) {
                // Index + stream footer (12) + optional stream padding.
                // Skip to the next stream if one follows.
                size_t indexStart = at;
                size_t p = at + 1;
                uint64_t numRecords = 0;
                if (!Arc477XzReadVli(d, data.size(), p, numRecords))
                    return anyBlock;
                for (uint64_t i = 0; i < numRecords; ++i) {
                    uint64_t v = 0;
                    if (!Arc477XzReadVli(d, data.size(), p, v) ||
                        !Arc477XzReadVli(d, data.size(), p, v))
                        return anyBlock;
                }
                while ((p - indexStart) % 4) ++p;   // index padding
                p += 4;                              // index CRC32
                p += 12;                             // stream footer
                while (p + 4 <= data.size() && memcmp(d + p, "\0\0\0\0", 4) == 0)
                    p += 4;                          // stream padding
                at = p;
                break;
            }
            size_t blockHeaderSize = ((size_t)blockHeaderSizeByte + 1) * 4;
            if (at + blockHeaderSize > data.size()) return anyBlock;
            size_t p = at + 1;
            BYTE blockFlags = d[p++];
            bool hasCompSize = (blockFlags & 0x40) != 0;
            bool hasUncompSize = (blockFlags & 0x80) != 0;
            int numFilters = (blockFlags & 0x03) + 1;
            uint64_t compSize = 0, uncompSize = 0, v = 0;
            if (hasCompSize && !Arc477XzReadVli(d, data.size(), p, compSize))
                return anyBlock;
            if (hasUncompSize &&
                !Arc477XzReadVli(d, data.size(), p, uncompSize))
                return anyBlock;
            struct Filter { uint64_t id; std::vector<BYTE> props; };
            std::vector<Filter> filters;
            for (int i = 0; i < numFilters; ++i) {
                Filter flt;
                uint64_t propsSize = 0;
                if (!Arc477XzReadVli(d, data.size(), p, flt.id) ||
                    !Arc477XzReadVli(d, data.size(), p, propsSize))
                    return anyBlock;
                if (p + propsSize > data.size()) return anyBlock;
                flt.props.assign(d + p, d + p + (size_t)propsSize);
                p += (size_t)propsSize;
                filters.push_back(std::move(flt));
            }
            size_t dataStart = at + blockHeaderSize;
            // Filters apply last-to-first for decoding (LZMA2 is last).
            // Supported chain: any mix of Delta (0x03) / x86 BCJ (0x04)
            // before LZMA2 (0x21). Other BCJ variants (ARM/PPC/IA64/
            // SPARC) skip the block honestly.
            bool supported = !filters.empty() &&
                             filters.back().id == 0x21;
            for (size_t i = 0; supported && i + 1 < filters.size(); ++i)
                supported = filters[i].id == 0x03 || filters[i].id == 0x04;
            if (!supported) {
                if (!hasCompSize) return anyBlock;   // cannot locate next
                size_t padded = (size_t)((compSize + 3) & ~3ULL);
                at = dataStart + padded + checkSize;
                continue;
            }
            // Determine compressed data extent: compSize if present, else
            // scan LZMA2 chunks to their end marker.
            size_t dataLen;
            if (hasCompSize) {
                dataLen = (size_t)compSize;
            } else {
                size_t q = dataStart;
                bool ended = false;
                while (q < data.size()) {
                    BYTE control = d[q++];
                    if (control == 0) { ended = true; break; }
                    if (control == 0x01 || control == 0x02) {
                        if (q + 2 > data.size()) break;
                        size_t size = ((size_t)d[q] << 8) + d[q + 1] + 1;
                        q += 2 + size;
                    } else if (control >= 0x80) {
                        if (q + 4 > data.size()) break;
                        size_t packed = ((size_t)d[q + 2] << 8) + d[q + 3] + 1;
                        q += 4;
                        int reset = (control >> 5) & 3;
                        if (reset >= 2) ++q;
                        q += packed;
                    } else break;
                }
                if (!ended || q > data.size()) return anyBlock;
                dataLen = q - dataStart;
            }
            if (dataStart + dataLen > data.size()) return anyBlock;
            if (hasUncompSize && Fmt477RatioBomb(dataLen, uncompSize))
                return anyBlock;
            BYTE dictProp = filters.back().props.empty()
                                ? 0
                                : filters.back().props[0];
            uint32_t dict;
            if (dictProp == 40) dict = 0xFFFFFFFFu;
            else if (dictProp > 40) return anyBlock;
            else dict = (2u | (dictProp & 1)) << (dictProp / 2 + 11);
            bool hasBcj = false;
            int deltaCount = 0;
            for (size_t i = 0; i + 1 < filters.size(); ++i) {
                if (filters[i].id == 0x04) hasBcj = true;
                if (filters[i].id == 0x03) ++deltaCount;
            }
            hasBcj = hasBcj || deltaCount > 1;   // collect path handles both
            Arc477XzCheckSink checkSink(sink, checkType);
            bool decodeOk = false;
            if (!hasBcj) {
                // Streaming path: LZMA2 -> [Delta] -> check -> sink.
                struct DeltaSink : Arc477Sink {
                    Arc477Sink& inner;
                    int delta;
                    std::vector<BYTE> state;
                    size_t pos = 0;
                    DeltaSink(Arc477Sink& s, int dist)
                        : inner(s), delta(dist), state(dist, 0) {}
                    bool Write(const BYTE* buf, size_t len) override {
                        std::string out;
                        out.resize(len);
                        for (size_t i = 0; i < len; ++i) {
                            size_t slot = (pos + i) % (size_t)delta;
                            BYTE v = (BYTE)(buf[i] + state[slot]);
                            out[i] = (char)v;
                            state[slot] = v;
                        }
                        pos += len;
                        return inner.Emit((const BYTE*)out.data(),
                                          out.size());
                    }
                };
                int deltaDist = 1;
                for (size_t i = 0; i + 1 < filters.size(); ++i)
                    if (filters[i].id == 0x03 && !filters[i].props.empty())
                        deltaDist = filters[i].props[0] + 1;
                DeltaSink deltaSink(checkSink, deltaDist);
                Arc477Sink& target = filters.size() > 1
                                         ? (Arc477Sink&)deltaSink
                                         : (Arc477Sink&)checkSink;
                Arc477Lzma lzma;
                if (!lzma.SetProps(3, 0, 2, dict)) return anyBlock;
                lzma.ResetState();
                lzma.ResetDict();
                lzma.sink = &target;
                decodeOk = lzma.DecodeLzma2(d + dataStart, dataLen) ||
                           lzma.sinkStopped;
                if (!decodeOk) return anyBlock;
            } else {
                // BCJ is position-dependent over the whole block: collect
                // the LZMA2 output, then apply inverse filters in reverse
                // chain order (BCJ decode / Delta decode).
                Arc477CollectSink collect;
                collect.limit = hasUncompSize
                    ? (ULONGLONG)uncompSize
                    : 512ULL * 1024 * 1024;
                if (collect.limit > 512ULL * 1024 * 1024)
                    collect.limit = 512ULL * 1024 * 1024;
                Arc477Lzma lzma;
                if (!lzma.SetProps(3, 0, 2, dict)) return anyBlock;
                lzma.ResetState();
                lzma.ResetDict();
                lzma.sink = &collect;
                if (!lzma.DecodeLzma2(d + dataStart, dataLen) &&
                    !collect.overLimit)
                    return anyBlock;
                std::string buf = std::move(collect.data);
                for (size_t fi = filters.size() - 1; fi-- > 0;) {
                    if (filters[fi].id == 0x04) {
                        uint32_t startOffset = 0;
                        if (filters[fi].props.size() >= 4)
                            startOffset =
                                Fmt477Rd32(filters[fi].props.data());
                        Fmt478BcjX86Decode((uint8_t*)buf.data(), buf.size(),
                                           startOffset, true);
                    } else if (filters[fi].id == 0x03) {
                        int delta = filters[fi].props.empty()
                                        ? 1
                                        : filters[fi].props[0] + 1;
                        std::vector<BYTE> state(delta, 0);
                        for (size_t i = 0; i < buf.size(); ++i) {
                            BYTE v = (BYTE)((BYTE)buf[i] +
                                            state[i % delta]);
                            buf[i] = (char)v;
                            state[i % delta] = v;
                        }
                    }
                }
                decodeOk = checkSink.Emit((const BYTE*)buf.data(),
                                          buf.size()) ||
                           sink.overLimit;
            }
            // Verify the block check (bytes after data + padding).
            {
                size_t padded = (dataLen + 3) & ~(size_t)3;
                size_t checkAt = dataStart + padded;
                if (checkSize && checkAt + checkSize <= data.size() &&
                    !checkSink.Verify(d + checkAt, checkSize))
                    return anyBlock;   // corrupt block
            }
            anyBlock = true;
            if (sink.overLimit) return true;
            size_t padded = (dataLen + 3) & ~(size_t)3;
            at = dataStart + padded + checkSize;
        }
    }
    return anyBlock;
}

// Archive entry point. matchWhere = entry name (or inner file name).
static bool UltraGrepArchive477(const std::wstring& path,
                                const std::wstring& needle,
                                const UltraGrepOpts& opts, int& outLine,
                                std::wstring& outSnippet,
                                std::wstring& matchWhere) {
    outLine = 0;
    outSnippet.clear();
    matchWhere.clear();
    if (needle.empty()) return true;
    std::wstring ext = ExtOf(path);
    std::wstring lowerPath = Lower(path);
    bool tarInner = ext == L".tgz" || ext == L".txz" || ext == L".tbz2" ||
                    lowerPath.find(L".tar.gz") != std::wstring::npos ||
                    lowerPath.find(L".tar.xz") != std::wstring::npos ||
                    lowerPath.find(L".tar.bz2") != std::wstring::npos;
    if (ext == L".tar") {
        Arc477TarSink sink(needle, opts);
        Arc477FeedFile(path, sink);
        if (sink.Finish()) {
            outLine = sink.outLine;
            outSnippet = sink.outSnippet;
            matchWhere = sink.matchWhere;
            return true;
        }
        return false;
    }
    if (ext == L".cab")
        return Arc477Cab(path, needle, opts, outLine, outSnippet, matchWhere);
    if (ext == L".7z")
        return Arc4777z(path, needle, opts, outLine, outSnippet, matchWhere);
    if (ext == L".rar")
        return Arc477Rar(path, needle, opts, outLine, outSnippet, matchWhere);
    if (ext == L".gz" || ext == L".tgz") {
        std::wstring innerName;
        if (tarInner) {
            Arc477TarSink sink(needle, opts);
            Arc477Gzip(path, sink, innerName);
            if (sink.Finish()) {
                outLine = sink.outLine;
                outSnippet = sink.outSnippet;
                matchWhere = sink.matchWhere;
                return true;
            }
            return false;
        }
        Arc477GrepSinkAdapter sink(needle, opts);
        Arc477Gzip(path, sink, innerName);
        if (sink.grep.Finish()) {
            outLine = sink.grep.Line();
            outSnippet = sink.grep.Snippet();
            matchWhere = innerName.empty() ? FileNameOf(path) : innerName;
            return true;
        }
        return false;
    }
    if (ext == L".xz" || ext == L".txz") {
        if (tarInner) {
            Arc477TarSink sink(needle, opts);
            Arc477Xz(path, sink);
            if (sink.Finish()) {
                outLine = sink.outLine;
                outSnippet = sink.outSnippet;
                matchWhere = sink.matchWhere;
                return true;
            }
            return false;
        }
        Arc477GrepSinkAdapter sink(needle, opts);
        Arc477Xz(path, sink);
        if (sink.grep.Finish()) {
            outLine = sink.grep.Line();
            outSnippet = sink.grep.Snippet();
            matchWhere = FileNameOf(path);
            return true;
        }
        return false;
    }
    if (ext == L".bz2" || ext == L".tbz2") {
        if (tarInner) {
            Arc477TarSink sink(needle, opts);
            Arc477Bzip2(path, sink);
            if (sink.Finish()) {
                outLine = sink.outLine;
                outSnippet = sink.outSnippet;
                matchWhere = sink.matchWhere;
                return true;
            }
            return false;
        }
        Arc477GrepSinkAdapter sink(needle, opts);
        Arc477Bzip2(path, sink);
        if (sink.grep.Finish()) {
            outLine = sink.grep.Line();
            outSnippet = sink.grep.Snippet();
            matchWhere = FileNameOf(path);
            return true;
        }
        return false;
    }
    return false;
}

// ------------------------------------------------------------------ self-test
// Synthesizes fixtures in the temp directory and greps each one. Returns
// true only if every implemented-format check passes; `detail` lists what
// ran as "name:ok" / "name:FAIL" pairs.
static std::wstring Fmt477TempPath(const wchar_t* suffix) {
    wchar_t dir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, dir);
    static int counter = 0;
    return std::wstring(dir) + L"sd477_" +
           std::to_wstring((unsigned long long)GetTickCount64()) + L"_" +
           std::to_wstring(++counter) + suffix;
}
static bool Fmt477WriteFile(const std::wstring& path, const std::string& data) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(f, data.data(), (DWORD)data.size(), &written, nullptr) &&
              written == data.size();
    CloseHandle(f);
    return ok;
}
// DEFLATE stored blocks (valid, if unambitious, compression for fixtures).
static std::string Fmt477DeflateStored(const std::string& data) {
    std::string out;
    size_t at = 0;
    do {
        size_t take = Fmt477Min(data.size() - at, (size_t)65535);
        bool last = at + take >= data.size();
        out.push_back(last ? '\x01' : '\x00');
        Fmt477Put16(out, (uint16_t)take);
        Fmt477Put16(out, (uint16_t)~(uint16_t)take);
        out.append(data, at, take);
        at += take;
    } while (at < data.size());
    return out;
}
static std::string Fmt477ZlibStored(const std::string& data) {
    std::string out = "\x78\x01";
    out += Fmt477DeflateStored(data);
    uint32_t adler = Fmt477Adler32((const BYTE*)data.data(), data.size());
    for (int i = 3; i >= 0; --i) out.push_back((char)(adler >> (8 * i)));
    return out;
}
static std::string Fmt477Hex(const std::string& data) {
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    for (BYTE c : data) {
        out.push_back(kHex[c >> 4]);
        out.push_back(kHex[c & 15]);
    }
    return out;
}
// Assemble a PDF from object bodies (index+1 = object number; empty body =
// object lives in an object stream).
static std::string Fmt477BuildPdf(const std::vector<std::string>& objects,
                                  const std::string& trailerDict) {
    std::string pdf = "%PDF-1.5\n%\xE2\xE3\xCF\xD3\n";
    std::vector<size_t> offsets(objects.size() + 1, 0);
    for (size_t i = 0; i < objects.size(); ++i) {
        if (objects[i].empty()) continue;
        offsets[i + 1] = pdf.size();
        pdf += std::to_string(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }
    size_t xrefAt = pdf.size();
    pdf += "xref\n0 " + std::to_string(objects.size() + 1) + "\n";
    pdf += "0000000000 65535 f \n";
    for (size_t i = 1; i <= objects.size(); ++i) {
        char line[32];
        snprintf(line, sizeof(line), "%010zu 00000 n \n", offsets[i]);
        pdf += line;
    }
    pdf += "trailer\n" + trailerDict + "\nstartxref\n" +
           std::to_string(xrefAt) + "\n%%EOF\n";
    return pdf;
}
static std::string Fmt477StreamObj(const std::string& dictExtra,
                                   const std::string& streamData) {
    return "<< /Length " + std::to_string(streamData.size()) + dictExtra +
           " >>\nstream\n" + streamData + "\nendstream";
}
// Encrypted-PDF fixture (RC4 V2/R3 or AESV2 V4/R4) with known passwords.
static std::string Fmt477BuildEncryptedPdf(const std::string& userPwd,
                                           const std::string& ownerPwd,
                                           const std::string& needle,
                                           bool aes) {
    const int keyLen = 16;
    std::string id0 = "StarDesktop477ID";   // 16 bytes
    std::string ownerDigest = Fmt477Md5Of(Pdf477PadPassword(ownerPwd));
    for (int i = 0; i < 50; ++i) ownerDigest = Fmt477Md5Of(ownerDigest);
    std::string ownerKey = ownerDigest.substr(0, keyLen);
    std::string oVal = Pdf477PadPassword(userPwd);
    for (int i = 0; i <= 19; ++i) {
        std::string k = ownerKey;
        for (char& ch : k) ch = (char)((BYTE)ch ^ (BYTE)i);
        oVal = Fmt477Rc4(k, oVal);
    }
    Pdf477Crypt c;
    c.present = true;
    c.v = aes ? 4 : 2;
    c.r = aes ? 4 : 3;
    c.keyLen = keyLen;
    c.p = -4;
    c.o = oVal;
    c.id0 = id0;
    std::string fileKey = Pdf477ComputeKey(c, userPwd);
    {
        Fmt477Md5 m;
        m.Update((const BYTE*)Pdf477Padding(), 32);
        m.Update(id0);
        std::string val = Fmt477Rc4(fileKey, m.Final());
        for (int i = 1; i <= 19; ++i) {
            std::string k = fileKey;
            for (char& ch : k) ch = (char)((BYTE)ch ^ (BYTE)i);
            val = Fmt477Rc4(k, val);
        }
        c.u = val + std::string(16, '\x5A');
    }
    c.fileKey = fileKey;
    auto encryptObj = [&](int objNum, const std::string& plain) {
        if (aes) {
            std::string iv(16, '\x2A');
            return Fmt477Aes128CbcEncrypt(
                Pdf477ObjectKey(c, objNum, 0, true), iv, plain);
        }
        return Fmt477Rc4(Pdf477ObjectKey(c, objNum, 0, false), plain);
    };
    std::string content = "BT /F1 12 Tf 72 720 Td (" + needle + ") Tj ET";
    std::vector<std::string> objects(8);
    objects[0] = "<< /Type /Catalog /Pages 2 0 R >>";
    objects[1] = "<< /Type /Pages /Kids [3 0 R] /Count 1 >>";
    objects[2] = "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
                 "/Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >>";
    objects[3] = Fmt477StreamObj("", encryptObj(4, content));
    objects[4] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>";
    objects[5] = "<< /Title <" + Fmt477Hex(encryptObj(6, needle + "Title")) +
                 "> >>";
    std::string enc = "<< /Filter /Standard /V " + std::string(aes ? "4" : "2") +
                      " /R " + std::string(aes ? "4" : "3") +
                      " /Length 128 /P -4 /O <" + Fmt477Hex(oVal) + "> /U <" +
                      Fmt477Hex(c.u) + ">";
    if (aes)
        enc += " /CF << /StdCF << /CFM /AESV2 /Length 16 /AuthEvent "
               "/DocOpen >> >> /StmF /StdCF /StrF /StdCF";
    enc += " >>";
    objects[6] = enc;
    objects[7] = "<< /Producer (StarDesktop477) >>";
    std::string trailer = "<< /Size 9 /Root 1 0 R /Info 6 0 R /Encrypt 7 0 R "
                          "/ID [<" +
                          Fmt477Hex(id0) + "><" + Fmt477Hex(id0) + ">] >>";
    return Fmt477BuildPdf(objects, trailer);
}
// Minimal CFB writer for fixtures (512-byte sectors, one FAT sector).
struct Fmt477CfbEntrySpec {
    std::wstring name;
    std::string data;
};
static std::string Fmt477BuildCfb(const std::vector<Fmt477CfbEntrySpec>& specs) {
    const size_t kSector = 512;
    struct Placed {
        const Fmt477CfbEntrySpec* spec;
        bool mini;
        uint32_t start = 0xFFFFFFFEu;
        size_t sectors = 0;
        uint32_t miniStart = 0xFFFFFFFEu;
    };
    std::vector<Placed> placed;
    std::string miniStream;
    std::vector<uint32_t> miniFat;
    for (auto& spec : specs) {
        Placed p;
        p.spec = &spec;
        p.mini = spec.data.size() < 4096;
        if (p.mini) {
            p.miniStart = (uint32_t)miniFat.size();
            size_t miniSectors = (spec.data.size() + 63) / 64;
            if (miniSectors == 0) miniSectors = 1;
            for (size_t i = 0; i < miniSectors; ++i)
                miniFat.push_back(i + 1 < miniSectors
                                      ? (uint32_t)(p.miniStart + i + 1)
                                      : 0xFFFFFFFEu);
            miniStream += spec.data;
            miniStream.resize(miniFat.size() * 64, '\0');
        } else {
            p.sectors = (spec.data.size() + kSector - 1) / kSector;
        }
        placed.push_back(p);
    }
    size_t miniStreamSectors = (miniStream.size() + kSector - 1) / kSector;
    size_t miniFatSectors = miniFat.empty() ? 0 : 1;
    uint32_t next = 0;
    uint32_t dirStart = next++;
    uint32_t miniFatStart = miniFatSectors ? next : 0xFFFFFFFEu;
    next += (uint32_t)miniFatSectors;
    uint32_t miniStreamStart = miniStreamSectors ? next : 0xFFFFFFFEu;
    next += (uint32_t)miniStreamSectors;
    for (auto& p : placed) {
        if (!p.mini) {
            p.start = next;
            next += (uint32_t)p.sectors;
        }
    }
    uint32_t fatStart = next;
    std::vector<uint32_t> fat(next + 1, 0xFFFFFFFFu);
    auto chain = [&](uint32_t start, size_t count) {
        for (size_t i = 0; i < count; ++i)
            fat[start + i] = i + 1 < count ? start + (uint32_t)i + 1
                                           : 0xFFFFFFFEu;
    };
    chain(dirStart, 1);
    if (miniFatSectors) chain(miniFatStart, miniFatSectors);
    if (miniStreamSectors) chain(miniStreamStart, miniStreamSectors);
    for (auto& p : placed) if (!p.mini) chain(p.start, p.sectors);
    fat[fatStart] = 0xFFFFFFFDu;
    std::string out(512, '\0');
    static const BYTE kSig[8] = { 0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1 };
    memcpy(&out[0], kSig, 8);
    Fmt477Wr16(out, 24, 0x003E);
    Fmt477Wr16(out, 26, 3);
    Fmt477Wr16(out, 28, 0xFFFE);
    Fmt477Wr16(out, 30, 9);
    Fmt477Wr16(out, 32, 6);
    Fmt477Wr32(out, 44, 1);
    Fmt477Wr32(out, 48, dirStart);
    Fmt477Wr32(out, 56, 4096);
    Fmt477Wr32(out, 60, miniFatStart);
    Fmt477Wr32(out, 64, (uint32_t)miniFatSectors);
    Fmt477Wr32(out, 68, 0xFFFFFFFEu);
    Fmt477Wr32(out, 76, fatStart);
    for (int i = 1; i < 109; ++i) Fmt477Wr32(out, 76 + 4 * i, 0xFFFFFFFFu);
    auto putSector = [&](const std::string& content) {
        out += content;
        out.resize(out.size() + (kSector - content.size() % kSector) % kSector,
                   '\0');
    };
    {
        std::string dir;
        auto dirEntry = [&](const std::wstring& name, int type,
                            uint32_t start, uint64_t size) {
            std::string e(128, '\0');
            for (size_t i = 0; i < name.size() && i < 31; ++i) {
                e[2 * i] = (char)(name[i] & 0xFF);
                e[2 * i + 1] = (char)(name[i] >> 8);
            }
            Fmt477Wr16(e, 64, (uint16_t)((name.size() + 1) * 2));
            e[66] = (char)type;
            e[67] = 1;
            Fmt477Wr32(e, 68, 0xFFFFFFFFu);
            Fmt477Wr32(e, 72, 0xFFFFFFFFu);
            Fmt477Wr32(e, 76, type == 5 ? 1 : 0xFFFFFFFFu);
            Fmt477Wr32(e, 116, start);
            Fmt477Wr32(e, 120, (uint32_t)size);
            dir += e;
        };
        dirEntry(L"Root Entry", 5, miniStreamStart, miniStream.size());
        for (auto& p : placed)
            dirEntry(p.spec->name, 2, p.mini ? p.miniStart : p.start,
                     p.spec->data.size());
        putSector(dir);
    }
    if (miniFatSectors) {
        std::string mf(kSector, '\xFF');
        for (size_t i = 0; i < miniFat.size() && i < kSector / 4; ++i)
            Fmt477Wr32(mf, 4 * i, miniFat[i]);
        putSector(mf);
    }
    if (miniStreamSectors) putSector(miniStream);
    for (auto& p : placed)
        if (!p.mini) putSector(p.spec->data);
    {
        std::string fatSec(kSector, '\xFF');
        for (size_t i = 0; i < fat.size() && i < kSector / 4; ++i)
            Fmt477Wr32(fatSec, 4 * i, fat[i]);
        putSector(fatSec);
    }
    return out;
}
static std::string Fmt477TarEntry(const std::string& name, char type,
                                  const std::string& data) {
    std::string h(512, '\0');
    memcpy(&h[0], name.data(), Fmt477Min(name.size(), (size_t)100));
    char buf[32];
    snprintf(buf, sizeof(buf), "%07o", 0644);
    memcpy(&h[100], buf, 7);
    snprintf(buf, sizeof(buf), "%011zo", data.size());
    memcpy(&h[124], buf, 11);
    snprintf(buf, sizeof(buf), "%011o", 0);
    memcpy(&h[136], buf, 11);
    memset(&h[148], ' ', 8);
    h[156] = type;
    memcpy(&h[257], "ustar", 5);
    unsigned sum = 0;
    for (BYTE c : h) sum += c;
    snprintf(buf, sizeof(buf), "%06o", sum);
    memcpy(&h[148], buf, 6);
    h[154] = '\0';
    h[155] = ' ';
    std::string out = h + data;
    out.resize(out.size() + (512 - data.size() % 512) % 512, '\0');
    return out;
}
static void Fmt477PutVint(std::string& s, uint64_t v) {
    do {
        BYTE b = (BYTE)(v & 0x7F);
        v >>= 7;
        if (v) b |= 0x80;
        s.push_back((char)b);
    } while (v);
}
static void Fmt477Put7zNum(std::string& s, uint64_t v) {
    if (v < 0x80) {
        s.push_back((char)v);
        return;
    }
    for (int n = 1; n <= 8; ++n) {
        int firstBits = 7 - n;
        if (firstBits < 0) firstBits = 0;
        if (v < (1ULL << (8 * n + firstBits)) || n == 8) {
            BYTE first = (BYTE)(0xFF << (8 - n));
            if (n < 8) first |= (BYTE)(v >> (8 * n));
            s.push_back((char)first);
            for (int i = 0; i < n; ++i)
                s.push_back((char)(v >> (8 * i)));
            return;
        }
    }
}

static bool SelfTest477Formats(std::wstring& detail) {
    detail.clear();
    bool allOk = true;
    std::vector<std::wstring> tempFiles;
    auto check = [&](const char* name, bool ok) {
        detail += StFromUtf8(name);
        detail += ok ? L":ok " : L":FAIL ";
        if (!ok) allOk = false;
    };
    auto makeFile = [&](const wchar_t* suffix, const std::string& data) {
        std::wstring path = Fmt477TempPath(suffix);
        tempFiles.push_back(path);
        return Fmt477WriteFile(path, data) ? path : std::wstring();
    };
    UltraGrepOpts opts;
    int line = 0;
    std::wstring snippet, where;

    check("md5", Fmt477Hex(Fmt477Md5Of("abc")) ==
                     "900150983CD24FB0D6963F7D28E17F72");
    check("rc4", Fmt477Hex(Fmt477Rc4("Key", "Plaintext")) ==
                     "BBF316E8D940AF0AD3");
    {
        std::string key, plain;
        for (int i = 0; i < 16; ++i) key.push_back((char)i);
        for (int i = 0; i < 16; ++i) plain.push_back((char)(i * 0x11));
        Fmt477Aes128 aes;
        aes.SetKey((const BYTE*)key.data());
        BYTE enc[16], dec[16];
        aes.EncryptBlock((const BYTE*)plain.data(), enc);
        aes.DecryptBlock(enc, dec);
        check("aes128",
              Fmt477Hex(std::string((const char*)enc, 16)) ==
                      "69C4E0D86A7B0430D8CDB78070B4C55A" &&
                  memcmp(dec, plain.data(), 16) == 0);
    }

    // (a) PDF object stream: font dict (with /ToUnicode) lives in an
    // ObjStm; content uses 2-byte codes only the CMap can decode.
    {
        std::string needle = "ObjStmNeedle477";
        std::string cmap = "/CIDInit /ProcSet findresource begin\n"
                           "12 dict begin\nbegincmap\n"
                           "1 begincodespacerange\n<0000> <FFFF>\n"
                           "endcodespacerange\n" +
                           std::to_string(needle.size()) + " beginbfchar\n";
        std::string codes;
        for (size_t i = 0; i < needle.size(); ++i) {
            char lineBuf[64];
            snprintf(lineBuf, sizeof(lineBuf), "<%04zx> <%04x>\n", i + 1,
                     (BYTE)needle[i]);
            cmap += lineBuf;
            char code[8];
            snprintf(code, sizeof(code), "%04zx", i + 1);
            codes += code;
        }
        cmap += "endbfchar\nendcmap\nend\nend\n";
        std::string fontDict = "<< /Type /Font /Subtype /Type0 /BaseFont "
                               "/Fake /ToUnicode 6 0 R >>";
        std::string objStmBody = "5 0 " + fontDict;
        std::string content = "BT /F1 24 Tf 72 720 Td <" + codes + "> Tj ET";
        std::vector<std::string> objects(7);
        objects[0] = "<< /Type /Catalog /Pages 2 0 R >>";
        objects[1] = "<< /Type /Pages /Kids [3 0 R] /Count 1 >>";
        objects[2] = "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
                     "/Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >>";
        objects[3] = Fmt477StreamObj("", content);
        objects[5] = Fmt477StreamObj(" /Filter /FlateDecode",
                                     Fmt477ZlibStored(cmap));
        std::string compressed = Fmt477ZlibStored(objStmBody);
        objects[6] = "<< /Type /ObjStm /N 1 /First 4 /Length " +
                     std::to_string(compressed.size()) +
                     " /Filter /FlateDecode >>\nstream\n" + compressed +
                     "\nendstream";
        std::wstring path = makeFile(
            L".pdf", Fmt477BuildPdf(objects, "<< /Size 8 /Root 1 0 R >>"));
        check("pdf-objstm",
              !path.empty() &&
                  UltraGrepPdf477(path, L"ObjStmNeedle477", opts, line, snippet));
    }
    // (b) RC4-encrypted PDF, empty user password.
    {
        std::wstring path = makeFile(
            L".pdf", Fmt477BuildEncryptedPdf("", "owner477", "Rc4Needle477",
                                             false));
        int status = -1;
        bool hit = UltraGrepPdf477Ex(path, L"Rc4Needle477", opts, line,
                                     snippet, "", status);
        check("pdf-rc4", hit && status == kPdf477Searched);
        check("pdf-rc4-title",
              UltraGrepPdf477(path, L"Rc4Needle477Title", opts, line, snippet));
        check("pdf-rc4-owner",
              UltraGrepPdf477(path, L"Rc4Needle477", opts, line, snippet,
                              "owner477"));
    }
    // User-password PDF: empty fails distinctly, supplied password works.
    {
        std::wstring path = makeFile(
            L".pdf", Fmt477BuildEncryptedPdf("secret477", "owner477",
                                             "LockedNeedle477", false));
        int status = -1;
        bool hitEmpty = UltraGrepPdf477Ex(path, L"LockedNeedle477", opts,
                                          line, snippet, "", status);
        check("pdf-password",
              !hitEmpty && status == kPdf477WrongPassword &&
                  UltraGrepPdf477(path, L"LockedNeedle477", opts, line,
                                  snippet, "secret477"));
    }
    // AES-128 (V4 AESV2) encrypted PDF, empty user password.
    {
        std::wstring path = makeFile(
            L".pdf", Fmt477BuildEncryptedPdf("", "owner477", "AesNeedle477",
                                             true));
        check("pdf-aesv2",
              UltraGrepPdf477(path, L"AesNeedle477", opts, line, snippet));
    }
    // (c) CFB + .doc piece table (compressed ANSI + UTF-16 pieces), plus a
    // mini-stream entry checked through the CFB parser directly.
    {
        std::string piece1 = "Hello compressed DocNeedle477 piece.";
        std::wstring piece2w = L" UTF16 tail DocTail477";
        std::string wd(8192, '\0');
        Fmt477Wr16(wd, 0, 0xA5EC);
        Fmt477Wr16(wd, 2, 193);
        Fmt477Wr16(wd, 10, 0x0200);   // fWhichTblStm -> 1Table
        Fmt477Wr16(wd, 152, 100);     // cbRgFcLcb
        std::string clx;
        clx.push_back('\x02');
        Fmt477Put32(clx, 28);
        Fmt477Put32(clx, 0);
        Fmt477Put32(clx, (uint32_t)piece1.size());
        Fmt477Put32(clx, (uint32_t)(piece1.size() + piece2w.size()));
        Fmt477Put16(clx, 0);
        Fmt477Put32(clx, (1024u * 2) | 0x40000000u);
        Fmt477Put16(clx, 0);
        Fmt477Put16(clx, 0);
        Fmt477Put32(clx, 2048);
        Fmt477Put16(clx, 0);
        Fmt477Wr32(wd, 154 + 33 * 8, 0);                 // fcClx
        Fmt477Wr32(wd, 154 + 33 * 8 + 4, (uint32_t)clx.size());
        memcpy(&wd[1024], piece1.data(), piece1.size());
        for (size_t i = 0; i < piece2w.size(); ++i) {
            wd[2048 + 2 * i] = (char)(piece2w[i] & 0xFF);
            wd[2048 + 2 * i + 1] = (char)(piece2w[i] >> 8);
        }
        std::string table = clx;
        table.resize(4096, '\0');
        std::string cfb = Fmt477BuildCfb(
            { { L"WordDocument", wd },
              { L"1Table", table },
              { L"Small477", "mini stream MiniNeedle477 data" } });
        std::wstring path = makeFile(L".doc", cfb);
        check("doc-pieces",
              UltraGrepLegacyOffice477(path, L"DocNeedle477", opts, line,
                                       snippet, where) &&
                  UltraGrepLegacyOffice477(path, L"DocTail477", opts, line,
                                           snippet, where));
        Ofc477Cfb parsed;
        std::string small;
        check("cfb-ministream",
              Ofc477ParseCfb(path, parsed) &&
                  parsed.StreamByName(L"Small477", small) &&
                  small.find("MiniNeedle477") != std::string::npos);
    }
    // .xls BIFF SST + LABELSST + LABEL (workbook in mini stream).
    {
        std::string wb;
        auto record = [&](uint16_t type, const std::string& payload) {
            Fmt477Put16(wb, type);
            Fmt477Put16(wb, (uint16_t)payload.size());
            wb += payload;
        };
        std::string bof(16, '\0');
        Fmt477Wr16(bof, 0, 0x0600);
        Fmt477Wr16(bof, 2, 0x0005);
        record(0x0809, bof);
        std::string boundsheet(6, '\0');
        boundsheet.push_back((char)8);
        boundsheet.push_back(0);
        boundsheet += "Sheet477";
        record(0x0085, boundsheet);
        std::string sst;
        Fmt477Put32(sst, 1);
        Fmt477Put32(sst, 1);
        std::wstring cellText = L"XlsNeedle477 cell";
        Fmt477Put16(sst, (uint16_t)cellText.size());
        sst.push_back(1);                     // UTF-16
        for (wchar_t wc : cellText) Fmt477Put16(sst, (uint16_t)wc);
        record(0x00FC, sst);
        std::string bofSheet = bof;
        Fmt477Wr16(bofSheet, 2, 0x0010);
        record(0x0809, bofSheet);
        std::string labelsst(10, '\0');
        record(0x00FD, labelsst);
        std::string label(8, '\0');
        std::string labelText = "XlsLabel477";
        Fmt477Wr16(label, 6, (uint16_t)labelText.size());
        label += labelText;
        record(0x0204, label);
        record(0x000A, "");
        std::wstring path = makeFile(
            L".xls", Fmt477BuildCfb({ { L"Workbook", wb } }));
        bool hit = UltraGrepLegacyOffice477(path, L"XlsNeedle477", opts, line,
                                            snippet, where);
        check("xls-sst", hit && where == L"Sheet477");
        check("xls-label",
              UltraGrepLegacyOffice477(path, L"XlsLabel477", opts, line,
                                       snippet, where));
    }
    // .ppt text atoms inside a container record.
    {
        std::string inner;
        std::wstring chars = L"PptNeedle477 text";
        Fmt477Put16(inner, 0);
        Fmt477Put16(inner, 0x0FA0);
        Fmt477Put32(inner, (uint32_t)(chars.size() * 2));
        for (wchar_t wc : chars) Fmt477Put16(inner, (uint16_t)wc);
        std::string bytes = "PptBytes477";
        Fmt477Put16(inner, 0);
        Fmt477Put16(inner, 0x0FA8);
        Fmt477Put32(inner, (uint32_t)bytes.size());
        inner += bytes;
        std::string ppt;
        Fmt477Put16(ppt, 0x000F);
        Fmt477Put16(ppt, 0x03EE);
        Fmt477Put32(ppt, (uint32_t)inner.size());
        ppt += inner;
        std::wstring path = makeFile(
            L".ppt", Fmt477BuildCfb({ { L"PowerPoint Document", ppt } }));
        check("ppt-atoms",
              UltraGrepLegacyOffice477(path, L"PptNeedle477", opts, line,
                                       snippet, where) &&
                  UltraGrepLegacyOffice477(path, L"PptBytes477", opts, line,
                                           snippet, where));
    }
    // (d) TAR (+ pax path) and (h) GZIP / TGZ.
    std::string tarData;
    {
        tarData = Fmt477TarEntry("note.txt", '0',
                                 "first line\nTarNeedle477 here\n");
        std::string pax = "path=deep/pax477.txt\n";
        pax = std::to_string(pax.size() + 3) + " " + pax;
        tarData += Fmt477TarEntry("paxhdr", 'x', pax);
        tarData += Fmt477TarEntry("ignored.txt", '0', "PaxNeedle477\n");
        tarData.append(1024, '\0');
        std::wstring path = makeFile(L".tar", tarData);
        bool hit = UltraGrepArchive477(path, L"TarNeedle477", opts, line,
                                       snippet, where);
        check("tar", hit && where == L"note.txt" && line == 2);
        hit = UltraGrepArchive477(path, L"PaxNeedle477", opts, line, snippet,
                                  where);
        check("tar-pax", hit && where == L"deep/pax477.txt");
    }
    {
        std::string text = "gzip body GzipNeedle477\n";
        std::string gz("\x1F\x8B\x08\x08\x00\x00\x00\x00\x00\x03", 10);
        gz += "note.txt";
        gz.push_back('\0');
        gz += Fmt477DeflateStored(text);
        Fmt477Put32(gz, Fmt477Crc32((const BYTE*)text.data(), text.size()) ^
                            0xFFFFFFFFu);
        Fmt477Put32(gz, (uint32_t)text.size());
        std::wstring path = makeFile(L".gz", gz);
        bool hit = UltraGrepArchive477(path, L"GzipNeedle477", opts, line,
                                       snippet, where);
        check("gzip", hit && where == L"note.txt");
        std::string tgz("\x1F\x8B\x08\x00\x00\x00\x00\x00\x00\x03", 10);
        tgz += Fmt477DeflateStored(tarData);
        Fmt477Put32(tgz, Fmt477Crc32((const BYTE*)tarData.data(),
                                     tarData.size()) ^ 0xFFFFFFFFu);
        Fmt477Put32(tgz, (uint32_t)tarData.size());
        std::wstring tgzPath = makeFile(L".tgz", tgz);
        hit = UltraGrepArchive477(tgzPath, L"TarNeedle477", opts, line,
                                  snippet, where);
        check("tgz", hit && where == L"note.txt");
    }
    // (e) CAB stored + MSZIP (multi-block).
    for (int compression = 0; compression <= 1; ++compression) {
        std::string text(40000, 'x');
        text.replace(39000, 12, "CabNeedle477");
        text[100] = '\n';
        std::vector<std::string> blocks;
        if (compression == 0) {
            blocks.push_back(text);
        } else {
            for (size_t at = 0; at < text.size(); at += 32768) {
                size_t take = Fmt477Min(text.size() - at, (size_t)32768);
                blocks.push_back("CK" +
                                 Fmt477DeflateStored(text.substr(at, take)));
            }
        }
        std::string name = "note.txt";
        size_t coffFiles = 36 + 8;
        size_t dataStart = coffFiles + 16 + name.size() + 1;
        std::string cab(36, '\0');
        memcpy(&cab[0], "MSCF", 4);
        size_t total = dataStart;
        for (auto& b : blocks) total += 8 + b.size();
        Fmt477Wr32(cab, 8, (uint32_t)total);
        Fmt477Wr32(cab, 16, (uint32_t)coffFiles);
        cab[24] = 3;
        cab[25] = 1;
        Fmt477Wr16(cab, 26, 1);
        Fmt477Wr16(cab, 28, 1);
        Fmt477Put32(cab, (uint32_t)dataStart);
        Fmt477Put16(cab, (uint16_t)blocks.size());
        Fmt477Put16(cab, (uint16_t)compression);
        Fmt477Put32(cab, (uint32_t)text.size());
        Fmt477Put32(cab, 0);
        Fmt477Put16(cab, 0);
        Fmt477Put16(cab, 0);
        Fmt477Put16(cab, 0);
        Fmt477Put16(cab, 0);
        cab += name;
        cab.push_back('\0');
        size_t remaining = text.size();
        for (auto& b : blocks) {
            size_t uncomp = compression == 0
                                ? text.size()
                                : Fmt477Min(remaining, (size_t)32768);
            remaining -= uncomp;
            Fmt477Put32(cab, 0);
            Fmt477Put16(cab, (uint16_t)b.size());
            Fmt477Put16(cab, (uint16_t)uncomp);
            cab += b;
        }
        std::wstring path = makeFile(L".cab", cab);
        bool hit = UltraGrepArchive477(path, L"CabNeedle477", opts, line,
                                       snippet, where);
        check(compression == 0 ? "cab-stored" : "cab-mszip",
              hit && where == L"note.txt");
    }
    // (f) 7z stored (Copy coder).
    {
        std::string text = "seven zip body SevenZipNeedle477\n";
        std::string header;
        header.push_back(0x01);
        header.push_back(0x04);
        header.push_back(0x06);
        Fmt477Put7zNum(header, 0);
        Fmt477Put7zNum(header, 1);
        header.push_back(0x09);
        Fmt477Put7zNum(header, text.size());
        header.push_back(0x00);
        header.push_back(0x07);
        header.push_back(0x0B);
        Fmt477Put7zNum(header, 1);
        header.push_back(0);
        Fmt477Put7zNum(header, 1);
        header.push_back(0x01);
        header.push_back(0x00);
        header.push_back(0x0C);
        Fmt477Put7zNum(header, text.size());
        header.push_back(0x00);
        header.push_back(0x00);
        header.push_back(0x05);
        Fmt477Put7zNum(header, 1);
        header.push_back(0x11);
        std::wstring name = L"note.txt";
        Fmt477Put7zNum(header, 1 + (name.size() + 1) * 2);
        header.push_back(0);
        for (wchar_t wc : name) Fmt477Put16(header, (uint16_t)wc);
        Fmt477Put16(header, 0);
        header.push_back(0x00);
        header.push_back(0x00);
        std::string file;
        static const BYTE kSig[6] = { '7', 'z', 0xBC, 0xAF, 0x27, 0x1C };
        file.append((const char*)kSig, 6);
        file.push_back(0);
        file.push_back(4);
        std::string startHeader;
        Fmt477Put64(startHeader, text.size());
        Fmt477Put64(startHeader, header.size());
        Fmt477Put32(startHeader,
                    Fmt477Crc32((const BYTE*)header.data(), header.size()) ^
                        0xFFFFFFFFu);
        Fmt477Put32(file, Fmt477Crc32((const BYTE*)startHeader.data(),
                                      startHeader.size()) ^ 0xFFFFFFFFu);
        file += startHeader;
        file += text;
        file += header;
        std::wstring path = makeFile(L".7z", file);
        bool hit = UltraGrepArchive477(path, L"SevenZipNeedle477", opts, line,
                                       snippet, where);
        check("7z-stored", hit && where == L"note.txt");
    }
    // (g) RAR4 + RAR5 stored.
    {
        std::string text = "rar body RarNeedle477\n";
        std::string name = "note.txt";
        std::string rar("Rar!\x1A\x07\x00", 7);
        Fmt477Put16(rar, 0);
        rar.push_back(0x73);
        Fmt477Put16(rar, 0);
        Fmt477Put16(rar, 13);
        Fmt477Put16(rar, 0);
        Fmt477Put32(rar, 0);
        Fmt477Put16(rar, 0);
        rar.push_back(0x74);
        Fmt477Put16(rar, 0x8000);
        Fmt477Put16(rar, (uint16_t)(7 + 4 + 25 + name.size()));
        Fmt477Put32(rar, (uint32_t)text.size());
        Fmt477Put32(rar, (uint32_t)text.size());
        Fmt477Put32(rar, (uint32_t)text.size());
        rar.push_back(2);
        Fmt477Put32(rar, 0);
        Fmt477Put32(rar, 0);
        rar.push_back(29);
        rar.push_back(0x30);
        Fmt477Put16(rar, (uint16_t)name.size());
        Fmt477Put32(rar, 0);
        rar += name;
        rar += text;
        Fmt477Put16(rar, 0);
        rar.push_back(0x7B);
        Fmt477Put16(rar, 0);
        Fmt477Put16(rar, 7);
        std::wstring path = makeFile(L".rar", rar);
        bool hit = UltraGrepArchive477(path, L"RarNeedle477", opts, line,
                                       snippet, where);
        check("rar4-stored", hit && where == L"note.txt");
    }
    {
        std::string text = "rar5 body Rar5Needle477\n";
        std::string name = "note.txt";
        std::string rar("Rar!\x1A\x07\x01\x00", 8);
        auto block = [&](const std::string& headerBody,
                         const std::string& data) {
            Fmt477Put32(rar, 0);
            Fmt477PutVint(rar, headerBody.size());
            rar += headerBody;
            rar += data;
        };
        std::string mainHdr;
        Fmt477PutVint(mainHdr, 1);
        Fmt477PutVint(mainHdr, 0);
        Fmt477PutVint(mainHdr, 0);
        block(mainHdr, "");
        std::string fileHdr;
        Fmt477PutVint(fileHdr, 2);
        Fmt477PutVint(fileHdr, 0x0002);
        Fmt477PutVint(fileHdr, text.size());
        Fmt477PutVint(fileHdr, 0);
        Fmt477PutVint(fileHdr, text.size());
        Fmt477PutVint(fileHdr, 0);
        Fmt477PutVint(fileHdr, 0);
        Fmt477PutVint(fileHdr, 0);
        Fmt477PutVint(fileHdr, name.size());
        fileHdr += name;
        block(fileHdr, text);
        std::string endHdr;
        Fmt477PutVint(endHdr, 5);
        Fmt477PutVint(endHdr, 0);
        Fmt477PutVint(endHdr, 0);
        block(endHdr, "");
        std::wstring path = makeFile(L".rar", rar);
        bool hit = UltraGrepArchive477(path, L"Rar5Needle477", opts, line,
                                       snippet, where);
        check("rar5-stored", hit && where == L"note.txt");
    }
    // XZ with an LZMA2 uncompressed chunk.
    {
        std::string text = "xz body XzNeedle477\n";
        std::string xz;
        static const BYTE kMagic[6] = { 0xFD, '7', 'z', 'X', 'Z', 0x00 };
        xz.append((const char*)kMagic, 6);
        std::string streamFlags("\x00\x01", 2);
        xz += streamFlags;
        Fmt477Put32(xz, Fmt477Crc32((const BYTE*)streamFlags.data(), 2) ^
                            0xFFFFFFFFu);
        std::string blockHeader;
        blockHeader.push_back(0x00);
        Fmt477PutVint(blockHeader, 0x21);
        Fmt477PutVint(blockHeader, 1);
        blockHeader.push_back(0);
        size_t headerTotal = 1 + blockHeader.size() + 4;
        size_t paddedHeader = (headerTotal + 3) & ~(size_t)3;
        blockHeader.resize(paddedHeader - 1 - 4, '\0');
        xz.push_back((char)(paddedHeader / 4 - 1));
        std::string headerForCrc = xz.substr(xz.size() - 1) + blockHeader;
        xz += blockHeader;
        Fmt477Put32(xz, Fmt477Crc32((const BYTE*)headerForCrc.data(),
                                    headerForCrc.size()) ^ 0xFFFFFFFFu);
        std::string lzma2;
        lzma2.push_back(0x01);
        lzma2.push_back((char)((text.size() - 1) >> 8));
        lzma2.push_back((char)(text.size() - 1));
        lzma2 += text;
        lzma2.push_back(0x00);
        xz += lzma2;
        xz.resize(xz.size() + (4 - lzma2.size() % 4) % 4, '\0');
        Fmt477Put32(xz, Fmt477Crc32((const BYTE*)text.data(), text.size()) ^
                            0xFFFFFFFFu);
        std::string index;
        index.push_back(0x00);
        Fmt477PutVint(index, 1);
        uint64_t unpadded = paddedHeader + lzma2.size() + 4;
        Fmt477PutVint(index, unpadded);
        Fmt477PutVint(index, text.size());
        index.resize((index.size() + 3) & ~(size_t)3, '\0');
        std::string indexWithCrc = index;
        Fmt477Put32(indexWithCrc,
                    Fmt477Crc32((const BYTE*)index.data(), index.size()) ^
                        0xFFFFFFFFu);
        xz += indexWithCrc;
        std::string footerTail;
        Fmt477Put32(footerTail, (uint32_t)(indexWithCrc.size() / 4 - 1));
        footerTail += streamFlags;
        Fmt477Put32(xz, Fmt477Crc32((const BYTE*)footerTail.data(),
                                    footerTail.size()) ^ 0xFFFFFFFFu);
        xz += footerTail;
        xz += "YZ";
        std::wstring path = makeFile(L".xz", xz);
        bool hit = UltraGrepArchive477(path, L"XzNeedle477", opts, line,
                                       snippet, where);
        check("xz", hit);
    }
    // Real .bz2 from Python bz2 module, plaintext 'BzipNeedle478 hello...' x4 (80 bytes)
    static const BYTE kBzip2Fixture[] = {
        0x42, 0x5A, 0x68, 0x39, 0x31, 0x41, 0x59, 0x26, 0x53, 0x59, 0xC3, 0xDB, 0x16, 0xC7, 0x00, 0x00,
        0x11, 0xDD, 0x80, 0x00, 0x10, 0x40, 0x00, 0x04, 0xC0, 0x10, 0x01, 0x06, 0x64, 0xD0, 0x90, 0x20,
        0x00, 0x50, 0xA1, 0xA6, 0x98, 0x00, 0x0A, 0xA4, 0x86, 0x23, 0x08, 0xF5, 0x2E, 0x54, 0xD1, 0x1E,
        0x16, 0x2E, 0x58, 0xD9, 0xB2, 0xA5, 0x0A, 0x19, 0x34, 0x46, 0x48, 0x93, 0xE3, 0x65, 0x88, 0xB8,
        0x89, 0x24, 0xF4, 0xEC, 0x93, 0xF1, 0x77, 0x24, 0x53, 0x85, 0x09, 0x0C, 0x3D, 0xB1, 0x6C, 0x70,
    };
    // Real .tar.bz2 from Python tarfile+bz2, note.txt with TarBzipNeedle478 (131 bytes)
    static const BYTE kTarBzip2Fixture[] = {
        0x42, 0x5A, 0x68, 0x39, 0x31, 0x41, 0x59, 0x26, 0x53, 0x59, 0xE9, 0xBD, 0x51, 0x8C, 0x00, 0x00,
        0x79, 0xDF, 0x80, 0xCA, 0x90, 0x40, 0x01, 0x4F, 0xC0, 0x10, 0x01, 0x04, 0x40, 0x76, 0x25, 0xDE,
        0x70, 0x08, 0x08, 0x20, 0x00, 0x74, 0x1A, 0x53, 0x6A, 0x1A, 0x0C, 0x41, 0xA1, 0xA0, 0x34, 0xD3,
        0x10, 0x4A, 0x24, 0x1A, 0x68, 0x0D, 0x00, 0x00, 0x03, 0xEE, 0x5C, 0x31, 0x04, 0x06, 0xC2, 0x82,
        0x08, 0x4B, 0xC4, 0xF2, 0x15, 0x4C, 0xE6, 0xA0, 0x20, 0xA2, 0xA8, 0xF6, 0x79, 0xCB, 0xB5, 0x7B,
        0x44, 0x8D, 0x42, 0x0E, 0x41, 0x04, 0x37, 0x36, 0x68, 0xCB, 0x4D, 0x38, 0xD8, 0x75, 0x5E, 0xA5,
        0x24, 0x34, 0x38, 0xC5, 0xDE, 0xD2, 0xF3, 0xE2, 0x41, 0xEE, 0x7C, 0x20, 0x20, 0x51, 0x94, 0xA7,
        0x84, 0x67, 0x92, 0xD5, 0x3D, 0x48, 0x88, 0x0F, 0xC5, 0xDC, 0x91, 0x4E, 0x14, 0x24, 0x3A, 0x6F,
        0x54, 0x63, 0x00,
    };
    // Real multi-member gzip from Python gzip: a.txt + b.txt (needle in 2nd) (85 bytes)
    static const BYTE kMultiGzipFixture[] = {
        0x1F, 0x8B, 0x08, 0x08, 0x00, 0x00, 0x00, 0x00, 0x02, 0xFF, 0x61, 0x2E, 0x74, 0x78, 0x74, 0x00,
        0x4B, 0xCB, 0x2C, 0x2A, 0x2E, 0x51, 0xC8, 0x4D, 0xCD, 0x4D, 0x4A, 0x2D, 0xE2, 0x02, 0x00, 0xA7,
        0xF4, 0x85, 0x0A, 0x0D, 0x00, 0x00, 0x00, 0x1F, 0x8B, 0x08, 0x08, 0x00, 0x00, 0x00, 0x00, 0x02,
        0xFF, 0x62, 0x2E, 0x74, 0x78, 0x74, 0x00, 0x2B, 0x4E, 0x4D, 0xCE, 0xCF, 0x4B, 0x51, 0x70, 0xAF,
        0xCA, 0x2C, 0xF0, 0x2D, 0xCD, 0x29, 0xC9, 0x34, 0x31, 0xB7, 0xE0, 0x02, 0x00, 0xFF, 0xD5, 0xE9,
        0x67, 0x14, 0x00, 0x00, 0x00,
    };
    // Real .xz from Python lzma FILTER_X86+FILTER_LZMA2, CHECK_SHA256 (220 bytes)
    static const BYTE kXzBcjFixture[] = {
        0xFD, 0x37, 0x7A, 0x58, 0x5A, 0x00, 0x00, 0x0A, 0xE1, 0xFB, 0x0C, 0xA1, 0x02, 0x01, 0x04, 0x00,
        0x21, 0x01, 0x16, 0x00, 0x0D, 0x86, 0x35, 0x1F, 0xE0, 0x05, 0x43, 0x00, 0xC3, 0x5D, 0x00, 0x29,
        0x9D, 0x08, 0x27, 0x54, 0x56, 0xC9, 0x93, 0xDE, 0x23, 0xE2, 0x8C, 0x46, 0x0A, 0x42, 0x5C, 0x34,
        0x1A, 0x9D, 0x89, 0xD5, 0x56, 0x67, 0x59, 0xE7, 0x4B, 0x2F, 0x33, 0xC1, 0x28, 0xCC, 0xD3, 0x86,
        0x44, 0xD4, 0x1B, 0xF9, 0x65, 0x0D, 0xDB, 0x88, 0x1D, 0xD0, 0x05, 0x00, 0xFF, 0xCC, 0x63, 0xF8,
        0x6F, 0xB8, 0xB5, 0xBD, 0xD7, 0xD8, 0xA9, 0x14, 0x20, 0x54, 0x79, 0xB2, 0x2A, 0x2A, 0xE0, 0xB5,
        0x3E, 0x53, 0x87, 0x0E, 0x84, 0xE7, 0xB9, 0xC1, 0x13, 0xDB, 0x97, 0x09, 0xDF, 0xF8, 0x31, 0xD1,
        0xBB, 0xE1, 0xCF, 0x21, 0x76, 0x67, 0xBE, 0x83, 0x78, 0xF6, 0x22, 0xE6, 0x8B, 0x40, 0x52, 0xE4,
        0x91, 0x47, 0x30, 0xA0, 0x8C, 0xE4, 0x72, 0xF3, 0xA2, 0x18, 0x6E, 0xA3, 0x2B, 0x26, 0x2D, 0x86,
        0x93, 0xB5, 0x85, 0xFB, 0xBF, 0x73, 0xC6, 0x80, 0x36, 0x31, 0x22, 0x09, 0x16, 0xCE, 0x04, 0x3B,
        0x4C, 0xF6, 0x5A, 0xEA, 0x5F, 0xFB, 0xC0, 0xA2, 0x37, 0x31, 0x9F, 0x2E, 0x19, 0x6A, 0x09, 0x53,
        0x33, 0x4C, 0x70, 0xE0, 0xD8, 0x43, 0x34, 0xA6, 0x6A, 0x1B, 0x4D, 0xCD, 0x01, 0x68, 0x4E, 0x21,
        0x98, 0x9C, 0xE7, 0x9A, 0x31, 0xB7, 0x14, 0xB6, 0x36, 0xC4, 0x63, 0xA7, 0x41, 0x29, 0xF4, 0x52,
        0xC5, 0xB0, 0xD5, 0x2F, 0x99, 0x40, 0x8C, 0xD0, 0x1D, 0xC6, 0x9F, 0xB7, 0x71, 0x73, 0x5B, 0xFD,
        0x76, 0x60, 0x00, 0x00, 0xFD, 0x97, 0xD6, 0x4D, 0xDD, 0xE6, 0xB9, 0xB9, 0x5C, 0x10, 0x3C, 0x9B,
        0x34, 0x42, 0xC6, 0x54, 0x8A, 0x77, 0xA1, 0xD8, 0x20, 0x55, 0xD2, 0x90, 0x46, 0x86, 0xAF, 0xD0,
        0x65, 0x9A, 0x38, 0x82, 0x00, 0x01, 0xF7, 0x01, 0xC4, 0x0A, 0x00, 0x00, 0x4B, 0x28, 0x1A, 0x02,
        0xB6, 0xE9, 0xDF, 0x1C, 0x02, 0x00, 0x00, 0x00, 0x00, 0x0A, 0x59, 0x5A,
    };
    // Real .xz from Python lzma, CHECK_CRC64 (84 bytes)
    static const BYTE kXzCrc64Fixture[] = {
        0xFD, 0x37, 0x7A, 0x58, 0x5A, 0x00, 0x00, 0x04, 0xE6, 0xD6, 0xB4, 0x46, 0x02, 0x00, 0x21, 0x01,
        0x16, 0x00, 0x00, 0x00, 0x74, 0x2F, 0xE5, 0xA3, 0x01, 0x00, 0x19, 0x78, 0x7A, 0x20, 0x63, 0x72,
        0x63, 0x36, 0x34, 0x20, 0x58, 0x7A, 0x43, 0x72, 0x63, 0x36, 0x34, 0x4E, 0x65, 0x65, 0x64, 0x6C,
        0x65, 0x34, 0x37, 0x38, 0x0A, 0x00, 0x00, 0x00, 0x8C, 0xF9, 0x10, 0x56, 0x47, 0xAD, 0x1C, 0x41,
        0x00, 0x01, 0x32, 0x1A, 0x20, 0x18, 0x94, 0x30, 0x1F, 0xB6, 0xF3, 0x7D, 0x01, 0x00, 0x00, 0x00,
        0x00, 0x04, 0x59, 0x5A,
    };
    // Real 7z (7-Zip 23.01) BZip2 coder, note.txt with needle478 (680 bytes)
    static const BYTE k7zBzip2Fixture[] = {
        0x37, 0x7A, 0xBC, 0xAF, 0x27, 0x1C, 0x00, 0x04, 0x5C, 0x36, 0xF8, 0x3E, 0x5A, 0x02, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x5A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x9A, 0x65, 0x9E, 0x5C,
        0x42, 0x5A, 0x68, 0x39, 0x31, 0x41, 0x59, 0x26, 0x53, 0x59, 0x77, 0x42, 0x41, 0x9B, 0x00, 0x00,
        0xCC, 0x7F, 0xFF, 0xE0, 0x52, 0xA0, 0x51, 0x52, 0x47, 0x94, 0xEA, 0x46, 0xA0, 0x6E, 0x23, 0xBF,
        0xFF, 0xDE, 0x42, 0xC2, 0x28, 0x64, 0x01, 0x59, 0x01, 0xB0, 0x2C, 0x10, 0x81, 0xBC, 0xE9, 0xC2,
        0x66, 0xA3, 0x11, 0xC0, 0x02, 0x59, 0x70, 0x1C, 0x1B, 0xA2, 0x2A, 0x7E, 0x8D, 0x25, 0x1A, 0x00,
        0x0D, 0x06, 0x80, 0x00, 0x06, 0x98, 0x01, 0xA0, 0x00, 0x00, 0x00, 0x68, 0x1A, 0x69, 0xA0, 0x1A,
        0x11, 0x3C, 0x41, 0x2A, 0x40, 0x00, 0x03, 0xD4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00,
        0x00, 0x00, 0x19, 0xAA, 0xA8, 0x00, 0x00, 0x01, 0x90, 0x00, 0x01, 0xA6, 0x80, 0x00, 0x1A, 0x00,
        0xD1, 0xA1, 0xEA, 0x00, 0xD1, 0xA0, 0xF5, 0x18, 0x02, 0x2A, 0x35, 0x53, 0xF5, 0x31, 0x22, 0x67,
        0xA9, 0x3F, 0x54, 0x68, 0x34, 0xF5, 0x00, 0x00, 0x00, 0x00, 0x00, 0x19, 0x0D, 0x03, 0x47, 0xA4,
        0xF5, 0x34, 0x00, 0xC0, 0x3C, 0xED, 0x2B, 0xF8, 0xFC, 0x3F, 0x26, 0x56, 0xC4, 0x91, 0xDD, 0x6B,
        0x23, 0xA6, 0xEF, 0x4B, 0x42, 0x4C, 0xAB, 0xAE, 0x68, 0x20, 0xF7, 0xF5, 0xCC, 0x8D, 0x15, 0x45,
        0x40, 0x0D, 0x08, 0x63, 0x01, 0x02, 0x10, 0x81, 0x08, 0x18, 0x81, 0x8C, 0x49, 0x39, 0x23, 0x69,
        0x4A, 0x12, 0x51, 0xE6, 0x63, 0x7C, 0xC7, 0xD5, 0xCF, 0xC0, 0xDD, 0xFE, 0x8D, 0x2E, 0x5F, 0x26,
        0xF2, 0x89, 0xDF, 0x5B, 0xF9, 0x67, 0x4A, 0x2E, 0x1B, 0xE0, 0x0C, 0xAA, 0x35, 0x6E, 0x0D, 0x58,
        0xBE, 0x47, 0xEE, 0x39, 0x08, 0x13, 0xF0, 0x10, 0x16, 0x42, 0x41, 0x30, 0x50, 0x91, 0x11, 0x88,
        0x0E, 0x64, 0xB5, 0x31, 0xA2, 0x5D, 0xE8, 0x8A, 0x58, 0x64, 0x12, 0x96, 0x80, 0x38, 0x41, 0xD2,
        0x07, 0x10, 0x38, 0x81, 0xD1, 0x07, 0x3E, 0x80, 0xC8, 0x1A, 0xCA, 0xEC, 0x9C, 0xE5, 0x78, 0x18,
        0x89, 0x58, 0x8E, 0x72, 0x34, 0xCF, 0x46, 0x54, 0xA1, 0x8E, 0x0C, 0xE7, 0x13, 0x32, 0x41, 0x8B,
        0x72, 0x8B, 0x6E, 0x32, 0xE4, 0x14, 0xBB, 0x1A, 0x77, 0x45, 0xE2, 0xAA, 0x50, 0x9C, 0x55, 0x3A,
        0x11, 0x29, 0x59, 0x42, 0x57, 0x23, 0xA4, 0x0C, 0x19, 0x16, 0xA3, 0xF5, 0x07, 0x31, 0x19, 0xA3,
        0x34, 0x6D, 0x06, 0xE0, 0x74, 0x01, 0xB0, 0x06, 0xFE, 0x70, 0x0D, 0xFA, 0x81, 0x98, 0x30, 0x68,
        0xDF, 0x06, 0xF0, 0x37, 0xAB, 0x07, 0x0F, 0xD1, 0x1A, 0xC1, 0xC7, 0x06, 0x01, 0xCC, 0x80, 0x66,
        0x0D, 0x40, 0xE1, 0x01, 0xCD, 0x07, 0x10, 0x36, 0x83, 0x58, 0x35, 0x03, 0x00, 0xEE, 0x01, 0xC0,
        0x0C, 0xC1, 0xFB, 0x03, 0x60, 0x35, 0x03, 0x00, 0xC8, 0x07, 0x4C, 0x1A, 0xB0, 0x83, 0x20, 0x1C,
        0xA0, 0x74, 0xC1, 0xBE, 0x0E, 0x5D, 0xD9, 0x20, 0xD8, 0x0C, 0x10, 0x4B, 0x7A, 0x66, 0xCE, 0x53,
        0x96, 0x09, 0xCB, 0x03, 0x1C, 0x05, 0x0C, 0x04, 0xB7, 0x25, 0xCA, 0x42, 0x1A, 0xA4, 0x44, 0xCB,
        0x43, 0xBB, 0xD4, 0x98, 0xA8, 0x49, 0x95, 0x50, 0x0A, 0xA2, 0x51, 0x56, 0x8B, 0xD4, 0x34, 0x09,
        0x33, 0x7A, 0x61, 0x74, 0x83, 0xD4, 0x59, 0x34, 0xA4, 0x99, 0xE6, 0xA2, 0x1E, 0x03, 0x82, 0xF3,
        0x12, 0x4A, 0x4F, 0x02, 0x44, 0xA6, 0xAB, 0x22, 0x5A, 0x64, 0xCB, 0x42, 0x9A, 0x15, 0x0A, 0x28,
        0x29, 0x7C, 0x18, 0x41, 0x90, 0x36, 0x20, 0x02, 0x41, 0x36, 0x16, 0x25, 0x8D, 0x81, 0xB0, 0x13,
        0x7A, 0x62, 0x24, 0x10, 0x04, 0x53, 0xAB, 0x9C, 0x20, 0x58, 0x27, 0x64, 0x65, 0xE2, 0xA9, 0xDE,
        0x51, 0xBC, 0x9B, 0x98, 0x64, 0xAE, 0x5D, 0xD3, 0x4D, 0x34, 0xA9, 0x05, 0xD5, 0xC4, 0xD0, 0x76,
        0x96, 0x98, 0x12, 0xA9, 0xE9, 0x99, 0xC5, 0xAA, 0x21, 0x00, 0x61, 0x41, 0x24, 0x74, 0x09, 0x88,
        0xE2, 0x7D, 0xA0, 0x20, 0x40, 0x21, 0x98, 0x33, 0x04, 0x18, 0xC2, 0xBE, 0x05, 0xDA, 0x36, 0xC8,
        0xA7, 0xAE, 0x4C, 0xB5, 0x55, 0x57, 0x99, 0x5D, 0xDC, 0xCB, 0x26, 0xAA, 0x83, 0xEE, 0x23, 0x4D,
        0xAA, 0x2C, 0x60, 0x21, 0x03, 0x01, 0x08, 0x10, 0xD0, 0x30, 0x43, 0x06, 0x43, 0x46, 0x18, 0x73,
        0xEA, 0xD1, 0xD2, 0x6D, 0x2E, 0x62, 0xFF, 0xEA, 0xFB, 0x9C, 0xC3, 0x0D, 0x2F, 0x36, 0x4F, 0x60,
        0xBB, 0x92, 0x29, 0xC2, 0x84, 0x83, 0xBA, 0x12, 0x0C, 0xD8, 0x01, 0x04, 0x06, 0x00, 0x01, 0x09,
        0x82, 0x5A, 0x00, 0x07, 0x0B, 0x01, 0x00, 0x01, 0x03, 0x04, 0x02, 0x02, 0x0C, 0x85, 0xF9, 0x00,
        0x08, 0x0A, 0x01, 0xE1, 0x91, 0xCE, 0x27, 0x00, 0x00, 0x05, 0x01, 0x19, 0x0A, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x13, 0x00, 0x6E, 0x00, 0x6F, 0x00, 0x74, 0x00,
        0x65, 0x00, 0x2E, 0x00, 0x74, 0x00, 0x78, 0x00, 0x74, 0x00, 0x00, 0x00, 0x19, 0x00, 0x14, 0x0A,
        0x01, 0x00, 0xBA, 0x6F, 0xD2, 0xD0, 0xBD, 0x90, 0xDD, 0x01, 0x15, 0x06, 0x01, 0x00, 0x20, 0x80,
        0xB0, 0x81, 0x00, 0x00,
    };
    // Real 7z (7-Zip) LZMA2+BCJ coders, note.txt with needle478 (780 bytes)
    static const BYTE k7zBcjFixture[] = {
        0x37, 0x7A, 0xBC, 0xAF, 0x27, 0x1C, 0x00, 0x04, 0xBA, 0xEC, 0xB9, 0x8E, 0x40, 0x02, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x5A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x6C, 0x58, 0x6D, 0x22,
        0xE0, 0x05, 0xF8, 0x02, 0x38, 0x5D, 0x00, 0x29, 0x9D, 0x08, 0x27, 0x54, 0x56, 0xC9, 0x93, 0xDE,
        0x23, 0xE2, 0x8C, 0x46, 0x04, 0x79, 0x43, 0x29, 0x1D, 0xBF, 0x4E, 0xC6, 0x20, 0x7F, 0x93, 0x4C,
        0xF4, 0xB2, 0x16, 0x42, 0x3A, 0x12, 0xF9, 0xC0, 0xF5, 0x2B, 0x6B, 0x77, 0x43, 0x25, 0x4A, 0x8B,
        0xD3, 0xBC, 0x48, 0xBE, 0x70, 0x5A, 0x3C, 0x6C, 0x82, 0xE0, 0xE9, 0x7E, 0xEB, 0x20, 0xDC, 0x25,
        0xD7, 0xA5, 0xDF, 0xFC, 0x6C, 0x48, 0xEE, 0x7D, 0x84, 0xCA, 0x36, 0x4A, 0x39, 0xC7, 0xD9, 0xF3,
        0x3E, 0xA5, 0xF8, 0xB7, 0x14, 0x80, 0x63, 0x34, 0xCB, 0xC3, 0x17, 0xB7, 0x53, 0x35, 0xFD, 0x8E,
        0xCB, 0xE2, 0xED, 0xBB, 0x46, 0x07, 0x99, 0x50, 0x75, 0xCB, 0x6C, 0x10, 0x26, 0xC4, 0x09, 0x85,
        0x29, 0xB0, 0x31, 0x11, 0xD5, 0xEB, 0xCD, 0xD0, 0x7E, 0xCF, 0x70, 0x52, 0xB6, 0xA6, 0x5E, 0x75,
        0x04, 0xE3, 0x9E, 0xF9, 0x57, 0x86, 0x12, 0xF3, 0x58, 0xC0, 0x83, 0x23, 0xB1, 0x2A, 0x5F, 0x52,
        0x48, 0xCE, 0xE0, 0xB8, 0x2C, 0x3B, 0x62, 0x91, 0x28, 0x5B, 0xF0, 0x94, 0x60, 0xAE, 0xBE, 0x8A,
        0xD6, 0x4A, 0x5B, 0x11, 0x13, 0xF9, 0xE0, 0x39, 0x7F, 0x00, 0x02, 0x06, 0x00, 0x4D, 0xC0, 0xE8,
        0xDB, 0x64, 0xF6, 0x2F, 0x69, 0x4B, 0xA6, 0xE6, 0xE0, 0x59, 0x46, 0x55, 0x2C, 0x45, 0x4D, 0x83,
        0xE6, 0x6C, 0xC6, 0x93, 0xAF, 0x1B, 0xD2, 0x9B, 0x88, 0xD5, 0x3B, 0x3F, 0xEA, 0x17, 0xB3, 0x7D,
        0xF7, 0x2E, 0xFB, 0x0D, 0x4B, 0x00, 0x6A, 0x3D, 0x54, 0x2C, 0xF5, 0x17, 0x2C, 0x54, 0x0A, 0x6E,
        0x93, 0xAC, 0xFA, 0xD3, 0x3F, 0xDA, 0xCB, 0x60, 0xC9, 0xF3, 0x14, 0xBE, 0x16, 0xFD, 0xBC, 0xE7,
        0xA4, 0x35, 0xE0, 0x7A, 0x4C, 0x05, 0xF6, 0x40, 0x1D, 0x36, 0xAD, 0x76, 0x1D, 0x9A, 0x93, 0x08,
        0x83, 0xE2, 0x2D, 0xC3, 0x73, 0xC8, 0xD7, 0x23, 0x96, 0xAA, 0x50, 0x16, 0xB3, 0x85, 0x50, 0x1B,
        0xC6, 0xA2, 0xC1, 0xB8, 0x46, 0xD4, 0x13, 0x05, 0xB6, 0xF5, 0x65, 0xF2, 0xC6, 0x20, 0x62, 0xD0,
        0xC1, 0xA9, 0xAE, 0x90, 0x59, 0x1E, 0x6B, 0xF4, 0xC1, 0x3C, 0x4B, 0x15, 0x31, 0xB4, 0xB4, 0xB2,
        0x14, 0x1A, 0x52, 0x7F, 0xE1, 0x89, 0xF7, 0xB7, 0x5B, 0x7E, 0x5A, 0x75, 0x44, 0xDC, 0xD5, 0x20,
        0x37, 0x58, 0xEB, 0x86, 0xAC, 0x17, 0x89, 0x54, 0x85, 0x7D, 0xC1, 0x3C, 0x34, 0x7F, 0x7C, 0x8A,
        0xF8, 0x68, 0x08, 0x98, 0x8F, 0xA3, 0xE5, 0x31, 0x9D, 0x26, 0xCE, 0x7A, 0x1C, 0x05, 0x08, 0x38,
        0x33, 0x84, 0x20, 0x5D, 0xE6, 0x72, 0xAF, 0x53, 0xE4, 0xF9, 0x95, 0x38, 0x6D, 0x69, 0x3F, 0x12,
        0xE2, 0xA3, 0x90, 0xBC, 0x20, 0xF9, 0xDE, 0xD4, 0xAF, 0x42, 0xAC, 0x65, 0xA0, 0x5F, 0xFC, 0xB8,
        0x06, 0x70, 0x74, 0xF0, 0x0B, 0x46, 0xB3, 0xCA, 0x84, 0xCE, 0x81, 0xE2, 0xFF, 0x23, 0x8A, 0xB3,
        0x6B, 0xB2, 0xDE, 0xA5, 0xAB, 0xCC, 0x1F, 0x19, 0xDD, 0xEB, 0x1C, 0x72, 0xA7, 0x78, 0xC7, 0x67,
        0x50, 0x8A, 0xC8, 0xC9, 0x8A, 0x12, 0x36, 0x75, 0x04, 0xFB, 0x81, 0x36, 0x6E, 0x7B, 0x5C, 0xEC,
        0x74, 0xBD, 0x0D, 0xA4, 0xED, 0x3F, 0x7A, 0x89, 0x75, 0x06, 0xE4, 0xC7, 0x5F, 0xE7, 0x3C, 0xC5,
        0xAD, 0x0B, 0x3F, 0x86, 0x5C, 0x17, 0x0A, 0xBD, 0x8B, 0x0A, 0x75, 0xBA, 0x3C, 0xA4, 0x9F, 0x88,
        0xB6, 0x0C, 0xEE, 0x32, 0xF4, 0x39, 0x7D, 0x46, 0x3D, 0x71, 0x1C, 0xFA, 0xE3, 0x7B, 0x56, 0xCB,
        0x3F, 0xB5, 0x86, 0x63, 0xEC, 0xD1, 0xBB, 0x8E, 0x8B, 0xF5, 0xF3, 0x1B, 0xC1, 0x4B, 0x49, 0xA8,
        0x9B, 0x81, 0xEE, 0x7B, 0x74, 0x99, 0xB8, 0x55, 0x3C, 0x90, 0x0C, 0x46, 0xF5, 0xE7, 0x8A, 0x3B,
        0x03, 0xF5, 0xD5, 0xF4, 0xF2, 0xBA, 0x42, 0x94, 0xD8, 0xE9, 0x3A, 0x58, 0xDE, 0x52, 0x58, 0xA5,
        0x56, 0x57, 0x87, 0xDC, 0xC4, 0x16, 0x27, 0x4A, 0xF3, 0xB4, 0x97, 0xC3, 0x51, 0xAD, 0x2B, 0xC9,
        0x33, 0x19, 0xA0, 0xDD, 0x28, 0x1F, 0xBE, 0x62, 0x0C, 0x49, 0x37, 0xF7, 0xDF, 0xDC, 0x69, 0x96,
        0x59, 0x40, 0xA6, 0xD9, 0x3D, 0x9E, 0xDB, 0xA9, 0x7B, 0x32, 0xFD, 0x2F, 0x35, 0x22, 0xA0, 0x00,
        0x01, 0x04, 0x06, 0x00, 0x01, 0x09, 0x82, 0x40, 0x00, 0x07, 0x0B, 0x01, 0x00, 0x02, 0x21, 0x21,
        0x01, 0x00, 0x04, 0x03, 0x03, 0x01, 0x03, 0x01, 0x00, 0x0C, 0x85, 0xF9, 0x85, 0xF9, 0x00, 0x08,
        0x0A, 0x01, 0xE1, 0x91, 0xCE, 0x27, 0x00, 0x00, 0x05, 0x01, 0x19, 0x01, 0x00, 0x11, 0x13, 0x00,
        0x6E, 0x00, 0x6F, 0x00, 0x74, 0x00, 0x65, 0x00, 0x2E, 0x00, 0x74, 0x00, 0x78, 0x00, 0x74, 0x00,
        0x00, 0x00, 0x19, 0x00, 0x14, 0x0A, 0x01, 0x00, 0xBA, 0x6F, 0xD2, 0xD0, 0xBD, 0x90, 0xDD, 0x01,
        0x15, 0x06, 0x01, 0x00, 0x20, 0x80, 0xB0, 0x81, 0x00, 0x00,
    };
    // Real 7z (7-Zip) BCJ2 coder (4 packed streams), note.txt needle478 (6939 bytes)
    static const BYTE k7zBcj2Fixture[] = {
        0x37, 0x7A, 0xBC, 0xAF, 0x27, 0x1C, 0x00, 0x04, 0xC2, 0xD8, 0x95, 0xFC, 0x06, 0x06, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x5A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xC2, 0xC2, 0xC0, 0x76,
        0x53, 0x74, 0x61, 0x72, 0x44, 0x65, 0x73, 0x6B, 0x74, 0x6F, 0x70, 0x20, 0x66, 0x6F, 0x72, 0x6D,
        0x61, 0x74, 0x73, 0x20, 0x6E, 0x65, 0x65, 0x64, 0x6C, 0x65, 0x34, 0x37, 0x38, 0x20, 0x74, 0x65,
        0x78, 0x74, 0x20, 0x6C, 0x69, 0x6E, 0x65, 0x20, 0x66, 0x6F, 0x72, 0x20, 0x67, 0x72, 0x65, 0x70,
        0x20, 0x74, 0x65, 0x73, 0x74, 0x69, 0x6E, 0x67, 0x20, 0x70, 0x75, 0x72, 0x70, 0x6F, 0x73, 0x65,
        0x73, 0x2E, 0x0A, 0x53, 0x74, 0x61, 0x72, 0x44, 0x65, 0x73, 0x6B, 0x74, 0x6F, 0x70, 0x20, 0x66,
        0x6F, 0x72, 0x6D, 0x61, 0x74, 0x73, 0x20, 0x6E, 0x65, 0x65, 0x64, 0x6C, 0x65, 0x34, 0x37, 0x38,
        0x20, 0x74, 0x65, 0x78, 0x74, 0x20, 0x6C, 0x69, 0x6E, 0x65, 0x20, 0x66, 0x6F, 0x72, 0x20, 0x67,
        0x72, 0x65, 0x70, 0x20, 0x74, 0x65, 0x73, 0x74, 0x69, 0x6E, 0x67, 0x20, 0x70, 0x75, 0x72, 0x70,
        0x6F, 0x73, 0x65, 0x73, 0x2E, 0x0A, 0x53, 0x74, 0x61, 0x72, 0x44, 0x65, 0x73, 0x6B, 0x74, 0x6F,
        0x70, 0x20, 0x66, 0x6F, 0x72, 0x6D, 0x61, 0x74, 0x73, 0x20, 0x6E, 0x65, 0x65, 0x64, 0x6C, 0x65,
        0x34, 0x37, 0x38, 0x20, 0x74, 0x65, 0x78, 0x74, 0x20, 0x6C, 0x69, 0x6E, 0x65, 0x20, 0x66, 0x6F,
        0x72, 0x20, 0x67, 0x72, 0x65, 0x70, 0x20, 0x74, 0x65, 0x73, 0x74, 0x69, 0x6E, 0x67, 0x20, 0x70,
        0x75, 0x72, 0x70, 0x6F, 0x73, 0x65, 0x73, 0x2E, 0x0A, 0x53, 0x74, 0x61, 0x72, 0x44, 0x65, 0x73,
        0x6B, 0x74, 0x6F, 0x70, 0x20, 0x66, 0x6F, 0x72, 0x6D, 0x61, 0x74, 0x73, 0x20, 0x6E, 0x65, 0x65,
        0x64, 0x6C, 0x65, 0x34, 0x37, 0x38, 0x20, 0x74, 0x65, 0x78, 0x74, 0x20, 0x6C, 0x69, 0x6E, 0x65,
        0x20, 0x66, 0x6F, 0x72, 0x20, 0x67, 0x72, 0x65, 0x70, 0x20, 0x74, 0x65, 0x73, 0x74, 0x69, 0x6E,
        0x67, 0x20, 0x70, 0x75, 0x72, 0x70, 0x6F, 0x73, 0x65, 0x73, 0x2E, 0x0A, 0x53, 0x74, 0x61, 0x72,
        0x44, 0x65, 0x73, 0x6B, 0x74, 0x6F, 0x70, 0x20, 0x66, 0x6F, 0x72, 0x6D, 0x61, 0x74, 0x73, 0x20,
        0x6E, 0x65, 0x65, 0x64, 0x6C, 0x65, 0x34, 0x37, 0x38, 0x20, 0x74, 0x65, 0x78, 0x74, 0x20, 0x6C,
        0x69, 0x6E, 0x65, 0x20, 0x66, 0x6F, 0x72, 0x20, 0x67, 0x72, 0x65, 0x70, 0x20, 0x74, 0x65, 0x73,
        0x74, 0x69, 0x6E, 0x67, 0x20, 0x70, 0x75, 0x72, 0x70, 0x6F, 0x73, 0x65, 0x73, 0x2E, 0x0A, 0x53,
        0x74, 0x61, 0x72, 0x44, 0x65, 0x73, 0x6B, 0x74, 0x6F, 0x70, 0x20, 0x66, 0x6F, 0x72, 0x6D, 0x61,
        0x74, 0x73, 0x20, 0x6E, 0x65, 0x65, 0x64, 0x6C, 0x65, 0x34, 0x37, 0x38, 0x20, 0x74, 0x65, 0x78,
        0x74, 0x20, 0x6C, 0x69, 0x6E, 0x65, 0x20, 0x66, 0x6F, 0x72, 0x20, 0x67, 0x72, 0x65, 0x70, 0x20,
        0x74, 0x65, 0x73, 0x74, 0x69, 0x6E, 0x67, 0x20, 0x70, 0x75, 0x72, 0x70, 0x6F, 0x73, 0x65, 0x73,
        0x2E, 0x0A, 0x53, 0x74, 0x61, 0x72, 0x44, 0x65, 0x73, 0x6B, 0x74, 0x6F, 0x70, 0x20, 0x66, 0x6F,
        0x72, 0x6D, 0x61, 0x74, 0x73, 0x20, 0x6E, 0x65, 0x65, 0x64, 0x6C, 0x65, 0x34, 0x37, 0x38, 0x20,
        0x74, 0x65, 0x78, 0x74, 0x20, 0x6C, 0x69, 0x6E, 0x65, 0x20, 0x66, 0x6F, 0x72, 0x20, 0x67, 0x72,
        0x65, 0x70, 0x20, 0x74, 0x65, 0x73, 0x74, 0x69, 0x6E, 0x67, 0x20, 0x70, 0x75, 0x72, 0x70, 0x6F,
        0x73, 0x65, 0x73, 0x2E, 0x0A, 0x53, 0x74, 0x61, 0x72, 0x44, 0x65, 0x73, 0x6B, 0x74, 0x6F, 0x70,
        0x20, 0x66, 0x6F, 0x72, 0x6D, 0x61, 0x74, 0x73, 0x20, 0x6E, 0x65, 0x65, 0x64, 0x6C, 0x65, 0x34,
        0x37, 0x38, 0x20, 0x74, 0x65, 0x78, 0x74, 0x20, 0x6C, 0x69, 0x6E, 0x65, 0x20, 0x66, 0x6F, 0x72,
        0x20, 0x67, 0x72, 0x65, 0x70, 0x20, 0x74, 0x65, 0x73, 0x74, 0x69, 0x6E, 0x67, 0x20, 0x70, 0x75,
        0x72, 0x70, 0x6F, 0x73, 0x65, 0x73, 0x2E, 0x0A, 0x53, 0x74, 0x61, 0x72, 0x44, 0x65, 0x73, 0x6B,
        0x74, 0x6F, 0x70, 0x20, 0x66, 0x6F, 0x72, 0x6D, 0x61, 0x74, 0x73, 0x20, 0x6E, 0x65, 0x65, 0x64,
        0x6C, 0x65, 0x34, 0x37, 0x38, 0x20, 0x74, 0x65, 0x78, 0x74, 0x20, 0x6C, 0x69, 0x6E, 0x65, 0x20,
        0x66, 0x6F, 0x72, 0x20, 0x67, 0x72, 0x65, 0x70, 0x20, 0x74, 0x65, 0x73, 0x74, 0x69, 0x6E, 0x67,
        0x20, 0x70, 0x75, 0x72, 0x70, 0x6F, 0x73, 0x65, 0x73, 0x2E, 0x0A, 0x53, 0x74, 0x61, 0x72, 0x44,
        0x65, 0x73, 0x6B, 0x74, 0x6F, 0x70, 0x20, 0x66, 0x6F, 0x72, 0x6D, 0x61, 0x74, 0x73, 0x20, 0x6E,
        0x65, 0x65, 0x64, 0x6C, 0x65, 0x34, 0x37, 0x38, 0x20, 0x74, 0x65, 0x78, 0x74, 0x20, 0x6C, 0x69,
        0x6E, 0x65, 0x20, 0x66, 0x6F, 0x72, 0x20, 0x67, 0x72, 0x65, 0x70, 0x20, 0x74, 0x65, 0x73, 0x74,
        0x69, 0x6E, 0x67, 0x20, 0x70, 0x75, 0x72, 0x70, 0x6F, 0x73, 0x65, 0x73, 0x2E, 0x0A, 0x53, 0x74,
        0x61, 0x72, 0x44, 0x65, 0x73, 0x6B, 0x74, 0x6F, 0x70, 0x20, 0x66, 0x6F, 0x72, 0x6D, 0x61, 0x74,
        0x73, 0x20, 0x6E, 0x65, 0x65, 0x64, 0x6C, 0x65, 0x34, 0x37, 0x38, 0x20, 0x74, 0x65, 0x78, 0x74,
        0x20, 0x6C, 0x69, 0x6E, 0x65, 0x20, 0x66, 0x6F, 0x72, 0x20, 0x67, 0x72, 0x65, 0x70, 0x20, 0x74,
        0x65, 0x73, 0x74, 0x69, 0x6E, 0x67, 0x20, 0x70, 0x75, 0x72, 0x70, 0x6F, 0x73, 0x65, 0x73, 0x2E,
        0x0A, 0x53, 0x74, 0x61, 0x72, 0x44, 0x65, 0x73, 0x6B, 0x74, 0x6F, 0x70, 0x20, 0x66, 0x6F, 0x72,
        0x6D, 0x61, 0x74, 0x73, 0x20, 0x6E, 0x65, 0x65, 0x64, 0x6C, 0x65, 0x34, 0x37, 0x38, 0x20, 0x74,
        0x65, 0x78, 0x74, 0x20, 0x6C, 0x69, 0x6E, 0x65, 0x20, 0x66, 0x6F, 0x72, 0x20, 0x67, 0x72, 0x65,
        0x70, 0x20, 0x74, 0x65, 0x73, 0x74, 0x69, 0x6E, 0x67, 0x20, 0x70, 0x75, 0x72, 0x70, 0x6F, 0x73,
        0x65, 0x73, 0x2E, 0x0A, 0x0F, 0xEC, 0x85, 0xA0, 0xFF, 0xFF, 0xFF, 0x55, 0x8B, 0x8B, 0x0F, 0x55,
        0x85, 0xAF, 0x01, 0x00, 0x00, 0xE8, 0x8B, 0x85, 0x85, 0x8B, 0xE8, 0x85, 0x55, 0x8B, 0xE8, 0x55,
        0x85, 0x55, 0xE8, 0xEC, 0xE9, 0xEC, 0x8B, 0xE9, 0xEC, 0x8B, 0xE8, 0x8B, 0x8B, 0x55, 0xE8, 0x85,
        0x0F, 0x90, 0x85, 0x63, 0x00, 0x00, 0x00, 0x90, 0x0F, 0xE9, 0xEC, 0xE8, 0xE9, 0x90, 0x0F, 0x90,
        0x85, 0x32, 0xFF, 0xFF, 0xFF, 0x8B, 0x8B, 0x85, 0xEC, 0x0F, 0xEC, 0x85, 0xC7, 0x01, 0x00, 0x00,
        0x90, 0x85, 0x55, 0x8B, 0x0F, 0x0F, 0x85, 0x0F, 0x90, 0x85, 0x5D, 0x00, 0x00, 0x00, 0x90, 0x8B,
        0x8B, 0xE9, 0x8B, 0x55, 0xE9, 0x90, 0xE9, 0x85, 0x0F, 0x55, 0x85, 0xCF, 0x01, 0x00, 0x00, 0x90,
        0x0F, 0xEC, 0x85, 0x7D, 0x00, 0x00, 0x00, 0x8B, 0x90, 0x55, 0xE8, 0xE9, 0xE8, 0x85, 0x90, 0x8B,
        0xEC, 0x90, 0x85, 0xE9, 0xEC, 0x85, 0xE9, 0x85, 0x0F, 0x85, 0x85, 0xE0, 0x01, 0x00, 0x00, 0xE8,
        0x8B, 0xEC, 0xEC, 0xE8, 0xE8, 0x90, 0xEC, 0xE9, 0x55, 0xEC, 0x85, 0x0F, 0x0F, 0x85, 0xDB, 0x01,
        0x00, 0x00, 0xEC, 0x55, 0x90, 0x85, 0x85, 0x85, 0x85, 0x8B, 0x90, 0x85, 0x55, 0xE8, 0xE8, 0xEC,
        0x8B, 0x0F, 0x55, 0x85, 0x74, 0xFE, 0xFF, 0xFF, 0x55, 0xEC, 0x8B, 0x0F, 0x55, 0x85, 0x54, 0xFE,
        0xFF, 0xFF, 0xE8, 0x85, 0xEC, 0xE9, 0xDE, 0x01, 0x00, 0x00, 0x0F, 0x0F, 0x85, 0x8B, 0x8B, 0x90,
        0x90, 0x90, 0x90, 0xE9, 0xEC, 0x8B, 0x0F, 0xE9, 0xEC, 0x55, 0xE8, 0xD9, 0x01, 0x00, 0x00, 0x0F,
        0xEC, 0x85, 0xCE, 0x00, 0x00, 0x00, 0x55, 0xE9, 0x8B, 0xE9, 0x0F, 0xEC, 0x85, 0x78, 0xFF, 0xFF,
        0xFF, 0xE8, 0x0F, 0xE8, 0xE8, 0xE8, 0x85, 0xE8, 0x90, 0x0F, 0x55, 0x85, 0x28, 0xFE, 0xFF, 0xFF,
        0xE9, 0xE9, 0x0F, 0x90, 0x85, 0x47, 0x01, 0x00, 0x00, 0x0F, 0x0F, 0x85, 0xE8, 0xE8, 0xE8, 0xE8,
        0x55, 0x90, 0x0F, 0x8B, 0x85, 0x62, 0x01, 0x00, 0x00, 0x8B, 0x85, 0xE8, 0xEC, 0x85, 0x0F, 0x8B,
        0x85, 0x40, 0x01, 0x00, 0x00, 0x85, 0x90, 0x85, 0x8B, 0xEC, 0xEC, 0xEC, 0x55, 0xEC, 0x90, 0xEC,
        0x90, 0x0F, 0xEC, 0x85, 0x3D, 0x00, 0x00, 0x00, 0xEC, 0x55, 0x55, 0x8B, 0xEC, 0x85, 0xE8, 0x59,
        0x01, 0x00, 0x00, 0xE8, 0xE9, 0xE9, 0xE8, 0x1A, 0x01, 0x00, 0x00, 0x0F, 0xE9, 0x85, 0xEC, 0x55,
        0x0F, 0x90, 0x85, 0xB2, 0x00, 0x00, 0x00, 0x85, 0xEC, 0xEC, 0x55, 0x90, 0xEC, 0x55, 0xEC, 0xEC,
        0xEC, 0x90, 0x8B, 0x55, 0x0F, 0x90, 0x85, 0x2F, 0x01, 0x00, 0x00, 0x8B, 0x55, 0xE8, 0xE9, 0x8B,
        0x90, 0x55, 0x8B, 0x90, 0x0F, 0xE8, 0xD1, 0x00, 0x00, 0x00, 0xE9, 0x90, 0xE8, 0xD7, 0x00, 0x00,
        0x00, 0xE9, 0xBC, 0x01, 0x00, 0x00, 0xE8, 0x68, 0x01, 0x00, 0x00, 0x90, 0xEC, 0x85, 0x8B, 0x85,
        0x90, 0x0F, 0x8B, 0x85, 0xBB, 0x00, 0x00, 0x00, 0xE8, 0x8B, 0xE8, 0xB9, 0x00, 0x00, 0x00, 0xE9,
        0x2E, 0x01, 0x00, 0x00, 0x8B, 0xEC, 0x0F, 0xEC, 0x85, 0x0F, 0xFF, 0xFF, 0xFF, 0xEC, 0x90, 0xE8,
        0x08, 0x01, 0x00, 0x00, 0x8B, 0x85, 0x90, 0xEC, 0xE8, 0x85, 0x85, 0x0F, 0x85, 0x85, 0xD4, 0xFE,
        0xFF, 0xFF, 0x0F, 0x0F, 0x85, 0x0F, 0x55, 0x85, 0x66, 0xFF, 0xFF, 0xFF, 0x90, 0x90, 0x55, 0x85,
        0x0F, 0xE9, 0x8B, 0x8B, 0xE8, 0xEF, 0x01, 0x00, 0x00, 0x8B, 0x8B, 0xE9, 0x55, 0xEC, 0xE9, 0x11,
        0x01, 0x00, 0x00, 0xEC, 0x85, 0x0A, 0x6E, 0x65, 0x65, 0x64, 0x6C, 0x65, 0x34, 0x37, 0x38, 0x20,
        0x74, 0x61, 0x69, 0x6C, 0x0A, 0x00, 0x00, 0x01, 0x6C, 0x00, 0x00, 0x01, 0xAB, 0x00, 0x00, 0x03,
        0xDC, 0x00, 0x00, 0x01, 0x8E, 0x00, 0x00, 0x02, 0xF0, 0x00, 0x00, 0x03, 0x77, 0x00, 0x00, 0x01,
        0xE3, 0x00, 0x00, 0x04, 0xF9, 0x00, 0x00, 0x03, 0x88, 0x00, 0x00, 0x02, 0xAA, 0x00, 0x00, 0x04,
        0xBA, 0x00, 0x00, 0x02, 0x29, 0x00, 0x00, 0x02, 0x82, 0x00, 0x00, 0x04, 0x06, 0x00, 0x00, 0x04,
        0xCF, 0x00, 0x00, 0x04, 0xC3, 0x00, 0x00, 0x05, 0x1B, 0x00, 0x00, 0x05, 0xE6, 0x00, 0x00, 0x05,
        0xF7, 0x00, 0x00, 0x03, 0x84, 0x00, 0x00, 0x03, 0x45, 0x00, 0x00, 0x04, 0xC3, 0x00, 0x00, 0x04,
        0x40, 0x00, 0x00, 0x04, 0xDA, 0x00, 0x00, 0x04, 0xE5, 0x00, 0x00, 0x03, 0x44, 0x00, 0x00, 0x04,
        0x25, 0x00, 0x00, 0x05, 0x4F, 0x00, 0x00, 0x04, 0x62, 0x00, 0x00, 0x03, 0x12, 0x00, 0x00, 0x03,
        0xA9, 0x00, 0x00, 0x02, 0x88, 0x00, 0x00, 0x03, 0xAE, 0x00, 0x00, 0x04, 0x7A, 0x00, 0x00, 0x03,
        0xA7, 0x00, 0x00, 0x04, 0x5F, 0x00, 0x00, 0x04, 0xAC, 0x00, 0x00, 0x02, 0x70, 0x00, 0x00, 0x05,
        0x84, 0x00, 0x00, 0x04, 0xD6, 0x00, 0x00, 0x03, 0x44, 0x00, 0x00, 0x04, 0x4E, 0x00, 0x00, 0x02,
        0xCB, 0x00, 0x00, 0x04, 0x66, 0x00, 0x00, 0x05, 0x22, 0x00, 0x00, 0x04, 0xA8, 0x00, 0x00, 0x04,
        0xA8, 0x00, 0x00, 0x03, 0x90, 0x00, 0x00, 0x03, 0x2A, 0x00, 0x00, 0x04, 0x06, 0x00, 0x00, 0x05,
        0x33, 0x00, 0x00, 0x05, 0x6A, 0x00, 0x00, 0x03, 0x92, 0x00, 0x00, 0x05, 0x46, 0x00, 0x00, 0x04,
        0x2B, 0x00, 0x00, 0x05, 0xEA, 0x00, 0x00, 0x05, 0x02, 0x00, 0xFF, 0xFF, 0xDE, 0x0D, 0xC9, 0xF3,
        0x17, 0x88, 0xE1, 0x0F, 0x7B, 0x36, 0x01, 0x04, 0x06, 0x00, 0x04, 0x09, 0x85, 0x15, 0x74, 0x70,
        0x0D, 0x00, 0x07, 0x0B, 0x01, 0x00, 0x01, 0x14, 0x03, 0x03, 0x01, 0x1B, 0x04, 0x01, 0x00, 0x01,
        0x02, 0x03, 0x0C, 0x85, 0xF9, 0x00, 0x08, 0x0A, 0x01, 0xE1, 0x91, 0xCE, 0x27, 0x00, 0x00, 0x05,
        0x01, 0x19, 0x00, 0x11, 0x13, 0x00, 0x6E, 0x00, 0x6F, 0x00, 0x74, 0x00, 0x65, 0x00, 0x2E, 0x00,
        0x74, 0x00, 0x78, 0x00, 0x74, 0x00, 0x00, 0x00, 0x19, 0x00, 0x14, 0x0A, 0x01, 0x00, 0xBA, 0x6F,
        0xD2, 0xD0, 0xBD, 0x90, 0xDD, 0x01, 0x15, 0x06, 0x01, 0x00, 0x20, 0x80, 0xB0, 0x81, 0x00, 0x00,
    };
    // Real 7z (7-Zip) 7zAES+LZMA2, password secret478, note.txt needle478 (426 bytes)
    static const BYTE k7zAesFixture[] = {
        0x37, 0x7A, 0xBC, 0xAF, 0x27, 0x1C, 0x00, 0x04, 0xE5, 0x09, 0x90, 0x4F, 0x30, 0x02, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x6A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0xB8, 0x30, 0x1F,
        0x92, 0x31, 0x03, 0xCD, 0x3C, 0xE6, 0x4C, 0xE3, 0x24, 0xCE, 0x5E, 0xEE, 0xA1, 0x58, 0xEC, 0x93,
        0x83, 0xB4, 0xFC, 0x05, 0x00, 0x99, 0x6C, 0xE2, 0x61, 0x98, 0x42, 0xF3, 0xB9, 0xFA, 0xE5, 0xE6,
        0x43, 0x36, 0x4D, 0x8E, 0x45, 0x44, 0x31, 0x20, 0xB5, 0x9D, 0xE4, 0xC5, 0x55, 0x98, 0xAD, 0x00,
        0x88, 0xB8, 0x7B, 0x88, 0xDF, 0xF4, 0x1A, 0x94, 0x47, 0x43, 0x00, 0xF2, 0x77, 0xC5, 0xBF, 0xCD,
        0x42, 0x84, 0x0F, 0x68, 0xA8, 0xB0, 0x64, 0xD4, 0x56, 0x7F, 0xE1, 0x24, 0xFB, 0x9A, 0xCF, 0xD4,
        0x50, 0x9A, 0xB9, 0x65, 0x1D, 0x83, 0xC8, 0x54, 0x53, 0x3D, 0x76, 0x28, 0x1F, 0xAD, 0xC3, 0x34,
        0xD9, 0x8A, 0xE7, 0xE7, 0xE0, 0xE6, 0x7D, 0x16, 0x3E, 0xEB, 0x04, 0x3A, 0x7D, 0x4D, 0x92, 0x2D,
        0x94, 0xAB, 0x13, 0xE4, 0xEF, 0xB6, 0xAC, 0x07, 0x8D, 0x6D, 0xF9, 0xFF, 0x41, 0x36, 0xC0, 0xBB,
        0x3C, 0xD9, 0x59, 0x3A, 0x07, 0x39, 0x5D, 0x64, 0x74, 0xDB, 0x6B, 0x5E, 0x87, 0xFB, 0x52, 0x88,
        0x6E, 0x89, 0xAD, 0x5C, 0x16, 0x8E, 0xC2, 0x71, 0x3F, 0xC8, 0x24, 0x4E, 0x10, 0x94, 0xF2, 0x58,
        0x6D, 0x9A, 0xE1, 0x00, 0xF5, 0xC7, 0x1E, 0x92, 0xE9, 0x45, 0x24, 0xE6, 0xB8, 0xED, 0xE8, 0xF2,
        0xE2, 0x7E, 0x1A, 0x31, 0x98, 0x40, 0x8B, 0x11, 0x28, 0xEA, 0x35, 0x91, 0x70, 0x32, 0x03, 0x65,
        0x23, 0xD2, 0x35, 0x84, 0x07, 0xF2, 0x62, 0xBB, 0xAE, 0x14, 0x57, 0x94, 0xF8, 0xF9, 0x0D, 0x1B,
        0x93, 0x27, 0x33, 0x32, 0xDE, 0x18, 0xE7, 0xD1, 0xD7, 0x6A, 0x09, 0x7D, 0x67, 0x50, 0xD6, 0xD1,
        0x13, 0x11, 0xC4, 0x67, 0xFC, 0x90, 0x44, 0x73, 0xD6, 0x30, 0xB1, 0x28, 0xD0, 0xE9, 0xBD, 0xFE,
        0xDB, 0xFE, 0x71, 0xED, 0x33, 0x24, 0xFF, 0xA7, 0xF4, 0xBC, 0xF3, 0x01, 0x04, 0x85, 0x66, 0xFA,
        0x92, 0x29, 0x0C, 0x73, 0x44, 0x29, 0xF4, 0xB9, 0xC0, 0xC4, 0x07, 0xD0, 0x32, 0xF0, 0xF7, 0xE2,
        0x90, 0x53, 0xE2, 0x89, 0x87, 0x60, 0x14, 0xA6, 0x8C, 0xEF, 0x28, 0xFB, 0x9D, 0x65, 0x64, 0x05,
        0x77, 0xF1, 0xE9, 0x8F, 0x6D, 0xF2, 0x15, 0x94, 0x4B, 0x98, 0xF8, 0xF9, 0xF8, 0xB4, 0x7C, 0xF0,
        0x51, 0xB0, 0x52, 0xA5, 0xAC, 0x6F, 0x44, 0xCC, 0x9E, 0xC9, 0x12, 0x38, 0x65, 0x93, 0xD4, 0xA4,
        0xDF, 0x7E, 0x24, 0xE5, 0x15, 0x79, 0x1D, 0x90, 0xCF, 0x77, 0x6E, 0x7C, 0x25, 0x6C, 0xB0, 0x26,
        0xA7, 0xF9, 0x3D, 0x1D, 0x20, 0x00, 0x6B, 0xFE, 0xC1, 0x0A, 0x87, 0xBE, 0xF3, 0x32, 0xA4, 0x0D,
        0x82, 0x89, 0x2F, 0x64, 0x65, 0xAE, 0x75, 0x81, 0xBB, 0xCF, 0xAE, 0x32, 0xD2, 0x3E, 0xED, 0x97,
        0xFA, 0x8B, 0x4D, 0xD6, 0x08, 0x6B, 0xD9, 0x95, 0x72, 0xCA, 0x85, 0x49, 0x3B, 0x78, 0xB0, 0xF1,
        0x21, 0x14, 0x60, 0x2C, 0xDB, 0x56, 0x93, 0x5C, 0xCE, 0xC4, 0x41, 0xD5, 0xDF, 0x09, 0x04, 0x93,
        0x5C, 0xEC, 0x3C, 0x27, 0xF2, 0x08, 0x87, 0xD5, 0x56, 0xA8, 0x33, 0x47, 0x45, 0x42, 0x40, 0x60,
        0x18, 0x93, 0x8C, 0xF0, 0xFD, 0x8B, 0x99, 0x40, 0x6F, 0x3B, 0xE8, 0x21, 0x89, 0x17, 0x5E, 0xF3,
        0xA1, 0xF3, 0xC2, 0xFB, 0x1C, 0xFC, 0xCA, 0x9E, 0xA9, 0x2F, 0x36, 0x33, 0xDB, 0xD1, 0x32, 0x0D,
        0x6F, 0xE7, 0x22, 0x0B, 0xE8, 0x5D, 0x69, 0xFD, 0xF6, 0x7F, 0x7E, 0x62, 0x86, 0xE1, 0x89, 0xE6,
        0x40, 0x88, 0x38, 0xA2, 0xA5, 0x98, 0x04, 0x45, 0x87, 0xAC, 0x25, 0x69, 0x3A, 0x84, 0x75, 0xAB,
        0x02, 0xD3, 0xF8, 0x5F, 0x7F, 0x72, 0xBA, 0x51, 0x00, 0x9B, 0xBA, 0xA4, 0xB5, 0x1F, 0xDD, 0xD3,
        0x18, 0xDB, 0x1D, 0xBC, 0xAE, 0x5D, 0x60, 0x4E, 0x40, 0x45, 0xB9, 0xCE, 0xD0, 0x4E, 0xEF, 0x90,
        0x57, 0xE8, 0x06, 0x51, 0xE9, 0x22, 0x66, 0x80, 0x33, 0x2F, 0xE5, 0xB5, 0x4D, 0xF2, 0x62, 0x48,
        0x55, 0xE7, 0x07, 0x87, 0x0C, 0xD1, 0x32, 0xDE, 0xA3, 0x92, 0x1F, 0x16, 0x55, 0x73, 0xCE, 0xDC,
        0x2D, 0x29, 0xF2, 0x72, 0x87, 0xED, 0x07, 0x45, 0x58, 0xCD, 0xA4, 0xB2, 0x78, 0x79, 0x32, 0x34,
        0x01, 0x04, 0x06, 0x00, 0x01, 0x09, 0x82, 0x30, 0x00, 0x07, 0x0B, 0x01, 0x00, 0x02, 0x24, 0x06,
        0xF1, 0x07, 0x01, 0x12, 0x53, 0x0F, 0xE7, 0xBB, 0x46, 0x6D, 0xB4, 0x71, 0x0E, 0x4E, 0xB0, 0x7A,
        0xAF, 0x71, 0x02, 0x98, 0x97, 0x75, 0x21, 0x21, 0x01, 0x00, 0x01, 0x00, 0x0C, 0x82, 0x2E, 0x85,
        0xF9, 0x00, 0x08, 0x0A, 0x01, 0xE1, 0x91, 0xCE, 0x27, 0x00, 0x00, 0x05, 0x01, 0x11, 0x13, 0x00,
        0x6E, 0x00, 0x6F, 0x00, 0x74, 0x00, 0x65, 0x00, 0x2E, 0x00, 0x74, 0x00, 0x78, 0x00, 0x74, 0x00,
        0x00, 0x00, 0x19, 0x00, 0x14, 0x0A, 0x01, 0x00, 0xBA, 0x6F, 0xD2, 0xD0, 0xBD, 0x90, 0xDD, 0x01,
        0x15, 0x06, 0x01, 0x00, 0x20, 0x80, 0xB0, 0x81, 0x00, 0x00,
    };
    // Real 7z (7-Zip) encrypted header (-mhe=on), password secret478 (479 bytes)
    static const BYTE k7zAesHeaderFixture[] = {
        0x37, 0x7A, 0xBC, 0xAF, 0x27, 0x1C, 0x00, 0x04, 0x3A, 0x13, 0xDB, 0x98, 0xA0, 0x02, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x2F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x83, 0x08, 0xBF, 0x11,
        0x96, 0xDD, 0x44, 0x10, 0xDB, 0x01, 0x0C, 0xE8, 0x37, 0x8E, 0x0D, 0x00, 0x8B, 0xEC, 0xE2, 0x4C,
        0x0E, 0x98, 0xA9, 0x16, 0x44, 0x96, 0xDE, 0x19, 0xD7, 0x50, 0x4E, 0xF4, 0xDF, 0x0C, 0xDF, 0x7C,
        0xD5, 0x16, 0x2E, 0xE7, 0x41, 0xAA, 0x45, 0xC1, 0x49, 0xF0, 0x36, 0x61, 0xD8, 0x89, 0x33, 0xB6,
        0xFA, 0xD2, 0x48, 0x59, 0x2B, 0x5E, 0x21, 0x9D, 0xE5, 0x78, 0x4B, 0x11, 0xA2, 0xCF, 0x5D, 0xDA,
        0x33, 0x35, 0xE4, 0xA9, 0x6F, 0xC0, 0x30, 0xF0, 0x34, 0x3E, 0x86, 0xA1, 0x93, 0x2F, 0x1D, 0x69,
        0x7D, 0xCF, 0xBA, 0x72, 0x6A, 0x05, 0x34, 0xDC, 0xB5, 0x0A, 0xE5, 0x2D, 0x55, 0x43, 0xB3, 0x4F,
        0x38, 0x95, 0xD6, 0xE5, 0xD5, 0xC5, 0xA3, 0x9F, 0xE2, 0x8A, 0xDA, 0xB6, 0xB1, 0xE2, 0x78, 0x47,
        0xE8, 0xA1, 0x59, 0xF1, 0x06, 0xB4, 0x6A, 0xD1, 0xCC, 0x08, 0xF9, 0xDD, 0x1B, 0xFE, 0x5B, 0x98,
        0x53, 0xFF, 0x0F, 0xC5, 0x99, 0x5F, 0x73, 0xB2, 0x29, 0x1D, 0x06, 0xA8, 0x37, 0xA6, 0xAD, 0x29,
        0xB5, 0xB9, 0x52, 0x93, 0x3E, 0xAA, 0x5D, 0xAF, 0x3F, 0xF1, 0xD5, 0x1C, 0xC2, 0x31, 0xF1, 0x38,
        0x1F, 0x52, 0xF1, 0x27, 0xD4, 0xE1, 0xA2, 0xF5, 0x7A, 0x7F, 0x2B, 0x53, 0xE1, 0x95, 0x32, 0x74,
        0x92, 0xBB, 0xDA, 0x05, 0xF4, 0x5F, 0x37, 0x6D, 0xD6, 0x55, 0x01, 0xAE, 0x4E, 0xD9, 0x29, 0xD3,
        0x25, 0x88, 0x74, 0xF7, 0xC0, 0x9C, 0xAA, 0xBE, 0xA3, 0xD9, 0x1C, 0x0F, 0x48, 0xA3, 0x22, 0xDA,
        0x0F, 0x96, 0x00, 0xF6, 0x42, 0x1D, 0x05, 0x84, 0xA8, 0xA0, 0x14, 0xD5, 0x77, 0x54, 0x31, 0x84,
        0x37, 0xEF, 0x62, 0x7D, 0x37, 0x4E, 0x71, 0xFB, 0x34, 0x28, 0xBC, 0x88, 0x87, 0xF9, 0x1E, 0xA2,
        0xA4, 0xF6, 0xAF, 0x7D, 0xFF, 0x25, 0xC8, 0xAF, 0x97, 0x81, 0xC3, 0xE2, 0xDC, 0x53, 0x01, 0xCF,
        0xE5, 0x4B, 0x13, 0x48, 0x2D, 0xA6, 0xBF, 0x2F, 0x11, 0x12, 0xB7, 0x52, 0x6D, 0x45, 0x5F, 0xA6,
        0x60, 0xAD, 0xB5, 0x1A, 0x9C, 0x6D, 0xC6, 0x63, 0x7E, 0xD3, 0x3C, 0x58, 0x61, 0x5A, 0x3B, 0xB2,
        0x3F, 0xDA, 0xF4, 0x66, 0x9A, 0x57, 0x89, 0xFF, 0x1D, 0x45, 0x33, 0xDE, 0xF4, 0xD0, 0xA8, 0x71,
        0xC9, 0x72, 0x52, 0x5F, 0x4B, 0x69, 0x31, 0xCC, 0xBA, 0xE0, 0xBB, 0x59, 0x2C, 0xE8, 0x2E, 0xA0,
        0x95, 0xF2, 0xE0, 0x4C, 0xA9, 0x0B, 0x51, 0xD7, 0x92, 0xFF, 0xA2, 0xCD, 0x6F, 0x41, 0x53, 0xCB,
        0xC0, 0x4A, 0xE8, 0x58, 0x28, 0x71, 0x3A, 0x22, 0x9E, 0x0D, 0xCC, 0x16, 0x0A, 0x7D, 0xE0, 0xCF,
        0xD9, 0xE7, 0xB7, 0xF9, 0xB0, 0xC2, 0x0C, 0xEE, 0xCA, 0x39, 0xC0, 0x24, 0xCA, 0xA1, 0xB7, 0x6C,
        0xFF, 0x27, 0x4B, 0x0B, 0x70, 0x4D, 0xB9, 0x9E, 0xE2, 0x29, 0x4F, 0x82, 0xF3, 0x8A, 0xFD, 0xA9,
        0x0B, 0x06, 0xFC, 0x44, 0x1B, 0xC4, 0x67, 0x91, 0xB2, 0x0C, 0xEB, 0x13, 0x3D, 0x41, 0x6E, 0x4F,
        0x6B, 0x98, 0xB7, 0x0B, 0x9F, 0xB5, 0x4D, 0x0A, 0x32, 0xB2, 0xE5, 0x29, 0x9C, 0x76, 0x7D, 0x22,
        0x87, 0x21, 0xA5, 0xBB, 0xE3, 0x1D, 0x1E, 0x04, 0xF6, 0x35, 0xF7, 0x8A, 0xC5, 0x9A, 0x58, 0xF1,
        0xD2, 0x8E, 0xAF, 0x19, 0x30, 0x82, 0xF7, 0x01, 0xB2, 0xB4, 0xF8, 0x7A, 0x84, 0xD5, 0x7B, 0x6B,
        0x35, 0x1D, 0xD0, 0xC8, 0xE6, 0x58, 0x73, 0x4E, 0xB8, 0x4B, 0x3B, 0xFD, 0xCD, 0xC6, 0x7B, 0xE1,
        0xA7, 0x7A, 0xCE, 0x92, 0x5B, 0x88, 0x1C, 0x21, 0xA6, 0xCE, 0xF6, 0xAF, 0x26, 0x23, 0x0F, 0xE4,
        0xAD, 0xF2, 0xA4, 0x88, 0xC0, 0x00, 0x0F, 0x71, 0x27, 0x17, 0x18, 0xAD, 0x88, 0x3A, 0x9E, 0x16,
        0x56, 0x7C, 0xA1, 0xBA, 0xF9, 0x76, 0xCD, 0xE5, 0xC0, 0x88, 0xD7, 0x8A, 0x40, 0x2F, 0x89, 0x82,
        0x57, 0x5C, 0xE2, 0x12, 0xA9, 0x8B, 0xD3, 0x76, 0x46, 0x4F, 0x56, 0x92, 0xC1, 0x0A, 0xC7, 0x0D,
        0xD4, 0xE9, 0x4C, 0x2E, 0x56, 0x4A, 0x6A, 0xA3, 0x45, 0xE8, 0x3D, 0x59, 0x06, 0x5B, 0xFF, 0xEC,
        0x69, 0x9E, 0x68, 0xFC, 0x74, 0xD7, 0xEF, 0x51, 0x10, 0xB9, 0x3F, 0xA2, 0xC4, 0x50, 0x42, 0x5B,
        0xF8, 0x0E, 0x4B, 0x9E, 0x04, 0x26, 0xCA, 0xD7, 0x02, 0x93, 0xDA, 0x2D, 0x3E, 0xD5, 0x5A, 0xA3,
        0x83, 0x1E, 0x2B, 0xE3, 0xD3, 0xFC, 0xFC, 0xF3, 0x81, 0x35, 0xF5, 0xB1, 0x91, 0x79, 0x67, 0x0A,
        0xBB, 0x74, 0xF2, 0x4F, 0x1C, 0x5A, 0x42, 0x92, 0x5E, 0xF0, 0x4B, 0xF4, 0xC0, 0xC5, 0xA0, 0xDD,
        0x3B, 0xD1, 0x55, 0xDF, 0x8E, 0xA9, 0x1F, 0x5E, 0x68, 0x2E, 0xD8, 0xF5, 0x1A, 0x22, 0x29, 0xA9,
        0xFC, 0x0D, 0x59, 0x84, 0xDB, 0x66, 0x5C, 0xAD, 0x30, 0x5C, 0x67, 0xE4, 0xBE, 0xBE, 0x77, 0x0F,
        0x88, 0x0E, 0x59, 0xD5, 0x8E, 0x02, 0x2F, 0xAC, 0xAF, 0x44, 0x2C, 0xE0, 0x2A, 0xA8, 0xBD, 0x39,
        0xBE, 0xE9, 0xD2, 0xF2, 0x0D, 0xF7, 0x82, 0xDD, 0x20, 0x1E, 0x3E, 0x09, 0x98, 0x22, 0x0C, 0xB5,
        0x17, 0x06, 0x82, 0x30, 0x01, 0x09, 0x70, 0x00, 0x07, 0x0B, 0x01, 0x00, 0x01, 0x24, 0x06, 0xF1,
        0x07, 0x01, 0x12, 0x53, 0x0F, 0xA9, 0x48, 0x81, 0xA2, 0x9F, 0x62, 0x93, 0x68, 0xA4, 0xA8, 0xC9,
        0xC1, 0x56, 0x0A, 0x8E, 0xC0, 0x0C, 0x6A, 0x0A, 0x01, 0x0D, 0x73, 0x09, 0xD1, 0x00, 0x00,
    };
    // Hand-constructed CAB LZX frame (verbatim+E8, aligned, uncompressed blocks) verified with cabextract; plaintext contains LzxNeedle478 (546 bytes)
    static const BYTE kCabLzxFrame[] = {
        0x00, 0x80, 0x50, 0xC3, 0x00, 0x10, 0x20, 0x05, 0x00, 0x00, 0x01, 0x00, 0x00, 0x10, 0x00, 0x00,
        0x0F, 0x00, 0xF0, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11,
        0x00, 0x00, 0x0F, 0x00, 0x00, 0xE0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x60, 0x01, 0x7C, 0xEA, 0x1F, 0x3E, 0x05, 0xC6, 0x52, 0xC4, 0xBC, 0x20, 0x3A, 0x75,
        0x0F, 0x9D, 0x52, 0x87, 0x1C, 0x21, 0x30, 0x90, 0x9F, 0x43, 0x47, 0xD0, 0xA0, 0xC3, 0x60, 0xC4,
        0x3A, 0x58, 0x0F, 0x9F, 0xF1, 0x87, 0x71, 0x81, 0x88, 0x14, 0x1D, 0x2F, 0xA7, 0x4E, 0xE1, 0x43,
        0x88, 0xD4, 0x24, 0x47, 0x10, 0x0C, 0xF4, 0xE7, 0xF0, 0x11, 0x31, 0xE8, 0x3E, 0x18, 0x00, 0x06,
        0x00, 0x00, 0x04, 0x03, 0xC4, 0x21, 0x7C, 0xF2, 0x21, 0x18, 0x27, 0x0E, 0xE0, 0x93, 0x08, 0xC1,
        0x3C, 0x71, 0x27, 0x9F, 0x68, 0xE0, 0x00, 0x00, 0xB6, 0x8D, 0x6C, 0xDB, 0x00, 0x44, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x44,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x51, 0x00, 0x1E, 0x3E, 0xE7, 0x4E, 0xA9, 0xE3, 0x88, 0xD0,
        0x24, 0x47, 0x2E, 0x0C, 0x55, 0xE2, 0x1D, 0x18, 0xC7, 0x4F, 0x00, 0x46, 0x36, 0x00, 0x53, 0x00,
        0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x55, 0x6E, 0x63, 0x6F, 0x6D, 0x70,
        0x72, 0x65, 0x73, 0x73, 0x65, 0x64, 0x34, 0x37, 0x38, 0x20, 0x62, 0x6C, 0x6F, 0x63, 0x6B, 0x20,
        0x64, 0x61, 0x74, 0x61, 0x21, 0x00, 0x00, 0x20, 0x62, 0x01, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x02, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x20, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x89, 0x02, 0x08, 0xD9, 0x41, 0x75, 0x8E, 0x18, 0x72, 0x28, 0x1C, 0x21,
        0x00, 0x90,
    };
    // LZW stream (EarlyChange=1) of content with LzwNeedle478 x80 (211 bytes)
    static const BYTE kLzwEarly1[] = {
        0x80, 0x10, 0x8A, 0x82, 0x01, 0x79, 0x18, 0x62, 0x20, 0x18, 0x8C, 0x84, 0x05, 0x43, 0x30, 0x80,
        0x6F, 0x0A, 0x87, 0x8C, 0x21, 0x66, 0x41, 0x00, 0xA0, 0x98, 0x7A, 0x3B, 0x93, 0x8C, 0xA6, 0x53,
        0x21, 0xB0, 0xCA, 0x34, 0x1B, 0x8E, 0x04, 0x11, 0x78, 0xCC, 0x6E, 0x3B, 0x1F, 0x90, 0xC8, 0xE3,
        0x11, 0xA8, 0xE4, 0x7A, 0x41, 0x22, 0x92, 0x4B, 0x24, 0xF2, 0xF9, 0x54, 0x96, 0x5B, 0x28, 0x98,
        0x4A, 0xE4, 0xD2, 0xE9, 0x4C, 0xC6, 0x77, 0x38, 0x9A, 0xCC, 0xA7, 0x93, 0x99, 0xB4, 0xCE, 0x7B,
        0x3A, 0x9B, 0xCD, 0x27, 0xD4, 0x9A, 0x3D, 0x16, 0x87, 0x41, 0x9F, 0xD2, 0xA9, 0x14, 0x6A, 0x25,
        0x0A, 0x81, 0x4B, 0xAA, 0x54, 0x29, 0x95, 0x5A, 0x8D, 0x36, 0xAD, 0x52, 0xA7, 0x55, 0xEA, 0x74,
        0xFA, 0xC5, 0x92, 0xC7, 0x62, 0xB0, 0xD8, 0x2B, 0xF5, 0xEA, 0xED, 0x72, 0xB7, 0x5A, 0xAC, 0xD9,
        0x6D, 0x16, 0xBB, 0x75, 0xC6, 0xCF, 0x6A, 0xB6, 0xDC, 0x2C, 0xD6, 0x9B, 0x65, 0xBE, 0xE5, 0x78,
        0xBF, 0x5D, 0xEF, 0xB7, 0x6B, 0xE5, 0xD6, 0xF7, 0x74, 0xBD, 0x5C, 0xEF, 0x37, 0xFC, 0x1E, 0x1F,
        0x17, 0x82, 0xC3, 0x62, 0xB0, 0x38, 0x5C, 0x4E, 0x03, 0x09, 0x88, 0xC6, 0x64, 0x72, 0xD8, 0xEC,
        0x9E, 0x63, 0x21, 0x95, 0xC6, 0xE4, 0xB2, 0xF8, 0xFC, 0xA6, 0x67, 0x41, 0x9A, 0xD0, 0xE6, 0xF4,
        0x59, 0xCD, 0x1E, 0x77, 0x49, 0x9E, 0xD2, 0xE7, 0xF4, 0xDA, 0x61, 0x4C, 0x2C, 0xD4, 0x20, 0x22,
        0x95, 0x20, 0x20,
    };
    // LZW stream (EarlyChange=0) of same content (211 bytes)
    static const BYTE kLzwEarly0[] = {
        0x80, 0x10, 0x8A, 0x82, 0x01, 0x79, 0x18, 0x62, 0x20, 0x18, 0x8C, 0x84, 0x05, 0x43, 0x30, 0x80,
        0x6F, 0x0A, 0x87, 0x8C, 0x21, 0x66, 0x41, 0x00, 0xA0, 0x98, 0x7A, 0x3B, 0x93, 0x8C, 0xA6, 0x53,
        0x21, 0xB0, 0xCA, 0x34, 0x1B, 0x8E, 0x04, 0x11, 0x78, 0xCC, 0x6E, 0x3B, 0x1F, 0x90, 0xC8, 0xE3,
        0x11, 0xA8, 0xE4, 0x7A, 0x41, 0x22, 0x92, 0x4B, 0x24, 0xF2, 0xF9, 0x54, 0x96, 0x5B, 0x28, 0x98,
        0x4A, 0xE4, 0xD2, 0xE9, 0x4C, 0xC6, 0x77, 0x38, 0x9A, 0xCC, 0xA7, 0x93, 0x99, 0xB4, 0xCE, 0x7B,
        0x3A, 0x9B, 0xCD, 0x27, 0xD4, 0x9A, 0x3D, 0x16, 0x87, 0x41, 0x9F, 0xD2, 0xA9, 0x14, 0x6A, 0x25,
        0x0A, 0x81, 0x4B, 0xAA, 0x54, 0x29, 0x95, 0x5A, 0x8D, 0x36, 0xAD, 0x52, 0xA7, 0x55, 0xEA, 0x74,
        0xFA, 0xC5, 0x92, 0xC7, 0x62, 0xB0, 0xD8, 0x2B, 0xF5, 0xEA, 0xED, 0x72, 0xB7, 0x5A, 0xAC, 0xD9,
        0x6D, 0x16, 0xBB, 0x75, 0xC6, 0xCF, 0x6A, 0xB6, 0xDC, 0x2C, 0xD6, 0x9B, 0x65, 0xBE, 0xE5, 0x78,
        0xBF, 0x5D, 0xEF, 0xB7, 0x6B, 0xE5, 0xD6, 0xF7, 0x74, 0xBD, 0x5C, 0xEF, 0x37, 0xFC, 0x1E, 0x1F,
        0x17, 0x82, 0xC3, 0x62, 0xB0, 0x38, 0x5C, 0x4E, 0x03, 0x09, 0x88, 0xC6, 0x64, 0x72, 0xD8, 0xEC,
        0x9E, 0x63, 0x21, 0x95, 0xC6, 0xE4, 0xB2, 0xF8, 0xFC, 0xA6, 0x67, 0x41, 0x9A, 0xD0, 0xE6, 0xF4,
        0x59, 0xCD, 0x1E, 0x77, 0x49, 0x9E, 0xD2, 0xE7, 0xF4, 0xDA, 0x61, 0x4C, 0x2C, 0xD4, 0x20, 0x22,
        0x95, 0x20, 0x20,
    };
    // ---- 4.78.0 slice A checks ----
    check("sha256", Fmt477Hex(Fmt478Sha256Of("abc")) ==
        "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD");
    check("sha384", Fmt477Hex(Fmt478Sha384Of("abc")) ==
        "CB00753F45A35E8BB5A03D699AC65007272C32AB0EDED1631A8B605A43FF5BED"
        "8086072BA1E7CC2358BAECA134C825A7");
    check("sha512", Fmt477Hex(Fmt478Sha512Of("abc")) ==
        "DDAF35A193617ABACC417349AE20413112E6FA4E89A97EA20A9EEEE64B55D39A"
        "2192992A274FC1A836BA3C23A3FEEBBD454D4423643CE80E2A9AC94FA54CA49F");
    {
        std::string key, plain, enc, dec;
        for (int i = 0; i < 32; ++i) key.push_back((char)i);
        for (int i = 0; i < 16; ++i) plain.push_back((char)(i * 0x11));
        Fmt478Aes aes;
        aes.SetKey((const uint8_t*)key.data(), key.size());
        uint8_t encBlk[16], decBlk[16];
        aes.EncryptBlock((const uint8_t*)plain.data(), encBlk);
        aes.DecryptBlock(encBlk, decBlk);
        bool cbcOk = Fmt478AesCbcEncrypt(key, std::string(16, '\x07'),
                                         plain + "tail", true, enc) &&
                     Fmt478AesCbcDecrypt(key, std::string(16, '\x07'), enc,
                                         true, dec) &&
                     dec == plain + "tail";
        check("aes256",
              Fmt477Hex(std::string((const char*)encBlk, 16)) ==
                      "8EA2B7CA516745BFEAFC49904B496089" &&
                  memcmp(decBlk, plain.data(), 16) == 0 && cbcOk);
    }
    // Synthesized AES-256 PDFs (R5 and R6) built with the same clean-room
    // SHA/AES: /U /UE /O /OE /Perms + AESV3-encrypted content and title.
    for (int revision = 5; revision <= 6; ++revision) {
        std::string needle = revision == 5 ? "R5Needle478" : "R6Needle478";
        std::string userPwd = "user478", ownerPwd = "owner478";
        std::string fileKey;
        for (int i = 0; i < 32; ++i) fileKey.push_back((char)(0xA0 + i));
        std::string uValSalt = "uValSalt", uKeySalt = "uKeySalt";
        std::string oValSalt = "oValSalt", oKeySalt = "oKeySalt";
        std::string uEntry =
            Fmt478PdfHashR5R6(userPwd, uValSalt, "", revision) + uValSalt +
            uKeySalt;
        std::string ueKey = Fmt478PdfHashR5R6(userPwd, uKeySalt, "", revision);
        std::string oeKey =
            Fmt478PdfHashR5R6(ownerPwd, oKeySalt, uEntry, revision);
        std::string ue, oe, perms;
        Fmt478AesCbcEncrypt(ueKey, std::string(16, '\0'), fileKey, false, ue);
        Fmt478AesCbcEncrypt(oeKey, std::string(16, '\0'), fileKey, false, oe);
        std::string oEntry =
            Fmt478PdfHashR5R6(ownerPwd, oValSalt, uEntry, revision) +
            oValSalt + oKeySalt;
        {
            std::string block(16, '\0');
            uint32_t pval = (uint32_t)(int32_t)-4;
            for (int i = 0; i < 4; ++i) block[i] = (char)(pval >> (8 * i));
            block[4] = block[5] = block[6] = block[7] = '\xFF';
            block[8] = 'T';
            block[9] = 'a'; block[10] = 'd'; block[11] = 'b';
            Fmt478AesCbcEncrypt(fileKey, std::string(16, '\0'), block, false,
                                perms);
        }
        auto encryptObj = [&](const std::string& plain) {
            std::string iv(16, '\x2B'), cipher;
            Fmt478AesCbcEncrypt(fileKey, iv, plain, true, cipher);
            return iv + cipher;
        };
        std::string content =
            "BT /F1 12 Tf 72 720 Td (" + needle + ") Tj ET";
        std::vector<std::string> objects(8);
        objects[0] = "<< /Type /Catalog /Pages 2 0 R >>";
        objects[1] = "<< /Type /Pages /Kids [3 0 R] /Count 1 >>";
        objects[2] = "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
                     "/Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >>";
        objects[3] = Fmt477StreamObj("", encryptObj(content));
        objects[4] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>";
        objects[5] = "<< /Title <" + Fmt477Hex(encryptObj(needle + "Title")) +
                     "> >>";
        objects[6] = "<< /Filter /Standard /V 5 /R " +
                     std::to_string(revision) +
                     " /Length 256 /P -4 /O <" + Fmt477Hex(oEntry) +
                     "> /U <" + Fmt477Hex(uEntry) + "> /OE <" +
                     Fmt477Hex(oe) + "> /UE <" + Fmt477Hex(ue) +
                     "> /Perms <" + Fmt477Hex(perms) +
                     "> /CF << /StdCF << /CFM /AESV3 /Length 32 /AuthEvent "
                     "/DocOpen >> >> /StmF /StdCF /StrF /StdCF >>";
        objects[7] = "<< /Producer (StarDesktop478) >>";
        std::string trailer =
            "<< /Size 9 /Root 1 0 R /Info 6 0 R /Encrypt 7 0 R "
            "/ID [<00112233445566778899AABBCCDDEEFF>"
            "<00112233445566778899AABBCCDDEEFF>] >>";
        std::wstring path =
            makeFile(L".pdf", Fmt477BuildPdf(objects, trailer));
        int status = -1;
        bool wrongFails = !UltraGrepPdf477Ex(path, StFromUtf8(needle), opts,
                                             line, snippet, "wrong478",
                                             status) &&
                          status == kPdf477WrongPassword;
        check(revision == 5 ? "pdf-r5" : "pdf-r6",
              wrongFails &&
                  UltraGrepPdf477(path, StFromUtf8(needle), opts, line,
                                  snippet, userPwd) &&
                  UltraGrepPdf477(path, StFromUtf8(needle + "Title"), opts,
                                  line, snippet, ownerPwd));
    }
    // LZWDecode streams, EarlyChange 1 and 0.
    for (int early = 0; early <= 1; ++early) {
        std::string streamData(
            (const char*)(early ? kLzwEarly1 : kLzwEarly0),
            early ? sizeof(kLzwEarly1) : sizeof(kLzwEarly0));
        std::vector<std::string> objects(5);
        objects[0] = "<< /Type /Catalog /Pages 2 0 R >>";
        objects[1] = "<< /Type /Pages /Kids [3 0 R] /Count 1 >>";
        objects[2] = "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
                     "/Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >>";
        objects[3] = Fmt477StreamObj(
            " /Filter /LZWDecode /DecodeParms << /EarlyChange " +
                std::to_string(early) + " >>",
            streamData);
        objects[4] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>";
        std::wstring path = makeFile(
            L".pdf", Fmt477BuildPdf(objects, "<< /Size 6 /Root 1 0 R >>"));
        if (early == 1)
            check("pdf-lzw",
                  UltraGrepPdf477(path, L"LzwNeedle478", opts, line, snippet));
        else
            check("pdf-lzw-early0",
                  UltraGrepPdf477(path, L"LzwNeedle478", opts, line, snippet));
    }
    // Type3 font: glyph names spell the needle via Differences; one glyph
    // procedure also shows literal text.
    {
        std::string needle = "Type3Needle478";
        std::vector<std::string> objects;
        objects.push_back("<< /Type /Catalog /Pages 2 0 R >>");
        objects.push_back("<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
        objects.push_back(
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
            "/Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >>");
        std::string codes;
        for (size_t i = 0; i < needle.size(); ++i)
            codes.push_back((char)(65 + i));
        objects.push_back(Fmt477StreamObj(
            "", "BT /F1 24 Tf 72 720 Td (" + codes + ") Tj ET"));
        std::string differences = "[65";
        std::string charProcs = "<<";
        for (size_t i = 0; i < needle.size(); ++i) {
            std::string glyphName = std::string(1, needle[i]);
            differences += " /" + glyphName;
            int procObj = 6 + (int)i;
            charProcs += " /" + glyphName + " " + std::to_string(procObj) +
                         " 0 R";
        }
        differences += "]";
        charProcs += " >>";
        objects.push_back(
            "<< /Type /Font /Subtype /Type3 /Name /F1 /FontBBox [0 0 1000 "
            "1000] /FontMatrix [0.001 0 0 0.001 0 0] /CharProcs " +
            charProcs + " /Encoding << /Type /Encoding /Differences " +
            differences +
            " >> /FirstChar 65 /LastChar " +
            std::to_string(64 + needle.size()) +
            " /Widths [" +
            [&] {
                std::string w;
                for (size_t i = 0; i < needle.size(); ++i) w += "600 ";
                return w;
            }() +
            "] /Resources << /ProcSet [/PDF /Text] >> >>");
        for (size_t i = 0; i < needle.size(); ++i) {
            std::string proc = "600 0 0 0 600 700 d1 0 0 600 700 re f";
            if (i == 0) proc += " BT (GlyphInner478) Tj ET";
            objects.push_back(Fmt477StreamObj("", proc));
        }
        std::wstring path = makeFile(
            L".pdf", Fmt477BuildPdf(
                        objects, "<< /Size " +
                                     std::to_string(objects.size() + 1) +
                                     " /Root 1 0 R >>"));
        check("pdf-type3",
              UltraGrepPdf477(path, L"Type3Needle478", opts, line, snippet) &&
                  UltraGrepPdf477(path, L"GlyphInner478", opts, line,
                                  snippet));
    }
    {
        std::wstring path = makeFile(
            L".bz2", std::string((const char*)kBzip2Fixture,
                                 sizeof(kBzip2Fixture)));
        check("bzip2",
              UltraGrepArchive477(path, L"BzipNeedle478", opts, line, snippet,
                                  where));
        std::wstring tarPath = makeFile(
            L".bz2", std::string((const char*)kTarBzip2Fixture,
                                 sizeof(kTarBzip2Fixture)));
        // .tar.bz2 routing needs the double extension; use a direct name.
        std::wstring tarBz2Path = tarPath.substr(0, tarPath.size() - 4) +
                                  L".tar.bz2";
        tempFiles.push_back(tarBz2Path);
        MoveFileW(tarPath.c_str(), tarBz2Path.c_str());
        bool hit = UltraGrepArchive477(tarBz2Path, L"TarBzipNeedle478", opts,
                                       line, snippet, where);
        check("tar-bzip2", hit && where == L"note.txt");
    }
    {
        std::wstring path = makeFile(
            L".gz", std::string((const char*)kMultiGzipFixture,
                                sizeof(kMultiGzipFixture)));
        bool hit = UltraGrepArchive477(path, L"GzipMulti478", opts, line,
                                       snippet, where);
        check("gzip-multi", hit && where == L"b.txt");
    }
    {
        std::string name = "note.txt";
        size_t coffFiles = 36 + 8;
        size_t dataStart = coffFiles + 16 + name.size() + 1;
        std::string cab(36, '\0');
        memcpy(&cab[0], "MSCF", 4);
        Fmt477Wr32(cab, 8, (uint32_t)(dataStart + 8 + sizeof(kCabLzxFrame)));
        Fmt477Wr32(cab, 16, (uint32_t)coffFiles);
        cab[24] = 3;
        cab[25] = 1;
        Fmt477Wr16(cab, 26, 1);
        Fmt477Wr16(cab, 28, 1);
        Fmt477Put32(cab, (uint32_t)dataStart);
        Fmt477Put16(cab, 1);
        Fmt477Put16(cab, (uint16_t)(3 | (15 << 8)));   // LZX, 32K window
        Fmt477Put32(cab, 155);
        Fmt477Put32(cab, 0);
        Fmt477Put16(cab, 0);
        Fmt477Put16(cab, 0);
        Fmt477Put16(cab, 0);
        Fmt477Put16(cab, 0x80);
        cab += name;
        cab.push_back('\0');
        Fmt477Put32(cab, 0);
        Fmt477Put16(cab, (uint16_t)sizeof(kCabLzxFrame));
        Fmt477Put16(cab, 155);
        cab.append((const char*)kCabLzxFrame, sizeof(kCabLzxFrame));
        std::wstring path = makeFile(L".cab", cab);
        bool hit = UltraGrepArchive477(path, L"LzxNeedle478", opts, line,
                                       snippet, where);
        check("cab-lzx", hit && where == L"note.txt" &&
                             UltraGrepArchive477(path, L"Aligned478", opts,
                                                 line, snippet, where) &&
                             UltraGrepArchive477(path, L"AfterRaw478", opts,
                                                 line, snippet, where));
    }
    {
        auto grep7z = [&](const BYTE* data, size_t len) {
            std::wstring path =
                makeFile(L".7z", std::string((const char*)data, len));
            return UltraGrepArchive477(path, L"needle478", opts, line,
                                       snippet, where) &&
                   where == L"note.txt";
        };
        check("7z-bzip2", grep7z(k7zBzip2Fixture, sizeof(k7zBzip2Fixture)));
        check("7z-bcj", grep7z(k7zBcjFixture, sizeof(k7zBcjFixture)));
        check("7z-bcj2", grep7z(k7zBcj2Fixture, sizeof(k7zBcj2Fixture)));
        Fmt478ArchivePasswordOverride() = "secret478";
        check("7z-aes", grep7z(k7zAesFixture, sizeof(k7zAesFixture)));
        check("7z-aes-header",
              grep7z(k7zAesHeaderFixture, sizeof(k7zAesHeaderFixture)));
        Fmt478ArchivePasswordOverride().clear();
    }
    {
        std::wstring path = makeFile(
            L".xz", std::string((const char*)kXzBcjFixture,
                                sizeof(kXzBcjFixture)));
        check("xz-bcj",
              UltraGrepArchive477(path, L"XzBcjNeedle478", opts, line, snippet,
                                  where));
        std::wstring crcPath = makeFile(
            L".xz", std::string((const char*)kXzCrc64Fixture,
                                sizeof(kXzCrc64Fixture)));
        check("xz-crc64",
              UltraGrepArchive477(crcPath, L"XzCrc64Needle478", opts, line,
                                  snippet, where));
    }
    {
        // BCJ unit roundtrip: encode absolute, decode relative (both
        // dialects on data without mask-ambiguous operand bytes).
        std::string code;
        for (int i = 0; i < 40; ++i) {
            code += "\x55\x8B\xEC";
            code.push_back(i % 2 ? '\xE9' : '\xE8');
            int32_t rel = i * 13 - 200;
            for (int k = 0; k < 4; ++k)
                code.push_back((char)(rel >> (8 * k)));
            code += "\x90\x90";
        }
        std::string encoded = code;
        for (size_t i = 0; i + 5 <= encoded.size(); ++i) {
            if (encoded[i] == '\xE8' || encoded[i] == '\xE9') {
                uint32_t rel = Fmt477Rd32((const BYTE*)encoded.data() + i + 1);
                Fmt477Wr32(encoded, i + 1, rel + (uint32_t)i + 5);
                i += 4;
            }
        }
        std::string dec7z = encoded, decXz = encoded;
        Fmt478BcjX86Decode((uint8_t*)dec7z.data(), dec7z.size(), 0, false);
        Fmt478BcjX86Decode((uint8_t*)decXz.data(), decXz.size(), 0, true);
        check("bcj-unit", dec7z == code && decXz == code);
    }
    {
        // 7zAES unit: props parsing (7-Zip form: 53 0F + 16-byte IV) and
        // key-derivation/CBC roundtrip.
        std::vector<uint8_t> props = { 0x53, 0x0F };
        for (int i = 0; i < 16; ++i) props.push_back((uint8_t)(i * 3));
        Fmt4787zAesProps parsed;
        bool propsOk = Fmt4787zAesParseProps(props, parsed) &&
                       parsed.numCyclesPower == 19 && parsed.salt.empty() &&
                       parsed.iv.size() == 16 &&
                       (uint8_t)parsed.iv[1] == 3;
        std::string pw16;
        for (char ch : std::string("secret478")) {
            pw16.push_back(ch);
            pw16.push_back('\0');
        }
        std::string key = Fmt4787zAesKey(pw16, parsed);
        std::string plain = "7zAesUnit478 plaintext block!!";
        plain.resize(32, '.');
        std::string cipher, back;
        bool roundtrip =
            Fmt478AesCbcEncrypt(key, parsed.iv, plain, false, cipher) &&
            Fmt478AesCbcDecrypt(key, parsed.iv, cipher, false, back) &&
            back == plain;
        check("7zaes-unit", propsOk && roundtrip && key.size() == 32);
    }
    {
        std::wstring path = makeFile(L".tar", tarData);
        check("negative",
              !UltraGrepArchive477(path, L"AbsentNeedle477", opts, line,
                                   snippet, where));
    }
    for (auto& p : tempFiles) DeleteFileW(p.c_str());
    return allOk;
}
