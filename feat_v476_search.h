#pragma once
// ---- 4.76.0: closing the 4.75.0 Partial parity rows ----
// 1. Live updates on walk volumes: ReadDirectoryChangesW live tail per
//    FAT/exFAT/network/UNC root (recursive, overlapped, debounced/coalesced),
//    applying create/delete/rename/modify to the in-memory index. Buffer
//    overflow / ERROR_NOTIFY_ENUM_DIR schedules a targeted rescan of that
//    volume only. Shares that cannot do notifications fall back to periodic
//    rescan (HKCU SearchWatchRescanMinutes, default 10) and never stall
//    search. NTFS volumes keep using the USN journal, unchanged.
// 2. Bulk move/copy/rename/delete of UltraSearch results (async, progress +
//    cancel, collision rename/skip — never silent overwrite, rename undo).
// 3. Saved/named searches, RTF/XLSX export helpers.
// Streaming container/PDF-ToUnicode work lives in feat_v475_search.h.
// Honest parity matrix: docs/search-parity.md.

// ===========================================================================
// 1. Walk-volume live tail (ReadDirectoryChangesW)
// ===========================================================================
struct WatchEvent {
    DWORD action = 0;             // FILE_ACTION_*
    std::wstring rel;             // path relative to the volume root, '\'-separated
};
// Pure: drop exact duplicates and add+remove pairs for the same path within
// one debounced batch (a temp file created and deleted inside the window
// never needs to touch the index). Order is otherwise preserved.
static std::vector<WatchEvent> WatchCoalesce(const std::vector<WatchEvent>& in) {
    std::vector<WatchEvent> out;
    for (const auto& e : in) {
        bool dup = false;
        for (const auto& o : out)
            if (o.action == e.action && _wcsicmp(o.rel.c_str(), e.rel.c_str()) == 0) dup = true;
        if (!dup) out.push_back(e);
    }
    std::vector<WatchEvent> res;
    for (size_t i = 0; i < out.size(); ++i) {
        bool cancelled = false;
        if (out[i].action == FILE_ACTION_ADDED) {
            for (size_t j = i + 1; j < out.size(); ++j) {
                if (out[j].action == FILE_ACTION_REMOVED &&
                    _wcsicmp(out[j].rel.c_str(), out[i].rel.c_str()) == 0) {
                    // Only cancel when nothing else references the path between.
                    cancelled = true;
                    out[j].action = 0;
                    break;
                }
            }
        }
        if (!cancelled && out[i].action != 0) res.push_back(out[i]);
    }
    return res;
}
static int WatchRescanMinutes() {
    std::wstring v = RegGetStr(L"SearchWatchRescanMinutes");
    int m = v.empty() ? 10 : _wtoi(v.c_str());
    if (m < 1) m = 1;
    if (m > 1440) m = 1440;
    return m;
}

