#pragma once
// ============================================================================
// 4.78.0 network/index/cloud pure logic (feat_v478_net.h)
// Included from the top of feat_v477_net.h, so feat_v477_integrate.h (which
// is included after the airbridge headers) sees it too. Std-only: no Win32,
// no main.cpp helpers, so this header also compiles on the host for tests.
// Everything here is deterministic string/JSON logic: stemming-lite, bounded
// edit distance, query-term syntax, a small JSON parser (Graph / OAuth
// device-code / token responses), DASL body building, remote-index list
// (de)serialization, multi-host merge dedupe, stale-cache framing, token
// formatting/validation, admin-page HTML, watcher-event coalescing and
// content-index extension classification. Transport, registry, DPAPI and
// threads live in feat_v477_net.h / feat_v477_integrate.h.
// ============================================================================
#include <string>
#include <vector>
#include <cstdint>
#include <algorithm>

// ------------------------------------------------------------------ UTF-8
static std::wstring Net478FromUtf8(const std::string& s) {
    std::wstring out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = (unsigned char)s[i];
        uint32_t cp = 0;
        size_t n = 0;
        if (c < 0x80) { cp = c; n = 1; }
        else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; n = 2; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; n = 3; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; n = 4; }
        else { ++i; continue; }                    // stray byte: skip
        if (i + n > s.size()) break;
        bool ok = true;
        for (size_t k = 1; k < n; ++k) {
            unsigned char cc = (unsigned char)s[i + k];
            if ((cc & 0xC0) != 0x80) { ok = false; break; }
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (!ok || cp > 0x10FFFF) { ++i; continue; }
        i += n;
        if (sizeof(wchar_t) == 2 && cp >= 0x10000) {
            cp -= 0x10000;
            out.push_back((wchar_t)(0xD800 + (cp >> 10)));
            out.push_back((wchar_t)(0xDC00 + (cp & 0x3FF)));
        } else out.push_back((wchar_t)cp);
    }
    return out;
}
static std::string Net478ToUtf8(const std::wstring& w) {
    std::string out;
    for (size_t i = 0; i < w.size(); ++i) {
        uint32_t cp = (uint32_t)w[i];
        if (sizeof(wchar_t) == 2 && cp >= 0xD800 && cp <= 0xDBFF &&
            i + 1 < w.size() && (uint32_t)w[i + 1] >= 0xDC00 &&
            (uint32_t)w[i + 1] <= 0xDFFF) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + ((uint32_t)w[i + 1] - 0xDC00);
            ++i;
        }
        if (cp < 0x80) out += (char)cp;
        else if (cp < 0x800) {
            out += (char)(0xC0 | (cp >> 6));
            out += (char)(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += (char)(0xE0 | (cp >> 12));
            out += (char)(0x80 | ((cp >> 6) & 0x3F));
            out += (char)(0x80 | (cp & 0x3F));
        } else {
            out += (char)(0xF0 | (cp >> 18));
            out += (char)(0x80 | ((cp >> 12) & 0x3F));
            out += (char)(0x80 | ((cp >> 6) & 0x3F));
            out += (char)(0x80 | (cp & 0x3F));
        }
    }
    return out;
}
static std::wstring Net478LowerW(std::wstring s) {
    for (auto& c : s)
        if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
    return s;
}
static std::wstring Net478TrimW(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n')) ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' ||
                     s[b - 1] == L'\n')) --b;
    return s.substr(a, b - a);
}

