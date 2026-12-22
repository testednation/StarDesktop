#pragma once
// ---- 4.77.0 integration + 4.78.0 slice B (network/index/cloud):
// content index manager with live watcher + container extraction,
// FTP/WebDAV (DASL) / central-index (TLS, shared full-text, multi-host
// remotes, stale cache, admin/rotate) / Microsoft Graph device-code
// commands, merging extra result sources into UltraSearch.
// Included after feat_v470_perf.h (so AirBridge Ab477Tls* helpers are
// visible). Worker threads only; opt-in/off default.

static std::wstring Ci477DirPath() {
    wchar_t lad[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, lad))) return L"";
    std::wstring d = std::wstring(lad) + L"\\StarDesktop";
    CreateDirectoryW(d.c_str(), nullptr);
    d += L"\\content-index";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}
static Ci477Index g_ci477;
static volatile LONG g_ci477Loaded = 0;
static volatile LONG g_ci477Indexing = 0;
static volatile LONG g_ci477Cancel = 0;
static std::wstring g_ci477Status = L"off";
static CRITICAL_SECTION g_ci477StatusCs;
static volatile LONG g_ci477StatusCsReady = 0;
static void Ci477SetStatus(const std::wstring& s) {
    EnsureCsOnce(&g_ci477StatusCsReady, &g_ci477StatusCs);
    EnterCriticalSection(&g_ci477StatusCs); g_ci477Status = s; LeaveCriticalSection(&g_ci477StatusCs);
}
static std::wstring Ci477GetStatus() {
    EnsureCsOnce(&g_ci477StatusCsReady, &g_ci477StatusCs);
    EnterCriticalSection(&g_ci477StatusCs); std::wstring s = g_ci477Status; LeaveCriticalSection(&g_ci477StatusCs);
    return s;
}
static bool Ci477EnsureLoaded() {
    LONG st = InterlockedCompareExchange(&g_ci477Loaded, 0, 0);
    if (st == 2) return true;
    if (InterlockedCompareExchange(&g_ci477Loaded, 1, 0) == 0) {
        std::wstring d = Ci477DirPath();
        if (d.empty() || !g_ci477.Open(d)) {
            InterlockedExchange(&g_ci477Loaded, 0);
            return false;
        }
        g_ci477.Load();
        DWORD capMB = RegGetDword(L"ContentIndexCapMB", 0);
        g_ci477.SetSizeCapBytes((ULONGLONG)capMB * 1024ULL * 1024ULL);
        InterlockedExchange(&g_ci477Loaded, 2);
        return true;
    }
    while ((st = InterlockedCompareExchange(&g_ci477Loaded, 0, 0)) == 1) SwitchToThread();
    return st == 2;
}
static bool Ci477TextLike(const std::wstring& ext) {
    static const wchar_t* kExts[] = {
        L".txt", L".md", L".log", L".csv", L".tsv", L".json", L".xml", L".html", L".htm",
        L".css", L".js", L".ts", L".tsx", L".jsx", L".c", L".h", L".cpp", L".hpp", L".cs",
        L".py", L".rs", L".go", L".java", L".sh", L".bat", L".cmd", L".ps1", L".ini",
        L".cfg", L".yaml", L".yml", L".toml", L".sql", L".rtf", L".srt", L".vtt", L".tex" };
    for (auto e : kExts) if (ext == e) return true;
    return false;
}
static std::wstring Ci477ExtractText(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return L"";
    LARGE_INTEGER li = {};
    if (!GetFileSizeEx(f, &li) || li.QuadPart <= 0) { CloseHandle(f); return L""; }
    size_t want = (size_t)((ULONGLONG)li.QuadPart < 8ULL * 1024 * 1024 ? (ULONGLONG)li.QuadPart : 8ULL * 1024 * 1024);
    std::string raw(want, '\0'); DWORD rd = 0;
    bool ok = ReadFile(f, &raw[0], (DWORD)want, &rd, nullptr) && rd > 0;
    CloseHandle(f);
    if (!ok) return L"";
    raw.resize(rd);
    std::wstring text;
    if (rd >= 2 && (BYTE)raw[0] == 0xFF && (BYTE)raw[1] == 0xFE) {
        text.assign((const wchar_t*)(raw.data() + 2), (rd - 2) / 2);
    } else if (rd >= 2 && (BYTE)raw[0] == 0xFE && (BYTE)raw[1] == 0xFF) {
        for (size_t i = 2; i + 1 < rd; i += 2)
            text.push_back((wchar_t)(((BYTE)raw[i] << 8) | (BYTE)raw[i + 1]));
    } else {
        size_t chk = rd < 1024 ? rd : 1024;
        for (size_t i = 0; i < chk; ++i) if (raw[i] == '\0') return L"";
        text = StFromUtf8(raw);
    }
    std::wstring ext = ExtOf(path);
    if (ext == L".html" || ext == L".htm" || ext == L".xml") {
        std::wstring clean; clean.reserve(text.size());
        bool inTag = false;
        for (wchar_t c : text) {
            if (c == L'<') { inTag = true; clean.push_back(L' '); }
            else if (c == L'>') inTag = false;
            else if (!inTag) clean.push_back(c);
        }
        text = std::move(clean);
    }
    return text;
}
// ------------------------------------------------- 4.78.0 extraction ----
// Content-index settings (registry, same store as the rest):
//   ContentIndexDocsOn      default 1  pdf/Office/legacy-Office indexing
//   ContentIndexArchivesOn  default 0  zip/tar/gz/xz entry indexing (opt-in)
//   ContentIndexExts        extra text extensions, comma separated
//   ContentIndexCapMB       size cap for the index (0 = uncapped)
//   ContentIndexWatchOn     default 1  live watcher while the index is on
//   ContentIndexReconcileMinutes default 30 (0 = off)
// Per-file extracted text is capped; extraction runs on below-normal
// priority worker/watcher threads and never blocks search.
static const size_t kCi478MaxTextChars = 1024 * 1024;
static Ci478ExtOpts Ci478CurrentExtOpts() {
    Ci478ExtOpts o;
    o.docs = RegGetDword(L"ContentIndexDocsOn", 1) != 0;
    o.archives = RegGetDword(L"ContentIndexArchivesOn", 0) != 0;
    o.extraExts = RegGetStr(L"ContentIndexExts");
    return o;
}
static bool Ci478Indexable(const std::wstring& path) {
    return Ci478ClassifyExt(ExtOf(path), Ci478CurrentExtOpts()) != Ci478ExtNone;
}
static std::wstring Ci478CapText(std::wstring text) {
    if (text.size() > kCi478MaxTextChars) text.resize(kCi478MaxTextChars);
    return text;
}
// PDF text via the formats header's internals (same pipeline as
// UltraGrepPdf477Ex, collecting instead of grepping). Empty password:
// encrypted PDFs that need one are skipped, never guessed.
static std::wstring Ci478ExtractPdf(const std::wstring& path) {
    std::string data;
    if (!ReadWholeFileCapped(path, data, 64 * 1024 * 1024)) return L"";
    if (data.find("%PDF-") == std::string::npos || data.find("%PDF-") > 1024)
        return L"";
    Pdf477Doc doc;
    Pdf477ScanObjects(data, doc);
    if (doc.objects.empty()) return L"";
    Pdf477ParseTrailers(data, doc);
    Pdf477SetupCrypt(doc, "");
    if (doc.crypt.present && (doc.crypt.unsupported || !doc.crypt.authenticated))
        return L"";
    Pdf477ExpandObjStms(doc);
    int encryptObjNum = -1;
    Pdf477DictRef(doc.trailerDict, "/Encrypt", encryptObjNum);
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
    std::vector<int> order;
    for (auto& kv : decodedStreams) order.push_back(kv.first);
    std::sort(order.begin(), order.end());
    std::wstring text;
    for (int num : order) {
        const std::string& st = decodedStreams[num];
        if (st.find("beginbfchar") != std::string::npos ||
            st.find("beginbfrange") != std::string::npos)
            continue;
        std::wstring t = PdfContentText(
            st, fontMaps, merged.map.empty() ? nullptr : &merged);
        if (!t.empty()) { text += t; text += L"\n"; }
        if (text.size() > kCi478MaxTextChars) break;
    }
    std::wstring strings = Pdf477StringText(doc, encryptObjNum);
    if (!strings.empty()) { text += L"\n"; text += strings; }
    return Ci478CapText(std::move(text));
}
// XML -> text with proper UTF-8 decode first (feat_v475's XmlToText is
// byte-wise; fine for grep snippets, lossy for indexed tokens).
static std::wstring Ci478XmlToText(const std::string& xmlUtf8) {
    std::wstring xml = Net478FromUtf8(xmlUtf8);
    std::wstring out;
    out.reserve(xml.size());
    bool inTag = false;
    for (size_t i = 0; i < xml.size(); ++i) {
        wchar_t c = xml[i];
        if (c == L'<') {
            inTag = true;
            if (!out.empty() && out.back() != L' ') out.push_back(L' ');
            continue;
        }
        if (c == L'>') { inTag = false; continue; }
        if (inTag) continue;
        if (c == L'&') {
            size_t semi = xml.find(L';', i);
            if (semi != std::wstring::npos && semi - i <= 10) {
                std::wstring ent = xml.substr(i + 1, semi - i - 1);
                if (ent == L"amp") out.push_back(L'&');
                else if (ent == L"lt") out.push_back(L'<');
                else if (ent == L"gt") out.push_back(L'>');
                else if (ent == L"quot") out.push_back(L'"');
                else if (ent == L"apos") out.push_back(L'\'');
                else if (ent.size() > 1 && ent[0] == L'#') {
                    int v = (ent[1] == L'x' || ent[1] == L'X')
                                ? (int)wcstol(ent.c_str() + 2, nullptr, 16)
                                : _wtoi(ent.c_str() + 1);
                    if (v > 0 && v < 0x10000) out.push_back((wchar_t)v);
                    else out.push_back(L' ');
                } else out.push_back(L' ');
                i = semi;
                continue;
            }
        }
        out.push_back(c);
    }
    return out;
}
// ZIP-family (Office Open XML, ODF, EPUB, plain zip): text-like entries,
// XML stripped. Reuses feat_v475's central-directory reader + inflate.
static std::wstring Ci478ExtractZip(const std::wstring& path, bool office) {
    std::string data;
    if (!ReadWholeFileCapped(path, data, 256 * 1024 * 1024)) return L"";
    std::vector<ZipEntryInfo> entries;
    if (!ZipListEntries(data, entries)) return L"";
    std::wstring text;
    size_t budget = kCi478MaxTextChars;
    for (const ZipEntryInfo& e : entries) {
        if (text.size() >= budget) break;
        std::wstring name = Net477DecodeRemote(e.name);
        if (!name.empty() && name.back() == L'/') continue;
        if (!UltraEntryTexty(name, office)) continue;
        std::string raw;
        if (!ZipExtractEntry(data, e, raw, 16 * 1024 * 1024)) continue;
        std::wstring ext = Net477ExtOf(name);
        if (ext == L".xml" || ext == L".rels" || ext == L".xhtml" ||
            ext == L".html" || ext == L".htm")
            text += Ci478XmlToText(raw);
        else {
            bool binary = false;
            std::wstring decoded = DecodeTextBytes(raw, binary);
            if (binary) continue;
            text += decoded;
        }
        text += L"\n";
    }
    return Ci478CapText(std::move(text));
}
// Legacy Office (.doc/.xls/.ppt) via the formats header's CFB readers.
static std::wstring Ci478ExtractLegacyOffice(const std::wstring& path) {
    Ofc477Cfb cfb;
    if (!Ofc477ParseCfb(path, cfb)) return L"";
    std::wstring ext = ExtOf(path);
    if (ext == L".doc") return Ci478CapText(Ofc477DocText(cfb));
    if (ext == L".xls") {
        std::string wb;
        if (!cfb.StreamByName(L"Workbook", wb) &&
            !cfb.StreamByName(L"Book", wb))
            return L"";
        if (wb.size() >= 8 && Fmt477Rd16((const BYTE*)wb.data()) == 0x0809) {
            size_t bofLen = Fmt477Rd16((const BYTE*)wb.data() + 2);
            size_t next = 4 + bofLen;
            if (next + 4 <= wb.size() &&
                Fmt477Rd16((const BYTE*)wb.data() + next) == 0x002F)
                return L"";   // encrypted workbook: skip
        }
        Ofc477XlsResult res = Ofc477XlsParse(wb);
        std::wstring text;
        for (auto& cell : res.cells) {
            if (cell.second.empty()) continue;
            text += cell.second;
            text += L"\n";
            if (text.size() > kCi478MaxTextChars) break;
        }
        if (text.empty()) text = Ofc477TextRuns(wb);
        return Ci478CapText(std::move(text));
    }
    if (ext == L".ppt") {
        std::string ppt;
        if (!cfb.StreamByName(L"PowerPoint Document", ppt)) return L"";
        std::vector<std::wstring> texts;
        Ofc477PptWalk((const BYTE*)ppt.data(), ppt.size(), 0, texts);
        std::wstring text;
        for (auto& t : texts) {
            if (t.empty()) continue;
            text += t;
            text += L"\n";
            if (text.size() > kCi478MaxTextChars) break;
        }
        if (text.empty()) text = Ofc477TextRuns(ppt);
        return Ci478CapText(std::move(text));
    }
    return L"";
}
// TAR bytes (ustar/pax/gnu longname, same subset as Arc477TarSink) ->
// concatenated text-like entry text.
static std::wstring Ci478ExtractTarBytes(const std::string& data) {
    std::wstring text;
    size_t at = 0;
    std::wstring nextName;
    while (at + 512 <= data.size() && text.size() <= kCi478MaxTextChars) {
        const BYTE* h = (const BYTE*)data.data() + at;
        bool allZero = true;
        for (int i = 0; i < 512; ++i) if (h[i]) { allZero = false; break; }
        if (allZero) break;
        auto field = [&](size_t off, size_t n) {
            size_t len = 0;
            while (len < n && h[off + len]) ++len;
            return std::string((const char*)h + off, len);
        };
        std::string name = field(0, 100);
        std::string prefix = field(345, 155);
        if (!prefix.empty()) name = prefix + "/" + name;
        ULONGLONG size = 0;
        {
            const BYTE* p = h + 124;
            if (p[0] & 0x80) {
                size = p[0] & 0x7F;
                for (int i = 1; i < 12; ++i) size = (size << 8) | p[i];
            } else {
                for (int i = 0; i < 12; ++i)
                    if (p[i] >= '0' && p[i] <= '7')
                        size = size * 8 + (ULONGLONG)(p[i] - '0');
            }
        }
        char type = (char)h[156];
        size_t dataAt = at + 512;
        if (dataAt + size > data.size()) break;
        std::string entry = data.substr(dataAt, (size_t)size);
        at = dataAt + (size_t)((size + 511) / 512) * 512;
        if (type == 'L') {          // GNU longname
            nextName = Net477DecodeRemote(entry);
            continue;
        }
        if (type == 'x' || type == 'g') {   // pax header: look for path=
            size_t p = entry.find(" path=");
            if (p != std::string::npos) {
                size_t eol = entry.find('\n', p);
                nextName = Net477DecodeRemote(
                    entry.substr(p + 6, eol == std::string::npos
                                            ? std::string::npos : eol - p - 6));
            }
            continue;
        }
        if (type != '0' && type != '\0') continue;
        std::wstring wname = nextName.empty() ? Net477DecodeRemote(name)
                                              : nextName;
        nextName.clear();
        if (!UltraEntryTexty(wname, false)) continue;
        bool binary = false;
        std::wstring decoded = DecodeTextBytes(entry, binary);
        if (binary) continue;
        text += decoded;
        text += L"\n";
    }
    return Ci478CapText(std::move(text));
}
// Archives (opt-in): zip-family above; tar; gz/xz single-stream (tar or
// plain text inside); cab/7z/rar via feat_v481_index.h (4.81.0) --
// PPMd/Quantum/compressed-RAR entries are skipped, never guessed.
static std::wstring V481ExtractArchiveEntries(const std::wstring& path);   // 4.81.0 feat_v481_index.h
static std::wstring Idx481UsersCommand(const std::vector<std::wstring>&);   // 4.81.0 feat_v481_net2.h
static void Graph481StartAuthBrowser();
static void V481UsnSync();
static std::wstring V481UsnStatus();
static std::wstring Ci478ExtractArchive(const std::wstring& path) {
    std::wstring ext = ExtOf(path);
    std::wstring lowerPath = Lower(path);
    bool tarInner = ext == L".tgz" || ext == L".txz" ||
                    lowerPath.find(L".tar.gz") != std::wstring::npos ||
                    lowerPath.find(L".tar.xz") != std::wstring::npos;
    if (ext == L".zip" || ext == L".jar") return Ci478ExtractZip(path, false);
    if (ext == L".tar") {
        std::string data;
        if (!ReadWholeFileCapped(path, data, 256 * 1024 * 1024)) return L"";
        return Ci478ExtractTarBytes(data);
    }
    if (ext == L".gz" || ext == L".tgz") {
        Arc477CollectSink sink;
        sink.limit = 256ULL * 1024 * 1024;
        std::wstring innerName;
        if (!Arc477Gzip(path, sink, innerName) && sink.data.empty()) return L"";
        if (tarInner) return Ci478ExtractTarBytes(sink.data);
        bool binary = false;
        std::wstring decoded = DecodeTextBytes(sink.data, binary);
        return binary ? L"" : Ci478CapText(decoded);
    }
    if (ext == L".xz" || ext == L".txz") {
        Arc477CollectSink sink;
        sink.limit = 256ULL * 1024 * 1024;
        if (!Arc477Xz(path, sink) && sink.data.empty()) return L"";
        if (tarInner) return Ci478ExtractTarBytes(sink.data);
        bool binary = false;
        std::wstring decoded = DecodeTextBytes(sink.data, binary);
        return binary ? L"" : Ci478CapText(decoded);
    }
    return V481ExtractArchiveEntries(path);   // 4.81.0 cab/7z/rar extract into the index
}
// Full extraction dispatch for one indexable file.
static std::wstring Ci478ExtractText(const std::wstring& path) {
    std::wstring ext = ExtOf(path);
    Ci478ExtClass cls = Ci478ClassifyExt(ext, Ci478CurrentExtOpts());
    if (cls == Ci478ExtText) return Ci478CapText(Ci477ExtractText(path));
    if (cls == Ci478ExtArchive) return Ci478ExtractArchive(path);
    if (cls != Ci478ExtDoc) return L"";
    if (ext == L".pdf") return Ci478ExtractPdf(path);
    if (ext == L".doc" || ext == L".xls" || ext == L".ppt")
        return Ci478ExtractLegacyOffice(path);
    return Ci478ExtractZip(path, true);   // docx/xlsx/pptx/odf/epub
}
// Index one file if it changed (shared by walk + watcher). Returns true
// when the doc was added/updated.
static bool Ci478IndexOneFile(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA fad = {};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad))
        return false;
    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return false;
    ULONGLONG mtime = ((ULONGLONG)fad.ftLastWriteTime.dwHighDateTime << 32) |
                      fad.ftLastWriteTime.dwLowDateTime;
    ULONGLONG size = ((ULONGLONG)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
    if (!g_ci477.NeedsUpdate(path, mtime, size)) return false;
    std::wstring text = Ci478ExtractText(path);
    if (text.empty()) { g_ci477.Remove(path); return false; }
    return g_ci477.AddOrUpdate(path, mtime, size, text);
}
static std::vector<std::wstring> Ci477Roots() {
    std::wstring cfg = RegGetStr(L"ContentIndexRoots");
    std::vector<std::wstring> roots;
    if (!cfg.empty()) {
        size_t at = 0;
        while (at < cfg.size()) {
            size_t sc = cfg.find(L';', at);
            if (sc == std::wstring::npos) sc = cfg.size();
            std::wstring r = Trim(cfg.substr(at, sc - at));
            if (!r.empty()) roots.push_back(r);
            at = sc + 1;
        }
        if (!roots.empty()) return roots;
    }
    std::wstring home = HomeDirW();
    roots.push_back(home + L"\\Documents");
    roots.push_back(home + L"\\Desktop");
    roots.push_back(home + L"\\Downloads");
    return roots;
}
static void Ci477Walk(const std::wstring& dir, int depth, size_t& scanned, size_t& updated) {
    if (depth > 24 || InterlockedCompareExchange(&g_ci477Cancel, 0, 0)) return;
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &fd,
                                FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;
    std::vector<std::wstring> sub;
    do {
        if (InterlockedCompareExchange(&g_ci477Cancel, 0, 0)) break;
        const wchar_t* nm = fd.cFileName;
        if (nm[0] == L'.' && (nm[1] == 0 || (nm[1] == L'.' && nm[2] == 0))) continue;
        std::wstring full = dir + L"\\" + nm;
        bool isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        bool isReparse = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        if (isDir) { if (!isReparse) sub.push_back(full); continue; }
        if (!Ci478Indexable(full)) continue;
        ++scanned;
        ULONGLONG mtime = ((ULONGLONG)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
        ULONGLONG size = ((ULONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        if (!g_ci477.NeedsUpdate(full, mtime, size)) continue;
        std::wstring text = Ci478ExtractText(full);
        if (text.empty()) { g_ci477.Remove(full); continue; }
        if (g_ci477.AddOrUpdate(full, mtime, size, text)) ++updated;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    for (auto& s : sub) Ci477Walk(s, depth + 1, scanned, updated);
}
static DWORD WINAPI Ci477Thread(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    if (!Ci477EnsureLoaded()) {
        Ci477SetStatus(L"could not open index folder");
        InterlockedExchange(&g_ci477Indexing, 0);
        return 0;
    }
    size_t scanned = 0, updated = 0;
    for (auto& root : Ci477Roots()) {
        if (InterlockedCompareExchange(&g_ci477Cancel, 0, 0)) break;
        if (GetFileAttributesW(root.c_str()) != INVALID_FILE_ATTRIBUTES)
            Ci477Walk(root, 0, scanned, updated);
    }
    g_ci477.Save();
    Ci477Stats st = g_ci477.Stats();
    Ci477SetStatus(std::wstring(InterlockedCompareExchange(&g_ci477Cancel, 0, 0) ? L"cancelled · " : L"ready · ") +
                   std::to_wstring(st.docs) + L" docs, " + std::to_wstring(st.terms) +
                   L" terms (" + std::to_wstring(updated) + L" updated, " +
                   std::to_wstring(scanned) + L" scanned)");
    InterlockedExchange(&g_ci477Indexing, 0);
    return 0;
}
static void Ci477StartIndexing() {
    if (InterlockedCompareExchange(&g_ci477Indexing, 1, 0) != 0) return;
    InterlockedExchange(&g_ci477Cancel, 0);
    Ci477SetStatus(L"indexing…");
    HANDLE th = CreateThread(nullptr, 0, Ci477Thread, nullptr, 0, nullptr);
    if (th) CloseHandle(th);
    else InterlockedExchange(&g_ci477Indexing, 0);
}
// ------------------------------------------- 4.78.0 live invalidation ----
// While the content index is on, each indexed root gets a recursive
// ReadDirectoryChangesW overlapped tail (same pattern as the 4.76 walk
// watcher): debounced/coalesced batches add/update/remove docs
// incrementally; buffer overflow triggers a targeted rescan of that root
// only; roots that cannot do notifications fall back to periodic reconcile
// (walk + drop vanished docs, ContentIndexReconcileMinutes, default 30).
// The NTFS USN tail in main.cpp is deliberately not hooked: its records
// carry name + parent FRN, not full paths, so mapping them back to indexed
// roots would need the MFT path builder; watcher + reconcile covers the
// same changes for the (small) indexed roots. Extraction runs on the
// watcher thread at below-normal priority; search never blocks on it.
struct Ci478Watcher {
    std::wstring root;
    HANDLE thread = nullptr;
    HANDLE stopEvent = nullptr;
    volatile LONG stop = 0;
    volatile LONG fallback = 0;   // notifications unavailable
};
static std::vector<Ci478Watcher*> g_ci478Watchers;
static CRITICAL_SECTION g_ci478WatchCs;
static volatile LONG g_ci478WatchCsReady = 0;
static volatile LONG64 g_ci478LastSaveTick = 0;
static void Ci478WatchEnsureCs() {
    EnsureCsOnce(&g_ci478WatchCsReady, &g_ci478WatchCs);
}
static void Ci478MaybeSave(bool force) {
    if (!g_ci477.Dirty()) return;
    ULONGLONG now = GetTickCount64();
    if (!force && now - (ULONGLONG)g_ci478LastSaveTick < 30000) return;
    g_ci478LastSaveTick = (LONG64)now;
    g_ci477.Save();
}
// Reconcile one root: re-walk (incremental via NeedsUpdate) and drop docs
// whose files vanished. Also the overflow/fallback rescan.
static void Ci478ReconcileRoot(const std::wstring& root) {
    if (!Ci477EnsureLoaded()) return;
    if (GetFileAttributesW(root.c_str()) != INVALID_FILE_ATTRIBUTES) {
        size_t scanned = 0, updated = 0;
        Ci477Walk(root, 0, scanned, updated);
    }
    std::vector<std::wstring> alive;
    g_ci477.AlivePathsUnder(root, alive);
    for (const std::wstring& p : alive)
        if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES)
            g_ci477.Remove(p);
    Ci478MaybeSave(true);
}
static void Ci478WatchApply(const std::wstring& root,
                            std::vector<Ci478WatchEvent> events) {
    events = Ci478CoalesceWatch(events);
    if (events.empty() || !Ci477EnsureLoaded()) return;
    for (const Ci478WatchEvent& e : events) {
        if (RegGetDword(L"ContentIndexOn", 0) == 0) return;
        switch (e.action) {
        case FILE_ACTION_REMOVED:
        case FILE_ACTION_RENAMED_OLD_NAME:
            g_ci477.Remove(e.path);
            g_ci477.RemoveUnderPrefix(e.path);   // folder delete/rename
            break;
        case FILE_ACTION_ADDED:
        case FILE_ACTION_RENAMED_NEW_NAME:
        case FILE_ACTION_MODIFIED: {
            DWORD attrs = GetFileAttributesW(e.path.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES) {
                g_ci477.Remove(e.path);
                break;
            }
            if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
                if (e.action != FILE_ACTION_MODIFIED &&
                    !(attrs & FILE_ATTRIBUTE_REPARSE_POINT)) {
                    size_t scanned = 0, updated = 0;
                    Ci477Walk(e.path, 0, scanned, updated);   // moved-in tree
                }
            } else if (Ci478Indexable(e.path)) {
                Ci478IndexOneFile(e.path);
            }
            break;
        }
        default:
            break;
        }
    }
    (void)root;
    Ci478MaybeSave(false);
}
static DWORD WINAPI Ci478WatchThread(LPVOID param) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    Ci478Watcher* w = (Ci478Watcher*)param;
    std::vector<BYTE> buffer(65536);
    HANDLE dir = INVALID_HANDLE_VALUE;
    OVERLAPPED ov = {};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bool pending = false;
    ULONGLONG lastReconcile = GetTickCount64();
    ULONGLONG lastOpenTry = 0;
    std::vector<Ci478WatchEvent> queue;
    auto openDir = [&]() -> bool {
        dir = CreateFileW(w->root.c_str(), FILE_LIST_DIRECTORY,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          nullptr, OPEN_EXISTING,
                          FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
                          nullptr);
        return dir != INVALID_HANDLE_VALUE;
    };
    auto issue = [&]() -> bool {
        ResetEvent(ov.hEvent);
        DWORD bytes = 0;
        BOOL ok = ReadDirectoryChangesW(
            dir, buffer.data(), (DWORD)buffer.size(), TRUE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE,
            &bytes, &ov, nullptr);
        if (!ok && GetLastError() != ERROR_IO_PENDING) return false;
        pending = true;
        return true;
    };
    auto reconcileDue = [&]() -> bool {
        int minutes = (int)RegGetDword(L"ContentIndexReconcileMinutes", 30);
        if (minutes <= 0) return false;
        return GetTickCount64() - lastReconcile >=
               (ULONGLONG)minutes * 60000ULL;
    };
    while (!w->stop && RegGetDword(L"ContentIndexOn", 0)) {
        if (dir == INVALID_HANDLE_VALUE) {
            ULONGLONG now = GetTickCount64();
            if (lastOpenTry == 0 || now - lastOpenTry >= 60000) {
                lastOpenTry = now;
                if (openDir() && issue()) {
                    InterlockedExchange(&w->fallback, 0);
                } else {
                    if (dir != INVALID_HANDLE_VALUE) {
                        CloseHandle(dir);
                        dir = INVALID_HANDLE_VALUE;
                    }
                    InterlockedExchange(&w->fallback, 1);
                }
            }
            if (dir == INVALID_HANDLE_VALUE) {
                if (reconcileDue()) {
                    lastReconcile = GetTickCount64();
                    Ci478ReconcileRoot(w->root);
                }
                WaitForSingleObject(w->stopEvent, 5000);
                continue;
            }
        }
        HANDLE waits[2] = { w->stopEvent, ov.hEvent };
        DWORD wr = WaitForMultipleObjects(2, waits, FALSE, 30000);
        if (wr == WAIT_OBJECT_0 || w->stop) break;
        if (wr == WAIT_TIMEOUT) {
            if (reconcileDue()) {
                lastReconcile = GetTickCount64();
                Ci478ReconcileRoot(w->root);
            }
            Ci478MaybeSave(false);
            continue;
        }
        if (wr != WAIT_OBJECT_0 + 1) break;
        DWORD bytes = 0;
        if (!GetOverlappedResult(dir, &ov, &bytes, FALSE)) {
            DWORD err = GetLastError();
            pending = false;
            CloseHandle(dir);
            dir = INVALID_HANDLE_VALUE;
            lastOpenTry = 0;
            if (err == ERROR_NOTIFY_ENUM_DIR) {
                lastReconcile = GetTickCount64();
                Ci478ReconcileRoot(w->root);   // overflow: targeted rescan
            } else {
                InterlockedExchange(&w->fallback, 1);
            }
            continue;
        }
        pending = false;
        if (bytes == 0) {   // buffer overflow: changes were lost
            lastReconcile = GetTickCount64();
            Ci478ReconcileRoot(w->root);
            if (!issue()) {
                CloseHandle(dir);
                dir = INVALID_HANDLE_VALUE;
                lastOpenTry = 0;
            }
            continue;
        }
        auto parseInto = [&](DWORD nbytes) {
            size_t off = 0;
            while (off + sizeof(FILE_NOTIFY_INFORMATION) <= nbytes) {
                const FILE_NOTIFY_INFORMATION* ni =
                    (const FILE_NOTIFY_INFORMATION*)(buffer.data() + off);
                Ci478WatchEvent e;
                e.action = ni->Action;
                std::wstring rel(ni->FileName,
                                 ni->FileNameLength / sizeof(wchar_t));
                e.path = w->root;
                if (!e.path.empty() && e.path.back() != L'\\') e.path += L'\\';
                e.path += rel;
                if (!rel.empty()) queue.push_back(std::move(e));
                if (ni->NextEntryOffset == 0) break;
                off += ni->NextEntryOffset;
            }
        };
        parseInto(bytes);
        if (!issue()) {
            CloseHandle(dir);
            dir = INVALID_HANDLE_VALUE;
            lastOpenTry = 0;
        }
        // Debounce ~500 ms, extending while a burst continues.
        ULONGLONG debounceEnd = GetTickCount64() + 500;
        while (dir != INVALID_HANDLE_VALUE && pending && !w->stop &&
               GetTickCount64() < debounceEnd && queue.size() < 100000) {
            DWORD remain = (DWORD)(debounceEnd - GetTickCount64());
            HANDLE dw[2] = { w->stopEvent, ov.hEvent };
            if (WaitForMultipleObjects(2, dw, FALSE, remain) !=
                WAIT_OBJECT_0 + 1)
                break;
            DWORD db = 0;
            if (!GetOverlappedResult(dir, &ov, &db, FALSE)) {
                pending = false;
                CloseHandle(dir);
                dir = INVALID_HANDLE_VALUE;
                lastOpenTry = 0;
                break;
            }
            pending = false;
            if (db == 0) {
                queue.clear();
                lastReconcile = GetTickCount64();
                Ci478ReconcileRoot(w->root);
            } else parseInto(db);
            if (!issue()) {
                CloseHandle(dir);
                dir = INVALID_HANDLE_VALUE;
                lastOpenTry = 0;
                break;
            }
            debounceEnd = GetTickCount64() + 500;
        }
        if (queue.size() >= 100000) {
            queue.clear();
            lastReconcile = GetTickCount64();
            Ci478ReconcileRoot(w->root);
        } else if (!queue.empty()) {
            Ci478WatchApply(w->root, std::move(queue));
            queue.clear();
        }
    }
    if (pending && dir != INVALID_HANDLE_VALUE) {
        CancelIoEx(dir, &ov);
        DWORD bytes = 0;
        GetOverlappedResult(dir, &ov, &bytes, TRUE);
    }
    if (dir != INVALID_HANDLE_VALUE) CloseHandle(dir);
    if (ov.hEvent) CloseHandle(ov.hEvent);
    Ci478MaybeSave(true);
    return 0;
}
static void Ci478WatchStopAll() {
    Ci478WatchEnsureCs();
    std::vector<Ci478Watcher*> all;
    EnterCriticalSection(&g_ci478WatchCs);
    all.swap(g_ci478Watchers);
    LeaveCriticalSection(&g_ci478WatchCs);
    for (auto* w : all) {
        InterlockedExchange(&w->stop, 1);
        if (w->stopEvent) SetEvent(w->stopEvent);
    }
    for (auto* w : all) {
        bool exited = true;
        if (w->thread) {
            exited = WaitForSingleObject(w->thread, 5000) == WAIT_OBJECT_0;
            CloseHandle(w->thread);
        }
        if (exited) {
            if (w->stopEvent) CloseHandle(w->stopEvent);
            delete w;
        }
        // else: thread still extracting; leak the small watcher struct
        // rather than freeing memory the thread is using. It exits on the
        // stop flag / ContentIndexOn check.
    }
}
// Start/stop watchers to match the current roots + settings. Called on
// :contentindex on/off/roots/watch and from Index477MaybeAutostart.
static void Ci478WatchSync() {
    Ci478WatchStopAll();
    if (!RegGetDword(L"ContentIndexOn", 0) ||
        !RegGetDword(L"ContentIndexWatchOn", 1))
        return;
    Ci478WatchEnsureCs();
    for (const std::wstring& root : Ci477Roots()) {
        if (GetFileAttributesW(root.c_str()) == INVALID_FILE_ATTRIBUTES)
            continue;
        auto* w = new Ci478Watcher();
        w->root = root;
        w->stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        EnterCriticalSection(&g_ci478WatchCs);
        g_ci478Watchers.push_back(w);
        LeaveCriticalSection(&g_ci478WatchCs);
        w->thread = CreateThread(nullptr, 0, Ci478WatchThread, w, 0, nullptr);
        if (!w->thread) {
            EnterCriticalSection(&g_ci478WatchCs);
            g_ci478Watchers.erase(
                std::remove(g_ci478Watchers.begin(), g_ci478Watchers.end(), w),
                g_ci478Watchers.end());
            LeaveCriticalSection(&g_ci478WatchCs);
            if (w->stopEvent) CloseHandle(w->stopEvent);
            delete w;
        }
    }
}
static std::wstring Ci478WatchStatus() {
    Ci478WatchEnsureCs();
    EnterCriticalSection(&g_ci478WatchCs);
    size_t n = g_ci478Watchers.size();
    size_t fb = 0;
    for (auto* w : g_ci478Watchers)
        if (InterlockedCompareExchange(&w->fallback, 0, 0)) ++fb;
    LeaveCriticalSection(&g_ci478WatchCs);
    if (!RegGetDword(L"ContentIndexWatchOn", 1)) return L"watcher off";
    if (!n) return L"watcher not running";
    std::wstring s = L"watching " + std::to_wstring(n) + L" root(s)";
    if (fb) s += L" (" + std::to_wstring(fb) + L" on periodic reconcile)";
    return s;
}
static std::wstring Idx478ServerSync();   // defined with the index server below
static void ContentIndex477Command(const std::wstring& argRaw) {
    std::wstring a = Trim(argRaw);
    std::wstring low = Lower(a);
    auto tip = [](const std::wstring& t) { TipShow(L"Content index", t, 0, false, nullptr, 0, nullptr); };
    auto word1 = [&]() {
        size_t sp = low.find(L' ');
        return sp == std::wstring::npos ? low : low.substr(0, sp);
    };
    auto rest = [&]() {
        size_t sp = a.find(L' ');
        return sp == std::wstring::npos ? std::wstring() : Trim(a.substr(sp + 1));
    };
    if (low == L"on" || low == L"rebuild") {
        RegSetDword(L"ContentIndexOn", 1);
        Ci477StartIndexing();
        Ci478WatchSync(); V481UsnSync();   // 4.81.0 USN tail
        if (RegGetDword(L"IndexServerOn", 0)) Idx478ServerSync();
        tip(L"ON — indexing text/code + documents (pdf/Office) in the background; "
            L"live watcher keeps it current. Roots: :contentindex roots <path>;<path>. "
            L"Query syntax in content search: term (stemmed), term* prefix, ~term fuzzy, "
            L"\"quoted phrase\".");
        return;
    }
    if (low == L"off") {
        RegSetDword(L"ContentIndexOn", 0);
        InterlockedExchange(&g_ci477Cancel, 1);
        Ci478WatchSync(); V481UsnSync();   // 4.81.0 USN tail
        if (RegGetDword(L"IndexServerOn", 0)) Idx478ServerSync();
        Ci477SetStatus(L"off");
        tip(L"OFF — index kept on disk; content search is on-demand scan only.");
        return;
    }
    if (word1() == L"roots") {
        std::wstring roots = rest();
        if (!roots.empty()) {
            RegSetStr(L"ContentIndexRoots", roots);
            Ci478WatchSync(); V481UsnSync();   // 4.81.0 USN tail
            tip(L"Roots set: " + roots + L" — run :contentindex rebuild.");
        } else {
            std::wstring cur;
            for (auto& r : Ci477Roots()) { if (!cur.empty()) cur += L";"; cur += r; }
            tip(L"Roots: " + cur);
        }
        return;
    }
    if (word1() == L"docs" || word1() == L"archives" || word1() == L"watch") {
        std::wstring v = Lower(rest());
        if (v != L"on" && v != L"off") {
            tip(L"Usage: :contentindex docs on|off (pdf/Office, default on) · "
                L"archives on|off (zip/tar/gz/xz/cab/7z/rar entries, default off; "
                L"PPMd/Quantum/compressed-RAR skipped) · watch on|off (live watcher + USN tail, default on)");
            return;
        }
        const wchar_t* key = word1() == L"docs" ? L"ContentIndexDocsOn"
                             : word1() == L"archives" ? L"ContentIndexArchivesOn"
                                                      : L"ContentIndexWatchOn";
        RegSetDword(key, v == L"on" ? 1 : 0);
        if (word1() == L"watch") { Ci478WatchSync(); V481UsnSync(); }   // 4.81.0
        tip(word1() + L" " + v + L" — run :contentindex rebuild to apply to "
            L"already-indexed files.");
        return;
    }
    if (word1() == L"exts") {
        std::wstring v = rest();
        if (!v.empty()) {
            RegSetStr(L"ContentIndexExts", v);
            tip(L"Extra text extensions: " + v + L" — run :contentindex rebuild.");
        } else {
            std::wstring cur = RegGetStr(L"ContentIndexExts");
            tip(L"Extra text extensions: " + (cur.empty() ? std::wstring(L"(none)") : cur) +
                L" · set with :contentindex exts .xyz,.abc");
        }
        return;
    }
    if (word1() == L"cap") {
        std::wstring v = rest();
        if (!v.empty()) {
            int mb = _wtoi(v.c_str());
            if (mb < 0) mb = 0;
            RegSetDword(L"ContentIndexCapMB", (DWORD)mb);
            if (Ci477EnsureLoaded())
                g_ci477.SetSizeCapBytes((ULONGLONG)mb * 1024ULL * 1024ULL);
            tip(mb ? L"Index size cap: " + std::to_wstring(mb) +
                         L" MB (new docs refused past the cap; updates still run)."
                   : L"Index size cap off.");
        } else {
            DWORD mb = RegGetDword(L"ContentIndexCapMB", 0);
            tip(mb ? L"Index size cap: " + std::to_wstring(mb) + L" MB."
                   : L"No index size cap (:contentindex cap <MB>).");
        }
        return;
    }
    if (word1() == L"reconcile") {
        std::wstring v = rest();
        if (!v.empty()) {
            int minutes = _wtoi(v.c_str());
            if (minutes < 0) minutes = 0;
            RegSetDword(L"ContentIndexReconcileMinutes", (DWORD)minutes);
            tip(minutes ? L"Periodic reconcile every " + std::to_wstring(minutes) +
                              L" minute(s) per root."
                        : L"Periodic reconcile off (watcher only).");
        } else {
            tip(L"Reconcile every " +
                std::to_wstring(RegGetDword(L"ContentIndexReconcileMinutes", 30)) +
                L" minute(s) (:contentindex reconcile <minutes>, 0=off).");
        }
        return;
    }
    if (low == L"compact") {
        if (!Ci477EnsureLoaded()) { tip(L"Index not available."); return; }
        size_t dropped = g_ci477.Compact();
        Ci477Stats st = g_ci477.Stats();
        tip(L"Compacted: dropped " + std::to_wstring(dropped) +
            L" tombstone(s); " + std::to_wstring(st.docs) + L" docs, " +
            std::to_wstring(st.diskBytes / 1024) + L" KB on disk.");
        return;
    }
    bool on = RegGetDword(L"ContentIndexOn", 0) != 0;
    if (on && Ci477EnsureLoaded()) {
        Ci477Stats st = g_ci477.Stats();
        std::wstring roots;
        for (auto& r : Ci477Roots()) { if (!roots.empty()) roots += L"; "; roots += r; }
        tip(L"ON · " + Ci477GetStatus() + L" · " + std::to_wstring(st.docs) +
            L" docs / " + std::to_wstring(st.terms) + L" terms / " +
            std::to_wstring(st.tombstones) + L" tombstones · " +
            std::to_wstring(st.diskBytes / 1024) + L" KB disk, ~" +
            std::to_wstring(st.approxBytes / 1024) + L" KB RAM · " +
            Ci478WatchStatus() + L" · " + V481UsnStatus() + L" · docs " +
            (RegGetDword(L"ContentIndexDocsOn", 1) ? L"on" : L"off") +
            L", archives " +
            (RegGetDword(L"ContentIndexArchivesOn", 0) ? L"on" : L"off") +
            L" · roots: " + roots + L" · " + Ci477DirPath());
    } else {
        tip(L"OFF (opt-in). :contentindex on starts background indexing + live "
            L"watcher; content queries then merge instant index hits (term, "
            L"term*, ~term, \"phrase\") with the on-demand scan. "
            L"Subcommands: on|off|rebuild|status|roots|docs|archives|exts|"
            L"watch|reconcile|cap|compact.");
    }
}

// ------------------------------------------------- pending network results
static std::vector<UltraRow> g_net477Pending;
static CRITICAL_SECTION g_net477Cs;
static volatile LONG g_net477CsReady = 0;
static void Net477PushPending(std::vector<UltraRow> rows) {
    EnsureCsOnce(&g_net477CsReady, &g_net477Cs);
    EnterCriticalSection(&g_net477Cs);
    g_net477Pending = std::move(rows);
    LeaveCriticalSection(&g_net477Cs);
}
// -------------------------------------- 4.78.0 remotes + stale cache ----
// Registry: IndexRemotes (one remote per line, see Idx478RemotesSerialize).
// The 4.77 single remote (IndexRemoteHost/Port/Token/On) is migrated on
// first load. Last successful result JSON per host+query is cached under
// %LocalAppData%\StarDesktop\index-cache and served marked stale (with
// timestamp) when the host is unreachable.
static std::vector<Idx478Remote> Idx478LoadRemotes() {
    std::wstring text = RegGetStr(L"IndexRemotes");
    std::vector<Idx478Remote> remotes = Idx478RemotesParse(text);
    if (remotes.empty() && text.empty()) {
        std::wstring host = RegGetStr(L"IndexRemoteHost");
        if (!host.empty()) {
            Idx478Remote r;
            r.host = host;
            r.port = (int)RegGetDword(L"IndexRemotePort", 8975);
            r.token = RegGetStr(L"IndexRemoteToken");
            r.enabled = RegGetDword(L"IndexRemoteOn", 0) != 0;
            remotes.push_back(r);
        }
    }
    return remotes;
}
static void Idx478SaveRemotes(const std::vector<Idx478Remote>& remotes) {
    RegSetStr(L"IndexRemotes", Idx478RemotesSerialize(remotes));
}
static std::wstring Idx478CacheDir() {
    wchar_t lad[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, lad)))
        return L"";
    std::wstring d = std::wstring(lad) + L"\\StarDesktop";
    CreateDirectoryW(d.c_str(), nullptr);
    d += L"\\index-cache";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}