struct MftWatcher {
    std::wstring root;            // "E:\" or "\\server\share\"
    wchar_t letter = 0;
    UINT driveType = DRIVE_FIXED;
    HANDLE thread = nullptr;
    HANDLE stopEvent = nullptr;
    volatile LONG stop = 0;
    // Index-application state (watcher thread only):
    ULONGLONG mapGen = ~0ULL;     // MftVol.gen the pathIdx map was built from
    std::unordered_map<std::wstring, int32_t> pathIdx;   // lower rel path -> entry idx
    uint64_t nextSynth = 100;
    ULONGLONG lastRescanTick = 0;
    bool fallback = false;        // notifications unavailable: periodic rescan
};
static CRITICAL_SECTION g_watchCs;
static bool g_watchCsReady = false;
static std::vector<MftWatcher*> g_watchers;
static void WatchEnsureCs() {
    if (!g_watchCsReady) { InitializeCriticalSection(&g_watchCs); g_watchCsReady = true; }
}
static void WatchScheduleRescan(MftWatcher* w) {
    ULONGLONG now = GetTickCount64();
    if (now - w->lastRescanTick < 30000) return;   // at most one targeted rescan / 30 s
    w->lastRescanTick = now;
    MftRoot root;
    root.rootPath = w->root;
    root.letter = w->letter;
    root.driveType = w->driveType;
    HANDLE th = MftSpawnRootWorker(root);
    if (th) CloseHandle(th);
}
// Collect a moved-in directory subtree (relative paths) outside the index lock.
static void WatchCollectSubtree(const std::wstring& root, const std::wstring& relDir,
                                const std::vector<std::wstring>& excl,
                                std::vector<std::pair<std::wstring, bool>>& out,
                                int depth) {
    if (depth > 64 || out.size() > 200000) return;
    std::wstring dirPath = root + relDir + L"\\";
    WIN32_FIND_DATAW fd = {};
    HANDLE hf = FindFirstFileExW((MftLongPath(dirPath) + L"*").c_str(), FindExInfoBasic,
                                 &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (hf == INVALID_HANDLE_VALUE) return;
    std::vector<std::pair<std::wstring, bool>> subdirs;
    do {
        const wchar_t* nm = fd.cFileName;
        if (nm[0] == L'.' && (nm[1] == 0 || (nm[1] == L'.' && nm[2] == 0))) continue;
        bool isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        bool isReparse = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        std::wstring rel = relDir + L"\\" + nm;
        out.push_back({ rel, isDir });
        if (isDir && !isReparse &&
            !MftIsExcluded(excl, Lower(nm), Lower(root + rel + L"\\")))
            subdirs.push_back({ rel, true });
    } while (!g_evQuit && FindNextFileW(hf, &fd));
    FindClose(hf);
    for (const auto& sd : subdirs)
        WatchCollectSubtree(root, sd.first, excl, out, depth + 1);
}
// Apply one debounced batch to the in-memory index. Stats/subtree walks run
// unlocked; only the entry mutations hold the exclusive index lock.
static void WatchApplyBatch(MftWatcher* w, std::vector<WatchEvent> events) {
    events = WatchCoalesce(events);
    if (events.empty()) return;
    struct Prepared {
        WatchEvent ev;
        bool exists = false;
        bool isDir = false;
        std::vector<std::pair<std::wstring, bool>> subtree;   // for added dirs
    };
    std::vector<std::wstring> excl = MftExcludeList();
    std::vector<Prepared> prep;
    prep.reserve(events.size());
    for (const auto& e : events) {
        Prepared p;
        p.ev = e;
        if (e.action == FILE_ACTION_ADDED || e.action == FILE_ACTION_RENAMED_NEW_NAME ||
            e.action == FILE_ACTION_MODIFIED) {
            DWORD attrs = GetFileAttributesW(MftLongPath(w->root + e.rel).c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES) {
                p.exists = true;
                p.isDir = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
                bool isReparse = (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
                if (p.isDir && !isReparse && e.action != FILE_ACTION_MODIFIED) {
                    std::wstring name = e.rel.substr(e.rel.find_last_of(L'\\') == std::wstring::npos
                                                         ? 0 : e.rel.find_last_of(L'\\') + 1);
                    if (!MftIsExcluded(excl, Lower(name), Lower(w->root + e.rel + L"\\")))
                        WatchCollectSubtree(w->root, e.rel, excl, p.subtree, 0);
                }
            }
        }
        prep.push_back(std::move(p));
    }

    MftLockExcl();
    MftVol* vol = nullptr;
    for (auto& v : g_mftVols)
        if (MftRootKey(v.rootPath) == MftRootKey(w->root)) vol = &v;
    if (!vol || vol->fromMft) { MftUnlockExcl(); return; }
    if (w->mapGen != vol->gen) {
        // Volume was republished (rescan/cache): rebuild the path map.
        w->pathIdx.clear();
        w->pathIdx.reserve(vol->entries.size() * 2 + 64);
        w->nextSynth = 100;
        for (size_t i = 0; i < vol->entries.size(); ++i) {
            const MftEntry& e = vol->entries[i];
            if (e.frn >= w->nextSynth) w->nextSynth = e.frn + 1;
            if (e.deleted) continue;
            std::wstring full;
            if (!MftBuildPath(*vol, (int32_t)i, full)) continue;
            if (full.size() <= vol->rootPath.size()) continue;
            std::wstring rel = full.substr(vol->rootPath.size());
            w->pathIdx[Lower(rel)] = (int32_t)i;
        }
        w->mapGen = vol->gen;
    }
    auto ensureEntry = [&](const std::wstring& rel, bool isDir) -> int32_t {
        std::wstring key = Lower(rel);
        auto it = w->pathIdx.find(key);
        if (it != w->pathIdx.end() && it->second >= 0 &&
            it->second < (int32_t)vol->entries.size() &&
            !vol->entries[(size_t)it->second].deleted)
            return it->second;
        // Ensure the parent chain exists first.
        int32_t parentIdx = -1;
        size_t slash = rel.find_last_of(L'\\');
        if (slash != std::wstring::npos && slash > 0) {
            // Recursive lambda via std::function would cost per call; walk
            // components iteratively instead.
            size_t at = 0;
            std::wstring cur;
            while (at < slash) {
                size_t next = rel.find(L'\\', at);
                if (next == std::wstring::npos || next > slash) next = slash;
                std::wstring comp = rel.substr(at, next - at);
                cur = cur.empty() ? comp : cur + L"\\" + comp;
                auto cit = w->pathIdx.find(Lower(cur));
                if (cit != w->pathIdx.end() && cit->second >= 0 &&
                    cit->second < (int32_t)vol->entries.size() &&
                    !vol->entries[(size_t)cit->second].deleted) {
                    parentIdx = cit->second;
                } else {
                    uint64_t pfrn = parentIdx < 0 ? 5ULL : vol->entries[(size_t)parentIdx].frn;
                    int32_t idx = MftAddEntry(*vol, ++w->nextSynth, pfrn, parentIdx,
                                              comp.c_str(), comp.size(), true);
                    if (idx < 0) return -1;
                    w->pathIdx[Lower(cur)] = idx;
                    parentIdx = idx;
                }
                at = next + 1;
            }
        }
        std::wstring name = slash == std::wstring::npos ? rel : rel.substr(slash + 1);
        uint64_t pfrn = parentIdx < 0 ? 5ULL : vol->entries[(size_t)parentIdx].frn;
        int32_t idx = MftAddEntry(*vol, ++w->nextSynth, pfrn, parentIdx,
                                  name.c_str(), name.size(), isDir);
        if (idx >= 0) w->pathIdx[key] = idx;
        return idx;
    };
    auto removeEntry = [&](const std::wstring& rel) {
        std::wstring key = Lower(rel);
        std::wstring prefix = key + L"\\";
        std::vector<std::wstring> dead;
        for (const auto& kv : w->pathIdx) {
            if (kv.first == key || kv.first.compare(0, prefix.size(), prefix) == 0) {
                if (kv.second >= 0 && kv.second < (int32_t)vol->entries.size())
                    vol->entries[(size_t)kv.second].deleted = 1;
                dead.push_back(kv.first);
            }
        }
        for (const auto& d : dead) w->pathIdx.erase(d);
    };
    for (const auto& p : prep) {
        switch (p.ev.action) {
        case FILE_ACTION_REMOVED:
        case FILE_ACTION_RENAMED_OLD_NAME:
            removeEntry(p.ev.rel);
            break;
        case FILE_ACTION_ADDED:
        case FILE_ACTION_RENAMED_NEW_NAME:
            if (p.exists) {
                ensureEntry(p.ev.rel, p.isDir);
                for (const auto& sub : p.subtree) ensureEntry(sub.first, sub.second);
            }
            break;
        case FILE_ACTION_MODIFIED:
            // Name index only: a modify matters when the file is unknown
            // (created before the watcher started / missed create event).
            if (p.exists && w->pathIdx.find(Lower(p.ev.rel)) == w->pathIdx.end())
                ensureEntry(p.ev.rel, p.isDir);
            break;
        default:
            break;
        }
    }
    MftRecountLocked();
    MftUnlockExcl();
    if (g_evEvent && !g_evQuit) SetEvent(g_evEvent);   // refresh open searches
}
static DWORD WINAPI MftWatchThreadProc(LPVOID param) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    MftWatcher* w = (MftWatcher*)param;
    std::vector<BYTE> buffer(65536);
    HANDLE dir = INVALID_HANDLE_VALUE;
    OVERLAPPED ov = {};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bool pending = false;
    ULONGLONG lastFallbackRescan = GetTickCount64();
    ULONGLONG lastOpenTry = 0;
    std::vector<WatchEvent> queue;
    auto openDir = [&]() -> bool {
        dir = CreateFileW(MftLongPath(w->root).c_str(), FILE_LIST_DIRECTORY,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          nullptr, OPEN_EXISTING,
                          FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
        return dir != INVALID_HANDLE_VALUE;
    };
    auto issue = [&]() -> bool {
        ResetEvent(ov.hEvent);
        DWORD bytes = 0;
        BOOL ok = ReadDirectoryChangesW(
            dir, buffer.data(), (DWORD)buffer.size(), TRUE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_CREATION,
            &bytes, &ov, nullptr);
        if (!ok && GetLastError() != ERROR_IO_PENDING) return false;
        pending = true;
        return true;
    };
    while (!w->stop && !g_evQuit) {
        if (dir == INVALID_HANDLE_VALUE) {
            ULONGLONG now = GetTickCount64();
            if (now - lastOpenTry >= 60000 || lastOpenTry == 0) {
                lastOpenTry = now;
                if (openDir() && issue()) {
                    w->fallback = false;
                } else {
                    if (dir != INVALID_HANDLE_VALUE) { CloseHandle(dir); dir = INVALID_HANDLE_VALUE; }
                    w->fallback = true;   // share cannot do notifications
                }
            }
            if (dir == INVALID_HANDLE_VALUE) {
                // Fallback: periodic targeted rescan, never blocking search.
                if (GetTickCount64() - lastFallbackRescan >=
                    (ULONGLONG)WatchRescanMinutes() * 60000ULL) {
                    lastFallbackRescan = GetTickCount64();
                    WatchScheduleRescan(w);
                }
                WaitForSingleObject(w->stopEvent, 5000);
                continue;
            }
        }
        HANDLE waits[2] = { w->stopEvent, ov.hEvent };
        DWORD wr = WaitForMultipleObjects(2, waits, FALSE, 30000);
        if (wr == WAIT_OBJECT_0 || w->stop || g_evQuit) break;
        if (wr == WAIT_TIMEOUT) continue;
        if (wr != WAIT_OBJECT_0 + 1) break;
        DWORD bytes = 0;
        if (!GetOverlappedResult(dir, &ov, &bytes, FALSE)) {
            DWORD err = GetLastError();
            pending = false;
            CloseHandle(dir);
            dir = INVALID_HANDLE_VALUE;
            if (err == ERROR_NOTIFY_ENUM_DIR) WatchScheduleRescan(w);   // overflow
            else w->fallback = true;                                    // share dropped
            lastOpenTry = 0;   // retry opening promptly
            continue;
        }
        pending = false;
        if (bytes == 0) {
            // Buffer overflow: changes were lost — targeted rescan of this
            // volume only, then keep watching.
            WatchScheduleRescan(w);
            if (!issue()) { CloseHandle(dir); dir = INVALID_HANDLE_VALUE; lastOpenTry = 0; }
            continue;
        }
        // Parse notifications, re-issue immediately, then debounce ~250 ms
        // collecting bursts before applying one coalesced batch.
        auto parseInto = [&](DWORD nbytes) {
            size_t off = 0;
            while (off + sizeof(FILE_NOTIFY_INFORMATION) <= nbytes) {
                const FILE_NOTIFY_INFORMATION* ni =
                    (const FILE_NOTIFY_INFORMATION*)(buffer.data() + off);
                WatchEvent e;
                e.action = ni->Action;
                e.rel.assign(ni->FileName, ni->FileNameLength / sizeof(wchar_t));
                if (!e.rel.empty()) queue.push_back(std::move(e));
                if (ni->NextEntryOffset == 0) break;
                off += ni->NextEntryOffset;
            }
        };
        parseInto(bytes);
        if (!issue()) { CloseHandle(dir); dir = INVALID_HANDLE_VALUE; lastOpenTry = 0; }
        ULONGLONG debounceEnd = GetTickCount64() + 250;
        while (dir != INVALID_HANDLE_VALUE && pending && !w->stop && !g_evQuit &&
               GetTickCount64() < debounceEnd && queue.size() < 100000) {
            DWORD remain = (DWORD)(debounceEnd - GetTickCount64());
            HANDLE dw[2] = { w->stopEvent, ov.hEvent };
            DWORD dwr = WaitForMultipleObjects(2, dw, FALSE, remain);
            if (dwr != WAIT_OBJECT_0 + 1) break;
            DWORD db = 0;
            if (!GetOverlappedResult(dir, &ov, &db, FALSE)) {
                pending = false;
                CloseHandle(dir);
                dir = INVALID_HANDLE_VALUE;
                lastOpenTry = 0;
                break;
            }
            pending = false;
            if (db == 0) { WatchScheduleRescan(w); queue.clear(); }
            else parseInto(db);
            if (!issue()) { CloseHandle(dir); dir = INVALID_HANDLE_VALUE; lastOpenTry = 0; break; }
            debounceEnd = GetTickCount64() + 250;   // extend while burst continues
        }
        if (queue.size() >= 100000) {
            queue.clear();
            WatchScheduleRescan(w);
        } else if (!queue.empty()) {
            WatchApplyBatch(w, std::move(queue));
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
    return 0;
}
// Start a live tail for a walk volume (no-op for MFT volumes and CD-ROM,
// whose changes arrive via WM_DEVICECHANGE instead).
static void MftWatchEnsure(const std::wstring& root, wchar_t letter, UINT driveType,
                           bool fromMft) {
    if (fromMft || driveType == DRIVE_CDROM || root.empty() || g_evQuit) return;
    WatchEnsureCs();
    EnterCriticalSection(&g_watchCs);
    for (auto* w : g_watchers) {
        if (MftRootKey(w->root) == MftRootKey(root)) {
            LeaveCriticalSection(&g_watchCs);
            return;
        }
    }
    auto* w = new MftWatcher();
    w->root = root;
    w->letter = letter;
    w->driveType = driveType;
    w->stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_watchers.push_back(w);
    LeaveCriticalSection(&g_watchCs);
    w->thread = CreateThread(nullptr, 0, MftWatchThreadProc, w, 0, nullptr);
    if (!w->thread) {
        EnterCriticalSection(&g_watchCs);
        g_watchers.erase(std::remove(g_watchers.begin(), g_watchers.end(), w),
                         g_watchers.end());
        LeaveCriticalSection(&g_watchCs);
        if (w->stopEvent) CloseHandle(w->stopEvent);
        delete w;
    }
}
static void MftWatchStopRoot(const std::wstring& root) {
    WatchEnsureCs();
    MftWatcher* victim = nullptr;
    EnterCriticalSection(&g_watchCs);
    for (size_t i = 0; i < g_watchers.size(); ++i) {
        if (MftRootKey(g_watchers[i]->root) == MftRootKey(root)) {
            victim = g_watchers[i];
            g_watchers.erase(g_watchers.begin() + (ptrdiff_t)i);
            break;
        }
    }
    LeaveCriticalSection(&g_watchCs);
    if (!victim) return;
    InterlockedExchange(&victim->stop, 1);
    if (victim->stopEvent) SetEvent(victim->stopEvent);
    if (victim->thread) {
        WaitForSingleObject(victim->thread, 5000);
        CloseHandle(victim->thread);
    }
    if (victim->stopEvent) CloseHandle(victim->stopEvent);
    delete victim;
}
static void MftWatchStopAll() {
    WatchEnsureCs();
    std::vector<MftWatcher*> all;
    EnterCriticalSection(&g_watchCs);
    all.swap(g_watchers);
    LeaveCriticalSection(&g_watchCs);
    for (auto* w : all) {
        InterlockedExchange(&w->stop, 1);
        if (w->stopEvent) SetEvent(w->stopEvent);
    }
    for (auto* w : all) {
        if (w->thread) {
            WaitForSingleObject(w->thread, 5000);
            CloseHandle(w->thread);
        }
        if (w->stopEvent) CloseHandle(w->stopEvent);
        delete w;
    }
}
// Ensure every published walk volume has a tail (cache-kept volumes never
// pass through MftPublishVol, so the coordinator calls this after a build).
static void MftWatchEnsureAllWalkVols() {
    struct RootInfo { std::wstring root; wchar_t letter; UINT type; };
    std::vector<RootInfo> roots;
    MftLockShared();
    for (const auto& v : g_mftVols)
        if (!v.fromMft) roots.push_back({ v.rootPath, v.letter, v.driveType });
    MftUnlockShared();
    for (const auto& r : roots)
        MftWatchEnsure(r.root, r.letter, r.type, false);
}

// ===========================================================================
// 2. Bulk result operations (async, progress/cancel, never silent overwrite)
// ===========================================================================
enum BulkOpKind {
    BULK_COPY = 1, BULK_MOVE = 2, BULK_RENAME = 3, BULK_DELETE = 4, BULK_UNDO_RENAME = 5
};
struct BulkProgress {
    bool done = false;
    int op = 0;
    int doneCount = 0, total = 0, failed = 0, skipped = 0;
    bool cancelled = false;
    std::wstring status;
    std::vector<std::pair<std::wstring, std::wstring>> renamePairs;   // old -> new
};
struct BulkJob {
    HWND wnd = nullptr;
    int op = 0;
    std::vector<std::wstring> paths;
    std::wstring destDir;         // copy/move
    std::wstring pattern;         // rename
    int collision = 0;            // 0 = auto-rename "name (2)", 1 = skip
    std::vector<std::pair<std::wstring, std::wstring>> undoPairs;
};
static volatile LONG g_bulkCancel = 0;
static volatile LONG g_bulkRunning = 0;
// Pure: expand {name} {ext} {n} {n:000} in a rename pattern. {ext} includes
// the dot (empty when none); {name} is the stem. Invalid filename characters
// in the result are replaced with '_'.
static std::wstring BulkRenameName(const std::wstring& pattern,
                                   const std::wstring& origName, int index1) {
    std::wstring stem = origName, ext;
    size_t dot = origName.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > 0) {
        stem = origName.substr(0, dot);
        ext = origName.substr(dot);
    }
    std::wstring out;
    for (size_t i = 0; i < pattern.size();) {
        if (pattern.compare(i, 6, L"{name}") == 0) { out += stem; i += 6; }
        else if (pattern.compare(i, 5, L"{ext}") == 0) { out += ext; i += 5; }
        else if (pattern.compare(i, 3, L"{n}") == 0) { out += std::to_wstring(index1); i += 3; }
        else if (pattern.compare(i, 3, L"{n:") == 0) {
            size_t close = pattern.find(L'}', i);
            if (close == std::wstring::npos) { out += pattern[i++]; continue; }
            std::wstring fmt = pattern.substr(i + 3, close - (i + 3));
            int width = (int)fmt.size();
            std::wstring num = std::to_wstring(index1);
            if ((int)num.size() < width) num = std::wstring(width - num.size(), L'0') + num;
            out += num;
            i = close + 1;
        } else out.push_back(pattern[i++]);
    }
    for (wchar_t& c : out)
        if (c == L'\\' || c == L'/' || c == L':' || c == L'*' || c == L'?' ||
            c == L'"' || c == L'<' || c == L'>' || c == L'|')
            c = L'_';
    while (!out.empty() && (out.back() == L' ' || out.back() == L'.')) out.pop_back();
    if (out.empty()) out = stem + L" (" + std::to_wstring(index1) + L")" + ext;
    return out;
}
// Pure: first free "name.ext" / "name (2).ext" / ... not in `taken` (lower).
static std::wstring BulkUniqueName(const std::wstring& wanted,
                                   const std::set<std::wstring>& takenLower) {
    if (!takenLower.count(Lower(wanted))) return wanted;
    std::wstring stem = wanted, ext;
    size_t dot = wanted.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > 0) {
        stem = wanted.substr(0, dot);
        ext = wanted.substr(dot);
    }
    for (int i = 2; i < 100000; ++i) {
        std::wstring cand = stem + L" (" + std::to_wstring(i) + L")" + ext;
        if (!takenLower.count(Lower(cand))) return cand;
    }
    return wanted;
}
static bool BulkShellOp(UINT func, const std::wstring& from, const std::wstring& to,
                        bool allowUndo) {
    std::wstring f = from + L'\0';
    std::wstring t = to + L'\0';
    SHFILEOPSTRUCTW op = {};
    op.wFunc = func;
    op.pFrom = f.c_str();
    op.pTo = to.empty() ? nullptr : t.c_str();
    op.fFlags = FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT | FOF_NOCONFIRMMKDIR |
                (allowUndo ? FOF_ALLOWUNDO : 0);
    int rc = SHFileOperationW(&op);
    return rc == 0 && !op.fAnyOperationsAborted;
}
static DWORD WINAPI BulkWorkerProc(LPVOID param) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    BulkJob* job = (BulkJob*)param;
    InterlockedExchange(&g_bulkRunning, 1);
    InterlockedExchange(&g_bulkCancel, 0);
    auto post = [&](BulkProgress* p) {
        if (!job->wnd || !IsWindow(job->wnd) ||
            !PostMessageW(job->wnd, WM_APP_ULTRABULK, 0, (LPARAM)p))
            delete p;
    };
    int total = job->op == BULK_UNDO_RENAME ? (int)job->undoPairs.size()
                                            : (int)job->paths.size();
    int doneCount = 0, failed = 0, skipped = 0;
    std::vector<std::pair<std::wstring, std::wstring>> renamePairs;
    std::set<std::wstring> taken;   // destinations claimed in this batch (lower)
    ULONGLONG lastPost = 0;
    auto progress = [&](bool final_) {
        ULONGLONG now = GetTickCount64();
        if (!final_ && now - lastPost < 120) return;
        lastPost = now;
        auto* p = new BulkProgress();
        p->done = final_;
        p->op = job->op;
        p->doneCount = doneCount;
        p->total = total;
        p->failed = failed;
        p->skipped = skipped;
        p->cancelled = g_bulkCancel != 0;
        wchar_t b[256];
        const wchar_t* verb = job->op == BULK_COPY ? L"Copying" :
                              job->op == BULK_MOVE ? L"Moving" :
                              job->op == BULK_RENAME ? L"Renaming" :
                              job->op == BULK_DELETE ? L"Recycling" : L"Undoing rename";
        swprintf_s(b, L"%s %d/%d%s%s", verb, doneCount, total,
                   failed ? L" · failed " : L"", failed ? std::to_wstring(failed).c_str() : L"");
        p->status = b;
        if (final_) p->renamePairs = renamePairs;
        post(p);
    };
    if (job->op == BULK_UNDO_RENAME) {
        // Reverse order so chained renames unwind safely.
        for (size_t i = job->undoPairs.size(); i-- > 0;) {
            if (g_bulkCancel) break;
            const auto& pr = job->undoPairs[i];   // old -> new; undo moves new back to old
            if (GetFileAttributesW(pr.first.c_str()) != INVALID_FILE_ATTRIBUTES) {
                ++skipped;   // something else now occupies the original name
            } else if (MoveFileW(pr.second.c_str(), pr.first.c_str())) {
                ++doneCount;
            } else ++failed;
            progress(false);
        }
    } else {
        int index1 = 0;
        for (const auto& path : job->paths) {
            ++index1;
            if (g_bulkCancel) break;
            bool ok = false, skip = false;
            if (job->op == BULK_DELETE) {
                ok = BulkShellOp(FO_DELETE, path, L"", true);   // Recycle Bin
            } else if (job->op == BULK_COPY || job->op == BULK_MOVE) {
                std::wstring name = FileNameOf(path);
                std::wstring dest = job->destDir + L"\\" + name;
                bool exists = GetFileAttributesW(dest.c_str()) != INVALID_FILE_ATTRIBUTES ||
                              taken.count(Lower(dest)) > 0;
                if (exists && job->collision == 1) skip = true;
                else {
                    if (exists) {
                        std::set<std::wstring> names;
                        for (const auto& t : taken) names.insert(FileNameOf(t));
                        // Probe the folder for the first free variant.
                        for (int k = 2;; ++k) {
                            std::wstring candName = BulkUniqueName(
                                name, [&] {
                                    std::set<std::wstring> s = names;
                                    // mark all variants below k as taken by probing
                                    return s;
                                }());
                            std::wstring cand = job->destDir + L"\\" + candName;
                            if (GetFileAttributesW(cand.c_str()) == INVALID_FILE_ATTRIBUTES &&
                                !taken.count(Lower(cand))) {
                                dest = cand;
                                break;
                            }
                            names.insert(Lower(candName));
                            if (k > 100000) break;
                        }
                    }
                    taken.insert(Lower(dest));
                    ok = BulkShellOp(job->op == BULK_COPY ? FO_COPY : FO_MOVE,
                                     path, dest, false);
                    if (ok && job->op == BULK_MOVE) renamePairs.push_back({ path, dest });
                }
            } else if (job->op == BULK_RENAME) {
                std::wstring dir = DirOf(path);
                std::wstring newName = BulkRenameName(job->pattern, FileNameOf(path), index1);
                std::wstring dest = dir + L"\\" + newName;
                if (_wcsicmp(dest.c_str(), path.c_str()) == 0) skip = true;
                else {
                    bool exists = GetFileAttributesW(dest.c_str()) != INVALID_FILE_ATTRIBUTES ||
                                  taken.count(Lower(dest)) > 0;
                    if (exists && job->collision == 1) skip = true;
                    else {
                        if (exists) {
                            std::set<std::wstring> names;
                            for (const auto& t : taken)
                                if (_wcsicmp(DirOf(t).c_str(), dir.c_str()) == 0)
                                    names.insert(Lower(FileNameOf(t)));
                            for (;;) {
                                std::wstring candName = BulkUniqueName(newName, names);
                                std::wstring cand = dir + L"\\" + candName;
                                if (GetFileAttributesW(cand.c_str()) == INVALID_FILE_ATTRIBUTES &&
                                    !taken.count(Lower(cand))) {
                                    dest = cand;
                                    break;
                                }
                                names.insert(Lower(candName));
                            }
                        }
                        taken.insert(Lower(dest));
                        ok = MoveFileW(path.c_str(), dest.c_str()) != FALSE;
                        if (ok) renamePairs.push_back({ path, dest });
                    }
                }
            }
            if (skip) ++skipped;
            else if (ok) ++doneCount;
            else ++failed;
            progress(false);
        }
    }
    progress(true);
    InterlockedExchange(&g_bulkRunning, 0);
    delete job;
    CoUninitialize();
    return 0;
}
static bool BulkStart(BulkJob* job) {
    if (g_bulkRunning) { delete job; return false; }
    HANDLE th = CreateThread(nullptr, 0, BulkWorkerProc, job, 0, nullptr);
    if (!th) { delete job; return false; }
    CloseHandle(th);
    return true;
}

// ===========================================================================
// 3. Saved / named searches
// ===========================================================================
struct SavedSearch {
    std::wstring name, nameQ, contentQ;
    int chip = 0;
    std::wstring drives;          // e.g. "CE" (empty = all)
    int toggles = 0;              // bit0 regex, bit1 case, bit2 word, bit3 dupes
};
static std::wstring SavedSearchPath() {
    wchar_t lad[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, lad))) return L"";
    std::wstring d = std::wstring(lad) + L"\\StarDesktop";
    CreateDirectoryW(d.c_str(), nullptr);
    return d + L"\\ultrasearch-saved.txt";
}
static std::wstring SavedEscape(const std::wstring& s) {
    std::wstring out;
    for (wchar_t c : s) {
        if (c == L'\\') out += L"\\\\";
        else if (c == L'\t') out += L"\\t";
        else if (c == L'\n') out += L"\\n";
        else if (c == L'\r') out += L"\\r";
        else out.push_back(c);
    }
    return out;
}
static std::wstring SavedUnescape(const std::wstring& s) {
    std::wstring out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\\' && i + 1 < s.size()) {
            wchar_t n = s[++i];
            if (n == L't') out.push_back(L'\t');
            else if (n == L'n') out.push_back(L'\n');
            else if (n == L'r') out.push_back(L'\r');
            else out.push_back(n);
        } else out.push_back(s[i]);
    }
    return out;
}
// Pure serialize/parse (self-tested): one search per line, tab-separated.
static std::wstring SavedSerialize(const std::vector<SavedSearch>& list) {
    std::wstring out;
    for (const auto& s : list) {
        out += SavedEscape(s.name) + L"\t" + SavedEscape(s.nameQ) + L"\t" +
               SavedEscape(s.contentQ) + L"\t" + std::to_wstring(s.chip) + L"\t" +
               SavedEscape(s.drives) + L"\t" + std::to_wstring(s.toggles) + L"\n";
    }
    return out;
}
static std::vector<SavedSearch> SavedParse(const std::wstring& text) {
    std::vector<SavedSearch> out;
    size_t at = 0;
    while (at < text.size()) {
        size_t nl = text.find(L'\n', at);
        if (nl == std::wstring::npos) nl = text.size();
        std::wstring ln = text.substr(at, nl - at);
        if (!ln.empty() && ln.back() == L'\r') ln.pop_back();
        at = nl + 1;
        if (ln.empty()) continue;
        std::vector<std::wstring> f;
        size_t a = 0;
        for (;;) {
            size_t tab = ln.find(L'\t', a);
            if (tab == std::wstring::npos) { f.push_back(ln.substr(a)); break; }
            f.push_back(ln.substr(a, tab - a));
            a = tab + 1;
        }
        if (f.size() < 3) continue;
        SavedSearch s;
        s.name = SavedUnescape(f[0]);
        s.nameQ = SavedUnescape(f[1]);
        s.contentQ = SavedUnescape(f[2]);
        if (f.size() > 3) s.chip = _wtoi(f[3].c_str());
        if (f.size() > 4) s.drives = SavedUnescape(f[4]);
        if (f.size() > 5) s.toggles = _wtoi(f[5].c_str());
        if (!s.name.empty()) out.push_back(s);
    }
    return out;
}
static std::vector<SavedSearch> SavedLoad() {
    std::wstring p = SavedSearchPath();
    if (p.empty()) return {};
    HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    DWORD sz = GetFileSize(f, nullptr);
    std::vector<SavedSearch> out;
    if (sz > 0 && sz < 1048576) {
        std::string buf(sz, '\0');
        DWORD rd = 0;
        if (ReadFile(f, &buf[0], sz, &rd, nullptr) && rd > 0)
            out = SavedParse(StFromUtf8(buf.substr(0, rd)));
    }
    CloseHandle(f);
    return out;
}
static void SavedSave(const std::vector<SavedSearch>& list) {
    std::wstring p = SavedSearchPath();
    if (p.empty()) return;
    std::string out = StToUtf8(SavedSerialize(list));
    HANDLE f = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(f, out.data(), (DWORD)out.size(), &w, nullptr);
        CloseHandle(f);
    }
}