// ------------------------------------------------- stemming-lite + fuzzy
// Suffix-stripping stemmer (English-ish, deliberately conservative): the
// same stem is computed for query terms and index vocabulary terms at query
// time, so "running"/"runs"/"run" meet without changing the on-disk index.
// Only ASCII suffixes are stripped; non-ASCII terms pass through unchanged.
static std::wstring Ci478Stem(const std::wstring& termIn) {
    std::wstring t = Net478LowerW(termIn);
    auto ends = [&](const wchar_t* suf) {
        size_t n = 0;
        while (suf[n]) ++n;
        return t.size() > n && t.compare(t.size() - n, n, suf) == 0;
    };
    auto strip = [&](size_t n) { t.resize(t.size() - n); };
    if (t.size() <= 3) return t;
    // Possessive / plural-ish endings first.
    if (ends(L"sses")) strip(2);                    // caresses -> caress
    else if (ends(L"ies") && t.size() > 4) { strip(3); t += L"i"; }  // ponies -> poni
    else if (ends(L"ss")) { /* keep */ }
    else if (ends(L"s") && !ends(L"us") && !ends(L"is")) strip(1);
    // Verb endings with doubled-consonant undo (running -> run, stopped -> stop).
    auto undouble = [&]() {
        if (t.size() >= 2 && t.back() == t[t.size() - 2]) {
            wchar_t c = t.back();
            if (c != L'a' && c != L'e' && c != L'i' && c != L'o' && c != L'u' &&
                c != L'l' && c != L's' && c != L'z')
                t.pop_back();
        }
    };
    bool hasVowel = false;
    for (wchar_t c : t)
        if (c == L'a' || c == L'e' || c == L'i' || c == L'o' || c == L'u') hasVowel = true;
    if (hasVowel) {
        if (ends(L"ing") && t.size() > 5) { strip(3); undouble(); }
        else if (ends(L"ed") && t.size() > 4) { strip(2); undouble(); }
        else if (ends(L"ly") && t.size() > 4) strip(2);
        else if (ends(L"ment") && t.size() > 7) strip(4);
        else if (ends(L"ness") && t.size() > 6) strip(4);
        else if (ends(L"ity") && t.size() > 5) strip(3);
        else if (ends(L"ies")) { /* handled above */ }
    }
    // Terminal e after a consonant cluster (relate/related/relating -> relat).
    if (t.size() > 4 && t.back() == L'e') {
        wchar_t prev = t[t.size() - 2];
        if (prev != L'a' && prev != L'e' && prev != L'i' && prev != L'o' && prev != L'u')
            t.pop_back();
    }
    if (t.size() > 3 && t.back() == L'y') {          // happy -> happi (matches happi-ness path loosely)
        wchar_t prev = t[t.size() - 2];
        if (prev != L'a' && prev != L'e' && prev != L'i' && prev != L'o' && prev != L'u')
            t.back() = L'i';
    }
    return t;
}
// Bounded Damerau-Levenshtein (optimal string alignment: adjacent
// transposition costs 1, so ~recieve matches receiver within distance 2):
// returns the distance if <= maxDist, else maxDist+1. Early exit when a
// whole DP row exceeds the bound; used for ~term fuzzy vocab expansion.
static int Ci478EditDistanceLE(const std::wstring& a, const std::wstring& b, int maxDist) {
    if (maxDist < 0) return 1;
    size_t la = a.size(), lb = b.size();
    if (la > lb) return Ci478EditDistanceLE(b, a, maxDist);
    if (lb - la > (size_t)maxDist) return maxDist + 1;
    if (la == 0) return (int)lb;
    std::vector<int> prev2(la + 1, maxDist + 1), prev(la + 1), cur(la + 1);
    for (size_t i = 0; i <= la; ++i) prev[i] = (int)i;
    for (size_t j = 1; j <= lb; ++j) {
        cur[0] = (int)j;
        int rowMin = cur[0];
        for (size_t i = 1; i <= la; ++i) {
            int cost = a[i - 1] == b[j - 1] ? 0 : 1;
            cur[i] = std::min(std::min(prev[i] + 1, cur[i - 1] + 1), prev[i - 1] + cost);
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1])
                cur[i] = std::min(cur[i], prev2[i - 2] + 1);   // transposition
            if (cur[i] < rowMin) rowMin = cur[i];
        }
        if (rowMin > maxDist && j > 1) {
            // A transposition in the next row can still recover by 1.
            int prevMin = *std::min_element(prev.begin(), prev.end());
            if (prevMin > maxDist) return maxDist + 1;
        }
        prev2.swap(prev);
        prev.swap(cur);
    }
    return prev[la] <= maxDist ? prev[la] : maxDist + 1;
}
// One query token: bare (exact+stem), prefix (term*), fuzzy (~term,
// ~1term / ~2term for an explicit bound). Text is lower-cased, syntax removed.
struct Ci478QueryTerm {
    enum Kind { Exact, Prefix, Fuzzy } kind = Exact;
    std::wstring text;
    int fuzzyDist = 0;          // Fuzzy only
};
static Ci478QueryTerm Ci478ParseQueryTerm(const std::wstring& tokenIn) {
    Ci478QueryTerm qt;
    std::wstring t = Net478TrimW(tokenIn);
    if (t.size() >= 2 && t[0] == L'~') {
        qt.kind = Ci478QueryTerm::Fuzzy;
        size_t at = 1;
        if (t.size() >= 3 && (t[1] == L'1' || t[1] == L'2')) {
            qt.fuzzyDist = t[1] - L'0';
            at = 2;
        }
        qt.text = Net478LowerW(t.substr(at));
        if (!qt.fuzzyDist)
            qt.fuzzyDist = qt.text.size() <= 4 ? 1 : 2;
        return qt;
    }
    if (t.size() >= 2 && t.back() == L'*') {
        qt.kind = Ci478QueryTerm::Prefix;
        qt.text = Net478LowerW(t.substr(0, t.size() - 1));
        return qt;
    }
    qt.text = Net478LowerW(t);
    return qt;
}

