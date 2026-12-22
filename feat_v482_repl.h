#pragma once
// ============================================================================
// 4.82.0 slice 3: central-index replication. feat_v482_repl.h (NEW file only;
// parent wires commands/admin/settings/search-merge -- snippets at the end).
//
// INCLUDE SITE (exact): main.cpp immediately AFTER
//   #include "feat_v481_index.h"        (line 9626 in the 4.81.0 tree)
// i.e. after feat_v481_net2.h (user accounts) and feat_v481_index.h. That is
// the first point where everything reused below exists. Nothing here runs by
// itself: no listener, thread, registry write or file write happens until the
// parent wires the snippets AND the user runs `:indexserver repl on`.
// Replication is OFF BY DEFAULT (ReplOn absent = off), exactly like the
// central-index server itself; serving/pulling also still needs
// `:indexserver on` with a master token (same :8975 plain / :8977 TLS
// listeners, same private-IP-only check in Idx478HandleConnection).
//
// What replicates (and what does not):
//   * Filename-index rows enumerated from this host's MFT/walk volumes
//     (g_mftVols entries via MftBuildPath): path/name/dir/ext/isDir + the
//     volume stale flag. MftEntry carries NO size/mtime, so name rows ship
//     size=0/mtime=0 ("unknown", same as a name search result before stat).
//   * Content-index rows from g_ci477 docs (alive only): path/size/mtime +
//     snippetSrc capped at 512 chars. The inverted index itself (terms /
//     postings / positions) does NOT replicate, so content search over
//     replicated rows is substring-over-snippet, not phrase/stem/fuzzy
//     full-text. Labelled as such in status/admin/help text below.
//   * Per-user search tokens (sdu_, IndexUsers481) NEVER replicate and are
//     explicitly rejected on replication endpoints; replication tokens
//     (sdr_, ReplTokens482, SHA-256-hashed at rest like 4.81 user tokens,
//     shown once, revocable next-request) are rejected on /index/search
//     and /admin by the unchanged Idx481Authorize. Master token also works
//     for replication. Empty master token denies everyone (existing
//     invariant: the server refuses to start without one).
//
// Model: single-writer per host. A row key is (origin host, kind, lower
// path); only the origin host's export may create/update/delete its rows
// (a row whose origin differs from the export header host is rejected, and
// an export claiming OUR host id is rejected as a clone). No transitive
// relay: a peer syncs directly with each origin. Merge is last-writer by
// (row timestamp, origin host, origin sequence); deletes travel as
// tombstones. Replicated rows are searchable locally and marked
// "[host] dir" + matchWhere "Replica @ host" / "Content replica @ host",
// with " (stale)" when the origin marked the row stale or the origin has
// not synced within the stale window -- stale marking is preserved, never
// silently freshened.
//
// Wire format: versioned JSON-lines (application/x-ndjson), UTF-8.
//   Header: {"sdrepl":1,"type":"snapshot"|"delta","host":"PC1-abc123",
//            "seq":N,"since":N,"ts":unix,"rows":N,"complete":bool,
//            "more":bool,"needSnapshot":bool,"kinds":"nc"}
//   Row:    {"h":host,"k":"n"|"c","p":fullPath,"name":..,"dir":..,
//            "ext":..,"size":N,"mtime":"N" (string: FILETIME exceeds the
//            exact-integer range of a JSON double),"isDir":bool,
//            "snip":..,"stale":bool,"seq":N,"ts":unix,"del":bool}
// seq is the origin's monotonic change sequence (generation). Delta =
// origin rows with seq > since, in seq order, paged by row/byte caps
// (header seq = last row included, "more":true while pages remain; first
// sync is delta since=0). Snapshot = live origin rows only; a COMPLETE
// snapshot replaces the origin's set (absent rows with seq <= header seq
// are deleted), an incomplete (capped) one only merges. If a peer's since
// is behind the tombstone-prune horizon (or ahead of us: our store was
// reset) delta answers needSnapshot and the client falls back to snapshot
// then delta. Endpoints on the existing listeners:
//   GET  /index/repl/delta?since=N     pull delta page
//   GET  /index/repl/snapshot          pull snapshot
//   POST /index/repl/push              push a delta body (same format);
//                                      replies {"ok":true,"appliedSeq":N,..}
// Pull is the primary direction; push is the same export/apply pair over
// POST and needs the parent to raise the handler's 64 KiB POST-body cap
// for this one path (snippet W3) or large pushes will truncate.
//
// Caps (hard, labelled when hit): 250,000 rows/store, 50,000 rows and
// 32 MiB per export page, 512-char snippets, 1024-char paths, 128 pages
// per sync direction. A filename index larger than the row cap replicates
// incompletely (snapshot complete=false; refresh never tombstones rows it
// could not enumerate) -- status says so via the row counts.
//
// Settings (registry HKCU\Software\StarDesktop; parent adds to
// feat_v479_settings.h settings-test lists, snippet W8):
//   ReplOn            DWORD, absent/0 = OFF (default), 1 = on.
//   ReplPeers         string, one peer per line:
//                     host|port|tls(0/1)|pin|lastSeq|pushSeq|lastSyncUnix|
//                     originHostId|token   (token last; originHostId is
//                     learned on first sync and pinned thereafter --
//                     trust-on-first-use; it is the credential WE present
//                     to that peer, stored plain like IndexRemotes tokens --
//                     the hash-at-rest rule covers tokens we ISSUE, in
//                     ReplTokens482; never shown in status/admin).
//   ReplIntervalMin   DWORD minutes between auto syncs, absent = 15,
//                     clamped 1..1440. Only runs while ReplOn.
//   Internal (not user settings, do not put in settings UI):
//   ReplHostId        string, generated once (computer name + random
//                     suffix) so two PCs sharing a name do not collide.
//   ReplTokens482     issued replication-token store, same line format as
//                     IndexUsers481 (name|sha256hex|created|lastSeen|
//                     syncs|revoked); hashes only.
//   Store file: %LocalAppData%\StarDesktop\repl482-store.jsonl (all
//   origins + sequences; atomic tmp+rename; safe to delete = full resync).
//
// Honest limits: plain HTTP exposes the whole replicated index + tokens on
// the LAN (bulk data, worse than search queries) -- TLS + pin strongly
// recommended, admin/status say so; no encryption at rest for the store
// file or peer tokens; clock skew between hosts can make a genuinely
// newer row lose the (timestamp, host, seq) comparison until its next
// change; enumeration refresh diffs up to the row cap and can take a
// moment on huge volumes (throttled to once/minute, worker/handler
// thread, never the UI thread by design of the call sites); content
// replica search is snippet-substring only (above); name rows have no
// size/mtime (above). Host-compilable pure core: -DREPL482_HOST_TEST
// (pulls feat_v478_net.h + the pure half of feat_v481_net2.h).
// ============================================================================
#include <string>
#include <vector>
#include <map>
#include <cstdint>
#include <cstring>
#include <algorithm>
#ifndef REPL482_HOST_TEST
#include <functional>
#endif

// Self-test harness hooks (defined in main.cpp; also fwd-declared by
// feat_v481_net2.h / feat_v481_index.h -- identical redeclaration is fine).
static void STAdd(const std::wstring& s);
static void STCheck(bool ok, const std::wstring& what,
                    const std::wstring& detail);

#ifdef REPL482_HOST_TEST
#include "feat_v478_net.h"          // Net478*, Json478*, Idx478HtmlEscape
#ifndef SD481_PURE_ONLY
#define SD481_PURE_ONLY
#endif
#include "feat_v481_net2.h"         // Net481*, Idx481UserStore, Idx481AuthorizeInStore
#endif

// ============================================================================
// Pure core (std + feat_v478_net.h + feat_v481_net2.h pure symbols only)
// ============================================================================

static const size_t kRepl482MaxRows = 250000;        // per store, all origins
static const size_t kRepl482MaxExportRows = 50000;   // per page
static const size_t kRepl482MaxExportBytes = 32u * 1024 * 1024;
static const size_t kRepl482MaxSnippetChars = 512;
static const size_t kRepl482MaxPathChars = 1024;
static const size_t kRepl482MaxTombstones = 50000;
static const long long kRepl482TombstoneMaxAgeSec = 30LL * 86400;

// Host ids are identifiers: 1-64 of [A-Za-z0-9._-]. Compared
// case-insensitively everywhere (Windows computer names are).
static bool Repl482HostIdValid(const std::wstring& host) {
    if (host.empty() || host.size() > 64) return false;
    for (wchar_t c : host) {
        bool ok = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
                  (c >= L'0' && c <= L'9') || c == L'.' || c == L'_' ||
                  c == L'-';
        if (!ok) return false;
    }
    return true;
}
// Sanitize an arbitrary computer name into a host-id-safe token.
static std::wstring Repl482SanitizeHostId(const std::wstring& raw) {
    std::wstring out;
    for (wchar_t c : raw) {
        bool ok = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
                  (c >= L'0' && c <= L'9') || c == L'.' || c == L'_' ||
                  c == L'-';
        out += ok ? c : L'-';
        if (out.size() >= 48) break;
    }
    while (!out.empty() && (out.front() == L'-' || out.front() == L'.'))
        out.erase(out.begin());
    while (!out.empty() && (out.back() == L'-' || out.back() == L'.'))
        out.pop_back();
    return out.empty() ? std::wstring(L"host") : out;
}
// Split a Windows path into name/dir/ext (ext lower-case, with dot, like
// UltraRow.ext). Pure; no PathFindExtensionW so the host test can run it.
static void Repl482SplitPath(const std::wstring& path, std::wstring& name,
                             std::wstring& dir, std::wstring& ext) {
    size_t slash = path.find_last_of(L"\\/");
    name = slash == std::wstring::npos ? path : path.substr(slash + 1);
    dir = slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
    if (dir.size() == 2 && dir[1] == L':') dir += L'\\';   // "C:" -> "C:\"
    ext.clear();
    size_t dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > 0)
        ext = Net478LowerW(name.substr(dot));
}

struct Repl482Row {
    std::wstring origin;            // host id that owns this row
    char kind = 'n';                // 'n' filename index, 'c' content index
    std::wstring path;              // full path on the origin host
    std::wstring name, dir, ext;
    unsigned long long size = 0;    // 0 = unknown (always for kind 'n')
    unsigned long long mtime = 0;   // FILETIME ticks, 0 = unknown
    std::wstring snippet;           // kind 'c' only, <= kRepl482MaxSnippetChars
    bool isDir = false;
    bool stale = false;             // origin marked it stale (preserved)
    bool deleted = false;           // tombstone
    unsigned long long seq = 0;     // origin change sequence
    long long ts = 0;               // origin unix time of last change
};
static std::wstring Repl482RowKey(const std::wstring& origin, char kind,
                                  const std::wstring& path) {
    return Net478LowerW(origin) + L"|" + std::wstring(1, (wchar_t)kind) +
           L"|" + Net478LowerW(path);
}
// Last-writer order: (timestamp, origin host, sequence). Incoming wins
// only when strictly greater, so re-applying the same export is a no-op.
static bool Repl482RowWins(const Repl482Row& in, const Repl482Row& cur) {
    if (in.ts != cur.ts) return in.ts > cur.ts;
    std::wstring a = Net478LowerW(in.origin), b = Net478LowerW(cur.origin);
    if (a != b) return a > b;
    return in.seq > cur.seq;
}
// Provenance marking, mirroring the remote-search "[host] dir" convention.
static std::wstring Repl482MarkedDir(const Repl482Row& r) {
    return L"[" + r.origin + L"] " + r.dir;
}
static std::wstring Repl482MatchWhere(const Repl482Row& r) {
    return std::wstring(r.kind == 'c' ? L"Content replica @ "
                                      : L"Replica @ ") +
           r.origin + (r.stale ? L" (stale)" : L"");
}

struct Repl482OriginState {
    unsigned long long appliedSeq = 0;  // highest origin seq applied here
    long long lastSyncUnix = 0;         // last successful apply from origin
};
struct Repl482ExportInfo {
    unsigned long long seq = 0;     // header seq (delta: last row included)
    size_t rows = 0;
    bool complete = false;          // snapshot only: whole live set included
    bool more = false;              // delta only: another page follows
    bool needSnapshot = false;      // delta only: since unusable, resync
    bool truncated = false;         // a cap cut this page
};
struct Repl482ApplyStats {
    int applied = 0, ignored = 0, rejected = 0, deletedNow = 0;
    bool needSnapshot = false, more = false, complete = false;
    bool capped = false;            // store row cap refused new rows
    unsigned long long headerSeq = 0;
    // Pull cursor after this apply: snapshot/empty-delta advance to the
    // header seq; a non-empty delta advances only to the highest row seq
    // actually seen, so a header alone cannot skip unseen changes.
    unsigned long long cursorSeq = 0;
    std::wstring host;
    std::wstring error;             // set when ApplyExport returns false
};

struct Repl482Store {
    std::wstring selfHost;
    unsigned long long selfSeq = 0;
    unsigned long long prunedBeforeSeq = 0;  // tombstones <= this are gone
    std::map<std::wstring, Repl482Row> rows; // key = Repl482RowKey
    std::map<std::wstring, Repl482OriginState> origins;  // key = lower host

