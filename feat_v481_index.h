#pragma once
// ---- 4.81.0 slice C: content index + archives ----
// 1. Archive entries (CAB/7z/RAR) extract real text into the content
//    index instead of empty. The on-demand grep extractors in
//    feat_v477_formats.h (Arc477Cab/Arc4777z/Arc477Rar) are needle-only:
//    they route decoded folder bytes into per-entry GrepSinks and discard
//    everything else, so there is no collect mode to reuse at that level.
//    This header reuses the layer below them -- the same container
//    parsers' structure, Arc4777zParseStreams/Arc4777zDecodeFolder (all
//    coders incl. LZMA/LZMA2/BZip2/BCJ/BCJ2/7zAES), Fmt477InflateRawDict
//    (MSZIP), Fmt478Lzx (CAB LZX incl. Intel E8) -- with a collecting
//    folder sink instead of a grep sink. Stored + compressed entries
//    decode wherever the grep path decodes them; unsupported coders
//    (7z PPMd, CAB Quantum, compressed/encrypted RAR) are skipped and
//    counted, never guessed. Verify-or-fail: a part's text is appended
//    only when the part was received complete (known size) or the whole
//    folder decoded cleanly (unknown split); RAR stored entries are
//    CRC32-checked when fully collected and a CRC is present.
// 2. USN journal tail for NTFS content-index roots (FSCTL_READ_USN_
//    JOURNAL, own cursor, data/create/delete/rename reasons), mapping
//    records to full paths via the existing MFT parent-FRN chain
//    (g_mftVols/dirMap/MftBuildPath in main.cpp) with OpenFileById +
//    GetFinalPathNameByHandleW as the second route and a known-indexed-
//    path re-stat as the third. Graceful fallback: when the volume or
//    journal is unavailable (not admin, journal disabled, non-NTFS,
//    UNC root) the tail reports fallback and the existing recursive
//    ReadDirectoryChangesW watcher + periodic reconcile (4.78.0) stays
//    the mechanism -- this tail is additive, it never replaces it.
// 3. 7z PPMd (variant H) and CAB Quantum: NOT implemented in this slice
//    (see V481PpmdSupported/V481QuantumSupported below for why).
//    Compressed RAR stays skipped: the RAR compression format is
//    proprietary/undocumented; only stored entries decode, as before.
//
// Include AFTER feat_v477_integrate.h (needs Ci478* extraction helpers,
// g_ci477, Ci477Roots, Ci478IndexOneFile, Ci477Walk, Ci478ReconcileRoot,
// Ci478MaybeSave, plus main.cpp's MFT structures). Parent integration:
//   a) main.cpp, after the feat_v477_integrate.h include:
//        #include "feat_v481_index.h"   // 4.81.0 slice C
//   b) feat_v477_integrate.h: forward-declare before Ci478ExtractArchive
//        static std::wstring V481ExtractArchiveEntries(
//            const std::wstring& path);
//      and replace its final line
//        return L"";   // .cab/.7z/.rar: see note above
//      with
//        return V481ExtractArchiveEntries(path);   // 4.81.0 slice C
//      (That return is the exact call site that made cab/7z/rar entries
//      extract empty into the index.) Also update the comment above
//      Ci478ExtractArchive and the :contentindex archives help text
//      ("cab/7z/rar entries are grep-only" is no longer true).
//   c) Forward-declare next to (b):
//        static void V481UsnSync();
//        static std::wstring V481UsnStatus();
//      Call V481UsnSync() immediately after every Ci478WatchSync()
//      call (feat_v477_integrate.h: contentindex on/off/roots/watch
//      and Index477MaybeAutostart; brace the watch line:
//      `if (word1() == L"watch") { Ci478WatchSync(); V481UsnSync(); }`),
//      and append `+ L" · " + V481UsnStatus()` to the :contentindex
//      status tip next to Ci478WatchStatus().
//   d) Self-test: call V481IndexSelfTest() next to SelfTest477Formats /
//      SelfTest477Net in RunSelfTest (main.cpp). It reports through
//      STCheck/STAdd (forward-declared below).
//
// Suggested docs/settings text for the parent:
//  - docs/search-parity.md, Full-text index row: replace "live
//    ReadDirectoryChangesW watcher per root (debounced incremental
//    add/update/remove, overflow = targeted rescan, notification-less
//    roots periodic reconcile; USN not hooked -- records lack full
//    paths)" with "live ReadDirectoryChangesW watcher per root plus
//    USN journal tail on NTFS roots (FSCTL_READ_USN_JOURNAL, paths via
//    MFT parent-FRN chain / OpenFileById, watcher fallback when the
//    journal is unavailable), debounced incremental add/update/remove,
//    overflow = targeted rescan, notification-less roots periodic
//    reconcile" and "cab/7z/rar entries extract empty -- on-demand
//    grep still searches them" with "cab (stored/MSZIP/LZX), 7z
//    (Copy/LZMA/LZMA2/Delta/Deflate/BZip2/BCJ/BCJ2/7zAES) and RAR
//    stored entries extract into the index; PPMd/Quantum/compressed-
//    RAR entries are skipped".
//  - docs/search-parity.md, Archives row: unchanged except note the
//    same decoders now feed the content index (opt-in archives).
//  - :contentindex help: "archives on|off (zip/tar/gz/xz/cab/7z/rar
//    entries, default off; PPMd/Quantum/compressed-RAR skipped)".
//  - Settings registry rows: ContentIndexUsnOn (default 1),
//    ContentIndexUsnPollMs (default 1500).
//
// Registry (same HKCU store): ContentIndexUsnOn (default 1),
// ContentIndexUsnPollMs (default 1500, clamped 250..60000).
// Archive indexing stays opt-in under ContentIndexArchivesOn as before.
//
// Honest limits:
//  - Index extraction reads the archive whole, capped at 256 MB (same
//    cap as the zip/tar index extractors); larger archives extract
//    empty into the index, on-demand grep still searches them.
//  - Per archive, at most 256 MB of folder bytes are scanned and the
//    collected text is capped at kCi478MaxTextChars; a texty entry
//    past the scan cap is not indexed (truncated flag in the info).
//    Ratio-bomb guard (Fmt477RatioBomb) applies per 7z/RAR entry/folder
//    as in the grep path; CAB folders are bounded by the scan cap and
//    per-block size checks.
//  - Only UltraEntryTexty entries are collected, exactly like grep.
//  - USN tail polls (default 1.5 s); it is not a blocking journal read,
//    so worst-case latency is poll interval + extraction. Changes made
//    while the index was off are covered by the startup walk/reconcile,
//    not replayed from the journal (cursor starts at NextUsn).
//  - Hard links: the MFT parent chain resolves the exact name/parent
//    from the record; the OpenFileById fallback may return a different
//    hard-link path for the same file (accepted only under an indexed
//    root; the watcher/reconcile covers the other name).

#include <cwctype>

static void STAdd(const std::wstring& s);
static void STCheck(bool ok, const std::wstring& what,
                    const std::wstring& detail);

// ------------------------------------------------------------ PPMd/Quantum
// 7z PPMd is PPMd variant H (Dmitry Shkarin): order + model memory in
// the coder props, a context-tree model with SEE/binary escape contexts
// and a suballocator whose exact allocation accounting decides when the
// model restarts. A decoder that is even slightly off in the escape
// probabilities or restart accounting produces plausible-looking wrong
// text, and the 7z folder path here carries no CRC to catch it, so it
// must not ship unverified. This slice could not verify a clean-room
// implementation against reference fixtures to the required bar, so it
// stays skipped (folder counted in V481ExtractInfo::skippedUnsupported,
// grep behaves as before). Same for CAB Quantum (LZ77+Huffman variant):
// no reference encoder was available in-slice to generate a fixture a
// decoder could be verified against, so it stays skipped. Compressed
// RAR is proprietary and stays skipped permanently in this design.
static bool V481PpmdSupported() { return false; }
static bool V481QuantumSupported() { return true; }   // 4.82.0 verified decoder

// ------------------------------------------------------- archive extraction
struct V481ExtractInfo {
    int entries = 0;              // file entries seen (all kinds)
    int textEntries = 0;          // texty entries whose text was collected
    int skippedUnsupported = 0;   // PPMd/Quantum/compressed-RAR/etc folders+entries
    bool truncated = false;       // scan/text cap hit; later entries not indexed
};
static const ULONGLONG kV481MaxArchiveFileBytes = 256ULL * 1024 * 1024;
static const ULONGLONG kV481MaxFolderScanBytes = 256ULL * 1024 * 1024;
static const size_t kV481MaxEntryRawBytes = 4 * 1024 * 1024;

// Append one collected entry's raw bytes to the index text. XML-family
// entries are tag-stripped; binary-looking entries are dropped. Returns
// true when text was appended.
static bool V481AppendEntryText(std::wstring& text, const std::wstring& name,
                                const std::string& raw) {
    if (raw.empty() || text.size() >= kCi478MaxTextChars) return false;
    std::wstring ext = ExtOf(name);
    std::wstring decoded;
    if (ext == L".xml" || ext == L".xhtml" || ext == L".html" ||
        ext == L".htm" || ext == L".svg") {
        decoded = Ci478XmlToText(raw);
    } else {
        bool binary = false;
        decoded = DecodeTextBytes(raw, binary);
        if (binary) return false;
    }
    if (decoded.empty()) return false;
    text += decoded;
    text += L"\n";
    return true;
}

// Collecting counterpart of Arc477FolderSink: routes a solid folder's
// decoded bytes into per-part raw buffers (texty parts only, capped),
// appending a part's text only once the part is complete. Parts are
// (name, size, texty); size ~0ULL = unknown (rest of folder), appended
// by Finish() only when the caller confirms the folder decoded cleanly.
struct V481CollectFolderSink : Arc477Sink {
    struct Part {
        std::wstring name;
        ULONGLONG size;
        bool texty;
    };
    std::vector<Part> parts;
    size_t cur = 0;
    ULONGLONG curLeft = 0;
    std::string curRaw;
    bool curRawCapped = false;
    std::wstring text;
    int textEntries = 0;
    bool truncated = false;

