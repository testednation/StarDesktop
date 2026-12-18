#pragma once
// ---- 4.75.0: UltraSearch / UltraFinder parity helpers ----
// Boolean name queries (AND/OR/NOT/parentheses/quoted terms), whole-word and
// case-sensitive matching, streaming content grep, content search inside ZIP
// archives and Office Open XML (docx/xlsx/pptx = ZIP + XML text), best-effort
// PDF text extraction (FlateDecode streams + Tj/TJ strings; subset-font
// ToUnicode maps are NOT decoded, so some PDFs yield partial/no text),
// duplicate detection by size + full-file FNV-1a-64 hash, and saved search
// history. No new dependencies: DEFLATE is decoded by the small inflate below.
// Honest parity matrix: docs/search-parity.md.

struct UltraRow {
    std::wstring name, dir, fullPath, ext, snippet;
    ULONGLONG size = 0;
    ULONGLONG mtime = 0;
    DWORD attrs = 0;
    bool isDir = false;
    bool statLoaded = false;
    int matchLine = 0;
    int dupGroup = 0;             // 0 = not a duplicate group member, else group number
    std::wstring matchWhere;      // archive entry / part the content match came from
};

struct UltraGrepOpts {
    bool caseSensitive = false;
    bool wholeWord = false;
};

// ---------------------------------------------------------------- boolean query
struct BoolNode {
    enum Type { TERM, AND, OR, NOT } type = TERM;
    std::wstring term;
    std::vector<BoolNode> kids;
};

struct BoolParser {
    std::vector<std::wstring> toks;   // "(", ")", "AND", "OR", "NOT", or term text
    std::vector<bool> quoted;
    size_t pos = 0;
    bool ok = true;

    static bool IsOpWord(const std::wstring& w, const wchar_t* op) {
        return _wcsicmp(w.c_str(), op) == 0;
    }
    void Tokenize(const std::wstring& q) {
        size_t i = 0;
        while (i < q.size()) {
            wchar_t c = q[i];
            if (c == L' ' || c == L'\t') { ++i; continue; }
            if (c == L'(' || c == L')') { toks.push_back(std::wstring(1, c)); quoted.push_back(false); ++i; continue; }
            if (c == L'"') {
                ++i; std::wstring t;
                while (i < q.size() && q[i] != L'"') t.push_back(q[i++]);
                if (i < q.size()) ++i;
                if (!t.empty()) { toks.push_back(t); quoted.push_back(true); }
                continue;
            }
            std::wstring t;
            while (i < q.size() && q[i] != L' ' && q[i] != L'\t' && q[i] != L'(' && q[i] != L')')
                t.push_back(q[i++]);
            if (t.empty()) continue;
            if (t.size() > 1 && (t[0] == L'-' || t[0] == L'!')) {
                toks.push_back(L"NOT"); quoted.push_back(false);
                t = t.substr(1);
                if (t.empty()) continue;
            }
            if (IsOpWord(t, L"AND")) { toks.push_back(L"AND"); quoted.push_back(false); }
            else if (IsOpWord(t, L"OR")) { toks.push_back(L"OR"); quoted.push_back(false); }
            else if (IsOpWord(t, L"NOT")) { toks.push_back(L"NOT"); quoted.push_back(false); }
            else { toks.push_back(t); quoted.push_back(false); }
        }
    }
    bool Peek(const wchar_t* t) const {
        return pos < toks.size() && !quoted[pos] && toks[pos] == t;
    }
    BoolNode ParseOr() {
        BoolNode left = ParseAnd();
        while (Peek(L"OR")) {
            ++pos;
            BoolNode right = ParseAnd();
            BoolNode n; n.type = BoolNode::OR;
            n.kids.push_back(std::move(left));
            n.kids.push_back(std::move(right));
            left = std::move(n);
        }
        return left;
    }
    BoolNode ParseAnd() {
        BoolNode left = ParseUnary();
        for (;;) {
            if (Peek(L"AND")) ++pos;
            else if (pos >= toks.size() || Peek(L"OR") || Peek(L")")) break;
            // otherwise: implicit AND between adjacent terms/groups
            BoolNode right = ParseUnary();
            BoolNode n; n.type = BoolNode::AND;
            n.kids.push_back(std::move(left));
            n.kids.push_back(std::move(right));
            left = std::move(n);
        }
        return left;
    }
    BoolNode ParseUnary() {
        if (Peek(L"NOT")) {
            ++pos;
            BoolNode n; n.type = BoolNode::NOT;
            n.kids.push_back(ParseUnary());
            return n;
        }
        if (Peek(L"(")) {
            ++pos;
            BoolNode n = ParseOr();
            if (Peek(L")")) ++pos; else ok = false;
            return n;
        }
        BoolNode n; n.type = BoolNode::TERM;
        if (pos < toks.size() && !Peek(L")") && !Peek(L"AND") && !Peek(L"OR")) n.term = toks[pos++];
        else ok = false;
        return n;
    }
};