    size_t CountOrigin(const std::wstring& host, bool liveOnly) const {
        std::wstring pre = Net478LowerW(host) + L"|";
        size_t n = 0;
        for (const auto& kv : rows)
            if (kv.first.compare(0, pre.size(), pre) == 0 &&
                (!liveOnly || !kv.second.deleted))
                ++n;
        return n;
    }
    size_t Tombstones() const {
        size_t n = 0;
        for (const auto& kv : rows) if (kv.second.deleted) ++n;
        return n;
    }
    const Repl482Row* Find(const std::wstring& origin, char kind,
                           const std::wstring& path) const {
        auto it = rows.find(Repl482RowKey(origin, kind, path));
        return it == rows.end() ? nullptr : &it->second;
    }

    // ---- local (self-origin) mutation -------------------------------------
    // Insert/replace one of OUR rows, stamping the next sequence. Returns
    // false only when the store cap refuses a brand-new key.
    bool UpsertLocal(Repl482Row row, long long nowUnix) {
        row.origin = selfHost;
        if (row.snippet.size() > kRepl482MaxSnippetChars)
            row.snippet.resize(kRepl482MaxSnippetChars);
        std::wstring key = Repl482RowKey(row.origin, row.kind, row.path);
        if (rows.find(key) == rows.end() && rows.size() >= kRepl482MaxRows)
            return false;
        row.seq = ++selfSeq;
        row.ts = nowUnix;
        rows[key] = std::move(row);
        return true;
    }
    bool DeleteLocal(char kind, const std::wstring& path, long long nowUnix) {
        std::wstring key = Repl482RowKey(selfHost, kind, path);
        auto it = rows.find(key);
        if (it != rows.end() && it->second.deleted) return true;
        Repl482Row row;
        if (it != rows.end()) row = it->second;
        else {
            if (rows.size() >= kRepl482MaxRows) return false;
            row.origin = selfHost; row.kind = kind; row.path = path;
            Repl482SplitPath(path, row.name, row.dir, row.ext);
        }
        row.deleted = true;
        row.snippet.clear();
        row.seq = ++selfSeq;
        row.ts = nowUnix;
        rows[key] = std::move(row);
        return true;
    }
    // Diff a fresh enumeration of OUR indexes against our current rows:
    // new/changed rows get a new sequence, vanished rows become tombstones
    // (only when `complete` -- a capped enumeration must never delete rows
    // it merely failed to reach). A stale-flag-only change updates in
    // place without a sequence bump, so a volume rescan does not re-ship
    // the whole index twice; peers still age-mark via lastSync. Returns
    // rows changed (incl. tombstones created).
    int RefreshLocal(const std::vector<Repl482Row>& enumerated, bool complete,
                     long long nowUnix) {
        int changed = 0;
        std::map<std::wstring, bool> seen;
        unsigned long long maxRowSeq = 0;
        size_t rowsSeen = 0;
        for (Repl482Row in : enumerated) {
            in.origin = selfHost;
            in.deleted = false;
            if (in.path.empty() || in.path.size() > kRepl482MaxPathChars)
                continue;
            if (in.snippet.size() > kRepl482MaxSnippetChars)
                in.snippet.resize(kRepl482MaxSnippetChars);
            std::wstring key = Repl482RowKey(in.origin, in.kind, in.path);
            seen[key] = true;
            auto it = rows.find(key);
            if (it == rows.end()) {
                if (rows.size() >= kRepl482MaxRows) continue;
                in.seq = ++selfSeq; in.ts = nowUnix;
                rows[key] = std::move(in);
                ++changed;
                continue;
            }
            Repl482Row& cur = it->second;
            bool same = !cur.deleted && cur.name == in.name &&
                        cur.dir == in.dir && cur.ext == in.ext &&
                        cur.size == in.size && cur.mtime == in.mtime &&
                        cur.isDir == in.isDir && cur.snippet == in.snippet;
            if (same) { cur.stale = in.stale; continue; }
            in.seq = ++selfSeq; in.ts = nowUnix;
            cur = std::move(in);
            ++changed;
        }
        if (complete) {
            std::wstring pre = Net478LowerW(selfHost) + L"|";
            for (auto& kv : rows) {
                Repl482Row& cur = kv.second;
                if (cur.deleted ||
                    kv.first.compare(0, pre.size(), pre) != 0 ||
                    seen.find(kv.first) != seen.end())
                    continue;
                cur.deleted = true;
                cur.snippet.clear();
                cur.seq = ++selfSeq;
                cur.ts = nowUnix;
                ++changed;
            }
        }
        return changed;
    }
    // Drop old tombstones. Self tombstones set the delta horizon: a peer
    // asking since < prunedBeforeSeq is told needSnapshot instead of
    // silently missing deletes.
    void Prune(long long nowUnix) {
        std::vector<std::pair<unsigned long long, std::wstring>> selfTomb;
        for (const auto& kv : rows) {
            if (!kv.second.deleted) continue;
            bool aged = nowUnix > 0 &&
                        kv.second.ts < nowUnix - kRepl482TombstoneMaxAgeSec;
            if (Net478LowerW(kv.second.origin) == Net478LowerW(selfHost))
                selfTomb.push_back({ kv.second.seq, kv.first });
            else if (aged) {
                // Remote tombstones: safe to forget once aged; appliedSeq
                // still stops an old delta from resurrecting the row only
                // if its (ts,host,seq) loses -- an aged tombstone means
                // any replay is older still. Erase in second pass below.
                selfTomb.push_back({ 0, kv.first });
            }
        }
        std::sort(selfTomb.begin(), selfTomb.end());
        size_t selfCount = 0;
        for (auto& t : selfTomb) if (t.first > 0) ++selfCount;
        size_t excess = selfCount > kRepl482MaxTombstones
                            ? selfCount - kRepl482MaxTombstones : 0;
        for (auto& t : selfTomb) {
            bool agedSelf = false;
            auto it = rows.find(t.second);
            if (it == rows.end()) continue;
            if (t.first > 0) {
                agedSelf = nowUnix > 0 &&
                           it->second.ts < nowUnix - kRepl482TombstoneMaxAgeSec;
                if (!agedSelf && excess == 0) continue;
                if (excess > 0) --excess;
                if (t.first > prunedBeforeSeq) prunedBeforeSeq = t.first;
            }
            rows.erase(it);
        }
    }

    // ---- export ------------------------------------------------------------
    static std::string RowToJson(const Repl482Row& r) {
        std::string j = "{\"h\":\"" + Json478Escape(r.origin) +
                        "\",\"k\":\"" + std::string(1, r.kind) +
                        "\",\"p\":\"" + Json478Escape(r.path) +
                        "\",\"name\":\"" + Json478Escape(r.name) +
                        "\",\"dir\":\"" + Json478Escape(r.dir) +
                        "\",\"ext\":\"" + Json478Escape(r.ext) +
                        "\",\"size\":" + std::to_string(r.size) +
                        ",\"mtime\":\"" + std::to_string(r.mtime) +
                        "\",\"isDir\":" + (r.isDir ? "true" : "false") +
                        ",\"stale\":" + (r.stale ? "true" : "false") +
                        ",\"del\":" + (r.deleted ? "true" : "false") +
                        ",\"seq\":" + std::to_string(r.seq) +
                        ",\"ts\":" + std::to_string(r.ts);
        if (!r.snippet.empty())
            j += ",\"snip\":\"" + Json478Escape(r.snippet) + "\"";
        j += "}";
        return j;
    }
    std::string HeaderJson(const char* type, unsigned long long seq,
                           unsigned long long since, long long nowUnix,
                           const Repl482ExportInfo& info) const {
        return std::string("{\"sdrepl\":1,\"type\":\"") + type +
               "\",\"host\":\"" + Json478Escape(selfHost) +
               "\",\"seq\":" + std::to_string(seq) +
               ",\"since\":" + std::to_string(since) +
               ",\"ts\":" + std::to_string(nowUnix) +
               ",\"rows\":" + std::to_string(info.rows) +
               ",\"complete\":" + (info.complete ? "true" : "false") +
               ",\"more\":" + (info.more ? "true" : "false") +
               ",\"needSnapshot\":" + (info.needSnapshot ? "true" : "false") +
               ",\"kinds\":\"nc\"}";
    }
    // Delta page: our rows (incl. tombstones) with seq > since, seq order.
    std::string ExportDelta(unsigned long long since, long long nowUnix,
                            size_t maxRows, size_t maxBytes,
                            Repl482ExportInfo& info) const {
        info = Repl482ExportInfo();
        if ((since > 0 && since < prunedBeforeSeq) || since > selfSeq) {
            info.needSnapshot = true;
            info.seq = selfSeq;
            return HeaderJson("delta", selfSeq, since, nowUnix, info) + "\n";
        }
        std::vector<const Repl482Row*> mine;
        std::wstring pre = Net478LowerW(selfHost) + L"|";
        for (const auto& kv : rows)
            if (kv.first.compare(0, pre.size(), pre) == 0 &&
                kv.second.seq > since)
                mine.push_back(&kv.second);
        std::sort(mine.begin(), mine.end(),
                  [](const Repl482Row* a, const Repl482Row* b) {
                      return a->seq < b->seq;
                  });
        std::string body;
        unsigned long long lastSeq = since;
        for (const Repl482Row* r : mine) {
            std::string line = RowToJson(*r);
            if (info.rows >= maxRows ||
                (info.rows > 0 && body.size() + line.size() + 1 > maxBytes)) {
                info.more = true;
                info.truncated = true;
                break;
            }
            body += line;
            body += '\n';
            ++info.rows;
            lastSeq = r->seq;
        }
        info.seq = info.more ? lastSeq : selfSeq;
        return HeaderJson("delta", info.seq, since, nowUnix, info) + "\n" + body;
    }
    // Snapshot: our live rows only, path order. complete=false when a cap
    // cut it (receiver then merges instead of replacing).
    std::string ExportSnapshot(long long nowUnix, size_t maxRows,
                               size_t maxBytes,
                               Repl482ExportInfo& info) const {
        info = Repl482ExportInfo();
        info.seq = selfSeq;
        std::string body;
        std::wstring pre = Net478LowerW(selfHost) + L"|";
        for (const auto& kv : rows) {
            const Repl482Row& r = kv.second;
            if (kv.first.compare(0, pre.size(), pre) != 0 || r.deleted)
                continue;
            std::string line = RowToJson(r);
            if (info.rows >= maxRows ||
                (info.rows > 0 && body.size() + line.size() + 1 > maxBytes)) {
                info.truncated = true;
                break;
            }
            body += line;
            body += '\n';
            ++info.rows;
        }
        info.complete = !info.truncated;
        return HeaderJson("snapshot", selfSeq, 0, nowUnix, info) + "\n" + body;
    }