// ------------------------------------------------------- extension classes
enum Ci478ExtClass { Ci478ExtNone = 0, Ci478ExtText, Ci478ExtDoc, Ci478ExtArchive };
struct Ci478ExtOpts {
    bool docs = true;           // pdf / Office Open XML / legacy Office
    bool archives = false;      // zip-family + tar/gz/xz (opt-in)
    std::wstring extraExts;     // comma/space separated, with or without dot
};
// Classify a lower-case extension (".pdf") for content indexing. Text/code
// always; documents default ON; archives opt-in. cab/7z/rar are classified
// Archive but the extractor cannot enumerate their entries (needle-only API
// in feat_v477_formats.h) -- the caller treats empty extraction as skip.
static Ci478ExtClass Ci478ClassifyExt(const std::wstring& extIn,
                                      const Ci478ExtOpts& opts) {
    std::wstring ext = Net478LowerW(extIn);
    if (!ext.empty() && ext[0] != L'.') ext = L"." + ext;
    if (!opts.extraExts.empty()) {
        std::wstring list = Net478LowerW(opts.extraExts);
        size_t at = 0;
        while (at <= list.size()) {
            size_t sep = list.find_first_of(L",; \t", at);
            std::wstring one = Net478TrimW(list.substr(
                at, sep == std::wstring::npos ? std::wstring::npos : sep - at));
            if (!one.empty() && one[0] != L'.') one = L"." + one;
            if (one == ext) return Ci478ExtText;
            if (sep == std::wstring::npos) break;
            at = sep + 1;
        }
    }
    static const wchar_t* kText[] = {
        L".txt", L".md", L".log", L".csv", L".tsv", L".json", L".xml", L".html",
        L".htm", L".css", L".js", L".ts", L".tsx", L".jsx", L".c", L".h", L".cpp",
        L".hpp", L".cs", L".py", L".rs", L".go", L".java", L".sh", L".bat",
        L".cmd", L".ps1", L".ini", L".cfg", L".yaml", L".yml", L".toml", L".sql",
        L".rtf", L".srt", L".vtt", L".tex" };
    for (auto e : kText) if (ext == e) return Ci478ExtText;
    if (opts.docs) {
        static const wchar_t* kDoc[] = {
            L".pdf", L".docx", L".xlsx", L".pptx", L".docm", L".xlsm", L".pptm",
            L".odt", L".ods", L".odp", L".epub", L".doc", L".xls", L".ppt" };
        for (auto e : kDoc) if (ext == e) return Ci478ExtDoc;
    }
    if (opts.archives) {
        static const wchar_t* kArc[] = {
            L".zip", L".jar", L".tar", L".gz", L".tgz", L".xz", L".txz",
            L".cab", L".7z", L".rar" };
        for (auto e : kArc) if (ext == e) return Ci478ExtArchive;
    }
    return Ci478ExtNone;
}