    void Begin() {
        cur = 0;
        Advance();
    }
    void Advance() {
        curRaw.clear();
        curRawCapped = false;
        while (cur < parts.size()) {
            curLeft = parts[cur].size;
            if (curLeft == 0) {   // empty part: nothing to collect
                ++cur;
                continue;
            }
            return;
        }
    }
    void FinishPart() {
        if (parts[cur].texty &&
            V481AppendEntryText(text, parts[cur].name, curRaw))
            ++textEntries;
        if (curRawCapped) truncated = true;
    }
    bool Write(const BYTE* buf, size_t len) override {
        size_t at = 0;
        while (at < len && cur < parts.size()) {
            size_t take = curLeft == ~0ULL
                              ? len - at
                              : (size_t)Fmt477Min<ULONGLONG>(curLeft, len - at);
            if (parts[cur].texty && take) {
                size_t room = curRaw.size() < kV481MaxEntryRawBytes
                                  ? kV481MaxEntryRawBytes - curRaw.size()
                                  : 0;
                size_t keep = take < room ? take : room;
                if (keep) curRaw.append((const char*)buf + at, keep);
                if (keep < take) curRawCapped = true;
            }
            at += take;
            if (curLeft != ~0ULL) {
                curLeft -= take;
                if (curLeft == 0) {
                    FinishPart();
                    ++cur;
                    Advance();
                    if (text.size() >= kCi478MaxTextChars) {
                        truncated = true;
                        return false;   // budget spent: stop decoding
                    }
                }
            }
        }
        return true;
    }
    // Call after the folder decode attempt. An unknown-size tail part is
    // appended only on a clean decode; known-size parts were appended
    // as they completed (their bytes are exact regardless of what a
    // later corruption does to the rest of the folder).
    void Finish(bool decodeOk) {
        if (decodeOk && cur < parts.size() && parts[cur].size == ~0ULL)
            FinishPart();
    }
    bool BudgetSpent() const { return text.size() >= kCi478MaxTextChars; }
};

// CAB (stored / MSZIP / LZX; Quantum skipped): same folder walk as
// Arc477Cab, collecting instead of grepping. Block headers are
// validated in a first pass so a corrupt folder contributes nothing
// rather than partial text from a misaligned stream.
static std::wstring V481ExtractCabBytes(const std::string& data,
                                        V481ExtractInfo* info) {
    const BYTE* d = (const BYTE*)data.data();
    if (data.size() < 36 || memcmp(d, "MSCF", 4) != 0) return L"";
    uint32_t coffFiles = Fmt477Rd32(d + 16);
    uint16_t cFolders = Fmt477Rd16(d + 26);
    uint16_t cFiles = Fmt477Rd16(d + 28);
    uint16_t flags = Fmt477Rd16(d + 30);
    size_t at = 36;
    uint16_t cbCFHeader = 0, cbCFFolder = 0, cbCFData = 0;
    if (flags & 0x0004) {
        if (at + 4 > data.size()) return L"";
        cbCFHeader = Fmt477Rd16(d + at);
        cbCFFolder = d[at + 2];
        cbCFData = d[at + 3];
        at += 4 + cbCFHeader;
        if (at > data.size()) return L"";
    }
    auto skipZ = [&]() -> bool {
        while (at < data.size() && d[at]) ++at;
        if (at >= data.size()) return false;
        ++at;
        return true;
    };
    if (flags & 0x0001) { if (!skipZ() || !skipZ()) return L""; }
    if (flags & 0x0002) { if (!skipZ() || !skipZ()) return L""; }
    struct Folder { uint32_t coff; uint16_t cData; uint16_t type; };
    std::vector<Folder> folders;
    for (int i = 0; i < cFolders; ++i) {
        if (at + 8 > data.size()) return L"";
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
        if (at + 16 > data.size()) return L"";
        FileEnt fe;
        fe.size = Fmt477Rd32(d + at);
        fe.uoff = Fmt477Rd32(d + at + 4);
        fe.folder = Fmt477Rd16(d + at + 8);
        uint16_t attribs = Fmt477Rd16(d + at + 14);
        at += 16;
        size_t nameStart = at;
        while (at < data.size() && d[at]) ++at;
        if (at >= data.size()) return L"";   // unterminated name
        std::string rawName((const char*)d + nameStart, at - nameStart);
        ++at;
        fe.name = (attribs & 0x80) ? StFromUtf8(rawName)
                                   : Ofc477AnsiToWide(
                                         (const BYTE*)rawName.data(),
                                         rawName.size());
        files.push_back(std::move(fe));
    }
    if (info) info->entries += (int)files.size();
    std::wstring text;
    ULONGLONG scannedTotal = 0;
    for (size_t fi = 0; fi < folders.size(); ++fi) {
        if (text.size() >= kCi478MaxTextChars) {
            if (info) info->truncated = true;
            break;
        }
        const Folder& folder = folders[fi];
        int compression = folder.type & 0x1F;
        int lzxWindowBits = (folder.type >> 8) & 0x1F;
        // Parts in this folder, ordered by uncompressed offset. Files
        // continued from/to another cabinet carry folder indexes
        // 0xFFFD..0xFFFF and never match, so they are skipped exactly
        // as in the grep path.
        std::vector<const FileEnt*> mine;
        for (auto& fe : files)
            if (fe.folder == fi) mine.push_back(&fe);
        if (mine.empty()) continue;
        if (compression != 0 && compression != 1 && compression != 2 &&
            compression != 3) {
            if (info) info->skippedUnsupported += (int)mine.size();
            continue;
        }
        if (compression == 2 && (lzxWindowBits < 10 || lzxWindowBits > 21)) {
            if (info) info->skippedUnsupported += (int)mine.size();
            continue;
        }
        if (compression == 3 && (lzxWindowBits < 15 || lzxWindowBits > 21)) {
            if (info) info->skippedUnsupported += (int)mine.size();
            continue;
        }
        std::sort(mine.begin(), mine.end(),
                  [](const FileEnt* a, const FileEnt* b) {
                      return a->uoff < b->uoff;
                  });
        bool anyTexty = false;
        for (auto* fe : mine)
            if (UltraEntryTexty(fe->name, false)) anyTexty = true;
        if (!anyTexty) continue;
        // First pass: validate every CFDATA block header/bounds and
        // total the packed/uncompressed sizes for the guards.
        struct Block { size_t payload; uint16_t cbData; uint16_t cbUncomp; };
        std::vector<Block> blocks;
        ULONGLONG packedTotal = 0, uncompTotal = 0;
        size_t datAt = folder.coff;
        bool headersOk = true;
        for (int blk = 0; blk < folder.cData; ++blk) {
            if (datAt + 8 > data.size()) { headersOk = false; break; }
            uint16_t cbData = Fmt477Rd16(d + datAt + 4);
            uint16_t cbUncomp = Fmt477Rd16(d + datAt + 6);
            size_t payload = datAt + 8 + cbCFData;
            if (payload + cbData > data.size()) { headersOk = false; break; }
            blocks.push_back({ payload, cbData, cbUncomp });
            packedTotal += cbData;
            uncompTotal += cbUncomp;
            datAt = payload + cbData;
        }
        if (!headersOk) continue;
        if (Fmt477RatioBomb(packedTotal, uncompTotal)) continue;
        if (scannedTotal >= kV481MaxFolderScanBytes) {
            if (info) info->truncated = true;
            break;
        }
        V481CollectFolderSink sink;
        ULONGLONG cursor = 0;
        for (auto* fe : mine) {
            if (fe->uoff > cursor) {
                sink.parts.push_back({ L"", fe->uoff - cursor, false });
                cursor = fe->uoff;
            } else if (fe->uoff < cursor) {
                // Overlapping entries: byte attribution would be wrong
                // for everything after this point in the folder.
                sink.parts.clear();
                break;
            }
            sink.parts.push_back(
                { fe->name, fe->size, UltraEntryTexty(fe->name, false) });
            cursor = (ULONGLONG)fe->uoff + fe->size;
        }
        if (sink.parts.empty()) continue;
        sink.limit = kV481MaxFolderScanBytes - scannedTotal;
        sink.Begin();
        std::string history;   // MSZIP dictionary (previous 32 KB)
        Fmt478Lzx lzx;
        if (compression == 3) lzx.Reset(lzxWindowBits, true);
        bool folderOk = true;
        if (compression == 2) {
            // Quantum (4.82.0 verified): whole-folder decode.
            std::vector<Quantum482Block> qblocks;
            for (const Block& b : blocks)
                qblocks.push_back({ d + b.payload, b.cbData, b.cbUncomp });
            std::vector<unsigned char> qout;
            if (Quantum482DecodeBlocks(lzxWindowBits, qblocks, qout,
                                       uncompTotal))
                sink.Emit(qout.data(), qout.size());
            else folderOk = false;
        }
        for (const Block& b : blocks) {
            if (compression == 2) break;
            if (compression == 0) {
                if (b.cbUncomp && b.cbData != b.cbUncomp) {
                    folderOk = false;
                    break;
                }
                if (!sink.Emit(d + b.payload, b.cbData)) break;
                history.append((const char*)d + b.payload, b.cbData);
            } else if (compression == 3) {
                bool stopped = false;
                bool ok = lzx.DecodeFrame(
                    d + b.payload, b.cbData, b.cbUncomp,
                    [&](const uint8_t* buf, size_t len) {
                        return sink.Emit(buf, len);
                    }, stopped);
                if (!ok) { folderOk = false; break; }
                if (stopped) break;
            } else {
                // MSZIP: 'CK' + raw DEFLATE, up to 32 KB out per block.
                if (b.cbData < 2 || d[b.payload] != 'C' ||
                    d[b.payload + 1] != 'K') {
                    folderOk = false;
                    break;
                }
                std::string out;
                if (!Fmt477InflateRawDict(d + b.payload + 2, b.cbData - 2,
                                          history, out, 32768 + 1024)) {
                    folderOk = false;
                    break;
                }
                if (b.cbUncomp && out.size() != b.cbUncomp) {
                    // Decoded size disagrees with the block header:
                    // part boundaries after this block cannot be
                    // trusted, so the folder fails closed. (The grep
                    // path tolerates this; indexing must not attribute
                    // shifted bytes to the wrong entry.)
                    folderOk = false;
                    break;
                }
                history += out;
                if (!sink.Emit((const BYTE*)out.data(), out.size())) break;
            }
            if (history.size() > 32768)
                history.erase(0, history.size() - 32768);
            if (sink.BudgetSpent()) break;
        }
        scannedTotal += sink.total;
        sink.Finish(folderOk);
        // Merge only on a clean folder or a budget/scan-cap stop (the
        // collected prefix parts are exact in both cases). A decode
        // failure discards the folder's text entirely.
        if (folderOk || sink.BudgetSpent() || sink.overLimit) {
            text += sink.text;
            if (info) {
                info->textEntries += sink.textEntries;
                if (sink.truncated || sink.overLimit) info->truncated = true;
            }
        }
    }
    return Ci478CapText(std::move(text));
}