    // ---- apply (merge) -----------------------------------------------------
    static bool RowFromJson(const Json478& j, Repl482Row& r) {
        if (j.type != Json478::Obj) return false;
        r.origin = j.GetStr("h");
        std::wstring k = j.GetStr("k");
        if (k != L"n" && k != L"c") return false;
        r.kind = (char)k[0];
        r.path = j.GetStr("p");
        if (r.path.empty() || r.path.size() > kRepl482MaxPathChars)
            return false;
        r.name = j.GetStr("name");
        r.dir = j.GetStr("dir");
        r.ext = j.GetStr("ext");
        if (r.name.empty()) Repl482SplitPath(r.path, r.name, r.dir, r.ext);
        double size = j.GetNum("size", 0);
        r.size = size > 0 ? (unsigned long long)size : 0;
        r.mtime = 0;
        for (wchar_t c : j.GetStr("mtime"))
            if (c >= L'0' && c <= L'9') r.mtime = r.mtime * 10 + (c - L'0');
        auto getBool = [&](const char* key) {
            const Json478* v = j.Get(key);
            return v && v->type == Json478::Bool && v->boolean;
        };
        r.isDir = getBool("isDir");
        r.stale = getBool("stale");
        r.deleted = getBool("del");
        double seq = j.GetNum("seq", -1), ts = j.GetNum("ts", -1);
        if (seq < 0 || ts < 0) return false;
        r.seq = (unsigned long long)seq;
        r.ts = (long long)ts;
        r.snippet = j.GetStr("snip");
        if (r.snippet.size() > kRepl482MaxSnippetChars)
            r.snippet.resize(kRepl482MaxSnippetChars);
        if (r.deleted) r.snippet.clear();
        return true;
    }
    // Apply one export (pull response or push body -- identical path).
    // expectedHost empty = any origin except ourselves. False = malformed /
    // wrong version / clone / unexpected origin; nothing is applied then
    // for header-level failures (row-level junk is counted rejected).
    bool ApplyExport(const std::string& text, const std::wstring& expectedHost,
                     long long nowUnix, Repl482ApplyStats& st) {
        st = Repl482ApplyStats();
        size_t nl = text.find('\n');
        std::string headLine = nl == std::string::npos ? text
                                                       : text.substr(0, nl);
        Json478 head;
        if (!Json478Parse(headLine, head) || head.type != Json478::Obj ||
            (int)head.GetNum("sdrepl", 0) != 1) {
            st.error = L"not a sdrepl v1 export";
            return false;
        }
        std::wstring type = head.GetStr("type");
        st.host = head.GetStr("host");
        double hseq = head.GetNum("seq", -1);
        if ((type != L"snapshot" && type != L"delta") ||
            !Repl482HostIdValid(st.host) || hseq < 0) {
            st.error = L"bad export header";
            return false;
        }
        st.headerSeq = (unsigned long long)hseq;
        auto getBool = [&](const char* key) {
            const Json478* v = head.Get(key);
            return v && v->type == Json478::Bool && v->boolean;
        };
        st.needSnapshot = getBool("needSnapshot");
        st.more = getBool("more");
        st.complete = getBool("complete");
        if (Net478LowerW(st.host) == Net478LowerW(selfHost)) {
            st.error = L"export claims our own host id " + st.host +
                       L" (cloned install? set a distinct ReplHostId)";
            return false;
        }
        if (!expectedHost.empty() &&
            Net478LowerW(st.host) != Net478LowerW(expectedHost)) {
            st.error = L"export host " + st.host + L" != expected " +
                       expectedHost;
            return false;
        }
        if (st.needSnapshot) return true;   // caller falls back to snapshot
        std::map<std::wstring, bool> seen;
        unsigned long long maxRowSeq = 0;
        size_t rowsSeen = 0;
        size_t at = nl == std::string::npos ? text.size() : nl + 1;
        while (at < text.size()) {
            size_t eol = text.find('\n', at);
            std::string line = Net478ToUtf8(Net478TrimW(Net478FromUtf8(
                text.substr(at, eol == std::string::npos
                                    ? std::string::npos : eol - at))));
            at = eol == std::string::npos ? text.size() : eol + 1;
            if (line.empty()) continue;
            Json478 j;
            Repl482Row in;
            if (!Json478Parse(line, j) || !RowFromJson(j, in)) {
                ++st.rejected;
                continue;
            }
            // Host-owned rows: only the header host's own rows, and no row
            // may claim a sequence from the export's future.
            if (Net478LowerW(in.origin) != Net478LowerW(st.host) ||
                in.seq > st.headerSeq) {
                ++st.rejected;
                continue;
            }
            in.origin = st.host;   // normalize case to the header's
            ++rowsSeen;
            if (in.seq > maxRowSeq) maxRowSeq = in.seq;
            std::wstring key = Repl482RowKey(in.origin, in.kind, in.path);
            seen[key] = true;
            auto it = rows.find(key);
            if (it == rows.end()) {
                if (rows.size() >= kRepl482MaxRows) {
                    ++st.rejected;
                    st.capped = true;
                    continue;
                }
                bool wasDeleted = in.deleted;
                rows[key] = std::move(in);
                ++st.applied;
                if (wasDeleted) ++st.deletedNow;
            } else if (Repl482RowWins(in, it->second)) {
                bool nowDeleted = in.deleted && !it->second.deleted;
                it->second = std::move(in);
                ++st.applied;
                if (nowDeleted) ++st.deletedNow;
            } else {
                ++st.ignored;   // older/equal copy loses (idempotent replay)
            }
        }
        if (type == L"snapshot" && st.complete) {
            // Replace semantics, but never delete a row newer than the
            // snapshot (a later delta may already have landed).
            std::wstring pre = Net478LowerW(st.host) + L"|";
            for (auto it = rows.begin(); it != rows.end();) {
                if (it->first.compare(0, pre.size(), pre) == 0 &&
                    it->second.seq <= st.headerSeq &&
                    seen.find(it->first) == seen.end()) {
                    it = rows.erase(it);
                    ++st.deletedNow;
                } else ++it;
            }
        }
        st.cursorSeq = (type == L"snapshot" || rowsSeen == 0)
                           ? st.headerSeq : maxRowSeq;
        Repl482OriginState& os = origins[Net478LowerW(st.host)];
        if (st.cursorSeq > os.appliedSeq) os.appliedSeq = st.cursorSeq;
        os.lastSyncUnix = nowUnix;
        return true;
    }

    // ---- search over replicated rows ---------------------------------------
    // Space-separated terms, all must match (substring, case-insensitive).
    // Kind 'n': name+path. Kind 'c': name+path+snippet. Own rows excluded
    // (local search already covers them) unless includeSelf. Stale is
    // preserved from the origin and additionally set when the origin has
    // not synced within staleAfterSec (0 = never age-mark).
    std::vector<Repl482Row> Search(const std::wstring& query, bool content,
                                   size_t limit, long long nowUnix,
                                   long long staleAfterSec,
                                   bool includeSelf = false) const {
        std::vector<std::wstring> terms;
        std::wstring q = Net478LowerW(query), cur;
        for (size_t i = 0; i <= q.size(); ++i) {
            if (i == q.size() || q[i] == L' ' || q[i] == L'\t') {
                if (!cur.empty()) terms.push_back(cur);
                cur.clear();
            } else cur += q[i];
        }
        std::vector<Repl482Row> out;
        if (terms.empty()) return out;
        char wantKind = content ? 'c' : 'n';
        for (const auto& kv : rows) {
            const Repl482Row& r = kv.second;
            if (r.deleted || r.kind != wantKind) continue;
            if (!includeSelf &&
                Net478LowerW(r.origin) == Net478LowerW(selfHost))
                continue;
            std::wstring hay = Net478LowerW(r.name + L" " + r.path +
                                            (content ? L" " + r.snippet
                                                     : std::wstring()));
            bool ok = true;
            for (const auto& t : terms)
                if (hay.find(t) == std::wstring::npos) { ok = false; break; }
            if (!ok) continue;
            Repl482Row hit = r;
            if (!hit.stale && staleAfterSec > 0 && nowUnix > 0) {
                auto oit = origins.find(Net478LowerW(r.origin));
                long long last = oit == origins.end()
                                     ? 0 : oit->second.lastSyncUnix;
                if (last <= 0 || nowUnix - last > staleAfterSec)
                    hit.stale = true;
            }
            out.push_back(std::move(hit));
            if (out.size() >= limit * 4 && limit > 0) break;  // sort window
        }
        std::sort(out.begin(), out.end(),
                  [](const Repl482Row& a, const Repl482Row& b) {
                      std::wstring an = Net478LowerW(a.name),
                                   bn = Net478LowerW(b.name);
                      if (an != bn) return an < bn;
                      return Net478LowerW(a.origin) < Net478LowerW(b.origin);
                  });
        if (limit > 0 && out.size() > limit) out.resize(limit);
        return out;
    }

    // ---- whole-store persistence (all origins) ------------------------------
    std::string SerializeStore() const {
        std::string out = "{\"sdreplstore\":1,\"self\":\"" +
                          Json478Escape(selfHost) +
                          "\",\"selfSeq\":" + std::to_string(selfSeq) +
                          ",\"pruned\":" + std::to_string(prunedBeforeSeq) +
                          ",\"origins\":{";
        bool first = true;
        for (const auto& kv : origins) {
            if (!first) out += ",";
            first = false;
            out += "\"" + Json478Escape(kv.first) + "\":{\"seq\":" +
                   std::to_string(kv.second.appliedSeq) + ",\"sync\":" +
                   std::to_string(kv.second.lastSyncUnix) + "}";
        }
        out += "}}\n";
        for (const auto& kv : rows) {
            out += RowToJson(kv.second);
            out += '\n';
        }
        return out;
    }
    bool ParseStore(const std::string& text) {
        size_t nl = text.find('\n');
        Json478 head;
        if (nl == std::string::npos ||
            !Json478Parse(text.substr(0, nl), head) ||
            (int)head.GetNum("sdreplstore", 0) != 1)
            return false;
        Repl482Store fresh;
        fresh.selfHost = head.GetStr("self");
        if (!Repl482HostIdValid(fresh.selfHost)) return false;
        fresh.selfSeq = (unsigned long long)head.GetNum("selfSeq", 0);
        fresh.prunedBeforeSeq =
            (unsigned long long)head.GetNum("pruned", 0);
        const Json478* orgs = head.Get("origins");
        if (orgs && orgs->type == Json478::Obj)
            for (const auto& kv : orgs->obj) {
                Repl482OriginState os;
                os.appliedSeq =
                    (unsigned long long)kv.second.GetNum("seq", 0);
                os.lastSyncUnix = (long long)kv.second.GetNum("sync", 0);
                fresh.origins[Net478LowerW(Net478FromUtf8(kv.first))] = os;
            }
        size_t at = nl + 1;
        while (at < text.size() && fresh.rows.size() < kRepl482MaxRows) {
            size_t eol = text.find('\n', at);
            std::string line = text.substr(
                at, eol == std::string::npos ? std::string::npos : eol - at);
            at = eol == std::string::npos ? text.size() : eol + 1;
            if (line.empty()) continue;
            Json478 j;
            Repl482Row r;
            if (!Json478Parse(line, j) || !RowFromJson(j, r) ||
                !Repl482HostIdValid(r.origin))
                continue;   // skip junk lines, never guess
            fresh.rows[Repl482RowKey(r.origin, r.kind, r.path)] =
                std::move(r);
        }
        *this = std::move(fresh);
        return true;
    }
};

// ------------------------------------------------------------- peers (pure)
// One peer = one origin host we pull from (and push our delta to). The
// token is the credential WE present to that peer (its master or sdr_
// replication token); it is stored plain in ReplPeers like IndexRemotes
// tokens and never shown in status/admin. lastSeq = peer seq applied
// here (pull cursor); pushSeq = our seq the peer last acknowledged.
struct Repl482Peer {
    std::wstring host;
    int port = 8975;
    bool tls = false;
    std::wstring pin;               // optional cert SHA-1 fingerprint pin
    unsigned long long lastSeq = 0;
    unsigned long long pushSeq = 0;
    long long lastSyncUnix = 0;
    std::wstring origin;            // learned host id, pinned after 1st sync
    std::wstring token;
    std::wstring lastError;         // runtime only, not serialized
};
static bool Repl482PeerHostValid(const std::wstring& host) {
    if (host.empty() || host.size() > 255) return false;
    for (wchar_t c : host)
        if (c <= L' ' || c == L'|' || c == L'/' || c == L'\\' || c == L'?' ||
            c == L'#')
            return false;
    return true;
}
// host|port|tls|pin|lastSeq|pushSeq|lastSyncUnix|origin|token (token last)
static std::wstring Repl482PeersSerialize(
    const std::vector<Repl482Peer>& peers) {
    std::wstring out;
    for (const auto& p : peers) {
        if (!out.empty()) out += L"\n";
        out += p.host + L"|" + std::to_wstring(p.port) + L"|" +
               (p.tls ? L"1" : L"0") + L"|" + p.pin + L"|" +
               std::to_wstring(p.lastSeq) + L"|" +
               std::to_wstring(p.pushSeq) + L"|" +
               std::to_wstring(p.lastSyncUnix) + L"|" + p.origin + L"|" +
               p.token;
    }
    return out;
}
static std::vector<Repl482Peer> Repl482PeersParse(const std::wstring& text) {
    std::vector<Repl482Peer> out;
    auto num = [](const std::wstring& s) {
        unsigned long long v = 0;
        for (wchar_t c : s)
            if (c >= L'0' && c <= L'9') v = v * 10 + (unsigned)(c - L'0');
        return v;
    };
    size_t at = 0;
    while (at <= text.size()) {
        size_t nl = text.find(L'\n', at);
        std::wstring line = Net478TrimW(text.substr(
            at, nl == std::wstring::npos ? std::wstring::npos : nl - at));
        at = nl == std::wstring::npos ? text.size() + 1 : nl + 1;
        if (line.empty()) continue;
        std::vector<std::wstring> parts;
        size_t p = 0;
        for (int i = 0; i < 8; ++i) {
            size_t bar = line.find(L'|', p);
            if (bar == std::wstring::npos) break;
            parts.push_back(line.substr(p, bar - p));
            p = bar + 1;
        }
        if (parts.size() < 8) continue;    // malformed line: skip
        Repl482Peer peer;
        peer.host = Net478TrimW(parts[0]);
        peer.port = (int)num(parts[1]);
        peer.tls = Net478TrimW(parts[2]) == L"1";
        peer.pin = Net478TrimW(parts[3]);
        peer.lastSeq = num(parts[4]);
        peer.pushSeq = num(parts[5]);
        peer.lastSyncUnix = (long long)num(parts[6]);
        peer.origin = Net478TrimW(parts[7]);
        peer.token = line.substr(p);
        if (peer.port <= 0 || peer.port > 65535)
            peer.port = peer.tls ? 8977 : 8975;
        if (Repl482PeerHostValid(peer.host) && out.size() < 16)
            out.push_back(peer);
    }
    return out;
}