static std::wstring Idx478CachePath(const Idx478Remote& remote, bool content,
                                    const std::wstring& query) {
    std::wstring dir = Idx478CacheDir();
    if (dir.empty()) return L"";
    std::string key = StToUtf8(Lower(remote.host)) + ":" +
                      std::to_string(remote.port) + (content ? ":c:" : ":n:") +
                      StToUtf8(Lower(query));
    unsigned long long h = 1469598103934665603ULL;   // FNV-1a 64
    for (unsigned char c : key) { h ^= c; h *= 1099511628211ULL; }
    wchar_t name[64];
    swprintf_s(name, L"\\%016llx.cache", h);
    return dir + name;
}
static long long Idx478UnixNow() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULONGLONG v = ((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    return (long long)(v / 10000000ULL) - 11644473600LL;
}
static std::wstring Idx478StampLocal(long long unixSec) {
    ULONGLONG v = ((ULONGLONG)(unixSec + 11644473600LL)) * 10000000ULL;
    FILETIME ft = { (DWORD)(v & 0xFFFFFFFF), (DWORD)(v >> 32) };
    FILETIME local = {};
    SYSTEMTIME st = {};
    if (!FileTimeToLocalFileTime(&ft, &local) ||
        !FileTimeToSystemTime(&local, &st))
        return L"unknown time";
    wchar_t buf[64];
    swprintf_s(buf, L"%04d-%02d-%02d %02d:%02d", st.wYear, st.wMonth, st.wDay,
               st.wHour, st.wMinute);
    return buf;
}
static void Idx478CacheWrite(const Idx478Remote& remote, bool content,
                             const std::wstring& query,
                             const std::string& json) {
    std::wstring path = Idx478CachePath(remote, content, query);
    if (path.empty() || json.empty()) return;
    std::string framed = Idx478CacheFrame(Idx478UnixNow(), remote.host, json);
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(f, framed.data(), (DWORD)framed.size(), &written, nullptr);
    CloseHandle(f);
}
// Serve cached rows for an unreachable host, marked stale + timestamp.
static bool Idx478CacheRead(const Idx478Remote& remote, bool content,
                            const std::wstring& query,
                            std::vector<UltraRow>& out) {
    std::wstring path = Idx478CachePath(remote, content, query);
    if (path.empty()) return false;
    std::string framed;
    if (!ReadWholeFileCapped(path, framed, 16 * 1024 * 1024)) return false;
    long long ts = 0;
    std::wstring host;
    std::string json;
    if (!Idx478CacheUnframe(framed, ts, host, json)) return false;
    if (!Idx477RowsFromJson(json, out)) return false;
    std::wstring label = Idx478StaleLabel(
        remote.host, Idx478StampLocal(ts), Idx478UnixNow() - ts);
    for (UltraRow& r : out) {
        r.matchWhere = label;
        if (r.dir.rfind(L"[", 0) != 0)
            r.dir = L"[" + remote.host + L"] " + r.dir;
    }
    return true;
}
static size_t Repl482MergeSearch(const std::wstring&, bool,   // 4.82.0
    std::vector<UltraRow>&, size_t);
static std::wstring Repl482Command(const std::vector<std::wstring>&);
static void Repl482ServiceSync();
static thread_local bool g_ultra477InMerge = false;
static void Ultra477MergeExtras(const std::wstring& nameQ, const std::wstring& cq,
                                std::vector<UltraRow>& matched) {
    if (g_ultra477InMerge) return;
    g_ultra477InMerge = true;
    auto merge = [&](std::vector<UltraRow>& extra) {
        for (auto& r : extra) {
            bool dup = false;
            for (auto& m : matched)
                if (m.fullPath == r.fullPath && m.matchWhere == r.matchWhere) { dup = true; break; }
            if (!dup) matched.push_back(std::move(r));
        }
    };
    if (InterlockedCompareExchange(&g_net477CsReady, 0, 0) == 2) {
        std::vector<UltraRow> pend;
        EnterCriticalSection(&g_net477Cs);
        pend.swap(g_net477Pending);
        LeaveCriticalSection(&g_net477Cs);
        if (!pend.empty()) merge(pend);
    }
    if (!cq.empty() && RegGetDword(L"ContentIndexOn", 0) && Ci477EnsureLoaded()) {
        std::vector<UltraRow> hits;
        Ci477QueryOpts qo; qo.maxResults = 500;
        if (g_ci477.Query(cq, qo, hits)) {
            std::vector<UltraRow> live;
            for (auto& r : hits) {
                if (GetFileAttributesW(r.fullPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
                    g_ci477.Remove(r.fullPath);
                    continue;
                }
                if (r.matchWhere.empty()) r.matchWhere = L"content index";
                live.push_back(std::move(r));
            }
            merge(live);
        }
    }
    {   // 4.82.0 replicated rows (marked [host], stale-labelled)
        bool content = !Trim(cq).empty();
        std::wstring q = content ? Trim(cq) : Trim(nameQ);
        if (!q.empty()) {
            std::vector<UltraRow> repl;
            if (Repl482MergeSearch(q, content, repl, 200)) merge(repl);
        }
    }
    // 4.78.0 multi-host remotes: content query when present (shared
    // full-text), else name query. At most 4 enabled hosts, 2.5 s each;
    // unreachable hosts serve their stale cache, marked with timestamp.
    {
        bool content = !Trim(cq).empty();
        std::wstring q = content ? Trim(cq) : Trim(nameQ);
        if (!q.empty()) {
            std::vector<UltraRow> remoteAll;
            int queried = 0;
            for (const Idx478Remote& remote : Idx478LoadRemotes()) {
                if (!remote.enabled || queried >= 4) continue;
                ++queried;
                std::vector<UltraRow> rows;
                std::wstring status;
                std::string rawJson;
                Idx478RemoteOpts opts;
                opts.tls = remote.tls;
                opts.content = content;
                opts.pin = remote.pin;
                opts.rawJsonOut = &rawJson;
                bool ok = Idx478QueryRemote(remote.host, remote.port,
                                            remote.token, q, opts, rows,
                                            status, 2000);
                if (ok) {
                    Idx478CacheWrite(remote, content, q, rawJson);
                } else {
                    rows.clear();
                    if (!Idx478CacheRead(remote, content, q, rows))
                        continue;
                }
                // Dedupe across hosts by path (first host wins, rows are
                // marked [host]); local rows keep their own provenance.
                Idx478MergeDedupe(
                    remoteAll, rows,
                    [](const UltraRow& r) { return Lower(r.fullPath); });
            }
            if (!remoteAll.empty()) merge(remoteAll);
        }
    }
    g_ultra477InMerge = false;
}

// ------------------------------------------------------- FTP / WebDAV cmds
struct Net477Job {
    int kind = 0;
    Ftp477Config ftp;
    Dav477Config dav;
    std::wstring nameQ, contentQ, label;
};
static DWORD WINAPI Net477Thread(LPVOID p) {
    Net477Job* job = (Net477Job*)p;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    std::vector<UltraRow> rows;
    std::wstring status;
    bool ok = job->kind == 0
        ? Ftp477Search(job->ftp, job->nameQ, job->contentQ, rows, status, nullptr)
        : Dav477Search(job->dav, job->nameQ, job->contentQ, rows, status, nullptr);
    size_t n = rows.size();
    if (ok && n) Net477PushPending(std::move(rows));
    TipShow(job->label,
            ok ? (std::to_wstring(n) + L" result(s) — open :ultrasearch and search to see them merged. " + status)
               : (L"Failed: " + status),
            0, false, nullptr, 0, nullptr);
    delete job;
    return 0;
}
static void Net477RunAsync(Net477Job* job) {
    HANDLE th = CreateThread(nullptr, 0, Net477Thread, job, 0, nullptr);
    if (th) CloseHandle(th);
    else { delete job; TipShow(L"Search", L"Could not start worker thread.", 0, false, nullptr, 0, nullptr); }
}
static void Ftp477Command(const std::wstring& argRaw, bool forceTls) {
    std::wstring a = Trim(argRaw);
    auto tip = [](const std::wstring& t) { TipShow(L"FTP search", t, 0, false, nullptr, 0, nullptr); };
    if (a.empty() || Lower(a) == L"help") {
        tip(L"Usage: :ftpsearch [ftps://]host[:port][/root] [name query] [content:text] · "
            L"credentials: :ftpsearch user <name> / pass <password> (stored, never shown).");
        return;
    }
    std::wstring low = Lower(a);
    if (low.rfind(L"user ", 0) == 0) { RegSetStr(L"FtpUser", Trim(a.substr(5)).c_str()); tip(L"FTP user saved."); return; }
    if (low.rfind(L"pass ", 0) == 0) { RegSetStr(L"FtpPass", Trim(a.substr(5)).c_str()); tip(L"FTP password saved (not shown)."); return; }
    size_t sp = a.find(L' ');
    std::wstring target = sp == std::wstring::npos ? a : a.substr(0, sp);
    std::wstring rest = sp == std::wstring::npos ? L"" : Trim(a.substr(sp + 1));
    Net477Job* job = new Net477Job();
    job->kind = 0;
    job->label = L"FTP search";
    job->ftp.useTls = forceTls;
    std::wstring t = target;
    std::wstring tl = Lower(t);
    if (tl.rfind(L"ftps://", 0) == 0) { job->ftp.useTls = true; t = t.substr(7); }
    else if (tl.rfind(L"ftp://", 0) == 0) t = t.substr(6);
    size_t slash = t.find(L'/');
    std::wstring hostPort = slash == std::wstring::npos ? t : t.substr(0, slash);
    job->ftp.root = slash == std::wstring::npos ? L"/" : t.substr(slash);
    size_t colon = hostPort.rfind(L':');
    if (colon != std::wstring::npos) {
        job->ftp.host = hostPort.substr(0, colon);
        job->ftp.port = _wtoi(hostPort.substr(colon + 1).c_str());
        if (job->ftp.port <= 0) job->ftp.port = job->ftp.useTls ? 990 : 21;
        if (job->ftp.port == 990) job->ftp.implicitTls = true;
    } else {
        job->ftp.host = hostPort;
        job->ftp.port = 21;
    }
    job->ftp.user = RegGetStr(L"FtpUser");
    if (job->ftp.user.empty()) job->ftp.user = L"anonymous";
    job->ftp.pass = RegGetStr(L"FtpPass");
    size_t cp = Lower(rest).find(L"content:");
    if (cp != std::wstring::npos) {
        job->contentQ = Trim(rest.substr(cp + 8));
        job->nameQ = Trim(rest.substr(0, cp));
        job->ftp.contentSearch = !job->contentQ.empty();
    } else job->nameQ = rest;
    tip(L"Searching " + job->ftp.host + job->ftp.root + L" in the background…");
    Net477RunAsync(job);
}
static void GraphSearch478Command(const std::wstring& argRaw);   // 4.78.0, below
static void Dav477Command(const std::wstring& argRaw) {
    std::wstring a = Trim(argRaw);
    auto tip = [](const std::wstring& t) { TipShow(L"WebDAV search", t, 0, false, nullptr, 0, nullptr); };
    if (a.empty() || Lower(a) == L"help") {
        tip(L"Usage: :davsearch <https://host/library> [name query] [content:text] · "
            L"DASL SEARCH tried first, PROPFIND walk fallback. SharePoint/OneDrive: "
            L":davsearch auth [clientid] for OAuth device-code + :graphsearch. "
            L"Credentials: :davsearch user <name> / pass <password> / bearer <token>.");
        return;
    }
    std::wstring low = Lower(a);
    if (low == L"auth" || low.rfind(L"auth ", 0) == 0) {
        // 4.78.0: OAuth2 device-code sign-in (shared with :graphsearch).
        // The token's audience is Microsoft Graph, so SharePoint WebDAV
        // usually still needs app-password/Bearer; Graph search is the
        // supported SharePoint/OneDrive path after signing in.
        if (low.size() > 5) RegSetStr(L"GraphClientId", Trim(a.substr(5)));
        tip(L"Starting Microsoft device-code sign-in for Graph search "
            L"(SharePoint/OneDrive). WebDAV itself still uses user/pass/bearer.");
        GraphSearch478Command(L"auth");
        return;
    }
    if (low.rfind(L"user ", 0) == 0) { RegSetStr(L"DavUser", Trim(a.substr(5)).c_str()); tip(L"WebDAV user saved."); return; }
    if (low.rfind(L"pass ", 0) == 0) { RegSetStr(L"DavPass", Trim(a.substr(5)).c_str()); tip(L"WebDAV password saved (not shown)."); return; }
    if (low.rfind(L"bearer ", 0) == 0) { RegSetStr(L"DavBearer", Trim(a.substr(7)).c_str()); tip(L"Bearer token saved (not shown)."); return; }
    size_t sp = a.find(L' ');
    Net477Job* job = new Net477Job();
    job->kind = 1;
    job->label = L"WebDAV search";
    job->dav.url = sp == std::wstring::npos ? a : a.substr(0, sp);
    std::wstring rest = sp == std::wstring::npos ? L"" : Trim(a.substr(sp + 1));
    size_t cp = Lower(rest).find(L"content:");
    if (cp != std::wstring::npos) {
        job->contentQ = Trim(rest.substr(cp + 8));
        job->nameQ = Trim(rest.substr(0, cp));
        job->dav.contentSearch = !job->contentQ.empty();
    } else job->nameQ = rest;
    job->dav.user = RegGetStr(L"DavUser");
    job->dav.pass = RegGetStr(L"DavPass");
    job->dav.bearer = RegGetStr(L"DavBearer");
    tip(L"Searching " + job->dav.url + L" in the background…");
    Net477RunAsync(job);
}

// -------------------------------------------------------- central index cmd
static bool Idx477ProviderLocal(const std::wstring& query, std::vector<UltraRow>& out) {
    UltraSearchOpts opts;
    UltraResult r = UltraSearchRun2(query, L"", opts, 0);
    out = std::move(r.rows);
    if (out.size() > 500) out.resize(500);
    return true;
}
// -------------------------------------- 4.78.0 central index server ----
// Plain HTTP listener: Idx477ServerStart (feat_v477_net.h). TLS listener
// here, because the Schannel server helpers (Ab477Tls*) are declared in
// feat_v477_airbridge.h, included after feat_v477_net.h but before this
// file. TLS uses the same self-signed cert as AirBridge HTTPS (fingerprint
// shown in status/admin; remotes can pin it). Default TLS port 8977
// (8976 is AirBridge HTTPS). Both listeners share Idx478HandleConnection:
// token auth + private-IP only on either. Settings: IndexServerTlsOn,
// IndexServerTlsPort, IndexServerTlsOnly, IndexServerContentOn.
static volatile LONG g_idx478TlsRunning = 0;
static SOCKET g_idx478TlsListen = INVALID_SOCKET;
static HANDLE g_idx478TlsThread = nullptr;
struct Idx478TlsConn { SOCKET s; std::string ip; };
static DWORD WINAPI Idx478TlsConnThread(LPVOID param) {
    Idx478TlsConn* conn = (Idx478TlsConn*)param;
    SOCKET s = conn->s;
    std::string ip = conn->ip;
    delete conn;
    DWORD to = 10000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof(to));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&to, sizeof(to));
    Ab477TlsCtx* tls = new Ab477TlsCtx();
    tls->s = s;
    std::string leftover;
    if (!Ab477TlsAccept(tls, "", leftover)) {
        Ab477TlsClose(tls);
        closesocket(s);
        return 0;
    }
    tls->cipher = leftover;
    Idx478HandleConnection(
        [tls](char* buf, int cap) { return Ab477TlsRecv(tls, buf, cap); },
        [tls](const char* data, size_t len) {
            return Ab477TlsSend(tls, data, len);
        },
        ip, true);
    Ab477TlsClose(tls);
    closesocket(s);
    return 0;
}
static DWORD WINAPI Idx478TlsServerThread(LPVOID) {
    while (InterlockedCompareExchange(&g_idx478TlsRunning, 0, 0)) {
        SOCKET ls = g_idx478TlsListen;
        if (ls == INVALID_SOCKET) break;
        fd_set rf;
        FD_ZERO(&rf);
        FD_SET(ls, &rf);
        timeval tv = { 1, 0 };
        if (select(0, &rf, nullptr, nullptr, &tv) <= 0) continue;
        sockaddr_in from = {};
        int flen = sizeof(from);
        SOCKET cs = accept(ls, (sockaddr*)&from, &flen);
        if (cs == INVALID_SOCKET) continue;
        char ipbuf[64] = {};
        inet_ntop(AF_INET, &from.sin_addr, ipbuf, sizeof(ipbuf));
        if (!Net477IsPrivateIp(ipbuf)) { closesocket(cs); continue; }
        auto* conn = new Idx478TlsConn{ cs, ipbuf };
        HANDLE th = CreateThread(nullptr, 0, Idx478TlsConnThread, conn, 0,
                                 nullptr);
        if (th) CloseHandle(th);
        else { closesocket(cs); delete conn; }
    }
    return 0;
}
static bool Idx478TlsStart(int port, std::wstring& status) {
    if (InterlockedCompareExchange(&g_idx478TlsRunning, 0, 0)) return true;
    if (!Ab477EnsureCred()) {
        status = L"TLS certificate unavailable: " + g_ab477HttpsErr;
        return false;
    }
    if (!Net477WsaEnsure()) { status = L"Winsock unavailable"; return false; }
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) { status = L"TLS socket failed"; return false; }
    int opt = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons((u_short)port);
    if (bind(ls, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR ||
        listen(ls, 16) == SOCKET_ERROR) {
        closesocket(ls);
        status = L"Could not bind TLS port " + std::to_wstring(port) +
                 L" (in use?)";
        return false;
    }
    g_idx478TlsListen = ls;
    InterlockedExchange(&g_idx478TlsRunning, 1);
    g_idx478TlsThread =
        CreateThread(nullptr, 0, Idx478TlsServerThread, nullptr, 0, nullptr);
    if (!g_idx478TlsThread) {
        InterlockedExchange(&g_idx478TlsRunning, 0);
        closesocket(ls);
        g_idx478TlsListen = INVALID_SOCKET;
        status = L"TLS thread failed";
        return false;
    }
    return true;
}
static void Idx478TlsStop() {
    InterlockedExchange(&g_idx478TlsRunning, 0);
    if (g_idx478TlsListen != INVALID_SOCKET) {
        closesocket(g_idx478TlsListen);
        g_idx478TlsListen = INVALID_SOCKET;
    }
    if (g_idx478TlsThread) {
        WaitForSingleObject(g_idx478TlsThread, 3000);
        CloseHandle(g_idx478TlsThread);
        g_idx478TlsThread = nullptr;
    }
}
// Shared full-text provider: answers from this PC's content index.
static bool Idx478ContentProviderLocal(const std::wstring& query,
                                       std::vector<UltraRow>& out) {
    if (!RegGetDword(L"ContentIndexOn", 0) || !Ci477EnsureLoaded())
        return false;
    Ci477QueryOpts qo;
    qo.maxResults = 500;
    if (!g_ci477.Query(query, qo, out)) return false;
    std::vector<UltraRow> live;
    for (auto& r : out) {
        if (GetFileAttributesW(r.fullPath.c_str()) == INVALID_FILE_ATTRIBUTES)
            continue;
        r.matchWhere = L"Content index";
        live.push_back(std::move(r));
    }
    out = std::move(live);
    return true;
}
// Rotate: fresh 192-bit token from the OS RNG, persisted + swapped live.
// Returns "" (refused) when no RNG is available -- never a weak token.
static std::wstring Idx478RotateToken() {
    unsigned char bytes[24] = {};
    typedef BOOLEAN(WINAPI * RtlGenRandomFn)(void*, ULONG);
    HMODULE advapi = LoadLibraryW(L"advapi32.dll");
    RtlGenRandomFn gen = advapi ? (RtlGenRandomFn)GetProcAddress(
                                      advapi, "SystemFunction036")
                                : nullptr;
    if (!gen || !gen(bytes, sizeof(bytes))) return L"";
    std::wstring fresh = Idx478TokenFromBytes(bytes, sizeof(bytes));
    if (!Idx478TokenLooksValid(fresh)) return L"";
    RegSetStr(L"IndexServerToken", fresh);
    Idx478ServerSetToken(fresh);
    return fresh;
}
// Bring listeners/providers in line with settings. Returns a status line.
static std::wstring Idx478ServerSync() {
    Idx478SetRotateCallback(Idx478RotateToken);
    bool contentOn = RegGetDword(L"IndexServerContentOn", 0) &&
                     RegGetDword(L"ContentIndexOn", 0);
    Idx478SetContentProvider(contentOn ? Idx478ContentProviderLocal
                                       : Index477Provider());
    if (!RegGetDword(L"IndexServerOn", 0)) {
        Idx477ServerStop();
        Idx478TlsStop();
        return L"off";
    }
    std::wstring token = RegGetStr(L"IndexServerToken");
    if (token.empty()) return L"no token set";
    std::wstring notes;
    bool tlsOnly = RegGetDword(L"IndexServerTlsOnly", 0) != 0;
    int plainPort = (int)RegGetDword(L"IndexServerPort", 8975);
    if (tlsOnly) {
        Idx477ServerStop();
        // Keep the token/provider state for the TLS handler: restart the
        // plain server state without a listener is not possible, so seed
        // the shared state directly.
        Idx478ServerSetToken(token);
        Idx477EnsureCs();
        EnterCriticalSection(&g_idx477Cs);
        g_idx477Provider = Idx477ProviderLocal;
        g_idx477Port = plainPort;
        LeaveCriticalSection(&g_idx477Cs);
    } else if (!Idx477ServerRunning()) {
        if (!Idx477ServerStart(plainPort, token, Idx477ProviderLocal))
            notes += L"plain port " + std::to_wstring(plainPort) +
                     L" unavailable; ";
    }
    int tlsPort = (int)RegGetDword(L"IndexServerTlsPort", 8977);
    if (RegGetDword(L"IndexServerTlsOn", 0) || tlsOnly) {
        std::wstring tlsStatus;
        if (Idx478TlsStart(tlsPort, tlsStatus)) {
            if (g_ab477Fingerprint.empty()) Ab477EnsureCert();
            Idx478SetTlsInfo(tlsPort, g_ab477Fingerprint);
        } else notes += tlsStatus + L"; ";
    } else {
        Idx478TlsStop();
        Idx478SetTlsInfo(0, L"");
    }
    std::wstring s = L"serving";
    if (!tlsOnly) s += L" plain :" + std::to_wstring(plainPort);
    if (InterlockedCompareExchange(&g_idx478TlsRunning, 0, 0))
        s += L" TLS :" + std::to_wstring(tlsPort);
    if (contentOn) s += L", shared full-text ON";
    if (!notes.empty()) s += L" (" + notes + L")";
    return s;
}
static void IndexServer477Command(const std::wstring& argRaw) {
    std::wstring a = Trim(argRaw);
    std::wstring low = Lower(a);
    auto tip = [](const std::wstring& t) { TipShow(L"Central index", t, 0, false, nullptr, 0, nullptr); };
    auto words = [&]() {
        std::vector<std::wstring> parts;
        size_t at = 0;
        while (at < a.size()) {
            size_t sp = a.find(L' ', at);
            if (sp == std::wstring::npos) sp = a.size();
            if (sp > at) parts.push_back(a.substr(at, sp - at));
            at = sp + 1;
        }
        return parts;
    };
    std::vector<std::wstring> w = words();
    std::wstring w0 = w.empty() ? L"" : Lower(w[0]);
    if (low == L"on") {
        std::wstring token = RegGetStr(L"IndexServerToken");
        if (token.empty()) {
            tip(L"Set a token first: :indexserver token <secret> (required; LAN-only).");
            return;
        }
        RegSetDword(L"IndexServerOn", 1);
        tip(L"Central index " + Idx478ServerSync() +
            L" (token auth, private-IP only). Other StarDesktop: "
            L":indexserver remotes add <this-host> <token> [tls].");
        return;
    }
    if (low == L"off") {
        RegSetDword(L"IndexServerOn", 0);
        Idx478ServerSync();
        tip(L"Index server off (plain + TLS listeners stopped).");
        return;
    }
    if (w0 == L"token" && w.size() >= 2) {
        RegSetStr(L"IndexServerToken", w[1]);
        Idx478ServerSetToken(w[1]);
        tip(L"Server token saved (not shown) and applied live.");
        return;
    }
    if (low == L"rotate") {
        std::wstring fresh = Idx478RotateToken();
        if (fresh.empty()) {
            tip(L"Token rotation refused: OS RNG unavailable.");
            return;
        }
        tip(L"Token rotated. New token (shown once): " + fresh +
            L" — update every remote (:indexserver remotes add ...).");
        return;
    }
    if (w0 == L"tls" && w.size() >= 2) {
        std::wstring v = Lower(w[1]);
        if (v == L"on" || v == L"only") {
            if (w.size() >= 3) {
                int port = _wtoi(w[2].c_str());
                if (port > 0) RegSetDword(L"IndexServerTlsPort", (DWORD)port);
            }
            RegSetDword(L"IndexServerTlsOn", 1);
            RegSetDword(L"IndexServerTlsOnly", v == L"only" ? 1 : 0);
            if (RegGetDword(L"IndexServerOn", 0))
                tip(L"Central index " + Idx478ServerSync() +
                    L". Self-signed cert SHA-1: " + g_ab477Fingerprint +
                    L" (remotes may pin it: remotes add <host> <token> tls pin <fp>).");
            else
                tip(L"TLS " + v + L" saved; starts with :indexserver on. "
                    L"Default TLS port 8977.");
            return;
        }
        if (v == L"off") {
            RegSetDword(L"IndexServerTlsOn", 0);
            RegSetDword(L"IndexServerTlsOnly", 0);
            Idx478ServerSync();
            tip(L"TLS listener off (plain HTTP remains if server is on).");
            return;
        }
    }
    if (w0 == L"content" && w.size() >= 2) {
        std::wstring v = Lower(w[1]);
        if (v == L"on" || v == L"off") {
            RegSetDword(L"IndexServerContentOn", v == L"on" ? 1 : 0);
            Idx478ServerSync();
            tip(v == L"on"
                    ? (RegGetDword(L"ContentIndexOn", 0)
                           ? L"Shared full-text ON: remotes' content queries "
                             L"search this PC's content index."
                           : L"Shared full-text saved ON, but the content "
                             L"index is off (:contentindex on) — remotes get "
                             L"an explicit not-enabled reply until then.")
                    : L"Shared full-text OFF (remotes get not-enabled).");
            return;
        }
    }
    if (w0 == L"admin") {
        int port = RegGetDword(L"IndexServerTlsOn", 0)
                       ? (int)RegGetDword(L"IndexServerTlsPort", 8977)
                       : (int)RegGetDword(L"IndexServerPort", 8975);
        std::wstring scheme = RegGetDword(L"IndexServerTlsOn", 0)
                                  ? L"https://" : L"http://";
        tip(L"Admin page: " + scheme + DropGetLanIp() + L":" +
            std::to_wstring(port) +
            L"/admin?token=<your-token> (clients seen + token rotation; "
            L"LAN + token required).");
        return;
    }
    if (w0 == L"users") { tip(Idx481UsersCommand(w)); return; }   // 4.81.0 user accounts
    if (w0 == L"repl") { tip(Repl482Command(w)); return; }   // 4.82.0 replication
    if (w0 == L"remotes" || w0 == L"remote") {
        std::vector<Idx478Remote> remotes = Idx478LoadRemotes();
        std::wstring sub = w.size() >= 2 ? Lower(w[1]) : L"list";
        if (w0 == L"remote" && sub == L"off") {
            for (auto& r : remotes) r.enabled = false;
            Idx478SaveRemotes(remotes);
            RegSetDword(L"IndexRemoteOn", 0);
            tip(L"Remote index merging OFF (all remotes disabled).");
            return;
        }
        // Legacy form: :indexserver remote <host> [port] <token>
        if (w0 == L"remote" && sub != L"add" && sub != L"list" &&
            sub != L"remove" && sub != L"enable" && sub != L"disable") {
            w.insert(w.begin() + 1, L"add");
            sub = L"add";
        }
        if (sub == L"add") {
            // remotes add <host> [port] <token> [tls] [pin <fingerprint>]
            if (w.size() < 4) {
                tip(L"Usage: :indexserver remotes add <host> [port] <token> "
                    L"[tls] [pin <sha1-fingerprint>]");
                return;
            }
            Idx478Remote r;
            r.host = w[2];
            size_t at = 3;
            // Optional numeric port before the token.
            if (w.size() >= 5 && w[3].find_first_not_of(L"0123456789") ==
                                     std::wstring::npos) {
                r.port = _wtoi(w[3].c_str());
                at = 4;
            }
            if (at >= w.size()) { tip(L"Missing token."); return; }
            r.token = w[at++];
            for (; at < w.size(); ++at) {
                std::wstring v = Lower(w[at]);
                if (v == L"tls") r.tls = true;
                else if (v == L"pin" && at + 1 < w.size()) r.pin = w[++at];
            }
            if (r.port <= 0) r.port = r.tls ? 8977 : 8975;
            bool replaced = false;
            for (auto& old : remotes) {
                if (Lower(old.host) == Lower(r.host) && old.port == r.port) {
                    old = r;
                    replaced = true;
                }
            }
            if (!replaced) remotes.push_back(r);
            Idx478SaveRemotes(remotes);
            tip(L"Remote " + r.host + L":" + std::to_wstring(r.port) +
                (r.tls ? L" (TLS" : L" (plain") +
                (r.pin.empty() ? L")" : L", pinned)") +
                L" will merge into UltraSearch (marked [" + r.host +
                L"]; stale cache served if unreachable).");
            return;
        }
        if (sub == L"remove" && w.size() >= 3) {
            size_t before = remotes.size();
            remotes.erase(std::remove_if(remotes.begin(), remotes.end(),
                                         [&](const Idx478Remote& r) {
                                             return Lower(r.host) ==
                                                    Lower(w[2]);
                                         }),
                          remotes.end());
            Idx478SaveRemotes(remotes);
            tip(remotes.size() < before
                    ? L"Remote " + w[2] + L" removed."
                    : L"No remote named " + w[2] + L".");
            return;
        }
        if ((sub == L"enable" || sub == L"disable") && w.size() >= 3) {
            bool found = false;
            for (auto& r : remotes)
                if (Lower(r.host) == Lower(w[2])) {
                    r.enabled = sub == L"enable";
                    found = true;
                }
            Idx478SaveRemotes(remotes);
            tip(found ? L"Remote " + w[2] + L" " + sub + L"d."
                      : L"No remote named " + w[2] + L".");
            return;
        }
        // list
        if (remotes.empty()) {
            tip(L"No remotes. Add one: :indexserver remotes add <host> "
                L"[port] <token> [tls] [pin <fp>]");
            return;
        }
        std::wstring list;
        for (const auto& r : remotes) {
            if (!list.empty()) list += L" · ";
            list += r.host + L":" + std::to_wstring(r.port) +
                    (r.tls ? L" tls" : L" plain") +
                    (r.enabled ? L" on" : L" OFF") +
                    (r.pin.empty() ? L"" : L" pinned");
        }
        tip(L"Remotes: " + list);
        return;
    }
    {
        std::vector<Idx478Remote> remotes = Idx478LoadRemotes();
        size_t enabled = 0;
        for (auto& r : remotes) if (r.enabled) ++enabled;
        tip(std::wstring(L"Server ") +
            (RegGetDword(L"IndexServerOn", 0)
                 ? L"ON (" + Idx478ServerSync() + L")"
                 : L"OFF") +
            L" · TLS " +
            (RegGetDword(L"IndexServerTlsOn", 0)
                 ? L"on :" + std::to_wstring(
                       RegGetDword(L"IndexServerTlsPort", 8977)) +
                       (RegGetDword(L"IndexServerTlsOnly", 0) ? L" only" : L"")
                 : L"off") +
            L" · shared full-text " +
            (Idx478ContentEnabled() ? L"ON" : L"off") + L" · remotes " +
            std::to_wstring(enabled) + L"/" + std::to_wstring(remotes.size()) +
            L" enabled · :indexserver on|off|token <secret>|rotate|"
            L"tls on|only|off [port]|content on|off|admin|"
            L"remotes add|remove|enable|disable|list|users|"
            L"repl on|off|status|sync|peer|token");
    }
}
static void Index477MaybeAutostart() {
    Repl482ServiceSync();   // 4.82.0 no-op unless ReplOn + peers
    if (RegGetDword(L"IndexServerOn", 0)) Idx478ServerSync();
    if (RegGetDword(L"ContentIndexOn", 0)) {
        Ci477StartIndexing();
        Ci478WatchSync(); V481UsnSync();   // 4.81.0 USN tail
    }
}

