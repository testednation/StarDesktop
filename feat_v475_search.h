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

// ---------------------------------------------------------------- streaming inflate (4.76.0)
// Same RFC 1951 decoder, but input is pulled in chunks and output is pushed
// to a sink in chunks; only a 32 KB history window is retained, so entries of
// any size decode in constant memory. The sink returns false to stop early
// (e.g. grep hit found). maxOut is a zip-bomb safety ceiling on total
// extracted bytes (0 = no ceiling); hitting it fails the decode.
struct InflateSource {
    virtual ~InflateSource() {}
    virtual bool Read(BYTE* buf, size_t want, size_t& got) = 0;   // got=0 at EOF
};
struct InflateSink {
    virtual ~InflateSink() {}
    virtual bool Write(const BYTE* buf, size_t len) = 0;          // false = stop
};
struct InflateStreamBits {
    InflateSource* src;
    BYTE inbuf[65536];
    size_t inpos = 0, inlen = 0;
    uint32_t bitbuf = 0; int bitcnt = 0;
    bool eof = false;
    int NextByte() {
        if (inpos >= inlen) {
            if (eof) return -1;
            size_t got = 0;
            if (!src->Read(inbuf, sizeof(inbuf), got) || got == 0) { eof = true; return -1; }
            inpos = 0; inlen = got;
        }
        return inbuf[inpos++];
    }
    int Bits(int need) {
        while (bitcnt < need) {
            int b = NextByte();
            if (b < 0) return -1;
            bitbuf |= (uint32_t)b << bitcnt;
            bitcnt += 8;
        }
        int v = (int)(bitbuf & ((1u << need) - 1u));
        bitbuf >>= need; bitcnt -= need;
        return v;
    }
    void AlignByte() { bitbuf = 0; bitcnt = 0; }
};
// Returns: 1 = decoded fully, 0 = sink stopped early (not an error),
// -1 = corrupt input / ceiling hit.
static int InflateStreamRaw(InflateSource& src, InflateSink& sink, ULONGLONG maxOut,
                            ULONGLONG* totalOut = nullptr) {
    static const uint16_t kLenBase[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
    static const uint8_t kLenExtra[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const uint16_t kDistBase[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
    static const uint8_t kDistExtra[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
    InflateStreamBits b; b.src = &src;
    std::vector<BYTE> window(32768, 0);
    size_t wpos = 0;
    ULONGLONG produced = 0;
    std::string outbuf;
    outbuf.reserve(65536);
    auto flush = [&]() -> bool {
        if (outbuf.empty()) return true;
        bool ok = sink.Write((const BYTE*)outbuf.data(), outbuf.size());
        outbuf.clear();
        return ok;
    };
    auto emit = [&](BYTE c) -> int {   // 1 ok, 0 sink-stop, -1 ceiling
        window[wpos] = c;
        wpos = (wpos + 1) & 32767;
        outbuf.push_back((char)c);
        ++produced;
        if (maxOut && produced > maxOut) return -1;
        if (outbuf.size() >= 65536) return flush() ? 1 : 0;
        return 1;
    };
    for (;;) {
        int bfinal = b.Bits(1);
        int btype = b.Bits(2);
        if (bfinal < 0 || btype < 0) return -1;
        if (btype == 0) {
            b.AlignByte();
            int l0 = b.NextByte(), l1 = b.NextByte(), n0 = b.NextByte(), n1 = b.NextByte();
            if (l0 < 0 || l1 < 0 || n0 < 0 || n1 < 0) return -1;
            unsigned len = (unsigned)(l0 | (l1 << 8));
            unsigned nlen = (unsigned)(n0 | (n1 << 8));
            if (len != (~nlen & 0xFFFFu)) return -1;
            for (unsigned i = 0; i < len; ++i) {
                int c = b.NextByte();
                if (c < 0) return -1;
                int r = emit((BYTE)c);
                if (r != 1) { if (totalOut) *totalOut = produced; return r; }
            }
        } else {
            Huffman lit, dist;
            if (btype == 1) {
                uint8_t ll[288], dd[32];
                for (int i = 0; i < 144; ++i) ll[i] = 8;
                for (int i = 144; i < 256; ++i) ll[i] = 9;
                for (int i = 256; i < 280; ++i) ll[i] = 7;
                for (int i = 280; i < 288; ++i) ll[i] = 8;
                for (int i = 0; i < 32; ++i) dd[i] = 5;
                if (!lit.Build(ll, 288) || !dist.Build(dd, 32)) return -1;
            } else if (btype == 2) {
                int hlit = b.Bits(5), hdist = b.Bits(5), hclen = b.Bits(4);
                if (hlit < 0 || hdist < 0 || hclen < 0) return -1;
                hlit += 257; hdist += 1; hclen += 4;
                static const uint8_t kOrder[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
                uint8_t clen[19] = {};
                for (int i = 0; i < hclen; ++i) {
                    int v = b.Bits(3);
                    if (v < 0) return -1;
                    clen[kOrder[i]] = (uint8_t)v;
                }
                Huffman ch;
                if (!ch.Build(clen, 19)) return -1;
                uint8_t lengths[288 + 32] = {};
                int total = hlit + hdist, i = 0;
                while (i < total) {
                    // Huffman::Decode works on InflateBits; adapt via a shim:
                    // decode one symbol by hand from the streaming bit reader.
                    int sym = -1;
                    {
                        int code = 0, first = 0, index = 0;
                        for (int len = 1; len < 16; ++len) {
                            int bit = b.Bits(1);
                            if (bit < 0) return -1;
                            code |= bit;
                            int count = ch.counts[len];
                            if (code - first < count) { sym = ch.symbols[index + (code - first)]; break; }
                            index += count;
                            first = (first + count) << 1;
                            code <<= 1;
                        }
                    }
                    if (sym < 0) return -1;
                    if (sym < 16) lengths[i++] = (uint8_t)sym;
                    else if (sym == 16) {
                        if (i == 0) return -1;
                        int rep = b.Bits(2); if (rep < 0) return -1;
                        rep += 3;
                        uint8_t prev = lengths[i - 1];
                        while (rep-- > 0 && i < total) lengths[i++] = prev;
                    } else if (sym == 17) {
                        int rep = b.Bits(3); if (rep < 0) return -1;
                        rep += 3;
                        while (rep-- > 0 && i < total) lengths[i++] = 0;
                    } else {
                        int rep = b.Bits(7); if (rep < 0) return -1;
                        rep += 11;
                        while (rep-- > 0 && i < total) lengths[i++] = 0;
                    }
                }
                if (!lit.Build(lengths, hlit) || !dist.Build(lengths + hlit, hdist)) return -1;
            } else return -1;
            auto decodeSym = [&](const Huffman& h) -> int {
                int code = 0, first = 0, index = 0;
                for (int len = 1; len < 16; ++len) {
                    int bit = b.Bits(1);
                    if (bit < 0) return -1;
                    code |= bit;
                    int count = h.counts[len];
                    if (code - first < count) return h.symbols[index + (code - first)];
                    index += count;
                    first = (first + count) << 1;
                    code <<= 1;
                }
                return -1;
            };
            for (;;) {
                int sym = decodeSym(lit);
                if (sym < 0) return -1;
                if (sym < 256) {
                    int r = emit((BYTE)sym);
                    if (r != 1) { if (totalOut) *totalOut = produced; return r; }
                } else if (sym == 256) {
                    break;
                } else {
                    int li = sym - 257;
                    if (li >= 29) return -1;
                    int len = kLenBase[li];
                    if (kLenExtra[li]) {
                        int e = b.Bits(kLenExtra[li]);
                        if (e < 0) return -1;
                        len += e;
                    }
                    int dsym = decodeSym(dist);
                    if (dsym < 0 || dsym >= 30) return -1;
                    int d = kDistBase[dsym];
                    if (kDistExtra[dsym]) {
                        int e = b.Bits(kDistExtra[dsym]);
                        if (e < 0) return -1;
                        d += e;
                    }
                    if ((ULONGLONG)d > produced) return -1;
                    for (int k = 0; k < len; ++k) {
                        BYTE c = window[(wpos + 32768 - (size_t)d) & 32767];
                        int r = emit(c);
                        if (r != 1) { if (totalOut) *totalOut = produced; return r; }
                    }
                }
            }
        }
        if (bfinal) break;
    }
    if (totalOut) *totalOut = produced;
    return flush() ? 1 : 0;
}
// Bounded file source: reads at most `remaining` bytes from the current
// file position (one ZIP entry / PDF stream), never the whole container.
struct FileBoundedSource : InflateSource {
    HANDLE f; ULONGLONG remaining;
    FileBoundedSource(HANDLE fh, ULONGLONG rem) : f(fh), remaining(rem) {}
    bool Read(BYTE* buf, size_t want, size_t& got) override {
        got = 0;
        if (remaining == 0) return true;
        DWORD toRead = (DWORD)imin((ULONGLONG)want, remaining);
        DWORD rd = 0;
        if (!ReadFile(f, buf, toRead, &rd, nullptr)) return false;
        got = rd;
        remaining -= rd;
        return true;
    }
};
struct CollectSink : InflateSink {
    std::string data;
    size_t cap;
    explicit CollectSink(size_t c) : cap(c) {}
    bool Write(const BYTE* buf, size_t len) override {
        if (data.size() + len > cap) return false;
        data.append((const char*)buf, len);
        return true;
    }
};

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

// ---------------------------------------------------------------- PDF (4.76.0: ToUnicode)
// Subset-font PDFs encode text as custom character codes; the real Unicode
// lives in each font's /ToUnicode CMap (beginbfchar / beginbfrange). We parse
// every CMap in the file, merge them (plus per-font-object maps when the
// resource wiring is parseable), and decode Tj/TJ literal + hex strings
// through the map, falling back to raw bytes when no mapping applies.
struct PdfCMap {
    // code (1 or 2 bytes, big-endian value) -> Unicode string
    std::unordered_map<uint32_t, std::wstring> map;
    int codeBytes = 2;            // dominant code length in this map
};
static bool PdfHexToBytes(const std::string& hex, std::string& out) {
    out.clear();
    int hi = -1;
    for (char c : hex) {
        int v;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
        else continue;
        if (hi < 0) hi = v;
        else { out.push_back((char)((hi << 4) | v)); hi = -1; }
    }
    if (hi >= 0) out.push_back((char)(hi << 4));
    return true;
}
static std::wstring PdfUtf16BeToWide(const std::string& bytes) {
    std::wstring out;
    if (bytes.size() >= 2 && bytes.size() % 2 == 0) {
        for (size_t i = 0; i + 1 < bytes.size(); i += 2)
            out.push_back((wchar_t)(((BYTE)bytes[i] << 8) | (BYTE)bytes[i + 1]));
        return out;
    }
    for (BYTE c : bytes) out.push_back((wchar_t)c);
    return out;
}
// Extract <hex> tokens from a CMap section body.
static std::vector<std::string> PdfHexTokens(const std::string& s, size_t begin, size_t end) {
    std::vector<std::string> out;
    size_t i = begin;
    while (i < end) {
        size_t lt = s.find('<', i);
        if (lt == std::string::npos || lt >= end) break;
        if (lt + 1 < end && s[lt + 1] == '<') { i = lt + 2; continue; }   // dict open
        size_t gt = s.find('>', lt);
        if (gt == std::string::npos || gt > end) break;
        std::string bytes;
        PdfHexToBytes(s.substr(lt + 1, gt - lt - 1), bytes);
        out.push_back(bytes);
        i = gt + 1;
    }
    return out;
}
static uint32_t PdfCodeValue(const std::string& bytes) {
    uint32_t v = 0;
    for (BYTE c : bytes) v = (v << 8) | c;
    return v;
}
static bool PdfParseCMap(const std::string& text, PdfCMap& cmap) {
    bool any = false;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t bf = text.find("beginbfchar", pos);
        size_t br = text.find("beginbfrange", pos);
        if (bf == std::string::npos && br == std::string::npos) break;
        if (bf != std::string::npos && (br == std::string::npos || bf < br)) {
            size_t end = text.find("endbfchar", bf);
            if (end == std::string::npos) break;
            auto toks = PdfHexTokens(text, bf, end);
            for (size_t i = 0; i + 1 < toks.size(); i += 2) {
                if (toks[i].empty() || toks[i].size() > 4) continue;
                cmap.map[PdfCodeValue(toks[i])] = PdfUtf16BeToWide(toks[i + 1]);
                if ((int)toks[i].size() > cmap.codeBytes || cmap.map.size() == 1)
                    cmap.codeBytes = (int)toks[i].size();
                any = true;
            }
            pos = end + 9;
        } else {
            size_t end = text.find("endbfrange", br);
            if (end == std::string::npos) break;
            // Forms: <lo> <hi> <dstStart>   or   <lo> <hi> [<d1> <d2> ...]
            size_t i = br;
            while (i < end) {
                size_t lt = text.find('<', i);
                if (lt == std::string::npos || lt >= end) break;
                // Grab the next three hex tokens, watching for '[' after two.
                std::function<bool(size_t, std::string&, size_t&)> nextTok =
                    [&](size_t from, std::string& tok, size_t& after) -> bool {
                    size_t a = text.find('<', from);
                    if (a == std::string::npos || a >= end) return false;
                    if (a + 1 < end && text[a + 1] == '<') return nextTok(a + 2, tok, after);
                    size_t g = text.find('>', a);
                    if (g == std::string::npos || g > end) return false;
                    PdfHexToBytes(text.substr(a + 1, g - a - 1), tok);
                    after = g + 1;
                    return true;
                };
                std::string loB, hiB;
                size_t afterLo = 0, afterHi = 0;
                if (!nextTok(i, loB, afterLo) || !nextTok(afterLo, hiB, afterHi)) break;
                uint32_t lo = PdfCodeValue(loB), hi = PdfCodeValue(hiB);
                if (hi < lo || hi - lo > 65536) { i = afterHi; continue; }
                size_t bracket = text.find('[', afterHi);
                size_t nextLt = text.find('<', afterHi);
                if (bracket != std::string::npos && bracket < end &&
                    (nextLt == std::string::npos || bracket < nextLt)) {
                    size_t close = text.find(']', bracket);
                    if (close == std::string::npos || close > end) break;
                    auto dsts = PdfHexTokens(text, bracket, close);
                    for (size_t k = 0; k < dsts.size() && lo + k <= hi; ++k) {
                        cmap.map[lo + (uint32_t)k] = PdfUtf16BeToWide(dsts[k]);
                        any = true;
                    }
                    if (!loB.empty()) cmap.codeBytes = (int)loB.size();
                    i = close + 1;
                } else {
                    std::string dstB;
                    size_t afterDst = 0;
                    if (!nextTok(afterHi, dstB, afterDst)) break;
                    std::wstring dst = PdfUtf16BeToWide(dstB);
                    for (uint32_t code = lo; code <= hi; ++code) {
                        std::wstring d = dst;
                        if (!d.empty()) d.back() = (wchar_t)(d.back() + (code - lo));
                        cmap.map[code] = d;
                        any = true;
                    }
                    if (!loB.empty()) cmap.codeBytes = (int)loB.size();
                    i = afterDst;
                }
            }
            pos = end + 10;
        }
    }
    return any;
}
// Decode one shown string (raw bytes) through a CMap when the codes line up;
// otherwise return the raw bytes as Latin-1-ish text (the 4.75 behaviour).
static std::wstring PdfDecodeShown(const std::string& raw, const PdfCMap* cmap) {
    if (cmap && !cmap->map.empty() && raw.size() >= 1) {
        int cb = cmap->codeBytes;
        if (cb >= 1 && cb <= 4 && raw.size() % (size_t)cb == 0) {
            std::wstring out;
            size_t hits = 0, total = raw.size() / (size_t)cb;
            for (size_t i = 0; i < raw.size(); i += (size_t)cb) {
                uint32_t code = 0;
                for (int k = 0; k < cb; ++k) code = (code << 8) | (BYTE)raw[i + (size_t)k];
                auto it = cmap->map.find(code);
                if (it != cmap->map.end()) { out += it->second; ++hits; }
                else if (cb == 1) out.push_back((wchar_t)(BYTE)raw[i]);
                else out.push_back(L' ');
            }
            // Only trust the map when most codes actually resolve; otherwise
            // this string is probably plain text that happens to be even-length.
            if (hits > 0 && hits * 2 >= total) return out;
        }
        // 1-byte codes are common in simple subset fonts even when another
        // font in the file uses 2-byte CIDs.
        if (cb != 1) {
            std::wstring out;
            size_t hits = 0;
            for (BYTE c : raw) {
                auto it = cmap->map.find(c);
                if (it != cmap->map.end()) { out += it->second; ++hits; }
                else out.push_back((wchar_t)c);
            }
            if (hits > 0 && hits * 2 >= raw.size()) return out;
        }
    }
    // UTF-16BE with BOM (some generators emit shown text that way).
    if (raw.size() >= 2 && (BYTE)raw[0] == 0xFE && (BYTE)raw[1] == 0xFF)
        return PdfUtf16BeToWide(raw.substr(2));
    std::wstring out;
    for (BYTE c : raw) out.push_back((wchar_t)c);
    return out;
}
// Parse one PDF literal string starting at content[i]=='(' ; returns bytes
// and advances i past the closing paren.
static std::string PdfLiteralString(const std::string& content, size_t& i) {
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
            else if (n == 'b') str.push_back('\b');
            else if (n == 'f') str.push_back('\f');
            else if (n >= '0' && n <= '7') {
                int v = n - '0';
                for (int k = 0; k < 2 && j + 1 < content.size() &&
                     content[j + 1] >= '0' && content[j + 1] <= '7'; ++k)
                    v = v * 8 + (content[++j] - '0');
                str.push_back((char)v);
            } else if (n != '\n' && n != '\r') str.push_back(n);
        } else if (c == '(') { ++depth; str.push_back(c); }
        else if (c == ')') { if (--depth > 0) str.push_back(c); }
        else str.push_back(c);
    }
    i = j;
    return str;
}
// Extract shown text from one content stream. fontMaps: resource name
// ("/F1") -> CMap when known; merged is the fallback for every font.
static std::wstring PdfContentText(const std::string& content,
                                   const std::unordered_map<std::string, PdfCMap>& fontMaps,
                                   const PdfCMap* merged) {
    std::wstring out;
    const PdfCMap* cur = merged;
    size_t i = 0;
    while (i < content.size()) {
        char c = content[i];
        if (c == '/') {
            // Possible font selection: /F1 12 Tf
            size_t j = i + 1;
            while (j < content.size() && (isalnum((BYTE)content[j]) || content[j] == '+' ||
                   content[j] == '-' || content[j] == '_' || content[j] == '.')) ++j;
            std::string name = content.substr(i, j - i);
            std::string tail = content.substr(j, 24);
            if (tail.find(" Tf") != std::string::npos) {
                auto it = fontMaps.find(name);
                cur = it != fontMaps.end() ? &it->second : merged;
            }
            i = j;
            continue;
        }
        if (c == '(') {
            std::string raw = PdfLiteralString(content, i);
            std::string tail = content.substr(i, 24);
            if (tail.find("Tj") != std::string::npos || tail.find("TJ") != std::string::npos ||
                tail.find(']') != std::string::npos || tail.find('\'') != std::string::npos ||
                tail.find('"') != std::string::npos) {
                out += PdfDecodeShown(raw, cur);
                out.push_back(L' ');
            }
            continue;
        }
        if (c == '<' && i + 1 < content.size() && content[i + 1] != '<') {
            size_t gt = content.find('>', i);
            if (gt == std::string::npos) break;
            std::string raw;
            PdfHexToBytes(content.substr(i + 1, gt - i - 1), raw);
            std::string tail = content.substr(gt + 1, 24);
            if (tail.find("Tj") != std::string::npos || tail.find("TJ") != std::string::npos ||
                tail.find(']') != std::string::npos || tail.find('\'') != std::string::npos ||
                tail.find('"') != std::string::npos) {
                out += PdfDecodeShown(raw, cur);
                out.push_back(L' ');
            }
            i = gt + 1;
            continue;
        }
        ++i;
    }
    return out;
}
// Split a PDF (in memory) into decoded streams. Each stream is inflated with
// a per-stream ceiling; uncompressed streams pass through.
static std::vector<std::string> PdfStreams(const std::string& data, size_t perStreamCap) {
    std::vector<std::string> streams;
    size_t pos = 0;
    while (pos < data.size()) {
        size_t s = data.find("stream", pos);
        if (s == std::string::npos) break;
        if (s >= 3 && data.compare(s - 3, 3, "end") == 0) { pos = s + 6; continue; }
        size_t start = s + 6;
        if (start < data.size() && data[start] == '\r') ++start;
        if (start < data.size() && data[start] == '\n') ++start;
        size_t e = data.find("endstream", start);
        if (e == std::string::npos) break;
        std::string raw = data.substr(start, e - start);
        while (!raw.empty() && (raw.back() == '\n' || raw.back() == '\r')) raw.pop_back();
        std::string content;
        if (!InflateZlib((const BYTE*)raw.data(), raw.size(), content, perStreamCap))
            content = raw;
        streams.push_back(std::move(content));
        pos = e + 9;
    }
    return streams;
}
// Map font resource names to CMaps when the object wiring is parseable:
//   /F1 12 0 R  ...  12 0 obj << ... /ToUnicode 34 0 R ... >>  ...
//   34 0 obj << ... >> stream <CMap> endstream
// Falls back to the merged map for anything unresolved.
static void PdfCollectCMaps(const std::string& data,
                            const std::vector<std::string>& streams,
                            std::unordered_map<std::string, PdfCMap>& fontMaps,
                            PdfCMap& merged) {
    // Object number -> stream index, by scanning "N 0 obj" before each stream.
    std::unordered_map<int, size_t> objStream;
    {
        size_t pos = 0, sidx = 0;
        int curObj = -1;
        while (pos < data.size() && sidx < streams.size()) {
            size_t objAt = data.find(" obj", pos);
            size_t strAt = data.find("stream", pos);
            if (strAt == std::string::npos) break;
            if (data.compare(strAt >= 3 ? strAt - 3 : 0, 3, "end") == 0 && strAt >= 3) {
                pos = strAt + 6;
                continue;
            }
            if (objAt != std::string::npos && objAt < strAt) {
                size_t b = objAt;
                while (b > 0 && isdigit((BYTE)data[b - 1])) --b;
                // "N G obj": generation digit(s) sit between N and " obj".
                size_t g = b;
                while (g > 0 && data[g - 1] == ' ') --g;
                size_t nb = g;
                while (nb > 0 && isdigit((BYTE)data[nb - 1])) --nb;
                if (nb < g) curObj = atoi(data.substr(nb, g - nb).c_str());
                pos = objAt + 4;
                continue;
            }
            if (curObj >= 0) objStream[curObj] = sidx;
            ++sidx;
            size_t e = data.find("endstream", strAt);
            if (e == std::string::npos) break;
            pos = e + 9;
            curObj = -1;
        }
    }
    // Object number -> its ToUnicode CMap (parsed from the target stream).
    std::unordered_map<int, PdfCMap> objCMap;
    for (const auto& st : streams) {
        PdfCMap cm;
        if (PdfParseCMap(st, cm)) {
            for (const auto& kv : cm.map) merged.map[kv.first] = kv.second;
            if (cm.codeBytes > merged.codeBytes || merged.map.size() == cm.map.size())
                merged.codeBytes = cm.codeBytes;
        }
    }
    // /ToUnicode N 0 R inside object M -> M's font uses stream of N.
    {
        size_t pos = 0;
        int curObj = -1;
        while (pos < data.size()) {
            size_t objAt = data.find(" obj", pos);
            size_t tuAt = data.find("/ToUnicode", pos);
            if (tuAt == std::string::npos) break;
            if (objAt != std::string::npos && objAt < tuAt) {
                size_t b = objAt;
                while (b > 0 && isdigit((BYTE)data[b - 1])) --b;
                size_t g = b;
                while (g > 0 && data[g - 1] == ' ') --g;
                size_t nb = g;
                while (nb > 0 && isdigit((BYTE)data[nb - 1])) --nb;
                if (nb < g) curObj = atoi(data.substr(nb, g - nb).c_str());
                pos = objAt + 4;
                continue;
            }
            int target = atoi(data.c_str() + tuAt + 10);
            auto sit = objStream.find(target);
            if (curObj >= 0 && sit != objStream.end()) {
                PdfCMap cm;
                if (PdfParseCMap(streams[sit->second], cm)) objCMap[curObj] = std::move(cm);
            }
            pos = tuAt + 10;
        }
    }
    // /F1 12 0 R resource entries -> fontMaps["/F1"].
    for (size_t i = 0; i + 1 < data.size(); ++i) {
        if (data[i] != '/') continue;
        size_t j = i + 1;
        while (j < data.size() && (isalnum((BYTE)data[j]) || data[j] == '+' ||
               data[j] == '-' || data[j] == '_' || data[j] == '.')) ++j;
        if (j == i + 1) continue;
        const char* p = data.c_str() + j;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
        if (!isdigit((BYTE)*p)) { i = j; continue; }
        int objNum = atoi(p);
        while (isdigit((BYTE)*p)) ++p;
        while (*p == ' ') ++p;
        if (!isdigit((BYTE)*p)) { i = j; continue; }
        while (isdigit((BYTE)*p)) ++p;
        while (*p == ' ') ++p;
        if (*p != 'R') { i = j; continue; }
        auto it = objCMap.find(objNum);
        if (it != objCMap.end()) fontMaps[data.substr(i, j - i)] = it->second;
        i = j;
    }
}
static std::wstring PdfExtractText(const std::string& data) {
    auto streams = PdfStreams(data, 64 * 1024 * 1024);
    std::unordered_map<std::string, PdfCMap> fontMaps;
    PdfCMap merged;
    PdfCollectCMaps(data, streams, fontMaps, merged);
    std::wstring out;
    for (const auto& st : streams) {
        if (st.find("beginbfchar") != std::string::npos ||
            st.find("beginbfrange") != std::string::npos) continue;   // CMap, not content
        out += PdfContentText(st, fontMaps, merged.map.empty() ? nullptr : &merged);
        out.push_back(L'\n');
        if (out.size() > 16 * 1024 * 1024) break;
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

// ---------------------------------------------------------------- streaming grep (4.76.0)
// Chunk-fed needle search with an overlap carry, so a match spanning chunk
// boundaries is found and memory stays flat at any file/entry size.
struct WideStreamGrep {
    std::wstring needle;          // already case-folded when insensitive
    UltraGrepOpts opts;
    std::wstring carry;
    long long lineBase = 1;
    bool found = false;
    int outLine = 0;
    std::wstring snippet;
    WideStreamGrep(const std::wstring& n, const UltraGrepOpts& o)
        : needle(o.caseSensitive ? n : Lower(n)), opts(o) {}
    // Returns false once found (caller may stop feeding / decoding).
    bool Feed(const std::wstring& chunkIn) {
        if (found) return false;
        if (needle.empty()) { found = true; outLine = 1; return false; }
        std::wstring chunk = carry + chunkIn;
        std::wstring hay = opts.caseSensitive ? chunk : Lower(chunk);
        size_t at = 0;
        while ((at = hay.find(needle, at)) != std::wstring::npos) {
            bool okWord = true;
            if (opts.wholeWord) {
                auto wc = [](wchar_t c) { return iswalnum(c) || c == L'_'; };
                bool l = at == 0 || !wc(hay[at - 1]);
                size_t end = at + needle.size();
                // A match ending exactly at the buffer end might continue in
                // the next chunk; only accept it if this is clearly final
                // (handled by keeping the tail in carry below).
                bool r = end < hay.size() ? !wc(hay[end]) : false;
                okWord = l && r;
                if (end >= hay.size()) break;   // wait for more context
            }
            if (okWord) {
                long long line = lineBase;
                for (size_t i = 0; i < at; ++i) if (chunk[i] == L'\n') ++line;
                size_t ls = chunk.rfind(L'\n', at);
                ls = (ls == std::wstring::npos) ? 0 : ls + 1;
                size_t le = chunk.find(L'\n', at);
                if (le == std::wstring::npos) le = chunk.size();
                outLine = (int)line;
                snippet = Trim(chunk.substr(ls, imin(le - ls, (size_t)200)));
                found = true;
                return false;
            }
            ++at;
        }
        size_t keep = imin(chunk.size(), needle.size() + 200);
        size_t drop = chunk.size() - keep;
        for (size_t i = 0; i < drop; ++i) if (chunk[i] == L'\n') ++lineBase;
        carry = chunk.substr(drop);
        return true;
    }
    // End of stream: a whole-word match ending at EOF is valid.
    bool Finish() {
        if (found) return true;
        if (opts.wholeWord && !carry.empty()) {
            std::wstring hay = opts.caseSensitive ? carry : Lower(carry);
            size_t at = 0;
            auto wc = [](wchar_t c) { return iswalnum(c) || c == L'_'; };
            while ((at = hay.find(needle, at)) != std::wstring::npos) {
                bool l = at == 0 || !wc(hay[at - 1]);
                size_t end = at + needle.size();
                bool r = end >= hay.size() || !wc(hay[end]);
                if (l && r) {
                    long long line = lineBase;
                    for (size_t i = 0; i < at; ++i) if (carry[i] == L'\n') ++line;
                    size_t ls = carry.rfind(L'\n', at);
                    ls = (ls == std::wstring::npos) ? 0 : ls + 1;
                    size_t le = carry.find(L'\n', at);
                    if (le == std::wstring::npos) le = carry.size();
                    outLine = (int)line;
                    snippet = Trim(carry.substr(ls, imin(le - ls, (size_t)200)));
                    found = true;
                    return true;
                }
                ++at;
            }
        }
        return found;
    }
};
// Byte-fed variant for UTF-8/ASCII text (needle searched as UTF-8 bytes).
struct ByteStreamGrep {
    std::string needle;           // UTF-8, ASCII-folded when insensitive
    UltraGrepOpts opts;
    std::string carry;
    long long lineBase = 1;
    bool found = false;
    int outLine = 0;
    std::wstring snippet;
    ByteStreamGrep(const std::wstring& n, const UltraGrepOpts& o) : opts(o) {
        needle = StToUtf8(o.caseSensitive ? n : Lower(n));
    }
    bool Feed(const BYTE* data, size_t len) {
        if (found) return false;
        if (needle.empty()) { found = true; outLine = 1; return false; }
        std::string chunk = carry + std::string((const char*)data, len);
        std::string hay = chunk;
        if (!opts.caseSensitive)
            for (char& c : hay) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        size_t at = 0;
        while ((at = hay.find(needle, at)) != std::string::npos) {
            bool okWord = true;
            if (opts.wholeWord) {
                auto wc = [](char c) { return isalnum((BYTE)c) || c == '_'; };
                bool l = at == 0 || !wc(hay[at - 1]);
                size_t end = at + needle.size();
                if (end >= hay.size()) break;   // need next chunk for context
                okWord = l && !wc(hay[end]);
            }
            if (okWord) {
                long long line = lineBase;
                for (size_t i = 0; i < at; ++i) if (chunk[i] == '\n') ++line;
                size_t ls = chunk.rfind('\n', at);
                ls = (ls == std::string::npos) ? 0 : ls + 1;
                size_t le = chunk.find('\n', at);
                if (le == std::string::npos) le = chunk.size();
                outLine = (int)line;
                snippet = Trim(StFromUtf8(chunk.substr(ls, imin(le - ls, (size_t)200))));
                found = true;
                return false;
            }
            ++at;
        }
        size_t keep = imin(chunk.size(), needle.size() + 200);
        size_t drop = chunk.size() - keep;
        for (size_t i = 0; i < drop; ++i) if (chunk[i] == '\n') ++lineBase;
        carry = chunk.substr(drop);
        return true;
    }
    bool Finish() {
        if (found) return true;
        if (opts.wholeWord && !carry.empty()) {
            std::string hay = carry;
            if (!opts.caseSensitive)
                for (char& c : hay) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
            size_t at = 0;
            auto wc = [](char c) { return isalnum((BYTE)c) || c == '_'; };
            while ((at = hay.find(needle, at)) != std::string::npos) {
                bool l = at == 0 || !wc(hay[at - 1]);
                size_t end = at + needle.size();
                bool r = end >= hay.size() || !wc(hay[end]);
                if (l && r) {
                    long long line = lineBase;
                    for (size_t i = 0; i < at; ++i) if (carry[i] == '\n') ++line;
                    size_t ls = carry.rfind('\n', at);
                    ls = (ls == std::string::npos) ? 0 : ls + 1;
                    size_t le = carry.find('\n', at);
                    if (le == std::string::npos) le = carry.size();
                    outLine = (int)line;
                    snippet = Trim(StFromUtf8(carry.substr(ls, imin(le - ls, (size_t)200))));
                    found = true;
                    return true;
                }
                ++at;
            }
        }
        return found;
    }
};
// Sink adapters: decoded entry bytes -> grep. Office XML is tag-stripped on
// the fly (entity + tag state carried across chunks); plain entries are
// byte-grepped (UTF-16 BOM entries are decoded chunk-wise instead).
struct GrepSink : InflateSink {
    ByteStreamGrep byteGrep;
    WideStreamGrep wideGrep;
    bool officeXml;
    bool started = false;
    bool utf16 = false, utf16be = false;
    BYTE pendByte = 0; bool havePend = false;
    // XML stripper state
    bool inTag = false;
    std::string entity;
    bool inEntity = false;
    std::string utf8Pend;         // partial UTF-8 sequence outside tags
    std::wstring xmlOut;
    ULONGLONG bytesSeen = 0;
    bool binary = false;
    GrepSink(const std::wstring& needle, const UltraGrepOpts& opts, bool xml)
        : byteGrep(needle, opts), wideGrep(needle, opts), officeXml(xml) {}
    bool Found() const { return officeXml || utf16 ? wideGrep.found : byteGrep.found; }
    int Line() const { return officeXml || utf16 ? wideGrep.outLine : byteGrep.outLine; }
    std::wstring Snippet() const { return officeXml || utf16 ? wideGrep.snippet : byteGrep.snippet; }
    void XmlFlush() {
        if (!xmlOut.empty()) { wideGrep.Feed(xmlOut); xmlOut.clear(); }
    }
    void XmlFeedByte(BYTE c) {
        if (inEntity) {
            if (c == ';') {
                inEntity = false;
                if (entity == "amp") xmlOut.push_back(L'&');
                else if (entity == "lt") xmlOut.push_back(L'<');
                else if (entity == "gt") xmlOut.push_back(L'>');
                else if (entity == "quot") xmlOut.push_back(L'"');
                else if (entity == "apos") xmlOut.push_back(L'\'');
                else if (entity.size() > 1 && entity[0] == '#') {
                    int v = entity[1] == 'x' || entity[1] == 'X'
                                ? (int)strtol(entity.c_str() + 2, nullptr, 16)
                                : atoi(entity.c_str() + 1);
                    if (v > 0 && v < 0x110000) {
                        if (v < 0x10000) xmlOut.push_back((wchar_t)v);
                        else {
                            v -= 0x10000;
                            xmlOut.push_back((wchar_t)(0xD800 + (v >> 10)));
                            xmlOut.push_back((wchar_t)(0xDC00 + (v & 0x3FF)));
                        }
                    }
                } else xmlOut.push_back(L' ');
                entity.clear();
            } else if (entity.size() < 12) entity.push_back((char)c);
            else { inEntity = false; entity.clear(); xmlOut.push_back(L' '); }
            return;
        }
        if (inTag) {
            if (c == '>') inTag = false;
            return;
        }
        if (c == '<') {
            inTag = true;
            if (!xmlOut.empty() && xmlOut.back() != L' ' && xmlOut.back() != L'\n')
                xmlOut.push_back(L' ');
            return;
        }
        if (c == '&') { inEntity = true; entity.clear(); return; }
        // Incremental UTF-8 decode (needle may be non-ASCII).
        utf8Pend.push_back((char)c);
        BYTE lead = (BYTE)utf8Pend[0];
        size_t need = lead < 0x80 ? 1 : (lead >= 0xF0 ? 4 : (lead >= 0xE0 ? 3 : (lead >= 0xC0 ? 2 : 1)));
        if (utf8Pend.size() < need) return;
        if (need == 1) {
            xmlOut.push_back((wchar_t)lead);
        } else {
            uint32_t cp = lead & (need == 2 ? 0x1F : (need == 3 ? 0x0F : 0x07));
            bool valid = true;
            for (size_t i = 1; i < need; ++i) {
                BYTE cc = (BYTE)utf8Pend[i];
                if ((cc & 0xC0) != 0x80) valid = false;
                cp = (cp << 6) | (cc & 0x3F);
            }
            if (valid && cp < 0x110000) {
                if (cp < 0x10000) xmlOut.push_back((wchar_t)cp);
                else {
                    cp -= 0x10000;
                    xmlOut.push_back((wchar_t)(0xD800 + (cp >> 10)));
                    xmlOut.push_back((wchar_t)(0xDC00 + (cp & 0x3FF)));
                }
            } else xmlOut.push_back(L' ');
        }
        utf8Pend.clear();
        if (xmlOut.size() >= 8192) XmlFlush();
    }
    bool Write(const BYTE* buf, size_t len) override {
        if (Found()) return false;
        if (!started) {
            started = true;
            if (!officeXml && len >= 2 &&
                ((buf[0] == 0xFF && buf[1] == 0xFE) || (buf[0] == 0xFE && buf[1] == 0xFF))) {
                utf16 = true;
                utf16be = buf[0] == 0xFE;
                buf += 2; len -= 2;
            } else if (!officeXml) {
                size_t chk = imin(len, (size_t)512);
                for (size_t i = 0; i < chk; ++i)
                    if (buf[i] == 0) { binary = true; return false; }
            }
        }
        bytesSeen += len;
        if (officeXml) {
            for (size_t i = 0; i < len; ++i) {
                XmlFeedByte(buf[i]);
                if (wideGrep.found) return false;
            }
            XmlFlush();
            return !wideGrep.found;
        }
        if (utf16) {
            std::wstring text;
            text.reserve(len / 2 + 1);
            size_t i = 0;
            if (havePend && len > 0) {
                wchar_t wc = utf16be ? (wchar_t)((pendByte << 8) | buf[0])
                                     : (wchar_t)(pendByte | (buf[0] << 8));
                text.push_back(wc);
                havePend = false;
                i = 1;
            }
            for (; i + 1 < len; i += 2) {
                wchar_t wc = utf16be ? (wchar_t)((buf[i] << 8) | buf[i + 1])
                                     : (wchar_t)(buf[i] | (buf[i + 1] << 8));
                text.push_back(wc);
            }
            if (i < len) { pendByte = buf[i]; havePend = true; }
            return wideGrep.Feed(text);
        }
        return byteGrep.Feed(buf, len);
    }
    bool Finish() {
        if (officeXml) { XmlFlush(); return wideGrep.Finish(); }
        if (utf16) return wideGrep.Finish();
        return byteGrep.Finish();
    }
};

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

// Content search one file (4.76.0: fully streaming, no size caps).
// Plain text streams chunk-wise at any size (UTF-8/ASCII byte grep, UTF-16
// decoded chunk-wise). ZIP/Office containers are walked by local headers and
// each text entry is stream-inflated into the grep sink — the container and
// entries are never loaded whole, at any size. Entries whose local header
// lacks sizes (data-descriptor zips) fall back to the central directory,
// still streaming each entry from its offset. PDF streams are extracted one
// at a time (per-stream decompressed ceiling 64 MB) with ToUnicode decoding.
// Zip-bomb guard: total extracted bytes per container are capped at 8 GiB
// and a single entry expanding beyond 200:1 past 100 MB is aborted.
static bool UltraEntryTexty(const std::wstring& ename, bool office) {
    std::wstring eext = ExtOf(ename);
    if (office) return eext == L".xml" || eext == L".rels";
    static const wchar_t* kTexty[] = {
        L".txt", L".md", L".xml", L".json", L".csv", L".log", L".ini",
        L".html", L".htm", L".cpp", L".c", L".h", L".hpp", L".py", L".js",
        L".ts", L".tsx", L".css", L".yml", L".yaml", L".sql", L".sh",
        L".bat", L".cmd", L".ps1", L".rtf", L".xhtml", L".svg", L".toml",
        L".cfg", L".conf", L".properties", L".java", L".cs", L".go",
        L".rs", L".php", L".rb", L".pl", L".lua", L".tex", L".srt",
    };
    for (const wchar_t* t : kTexty) if (eext == t) return true;
    return false;
}
// Stream one entry's data (file positioned at entry data start) into grep.
// Returns 1 = hit, 0 = no hit, -1 = decode error / guard tripped.
static int UltraGrepZipEntryStream(HANDLE f, uint16_t method, ULONGLONG compSize,
                                   ULONGLONG uncompSize, bool officeXml,
                                   const std::wstring& needle, const UltraGrepOpts& opts,
                                   int& outLine, std::wstring& outSnippet,
                                   ULONGLONG& extractedTotal) {
    const ULONGLONG kMaxExtractedTotal = 8ULL * 1024 * 1024 * 1024;
    if (uncompSize > 100ULL * 1024 * 1024 && compSize > 0 &&
        uncompSize / compSize > 200) return -1;   // zip-bomb ratio guard
    GrepSink sink(needle, opts, officeXml);
    ULONGLONG budget = extractedTotal >= kMaxExtractedTotal ? 0 : kMaxExtractedTotal - extractedTotal;
    if (method == 0) {
        // Stored: copy through the sink in chunks.
        ULONGLONG remaining = compSize;
        std::vector<BYTE> buf(1 << 20);
        while (remaining > 0) {
            DWORD want = (DWORD)imin((ULONGLONG)buf.size(), remaining);
            DWORD rd = 0;
            if (!ReadFile(f, buf.data(), want, &rd, nullptr) || rd == 0) return -1;
            remaining -= rd;
            extractedTotal += rd;
            if (extractedTotal > kMaxExtractedTotal) return -1;
            if (!sink.Write(buf.data(), rd)) break;
        }
    } else if (method == 8) {
        FileBoundedSource src(f, compSize);
        ULONGLONG produced = 0;
        int r = InflateStreamRaw(src, sink, budget, &produced);
        extractedTotal += produced;
        if (r < 0 && !sink.Found()) return -1;
    } else {
        return 0;   // bzip2/lzma/etc. entries are not decoded (documented)
    }
    if (sink.Finish()) {
        outLine = sink.Line();
        outSnippet = sink.Snippet();
        return 1;
    }
    return 0;
}
static bool UltraGrepZipFile(const std::wstring& path, bool office,
                             const std::wstring& needle, const UltraGrepOpts& opts,
                             int& outLine, std::wstring& outSnippet,
                             std::wstring& matchWhere) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER fileSize = {};
    GetFileSizeEx(f, &fileSize);
    ULONGLONG extractedTotal = 0;
    bool needCentral = false;
    // Pass 1: local-header walk (streaming, seek-skips non-text entries).
    for (;;) {
        LARGE_INTEGER cur = {};
        cur.QuadPart = 0;
        SetFilePointerEx(f, cur, &cur, FILE_CURRENT);
        BYTE hdr[30];
        DWORD rd = 0;
        if (!ReadFile(f, hdr, 30, &rd, nullptr) || rd < 30) break;
        uint32_t sig = Rd32(hdr);
        if (sig == 0x02014b50u || sig == 0x06054b50u) break;   // central dir / EOCD
        if (sig != 0x04034b50u) { needCentral = true; break; }
        uint16_t flags = Rd16(hdr + 6);
        uint16_t method = Rd16(hdr + 8);
        ULONGLONG compSize = Rd32(hdr + 18);
        ULONGLONG uncompSize = Rd32(hdr + 22);
        uint16_t nameLen = Rd16(hdr + 26);
        uint16_t extraLen = Rd16(hdr + 28);
        if (nameLen > 8192) { needCentral = true; break; }
        std::string name(nameLen, '\0');
        if (nameLen && (!ReadFile(f, &name[0], nameLen, &rd, nullptr) || rd != nameLen)) break;
        // Extra fields may carry ZIP64 sizes.
        std::string extra(extraLen, '\0');
        if (extraLen && (!ReadFile(f, &extra[0], extraLen, &rd, nullptr) || rd != extraLen)) break;
        if (compSize == 0xFFFFFFFFull || uncompSize == 0xFFFFFFFFull) {
            size_t p = 0;
            while (p + 4 <= extra.size()) {
                uint16_t tag = Rd16((const BYTE*)extra.data() + p);
                uint16_t sz = Rd16((const BYTE*)extra.data() + p + 2);
                if (tag == 0x0001) {
                    size_t q = p + 4;
                    auto rd64 = [&](ULONGLONG& v) {
                        if (q + 8 <= extra.size()) {
                            v = 0;
                            for (int k = 0; k < 8; ++k) v |= (ULONGLONG)(BYTE)extra[q + k] << (8 * k);
                            q += 8;
                        }
                    };
                    if (uncompSize == 0xFFFFFFFFull) rd64(uncompSize);
                    if (compSize == 0xFFFFFFFFull) rd64(compSize);
                }
                p += 4 + sz;
            }
        }
        LARGE_INTEGER dataStart = {};
        SetFilePointerEx(f, dataStart, &dataStart, FILE_CURRENT);
        if (flags & 0x08) { needCentral = true; break; }   // sizes in data descriptor
        std::wstring ename = StFromUtf8(name);
        bool isDirEntry = !name.empty() && name.back() == '/';
        if (!isDirEntry && UltraEntryTexty(ename, office)) {
            int r = UltraGrepZipEntryStream(f, method, compSize, uncompSize, office,
                                            needle, opts, outLine, outSnippet,
                                            extractedTotal);
            if (r == 1) { matchWhere = ename; CloseHandle(f); return true; }
        }
        // Seek to the next local header regardless of how much we consumed.
        LARGE_INTEGER next = {};
        next.QuadPart = dataStart.QuadPart + (LONGLONG)compSize;
        if (next.QuadPart > fileSize.QuadPart) break;
        SetFilePointerEx(f, next, nullptr, FILE_BEGIN);
    }
    if (!needCentral) { CloseHandle(f); return false; }
    // Pass 2: central directory (data-descriptor zips). Read only the EOCD
    // tail, then stream CD entries one at a time, seeking to each entry.
    ULONGLONG tailLen = imin((ULONGLONG)fileSize.QuadPart, (ULONGLONG)65557);
    LARGE_INTEGER tailPos = {};
    tailPos.QuadPart = fileSize.QuadPart - (LONGLONG)tailLen;
    SetFilePointerEx(f, tailPos, nullptr, FILE_BEGIN);
    std::string tail((size_t)tailLen, '\0');
    DWORD rd = 0;
    if (!ReadFile(f, &tail[0], (DWORD)tailLen, &rd, nullptr) || rd < 22) {
        CloseHandle(f);
        return false;
    }
    tail.resize(rd);
    const BYTE* td = (const BYTE*)tail.data();
    size_t eocd = SIZE_MAX;
    for (size_t i = tail.size() - 22 + 1; i-- > 0;) {
        if (Rd32(td + i) == 0x06054b50u) { eocd = i; break; }
    }
    if (eocd == SIZE_MAX) { CloseHandle(f); return false; }
    uint32_t count = Rd16(td + eocd + 10);
    ULONGLONG cdOff = Rd32(td + eocd + 16);
    // ZIP64 EOCD locator/record when counts/offsets are saturated.
    if ((count == 0xFFFF || cdOff == 0xFFFFFFFFull) && eocd >= 20 &&
        Rd32(td + eocd - 20) == 0x07064b50u) {
        ULONGLONG z64Off = 0;
        for (int k = 0; k < 8; ++k) z64Off |= (ULONGLONG)td[eocd - 20 + 8 + k] << (8 * k);
        LARGE_INTEGER zp = {}; zp.QuadPart = (LONGLONG)z64Off;
        SetFilePointerEx(f, zp, nullptr, FILE_BEGIN);
        BYTE z64[56];
        if (ReadFile(f, z64, sizeof(z64), &rd, nullptr) && rd >= 56 &&
            Rd32(z64) == 0x06064b50u) {
            ULONGLONG cnt64 = 0;
            for (int k = 0; k < 8; ++k) cnt64 |= (ULONGLONG)z64[32 + k] << (8 * k);
            count = (uint32_t)imin(cnt64, (ULONGLONG)0xFFFFFFFFull);
            cdOff = 0;
            for (int k = 0; k < 8; ++k) cdOff |= (ULONGLONG)z64[48 + k] << (8 * k);
        }
    }
    ULONGLONG cdPos = cdOff;
    for (uint32_t i = 0; i < count; ++i) {
        LARGE_INTEGER cp = {}; cp.QuadPart = (LONGLONG)cdPos;
        SetFilePointerEx(f, cp, nullptr, FILE_BEGIN);
        BYTE hdr[46];
        if (!ReadFile(f, hdr, 46, &rd, nullptr) || rd < 46) break;
        if (Rd32(hdr) != 0x02014b50u) break;
        uint16_t method = Rd16(hdr + 10);
        ULONGLONG compSize = Rd32(hdr + 20);
        ULONGLONG uncompSize = Rd32(hdr + 24);
        uint16_t nameLen = Rd16(hdr + 28);
        uint16_t extraLen = Rd16(hdr + 30);
        uint16_t commentLen = Rd16(hdr + 32);
        ULONGLONG localOff = Rd32(hdr + 42);
        if (nameLen > 8192) break;
        std::string name(nameLen, '\0');
        if (nameLen && (!ReadFile(f, &name[0], nameLen, &rd, nullptr) || rd != nameLen)) break;
        std::string extra(extraLen, '\0');
        if (extraLen && (!ReadFile(f, &extra[0], extraLen, &rd, nullptr) || rd != extraLen)) break;
        if (compSize == 0xFFFFFFFFull || uncompSize == 0xFFFFFFFFull ||
            localOff == 0xFFFFFFFFull) {
            size_t p = 0;
            while (p + 4 <= extra.size()) {
                uint16_t tag = Rd16((const BYTE*)extra.data() + p);
                uint16_t sz = Rd16((const BYTE*)extra.data() + p + 2);
                if (tag == 0x0001) {
                    size_t q = p + 4;
                    auto rd64 = [&](ULONGLONG& v) {
                        if (q + 8 <= extra.size()) {
                            v = 0;
                            for (int k = 0; k < 8; ++k) v |= (ULONGLONG)(BYTE)extra[q + k] << (8 * k);
                            q += 8;
                        }
                    };
                    if (uncompSize == 0xFFFFFFFFull) rd64(uncompSize);
                    if (compSize == 0xFFFFFFFFull) rd64(compSize);
                    if (localOff == 0xFFFFFFFFull) rd64(localOff);
                }
                p += 4 + sz;
            }
        }
        cdPos += 46 + nameLen + extraLen + commentLen;
        std::wstring ename = StFromUtf8(name);
        bool isDirEntry = !name.empty() && name.back() == '/';
        if (isDirEntry || !UltraEntryTexty(ename, office)) continue;
        // Seek to the local header, skip it, stream the entry data.
        LARGE_INTEGER lp = {}; lp.QuadPart = (LONGLONG)localOff;
        SetFilePointerEx(f, lp, nullptr, FILE_BEGIN);
        BYTE lhdr[30];
        if (!ReadFile(f, lhdr, 30, &rd, nullptr) || rd < 30) continue;
        if (Rd32(lhdr) != 0x04034b50u) continue;
        uint16_t lNameLen = Rd16(lhdr + 26);
        uint16_t lExtraLen = Rd16(lhdr + 28);
        LARGE_INTEGER skip = {}; skip.QuadPart = (LONGLONG)lNameLen + lExtraLen;
        SetFilePointerEx(f, skip, nullptr, FILE_CURRENT);
        int r = UltraGrepZipEntryStream(f, method, compSize, uncompSize, office,
                                        needle, opts, outLine, outSnippet,
                                        extractedTotal);
        if (r == 1) { matchWhere = ename; CloseHandle(f); return true; }
    }
    CloseHandle(f);
    return false;
}
// PDF grep, streaming: two passes over the file (CMaps first, then content),
// one stream in memory at a time. The file itself is never loaded whole.
static bool UltraGrepPdfFile(const std::wstring& path, const std::wstring& needle,
                             const UltraGrepOpts& opts, int& outLine,
                             std::wstring& outSnippet) {
    // Pass 0: for files up to 256 MB the in-memory path also resolves
    // font-resource wiring; larger files use the streaming merged-CMap path.
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER li = {};
    GetFileSizeEx(f, &li);
    CloseHandle(f);
    if (li.QuadPart > 0 && li.QuadPart <= 256LL * 1024 * 1024) {
        std::string data;
        if (!ReadWholeFileCapped(path, data, 256 * 1024 * 1024)) return false;
        std::wstring text = PdfExtractText(data);
        return !text.empty() && GrepInText(text, needle, opts, outLine, outSnippet);
    }
    // Streaming passes: scan stream...endstream regions chunk-wise.
    auto scanStreams = [&](bool collectCMaps, const PdfCMap& mergedIn,
                           PdfCMap& mergedOut, WideStreamGrep& grep) -> bool {
        HANDLE fh = CreateFileW(path.c_str(), GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (fh == INVALID_HANDLE_VALUE) return false;
        std::string carry;
        std::vector<char> buf(1 << 20);
        bool inStream = false;
        std::string streamData;
        const size_t kStreamCap = 64 * 1024 * 1024;
        for (;;) {
            DWORD rd = 0;
            if (!ReadFile(fh, buf.data(), (DWORD)buf.size(), &rd, nullptr) || rd == 0) break;
            std::string chunk = carry + std::string(buf.data(), rd);
            size_t pos = 0;
            for (;;) {
                if (!inStream) {
                    size_t s = chunk.find("stream", pos);
                    if (s == std::string::npos) {
                        pos = chunk.size() > 16 ? chunk.size() - 16 : 0;
                        break;
                    }
                    if (s >= 3 && chunk.compare(s - 3, 3, "end") == 0) { pos = s + 6; continue; }
                    size_t start = s + 6;
                    if (start < chunk.size() && chunk[start] == '\r') ++start;
                    if (start < chunk.size() && chunk[start] == '\n') ++start;
                    inStream = true;
                    streamData.clear();
                    pos = start;
                } else {
                    size_t e = chunk.find("endstream", pos);
                    if (e == std::string::npos) {
                        size_t keep = imin(chunk.size() - pos, (size_t)16);
                        if (streamData.size() < kStreamCap)
                            streamData.append(chunk, pos, chunk.size() - pos - keep);
                        pos = chunk.size() - keep;
                        break;
                    }
                    if (streamData.size() < kStreamCap)
                        streamData.append(chunk, pos, imin(e - pos, kStreamCap - streamData.size()));
                    while (!streamData.empty() &&
                           (streamData.back() == '\n' || streamData.back() == '\r'))
                        streamData.pop_back();
                    std::string content;
                    if (!InflateZlib((const BYTE*)streamData.data(), streamData.size(),
                                     content, kStreamCap))
                        content = streamData;
                    streamData.clear();
                    inStream = false;
                    pos = e + 9;
                    bool isCMap = content.find("beginbfchar") != std::string::npos ||
                                  content.find("beginbfrange") != std::string::npos;
                    if (collectCMaps) {
                        if (isCMap) {
                            PdfCMap cm;
                            if (PdfParseCMap(content, cm)) {
                                for (const auto& kv : cm.map) mergedOut.map[kv.first] = kv.second;
                                if (cm.codeBytes > mergedOut.codeBytes)
                                    mergedOut.codeBytes = cm.codeBytes;
                            }
                        }
                    } else if (!isCMap) {
                        std::unordered_map<std::string, PdfCMap> noFonts;
                        std::wstring text = PdfContentText(
                            content, noFonts, mergedIn.map.empty() ? nullptr : &mergedIn);
                        if (!grep.Feed(text + L"\n")) { CloseHandle(fh); return true; }
                    }
                }
            }
            carry = chunk.substr(pos);
            if (carry.size() > (2u << 20)) carry = carry.substr(carry.size() - (1u << 20));
        }
        CloseHandle(fh);
        return false;
    };
    PdfCMap merged;
    WideStreamGrep dummy(needle, opts);
    scanStreams(true, merged, merged, dummy);
    WideStreamGrep grep(needle, opts);
    PdfCMap unused;
    scanStreams(false, merged, unused, grep);
    if (grep.Finish()) {
        outLine = grep.outLine;
        outSnippet = grep.snippet;
        return true;
    }
    return false;
}
// 4.77.0 format engines (feat_v477_formats.h, included after this header):
// PDF object/xref streams + Standard-handler decryption, legacy Office
// (OLE2 .doc/.xls/.ppt), CAB/7z/RAR/TAR/GZIP/XZ archives.
static bool UltraGrepPdf477(const std::wstring& path, const std::wstring& needle,
                            const UltraGrepOpts& opts, int& outLine,
                            std::wstring& outSnippet,
                            const std::string& password = "");
static bool UltraGrepLegacyOffice477(const std::wstring& path,
                                     const std::wstring& needle,
                                     const UltraGrepOpts& opts, int& outLine,
                                     std::wstring& outSnippet,
                                     std::wstring& matchWhere);
static bool UltraGrepArchive477(const std::wstring& path,
                                const std::wstring& needle,
                                const UltraGrepOpts& opts, int& outLine,
                                std::wstring& outSnippet,
                                std::wstring& matchWhere);
static bool SelfTest477Formats(std::wstring& detail);
static bool UltraGrepFileEx(const std::wstring& path, const std::wstring& needle,
                            const UltraGrepOpts& opts, int& outLine,
                            std::wstring& outSnippet, std::wstring& matchWhere) {
    outLine = 0; outSnippet.clear(); matchWhere.clear();
    if (needle.empty()) return true;
    std::wstring ext = ExtOf(path);   // includes dot, lower-case
    if (ext == L".zip" || ext == L".docx" || ext == L".xlsx" || ext == L".pptx" ||
        ext == L".jar" || ext == L".epub" || ext == L".odt" || ext == L".ods" ||
        ext == L".odp" || ext == L".apk") {
        bool office = ext != L".zip" && ext != L".jar" && ext != L".apk";
        return UltraGrepZipFile(path, office, needle, opts, outLine, outSnippet, matchWhere);
    }
    if (ext == L".pdf") {
        // 4.77 engine first (ObjStm/xref streams, decryption); the 4.76
        // streaming path remains the fallback for very large PDFs.
        if (UltraGrepPdf477(path, needle, opts, outLine, outSnippet))
            return true;
        return UltraGrepPdfFile(path, needle, opts, outLine, outSnippet);
    }
    if (ext == L".doc" || ext == L".xls" || ext == L".ppt")
        return UltraGrepLegacyOffice477(path, needle, opts, outLine,
                                        outSnippet, matchWhere);
    if (ext == L".cab" || ext == L".7z" || ext == L".rar" ||
        ext == L".tar" || ext == L".gz" || ext == L".tgz" ||
        ext == L".xz" || ext == L".txz" || ext == L".bz2" || ext == L".tbz2")
        return UltraGrepArchive477(path, needle, opts, outLine, outSnippet,
                                   matchWhere);
    // Plain file: chunked streaming scan at any size. The GrepSink handles
    // UTF-8/ASCII byte grep and UTF-16 (BOM) chunk decoding.
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER li = {};
    if (!GetFileSizeEx(f, &li) || li.QuadPart <= 0) { CloseHandle(f); return false; }
    GrepSink sink(needle, opts, false);
    std::vector<BYTE> buf(1 << 20);
    for (;;) {
        DWORD rd = 0;
        if (!ReadFile(f, buf.data(), (DWORD)buf.size(), &rd, nullptr) || rd == 0) break;
        if (!sink.Write(buf.data(), rd)) break;
    }
    CloseHandle(f);
    if (sink.binary) return false;
    if (sink.Finish()) {
        outLine = sink.Line();
        outSnippet = sink.Snippet();
        return true;
    }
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