// ------------------------------------------- replication token scope (pure)
// Issued replication tokens live in their own Idx481UserStore (persisted
// as ReplTokens482): same SHA-256-at-rest / shown-once / revoke-next-
// request mechanics as 4.81 user tokens, disjoint scope. Authorization
// for /index/repl/*: master token, or an active sdr_ replication token.
// A per-user search token (sdu_) is denied here even if it somehow landed
// in the replication store, and an sdr_ token is denied on search/admin
// because Idx481AuthorizeInStore only knows master + IndexUsers481.
#ifndef SD482_REPLAUTH_DEFINED
#define SD482_REPLAUTH_DEFINED
enum class Repl482Auth : int { Deny, Master, Repl };
#endif
static Repl482Auth Repl482AuthorizeInStore(
    const std::string& providedToken, const std::wstring& masterToken,
    const Idx481UserStore& replStore, int* replIndexOut) {
    if (replIndexOut) *replIndexOut = -1;
    if (masterToken.empty() || providedToken.empty())
        return Repl482Auth::Deny;   // empty master denies everyone (4.81)
    bool master = Net481ConstTimeEq(providedToken,
                                    Net478ToUtf8(masterToken));
    int replAt = replStore.Authenticate(providedToken);
    if (master) return Repl482Auth::Master;
    bool searchScoped = providedToken.compare(0, 4, "sdu_") == 0;
    if (!searchScoped && replAt >= 0) {
        if (replIndexOut) *replIndexOut = replAt;
        return Repl482Auth::Repl;
    }
    return Repl482Auth::Deny;
}

// ------------------------------------------------- status + admin (pure)
struct Repl482Status {
    bool on = false;
    std::wstring hostId;
    unsigned long long selfSeq = 0;
    size_t selfRows = 0, totalRows = 0, tombstones = 0;
    int intervalMin = 15;
    int activeTokens = 0;
    std::vector<Repl482Peer> peers;   // tokens stripped by caller for display
    // origin host -> (appliedSeq, lastSyncUnix, live rows)
    std::vector<std::wstring> originLines;
};
static std::wstring Repl482StatusText(const Repl482Status& s) {
    std::wstring t = std::wstring(L"Replication ") +
                     (s.on ? L"ON" : L"OFF (default)") + L" · host " +
                     (s.hostId.empty() ? L"(unset)" : s.hostId) +
                     L" · seq " + std::to_wstring(s.selfSeq) + L" · rows " +
                     std::to_wstring(s.selfRows) + L" own / " +
                     std::to_wstring(s.totalRows) + L" total (" +
                     std::to_wstring(s.tombstones) + L" tombstones) · every " +
                     std::to_wstring(s.intervalMin) + L" min · " +
                     std::to_wstring(s.activeTokens) +
                     L" replication token(s) · peers " +
                     std::to_wstring(s.peers.size());
    for (const auto& p : s.peers) {
        t += L"\n  peer " + p.host + L":" + std::to_wstring(p.port) +
             (p.tls ? L" tls" : L" plain") +
             (p.pin.empty() ? L"" : L" pinned") + L" · pulled seq " +
             std::to_wstring(p.lastSeq) + L" · pushed seq " +
             std::to_wstring(p.pushSeq) + L" · last sync " +
             Net481FmtUnixUtc(p.lastSyncUnix);
        if (!p.lastError.empty()) t += L" · error: " + p.lastError;
    }
    for (const auto& line : s.originLines) t += L"\n  " + line;
    t += L"\n:indexserver repl on|off|status|sync [host]|peer add <host> "
         L"[port] <token> [tls] [pin <fp>]|peer remove <host>|token "
         L"add|revoke|list. Serving needs :indexserver on; replicated "
         L"rows are marked [host] in search; content rows replicate "
         L"path+snippet only (no postings).";
    return t;
}
// /admin "Replication" section fragment (spliced before </body> by the
// parent, snippet W6). Never shows a token or a token hash.
static std::string Repl482AdminHtmlFor(const Repl482Status& s, bool tls) {
    std::string h = "<h2>Index replication</h2><p>State: <b>" +
                    std::string(s.on ? "ON" : "OFF (default)") +
                    "</b> · host <code>" + Idx478HtmlEscape(s.hostId) +
                    "</code> · sequence " + std::to_string(s.selfSeq) +
                    " · rows " + std::to_string(s.selfRows) + " own / " +
                    std::to_string(s.totalRows) + " total (" +
                    std::to_string(s.tombstones) + " tombstones) · sync "
                    "every " + std::to_string(s.intervalMin) +
                    " min · " + std::to_string(s.activeTokens) +
                    " replication token(s) active.</p>"
                    "<p>Peers pull this host's filename-index rows and "
                    "content-index rows (path + snippet only, no "
                    "postings) as snapshot/delta; deletes travel as "
                    "tombstones; replicated rows are marked [host] in "
                    "search. Per-user search tokens cannot replicate; "
                    "replication tokens (shown once, stored as SHA-256 "
                    "hashes, revocable) cannot search or open this page. "
                    "Manage with <code>:indexserver repl ...</code>.</p>";
    if (!tls)
        h += "<p><b>Plain HTTP:</b> replication moves the whole index "
             "and its tokens in clear text on the LAN. Prefer "
             "<code>:indexserver tls only</code> with pinned peers "
             "before enabling replication.</p>";
    if (s.peers.empty()) h += "<p>No peers configured.</p>";
    else {
        h += "<table border=\"1\" cellspacing=\"0\" cellpadding=\"4\">"
             "<tr><th>Peer</th><th>Transport</th><th>Pulled seq</th>"
             "<th>Pushed seq</th><th>Last sync</th><th>Last error</th></tr>";
        for (const auto& p : s.peers)
            h += "<tr><td>" + Idx478HtmlEscape(p.host) + ":" +
                 std::to_string(p.port) + "</td><td>" +
                 (p.tls ? (p.pin.empty() ? "TLS" : "TLS pinned") : "plain") +
                 "</td><td>" + std::to_string(p.lastSeq) + "</td><td>" +
                 std::to_string(p.pushSeq) + "</td><td>" +
                 Idx478HtmlEscape(Net481FmtUnixUtc(p.lastSyncUnix)) +
                 "</td><td>" + Idx478HtmlEscape(p.lastError) +
                 "</td></tr>";
        h += "</table>";
    }
    for (const auto& line : s.originLines)
        h += "<p>" + Idx478HtmlEscape(line) + "</p>";
    return h;
}