// ------------------------------------------------------------------- JSON
// Small JSON value parser (objects/arrays/strings/numbers/bools/null,
// \u escapes incl. surrogate pairs, depth-capped) for Graph + OAuth bodies.
struct Json478 {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool boolean = false;
    double num = 0;
    std::wstring str;
    std::vector<Json478> arr;
    std::vector<std::pair<std::string, Json478>> obj;
    const Json478* Get(const char* key) const {
        if (type != Obj) return nullptr;
        for (const auto& kv : obj) if (kv.first == key) return &kv.second;
        return nullptr;
    }
    std::wstring GetStr(const char* key) const {
        const Json478* v = Get(key);
        return v && v->type == Str ? v->str : std::wstring();
    }
    double GetNum(const char* key, double def = 0) const {
        const Json478* v = Get(key);
        return v && v->type == Num ? v->num : def;
    }
};
struct Json478Parser {
    const std::string& s;
    size_t pos = 0;
    explicit Json478Parser(const std::string& in) : s(in) {}
    void Ws() {
        while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' ||
                                  s[pos] == '\r' || s[pos] == '\n'))
            ++pos;
    }
    bool Hex4(unsigned& v) {
        if (pos + 4 > s.size()) return false;
        v = 0;
        for (int i = 0; i < 4; ++i) {
            char h = s[pos++];
            v <<= 4;
            if (h >= '0' && h <= '9') v += (unsigned)(h - '0');
            else if (h >= 'a' && h <= 'f') v += (unsigned)(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') v += (unsigned)(h - 'A' + 10);
            else return false;
        }
        return true;
    }
    bool ParseStringRaw(std::string& outUtf8) {
        if (pos >= s.size() || s[pos] != '"') return false;
        ++pos;
        outUtf8.clear();
        while (pos < s.size()) {
            char c = s[pos++];
            if (c == '"') return true;
            if (c != '\\') { outUtf8 += c; continue; }
            if (pos >= s.size()) return false;
            char e = s[pos++];
            switch (e) {
            case '"': outUtf8 += '"'; break;
            case '\\': outUtf8 += '\\'; break;
            case '/': outUtf8 += '/'; break;
            case 'n': outUtf8 += '\n'; break;
            case 'r': outUtf8 += '\r'; break;
            case 't': outUtf8 += '\t'; break;
            case 'b': outUtf8 += '\b'; break;
            case 'f': outUtf8 += '\f'; break;
            case 'u': {
                unsigned cp = 0;
                if (!Hex4(cp)) return false;
                if (cp >= 0xD800 && cp <= 0xDBFF && pos + 6 <= s.size() &&
                    s[pos] == '\\' && s[pos + 1] == 'u') {
                    size_t save = pos;
                    pos += 2;
                    unsigned lo = 0;
                    if (Hex4(lo) && lo >= 0xDC00 && lo <= 0xDFFF)
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    else pos = save;
                }
                std::wstring w;
                if (cp < 0x10000) w.push_back((wchar_t)cp);
                else if (sizeof(wchar_t) == 2) {
                    cp -= 0x10000;
                    w.push_back((wchar_t)(0xD800 + (cp >> 10)));
                    w.push_back((wchar_t)(0xDC00 + (cp & 0x3FF)));
                } else w.push_back((wchar_t)cp);
                outUtf8 += Net478ToUtf8(w);
                break;
            }
            default: return false;
            }
        }
        return false;
    }
    bool ParseValue(Json478& out, int depth) {
        if (depth > 48) return false;
        Ws();
        if (pos >= s.size()) return false;
        char c = s[pos];
        if (c == '{') {
            out.type = Json478::Obj;
            ++pos;
            Ws();
            if (pos < s.size() && s[pos] == '}') { ++pos; return true; }
            for (;;) {
                Ws();
                std::string key;
                if (!ParseStringRaw(key)) return false;
                Ws();
                if (pos >= s.size() || s[pos] != ':') return false;
                ++pos;
                Json478 val;
                if (!ParseValue(val, depth + 1)) return false;
                out.obj.push_back({ key, std::move(val) });
                Ws();
                if (pos < s.size() && s[pos] == ',') { ++pos; continue; }
                if (pos < s.size() && s[pos] == '}') { ++pos; return true; }
                return false;
            }
        }
        if (c == '[') {
            out.type = Json478::Arr;
            ++pos;
            Ws();
            if (pos < s.size() && s[pos] == ']') { ++pos; return true; }
            for (;;) {
                Json478 val;
                if (!ParseValue(val, depth + 1)) return false;
                out.arr.push_back(std::move(val));
                Ws();
                if (pos < s.size() && s[pos] == ',') { ++pos; continue; }
                if (pos < s.size() && s[pos] == ']') { ++pos; return true; }
                return false;
            }
        }
        if (c == '"') {
            std::string u;
            if (!ParseStringRaw(u)) return false;
            out.type = Json478::Str;
            out.str = Net478FromUtf8(u);
            return true;
        }
        if (s.compare(pos, 4, "true") == 0) {
            pos += 4; out.type = Json478::Bool; out.boolean = true; return true;
        }
        if (s.compare(pos, 5, "false") == 0) {
            pos += 5; out.type = Json478::Bool; out.boolean = false; return true;
        }
        if (s.compare(pos, 4, "null") == 0) {
            pos += 4; out.type = Json478::Null; return true;
        }
        // Number: scan the JSON number grammar, then strtod the slice.
        size_t start = pos;
        if (pos < s.size() && s[pos] == '-') ++pos;
        while (pos < s.size() && ((s[pos] >= '0' && s[pos] <= '9') ||
                                  s[pos] == '.' || s[pos] == 'e' || s[pos] == 'E' ||
                                  s[pos] == '+' || s[pos] == '-'))
            ++pos;
        if (pos == start) return false;
        out.type = Json478::Num;
        out.num = strtod(s.substr(start, pos - start).c_str(), nullptr);
        return true;
    }
};
static bool Json478Parse(const std::string& json, Json478& out) {
    Json478Parser p(json);
    return p.ParseValue(out, 0);
}
static std::string Json478Escape(const std::wstring& w) {
    std::string utf8 = Net478ToUtf8(w);
    std::string out;
    out.reserve(utf8.size() + 8);
    for (unsigned char c : utf8) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char b[8];
                snprintf(b, sizeof(b), "\\u%04x", c);
                out += b;
            } else out += (char)c;
        }
    }
    return out;
}