static bool BoolParseQuery(const std::wstring& q, BoolNode& out) {
    BoolParser p;
    p.Tokenize(q);
    if (p.toks.empty()) { out = BoolNode(); out.term.clear(); return true; }
    out = p.ParseOr();
    return p.ok && p.pos >= p.toks.size();
}

static bool UltraWholeWordFind(const std::wstring& hay, const std::wstring& needle) {
    if (needle.empty()) return true;
    size_t at = 0;
    auto wordCh = [](wchar_t c) { return iswalnum(c) || c == L'_'; };
    while ((at = hay.find(needle, at)) != std::wstring::npos) {
        bool leftOk = at == 0 || !wordCh(hay[at - 1]);
        size_t end = at + needle.size();
        bool rightOk = end >= hay.size() || !wordCh(hay[end]);
        if (leftOk && rightOk) return true;
        ++at;
    }
    return false;
}

// nameForMatch / term must already be case-folded by the caller when case-insensitive.
static bool BoolEvalNode(const BoolNode& n, const std::wstring& nameForMatch, bool wholeWord) {
    switch (n.type) {
    case BoolNode::AND:
        for (const auto& k : n.kids) if (!BoolEvalNode(k, nameForMatch, wholeWord)) return false;
        return true;
    case BoolNode::OR:
        for (const auto& k : n.kids) if (BoolEvalNode(k, nameForMatch, wholeWord)) return true;
        return n.kids.empty();
    case BoolNode::NOT:
        return n.kids.empty() || !BoolEvalNode(n.kids[0], nameForMatch, wholeWord);
    default: {
        if (n.term.empty()) return true;
        if (n.term.find(L'*') != std::wstring::npos || n.term.find(L'?') != std::wstring::npos)
            return MftWildMatch(n.term.c_str(), nameForMatch.c_str());
        if (wholeWord) return UltraWholeWordFind(nameForMatch, n.term);
        return nameForMatch.find(n.term) != std::wstring::npos;
    }
    }
}
// Case-fold every term in place (for case-insensitive evaluation against lower names).
static void BoolLowerTerms(BoolNode& n) {
    n.term = Lower(n.term);
    for (auto& k : n.kids) BoolLowerTerms(k);
}
// Collect positive terms (for bloom pre-filtering); terms under NOT are skipped.
static void BoolCollectPositiveTerms(const BoolNode& n, bool negated, std::vector<std::wstring>& out) {
    if (n.type == BoolNode::TERM) {
        if (!negated && !n.term.empty() &&
            n.term.find(L'*') == std::wstring::npos && n.term.find(L'?') == std::wstring::npos)
            out.push_back(n.term);
        return;
    }
    bool neg = negated || n.type == BoolNode::NOT;
    for (const auto& k : n.kids) BoolCollectPositiveTerms(k, neg, out);
}