// ------------------------------------------------------------- self-test
// Pure-logic checks only: two in-process stores exchanging snapshot+delta
// (the same strings the HTTP layer carries), no sockets/registry/files.
static void V482ReplSelfTest() {
    STAdd(L"");
    STAdd(L"4.82.0 central-index replication (feat_v482_repl.h)");
    auto check = [](bool ok, const wchar_t* what) {
        STCheck(ok, what, L"");
    };
    check(Repl482HostIdValid(L"PC1-abc123") &&
              !Repl482HostIdValid(L"bad host") && !Repl482HostIdValid(L"") &&
              Repl482SanitizeHostId(L"My PC (2)") == L"My-PC--2",
          L"482 repl host id validation/sanitize");
    {
        std::wstring n, d, e;
        Repl482SplitPath(L"C:\\Docs\\Report.PDF", n, d, e);
        check(n == L"Report.PDF" && d == L"C:\\Docs" && e == L".pdf",
              L"482 repl path split");
    }
    // Two hosts: A originates rows, B replicates them.
    Repl482Store a, b;
    a.selfHost = L"PC-A";
    b.selfHost = L"PC-B";
    auto nameRow = [](const wchar_t* path, bool stale) {
        Repl482Row r;
        r.kind = 'n';
        r.path = path;
        Repl482SplitPath(r.path, r.name, r.dir, r.ext);
        r.stale = stale;
        return r;
    };
    a.UpsertLocal(nameRow(L"C:\\Docs\\alpha.txt", false), 1000);
    a.UpsertLocal(nameRow(L"C:\\Docs\\beta.txt", true), 1001);  // stale row
    {
        Repl482Row c;
        c.kind = 'c';
        c.path = L"C:\\Docs\\notes.md";
        Repl482SplitPath(c.path, c.name, c.dir, c.ext);
        c.size = 1234;
        c.mtime = 133500000000000000ULL;   // > 2^53: must round-trip exact
        c.snippet = L"the quick brown fox";
        a.UpsertLocal(c, 1002);
    }
    Repl482ExportInfo info;
    Repl482ApplyStats st;
    std::string snap = a.ExportSnapshot(1010, kRepl482MaxExportRows,
                                        kRepl482MaxExportBytes, info);
    check(info.complete && info.rows == 3 && info.seq == 3,
          L"482 repl snapshot header (complete, seq, rows)");
    check(b.ApplyExport(snap, L"PC-A", 1010, st) && st.applied == 3 &&
              st.host == L"PC-A" && st.headerSeq == 3,
          L"482 repl snapshot applies on peer");
    {
        auto hits = b.Search(L"alpha", false, 10, 1010, 3600);
        check(hits.size() == 1 && hits[0].origin == L"PC-A" &&
                  Repl482MarkedDir(hits[0]) == L"[PC-A] C:\\Docs" &&
                  Repl482MatchWhere(hits[0]) == L"Replica @ PC-A",
              L"482 repl rows searchable + marked [host]");
        auto staleHits = b.Search(L"beta", false, 10, 1010, 3600);
        check(staleHits.size() == 1 && staleHits[0].stale &&
                  Repl482MatchWhere(staleHits[0]) ==
                      L"Replica @ PC-A (stale)",
              L"482 repl stale marking preserved");
        auto aged = b.Search(L"alpha", false, 10, 1010 + 7200, 3600);
        check(aged.size() == 1 && aged[0].stale,
              L"482 repl rows age-mark stale when origin stops syncing");
        auto chits = b.Search(L"quick fox", true, 10, 1010, 3600);
        check(chits.size() == 1 && chits[0].size == 1234 &&
                  chits[0].mtime == 133500000000000000ULL,
              L"482 repl content row + snippet search, mtime exact");
        check(b.Search(L"alpha", false, 10, 1010, 3600).size() == 1 &&
                  a.Search(L"alpha", false, 10, 1010, 3600).empty(),
              L"482 repl own rows excluded from replica search");
    }
    // Delta: one change + one delete since seq 3; nothing else travels.
    a.UpsertLocal(nameRow(L"C:\\Docs\\alpha.txt", false), 2000);
    a.DeleteLocal('n', L"C:\\Docs\\beta.txt", 2001);
    std::string delta = a.ExportDelta(3, 2010, kRepl482MaxExportRows,
                                      kRepl482MaxExportBytes, info);
    check(info.rows == 2 && info.seq == 5 && !info.more,
          L"482 repl delta carries only changed/deleted rows");
    check(b.ApplyExport(delta, L"", 2010, st) && st.applied == 2 &&
              st.deletedNow == 1 &&
              b.Search(L"beta", false, 10, 2010, 3600).empty() &&
              b.Tombstones() == 1,
          L"482 repl delete tombstone applies + hides row");
    // Re-applying the same delta is idempotent (older/equal loses).
    check(b.ApplyExport(delta, L"", 2011, st) && st.applied == 0 &&
              st.ignored == 2,
          L"482 repl delta replay is idempotent");
    // Conflict: an older-timestamp copy of alpha must not win; a newer
    // one must; equal timestamp falls to higher sequence.
    {
        Repl482Store c;
        c.selfHost = L"PC-A";
        c.UpsertLocal(nameRow(L"C:\\Docs\\alpha.txt", true), 1500);
        c.selfSeq = 4;    // same seq as B's alpha, older ts: ts dominates
        c.rows.begin()->second.seq = 4;
        Repl482Row hiSeq = c.rows.begin()->second;
        hiSeq.seq = 99;
        check(!Repl482RowWins(hiSeq, *b.Find(L"PC-A", 'n',
                                             L"C:\\Docs\\alpha.txt")),
              L"482 repl conflict tuple: ts dominates seq");
        std::string old = c.ExportDelta(0, 2012, 10, 1 << 20, info);
        bool okOld = b.ApplyExport(old, L"", 2012, st);
        auto hits = b.Search(L"alpha", false, 10, 2012, 3600);
        check(okOld && st.applied == 0 && hits.size() == 1 &&
                  !hits[0].stale,
              L"482 repl conflict: older timestamp loses");
    }
    // Same path on two origins coexists (key includes origin host).
    {
        Repl482Store d;
        d.selfHost = L"PC-D";
        d.UpsertLocal(nameRow(L"C:\\Docs\\alpha.txt", false), 3000);
        std::string dd = d.ExportDelta(0, 3010, 10, 1 << 20, info);
        auto hits0 = b.Search(L"alpha", false, 10, 3010, 3600);
        bool ok = b.ApplyExport(dd, L"", 3010, st);
        auto hits = b.Search(L"alpha", false, 10, 3010, 3600);
        check(ok && hits0.size() == 1 && hits.size() == 2,
              L"482 repl same path on two hosts coexists");
    }
    // Origin spoofing / clone / version / garbage are rejected.
    {
        std::string spoof = snap;
        size_t at = spoof.find("\"h\":\"PC-A\"");
        spoof.replace(at, 10, "\"h\":\"PC-X\"");
        Repl482Store e;
        e.selfHost = L"PC-E";
        bool ok = e.ApplyExport(spoof, L"", 1010, st);
        check(ok && st.rejected == 1 && st.applied == 2,
              L"482 repl row origin != header host rejected");
        check(!a.ApplyExport(snap, L"", 1010, st),
              L"482 repl export claiming our host id rejected (clone)");
        check(!e.ApplyExport("{\"sdrepl\":2}\n", L"", 1010, st) &&
                  !e.ApplyExport("not json\n", L"", 1010, st) &&
                  !e.ApplyExport(snap, L"PC-Z", 1010, st),
              L"482 repl bad version/garbage/unexpected host rejected");
    }
    // Paging: delta pages by row cap, seq advances per page.
    {
        Repl482Store f, g;
        f.selfHost = L"PC-F";
        g.selfHost = L"PC-G";
        for (int i = 0; i < 5; ++i)
            f.UpsertLocal(nameRow(
                              (L"C:\\F\\f" + std::to_wstring(i) + L".txt")
                                  .c_str(), false),
                          100 + i);
        unsigned long long since = 0;
        int pages = 0;
        bool ok = true;
        while (pages < 10) {
            std::string page = f.ExportDelta(since, 200, 2, 1 << 20, info);
            ok = ok && g.ApplyExport(page, L"", 200, st);
            since = st.headerSeq;
            ++pages;
            if (!info.more) break;
        }
        check(ok && pages == 3 && since == 5 &&
                  g.CountOrigin(L"PC-F", true) == 5,
              L"482 repl delta paging (rows cap, seq cursor)");
    }
    // Incomplete snapshot merges only; complete snapshot replaces.
    {
        Repl482Store h;
        h.selfHost = L"PC-H";
        check(h.ApplyExport(snap, L"", 1010, st) &&
                  h.CountOrigin(L"PC-A", true) == 3,
              L"482 repl snapshot seed for replace test");
        std::string partial = a.ExportSnapshot(4000, 1, 1 << 20, info);
        bool partialOk = !info.complete &&
                         h.ApplyExport(partial, L"", 4000, st);
        size_t afterPartial = h.CountOrigin(L"PC-A", true);
        std::string full = a.ExportSnapshot(4001, 100, 1 << 20, info);
        bool fullOk = info.complete && h.ApplyExport(full, L"", 4001, st);
        check(partialOk && afterPartial == 3 && fullOk &&
                  h.CountOrigin(L"PC-A", true) == 2 &&
                  h.Search(L"beta", false, 10, 4001, 3600).empty(),
              L"482 repl incomplete snapshot merges, complete replaces");
    }
    // Tombstone horizon: pruned deletes force needSnapshot, not silent loss.
    {
        Repl482Store p;
        p.selfHost = L"PC-P";
        p.UpsertLocal(nameRow(L"C:\\P\\x.txt", false), 100);
        p.DeleteLocal('n', L"C:\\P\\x.txt", 100 + 31 * 86400);
        p.Prune(100 + 62 * 86400);
        std::string d = p.ExportDelta(1, 100 + 62 * 86400, 10, 1 << 20, info);
        Repl482Store q;
        q.selfHost = L"PC-Q";
        bool ok = q.ApplyExport(d, L"", 100 + 62 * 86400, st);
        check(info.needSnapshot && ok && st.needSnapshot &&
                  p.ExportDelta(99, 0, 10, 1 << 20, info).size() > 0 &&
                  info.needSnapshot,
              L"482 repl pruned/ahead since -> needSnapshot");
    }
    // Refresh diff: unchanged = no seq bump, changed/missing = delta,
    // incomplete enumeration never tombstones.
    {
        Repl482Store r;
        r.selfHost = L"PC-R";
        std::vector<Repl482Row> enum1 = {
            nameRow(L"C:\\R\\one.txt", false),
            nameRow(L"C:\\R\\two.txt", false) };
        int c1 = r.RefreshLocal(enum1, true, 100);
        unsigned long long seq1 = r.selfSeq;
        int c2 = r.RefreshLocal(enum1, true, 200);
        unsigned long long seq2 = r.selfSeq;
        std::vector<Repl482Row> enum2 = { nameRow(L"C:\\R\\one.txt", true) };
        int c3 = r.RefreshLocal(enum2, false, 300);   // incomplete: no delete
        bool twoAlive = r.Find(L"PC-R", 'n', L"C:\\R\\two.txt") &&
                        !r.Find(L"PC-R", 'n', L"C:\\R\\two.txt")->deleted;
        int c4 = r.RefreshLocal(enum2, true, 400);    // complete: tombstone
        check(c1 == 2 && c2 == 0 && seq2 == seq1 && c3 == 0 &&
                  twoAlive && c4 == 1 && r.Tombstones() == 1,
              L"482 repl refresh diff (no churn, incomplete-safe deletes)");
    }
    // Token scope: sdr_ replicates only; sdu_ searches only; master both;
    // revoked/empty-master deny. Per-user tokens never replicate.
    {
        Idx481UserStore users, replTokens;
        users.AddOrReissue(L"alice", "sdu_0123456789abcdef0123456789",
                           1000);
        replTokens.AddOrReissue(L"pc-b", "sdr_0123456789abcdef0123456789",
                                1000);
        std::wstring master = L"master-secret-0123456789";
        check(Repl482AuthorizeInStore("sdr_0123456789abcdef0123456789",
                                      master, replTokens, nullptr) ==
                  Repl482Auth::Repl &&
              Repl482AuthorizeInStore("sdu_0123456789abcdef0123456789",
                                      master, replTokens, nullptr) ==
                  Repl482Auth::Deny &&
              Repl482AuthorizeInStore(Net478ToUtf8(master), master,
                                      replTokens, nullptr) ==
                  Repl482Auth::Master &&
              Repl482AuthorizeInStore("sdr_0123456789abcdef0123456789",
                                      L"", replTokens, nullptr) ==
                  Repl482Auth::Deny,
              L"482 repl token scope (sdr ok, sdu denied, master ok)");
        check(Idx481AuthorizeInStore(users,
                                     "sdr_0123456789abcdef0123456789",
                                     master, "/index/search", nullptr,
                                     nullptr) == Idx481Auth::Deny &&
              Idx481AuthorizeInStore(users,
                                     "sdr_0123456789abcdef0123456789",
                                     master, "/admin", nullptr, nullptr) ==
                  Idx481Auth::Deny &&
              Idx481AuthorizeInStore(users,
                                     "sdu_0123456789abcdef0123456789",
                                     master, "/index/search", nullptr,
                                     nullptr) == Idx481Auth::User,
              L"482 repl token denied on search/admin (scope disjoint)");
        replTokens.Revoke(L"pc-b");
        check(Repl482AuthorizeInStore("sdr_0123456789abcdef0123456789",
                                      master, replTokens, nullptr) ==
                  Repl482Auth::Deny,
              L"482 repl revoked token denied immediately");
        // Even a search token planted in the repl store stays denied.
        Idx481UserStore planted;
        planted.AddOrReissue(L"mallory", "sdu_0123456789abcdef0123456789",
                             1000);
        check(Repl482AuthorizeInStore("sdu_0123456789abcdef0123456789",
                                      master, planted, nullptr) ==
                  Repl482Auth::Deny,
              L"482 repl sdu_ prefix denied even if planted in repl store");
    }
    // Peers + store persistence round-trips; admin fragment leaks nothing.
    {
        std::vector<Repl482Peer> peers;
        Repl482Peer p;
        p.host = L"192.168.1.5"; p.port = 8977; p.tls = true;
        p.pin = L"aabbcc"; p.lastSeq = 42; p.pushSeq = 7;
        p.lastSyncUnix = 1766000000; p.origin = L"PC-A";
        p.token = L"sdr_secret|with-pipe";
        peers.push_back(p);
        auto back = Repl482PeersParse(Repl482PeersSerialize(peers));
        check(back.size() == 1 && back[0].host == p.host &&
                  back[0].port == 8977 && back[0].tls &&
                  back[0].lastSeq == 42 && back[0].pushSeq == 7 &&
                  back[0].origin == L"PC-A" &&
                  back[0].token == p.token,
              L"482 repl peers serialize round trip (token last)");
        Repl482Store loaded;
        check(loaded.ParseStore(b.SerializeStore()) &&
                  loaded.selfHost == b.selfHost &&
                  loaded.rows.size() == b.rows.size() &&
                  loaded.origins[Net478LowerW(L"PC-A")].appliedSeq == 5,
              L"482 repl store serialize/parse round trip");
        Repl482Status s;
        s.on = true; s.hostId = L"PC-B"; s.peers = peers;
        s.peers[0].token.clear();   // caller strips before display
        std::string html = Repl482AdminHtmlFor(s, false);
        std::wstring text = Repl482StatusText(s);
        check(html.find("sdr_secret") == std::string::npos &&
                  html.find("Plain HTTP") != std::string::npos &&
                  text.find(L"sdr_secret") == std::wstring::npos &&
                  text.find(L"Replication ON") != std::wstring::npos,
              L"482 repl admin/status leak no token, plain-HTTP warning");
    }
}

#ifndef REPL482_HOST_TEST
// ============================================================================
// Live Win32 section. External symbols relied on (all visible at the
// include site after feat_v481_index.h; parent must not move this header
// earlier): Net478FromUtf8/ToUtf8/LowerW/TrimW, Json478Parse,
// Idx478HtmlEscape, Idx478FingerprintEq, Idx478SendResponse, Idx478SendJson
// (feat_v478_net.h / feat_v477_net.h); Net477Sock (feat_v477_net.h);
// Net481Hex, Net481RandomBytes, Idx481UserStore, Idx481UsersSerialize,
// Idx481UsersParse (feat_v481_net2.h); Idx478UnixNow, Ci477EnsureLoaded,
// g_ci477 (feat_v477_integrate.h); RegGetStr/RegSetStr/RegGetDword/
// RegSetDword, Lower, UltraRow, g_mftVols/MftVol/MftEntry, MftBuildPath,
// MftLockShared/MftUnlockShared (main.cpp).
// ============================================================================

static CRITICAL_SECTION g_repl482Cs;
static volatile LONG g_repl482CsInit = 0;
static void Repl482EnsureCs() {
    if (InterlockedCompareExchange(&g_repl482CsInit, 1, 0) == 0)
        InitializeCriticalSection(&g_repl482Cs);
}
static Repl482Store g_repl482Store;
static bool g_repl482Loaded = false;
static long long g_repl482LastRefreshUnix = 0;
static std::wstring g_repl482LastSyncSummary;

static bool Repl482On() { return RegGetDword(L"ReplOn", 0) != 0; }
static int Repl482IntervalMin() {
    int v = (int)RegGetDword(L"ReplIntervalMin", 15);
    return v < 1 ? 1 : (v > 1440 ? 1440 : v);
}
static std::wstring Repl482StorePath() {
    wchar_t lad[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0,
                                lad)))
        return L"";
    std::wstring d = std::wstring(lad) + L"\\StarDesktop";
    CreateDirectoryW(d.c_str(), nullptr);
    return d + L"\\repl482-store.jsonl";
}
// Host id: registry ReplHostId, generated once on demand (computer name +
// random suffix so same-named PCs do not collide/clone-reject each other).
// generate=false is read-only (status/admin while off writes nothing).
static std::wstring Repl482HostId(bool generate) {
    std::wstring id = RegGetStr(L"ReplHostId");
    if (Repl482HostIdValid(id)) return id;
    if (!generate) return L"";
    wchar_t name[256] = {};
    DWORD len = 256;
    GetComputerNameW(name, &len);
    id = Repl482SanitizeHostId(name);
    unsigned char bytes[3] = {};
    if (Net481RandomBytes(bytes, sizeof(bytes)))
        id += L"-" + Net478FromUtf8(
                         Net481Hex(std::string((const char*)bytes, 3)));
    RegSetStr(L"ReplHostId", id);
    return id;
}
// Caller holds g_repl482Cs.
static void Repl482EnsureLoadedLocked(bool generateHostId) {
    if (g_repl482Loaded) {
        if (g_repl482Store.selfHost.empty())
            g_repl482Store.selfHost = Repl482HostId(generateHostId);
        return;
    }
    g_repl482Loaded = true;
    std::wstring hostId = Repl482HostId(generateHostId);
    std::wstring path = Repl482StorePath();
    std::string raw;
    if (!path.empty()) {
        HANDLE f = CreateFileW(path.c_str(), GENERIC_READ,
                               FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0,
                               nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            LARGE_INTEGER sz = {};
            if (GetFileSizeEx(f, &sz) && sz.QuadPart > 0 &&
                sz.QuadPart <= 256LL * 1024 * 1024) {
                raw.resize((size_t)sz.QuadPart);
                DWORD got = 0;
                if (!ReadFile(f, &raw[0], (DWORD)raw.size(), &got, nullptr))
                    raw.clear();
                else raw.resize(got);
            }
            CloseHandle(f);
        }
    }
    if (raw.empty() || !g_repl482Store.ParseStore(raw)) {
        g_repl482Store = Repl482Store();
        g_repl482Store.selfHost = hostId;
    } else if (!hostId.empty() &&
               Net478LowerW(g_repl482Store.selfHost) !=
                   Net478LowerW(hostId)) {
        // Registry host id wins (user renamed/cloned): our old rows become
        // a foreign origin's rows and age stale; sequence continues.
        g_repl482Store.selfHost = hostId;
    }
}
// Caller holds g_repl482Cs. Atomic tmp+rename; failure is silent here and
// surfaces as a resync next start (store is a cache of peer state).
static void Repl482SaveLocked() {
    std::wstring path = Repl482StorePath();
    if (path.empty() || g_repl482Store.selfHost.empty()) return;
    std::string data = g_repl482Store.SerializeStore();
    std::wstring tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    bool ok = WriteFile(f, data.data(), (DWORD)data.size(), &written,
                        nullptr) && written == data.size();
    CloseHandle(f);
    if (ok) MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    else DeleteFileW(tmp.c_str());
}
static std::vector<Repl482Peer> Repl482LoadPeers() {
    return Repl482PeersParse(RegGetStr(L"ReplPeers"));
}
static void Repl482SavePeers(const std::vector<Repl482Peer>& peers) {
    RegSetStr(L"ReplPeers", Repl482PeersSerialize(peers));
}
// Persist one peer's cursors/origin/error back into ReplPeers (matched by
// host+port) without clobbering concurrent peer edits. Caller holds CS.
static void Repl482UpdatePeerLocked(const Repl482Peer& peer) {
    std::vector<Repl482Peer> peers = Repl482LoadPeers();
    for (auto& p : peers)
        if (Lower(p.host) == Lower(peer.host) && p.port == peer.port) {
            p.lastSeq = peer.lastSeq;
            p.pushSeq = peer.pushSeq;
            p.lastSyncUnix = peer.lastSyncUnix;
            p.origin = peer.origin;
            Repl482SavePeers(peers);
            return;
        }
}