// ------------------------------------------------------- WebDAV DASL SEARCH
static std::string Dav478XmlEscape(const std::wstring& w) {
    std::string utf8 = Net478ToUtf8(w);
    std::string out;
    for (char c : utf8) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&apos;"; break;
        default: out += c;
        }
    }
    return out;
}
// DASL basicsearch body (RFC 5323): deep scope under `hrefPath`, displayname
// LIKE %term%. `hrefPath` is the decoded absolute server path.
static std::string Dav478BuildDaslBody(const std::wstring& hrefPath,
                                       const std::wstring& nameTerm) {
    std::string href = Dav478XmlEscape(hrefPath.empty() ? L"/" : hrefPath);
    std::string term = Dav478XmlEscape(nameTerm);
    return "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
           "<D:searchrequest xmlns:D=\"DAV:\"><D:basicsearch>"
           "<D:select><D:prop><D:displayname/><D:getcontentlength/>"
           "<D:getlastmodified/><D:resourcetype/></D:prop></D:select>"
           "<D:from><D:scope><D:href>" + href + "</D:href>"
           "<D:depth>infinity</D:depth></D:scope></D:from>"
           "<D:where><D:like><D:prop><D:displayname/></D:prop>"
           "<D:literal>%" + term + "%</D:literal></D:like></D:where>"
           "</D:basicsearch></D:searchrequest>";
}

// ------------------------------------------------- OAuth2 device code / Graph
static std::string Net478FormEncode(const std::wstring& w) {
    std::string utf8 = Net478ToUtf8(w);
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : utf8) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
            out += (char)c;
        else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}