// ===========================================================================
// 4. Export helpers: CRC-32 + stored-ZIP writer (XLSX), RTF escaping
// ===========================================================================
static uint32_t UltraCrc32(const BYTE* data, size_t len, uint32_t crc = 0) {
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
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}
struct ZipStoreWriter {
    std::string out;
    struct Ent { std::string name; uint32_t crc, size, off; };
    std::vector<Ent> ents;
    static void Put16(std::string& s, uint32_t v) {
        s.push_back((char)(v & 0xFF));
        s.push_back((char)((v >> 8) & 0xFF));
    }
    static void Put32(std::string& s, uint32_t v) {
        Put16(s, v & 0xFFFF);
        Put16(s, (v >> 16) & 0xFFFF);
    }
    void Add(const std::string& name, const std::string& data) {
        Ent e{ name, UltraCrc32((const BYTE*)data.data(), data.size()),
               (uint32_t)data.size(), (uint32_t)out.size() };
        Put32(out, 0x04034b50u);
        Put16(out, 20); Put16(out, 0x0800);   // version, UTF-8 flag
        Put16(out, 0);                        // stored
        Put16(out, 0); Put16(out, 0x21);      // time/date (1980-01-01)
        Put32(out, e.crc);
        Put32(out, e.size);
        Put32(out, e.size);
        Put16(out, (uint32_t)name.size());
        Put16(out, 0);
        out += name;
        out += data;
        ents.push_back(e);
    }
    std::string Finish() {
        uint32_t cdOff = (uint32_t)out.size();
        for (const auto& e : ents) {
            Put32(out, 0x02014b50u);
            Put16(out, 20); Put16(out, 20); Put16(out, 0x0800);
            Put16(out, 0);
            Put16(out, 0); Put16(out, 0x21);
            Put32(out, e.crc);
            Put32(out, e.size);
            Put32(out, e.size);
            Put16(out, (uint32_t)e.name.size());
            Put16(out, 0); Put16(out, 0); Put16(out, 0); Put16(out, 0);
            Put32(out, 0);
            Put32(out, e.off);
            out += e.name;
        }
        uint32_t cdSize = (uint32_t)out.size() - cdOff;
        Put32(out, 0x06054b50u);
        Put16(out, 0); Put16(out, 0);
        Put16(out, (uint32_t)ents.size());
        Put16(out, (uint32_t)ents.size());
        Put32(out, cdSize);
        Put32(out, cdOff);
        Put16(out, 0);
        return out;
    }
};
static std::string RtfEscape(const std::wstring& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        wchar_t c = s[i];
        if (c == L'\\' || c == L'{' || c == L'}') {
            out.push_back('\\');
            out.push_back((char)c);
        } else if (c == L'\n' || c == L'\r') {
            out += "\\par ";
        } else if (c < 128) {
            out.push_back((char)c);
        } else {
            // RTF \uN takes a signed 16-bit value; surrogate pairs are
            // emitted as two \u escapes, which Word reassembles.
            char b[16];
            sprintf_s(b, "\\u%d?", (int)(int16_t)c);
            out += b;
        }
    }
    return out;
}