// ------------------------------------------------------- issued tokens
static std::string Repl482NewToken() {
    unsigned char bytes[24] = {};
    if (!Net481RandomBytes(bytes, sizeof(bytes))) return "";
    return "sdr_" + Net481Hex(std::string((const char*)bytes, sizeof(bytes)));
}
// Live authorization for /index/repl/* (parent snippet W3). The token
// store is re-read from the registry per request, so revoke/reissue is
// next-request final, including from a second instance / regedit.
static Repl482Auth Repl482AuthorizeHttp(const std::string& providedToken,
                                        const std::wstring& masterToken) {
    Repl482EnsureCs();
    EnterCriticalSection(&g_repl482Cs);
    Idx481UserStore store = Idx481UsersParse(RegGetStr(L"ReplTokens482"));
    int at = -1;
    Repl482Auth auth =
        Repl482AuthorizeInStore(providedToken, masterToken, store, &at);
    if (auth == Repl482Auth::Repl && at >= 0) {
        store.users[at].lastSeenUnix = Idx478UnixNow();
        store.users[at].queries++;   // syncs, in this store's semantics
        RegSetStr(L"ReplTokens482", Idx481UsersSerialize(store));
    }
    LeaveCriticalSection(&g_repl482Cs);
    return auth;
}
static int Repl482ActiveTokenCount() {
    Idx481UserStore store = Idx481UsersParse(RegGetStr(L"ReplTokens482"));
    int n = 0;
    for (const auto& u : store.users) if (!u.revoked) ++n;
    return n;
}

// ------------------------------------------------- local index enumeration
// Enumerate OUR filename rows (MFT/walk volumes) + content rows (g_ci477
// docs). complete=false when the row cap cut enumeration (refresh then
// upserts only, never tombstones). Runs outside g_repl482Cs; the MFT
// shared lock is held while paths are built, so a volume publish waits --
// throttled by the caller to once a minute.
static void Repl482EnumerateLocal(std::vector<Repl482Row>& out,
                                  bool& complete) {
    out.clear();
    complete = true;
    MftLockShared();
    for (const MftVol& vol : g_mftVols) {
        for (size_t i = 0; i < vol.entries.size(); ++i) {
            const MftEntry& e = vol.entries[i];
            if (e.deleted || e.parentIdx == -2) continue;
            if (out.size() >= kRepl482MaxRows) { complete = false; break; }
            std::wstring path;
            if (!MftBuildPath(vol, (int32_t)i, path) ||
                path.size() > kRepl482MaxPathChars)
                continue;
            Repl482Row r;
            r.kind = 'n';
            r.path = path;
            if ((size_t)e.nameOff + e.nameLen <= vol.namePool.size())
                r.name = vol.namePool.substr(e.nameOff, e.nameLen);
            std::wstring n, d, x;
            Repl482SplitPath(path, n, d, x);
            if (r.name.empty()) r.name = n;
            r.dir = d;
            r.ext = e.isDir ? std::wstring() : x;
            r.isDir = e.isDir != 0;
            r.stale = vol.stale;
            // size/mtime unknown: MftEntry does not carry them.
            out.push_back(std::move(r));
        }
        if (!complete) break;
    }
    MftUnlockShared();
    if (RegGetDword(L"ContentIndexOn", 0) && Ci477EnsureLoaded()) {
        Ci477Index::Guard g(&g_ci477.cs_);
        for (const Ci477Index::Doc& doc : g_ci477.docs_) {
            if (!doc.alive) continue;
            if (out.size() >= kRepl482MaxRows) { complete = false; break; }
            if (doc.path.size() > kRepl482MaxPathChars) continue;
            Repl482Row r;
            r.kind = 'c';
            r.path = doc.path;
            Repl482SplitPath(r.path, r.name, r.dir, r.ext);
            r.size = doc.size;
            r.mtime = doc.mtime;
            r.snippet = doc.snippetSrc.substr(0, kRepl482MaxSnippetChars);
            out.push_back(std::move(r));
        }
    }
}
// Refresh our rows from the live indexes (throttled; force for explicit
// sync). No-op while replication is off.
static void Repl482RefreshLocal(bool force) {
    if (!Repl482On()) return;
    long long now = Idx478UnixNow();
    Repl482EnsureCs();
    EnterCriticalSection(&g_repl482Cs);
    if (!force && now - g_repl482LastRefreshUnix < 60) {
        LeaveCriticalSection(&g_repl482Cs);
        return;
    }
    g_repl482LastRefreshUnix = now;   // claim the slot before enumerating
    Repl482EnsureLoadedLocked(true);
    LeaveCriticalSection(&g_repl482Cs);
    std::vector<Repl482Row> enumerated;
    bool complete = true;
    Repl482EnumerateLocal(enumerated, complete);
    EnterCriticalSection(&g_repl482Cs);
    int changed = g_repl482Store.RefreshLocal(enumerated, complete, now);
    g_repl482Store.Prune(now);
    if (changed > 0) Repl482SaveLocked();
    LeaveCriticalSection(&g_repl482Cs);
}

// ------------------------------------------------------------ HTTP serving
static bool Repl482HttpPath(const std::string& path) {
    return path == "/index/repl/delta" || path == "/index/repl/snapshot" ||
           path == "/index/repl/push";
}
// Dispatch for /index/repl/* AFTER the parent handler's private-IP check
// and Repl482AuthorizeHttp (snippet W3). Returns true when handled.
static bool Repl482HandleHttp(
    const std::string& path, const std::string& method,
    const std::string& target, const std::string& body,
    const std::function<bool(const char*, size_t)>& sendFn) {
    if (!Repl482HttpPath(path)) return false;
    if (!Repl482On()) {
        Idx478SendJson(sendFn, 403,
                       "{\"ok\":false,\"error\":\"repl-off\"}");
        return true;
    }
    long long now = Idx478UnixNow();
    if (path == "/index/repl/push") {
        if (method != "POST") {
            Idx478SendJson(sendFn, 405,
                           "{\"ok\":false,\"error\":\"POST only\"}");
            return true;
        }
        Repl482EnsureCs();
        EnterCriticalSection(&g_repl482Cs);
        Repl482EnsureLoadedLocked(true);
        Repl482ApplyStats st;
        bool ok = g_repl482Store.ApplyExport(body, L"", now, st);
        unsigned long long appliedSeq = 0;
        if (ok) {
            auto it = g_repl482Store.origins.find(Net478LowerW(st.host));
            if (it != g_repl482Store.origins.end())
                appliedSeq = it->second.appliedSeq;
            if (st.applied > 0 || st.deletedNow > 0) Repl482SaveLocked();
        }
        LeaveCriticalSection(&g_repl482Cs);
        if (!ok) {
            Idx478SendJson(sendFn, 400,
                           "{\"ok\":false,\"error\":\"bad export\"}");
            return true;
        }
        Idx478SendJson(sendFn, 200,
                       "{\"ok\":true,\"applied\":" +
                           std::to_string(st.applied) +
                           ",\"ignored\":" + std::to_string(st.ignored) +
                           ",\"rejected\":" + std::to_string(st.rejected) +
                           ",\"appliedSeq\":" +
                           std::to_string(appliedSeq) + "}");
        return true;
    }
    if (method != "GET") {
        Idx478SendJson(sendFn, 405, "{\"ok\":false,\"error\":\"GET only\"}");
        return true;
    }
    Repl482RefreshLocal(false);
    std::string out;
    {
        Repl482EnsureCs();
        EnterCriticalSection(&g_repl482Cs);
        Repl482EnsureLoadedLocked(true);
        Repl482ExportInfo info;
        if (path == "/index/repl/snapshot") {
            out = g_repl482Store.ExportSnapshot(now, kRepl482MaxExportRows,
                                                kRepl482MaxExportBytes, info);
        } else {
            unsigned long long since = 0;
            size_t q = target.find('?');
            if (q != std::string::npos)
                for (char c : Net481FormGet(target.substr(q + 1), "since"))
                    if (c >= '0' && c <= '9')
                        since = since * 10 + (unsigned)(c - '0');
            out = g_repl482Store.ExportDelta(since, now,
                                             kRepl482MaxExportRows,
                                             kRepl482MaxExportBytes, info);
        }
        LeaveCriticalSection(&g_repl482Cs);
    }
    Idx478SendResponse(sendFn, 200, "application/x-ndjson; charset=utf-8",
                       out);
    return true;
}