static std::string OAuth478DeviceCodeBody(const std::wstring& clientId,
                                          const std::wstring& scope) {
    return "client_id=" + Net478FormEncode(clientId) +
           "&scope=" + Net478FormEncode(scope);
}
static std::string OAuth478TokenPollBody(const std::wstring& clientId,
                                         const std::wstring& deviceCode) {
    return "grant_type=" +
           Net478FormEncode(L"urn:ietf:params:oauth:grant-type:device_code") +
           "&client_id=" + Net478FormEncode(clientId) +
           "&device_code=" + Net478FormEncode(deviceCode);
}
static std::string OAuth478RefreshBody(const std::wstring& clientId,
                                       const std::wstring& refreshToken,
                                       const std::wstring& scope) {
    return "grant_type=refresh_token&client_id=" + Net478FormEncode(clientId) +
           "&refresh_token=" + Net478FormEncode(refreshToken) +
           "&scope=" + Net478FormEncode(scope);
}
struct OAuth478DeviceCode {
    std::wstring deviceCode, userCode, verificationUri, message;
    int expiresInSec = 0;
    int intervalSec = 5;
};
static bool OAuth478ParseDeviceCode(const std::string& json,
                                    OAuth478DeviceCode& out,
                                    std::wstring& error) {
    Json478 root;
    if (!Json478Parse(json, root)) { error = L"device-code response was not JSON"; return false; }
    error = root.GetStr("error_description");
    if (error.empty()) error = root.GetStr("error");
    out.deviceCode = root.GetStr("device_code");
    out.userCode = root.GetStr("user_code");
    out.verificationUri = root.GetStr("verification_uri");
    if (out.verificationUri.empty())
        out.verificationUri = root.GetStr("verification_url");
    out.message = root.GetStr("message");
    out.expiresInSec = (int)root.GetNum("expires_in", 900);
    out.intervalSec = (int)root.GetNum("interval", 5);
    if (out.intervalSec < 1) out.intervalSec = 5;
    return !out.deviceCode.empty() && !out.userCode.empty();
}
struct OAuth478Tokens {
    std::wstring accessToken, refreshToken, scope, tokenType;
    int expiresInSec = 0;
    bool pending = false;       // authorization_pending: keep polling
    bool slowDown = false;      // slow_down: increase interval
};
static bool OAuth478ParseTokenResponse(const std::string& json,
                                       OAuth478Tokens& out,
                                       std::wstring& error) {
    Json478 root;
    if (!Json478Parse(json, root)) { error = L"token response was not JSON"; return false; }
    std::wstring err = root.GetStr("error");
    out.pending = err == L"authorization_pending";
    out.slowDown = err == L"slow_down";
    error = root.GetStr("error_description");
    if (error.empty()) error = err;
    out.accessToken = root.GetStr("access_token");
    out.refreshToken = root.GetStr("refresh_token");
    out.scope = root.GetStr("scope");
    out.tokenType = root.GetStr("token_type");
    out.expiresInSec = (int)root.GetNum("expires_in", 3600);
    return !out.accessToken.empty();
}
// Microsoft Graph search request: POST /v1.0/search/query, driveItem entity.
// `queryString` is KQL-ish; a content: term is folded in by the caller.
static std::string Graph478BuildSearchBody(const std::wstring& queryString,
                                           int from, int size) {
    if (from < 0) from = 0;
    if (size <= 0 || size > 500) size = 100;
    return "{\"requests\":[{\"entityTypes\":[\"driveItem\"],"
           "\"query\":{\"queryString\":\"" + Json478Escape(queryString) + "\"},"
           "\"from\":" + std::to_string(from) +
           ",\"size\":" + std::to_string(size) +
           ",\"fields\":[\"name\",\"webUrl\",\"size\",\"lastModifiedDateTime\","
           "\"file\",\"folder\",\"parentReference\"]}]}";
}
struct Graph478Hit {
    std::wstring name, webUrl, downloadUrl, parentPath, itemId, driveId;
    unsigned long long size = 0;
    std::wstring lastModified;      // ISO-8601 as returned
    bool isDir = false;
    std::wstring summary;           // hit summary snippet when present
};
// Parse a Graph /search/query response. Tolerant of extra/missing fields;
// returns false only when the body is not the expected shape at all.
static bool Graph478ParseSearchResponse(const std::string& json,
                                        std::vector<Graph478Hit>& out,
                                        std::wstring& error) {
    out.clear();
    Json478 root;
    if (!Json478Parse(json, root)) { error = L"Graph response was not JSON"; return false; }
    const Json478* err = root.Get("error");
    if (err) {
        error = err->GetStr("message");
        if (error.empty()) error = err->GetStr("code");
        return false;
    }
    const Json478* value = root.Get("value");
    if (!value || value->type != Json478::Arr) {
        error = L"Graph response had no value[]";
        return false;
    }
    for (const Json478& resp : value->arr) {
        const Json478* containers = resp.Get("hitsContainers");
        if (!containers || containers->type != Json478::Arr) continue;
        for (const Json478& cont : containers->arr) {
            const Json478* hits = cont.Get("hits");
            if (!hits || hits->type != Json478::Arr) continue;
            for (const Json478& hit : hits->arr) {
                const Json478* res = hit.Get("resource");
                if (!res) continue;
                Graph478Hit h;
                h.name = res->GetStr("name");
                h.webUrl = res->GetStr("webUrl");
                h.downloadUrl = res->GetStr("@microsoft.graph.downloadUrl");
                h.itemId = res->GetStr("id");
                h.lastModified = res->GetStr("lastModifiedDateTime");
                double sz = res->GetNum("size", 0);
                h.size = sz > 0 ? (unsigned long long)sz : 0;
                h.isDir = res->Get("folder") != nullptr;
                h.summary = hit.GetStr("summary");
                const Json478* parent = res->Get("parentReference");
                if (parent) {
                    h.parentPath = parent->GetStr("path");
                    h.driveId = parent->GetStr("driveId");
                }
                if (!h.name.empty() || !h.webUrl.empty()) out.push_back(h);
            }
        }
    }
    return true;
}