// 7z: same header walk as Arc4777z (incl. encoded-header unwrap),
// reusing Arc4777zParseStreams + Arc4777zDecodeFolder so every coder
// the grep path supports (Copy/LZMA/LZMA2/Delta/Deflate/BZip2/BCJ/
// BCJ2/7zAES) extracts into the index too. PPMd folders fail decode in
// Arc4777zDecodeCoder and are counted as skipped, never guessed.
static bool V4817zFolderHasCoder(const Arc4777zFolder& folder,
                                 const BYTE* id, size_t idLen) {
    for (const auto& coder : folder.coders)
        if (coder.id.size() == idLen &&
            memcmp(coder.id.data(), id, idLen) == 0)
            return true;
    return false;
}
static std::wstring V481Extract7zBytes(const std::string& data,
                                       V481ExtractInfo* info) {
    const BYTE* d = (const BYTE*)data.data();
    static const BYTE kSig[6] = { '7', 'z', 0xBC, 0xAF, 0x27, 0x1C };
    if (data.size() < 32 || memcmp(d, kSig, 6) != 0) return L"";
    uint64_t nextHeaderOff = Fmt477Rd64(d + 12);
    uint64_t nextHeaderSize = Fmt477Rd64(d + 20);
    if (nextHeaderOff > data.size() || nextHeaderSize > data.size())
        return L"";
    size_t headerAt = 32 + (size_t)nextHeaderOff;
    if (headerAt + nextHeaderSize > data.size() || nextHeaderSize == 0)
        return L"";
    std::string header(data, headerAt, (size_t)nextHeaderSize);
    // Unwrap encoded headers (header itself packed in a folder).
    for (int depth = 0; depth < 3; ++depth) {
        Arc4777zReader r{ (const BYTE*)header.data(), header.size() };
        BYTE id = r.Byte();
        if (id != 0x17) break;   // not kEncodedHeader
        Arc4777zStreams streams;
        if (!Arc4777zParseStreams(r, streams)) return L"";
        if (streams.folders.size() != 1 || streams.packSizes.empty())
            return L"";
        size_t packedAt = 32 + (size_t)streams.packPos;
        size_t packedLen = 0;
        for (uint64_t ps : streams.packSizes) packedLen += (size_t)ps;
        if (packedAt + packedLen > data.size()) return L"";
        Arc477CollectSink collect;
        collect.limit = 256ULL * 1024 * 1024;
        if (!Arc4777zDecodeFolder(streams.folders[0], d + packedAt,
                                  streams.packSizes, collect))
            return L"";
        header = std::move(collect.data);
    }
    Arc4777zReader r{ (const BYTE*)header.data(), header.size() };
    if (r.Byte() != 0x01) return L"";   // kHeader
    Arc4777zStreams streams;
    std::vector<Arc4777zFile> files;
    for (;;) {
        BYTE id = r.Byte();
        if (r.error) return L"";
        if (id == 0x00) break;
        if (id == 0x04) {   // kMainStreamsInfo
            if (!Arc4777zParseStreams(r, streams)) return L"";
        } else if (id == 0x05) {   // kFilesInfo
            uint64_t numFiles = r.Num();
            if (numFiles > 1000000) return L"";
            files.assign((size_t)numFiles, Arc4777zFile());
            for (;;) {
                BYTE prop = r.Byte();
                if (r.error) return L"";
                if (prop == 0x00) break;
                uint64_t propSize = r.Num();
                size_t propEnd = r.at + (size_t)propSize;
                if (propEnd > header.size()) return L"";
                if (prop == 0x11) {   // kName
                    BYTE external = r.Byte();
                    if (external != 0) return L"";
                    for (uint64_t i = 0; i < numFiles; ++i) {
                        std::wstring name;
                        for (;;) {
                            if (r.at + 2 > header.size()) return L"";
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
            return L"";
        }
    }
    if (info) info->entries += (int)files.size();
    // Map files with streams onto folders/sub-streams in order (same
    // mapping as Arc4777z).
    std::vector<size_t> streamFiles;
    for (size_t i = 0; i < files.size(); ++i)
        if (files[i].hasStream && !files[i].isDir) streamFiles.push_back(i);
    if (streams.numUnpackStreams.empty())
        streams.numUnpackStreams.assign(streams.folders.size(), 1);
    std::wstring text;
    size_t packIdx = 0;
    size_t fileIdx = 0;
    size_t subSizeIdx = 0;
    ULONGLONG scannedTotal = 0;
    static const BYTE kPpmdId[3] = { 0x03, 0x04, 0x01 };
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
        if (text.size() >= kCi478MaxTextChars ||
            scannedTotal >= kV481MaxFolderScanBytes) {
            if (info) info->truncated = true;
            break;
        }
        if (Fmt477RatioBomb(folderPacked, folderUnpack)) continue;
        if (packedAt + folderPacked > data.size()) continue;
        V481CollectFolderSink sink;
        for (auto& p : parts)
            sink.parts.push_back({ files[p.file].name, p.size,
                                   UltraEntryTexty(files[p.file].name,
                                                   false) });
        sink.limit = kV481MaxFolderScanBytes - scannedTotal;
        sink.Begin();
        bool decodeOk;
        {
            std::vector<uint64_t> folderPackSizes;
            size_t idx = 0;
            for (size_t k = 0; k < fi; ++k)
                idx += streams.folders[k].packedStreamIdx.size();
            for (size_t k = 0; k < folder.packedStreamIdx.size(); ++k)
                if (idx + k < streams.packSizes.size())
                    folderPackSizes.push_back(streams.packSizes[idx + k]);
            decodeOk = Arc4777zDecodeFolder(folder, d + packedAt,
                                            folderPackSizes, sink);
        }
        scannedTotal += sink.total;
        sink.Finish(decodeOk);
        if (decodeOk || sink.BudgetSpent() || sink.overLimit) {
            text += sink.text;
            if (info) {
                info->textEntries += sink.textEntries;
                if (sink.truncated || sink.overLimit) info->truncated = true;
            }
        } else if (info &&
                   V4817zFolderHasCoder(folder, kPpmdId, sizeof(kPpmdId))) {
            // PPMd folder: unsupported coder, counted, no text. (Other
            // decode failures -- wrong 7zAES password, corruption --
            // also contribute no text but are not "unsupported".)
            info->skippedUnsupported += (int)parts.size();
        }
    }
    return Ci478CapText(std::move(text));
}

// RAR4/RAR5 stored entries only (compressed RAR is proprietary and
// stays skipped, encrypted entries are skipped): same header walk as
// Arc477Rar, collecting instead of grepping. Stored entries are
// CRC32-verified when fully collected and the header carries a CRC.
static bool V481RarCollectStored(const BYTE* data, size_t len,
                                 ULONGLONG dataStart, ULONGLONG packSize,
                                 ULONGLONG unpSize, uint32_t crc,
                                 bool haveCrc, const std::wstring& name,
                                 std::wstring& text, V481ExtractInfo* info) {
    ULONGLONG size = Fmt477Min(packSize, unpSize);
    if (dataStart + size > len) return false;
    size_t take = (size_t)Fmt477Min<ULONGLONG>(size, kV481MaxEntryRawBytes);
    std::string raw((const char*)data + (size_t)dataStart, take);
    if (haveCrc && crc != 0 && size == take) {
        uint32_t actual = Fmt477Crc32((const BYTE*)raw.data(), raw.size()) ^
                          0xFFFFFFFFu;
        if (actual != crc) return false;   // corrupt: fail closed
    }
    if (size > take && info) info->truncated = true;
    if (V481AppendEntryText(text, name, raw) && info) ++info->textEntries;
    return true;
}
static std::wstring V481ExtractRarBytes(const std::string& data,
                                        V481ExtractInfo* info) {
    const BYTE* d = (const BYTE*)data.data();
    size_t len = data.size();
    if (len < 7 || memcmp(d, "Rar!\x1A\x07", 6) != 0) return L"";
    bool rar5 = len >= 8 && d[6] == 0x01 && d[7] == 0x00;
    std::wstring text;
    ULONGLONG scannedTotal = 0;
    if (!rar5) {
        size_t at = 7;
        while (at + 7 <= len) {
            if (text.size() >= kCi478MaxTextChars ||
                scannedTotal >= kV481MaxFolderScanBytes) {
                if (info) info->truncated = true;
                break;
            }
            size_t blockStart = at;
            uint8_t type = d[at + 2];
            uint16_t flags = Fmt477Rd16(d + at + 3);
            uint16_t headSize = Fmt477Rd16(d + at + 5);
            if (headSize < 7) break;
            at += 7;
            ULONGLONG addSize = 0;
            if (flags & 0x8000) {
                if (at + 4 > len) break;
                addSize = Fmt477Rd32(d + at);
                at += 4;
            }
            if (type == 0x74) {   // file header
                if (at + 25 > len) break;
                const BYTE* fh = d + at;
                ULONGLONG packSize = Fmt477Rd32(fh);
                ULONGLONG unpSize = Fmt477Rd32(fh + 4);
                uint32_t fileCrc = Fmt477Rd32(fh + 9);
                uint8_t method = fh[18];
                uint16_t nameSize = Fmt477Rd16(fh + 19);
                at += 25;
                if (flags & 0x0100) {   // high pack/unp sizes
                    if (at + 8 > len) break;
                    packSize |= (ULONGLONG)Fmt477Rd32(d + at) << 32;
                    unpSize |= (ULONGLONG)Fmt477Rd32(d + at + 4) << 32;
                    at += 8;
                }
                if (at + nameSize > len) break;
                std::string rawName((const char*)d + at, nameSize);
                at += nameSize;
                bool isDir = (flags & 0xE000) == 0xE000;
                bool encrypted = (flags & 0x0004) != 0;
                std::wstring name;
                if (flags & 0x0200) {
                    // Unicode name packing, same decode as Arc477Rar.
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
                                if (i >= rawName.size()) { okUni = false; break; }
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
                                int run = (BYTE)rawName[i++];
                                for (int k = 0; k < run + 2; ++k) {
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
                if (info && !isDir) ++info->entries;
                if (!isDir && UltraEntryTexty(name, false)) {
                    if (encrypted || method != 0x30) {
                        // Compressed (proprietary) or encrypted: skipped.
                        if (info) ++info->skippedUnsupported;
                    } else if (!Fmt477RatioBomb(packSize, unpSize)) {
                        scannedTotal += Fmt477Min(packSize, unpSize);
                        V481RarCollectStored(d, len, dataStart, packSize,
                                             unpSize, fileCrc, true, name,
                                             text, info);
                    }
                }
                if (dataStart + packSize > len) break;
                at = (size_t)(dataStart + packSize);
            } else {
                if (type == 0x7B) break;   // end archive
                ULONGLONG next = (ULONGLONG)blockStart + headSize + addSize;
                if (next > len || next <= blockStart) break;
                at = (size_t)next;
            }
        }
    } else {
        // RAR5: vint-encoded headers.
        size_t at = 8;
        auto readVint = [&](uint64_t& v) -> bool {
            v = 0;
            int shift = 0;
            for (;;) {
                if (at >= len) return false;
                BYTE b = d[at++];
                v |= (uint64_t)(b & 0x7F) << shift;
                shift += 7;
                if (!(b & 0x80)) return true;
                if (shift > 63) return false;
            }
        };
        while (at + 4 <= len) {
            if (text.size() >= kCi478MaxTextChars ||
                scannedTotal >= kV481MaxFolderScanBytes) {
                if (info) info->truncated = true;
                break;
            }
            at += 4;   // header CRC (not verified, as in Arc477Rar)
            uint64_t headerSize = 0;
            if (!readVint(headerSize) || headerSize > 16 * 1024 * 1024)
                break;
            size_t headerStart = at;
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
                    if (at + 4 > len) break;
                    at += 4;
                }
                uint32_t fileCrc = 0;
                bool haveCrc = false;
                if (fileFlags & 0x0004) {   // crc u32
                    if (at + 4 > len) break;
                    fileCrc = Fmt477Rd32(d + at);
                    haveCrc = true;
                    at += 4;
                }
                uint64_t compInfo = 0, hostOs = 0, nameLen = 0;
                if (!readVint(compInfo) || !readVint(hostOs) ||
                    !readVint(nameLen) || nameLen > 65536)
                    break;
                if (at + nameLen > len) break;
                std::string rawName((const char*)d + at, (size_t)nameLen);
                at += (size_t)nameLen;
                std::wstring name = StFromUtf8(rawName);
                int method = (int)((compInfo >> 7) & 7);
                bool isDir = (fileFlags & 0x0001) != 0;
                ULONGLONG dataStart = (ULONGLONG)headerStart + headerSize;
                if (info && type == 2 && !isDir) ++info->entries;
                if (type == 2 && !isDir && UltraEntryTexty(name, false)) {
                    if (method != 0) {
                        if (info) ++info->skippedUnsupported;
                    } else if (!Fmt477RatioBomb(dataSize, unpSize)) {
                        scannedTotal += Fmt477Min<ULONGLONG>(dataSize,
                                                              unpSize);
                        V481RarCollectStored(d, len, dataStart, dataSize,
                                             unpSize, fileCrc, haveCrc, name,
                                             text, info);
                    }
                }
                if (dataStart + dataSize > len) break;
                at = (size_t)(dataStart + dataSize);
            } else {
                ULONGLONG next = (ULONGLONG)headerStart + headerSize +
                                 dataSize;
                if (next > len) break;
                at = (size_t)next;
            }
            (void)extraSize;
        }
    }
    return Ci478CapText(std::move(text));
}

// Dispatch on extension. This is the adapter the parent wires into
// Ci478ExtractArchive in place of its empty cab/7z/rar return.
static std::wstring V481ExtractArchiveBytes(const std::wstring& ext,
                                            const std::string& data,
                                            V481ExtractInfo* info) {
    if (ext == L".cab") return V481ExtractCabBytes(data, info);
    if (ext == L".7z") return V481Extract7zBytes(data, info);
    if (ext == L".rar") return V481ExtractRarBytes(data, info);
    return L"";
}
#ifdef _WIN32
static std::wstring V481ExtractArchiveEntries(const std::wstring& path,
                                              V481ExtractInfo* info) {
    std::string data;
    if (!ReadWholeFileCapped(path, data,
                             (size_t)kV481MaxArchiveFileBytes))
        return L"";
    return V481ExtractArchiveBytes(ExtOf(path), data, info);
}
static std::wstring V481ExtractArchiveEntries(const std::wstring& path) {
    return V481ExtractArchiveEntries(path, nullptr);
}
#endif

// ------------------------------------------------------------ USN records
// Pure record parsing/classification (host-testable with synthetic
// buffers; the Windows tail below feeds it FSCTL_READ_USN_JOURNAL
// output). READ_USN_JOURNAL_DATA_V0 yields USN_RECORD_V2 records; any
// other major version is skipped and counted, never misparsed.
static const uint32_t kV481UsnDataOverwrite = 0x00000001;
static const uint32_t kV481UsnDataExtend = 0x00000002;
static const uint32_t kV481UsnDataTruncation = 0x00000004;
static const uint32_t kV481UsnNamedDataOverwrite = 0x00000010;
static const uint32_t kV481UsnNamedDataExtend = 0x00000020;
static const uint32_t kV481UsnNamedDataTruncation = 0x00000040;
static const uint32_t kV481UsnFileCreate = 0x00000100;
static const uint32_t kV481UsnFileDelete = 0x00000200;
static const uint32_t kV481UsnRenameOldName = 0x00001000;
static const uint32_t kV481UsnRenameNewName = 0x00002000;
static const uint32_t kV481UsnClose = 0x80000000u;
// Reasons the content-index tail subscribes to. BASIC_INFO_CHANGE /
// SECURITY_CHANGE / STREAM_CHANGE do not change indexed text and are
// deliberately excluded (they would only cause re-extraction churn).
static const uint32_t kV481UsnReasonMask =
    kV481UsnDataOverwrite | kV481UsnDataExtend | kV481UsnDataTruncation |
    kV481UsnNamedDataOverwrite | kV481UsnNamedDataExtend |
    kV481UsnNamedDataTruncation | kV481UsnFileCreate | kV481UsnFileDelete |
    kV481UsnRenameOldName | kV481UsnRenameNewName;

struct V481UsnRecord {
    uint64_t frn = 0;         // full 64-bit file reference (incl. sequence)
    uint64_t parentFrn = 0;   // full 64-bit parent reference
    int64_t usn = 0;
    uint32_t reason = 0;
    uint32_t fileAttributes = 0;
    std::wstring name;        // file name only, no path
    bool IsDir() const { return (fileAttributes & 0x10) != 0; }
};
enum V481UsnAction { V481UsnIgnore = 0, V481UsnUpsert, V481UsnRemove };
static V481UsnAction V481UsnClassify(uint32_t reason) {
    bool gone = (reason & (kV481UsnFileDelete | kV481UsnRenameOldName)) != 0;
    bool born = (reason & (kV481UsnFileCreate | kV481UsnRenameNewName)) != 0;
    // A close record can aggregate reasons; if the name was (re)created
    // it exists now, so upsert wins over a same-record delete.
    if (born) return V481UsnUpsert;
    if (gone) return V481UsnRemove;
    if (reason & (kV481UsnDataOverwrite | kV481UsnDataExtend |
                  kV481UsnDataTruncation | kV481UsnNamedDataOverwrite |
                  kV481UsnNamedDataExtend | kV481UsnNamedDataTruncation))
        return V481UsnUpsert;
    return V481UsnIgnore;
}
// Parse one FSCTL_READ_USN_JOURNAL output buffer: int64 nextUsn, then
// USN_RECORD_V2 records. Returns false only when the buffer is too
// small to hold the nextUsn; malformed trailing records stop the parse
// (counted in *skipped when given) without discarding earlier records.
static bool V481UsnParseBuffer(const BYTE* buf, size_t len,
                               int64_t& nextUsn,
                               std::vector<V481UsnRecord>& out,
                               int* skipped) {
    if (skipped) *skipped = 0;
    if (!buf || len < 8) return false;
    nextUsn = (int64_t)Fmt477Rd64(buf);
    size_t off = 8;
    while (off + 60 <= len) {   // sizeof(USN_RECORD_V2) == 60
        const BYTE* rec = buf + off;
        uint32_t recordLength = Fmt477Rd32(rec);
        uint16_t major = Fmt477Rd16(rec + 4);
        if (recordLength < 60 || off + recordLength > len) {
            if (skipped) ++*skipped;
            break;
        }
        uint16_t nameLen = Fmt477Rd16(rec + 56);
        uint16_t nameOff = Fmt477Rd16(rec + 58);
        if (major != 2 || nameLen == 0 || (nameLen & 1) ||
            nameOff < 60 || (size_t)nameOff + nameLen > recordLength) {
            if (skipped) ++*skipped;
            off += recordLength;
            continue;
        }
        V481UsnRecord r;
        r.frn = Fmt477Rd64(rec + 8);
        r.parentFrn = Fmt477Rd64(rec + 16);
        r.usn = (int64_t)Fmt477Rd64(rec + 24);
        r.reason = Fmt477Rd32(rec + 40);
        r.fileAttributes = Fmt477Rd32(rec + 52);
        r.name.reserve(nameLen / 2);
        for (size_t i = 0; i + 1 < nameLen; i += 2)
            r.name.push_back((wchar_t)Fmt477Rd16(rec + nameOff + i));
        if (!r.name.empty()) out.push_back(std::move(r));
        else if (skipped) ++*skipped;
        off += recordLength;
    }
    return true;
}
// Coalesce one batch: last action per (parent FRN, name) wins, order of
// last occurrence preserved. A create+delete of the same name in one
// batch collapses to the remove (harmless: Remove of a never-indexed
// path is a no-op), a delete+recreate collapses to the upsert.
static std::vector<V481UsnRecord> V481UsnCoalesce(
        const std::vector<V481UsnRecord>& in) {
    std::vector<V481UsnRecord> out;
    for (const V481UsnRecord& r : in) {
        if (V481UsnClassify(r.reason) == V481UsnIgnore) continue;
        uint64_t parent = r.parentFrn & 0x0000FFFFFFFFFFFFULL;
        for (size_t i = 0; i < out.size(); ++i) {
            if ((out[i].parentFrn & 0x0000FFFFFFFFFFFFULL) == parent &&
                out[i].name.size() == r.name.size()) {
                bool same = true;
                for (size_t k = 0; k < r.name.size(); ++k)
                    if (towlower(out[i].name[k]) != towlower(r.name[k])) {
                        same = false;
                        break;
                    }
                if (same) {
                    out.erase(out.begin() + (ptrdiff_t)i);
                    break;
                }
            }
        }
        out.push_back(r);
    }
    return out;
}
// Case-insensitive "path is root or under root" with a separator
// boundary (C:\Docs2 is not under C:\Docs). Roots may carry a trailing
// separator; drive roots ("C:\") match everything on the drive.
static bool V481PathUnderRoot(const std::wstring& path,
                              const std::wstring& rootIn) {
    std::wstring root = rootIn;
    while (root.size() > 3 && root.back() == L'\\') root.pop_back();
    if (root.empty() || path.size() < root.size()) return false;
    for (size_t i = 0; i < root.size(); ++i)
        if (towlower(path[i]) != towlower(root[i])) return false;
    if (path.size() == root.size()) return true;
    if (root.back() == L'\\') return true;   // drive/UNC root
    return path[root.size()] == L'\\';
}
// Drive letter of a local root ("C:\Docs" -> 'C'), 0 for UNC/relative.
static wchar_t V481RootDriveLetter(const std::wstring& root) {
    if (root.size() >= 3 && root[1] == L':' &&
        (root[2] == L'\\' || root[2] == L'/') &&
        ((root[0] >= L'A' && root[0] <= L'Z') ||
         (root[0] >= L'a' && root[0] <= L'z')))
        return (wchar_t)towupper(root[0]);
    return 0;
}

#ifdef _WIN32
// ------------------------------------------------------- USN journal tail
// One polling thread per NTFS drive letter that hosts a content-index
// root. Additive to the ReadDirectoryChangesW watcher: the watcher
// stays running either way, so journal unavailability (not admin,
// journal disabled, volume gone) degrades to exactly the 4.78.0
// behaviour, reported in V481UsnStatus().
struct V481UsnTail {
    wchar_t letter = 0;
    HANDLE thread = nullptr;
    HANDLE stopEvent = nullptr;
    volatile LONG stop = 0;
    volatile LONG active = 0;     // journal open and cursor established
    volatile LONG fallback = 0;   // journal/volume unavailable
    volatile LONG unresolved = 0; // records no route could map to a path
};
static std::vector<V481UsnTail*> g_v481UsnTails;
static CRITICAL_SECTION g_v481UsnCs;
static bool g_v481UsnCsReady = false;
static void V481UsnEnsureCs() {
    if (!g_v481UsnCsReady) {
        InitializeCriticalSection(&g_v481UsnCs);
        g_v481UsnCsReady = true;
    }
}
// Resolve parent FRN + name to a full path through the MFT index
// (exact name/parent from the record; works for deletes too).
static bool V481UsnPathViaMft(wchar_t letter, const V481UsnRecord& rec,
                              std::wstring& out) {
    uint64_t pfrn = rec.parentFrn & 0x0000FFFFFFFFFFFFULL;
    bool ok = false;
    MftLockShared();
    for (const MftVol& vol : g_mftVols) {
        if (vol.letter != letter || !vol.fromMft) continue;
        if (pfrn == 5ULL) {   // NTFS volume root
            out = vol.rootPath;
            if (!out.empty() && out.back() != L'\\') out += L'\\';
            out += rec.name;
            ok = true;
            break;
        }
        auto it = vol.dirMap.find(pfrn);
        if (it == vol.dirMap.end()) break;
        std::wstring parentPath;
        if (MftBuildPath(vol, it->second, parentPath)) {
            out = parentPath + L"\\" + rec.name;
            ok = true;
        }
        break;
    }
    MftUnlockShared();
    return ok;
}
// Second route for records whose parent is not (yet) in the MFT index
// (e.g. a file created inside a just-created directory): open the file
// by its 64-bit reference and ask for its final DOS path. Only valid
// while the file exists, so upserts only. A different basename means a
// hard link -- the caller decides whether the path is still useful.
static bool V481UsnPathViaFileId(HANDLE hVol, const V481UsnRecord& rec,
                                 std::wstring& out) {
    FILE_ID_DESCRIPTOR fid = {};
    fid.dwSize = sizeof(fid);
    fid.Type = FileIdType;
    fid.FileId.QuadPart = (LONGLONG)rec.frn;
    HANDLE f = OpenFileById(hVol, &fid, FILE_READ_ATTRIBUTES,
                            FILE_SHARE_READ | FILE_SHARE_WRITE |
                                FILE_SHARE_DELETE,
                            nullptr, FILE_FLAG_BACKUP_SEMANTICS);
    if (f == INVALID_HANDLE_VALUE) return false;
    wchar_t buf[32768];
    DWORD n = GetFinalPathNameByHandleW(f, buf, 32768, VOLUME_NAME_DOS);
    CloseHandle(f);
    if (n == 0 || n >= 32768) return false;
    out.assign(buf, n);
    if (out.compare(0, 4, L"\\\\?\\") == 0) out.erase(0, 4);
    return !out.empty();
}
static std::wstring V481BaseName(const std::wstring& path) {
    size_t slash = path.find_last_of(L'\\');
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}
// Apply one coalesced batch. Roots are re-read per batch so a roots
// change takes effect without restarting the tail.
static void V481UsnApplyBatch(V481UsnTail* tail, HANDLE hVol,
                              const std::vector<V481UsnRecord>& records) {
    std::vector<std::wstring> roots;
    for (const std::wstring& root : Ci477Roots())
        if (V481RootDriveLetter(root) == tail->letter) roots.push_back(root);
    if (roots.empty() || !Ci477EnsureLoaded()) return;
    auto underRoots = [&](const std::wstring& path) {
        for (const std::wstring& root : roots)
            if (V481PathUnderRoot(path, root)) return true;
        return false;
    };
    std::vector<std::wstring> unresolvedRemoveNames;
    for (const V481UsnRecord& rec : records) {
        if (tail->stop || RegGetDword(L"ContentIndexOn", 0) == 0) return;
        V481UsnAction action = V481UsnClassify(rec.reason);
        if (action == V481UsnIgnore) continue;
        // NTFS metadata at the volume root is never indexed content.
        if ((rec.parentFrn & 0x0000FFFFFFFFFFFFULL) == 5ULL &&
            !rec.name.empty() && rec.name[0] == L'$')
            continue;
        std::wstring path;
        bool resolved = V481UsnPathViaMft(tail->letter, rec, path);
        if (!resolved && action == V481UsnUpsert) {
            std::wstring byId;
            if (V481UsnPathViaFileId(hVol, rec, byId)) {
                // Exact basename, or a hard-link path under a root
                // (same content; watcher/reconcile covers the name
                // from the record).
                if (_wcsicmp(V481BaseName(byId).c_str(),
                             rec.name.c_str()) == 0 ||
                    underRoots(byId)) {
                    path = byId;
                    resolved = true;
                }
            }
        }
        if (!resolved) {
            InterlockedIncrement(&tail->unresolved);
            if (action == V481UsnRemove && !rec.IsDir() &&
                Ci478Indexable(rec.name))
                unresolvedRemoveNames.push_back(rec.name);
            continue;
        }
        if (!underRoots(path)) continue;
        if (action == V481UsnRemove) {
            g_ci477.Remove(path);
            if (rec.IsDir()) g_ci477.RemoveUnderPrefix(path);
            continue;
        }
        // Upsert.
        if (rec.IsDir()) {
            if (rec.reason &
                (kV481UsnFileCreate | kV481UsnRenameNewName)) {
                size_t scanned = 0, updated = 0;
                Ci477Walk(path, 0, scanned, updated);   // moved-in tree
            }
        } else if (Ci478Indexable(path)) {
            Ci478IndexOneFile(path);
        } else {
            g_ci477.Remove(path);   // renamed to a non-indexable type
        }
    }
    // Third route for unresolved removes: re-stat known indexed paths
    // with a matching basename under this volume's roots and drop the
    // ones that are actually gone. Bounded by the indexed set, which
    // is exactly the set a missed delete could stale.
    if (!unresolvedRemoveNames.empty()) {
        for (const std::wstring& root : roots) {
            std::vector<std::wstring> alive;
            g_ci477.AlivePathsUnder(root, alive);
            for (const std::wstring& p : alive) {
                std::wstring base = V481BaseName(p);
                for (const std::wstring& name : unresolvedRemoveNames) {
                    if (_wcsicmp(base.c_str(), name.c_str()) == 0 &&
                        GetFileAttributesW(p.c_str()) ==
                            INVALID_FILE_ATTRIBUTES)
                        g_ci477.Remove(p);
                }
            }
        }
    }
    Ci478MaybeSave(false);
}
static void V481UsnReconcileLetter(wchar_t letter) {
    for (const std::wstring& root : Ci477Roots())
        if (V481RootDriveLetter(root) == letter)
            Ci478ReconcileRoot(root);
}
static DWORD WINAPI V481UsnThread(LPVOID param) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    V481UsnTail* tail = (V481UsnTail*)param;
    wchar_t volPath[16] = {};
    swprintf_s(volPath, L"\\\\.\\%c:", tail->letter);
    std::vector<BYTE> buffer(256 * 1024);
    while (!tail->stop && RegGetDword(L"ContentIndexOn", 0)) {
        HANDLE hVol = CreateFileW(volPath, GENERIC_READ,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE |
                                      FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING,
                                  FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        USN_JOURNAL_DATA_V0 jd = {};
        DWORD br = 0;
        bool journalOk =
            hVol != INVALID_HANDLE_VALUE &&
            DeviceIoControl(hVol, FSCTL_QUERY_USN_JOURNAL, nullptr, 0, &jd,
                            sizeof(jd), &br, nullptr) != 0;
        if (!journalOk) {
            // Not admin / journal disabled / volume gone: watcher
            // fallback. Retry slowly; Sync restarts us on changes.
            InterlockedExchange(&tail->active, 0);
            InterlockedExchange(&tail->fallback, 1);
            if (hVol != INVALID_HANDLE_VALUE) CloseHandle(hVol);
            if (WaitForSingleObject(tail->stopEvent, 60000) == WAIT_OBJECT_0)
                break;
            continue;
        }
        // Cursor starts at the journal head: pre-existing state is
        // covered by the startup walk/reconcile, not replayed. The
        // journal is never created here (that is the MFT engine's
        // call); a missing journal means fallback above.
        DWORDLONG journalId = jd.UsnJournalID;
        USN cursor = jd.NextUsn;
        InterlockedExchange(&tail->fallback, 0);
        InterlockedExchange(&tail->active, 1);
        bool journalLost = false;
        while (!tail->stop && RegGetDword(L"ContentIndexOn", 0) &&
               !journalLost) {
            DWORD pollMs = RegGetDword(L"ContentIndexUsnPollMs", 1500);
            if (pollMs < 250) pollMs = 250;
            if (pollMs > 60000) pollMs = 60000;
            if (WaitForSingleObject(tail->stopEvent, pollMs) ==
                WAIT_OBJECT_0)
                break;
            if (!Ci477EnsureLoaded()) continue;
            // Detect journal reset/recreation before reading.
            USN_JOURNAL_DATA_V0 cur = {};
            br = 0;
            if (!DeviceIoControl(hVol, FSCTL_QUERY_USN_JOURNAL, nullptr, 0,
                                 &cur, sizeof(cur), &br, nullptr)) {
                journalLost = true;
                break;
            }
            if (cur.UsnJournalID != journalId || cursor < cur.FirstUsn ||
                cursor > cur.NextUsn) {
                // Records we missed can no longer be replayed:
                // targeted reconcile of this volume's roots, then
                // resume from the head.
                V481UsnReconcileLetter(tail->letter);
                journalId = cur.UsnJournalID;
                cursor = cur.NextUsn;
                continue;
            }
            if (cursor >= cur.NextUsn) continue;
            std::vector<V481UsnRecord> records;
            bool overflow = false;
            for (int iter = 0; iter < 32 && !tail->stop; ++iter) {
                READ_USN_JOURNAL_DATA_V0 rjd = {};
                rjd.StartUsn = cursor;
                rjd.ReasonMask = kV481UsnReasonMask;
                rjd.ReturnOnlyOnClose = FALSE;
                rjd.Timeout = 0;
                rjd.BytesToWaitFor = 0;
                rjd.UsnJournalID = journalId;
                br = 0;
                if (!DeviceIoControl(hVol, FSCTL_READ_USN_JOURNAL, &rjd,
                                     sizeof(rjd), buffer.data(),
                                     (DWORD)buffer.size(), &br, nullptr)) {
                    // Journal entry deleted / not active / id changed:
                    // reconcile + re-establish from the head.
                    V481UsnReconcileLetter(tail->letter);
                    journalLost = true;
                    break;
                }
                if (br <= sizeof(USN)) break;
                int64_t nextUsn = cursor;
                int skipped = 0;
                if (!V481UsnParseBuffer(buffer.data(), br, nextUsn, records,
                                        &skipped))
                    break;
                if (nextUsn <= cursor) break;
                cursor = (USN)nextUsn;
                if (records.size() > 200000) { overflow = true; break; }
                if (br < buffer.size() / 2) break;   // drained
            }
            if (overflow) {
                // Backlog too large to replay record-by-record:
                // reconcile the roots and resume from the head.
                V481UsnReconcileLetter(tail->letter);
                USN_JOURNAL_DATA_V0 head = {};
                br = 0;
                if (DeviceIoControl(hVol, FSCTL_QUERY_USN_JOURNAL, nullptr,
                                    0, &head, sizeof(head), &br, nullptr)) {
                    journalId = head.UsnJournalID;
                    cursor = head.NextUsn;
                } else {
                    journalLost = true;
                }
                continue;
            }
            if (!records.empty())
                V481UsnApplyBatch(tail, hVol, V481UsnCoalesce(records));
        }
        InterlockedExchange(&tail->active, 0);
        CloseHandle(hVol);
        if (journalLost && !tail->stop &&
            RegGetDword(L"ContentIndexOn", 0)) {
            InterlockedExchange(&tail->fallback, 1);
            if (WaitForSingleObject(tail->stopEvent, 5000) == WAIT_OBJECT_0)
                break;
        }
    }
    InterlockedExchange(&tail->active, 0);
    return 0;
}
static bool V481RootIsNtfs(wchar_t letter) {
    wchar_t root[4] = { letter, L':', L'\\', 0 };
    wchar_t fsName[MAX_PATH] = {};
    if (!GetVolumeInformationW(root, nullptr, 0, nullptr, nullptr, nullptr,
                               fsName, MAX_PATH))
        return false;
    return _wcsicmp(fsName, L"NTFS") == 0;
}
static void V481UsnStopAll() {
    V481UsnEnsureCs();
    std::vector<V481UsnTail*> all;
    EnterCriticalSection(&g_v481UsnCs);
    all.swap(g_v481UsnTails);
    LeaveCriticalSection(&g_v481UsnCs);
    for (auto* t : all) {
        InterlockedExchange(&t->stop, 1);
        if (t->stopEvent) SetEvent(t->stopEvent);
    }
    for (auto* t : all) {
        bool exited = true;
        if (t->thread) {
            exited = WaitForSingleObject(t->thread, 5000) == WAIT_OBJECT_0;
            CloseHandle(t->thread);
        }
        if (exited) {
            if (t->stopEvent) CloseHandle(t->stopEvent);
            delete t;
        }
        // else: thread still extracting; leak the small tail struct
        // rather than freeing memory the thread is using (same policy
        // as Ci478WatchStopAll). It exits on the stop flag.
    }
}
// Start/stop tails to match the current roots + settings. Call next to
// every Ci478WatchSync() (contentindex on/off/roots/watch, autostart).
// Respects ContentIndexWatchOn: watch off means no live tail at all.
static void V481UsnSync() {
    V481UsnStopAll();
    if (!RegGetDword(L"ContentIndexOn", 0) ||
        !RegGetDword(L"ContentIndexWatchOn", 1) ||
        !RegGetDword(L"ContentIndexUsnOn", 1))
        return;
    std::vector<wchar_t> letters;
    for (const std::wstring& root : Ci477Roots()) {
        wchar_t letter = V481RootDriveLetter(root);
        if (!letter) continue;   // UNC/relative: watcher only
        if (std::find(letters.begin(), letters.end(), letter) !=
            letters.end())
            continue;
        if (!V481RootIsNtfs(letter)) continue;   // FAT/exFAT: watcher
        letters.push_back(letter);
    }
    V481UsnEnsureCs();
    for (wchar_t letter : letters) {
        auto* t = new V481UsnTail();
        t->letter = letter;
        t->stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        EnterCriticalSection(&g_v481UsnCs);
        g_v481UsnTails.push_back(t);
        LeaveCriticalSection(&g_v481UsnCs);
        t->thread = CreateThread(nullptr, 0, V481UsnThread, t, 0, nullptr);
        if (!t->thread) {
            EnterCriticalSection(&g_v481UsnCs);
            g_v481UsnTails.erase(
                std::remove(g_v481UsnTails.begin(), g_v481UsnTails.end(), t),
                g_v481UsnTails.end());
            LeaveCriticalSection(&g_v481UsnCs);
            InterlockedExchange(&t->fallback, 1);
            if (t->stopEvent) CloseHandle(t->stopEvent);
            delete t;
        }
    }
}
static bool V481UsnCoversRoot(const std::wstring& root) {
    wchar_t letter = V481RootDriveLetter(root);
    if (!letter) return false;
    V481UsnEnsureCs();
    EnterCriticalSection(&g_v481UsnCs);
    bool covered = false;
    for (auto* t : g_v481UsnTails)
        if (t->letter == letter &&
            InterlockedCompareExchange(&t->active, 0, 0) &&
            !InterlockedCompareExchange(&t->fallback, 0, 0))
            covered = true;
    LeaveCriticalSection(&g_v481UsnCs);
    return covered;
}
static std::wstring V481UsnStatus() {
    if (!RegGetDword(L"ContentIndexUsnOn", 1)) return L"USN tail off";
    V481UsnEnsureCs();
    EnterCriticalSection(&g_v481UsnCs);
    std::wstring s;
    for (auto* t : g_v481UsnTails) {
        if (!s.empty()) s += L", ";
        s += std::wstring(1, t->letter) + L": ";
        if (InterlockedCompareExchange(&t->active, 0, 0))
            s += L"USN tail active";
        else if (InterlockedCompareExchange(&t->fallback, 0, 0))
            s += L"USN unavailable (watcher fallback)";
        else
            s += L"USN tail starting";
    }
    LeaveCriticalSection(&g_v481UsnCs);
    if (s.empty()) return L"USN tail n/a (no NTFS roots; watcher)";
    return s;
}
#endif  // _WIN32

#ifdef _WIN32
// ---------------------------------------------------------------- self-test
// Fixtures are generated in-memory with the same builders the 4.77
// format self-test uses (Fmt477DeflateStored/Fmt477Put7zNum/
// Fmt477PutVint); PPMd/Quantum/compressed-RAR are explicit unsupported
// checks (extract empty + counted skipped), matching
// V481PpmdSupported()/V481QuantumSupported() == false in this slice.
static void V481IndexSelfTest() {
    STAdd(L"4.81.0 content index: archive entries + USN tail (slice C)");
    auto contains = [](const std::wstring& hay, const wchar_t* needle) {
        return hay.find(needle) != std::wstring::npos;
    };
    // CAB builder: one folder, given compression type and blocks, files
    // as (name, size, uoff).
    auto makeCab = [](uint16_t compression,
                      const std::vector<std::string>& blocks,
                      const std::vector<uint16_t>& blockUncomp,
                      const std::vector<std::pair<std::string, uint32_t>>&
                          files) {
        size_t coffFiles = 36 + 8;
        size_t filesBytes = 0;
        for (auto& f : files) filesBytes += 16 + f.first.size() + 1;
        size_t dataStart = coffFiles + filesBytes;
        std::string cab(36, '\0');
        memcpy(&cab[0], "MSCF", 4);
        size_t total = dataStart;
        for (auto& b : blocks) total += 8 + b.size();
        Fmt477Wr32(cab, 8, (uint32_t)total);
        Fmt477Wr32(cab, 16, (uint32_t)coffFiles);
        cab[24] = 3;
        cab[25] = 1;
        Fmt477Wr16(cab, 26, 1);
        Fmt477Wr16(cab, 28, (uint16_t)files.size());
        Fmt477Put32(cab, (uint32_t)dataStart);
        Fmt477Put16(cab, (uint16_t)blocks.size());
        Fmt477Put16(cab, compression);
        uint32_t uoff = 0;
        for (auto& f : files) {
            Fmt477Put32(cab, f.second);
            Fmt477Put32(cab, uoff);
            Fmt477Put16(cab, 0);   // folder 0
            Fmt477Put16(cab, 0);
            Fmt477Put16(cab, 0);
            Fmt477Put16(cab, 0x20);   // archive attribute
            cab += f.first;
            cab.push_back('\0');
            uoff += f.second;
        }
        for (size_t i = 0; i < blocks.size(); ++i) {
            Fmt477Put32(cab, 0);
            Fmt477Put16(cab, (uint16_t)blocks[i].size());
            Fmt477Put16(cab, blockUncomp[i]);
            cab += blocks[i];
        }
        return cab;
    };
    {
        std::string note = "cab index body CabIndexNeedle481\n";
        std::string blob = "BinaryBlob481 not text";
        std::string payload = note + blob;
        std::string cab = makeCab(
            0, { payload }, { (uint16_t)payload.size() },
            { { "note.txt", (uint32_t)note.size() },
              { "blob.bin", (uint32_t)blob.size() } });
        V481ExtractInfo info;
        std::wstring text = V481ExtractCabBytes(cab, &info);
        STCheck(contains(text, L"CabIndexNeedle481") &&
                    !contains(text, L"BinaryBlob481") &&
                    info.entries == 2 && info.textEntries == 1,
                L"4.81.0 CAB stored entries extract into content index",
                L"entries=" + std::to_wstring(info.entries));
        // Same fixture through the file dispatch the parent wires in.
        std::wstring path = Fmt477TempPath(L".cab");
        bool wrote = Fmt477WriteFile(path, cab);
        std::wstring viaFile =
            wrote ? V481ExtractArchiveEntries(path) : std::wstring();
        DeleteFileW(path.c_str());
        STCheck(wrote && contains(viaFile, L"CabIndexNeedle481"),
                L"4.81.0 V481ExtractArchiveEntries file dispatch (.cab)",
                L"");
    }
    {
        std::string note(40000, 'y');
        note.replace(39000, 18, "CabMszipNeedle481!");
        std::vector<std::string> blocks;
        std::vector<uint16_t> uncomp;
        for (size_t at = 0; at < note.size(); at += 32768) {
            size_t take = Fmt477Min(note.size() - at, (size_t)32768);
            blocks.push_back("CK" + Fmt477DeflateStored(
                                        note.substr(at, take)));
            uncomp.push_back((uint16_t)take);
        }
        std::string cab = makeCab(1, blocks, uncomp,
                                  { { "note.txt", (uint32_t)note.size() } });
        V481ExtractInfo info;
        std::wstring text = V481ExtractCabBytes(cab, &info);
        STCheck(contains(text, L"CabMszipNeedle481"),
                L"4.81.0 CAB MSZIP entries extract into content index",
                L"");
    }
    {
        std::string note = "quantum body QuantumNeedle481\n";
        // Garbage Quantum payload (window 18): decode must fail
        // closed — no guessed text. Real fixtures: V482QuantumSelfTest.
        std::string cab = makeCab((uint16_t)((18 << 8) | 2), { note.substr(0, 2) },
                                  { (uint16_t)note.size() },
                                  { { "note.txt", (uint32_t)note.size() } });
        V481ExtractInfo info;
        std::wstring text = V481ExtractCabBytes(cab, &info);
        STCheck(V481QuantumSupported() && text.empty() &&
                    info.skippedUnsupported == 0,
                L"4.82.0 CAB Quantum supported; garbage payload fails "
                L"closed (no guessed text)",
                L"skipped=" + std::to_wstring(info.skippedUnsupported));
    }
    // 7z builder: one folder, one coder, one file.
    auto make7z = [](const std::vector<BYTE>& coderId,
                     const std::string& props, const std::string& packed,
                     uint64_t unpackSize, const std::wstring& name) {
        std::string header;
        header.push_back(0x01);   // kHeader
        header.push_back(0x04);   // kMainStreamsInfo
        header.push_back(0x06);   // kPackInfo
        Fmt477Put7zNum(header, 0);
        Fmt477Put7zNum(header, 1);
        header.push_back(0x09);   // kSize
        Fmt477Put7zNum(header, packed.size());
        header.push_back(0x00);
        header.push_back(0x07);   // kUnpackInfo
        header.push_back(0x0B);   // kFolder
        Fmt477Put7zNum(header, 1);
        header.push_back(0);      // external
        Fmt477Put7zNum(header, 1);   // num coders
        BYTE mainByte = (BYTE)(coderId.size() & 0x0F);
        if (!props.empty()) mainByte |= 0x20;
        header.push_back((char)mainByte);
        for (BYTE b : coderId) header.push_back((char)b);
        if (!props.empty()) {
            Fmt477Put7zNum(header, props.size());
            header += props;
        }
        header.push_back(0x0C);   // kCodersUnpackSize
        Fmt477Put7zNum(header, unpackSize);
        header.push_back(0x00);
        header.push_back(0x00);   // kEnd streams
        header.push_back(0x05);   // kFilesInfo
        Fmt477Put7zNum(header, 1);
        header.push_back(0x11);   // kName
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
        Fmt477Put64(startHeader, packed.size());
        Fmt477Put64(startHeader, header.size());
        Fmt477Put32(startHeader,
                    Fmt477Crc32((const BYTE*)header.data(), header.size()) ^
                        0xFFFFFFFFu);
        Fmt477Put32(file, Fmt477Crc32((const BYTE*)startHeader.data(),
                                      startHeader.size()) ^
                              0xFFFFFFFFu);
        file += startHeader;
        file += packed;
        file += header;
        return file;
    };
    {
        std::string note = "seven zip index SevenZipIndexNeedle481\n";
        std::string seven = make7z({ 0x00 }, "", note, note.size(),
                                   L"note.txt");
        V481ExtractInfo info;
        std::wstring text = V481Extract7zBytes(seven, &info);
        STCheck(contains(text, L"SevenZipIndexNeedle481") &&
                    info.textEntries == 1,
                L"4.81.0 7z Copy entries extract into content index", L"");
    }
    {
        std::string note = "seven zip deflate SevenZipDeflateNeedle481\n";
        std::string packed = Fmt477DeflateStored(note);
        std::string seven = make7z({ 0x04, 0x01, 0x08 }, "", packed,
                                   note.size(), L"note.txt");
        V481ExtractInfo info;
        std::wstring text = V481Extract7zBytes(seven, &info);
        STCheck(contains(text, L"SevenZipDeflateNeedle481"),
                L"4.81.0 7z Deflate entries extract into content index",
                L"");
    }
    {
        // PPMd coder (03 04 01) with order/mem props and garbage packed
        // data: must fail closed and be counted unsupported.
        std::string props;
        props.push_back(8);                    // order
        Fmt477Put32(props, 16u << 20);         // model memory
        std::string seven = make7z({ 0x03, 0x04, 0x01 }, props,
                                   std::string(64, '\x5A'), 4096,
                                   L"note.txt");
        V481ExtractInfo info;
        std::wstring text = V481Extract7zBytes(seven, &info);
        STCheck(!V481PpmdSupported() && text.empty() &&
                    info.skippedUnsupported == 1,
                L"4.81.0 7z PPMd explicitly unsupported (skipped, "
                L"no guessed text)",
                L"skipped=" + std::to_wstring(info.skippedUnsupported));
    }
    {
        // RAR4 stored (correct CRC) + RAR4 compressed (skipped).
        auto makeRar4 = [](uint8_t method, const std::string& text,
                           uint32_t crc) {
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
            Fmt477Put32(rar, (uint32_t)text.size());   // add size (data)
            Fmt477Put32(rar, (uint32_t)text.size());   // pack size
            Fmt477Put32(rar, (uint32_t)text.size());   // unp size
            rar.push_back(2);                          // host OS
            Fmt477Put32(rar, crc);                     // file CRC
            Fmt477Put32(rar, 0);                       // time
            rar.push_back(29);                         // unp ver
            rar.push_back((char)method);
            Fmt477Put16(rar, (uint16_t)name.size());
            Fmt477Put32(rar, 0);                       // attr
            rar += name;
            rar += text;
            Fmt477Put16(rar, 0);
            rar.push_back(0x7B);
            Fmt477Put16(rar, 0);
            Fmt477Put16(rar, 7);
            return rar;
        };
        std::string note = "rar index body RarIndexNeedle481\n";
        uint32_t crc = Fmt477Crc32((const BYTE*)note.data(), note.size()) ^
                       0xFFFFFFFFu;
        V481ExtractInfo info;
        std::wstring text =
            V481ExtractRarBytes(makeRar4(0x30, note, crc), &info);
        STCheck(contains(text, L"RarIndexNeedle481") &&
                    info.textEntries == 1,
                L"4.81.0 RAR4 stored entries extract into content index "
                L"(CRC verified)",
                L"");
        V481ExtractInfo badInfo;
        std::wstring badText =
            V481ExtractRarBytes(makeRar4(0x30, note, crc ^ 1), &badInfo);
        STCheck(badText.empty() && badInfo.textEntries == 0,
                L"4.81.0 RAR4 stored entry with bad CRC fails closed",
                L"");
        V481ExtractInfo compInfo;
        std::wstring compText =
            V481ExtractRarBytes(makeRar4(0x31, note, crc), &compInfo);
        STCheck(compText.empty() && compInfo.skippedUnsupported == 1,
                L"4.81.0 compressed RAR explicitly unsupported "
                L"(proprietary, skipped)",
                L"skipped=" + std::to_wstring(compInfo.skippedUnsupported));
    }
    {
        // RAR5 stored.
        std::string note = "rar5 index body Rar5IndexNeedle481\n";
        std::string name = "note.txt";
        uint32_t crc = Fmt477Crc32((const BYTE*)note.data(), note.size()) ^
                       0xFFFFFFFFu;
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
        Fmt477PutVint(fileHdr, 2);              // type file
        Fmt477PutVint(fileHdr, 0x0002);         // has data
        Fmt477PutVint(fileHdr, note.size());    // data size
        Fmt477PutVint(fileHdr, 0x0004);         // file flags: CRC present
        Fmt477PutVint(fileHdr, note.size());    // unp size
        Fmt477PutVint(fileHdr, 0);              // attribs
        Fmt477Put32(fileHdr, crc);
        Fmt477PutVint(fileHdr, 0);              // comp info: method 0
        Fmt477PutVint(fileHdr, 0);              // host OS
        Fmt477PutVint(fileHdr, name.size());
        fileHdr += name;
        block(fileHdr, note);
        std::string endHdr;
        Fmt477PutVint(endHdr, 5);
        Fmt477PutVint(endHdr, 0);
        Fmt477PutVint(endHdr, 0);
        block(endHdr, "");
        V481ExtractInfo info;
        std::wstring text = V481ExtractRarBytes(rar, &info);
        STCheck(contains(text, L"Rar5IndexNeedle481") &&
                    info.textEntries == 1,
                L"4.81.0 RAR5 stored entries extract into content index "
                L"(CRC verified)",
                L"");
    }
    {
        // Synthetic USN_RECORD_V2 buffer: create, data-overwrite,
        // rename-old, plus a malformed trailing record.
        auto makeRecord = [](uint64_t frn, uint64_t parent, int64_t usn,
                             uint32_t reason, uint32_t attrs,
                             const std::wstring& name) {
            size_t nameBytes = name.size() * 2;
            size_t recordLength = (60 + nameBytes + 7) & ~(size_t)7;
            std::string rec(recordLength, '\0');
            Fmt477Wr32(rec, 0, (uint32_t)recordLength);
            Fmt477Wr16(rec, 4, 2);    // major
            Fmt477Wr16(rec, 6, 0);    // minor
            for (int i = 0; i < 8; ++i) {
                rec[8 + i] = (char)(frn >> (8 * i));
                rec[16 + i] = (char)(parent >> (8 * i));
                rec[24 + i] = (char)((uint64_t)usn >> (8 * i));
            }
            Fmt477Wr32(rec, 40, reason);
            Fmt477Wr32(rec, 52, attrs);
            Fmt477Wr16(rec, 56, (uint16_t)nameBytes);
            Fmt477Wr16(rec, 58, 60);
            for (size_t i = 0; i < name.size(); ++i)
                Fmt477Wr16(rec, 60 + i * 2, (uint16_t)name[i]);
            return rec;
        };
        std::string buf;
        Fmt477Put64(buf, 424242);   // nextUsn
        buf += makeRecord(0x0001000000001234ULL, 0x0001000000000005ULL,
                          1000, kV481UsnFileCreate, 0x20, L"alpha.txt");
        buf += makeRecord(0x0001000000001234ULL, 0x0001000000000005ULL,
                          1008, kV481UsnDataOverwrite | kV481UsnClose,
                          0x20, L"alpha.txt");
        buf += makeRecord(0x0001000000005678ULL, 0x0001000000000099ULL,
                          1016, kV481UsnRenameOldName, 0x10, L"OldDir");
        buf += std::string(64, '\xFF');   // malformed trailing record
        int64_t nextUsn = 0;
        int skipped = 0;
        std::vector<V481UsnRecord> records;
        bool parsed = V481UsnParseBuffer((const BYTE*)buf.data(), buf.size(),
                                         nextUsn, records, &skipped);
        bool fieldsOk = parsed && nextUsn == 424242 && records.size() == 3 &&
                        skipped >= 1 &&
                        records[0].name == L"alpha.txt" &&
                        (records[0].parentFrn &
                         0x0000FFFFFFFFFFFFULL) == 5 &&
                        records[2].IsDir() &&
                        V481UsnClassify(records[0].reason) ==
                            V481UsnUpsert &&
                        V481UsnClassify(records[1].reason) ==
                            V481UsnUpsert &&
                        V481UsnClassify(records[2].reason) ==
                            V481UsnRemove;
        STCheck(fieldsOk,
                L"4.81.0 USN_RECORD_V2 synthetic buffer parse + classify",
                L"records=" + std::to_wstring(records.size()) +
                    L" skipped=" + std::to_wstring(skipped));
        // Coalesce: create then delete of one name collapses to the
        // delete; delete then recreate collapses to the upsert.
        std::vector<V481UsnRecord> batch;
        V481UsnRecord r;
        r.parentFrn = 99;
        r.name = L"temp.txt";
        r.reason = kV481UsnFileCreate;
        batch.push_back(r);
        r.reason = kV481UsnFileDelete;
        batch.push_back(r);
        r.name = L"keep.txt";
        r.reason = kV481UsnFileDelete;
        batch.push_back(r);
        r.reason = kV481UsnFileCreate;
        batch.push_back(r);
        std::vector<V481UsnRecord> coalesced = V481UsnCoalesce(batch);
        STCheck(coalesced.size() == 2 &&
                    V481UsnClassify(coalesced[0].reason) == V481UsnRemove &&
                    V481UsnClassify(coalesced[1].reason) == V481UsnUpsert,
                L"4.81.0 USN batch coalesce (last action per name wins)",
                L"");
        STCheck(V481PathUnderRoot(L"C:\\Docs\\a.txt", L"C:\\Docs") &&
                    V481PathUnderRoot(L"c:\\docs\\sub\\a.txt", L"C:\\Docs\\") &&
                    !V481PathUnderRoot(L"C:\\Docs2\\a.txt", L"C:\\Docs") &&
                    V481PathUnderRoot(L"D:\\anything.txt", L"D:\\") &&
                    V481RootDriveLetter(L"C:\\Docs") == L'C' &&
                    V481RootDriveLetter(L"\\\\server\\share") == 0,
                L"4.81.0 USN root containment + drive-letter mapping",
                L"");
    }
}
#endif  // _WIN32