// ------------------------------------------------------------- peer sync
// One HTTP request to a peer over the existing Net477Sock transport
// (plain :8975 / TLS :8977 with optional SHA-1 pin, same as remotes).
// Token goes in the Authorization header, never the URL or status.
static bool Repl482HttpRequest(const Repl482Peer& peer,
                               const std::string& method,
                               const std::string& path,
                               const std::string& body, std::string& respBody,
                               std::wstring& status) {
    respBody.clear();
    Net477Sock sock;
    if (!sock.Connect(peer.host, peer.port, 30000, status)) return false;
    if (peer.tls) {
        sock.tlsManualValidation = true;   // self-signed LAN cert (see pin)
        if (!sock.StartTls(peer.host, status)) {
            status = L"Replication TLS failed for " + peer.host + L": " +
                     status;
            return false;
        }
        if (!peer.pin.empty()) {
            std::wstring peerFp = sock.PeerCertSha1Hex();
            if (peerFp.empty() || !Idx478FingerprintEq(peerFp, peer.pin)) {
                status = L"Replication TLS certificate pin mismatch for " +
                         peer.host + L" (refusing)";
                return false;
            }
        }
    }
    std::string req = method + " " + path + " HTTP/1.1\r\nHost: " +
                      Net478ToUtf8(peer.host) +
                      "\r\nAuthorization: Bearer " +
                      Net478ToUtf8(peer.token) +
                      "\r\nAccept: application/x-ndjson\r\n";
    if (method == "POST")
        req += "Content-Type: application/x-ndjson\r\nContent-Length: " +
               std::to_string(body.size()) + "\r\n";
    req += "Connection: close\r\n\r\n" + body;
    if (!sock.SendAll(req)) {
        status = L"Replication request send failed for " + peer.host;
        return false;
    }
    std::string resp;
    char tmp[32768];
    for (;;) {
        int n = sock.RecvSome(tmp, sizeof(tmp));
        if (n < 0) {
            status = L"Replication response read failed for " + peer.host;
            return false;
        }
        if (n == 0) break;
        resp.append(tmp, (size_t)n);
        if (resp.size() > 40u * 1024 * 1024) {
            status = L"Replication response too large from " + peer.host;
            return false;
        }
    }
    sock.Close();
    size_t headEnd = resp.find("\r\n\r\n");
    if (headEnd == std::string::npos) {
        status = L"Replication peer " + peer.host +
                 L" sent a malformed response";
        return false;
    }
    int code = 0;
    size_t sp = resp.find(' ');
    if (sp != std::string::npos) code = atoi(resp.c_str() + sp + 1);
    respBody = resp.substr(headEnd + 4);
    if (code == 401) {
        status = L"Peer " + peer.host +
                 L" rejected the replication token (use its master or "
                 L"sdr_ token, not a per-user sdu_ token)";
        return false;
    }
    if (code == 403) {
        status = respBody.find("repl-off") != std::string::npos
                     ? L"Peer " + peer.host +
                           L" has replication OFF (:indexserver repl on "
                           L"there)"
                     : L"Peer " + peer.host +
                           L" refused this network (private IP only)";
        return false;
    }
    if (code == 404) {
        status = L"Peer " + peer.host +
                 L" has no replication endpoint (older StarDesktop?)";
        return false;
    }
    if (code != 200) {
        status = L"Peer " + peer.host + L" returned HTTP " +
                 std::to_wstring(code);
        return false;
    }
    return true;
}
// Pull then push with one peer. Blocking; worker thread only. Updates and
// persists the peer's cursors/origin/lastSync; returns a summary line.
static std::wstring Repl482SyncPeer(Repl482Peer peer) {
    long long now = Idx478UnixNow();
    std::wstring status;
    int pulled = 0, pushed = 0;
    // Pull: delta pages from lastSeq; needSnapshot -> snapshot -> delta.
    for (int page = 0; page < 128; ++page) {
        std::string body;
        std::string path = "/index/repl/delta?since=" +
                           std::to_string(peer.lastSeq);
        if (!Repl482HttpRequest(peer, "GET", path, "", body, status))
            break;
        Repl482ApplyStats st;
        bool ok;
        {
            Repl482EnsureCs();
            EnterCriticalSection(&g_repl482Cs);
            Repl482EnsureLoadedLocked(true);
            ok = g_repl482Store.ApplyExport(body, peer.origin, now, st);
            if (ok && !st.needSnapshot &&
                (st.applied > 0 || st.deletedNow > 0))
                Repl482SaveLocked();
            LeaveCriticalSection(&g_repl482Cs);
        }
        if (!ok) { status = st.error; break; }
        if (peer.origin.empty()) peer.origin = st.host;   // TOFU pin
        if (st.needSnapshot) {
            if (!Repl482HttpRequest(peer, "GET", "/index/repl/snapshot", "",
                                    body, status))
                break;
            {
                Repl482EnsureCs();
                EnterCriticalSection(&g_repl482Cs);
                Repl482EnsureLoadedLocked(true);
                ok = g_repl482Store.ApplyExport(body, peer.origin, now, st);
                if (ok && (st.applied > 0 || st.deletedNow > 0))
                    Repl482SaveLocked();
                LeaveCriticalSection(&g_repl482Cs);
            }
            if (!ok) { status = st.error; break; }
            pulled += st.applied;
            if (st.cursorSeq > peer.lastSeq) peer.lastSeq = st.cursorSeq;
            continue;   // then delta from the snapshot cursor
        }
        pulled += st.applied;
        unsigned long long before = peer.lastSeq;
        if (st.cursorSeq > peer.lastSeq) peer.lastSeq = st.cursorSeq;
        if (!st.more) { status.clear(); break; }
        if (peer.lastSeq == before) {
            status = L"Peer " + peer.host + L" delta made no progress";
            break;
        }
    }
    // Push: our delta pages since the peer's acknowledged pushSeq. Clean
    // only with the parent's POST-body cap raise (snippet W3); a truncated
    // push is rejected by the peer as a bad export, never half-applied
    // at header level, and pushSeq does not advance.
    if (status.empty()) {
        for (int page = 0; page < 128; ++page) {
            std::string body;
            Repl482ExportInfo info;
            {
                Repl482EnsureCs();
                EnterCriticalSection(&g_repl482Cs);
                Repl482EnsureLoadedLocked(true);
                body = g_repl482Store.ExportDelta(
                    peer.pushSeq, now, kRepl482MaxExportRows,
                    kRepl482MaxExportBytes, info);
                LeaveCriticalSection(&g_repl482Cs);
            }
            if (info.rows == 0 && !info.more) break;
            std::string resp;
            if (!Repl482HttpRequest(peer, "POST", "/index/repl/push", body,
                                    resp, status))
                break;
            Json478 j;
            if (!Json478Parse(resp, j) ||
                (unsigned long long)j.GetNum("appliedSeq", 0) <=
                    peer.pushSeq) {
                if (info.more)
                    status = L"Peer " + peer.host +
                             L" push made no progress";
                break;
            }
            pushed += (int)info.rows;
            peer.pushSeq = (unsigned long long)j.GetNum("appliedSeq", 0);
            if (!info.more) break;
        }
    }
    peer.lastError = status;
    if (status.empty()) peer.lastSyncUnix = now;
    {
        Repl482EnsureCs();
        EnterCriticalSection(&g_repl482Cs);
        Repl482UpdatePeerLocked(peer);
        LeaveCriticalSection(&g_repl482Cs);
    }
    if (!status.empty()) return peer.host + L": " + status;
    return peer.host + L" (" + peer.origin + L"): pulled " +
           std::to_wstring(pulled) + L" row(s) to seq " +
           std::to_wstring(peer.lastSeq) + L", pushed " +
           std::to_wstring(pushed) + L" row(s) to seq " +
           std::to_wstring(peer.pushSeq);
}
static volatile LONG g_repl482Syncing = 0;
static std::wstring g_repl482SyncOnlyHost;   // empty = all peers
static std::wstring Repl482SyncAll() {
    Repl482RefreshLocal(true);
    std::vector<Repl482Peer> peers = Repl482LoadPeers();
    std::wstring only;
    {
        Repl482EnsureCs();
        EnterCriticalSection(&g_repl482Cs);
        only = g_repl482SyncOnlyHost;
        LeaveCriticalSection(&g_repl482Cs);
    }
    std::wstring summary;
    int done = 0;
    for (const auto& peer : peers) {
        if (!only.empty() && Lower(peer.host) != Lower(only)) continue;
        if (!summary.empty()) summary += L" · ";
        summary += Repl482SyncPeer(peer);
        ++done;
    }
    if (done == 0)
        summary = peers.empty()
                      ? L"No replication peers. Add one: :indexserver repl "
                        L"peer add <host> <token> [tls] [pin <fp>]"
                      : L"No peer named " + only;
    Repl482EnsureCs();
    EnterCriticalSection(&g_repl482Cs);
    g_repl482LastSyncSummary = summary;
    LeaveCriticalSection(&g_repl482Cs);
    return summary;
}
static DWORD WINAPI Repl482SyncThread(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    Repl482SyncAll();
    InterlockedExchange(&g_repl482Syncing, 0);
    return 0;
}
// Start an async sync (all peers, or one host). False = already running.
static bool Repl482SyncNowAsync(const std::wstring& onlyHost) {
    if (InterlockedCompareExchange(&g_repl482Syncing, 1, 0) != 0)
        return false;
    Repl482EnsureCs();
    EnterCriticalSection(&g_repl482Cs);
    g_repl482SyncOnlyHost = onlyHost;
    LeaveCriticalSection(&g_repl482Cs);
    HANDLE th = CreateThread(nullptr, 0, Repl482SyncThread, nullptr, 0,
                             nullptr);
    if (!th) {
        InterlockedExchange(&g_repl482Syncing, 0);
        return false;
    }
    CloseHandle(th);
    return true;
}
// Interval service: while ReplOn and peers exist, sync every
// ReplIntervalMin minutes. Parent calls Repl482ServiceSync() at autostart
// (snippet W5); the repl on/off command calls it too.
static volatile LONG g_repl482ServiceRunning = 0;
static volatile LONG g_repl482ServiceStop = 0;
static DWORD WINAPI Repl482ServiceThread(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    long long lastRun = 0;
    while (!InterlockedCompareExchange(&g_repl482ServiceStop, 0, 0) &&
           Repl482On()) {
        long long now = Idx478UnixNow();
        if (now - lastRun >= (long long)Repl482IntervalMin() * 60) {
            lastRun = now;
            if (InterlockedCompareExchange(&g_repl482Syncing, 1, 0) == 0) {
                Repl482EnsureCs();
                EnterCriticalSection(&g_repl482Cs);
                g_repl482SyncOnlyHost.clear();
                LeaveCriticalSection(&g_repl482Cs);
                Repl482SyncAll();
                InterlockedExchange(&g_repl482Syncing, 0);
            }
        }
        Sleep(5000);
    }
    InterlockedExchange(&g_repl482ServiceRunning, 0);
    return 0;
}
static void Repl482ServiceSync() {
    if (!Repl482On() || Repl482LoadPeers().empty()) {
        InterlockedExchange(&g_repl482ServiceStop, 1);
        return;
    }
    InterlockedExchange(&g_repl482ServiceStop, 0);
    if (InterlockedCompareExchange(&g_repl482ServiceRunning, 1, 0) != 0)
        return;
    HANDLE th = CreateThread(nullptr, 0, Repl482ServiceThread, nullptr, 0,
                             nullptr);
    if (th) CloseHandle(th);
    else InterlockedExchange(&g_repl482ServiceRunning, 0);
}

// ------------------------------------------------- status / search / admin
static Repl482Status Repl482GetStatus() {
    Repl482Status s;
    s.on = Repl482On();
    s.intervalMin = Repl482IntervalMin();
    s.activeTokens = Repl482ActiveTokenCount();
    s.peers = Repl482LoadPeers();
    for (auto& p : s.peers) p.token.clear();   // never display peer tokens
    Repl482EnsureCs();
    EnterCriticalSection(&g_repl482Cs);
    Repl482EnsureLoadedLocked(false);
    s.hostId = g_repl482Store.selfHost;
    s.selfSeq = g_repl482Store.selfSeq;
    s.totalRows = g_repl482Store.rows.size();
    s.tombstones = g_repl482Store.Tombstones();
    if (!s.hostId.empty())
        s.selfRows = g_repl482Store.CountOrigin(s.hostId, true);
    for (const auto& kv : g_repl482Store.origins) {
        size_t live = g_repl482Store.CountOrigin(kv.first, true);
        s.originLines.push_back(
            L"origin " + kv.first + L": applied seq " +
            std::to_wstring(kv.second.appliedSeq) + L", " +
            std::to_wstring(live) + L" live row(s), last sync " +
            Net481FmtUnixUtc(kv.second.lastSyncUnix));
    }
    if (!g_repl482LastSyncSummary.empty())
        s.originLines.push_back(L"last sync: " + g_repl482LastSyncSummary);
    LeaveCriticalSection(&g_repl482Cs);
    return s;
}
static std::string Repl482AdminSectionHtml(bool tls) {
    return Repl482AdminHtmlFor(Repl482GetStatus(), tls);
}
// Merge replicated rows into a search result set (parent snippet W4, in
// Ultra477MergeExtras). Rows are marked [host] + Replica @ host (stale).
// Returns rows added. No-op (0) while replication is off.
static size_t Repl482MergeSearch(const std::wstring& query, bool content,
                                std::vector<UltraRow>& out,
                                size_t limit = 200) {
    if (!Repl482On() || Net478TrimW(query).empty()) return 0;
    long long staleAfter = (long long)Repl482IntervalMin() * 120;
    if (staleAfter < 900) staleAfter = 900;
    std::vector<Repl482Row> hits;
    {
        Repl482EnsureCs();
        EnterCriticalSection(&g_repl482Cs);
        Repl482EnsureLoadedLocked(false);
        hits = g_repl482Store.Search(query, content, limit, Idx478UnixNow(),
                                     staleAfter);
        LeaveCriticalSection(&g_repl482Cs);
    }
    size_t added = 0;
    for (const Repl482Row& r : hits) {
        std::wstring where = Repl482MatchWhere(r);
        bool dup = false;
        for (const UltraRow& m : out)
            if (Lower(m.fullPath) == Lower(r.path) &&
                m.matchWhere == where) { dup = true; break; }
        if (dup) continue;
        UltraRow row;
        row.name = r.name;
        row.dir = Repl482MarkedDir(r);
        row.fullPath = r.path;   // origin host's own path, as with remotes
        row.ext = r.ext;
        row.size = r.size;
        row.mtime = r.mtime;
        row.isDir = r.isDir;
        row.attrs = r.isDir ? FILE_ATTRIBUTE_DIRECTORY
                            : FILE_ATTRIBUTE_NORMAL;
        row.statLoaded = true;
        row.snippet = r.snippet;
        row.matchWhere = where;
        out.push_back(std::move(row));
        ++added;
    }
    return added;
}