// ---------------------------------------------------------------- DEFLATE inflate
// Minimal RFC 1951 decoder (stored / fixed-Huffman / dynamic-Huffman blocks).
struct InflateBits {
    const BYTE* data; size_t size; size_t pos = 0; uint32_t bitbuf = 0; int bitcnt = 0;
    int Bits(int need) {
        while (bitcnt < need) {
            if (pos >= size) return -1;
            bitbuf |= (uint32_t)data[pos++] << bitcnt;
            bitcnt += 8;
        }
        int v = (int)(bitbuf & ((1u << need) - 1u));
        bitbuf >>= need; bitcnt -= need;
        return v;
    }
};
struct Huffman {
    // canonical codes, max 15 bits; counts + symbols sorted by code
    uint16_t counts[16] = {};
    std::vector<uint16_t> symbols;
    bool Build(const uint8_t* lengths, int n) {
        memset(counts, 0, sizeof(counts));
        for (int i = 0; i < n; ++i) counts[lengths[i]]++;
        if (counts[0] == n) return false;
        int left = 1;
        for (int len = 1; len < 16; ++len) {
            left <<= 1; left -= counts[len];
            if (left < 0) return false;
        }
        uint16_t offs[16] = {};
        offs[1] = 0;
        for (int len = 1; len < 15; ++len) offs[len + 1] = offs[len] + counts[len];
        symbols.assign(n, 0);
        for (int i = 0; i < n; ++i)
            if (lengths[i]) symbols[offs[lengths[i]]++] = (uint16_t)i;
        return true;
    }
    int Decode(InflateBits& b) const {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len) {
            int bit = b.Bits(1);
            if (bit < 0) return -1;
            code |= bit;
            int count = counts[len];
            if (code - first < count) return symbols[index + (code - first)];
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        return -1;
    }
};
static bool InflateRaw(const BYTE* data, size_t size, std::string& out, size_t maxOut) {
    static const uint16_t kLenBase[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
    static const uint8_t kLenExtra[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const uint16_t kDistBase[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
    static const uint8_t kDistExtra[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
    InflateBits b{ data, size };
    out.clear();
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
                    if (out.size() > maxOut) return false;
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
                    if (out.size() + (size_t)len > maxOut) return false;
                    size_t from = out.size() - (size_t)d;
                    for (int k = 0; k < len; ++k) out.push_back(out[from + (size_t)k]);
                }
            }
        }
        if (bfinal) break;
    }
    return true;
}
// zlib wrapper (RFC 1950) as used by PDF FlateDecode.
static bool InflateZlib(const BYTE* data, size_t size, std::string& out, size_t maxOut) {
    if (size < 2) return false;
    return InflateRaw(data + 2, size - 2, out, maxOut);
}