// ------------------------------------------- central-index remotes + cache
struct Idx478Remote {
    std::wstring host;
    int port = 8975;
    std::wstring token;
    bool tls = false;
    bool enabled = true;
    std::wstring pin;           // optional SHA-1 fingerprint pin (hex, any sep)
};
// One remote per line: host|port|tls(0/1)|enabled(0/1)|pin|token
// (token last so it may contain '|'... it may not contain newlines).
static std::wstring Idx478RemotesSerialize(const std::vector<Idx478Remote>& remotes) {
    std::wstring out;
    for (const auto& r : remotes) {
        if (!out.empty()) out += L"\n";
        out += r.host + L"|" + std::to_wstring(r.port) + L"|" +
               (r.tls ? L"1" : L"0") + L"|" + (r.enabled ? L"1" : L"0") + L"|" +
               r.pin + L"|" + r.token;
    }
    return out;
}
static std::vector<Idx478Remote> Idx478RemotesParse(const std::wstring& text) {
    std::vector<Idx478Remote> out;
    size_t at = 0;
    while (at <= text.size()) {
        size_t nl = text.find(L'\n', at);
        std::wstring line = Net478TrimW(text.substr(
            at, nl == std::wstring::npos ? std::wstring::npos : nl - at));
        at = nl == std::wstring::npos ? text.size() + 1 : nl + 1;
        if (line.empty()) continue;
        std::vector<std::wstring> parts;
        size_t p = 0;
        for (int i = 0; i < 5; ++i) {
            size_t bar = line.find(L'|', p);
            if (bar == std::wstring::npos) break;
            parts.push_back(line.substr(p, bar - p));
            p = bar + 1;
        }
        if (parts.size() < 5) continue;             // malformed line: skip
        Idx478Remote r;
        r.host = Net478TrimW(parts[0]);
        r.port = 0;
        for (wchar_t c : parts[1])
            if (c >= L'0' && c <= L'9') r.port = r.port * 10 + (c - L'0');
        if (r.port <= 0) r.port = 8975;
        r.tls = Net478TrimW(parts[2]) == L"1";
        r.enabled = Net478TrimW(parts[3]) != L"0";
        r.pin = Net478TrimW(parts[4]);
        r.token = line.substr(p);
        if (!r.host.empty()) out.push_back(r);
    }
    return out;
}
// Merge rows from several hosts into `into`, dropping duplicates by key
// (caller supplies the key, e.g. lower fullPath + matchWhere). Existing
// rows in `into` win; first host wins among remotes. Returns rows added.
template <typename Row, typename KeyFn>
static size_t Idx478MergeDedupe(std::vector<Row>& into,
                                const std::vector<Row>& extra, KeyFn keyOf) {
    size_t added = 0;
    for (const Row& r : extra) {
        std::wstring key = keyOf(r);
        bool dup = false;
        for (const Row& m : into)
            if (keyOf(m) == key) { dup = true; break; }
        if (!dup) { into.push_back(r); ++added; }
    }
    return added;
}
// Stale-cache framing: first line "SDIDX478CACHE1 <unixSeconds> <host>",
// then the raw result JSON. Served (marked stale) when a host is unreachable.
static std::string Idx478CacheFrame(long long unixSec, const std::wstring& host,
                                   const std::string& json) {
    return "SDIDX478CACHE1 " + std::to_string(unixSec) + " " +
           Net478ToUtf8(host) + "\n" + json;
}
static bool Idx478CacheUnframe(const std::string& framed, long long& unixSec,
                               std::wstring& host, std::string& json) {
    size_t nl = framed.find('\n');
    if (nl == std::string::npos) return false;
    std::string head = framed.substr(0, nl);
    const char* magic = "SDIDX478CACHE1 ";
    size_t magicLen = 15;
    if (head.compare(0, magicLen, magic) != 0) return false;
    size_t sp = head.find(' ', magicLen);
    if (sp == std::string::npos) return false;
    unixSec = strtoll(head.c_str() + magicLen, nullptr, 10);
    host = Net478FromUtf8(head.substr(sp + 1));
    json = framed.substr(nl + 1);
    return unixSec > 0 && !json.empty();
}
// Human stale label, e.g. "stale cache from 2026-12-20 13:43 UTC (2h old)".
// `stamp` is preformatted by the caller (locale/timezone live there).
static std::wstring Idx478StaleLabel(const std::wstring& host,
                                     const std::wstring& stamp,
                                     long long ageSec) {
    std::wstring age;
    if (ageSec < 90) age = L"just now";
    else if (ageSec < 5400) age = std::to_wstring((ageSec + 30) / 60) + L"m old";
    else if (ageSec < 172800) age = std::to_wstring((ageSec + 1800) / 3600) + L"h old";
    else age = std::to_wstring(ageSec / 86400) + L"d old";
    return L"[" + host + L"] stale cache from " + stamp + L" (" + age + L")";
}
// Token formatting/validation for rotation: hex of caller-supplied entropy.
static std::wstring Idx478TokenFromBytes(const unsigned char* bytes, size_t n) {
    static const wchar_t* hex = L"0123456789abcdef";
    std::wstring out;
    out.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) {
        out += hex[bytes[i] >> 4];
        out += hex[bytes[i] & 15];
    }
    return out;
}
static bool Idx478TokenLooksValid(const std::wstring& token) {
    if (token.size() < 12 || token.size() > 256) return false;
    for (wchar_t c : token)
        if (c <= L' ' || c == L'|' || c == L'&' || c == L'?' || c == L'#')
            return false;
    return true;
}
// Fingerprint compare ignoring separators/case (pin vs cert SHA-1).
static bool Idx478FingerprintEq(const std::wstring& a, const std::wstring& b) {
    auto norm = [](const std::wstring& s) {
        std::wstring out;
        for (wchar_t c : s) {
            if (c >= L'0' && c <= L'9') out += c;
            else if (c >= L'a' && c <= L'f') out += c;
            else if (c >= L'A' && c <= L'F') out += (wchar_t)(c - L'A' + L'a');
        }
        return out;
    };
    std::wstring na = norm(a), nb = norm(b);
    return !na.empty() && na == nb;
}