// ------------------------------------------------------------- command
// :indexserver repl on|off|status|sync [host]|peer add|remove|list|
//                    token add|revoke|list|interval <min>
// w[0] == "repl" (mirrors Idx481UsersCommand's w[0] == "users").
// Returns the tip text; token add shows the new token once in that tip.
static std::wstring Repl482Command(const std::vector<std::wstring>& w) {
    std::wstring sub = w.size() >= 2 ? Lower(w[1]) : L"status";
    if (sub == L"on") {
        std::wstring hostId = Repl482HostId(true);
        RegSetDword(L"ReplOn", 1);
        Repl482EnsureCs();
        EnterCriticalSection(&g_repl482Cs);
        Repl482EnsureLoadedLocked(true);
        LeaveCriticalSection(&g_repl482Cs);
        Repl482ServiceSync();
        bool tls = RegGetDword(L"IndexServerTlsOn", 0) ||
                   RegGetDword(L"IndexServerTlsOnly", 0);
        return L"Replication ON (host " + hostId + L", every " +
               std::to_wstring(Repl482IntervalMin()) +
               L" min). Serving peers also needs :indexserver on. "
               L"Issue a peer token: :indexserver repl token add <name>; "
               L"add a peer: :indexserver repl peer add <host> <token> "
               L"[tls] [pin <fp>]." +
               (tls ? std::wstring()
                    : std::wstring(L" WARNING: plain HTTP moves the whole "
                                   L"index + tokens in clear text; prefer "
                                   L":indexserver tls only + pinned peers."));
    }
    if (sub == L"off") {
        RegSetDword(L"ReplOn", 0);
        Repl482ServiceSync();
        return L"Replication OFF (endpoints refuse, auto-sync stopped; "
               L"replicated rows are kept and stop merging into search).";
    }
    if (sub == L"sync") {
        if (!Repl482On())
            return L"Replication is OFF. :indexserver repl on first.";
        std::wstring only = w.size() >= 3 ? w[2] : L"";
        return Repl482SyncNowAsync(only)
                   ? L"Replication sync started" +
                         (only.empty() ? std::wstring(L" (all peers)")
                                       : L" with " + only) +
                         L"; :indexserver repl status shows the result."
                   : L"A replication sync is already running.";
    }
    if (sub == L"interval" && w.size() >= 3) {
        int mins = _wtoi(w[2].c_str());
        if (mins < 1) mins = 1;
        if (mins > 1440) mins = 1440;
        RegSetDword(L"ReplIntervalMin", (DWORD)mins);
        return L"Replication interval set to " + std::to_wstring(mins) +
               L" min (applies while replication is on).";
    }
    if (sub == L"peer" && w.size() >= 3) {
        std::wstring action = Lower(w[2]);
        if (action == L"add") {
            // peer add <host> [port] <token> [tls] [pin <fingerprint>]
            if (w.size() < 5)
                return L"Usage: :indexserver repl peer add <host> [port] "
                       L"<token> [tls] [pin <sha1-fingerprint>]";
            Repl482Peer peer;
            peer.host = w[3];
            if (!Repl482PeerHostValid(peer.host))
                return L"Refused: invalid peer host.";
            size_t at = 4;
            if (w.size() >= 6 &&
                w[4].find_first_not_of(L"0123456789") ==
                    std::wstring::npos) {
                peer.port = _wtoi(w[4].c_str());
                at = 5;
            }
            if (at >= w.size()) return L"Missing token.";
            peer.token = w[at++];
            for (; at < w.size(); ++at) {
                std::wstring v = Lower(w[at]);
                if (v == L"tls") peer.tls = true;
                else if (v == L"pin" && at + 1 < w.size())
                    peer.pin = w[++at];
            }
            if (peer.port <= 0 || peer.port > 65535)
                peer.port = peer.tls ? 8977 : 8975;
            Repl482EnsureCs();
            EnterCriticalSection(&g_repl482Cs);
            std::vector<Repl482Peer> peers = Repl482LoadPeers();
            bool replaced = false;
            for (auto& p : peers)
                if (Lower(p.host) == Lower(peer.host) &&
                    p.port == peer.port) {
                    p = peer;   // cursors/origin reset: fresh trust
                    replaced = true;
                }
            if (!replaced) {
                if (peers.size() >= 16) {
                    LeaveCriticalSection(&g_repl482Cs);
                    return L"Refused: peer limit reached (16).";
                }
                peers.push_back(peer);
            }
            Repl482SavePeers(peers);
            LeaveCriticalSection(&g_repl482Cs);
            Repl482ServiceSync();
            return L"Replication peer " + peer.host + L":" +
                   std::to_wstring(peer.port) +
                   (peer.tls ? L" (TLS" : L" (plain") +
                   (peer.pin.empty() ? L")" : L", pinned)") +
                   L" saved (token not shown). " +
                   (Repl482On()
                        ? L"Sync now: :indexserver repl sync " + peer.host
                        : L"Enable with :indexserver repl on.");
        }
        if (action == L"remove" && w.size() >= 4) {
            Repl482EnsureCs();
            EnterCriticalSection(&g_repl482Cs);
            std::vector<Repl482Peer> peers = Repl482LoadPeers();
            size_t before = peers.size();
            peers.erase(std::remove_if(peers.begin(), peers.end(),
                                       [&](const Repl482Peer& p) {
                                           return Lower(p.host) ==
                                                  Lower(w[3]);
                                       }),
                        peers.end());
            Repl482SavePeers(peers);
            LeaveCriticalSection(&g_repl482Cs);
            Repl482ServiceSync();
            return peers.size() < before
                       ? L"Replication peer " + w[3] +
                             L" removed (its replicated rows are kept "
                             L"until they age stale)."
                       : L"No replication peer named " + w[3] + L".";
        }
        return Repl482StatusText(Repl482GetStatus());
    }
    if (sub == L"token") {
        std::wstring action = w.size() >= 3 ? Lower(w[2]) : L"list";
        Repl482EnsureCs();
        EnterCriticalSection(&g_repl482Cs);
        Idx481UserStore store =
            Idx481UsersParse(RegGetStr(L"ReplTokens482"));
        if (action == L"add" && w.size() >= 4) {
            std::string token = Repl482NewToken();
            if (token.empty()) {
                LeaveCriticalSection(&g_repl482Cs);
                return L"Refused: OS RNG unavailable; no token created.";
            }
            std::wstring err =
                store.AddOrReissue(w[3], token, Idx478UnixNow());
            if (err.empty())
                RegSetStr(L"ReplTokens482", Idx481UsersSerialize(store));
            LeaveCriticalSection(&g_repl482Cs);
            if (!err.empty()) return L"Refused: " + err;
            return L"Replication token for " + w[3] +
                   L" (shown once): " + Net478FromUtf8(token) +
                   L" — give it to that peer for :indexserver repl peer "
                   L"add <this-host> <token>. It can only pull/push "
                   L"replication, never search or /admin; revoke/reissue "
                   L"kills it immediately.";
        }
        if (action == L"revoke" && w.size() >= 4) {
            bool done = store.Revoke(w[3]);
            if (done)
                RegSetStr(L"ReplTokens482", Idx481UsersSerialize(store));
            LeaveCriticalSection(&g_repl482Cs);
            return done ? L"Replication token " + w[3] +
                              L" revoked; it stopped working immediately."
                        : L"No active replication token named " + w[3] +
                              L".";
        }
        LeaveCriticalSection(&g_repl482Cs);
        if (store.users.empty())
            return L"No replication tokens. Add one: :indexserver repl "
                   L"token add <name>. Peers may also use the master "
                   L"token; per-user sdu_ search tokens never replicate.";
        std::wstring list;
        for (const auto& u : store.users) {
            if (!list.empty()) list += L" · ";
            list += u.name + (u.revoked ? L" (revoked)" : L"") + L", " +
                    std::to_wstring(u.queries) + L" sync(s), last seen " +
                    Net481FmtUnixUtc(u.lastSeenUnix);
        }
        return L"Replication tokens: " + list +
               L" · :indexserver repl token add|revoke <name>";
    }
    return Repl482StatusText(Repl482GetStatus());
}
#endif  // REPL482_HOST_TEST

// ============================================================================
// PARENT INTEGRATION SNIPPETS (exact sites, 4.81.0 line numbers)
// ============================================================================
// W1. main.cpp, after line 9626 (#include "feat_v481_index.h"):
//       #include "feat_v482_repl.h"   // 4.82.0 central-index replication
//
// W2. feat_v477_net.h Idx478ParseTarget (~line 2974), whitelist the three
//     replication paths alongside the 4.81 admin/users paths:
//       if (path != "/index/search" && path != "/index/ping" &&
//           path != "/admin" && path != "/admin/rotate" &&
//           path != "/admin/users/add" && path != "/admin/users/revoke" &&
//           path != "/index/repl/delta" && path != "/index/repl/snapshot" &&
//           path != "/index/repl/push")
//           return false;
//
// W3. feat_v477_net.h: forward declarations next to the 4.81 block
//     (~line 3131, before Idx478HandleConnection), because the handler
//     sits before this header in the TU:
//       static bool Repl482HttpPath(const std::string&);
//       enum class Repl482Auth : int;
//       static Repl482Auth Repl482AuthorizeHttp(const std::string&,
//           const std::wstring&);
//       static bool Repl482HandleHttp(const std::string&,
//           const std::string&, const std::string&, const std::string&,
//           const std::function<bool(const char*, size_t)>&);
//     In Idx478HandleConnection: (a) raise the POST body cap for push
//     only -- replace `if (cl > 65536) cl = 65536;` (~line 3190) with
//       size_t clCap = path == "/index/repl/push"
//                          ? 40u * 1024 * 1024 : 65536;
//       if (cl > clCap) cl = clCap;
//     (b) replace the auth check (~line 3217) so replication paths use
//     replication scope and everything else is unchanged:
//       if (token.empty()) token = Net481BearerToken(req);
//       std::wstring authUser;
//       bool authed = Repl482HttpPath(path)
//           ? Repl482AuthorizeHttp(token, expectToken) != Repl482Auth::Deny
//           : Idx481Authorize(token, expectToken, path, &authUser) !=
//                 Idx481Auth::Deny;
//       if (!authed) {
//           Idx478SendJson(sendFn, 401,
//               "{\"ok\":false,\"error\":\"bad token\"}");
//           return;
//       }
//       if (Repl482HttpPath(path)) {
//           Idx478NoteClient(ip, "repl");
//           Repl482HandleHttp(path, method, target, body, sendFn);
//           return;
//       }
//     (Private-IP check above is untouched; Repl482HandleHttp itself
//     refuses with 403 repl-off while ReplOn is off, so a master/sdr_
//     token cannot pull an index the user never opted into replicating.
//     Note the 10 s socket timeouts in Idx477ConnThread/Idx478TlsConnThread
//     bound one page transfer; pages are capped at 32 MiB, fine on LAN.)
//
// W4. feat_v477_integrate.h Ultra477MergeExtras (~line 1113): forward-
//     declare before it
//       static size_t Repl482MergeSearch(const std::wstring&, bool,
//           std::vector<UltraRow>&, size_t);
//     and call after the content-index merge, before the multi-host
//     remotes block (~line 1148):
//       {   // 4.82.0 replicated rows (marked [host], stale-labelled)
//           bool content = !Trim(cq).empty();
//           std::wstring q = content ? Trim(cq) : Trim(nameQ);
//           if (!q.empty()) {
//               std::vector<UltraRow> repl;
//               if (Repl482MergeSearch(q, content, repl, 200))
//                   merge(repl);
//           }
//       }
//     (Repl482MergeSearch is a no-op while ReplOn is off.)
//
// W5. feat_v477_integrate.h IndexServer477Command, next to the users
//     branch (line 1621):
//       if (w0 == L"repl") { tip(Repl482Command(w)); return; }
//     with a forward declaration before IndexServer477Command
//     (~line 1516):  static std::wstring Repl482Command(
//                        const std::vector<std::wstring>&);
//     Status tip (~line 1738): append "|repl on|off|status|sync|peer|
//     token" to the usage list. Index477MaybeAutostart (line 1743): add
//       { static void Repl482ServiceSync(); Repl482ServiceSync(); }
//     -- or the same forward declaration at file scope near W4's; the
//     service is a no-op unless ReplOn and peers exist. main.cpp command
//     table (line 10461): indexserver usage add "|repl", description
//     add "optional index replication".
//
// W6. feat_v481_net2.h Idx481AdminHtmlWithUsers (~line 921): forward-
//     declare `static std::string Repl482AdminSectionHtml(bool);` before
//     it and splice the fragment with the users section:
//       std::string section = Idx481AdminUsersHtml(store, masterToken,
//                                                  tls) +
//                             Repl482AdminSectionHtml(tls);
//     (line 932; the existing </body> splice then carries both.)
//
// W7. Self-test: main.cpp after V481NetSelfTest(); (line 42930):
//       V482ReplSelfTest();
//
// W8. Settings (feat_v479_settings.h): kRegSettings (~line 425) add
//       { L"ReplOn", 1, 0 }, { L"ReplIntervalMin", 30, 1 },   // 4.82.0
//     kStrSettings (~line 441) add
//       L"ReplPeers",        // 4.82.0 peer list (tokens plain, as remotes)
//       L"ReplHostId",       // 4.82.0 generated host id
//       L"ReplTokens482",    // 4.82.0 replication-token store (hashes only)
//     and bump docs/settings-test.md counts (+2 DWORD, +3 string).
//     Settings UI suggestion: central-index section gains "Index
//     replication: OFF/ON, N peer(s), every M min (manage with
//     :indexserver repl ...)" read-only line + the plain-HTTP bulk-data
//     warning -- do NOT put token creation or peer tokens in settings
//     (shown-once flow belongs in the command). No new toggle defaults on:
//     ReplOn absent = off, ReplIntervalMin absent = 15, ReplPeers absent =
//     no peers.
//
// Docs suggestion (docs/search-parity.md, central-index row): replace
// "Still no replication of the index itself ..." with "4.82.0: opt-in
// index replication (off by default, :indexserver repl): snapshot/delta
// JSON-lines of filename rows (path/isDir/stale; no size/mtime -- MFT
// entries carry none) and content rows (path/size/mtime/snippet only, no
// postings, so replica content search is snippet-substring), tombstone
// deletes, host-owned rows marked [host] with stale labelling, pull+push
// over the same :8975/:8977 private-IP listeners, replication-scoped
// sdr_ tokens (hashed at rest, shown once, revocable; per-user sdu_
// tokens cannot replicate and sdr_ tokens cannot search/admin), caps
// 250k rows/store and 32 MiB/page. No transitive relay; plain HTTP
// exposes the whole index on the LAN -- TLS + pin recommended."
// ============================================================================