// ---------------------------------------------------------------- ZIP / Office
struct ZipEntryInfo {
    std::string name;
    uint16_t method = 0;
    uint32_t compSize = 0, uncompSize = 0, localOff = 0;
};
static uint16_t Rd16(const BYTE* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t Rd32(const BYTE* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

static bool ZipListEntries(const std::string& data, std::vector<ZipEntryInfo>& out) {
    out.clear();
    if (data.size() < 22) return false;
    const BYTE* d = (const BYTE*)data.data();
    size_t scan = data.size() > 65557 ? data.size() - 65557 : 0;
    size_t eocd = SIZE_MAX;
    for (size_t i = data.size() - 22 + 1; i-- > scan;) {
        if (Rd32(d + i) == 0x06054b50u) { eocd = i; break; }
    }
    if (eocd == SIZE_MAX) return false;
    uint32_t count = Rd16(d + eocd + 10);
    uint32_t cdOff = Rd32(d + eocd + 16);
    size_t p = cdOff;
    for (uint32_t i = 0; i < count && p + 46 <= data.size(); ++i) {
        if (Rd32(d + p) != 0x02014b50u) break;
        ZipEntryInfo e;
        e.method = Rd16(d + p + 10);
        e.compSize = Rd32(d + p + 20);
        e.uncompSize = Rd32(d + p + 24);
        uint16_t nameLen = Rd16(d + p + 28);
        uint16_t extraLen = Rd16(d + p + 30);
        uint16_t commentLen = Rd16(d + p + 32);
        e.localOff = Rd32(d + p + 42);
        if (p + 46 + nameLen > data.size()) break;
        e.name.assign((const char*)d + p + 46, nameLen);
        out.push_back(e);
        p += 46 + nameLen + extraLen + commentLen;
    }
    return !out.empty();
}
static bool ZipExtractEntry(const std::string& data, const ZipEntryInfo& e,
                            std::string& out, size_t maxOut) {
    const BYTE* d = (const BYTE*)data.data();
    size_t p = e.localOff;
    if (p + 30 > data.size() || Rd32(d + p) != 0x04034b50u) return false;
    uint16_t nameLen = Rd16(d + p + 26);
    uint16_t extraLen = Rd16(d + p + 28);
    size_t start = p + 30 + nameLen + extraLen;
    if (start + e.compSize > data.size()) return false;
    if (e.uncompSize > maxOut) return false;
    if (e.method == 0) {
        out.assign((const char*)d + start, e.compSize);
        return true;
    }
    if (e.method == 8) return InflateRaw(d + start, e.compSize, out, maxOut);
    return false;   // bzip2/lzma/etc. entries are not decoded (documented partial)
}

static std::wstring XmlToText(const std::string& xml) {
    std::wstring out;
    out.reserve(xml.size() / 2);
    bool inTag = false;
    for (size_t i = 0; i < xml.size(); ++i) {
        char c = xml[i];
        if (c == '<') { inTag = true; if (!out.empty() && out.back() != L' ' && out.back() != L'\n') out.push_back(L' '); continue; }
        if (c == '>') { inTag = false; continue; }
        if (inTag) continue;
        if (c == '&') {
            size_t semi = xml.find(';', i);
            if (semi != std::string::npos && semi - i <= 10) {
                std::string ent = xml.substr(i + 1, semi - i - 1);
                if (ent == "amp") out.push_back(L'&');
                else if (ent == "lt") out.push_back(L'<');
                else if (ent == "gt") out.push_back(L'>');
                else if (ent == "quot") out.push_back(L'"');
                else if (ent == "apos") out.push_back(L'\'');
                else if (ent.size() > 1 && ent[0] == '#') out.push_back((wchar_t)atoi(ent.c_str() + 1));
                else out.push_back(L' ');
                i = semi;
                continue;
            }
        }
        out.push_back((wchar_t)(BYTE)c);
    }
    return out;
}

// ---------------------------------------------------------------- PDF (partial)
static std::wstring PdfExtractText(const std::string& data) {
    std::wstring out;
    size_t pos = 0;
    while (pos < data.size()) {
        size_t s = data.find("stream", pos);
        if (s == std::string::npos) break;
        size_t start = s + 6;
        if (start < data.size() && data[start] == '\r') ++start;
        if (start < data.size() && data[start] == '\n') ++start;
        size_t e = data.find("endstream", start);
        if (e == std::string::npos) break;
        std::string raw = data.substr(start, e - start);
        while (!raw.empty() && (raw.back() == '\n' || raw.back() == '\r')) raw.pop_back();
        std::string content;
        if (!InflateZlib((const BYTE*)raw.data(), raw.size(), content, 32 * 1024 * 1024))
            content = raw;   // uncompressed stream
        // Extract literal strings shown by Tj / TJ / ' / "
        for (size_t i = 0; i < content.size(); ++i) {
            if (content[i] != '(') continue;
            std::string str;
            int depth = 1;
            size_t j = i + 1;
            for (; j < content.size() && depth > 0; ++j) {
                char c = content[j];
                if (c == '\\' && j + 1 < content.size()) {
                    char n = content[++j];
                    if (n == 'n') str.push_back('\n');
                    else if (n == 'r') str.push_back('\r');
                    else if (n == 't') str.push_back('\t');
                    else if (n >= '0' && n <= '7') {
                        int v = n - '0';
                        for (int k = 0; k < 2 && j + 1 < content.size() &&
                             content[j + 1] >= '0' && content[j + 1] <= '7'; ++k)
                            v = v * 8 + (content[++j] - '0');
                        str.push_back((char)v);
                    } else str.push_back(n);
                } else if (c == '(') { ++depth; str.push_back(c); }
                else if (c == ')') { if (--depth > 0) str.push_back(c); }
                else str.push_back(c);
            }
            // Only keep strings that a text-showing operator follows shortly after.
            std::string tail = content.substr(j, 24);
            if (tail.find("Tj") != std::string::npos || tail.find("TJ") != std::string::npos ||
                tail.find(']') != std::string::npos || tail.find('\'') != std::string::npos ||
                tail.find('"') != std::string::npos) {
                for (char c : str) out.push_back((wchar_t)(BYTE)c);
                out.push_back(L' ');
            }
            i = j;
        }
        out.push_back(L'\n');
        pos = e + 9;
        if (out.size() > 4 * 1024 * 1024) break;
    }
    return out;
}

// ---------------------------------------------------------------- content grep
static bool GrepInText(const std::wstring& text, const std::wstring& needle,
                       const UltraGrepOpts& opts, int& outLine, std::wstring& outSnippet) {
    outLine = 0; outSnippet.clear();
    if (needle.empty()) return true;
    std::wstring hay = opts.caseSensitive ? text : Lower(text);
    std::wstring ndl = opts.caseSensitive ? needle : Lower(needle);
    size_t hit = std::wstring::npos;
    if (opts.wholeWord) {
        size_t at = 0;
        auto wordCh = [](wchar_t c) { return iswalnum(c) || c == L'_'; };
        while ((at = hay.find(ndl, at)) != std::wstring::npos) {
            bool l = at == 0 || !wordCh(hay[at - 1]);
            size_t end = at + ndl.size();
            bool r = end >= hay.size() || !wordCh(hay[end]);
            if (l && r) { hit = at; break; }
            ++at;
        }
    } else {
        hit = hay.find(ndl);
    }
    if (hit == std::wstring::npos) return false;
    int line = 1;
    for (size_t i = 0; i < hit; ++i) if (text[i] == L'\n') ++line;
    size_t ls = text.rfind(L'\n', hit);
    ls = (ls == std::wstring::npos) ? 0 : ls + 1;
    size_t le = text.find(L'\n', hit);
    if (le == std::wstring::npos) le = text.size();
    outLine = line;
    outSnippet = Trim(text.substr(ls, imin(le - ls, (size_t)200)));
    return true;
}

static bool ReadWholeFileCapped(const std::wstring& path, std::string& out, size_t cap) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER li = {};
    if (!GetFileSizeEx(f, &li) || li.QuadPart <= 0 || (ULONGLONG)li.QuadPart > cap) {
        CloseHandle(f);
        return false;
    }
    out.clear();
    out.reserve((size_t)li.QuadPart);
    std::vector<char> buf(256 * 1024);   // heap: a 1 MB stack buffer overflowed under Wine
    for (;;) {
        DWORD rd = 0;
        if (!ReadFile(f, buf.data(), (DWORD)buf.size(), &rd, nullptr)) { CloseHandle(f); return false; }
        if (rd == 0) break;
        out.append(buf.data(), rd);
        if (out.size() > cap) { CloseHandle(f); return false; }
    }
    CloseHandle(f);
    return !out.empty();
}

static std::wstring DecodeTextBytes(const std::string& raw, bool& looksBinary) {
    looksBinary = false;
    if (raw.size() >= 2 && (BYTE)raw[0] == 0xFF && (BYTE)raw[1] == 0xFE) {
        size_t wn = (raw.size() - 2) / 2;
        return std::wstring((const wchar_t*)(raw.data() + 2), wn);
    }
    if (raw.size() >= 2 && (BYTE)raw[0] == 0xFE && (BYTE)raw[1] == 0xFF) {
        std::wstring t;
        t.reserve(raw.size() / 2);
        for (size_t i = 2; i + 1 < raw.size(); i += 2)
            t.push_back((wchar_t)(((BYTE)raw[i] << 8) | (BYTE)raw[i + 1]));
        return t;
    }
    size_t chk = imin(raw.size(), (size_t)512);
    for (size_t i = 0; i < chk; ++i) if (raw[i] == '\0') { looksBinary = true; return L""; }
    size_t off = (raw.size() >= 3 && (BYTE)raw[0] == 0xEF && (BYTE)raw[1] == 0xBB && (BYTE)raw[2] == 0xBF) ? 3 : 0;
    return StFromUtf8(raw.substr(off));
}

// Content search one file. Handles plain text (streaming read, 64 MB cap),
// ZIP archives, Office Open XML and PDF (partial). matchWhere names the
// archive entry/part when the hit came from inside a container.
static bool UltraGrepFileEx(const std::wstring& path, const std::wstring& needle,
                            const UltraGrepOpts& opts, int& outLine,
                            std::wstring& outSnippet, std::wstring& matchWhere) {
    outLine = 0; outSnippet.clear(); matchWhere.clear();
    if (needle.empty()) return true;
    std::wstring ext = ExtOf(path);   // includes dot, lower-case
    const size_t kCap = 64 * 1024 * 1024;
    if (ext == L".zip" || ext == L".docx" || ext == L".xlsx" || ext == L".pptx" ||
        ext == L".jar" || ext == L".epub" || ext == L".odt") {
        std::string data;
        if (!ReadWholeFileCapped(path, data, kCap)) return false;
        std::vector<ZipEntryInfo> entries;
        if (!ZipListEntries(data, entries)) return false;
        bool office = ext != L".zip" && ext != L".jar";
        for (const auto& e : entries) {
            if (!e.name.empty() && e.name.back() == '/') continue;
            std::wstring ename = StFromUtf8(e.name);
            std::wstring eext = ExtOf(ename);
            bool texty = office ? (eext == L".xml" || eext == L".rels")
                                : (eext == L".txt" || eext == L".md" || eext == L".xml" ||
                                   eext == L".json" || eext == L".csv" || eext == L".log" ||
                                   eext == L".ini" || eext == L".html" || eext == L".htm" ||
                                   eext == L".cpp" || eext == L".c" || eext == L".h" ||
                                   eext == L".py" || eext == L".js" || eext == L".ts" ||
                                   eext == L".css" || eext == L".yml" || eext == L".yaml" ||
                                   eext == L".sql" || eext == L".sh" || eext == L".bat" ||
                                   eext == L".ps1" || eext == L".rtf" || eext == L".xhtml");
            if (!texty) continue;
            std::string raw;
            if (!ZipExtractEntry(data, e, raw, 32 * 1024 * 1024)) continue;
            bool binEntry = false;
            std::wstring text = office ? XmlToText(raw) : DecodeTextBytes(raw, binEntry);
            if (binEntry) continue;
            if (text.empty()) continue;
            if (GrepInText(text, needle, opts, outLine, outSnippet)) {
                matchWhere = ename;
                return true;
            }
        }
        return false;
    }
    if (ext == L".pdf") {
        std::string data;
        if (!ReadWholeFileCapped(path, data, kCap)) return false;
        std::wstring text = PdfExtractText(data);
        if (text.empty()) return false;
        return GrepInText(text, needle, opts, outLine, outSnippet);
    }
    // Plain file: chunked streaming scan so large logs work without loading
    // everything as wide text. ASCII/UTF-8 needle searched in raw bytes;
    // UTF-16 files (BOM) are decoded whole (capped).
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER li = {};
    if (!GetFileSizeEx(f, &li) || li.QuadPart <= 0) { CloseHandle(f); return false; }
    BYTE head[4] = {}; DWORD hrd = 0;
    ReadFile(f, head, 4, &hrd, nullptr);
    bool utf16 = hrd >= 2 && ((head[0] == 0xFF && head[1] == 0xFE) || (head[0] == 0xFE && head[1] == 0xFF));
    if (utf16) {
        CloseHandle(f);
        std::string raw;
        if (!ReadWholeFileCapped(path, raw, kCap)) return false;
        bool bin = false;
        std::wstring text = DecodeTextBytes(raw, bin);
        return !bin && GrepInText(text, needle, opts, outLine, outSnippet);
    }
    SetFilePointer(f, 0, nullptr, FILE_BEGIN);
    std::string needleU = StToUtf8(opts.caseSensitive ? needle : Lower(needle));
    if (needleU.empty()) { CloseHandle(f); return false; }
    std::string carry;
    ULONGLONG scanned = 0;
    long long lineBase = 1;
    const ULONGLONG kScanCap = 512ULL * 1024 * 1024;
    std::vector<char> buf(1 << 20);
    bool firstChunk = true;
    for (;;) {
        DWORD rd = 0;
        if (!ReadFile(f, buf.data(), (DWORD)buf.size(), &rd, nullptr) || rd == 0) break;
        scanned += rd;
        if (scanned > kScanCap) break;
        std::string chunk = carry + std::string(buf.data(), rd);
        if (firstChunk) {
            firstChunk = false;
            size_t chk = imin(chunk.size(), (size_t)512);
            for (size_t i = 0; i < chk; ++i)
                if (chunk[i] == '\0') { CloseHandle(f); return false; }   // binary
        }
        std::string hay = chunk;
        if (!opts.caseSensitive)
            for (char& c : hay) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        size_t at = 0;
        while ((at = hay.find(needleU, at)) != std::string::npos) {
            bool okWord = true;
            if (opts.wholeWord) {
                auto wc = [](char c) { return isalnum((BYTE)c) || c == '_'; };
                bool l = at == 0 || !wc(hay[at - 1]);
                size_t end = at + needleU.size();
                bool r = end >= hay.size() || !wc(hay[end]);
                okWord = l && r;
            }
            if (okWord) {
                long long line = lineBase;
                for (size_t i = 0; i < at; ++i) if (chunk[i] == '\n') ++line;
                size_t ls = chunk.rfind('\n', at);
                ls = (ls == std::string::npos) ? 0 : ls + 1;
                size_t le = chunk.find('\n', at);
                if (le == std::string::npos) le = chunk.size();
                outLine = (int)line;
                outSnippet = Trim(StFromUtf8(chunk.substr(ls, imin(le - ls, (size_t)200))));
                CloseHandle(f);
                return true;
            }
            ++at;
        }
        // Keep an overlap tail so a match spanning chunks is still found;
        // count newlines in the part we are dropping.
        size_t keep = imin(chunk.size(), needleU.size() + 200);
        size_t drop = chunk.size() - keep;
        for (size_t i = 0; i < drop; ++i) if (chunk[i] == '\n') ++lineBase;
        carry = chunk.substr(drop);
    }
    CloseHandle(f);
    return false;
}

// ---------------------------------------------------------------- duplicates
static uint64_t UltraFnv1a64(const BYTE* data, size_t size, uint64_t h = 1469598103934665603ULL) {
    for (size_t i = 0; i < size; ++i) { h ^= data[i]; h *= 1099511628211ULL; }
    return h;
}
static bool UltraHashFile(const std::wstring& path, uint64_t& outHash) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    uint64_t h = 1469598103934665603ULL;
    std::vector<BYTE> buf(1 << 20);
    for (;;) {
        DWORD rd = 0;
        if (!ReadFile(f, buf.data(), (DWORD)buf.size(), &rd, nullptr)) { CloseHandle(f); return false; }
        if (rd == 0) break;
        h = UltraFnv1a64(buf.data(), rd, h);
    }
    CloseHandle(f);
    outHash = h;
    return true;
}