// -------------------------------------- 4.78.0 Graph / OAuth2 device ----
// Settings: GraphClientId (the user's own Azure public-client app id --
// NO hardcoded secret; device-code flow needs none), GraphTenant
// (default "common"), GraphScope, GraphTokens478 (DPAPI-protected JSON:
// access + refresh + expiry; "plain:" labelled fallback only if DPAPI is
// unavailable). Tenant limits: delegated Files.Read.All / Sites.Read.All,
// admin consent may be required, conditional access can block device-code
// sign-in. Stated in :graphsearch help as well.
static const wchar_t* kGraph478DefaultScope =
    L"openid offline_access Files.Read.All Sites.Read.All";
struct Net478DataBlob { DWORD cbData; BYTE* pbData; };
static bool Net478Dpapi(bool protect, const std::string& in, std::string& out) {
    typedef BOOL(WINAPI * CryptFn)(Net478DataBlob*, LPCWSTR, Net478DataBlob*,
                                   void*, void*, DWORD, Net478DataBlob*);
    HMODULE crypt32 = LoadLibraryW(L"crypt32.dll");
    CryptFn fn = crypt32 ? (CryptFn)GetProcAddress(
                               crypt32, protect ? "CryptProtectData"
                                                : "CryptUnprotectData")
                         : nullptr;
    if (!fn) return false;
    std::string entropy = "StarDesktop Graph tokens v1";
    Net478DataBlob inBlob = { (DWORD)in.size(), (BYTE*)in.data() };
    Net478DataBlob entBlob = { (DWORD)entropy.size(), (BYTE*)entropy.data() };
    Net478DataBlob outBlob = {};
    // CRYPTPROTECT_UI_FORBIDDEN = 1
    if (!fn(&inBlob, L"StarDesktop Graph", &entBlob, nullptr, nullptr, 1,
            &outBlob))
        return false;
    out.assign((const char*)outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);
    return true;
}
static std::string Net478Base64Decode(const std::string& in) {
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    std::string out;
    int acc = 0, bits = 0;
    for (char c : in) {
        if (c == '=') break;
        int v = val(c);
        if (v < 0) continue;
        acc = (acc << 6) | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += (char)((acc >> bits) & 0xFF);
        }
    }
    return out;
}
struct Graph478StoredTokens {
    std::wstring access, refresh;
    long long expiresUnix = 0;
    bool dpapi = false;
    bool present = false;
};
static bool Graph478SaveTokens(const OAuth478Tokens& tokens,
                               const std::wstring& keepRefresh) {
    long long expires = Idx478UnixNow() + tokens.expiresInSec - 60;
    std::wstring refresh = tokens.refreshToken.empty() ? keepRefresh
                                                       : tokens.refreshToken;
    std::string json = "{\"access\":\"" + Json478Escape(tokens.accessToken) +
                       "\",\"refresh\":\"" + Json478Escape(refresh) +
                       "\",\"expires\":" + std::to_string(expires) + "}";
    std::string blob;
    bool dpapi = Net478Dpapi(true, json, blob);
    if (!dpapi) blob = json;   // labelled fallback below
    RegSetStr(L"GraphTokens478",
              std::wstring(dpapi ? L"dpapi:" : L"plain:") +
                  Net477DecodeRemote(Net477Base64(blob)));
    return dpapi;
}
static Graph478StoredTokens Graph478LoadTokens() {
    Graph478StoredTokens t;
    std::wstring stored = RegGetStr(L"GraphTokens478");
    if (stored.empty()) return t;
    std::string json;
    if (stored.rfind(L"dpapi:", 0) == 0) {
        t.dpapi = true;
        std::string blob = Net478Base64Decode(StToUtf8(stored.substr(6)));
        if (!Net478Dpapi(false, blob, json)) return t;
    } else if (stored.rfind(L"plain:", 0) == 0) {
        json = Net478Base64Decode(StToUtf8(stored.substr(6)));
    } else return t;
    Json478 root;
    if (!Json478Parse(json, root)) return t;
    t.access = root.GetStr("access");
    t.refresh = root.GetStr("refresh");
    t.expiresUnix = (long long)root.GetNum("expires", 0);
    t.present = !t.access.empty() || !t.refresh.empty();
    return t;
}
static std::wstring Graph478ClientId() { return RegGetStr(L"GraphClientId"); }
static std::wstring Graph478Tenant() {
    std::wstring t = RegGetStr(L"GraphTenant");
    return t.empty() ? L"common" : t;
}
static std::wstring Graph478Scope() {
    std::wstring s = RegGetStr(L"GraphScope");
    return s.empty() ? std::wstring(kGraph478DefaultScope) : s;
}
// Blocking (worker thread): valid access token, refreshing when expired.
static bool Graph478EnsureAccessToken(std::wstring& accessOut,
                                      std::wstring& status) {
    Graph478StoredTokens t = Graph478LoadTokens();
    if (!t.present) {
        status = L"Not signed in — run :graphsearch auth first "
                 L"(client id: :graphsearch clientid <id>).";
        return false;
    }
    if (!t.access.empty() && Idx478UnixNow() < t.expiresUnix) {
        accessOut = t.access;
        return true;
    }
    if (t.refresh.empty() || Graph478ClientId().empty()) {
        status = L"Graph token expired and cannot refresh — "
                 L":graphsearch auth again.";
        return false;
    }
    OAuth478Tokens fresh;
    if (!OAuth478RefreshToken(Graph478ClientId(), Graph478Tenant(), t.refresh,
                              Graph478Scope(), fresh, status))
        return false;
    Graph478SaveTokens(fresh, t.refresh);
    accessOut = fresh.accessToken;
    return true;
}
static volatile LONG g_graph478AuthCancel = 0;
static DWORD WINAPI Graph478AuthThread(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    auto tip = [](const std::wstring& t) {
        TipShow(L"Microsoft sign-in", t, 0, false, nullptr, 0, nullptr);
    };
    std::wstring clientId = Graph478ClientId();
    OAuth478DeviceCode dc;
    std::wstring status;
    if (!OAuth478RequestDeviceCode(clientId, Graph478Tenant(),
                                   Graph478Scope(), dc, status)) {
        tip(status);
        return 0;
    }
    std::wstring uri = dc.verificationUri.empty()
                           ? L"https://microsoft.com/devicelogin"
                           : dc.verificationUri;
    tip(L"Enter code " + dc.userCode + L" at " + uri +
        L" (browser opening). Waiting for sign-in…");
    ShellExecuteW(nullptr, L"open", uri.c_str(), nullptr, nullptr,
                  SW_SHOWNORMAL);
    int interval = dc.intervalSec;
    ULONGLONG deadline = GetTickCount64() +
                         (ULONGLONG)(dc.expiresInSec > 0 ? dc.expiresInSec
                                                          : 900) * 1000ULL;
    while (GetTickCount64() < deadline &&
           !InterlockedCompareExchange(&g_graph478AuthCancel, 0, 0)) {
        Sleep((DWORD)interval * 1000);
        OAuth478Tokens tokens;
        if (OAuth478PollToken(clientId, Graph478Tenant(), dc.deviceCode,
                              tokens, status)) {
            bool dpapi = Graph478SaveTokens(tokens, L"");
            tip(L"Signed in. Tokens stored " +
                std::wstring(dpapi ? L"DPAPI-protected." 
                                   : L"PLAIN (DPAPI unavailable — labelled "
                                     L"in the registry).") +
                L" Try :graphsearch <query> [content:text].");
            return 0;
        }
        if (tokens.slowDown) { interval += 5; continue; }
        if (!tokens.pending) { tip(status); return 0; }
    }
    tip(L"Sign-in timed out or was cancelled — run :graphsearch auth again.");
    return 0;
}
static void Graph478StartAuth() {
    if (Graph478ClientId().empty()) {
        TipShow(L"Microsoft sign-in",
                L"Set your Azure app (public client) id first: "
                L":graphsearch clientid <id>. No secret is needed or stored; "
                L"the app needs delegated Files.Read.All/Sites.Read.All and "
                L"public-client flows enabled. Admin consent may be required "
                L"by your tenant.",
                0, false, nullptr, 0, nullptr);
        return;
    }
    InterlockedExchange(&g_graph478AuthCancel, 1);
    Sleep(50);
    InterlockedExchange(&g_graph478AuthCancel, 0);
    HANDLE th = CreateThread(nullptr, 0, Graph478AuthThread, nullptr, 0,
                             nullptr);
    if (th) CloseHandle(th);
}
struct Graph478Job {
    std::wstring nameQ, contentQ;
};
static ULONGLONG Graph478ParseIso(const std::wstring& s) {
    return Dav477ParseHttpDate(s);
}
static DWORD WINAPI Graph478SearchThread(LPVOID param) {
    Graph478Job* job = (Graph478Job*)param;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    auto tip = [](const std::wstring& t) {
        TipShow(L"Graph search", t, 0, false, nullptr, 0, nullptr);
    };
    std::wstring access, status;
    if (!Graph478EnsureAccessToken(access, status)) {
        tip(status);
        delete job;
        return 0;
    }
    // KQL-ish query string: name terms + content term (Graph searches
    // content server-side; the download grep below verifies/snippets).
    std::wstring kql = Trim(job->nameQ);
    if (!Trim(job->contentQ).empty()) {
        if (!kql.empty()) kql += L" ";
        kql += Trim(job->contentQ);
    }
    if (kql.empty()) kql = L"*";
    std::vector<Graph478Hit> hits;
    if (!Graph478Search(access, kql, 100, hits, status)) {
        tip(status);
        delete job;
        return 0;
    }
    std::vector<UltraRow> rows;
    int grepped = 0, errors = 0;
    bool wantContent = !Trim(job->contentQ).empty();
    for (const Graph478Hit& h : hits) {
        UltraRow row;
        row.name = h.name;
        row.dir = h.parentPath.empty() ? L"OneDrive/SharePoint" : h.parentPath;
        row.fullPath = h.webUrl.empty() ? h.name : h.webUrl;
        row.ext = h.isDir ? L"" : Net477ExtOf(h.name);
        row.size = h.size;
        row.mtime = Graph478ParseIso(h.lastModified);
        row.attrs = h.isDir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
        row.isDir = h.isDir;
        row.statLoaded = true;
        row.snippet = h.summary;
        row.matchWhere = L"Graph";
        if (wantContent && !h.isDir && !h.downloadUrl.empty() &&
            Net477TextLike(h.name) && h.size <= 8ULL * 1024 * 1024) {
            UltraGrepOpts go;
            GrepSink sink(job->contentQ, go, false);
            std::wstring dlStatus;
            ++grepped;
            if (Graph478GrepDownload(h.downloadUrl, sink, 8ULL * 1024 * 1024,
                                     dlStatus)) {
                if (!sink.Found()) continue;   // server hit, grep disagrees
                row.matchLine = sink.Line();
                row.snippet = sink.Snippet();
                row.matchWhere = L"Graph content";
            } else {
                ++errors;   // keep the server hit, labelled Graph
            }
        }
        rows.push_back(row);
    }
    size_t n = rows.size();
    if (n) Net477PushPending(std::move(rows));
    tip(std::to_wstring(n) +
        L" result(s) — open :ultrasearch and search to see them merged. " +
        status +
        (wantContent ? L", " + std::to_wstring(grepped) + L" downloaded+grepped"
                     : L"") +
        (errors ? L", " + std::to_wstring(errors) + L" download error(s)"
                : L""));
    delete job;
    return 0;
}
// :graphsearch handler. Parent wiring (main.cpp): command table entry
// { L"graphsearch", L"[query] [content:text] | auth | clientid <id> |
//   tenant <t> | status | signout", L"Microsoft Graph (OneDrive/SharePoint)
//   search via OAuth device code", LC_ACT }, alias graph/onedrive ->
// graphsearch, dispatch GraphSearch478Command(a).
static void GraphSearch478Command(const std::wstring& argRaw) {
    std::wstring a = Trim(argRaw);
    std::wstring low = Lower(a);
    auto tip = [](const std::wstring& t) { TipShow(L"Graph search", t, 0, false, nullptr, 0, nullptr); };
    if (a.empty() || low == L"help") {
        tip(L"Usage: :graphsearch <query> [content:text] · auth (device-code "
            L"sign-in at microsoft.com/devicelogin) · clientid <azure-app-id> · "
            L"tenant <tenant|common> · status · signout. Needs your own Azure "
            L"public-client app with delegated Files.Read.All/Sites.Read.All; "
            L"admin consent may be required and conditional access can block "
            L"device-code sign-in. No secret is stored; tokens are DPAPI-"
            L"protected.");
        return;
    }
    if (low == L"auth browser" || low == L"login browser" ||
        low == L"login") { Graph481StartAuthBrowser(); return; }   // 4.81.0 PKCE
    if (low == L"login device") { Graph478StartAuth(); return; }
    if (low == L"auth") { Graph478StartAuth(); return; }
    if (low.rfind(L"clientid ", 0) == 0) {
        RegSetStr(L"GraphClientId", Trim(a.substr(9)));
        tip(L"Graph client id saved. Run :graphsearch auth.");
        return;
    }
    if (low.rfind(L"tenant ", 0) == 0) {
        RegSetStr(L"GraphTenant", Trim(a.substr(7)));
        tip(L"Graph tenant: " + Graph478Tenant());
        return;
    }
    if (low == L"signout") {
        RegSetStr(L"GraphTokens478", L"");
        InterlockedExchange(&g_graph478AuthCancel, 1);
        tip(L"Graph tokens deleted.");
        return;
    }
    if (low == L"status") {
        Graph478StoredTokens t = Graph478LoadTokens();
        tip(L"Client id " +
            (Graph478ClientId().empty() ? std::wstring(L"(not set)")
                                        : L"set") +
            L" · tenant " + Graph478Tenant() + L" · tokens " +
            (t.present ? (t.dpapi ? L"stored (DPAPI)" : L"stored (PLAIN)")
                       : L"none") +
            (t.present && Idx478UnixNow() < t.expiresUnix
                 ? L", access token valid"
                 : t.present ? L", access token expired (refresh on use)"
                             : L""));
        return;
    }
    auto* job = new Graph478Job();
    size_t cp = low.find(L"content:");
    if (cp != std::wstring::npos) {
        job->contentQ = Trim(a.substr(cp + 8));
        job->nameQ = Trim(a.substr(0, cp));
    } else job->nameQ = a;
    tip(L"Searching OneDrive/SharePoint via Graph in the background…");
    HANDLE th = CreateThread(nullptr, 0, Graph478SearchThread, job, 0,
                             nullptr);
    if (th) CloseHandle(th);
    else { delete job; tip(L"Could not start worker thread."); }
}