// ------------------------------------------------------------ admin page
static std::string Idx478HtmlEscape(const std::wstring& w) {
    return Dav478XmlEscape(w);
}
struct Idx478ClientSeen {
    std::wstring ip;
    long long lastUnix = 0;
    long long queries = 0;
    std::wstring lastKind;      // "name" / "content" / "admin"
};
// GET /admin page (token already checked by the server). Rotate is a POST
// form to /admin/rotate carrying the token; the new token is shown once by
// the rotate response, never on this page.
static std::string Idx478AdminHtml(const std::wstring& hostLabel, int port,
                                   bool tls, bool contentEnabled,
                                   const std::wstring& fingerprint,
                                   const std::vector<Idx478ClientSeen>& clients,
                                   const std::wstring& token) {
    std::string h = "<!doctype html><html><head><meta charset=\"utf-8\">"
                    "<title>StarDesktop central index</title></head><body>"
                    "<h1>StarDesktop central index</h1><p>Host " +
                    Idx478HtmlEscape(hostLabel) + " port " + std::to_string(port) +
                    (tls ? " (TLS)" : " (plain HTTP, LAN only)") +
                    "<br>Shared full-text content search: " +
                    (contentEnabled ? "ON" : "OFF") + "</p>";
    if (!fingerprint.empty())
        h += "<p>TLS certificate SHA-1 fingerprint: " +
             Idx478HtmlEscape(fingerprint) + "</p>";
    h += "<h2>Clients seen</h2>";
    if (clients.empty()) h += "<p>None yet.</p>";
    else {
        h += "<table border=\"1\" cellspacing=\"0\" cellpadding=\"4\">"
             "<tr><th>IP</th><th>Queries</th><th>Last kind</th></tr>";
        for (const auto& c : clients)
            h += "<tr><td>" + Idx478HtmlEscape(c.ip) + "</td><td>" +
                 std::to_string(c.queries) + "</td><td>" +
                 Idx478HtmlEscape(c.lastKind) + "</td></tr>";
        h += "</table>";
    }
    h += "<h2>Rotate token</h2><p>Generates a new server token; every remote "
         "must be updated with it. The old token stops working immediately.</p>"
         "<form method=\"POST\" action=\"/admin/rotate\">"
         "<input type=\"hidden\" name=\"token\" value=\"" +
         Idx478HtmlEscape(token) +
         "\"><button type=\"submit\">Rotate token</button></form>"
         "</body></html>";
    return h;
}

// ------------------------------------------------------- watcher coalescing
struct Ci478WatchEvent {
    unsigned long action = 0;   // FILE_ACTION_* values (1..5), kept numeric
    std::wstring path;          // full path
};
// Pure: drop exact duplicates; an add followed by a remove of the same path
// in one debounced batch cancels both (temp file churn). A remove followed
// by an add (editor save-via-rename) collapses to a single modify (3).
static std::vector<Ci478WatchEvent> Ci478CoalesceWatch(
    const std::vector<Ci478WatchEvent>& in) {
    std::vector<Ci478WatchEvent> out;
    for (const auto& e : in) {
        bool dup = false;
        for (const auto& o : out)
            if (o.action == e.action &&
                Net478LowerW(o.path) == Net478LowerW(e.path))
                dup = true;
        if (!dup) out.push_back(e);
    }
    std::vector<Ci478WatchEvent> res;
    std::vector<bool> dead(out.size(), false);
    for (size_t i = 0; i < out.size(); ++i) {
        if (dead[i]) continue;
        if (out[i].action == 1 /*ADDED*/) {
            for (size_t j = i + 1; j < out.size(); ++j) {
                if (!dead[j] && out[j].action == 2 /*REMOVED*/ &&
                    Net478LowerW(out[j].path) == Net478LowerW(out[i].path)) {
                    dead[i] = dead[j] = true;
                    break;
                }
            }
        } else if (out[i].action == 2 /*REMOVED*/) {
            for (size_t j = i + 1; j < out.size(); ++j) {
                if (!dead[j] && out[j].action == 1 /*ADDED*/ &&
                    Net478LowerW(out[j].path) == Net478LowerW(out[i].path)) {
                    out[i].action = 3;      // FILE_ACTION_MODIFIED
                    dead[j] = true;
                    break;
                }
            }
        }
    }
    for (size_t i = 0; i < out.size(); ++i)
        if (!dead[i]) res.push_back(out[i]);
    return res;
}