// ---------------------------------------------------------------- search history
static std::wstring UltraHistoryPath() {
    wchar_t lad[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, lad))) return L"";
    std::wstring d = std::wstring(lad) + L"\\StarDesktop";
    CreateDirectoryW(d.c_str(), nullptr);
    return d + L"\\ultrasearch-history.txt";
}
// Pure: newest first, de-duplicated, capped.
static std::vector<std::pair<std::wstring, std::wstring>> UltraHistoryPush(
        std::vector<std::pair<std::wstring, std::wstring>> hist,
        const std::wstring& nameQ, const std::wstring& contentQ, size_t cap = 20) {
    if (Trim(nameQ).empty() && Trim(contentQ).empty()) return hist;
    hist.erase(std::remove_if(hist.begin(), hist.end(),
        [&](const std::pair<std::wstring, std::wstring>& e) {
            return e.first == nameQ && e.second == contentQ;
        }), hist.end());
    hist.insert(hist.begin(), { nameQ, contentQ });
    if (hist.size() > cap) hist.resize(cap);
    return hist;
}
static std::vector<std::pair<std::wstring, std::wstring>> UltraHistoryLoad() {
    std::vector<std::pair<std::wstring, std::wstring>> out;
    std::wstring p = UltraHistoryPath();
    if (p.empty()) return out;
    HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return out;
    DWORD sz = GetFileSize(f, nullptr);
    if (sz > 0 && sz < 262144) {
        std::string buf(sz, '\0'); DWORD rd = 0;
        if (ReadFile(f, &buf[0], sz, &rd, nullptr) && rd > 0) {
            std::wstring ws = StFromUtf8(buf.substr(0, rd));
            size_t at = 0;
            while (at < ws.size()) {
                size_t nl = ws.find(L'\n', at);
                if (nl == std::wstring::npos) nl = ws.size();
                std::wstring ln = ws.substr(at, nl - at);
                if (!ln.empty() && ln.back() == L'\r') ln.pop_back();
                size_t tab = ln.find(L'\t');
                if (tab != std::wstring::npos) out.push_back({ ln.substr(0, tab), ln.substr(tab + 1) });
                at = nl + 1;
            }
        }
    }
    CloseHandle(f);
    return out;
}
static void UltraHistorySave(const std::vector<std::pair<std::wstring, std::wstring>>& hist) {
    std::wstring p = UltraHistoryPath();
    if (p.empty()) return;
    std::string out;
    for (const auto& e : hist) out += StToUtf8(e.first) + "\t" + StToUtf8(e.second) + "\n";
    HANDLE f = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(f, out.data(), (DWORD)out.size(), &w, nullptr);
        CloseHandle(f);
    }
}
