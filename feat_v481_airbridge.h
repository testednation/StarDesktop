// ============================================================================
// 4.81.0 AirBridge slice E: cheap wins on the three Partial rows.
// Included AFTER feat_v478_airbridge.h (which feat_v477_airbridge.h pulls in
// at its end), i.e. in main.cpp right after the feat_v477_airbridge.h line.
// Clean-room native code; no new dependencies (reuses the 4.78 pure
// SHA-256/hex/constant-time helpers and the existing registry stores).
//
// 1. Extension pairing tokens survive room/process restart.
//    4.78 tokens were HMAC session cookies keyed by the per-boot secret
//    (g_abSecret) plus an in-memory device row, so every restart killed
//    them. 4.81 issues an opaque bearer token instead:
//
//        ab1.<16-hex token/device id>.<64-hex random secret>
//
//    Only SHA-256("StarDesktopAirBridgeExtToken.v1\0" + token) is stored,
//    with label/created/expires/last-used/approved/revoked, as REG_MULTI_SZ
//    "AbExtTokens" in the same store as everything else (HKCU
//    Software\StarDesktop in the app, HKLM ...\AirBridgeService in service
//    mode — same split as AbPushSubs/AbVapidPriv). The plaintext token is
//    returned once at pairing and never written anywhere. Verify hashes the
//    presented token and constant-time-compares against the stored hash
//    (a dummy compare runs for unknown ids, and revoked/expired/pending
//    are only reported after the hash matches). Browser session cookies
//    are unchanged: still per-boot, still die on restart by design.
//    Revocation is a tombstone (revoked=1, kept 90 days) so a later
//    HKCU<->HKLM merge cannot resurrect a revoked pairing. Expiry defaults
//    to 30 days (as 4.78), configurable for new pairings, 0 = never.
//    Legacy 4.78 HMAC tokens still verify via Ab478ExtAuth fallback for
//    the rest of the boot that issued them; they were never persisted, so
//    pairings made before 4.81 still need one re-pair after upgrading.
//
// 2. Windows-service settings refresh without reinstall.
//    LocalSystem cannot read the user's HKCU, so the HKLM snapshot stays —
//    but `:airbridge service refresh` (elevated once, like install)
//    re-snapshots HKCU -> HKLM without touching the SCM registration, and
//    a watcher thread inside the service polls the snapshot hash every 5 s
//    and applies changes live (room/PIN/capacity/toggles/https/mdns/hub/
//    vault + merged extension tokens) without dropping the room, devices
//    or sessions. Extension tokens and push subscriptions are merged
//    (union, revocations win) rather than overwritten, because the service
//    can create both while it hosts the room; a service-side VAPID key is
//    preserved instead of being clobbered by the HKCU one. Still needs
//    reinstall/restart: exe path or service account/start-type changes
//    (SCM config), loading a new binary (stop/start the service), and a
//    fresh HTTPS cert after a LAN-IP change (SANs are baked into the
//    cached cert). A service still running a pre-4.81 binary has no
//    watcher: refresh writes the snapshot, it applies at next service
//    start. Refresh never auto-runs; nothing here installs anything.
//
// 3. Drag-start flyout: evidence tracker over the 4.78 heuristic.
//    The decision table (Ab477DragDecision) is unchanged; a pure tracker
//    feeds it latched evidence across the ~120 ms evals of one drag:
//    drag-image/layered evidence latches for the rest of the drag (the
//    shell drag image can hide over some drop targets), OLE cursor
//    feedback only counts for no-drop / app-defined (copy/move) shapes —
//    4.78 counted ANY cursor change, so arrow->hand (link drag) and
//    ibeam->arrow (text drag) read as OLE feedback — an app-defined
//    cursor present from the first eval (firstCursor is only sampled at
//    the first eval, >=24 px in, so the transition is often already over)
//    counts after 2 consecutive evals, and caption/deny source evidence
//    vetoes the rest of the drag. No new drag-image class names: the
//    known list stays SysDragImage/DragImage/QtDragImage until someone
//    verifies more with Spy++ during real drags; inventing class names
//    would be blind churn. UIA remains a dead end for Explorer drags
//    (Drag pattern events are not raised by Explorer file surfaces, see
//    feat_v477_airbridge.h), and there is still no public OLE drag-start
//    event, so this stays honestly Partial — just measurably less wrong
//    on synthetic sequences (see V481AirSelfTest).
//
// Layout mirrors 4.78: pure std-only section first (token store, snapshot
// diff/merge, drag tracker; compiles with -DAB481_PURE_ONLY on top of
// -DAB478_PURE_ONLY feat_v478_airbridge.h), Windows wiring after it.
//
// ---- INTEGRATION (parent; this file edits nothing existing) ---------------
// a) main.cpp, after the feat_v477_airbridge.h include (~line 9617; that
//    include pulls in feat_v478_airbridge.h at its end):
//        #include "feat_v481_airbridge.h" // 4.81.0: persistent ext tokens,
//                                          // service refresh, drag tracker
// b) feat_v476_airbridge.h, with the other Ab478* forward declarations
//    (~line 54), so 4.76/4.77 call sites can see the 4.81 hooks:
//        static bool Ab481ExtAuth(const std::string& head, const std::string& ip,
//                                 std::string& devIdOut);
//        static bool Ab481Command(const std::wstring& low, const std::wstring& arg);
//        static bool Ab481HandleRoute(SOCKET s, const std::string& method,
//            const std::string& path, const std::string& target,
//            const std::string& head, const std::string& ip, bool isHost,
//            bool authed, const std::string& devId,
//            const std::function<std::string(long long)>& readBody);
//        static void Ab481OnServerStart();
//        static void Ab481OnServerStop();
//        static std::wstring Ab481StatusExtra();
//        static std::string Ab481StateJsonExtra(bool isHost);
//        static bool Ab481DragEval(struct Ab477DragInputs in, POINT down,
//                                  unsigned long long downTick);
//        static bool Ab481OnDeviceApproved(const std::string& id);
//        static bool Ab481OnDeviceKicked(const std::string& id);
//        static bool Ab481OnDeviceLeave(const std::string& id);
//        static std::string Ab481ExtTokenIssue(const std::string& label,
//            bool approved, const std::string& ip, std::string& idOut);
//    (Ab477DragInputs is defined in feat_v477_airbridge.h, after 4.76, so
//    the drag-eval declaration needs the struct tag as written above; the
//    definition in this file must match — it takes the struct by value.)
// c) Verify site, feat_v476_airbridge.h AbConnThread (~line 1100):
//        if (Ab478ExtAuth(head, ip, extDev))
//      becomes
//        if (Ab481ExtAuth(head, ip, extDev))   // 4.81 persistent + legacy
// d) Issue site, feat_v478_airbridge.h /api/ext-pair (~lines 2342-2357):
//    replace the id/device/token creation (keep PIN + admit checks; note
//    the lock must be dropped before issuing — lock order is
//    g_ab481Cs -> g_abCs everywhere in this file):
//        bool approved = !g_abSet.whitelist || isHost;
//        AbAdmit admit = AbRoomAdmit(g_abSet.capacity, AbOnlineCountLocked(),
//                                    g_abSet.whitelist, approved, false, false);
//        std::string room = StToUtf8(g_abSet.room);
//        LeaveCriticalSection(&g_abCs);
//        if (admit == AB_ADMIT_FULL) {
//            AbJson(s, 403, "{\"error\":\"Room is full\"}"); return true;
//        }
//        std::string id;
//        std::string token = Ab481ExtTokenIssue(name, approved, ip, id);
//        if (token.empty()) {
//            AbJson(s, 500, "{\"error\":\"pairing failed\"}"); return true;
//        }
//        Ab477PresenceChanged();
//        ... existing response JSON unchanged ...
// e) Load-on-start / flush-on-stop, feat_v477_airbridge.h
//    Ab477OnServerStart/Stop (~lines 1275-1285): add Ab481OnServerStart();
//    (reloads tokens from the registry, materializes paired devices,
//    starts the service watcher in service mode) and Ab481OnServerStop();
//    (flushes last-used). Lazy load in auth/issue/command covers any path
//    that reaches the room without the hook, but wire it anyway.
// f) Command dispatch, feat_v476_airbridge.h AirBridgeCommand, BEFORE
//    `if (Ab477Command(low, arg)) return;` (~line 1882) — must precede it
//    because Ab478Command claims the whole "service" prefix and would
//    reject "service refresh" as a usage error:
//        if (Ab481Command(low, arg)) return;   // exttokens, service refresh
//    and extend the usage tip with:
//        L"exttokens list|revoke <name|id|all>|expiry <days|never> · "
//        L"service refresh · "
// g) Routes, feat_v476_airbridge.h AbConnThread before the
//    Ab478HandleRoute call (~line 1107), same close pattern:
//        if (Ab481HandleRoute(s, method, path, target, head, ip, isHost,
//                             authed, devId, readBody)) {
//            if (tls) Ab477TlsClose(tls); closesocket(s);
//            CoUninitialize(); return 0;
//        }
//    (POST /api/ext-revoke + GET /api/ext-tokens, host-only.)
// h) Hub state, feat_v477_airbridge.h Ab477StateJsonExtra (~line 550):
//    append `+ Ab481StateJsonExtra(isHost)` after Ab478StateJsonExtra()
//    (host-only "extTokens" array: id/label/created/expires/lastUsed/
//    approved — never hashes). Optional web-UI snippet for the people
//    card (feat_v476_airbridge.h AbWebUiHtml): render state.extTokens
//    rows with a Revoke button POSTing {id} to /api/ext-revoke. Even
//    without it, paired extensions appear in the people list and the
//    existing Kick button revokes them once (i) is wired.
// i) Approve/kick/leave persistence (call OUTSIDE g_abCs):
//    - feat_v476 /api/device (~line 1477): after the lock, on hit:
//        if (action == "approve") Ab481OnDeviceApproved(id);
//        if (action == "kick")    Ab481OnDeviceKicked(id);  // = revoke
//    - feat_v476 approve/kick command (~line 1877): same per kicked/
//      approved id (collect approved ids like kickedIds).
//    - feat_v476 /api/leave (~line 1490): Ab481OnDeviceLeave(devId);
//      before erasing the device — the extension's Unpair button calls
//      /api/leave, and without this the pairing would resurrect from the
//      persisted store at the next room start.
// j) Drag eval, feat_v477_airbridge.h Ab477DragThread (~line 875):
//        if (Ab477DragDecision(in))
//      becomes
//        if (Ab481DragEval(in, down, g_ab477DownTick))
// k) Status, feat_v476 status lambda (~line 1812): s += Ab481StatusExtra();
// l) Self-test: call V481AirSelfTest() from the self-test runner (it
//    forward-declares STCheck/STAdd; touches no registry, no network).
// m) Optional: Ab478ServiceInstall after Ab478ServiceSnapshotWrite, stamp
//    the snapshot so status shows its age even for install-refreshes:
//        Ab478SvcRegSetStr(L"AbSnapshotStamp",
//                          std::to_wstring((long long)time(nullptr)));
//    (The watcher detects changes by content hash, so this is cosmetic.)
// ============================================================================
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

// ---- pure: extension token store ---------------------------------------------
// Record line (REG_MULTI_SZ entry, tab-separated, like AbPushSubs):
//   v1 \t id \t sha256hex \t label \t created \t expires \t lastUsed
//      \t approved(0/1) \t revokedAt(0 = active)
// expires 0 = never. The plaintext token/secret appears in NO field.
struct Ab481ExtRec {
    std::string id;          // 16 lowercase hex; also the device id
    std::string hashHex;     // 64 lowercase hex: SHA-256 of the full token
    std::string label;       // device name at pairing (sanitized)
    long long created = 0, expires = 0, lastUsed = 0, revokedAt = 0;
    bool approved = false;
};
static const size_t AB481_EXT_MAX = 64;              // records incl. tombstones
static const long long AB481_TOMBSTONE_KEEP = 90LL * 24 * 3600;
static const long long AB481_EXPIRED_KEEP = 30LL * 24 * 3600;

static bool Ab481IsHex(const std::string& s, size_t n) {
    if (s.size() != n) return false;
    for (char c : s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}
// Labels land in a tab-separated registry line and in JSON/tips: strip
// separators/control chars, collapse nothing else, cap length.
static std::string Ab481SanitizeLabel(const std::string& in) {
    std::string out;
    for (unsigned char c : in) {
        if (c == '\t' || c == '\r' || c == '\n' || c < 32 || c == 127) {
            if (!out.empty() && out.back() != ' ') out += ' ';
            continue;
        }
        out += (char)c;
        if (out.size() >= 64) break;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    size_t b = out.find_first_not_of(' ');
    if (b == std::string::npos) return "Chrome extension";
    return out.substr(b);
}
static std::string Ab481TokenMake(const std::string& id, const std::string& secretHex) {
    if (!Ab481IsHex(id, 16) || !Ab481IsHex(secretHex, 64)) return "";
    return "ab1." + id + "." + secretHex;
}
static bool Ab481TokenParse(const std::string& token, std::string& idOut) {
    // ab1.<16 hex>.<64 hex> exactly; anything else is not a 4.81 token.
    if (token.size() != 4 + 16 + 1 + 64) return false;
    if (token.compare(0, 4, "ab1.") != 0 || token[20] != '.') return false;
    std::string id = token.substr(4, 16), secret = token.substr(21, 64);
    if (!Ab481IsHex(id, 16) || !Ab481IsHex(secret, 64)) return false;
    idOut = id;
    return true;
}
static std::string Ab481TokenHash(const std::string& token) {
    std::string msg = "StarDesktopAirBridgeExtToken.v1";
    msg.push_back('\0');
    msg += token;
    return Ab478HexEncode(Ab478Sha256(msg));
}
static std::string Ab481RecSerialize(const Ab481ExtRec& r) {
    return "v1\t" + r.id + "\t" + r.hashHex + "\t" + Ab481SanitizeLabel(r.label) +
           "\t" + std::to_string(r.created) + "\t" + std::to_string(r.expires) +
           "\t" + std::to_string(r.lastUsed) + "\t" + (r.approved ? "1" : "0") +
           "\t" + std::to_string(r.revokedAt);
}
static bool Ab481RecParse(const std::string& line, Ab481ExtRec& out) {
    std::vector<std::string> f;
    size_t pos = 0;
    while (pos <= line.size()) {
        size_t tab = line.find('\t', pos);
        f.push_back(line.substr(pos, tab == std::string::npos ? std::string::npos : tab - pos));
        if (tab == std::string::npos) break;
        pos = tab + 1;
    }
    if (f.size() != 9 || f[0] != "v1") return false;
    if (!Ab481IsHex(f[1], 16) || !Ab481IsHex(f[2], 64)) return false;
    auto num = [](const std::string& s, long long& v) {
        if (s.empty() || s.size() > 19) return false;
        for (char c : s) if (c < '0' || c > '9') return false;
        v = atoll(s.c_str());
        return true;
    };
    Ab481ExtRec r;
    r.id = f[1]; r.hashHex = f[2]; r.label = Ab481SanitizeLabel(f[3]);
    if (!num(f[4], r.created) || !num(f[5], r.expires) ||
        !num(f[6], r.lastUsed) || !num(f[8], r.revokedAt)) return false;
    if (f[7] != "0" && f[7] != "1") return false;
    r.approved = f[7] == "1";
    out = r;
    return true;
}
static std::vector<std::string> Ab481StoreSerialize(const std::vector<Ab481ExtRec>& store) {
    std::vector<std::string> lines;
    for (auto& r : store) lines.push_back(Ab481RecSerialize(r));
    return lines;
}
// Parse registry lines; malformed lines are skipped (never fatal), duplicate
// ids collapse via the merge rule so a hand-edited store cannot fork a token.
static std::vector<Ab481ExtRec> Ab481StoreParse(const std::vector<std::string>& lines);
static std::vector<Ab481ExtRec> Ab481StoreMerge(const std::vector<Ab481ExtRec>& a,
                                                const std::vector<Ab481ExtRec>& b,
                                                long long now);
static std::vector<Ab481ExtRec> Ab481StoreParse(const std::vector<std::string>& lines) {
    std::vector<Ab481ExtRec> out;
    for (auto& line : lines) {
        Ab481ExtRec r;
        if (!Ab481RecParse(line, r)) continue;
        bool dup = false;
        for (auto& e : out) if (e.id == r.id) { dup = true; break; }
        if (dup) out = Ab481StoreMerge(out, std::vector<Ab481ExtRec>{ r }, 0);
        else out.push_back(r);
        if (out.size() >= 256) break;   // sanity cap on a corrupt store
    }
    return out;
}
// Drop tombstones/expired records past their keep window. Active unexpired
// records are never pruned here (capacity eviction is separate, at issue).
static int Ab481StorePrune(std::vector<Ab481ExtRec>& store, long long now) {
    size_t before = store.size();
    store.erase(std::remove_if(store.begin(), store.end(), [&](const Ab481ExtRec& r) {
        if (r.revokedAt > 0) return now - r.revokedAt > AB481_TOMBSTONE_KEEP;
        if (r.expires > 0 && now > r.expires) return now - r.expires > AB481_EXPIRED_KEEP;
        return false;
    }), store.end());
    return (int)(before - store.size());
}
// Merge two stores (HKCU + HKLM, or duplicate lines). Same id: a tombstone
// always wins over an active record (revocation must propagate even if the
// other side used the token meanwhile); otherwise the later lastUsed wins,
// approval is OR (there is no un-approve, only kick = revoke), created is
// the earlier, expiry the later (0 = never = infinity). If the hashes
// differ for one id (collision or hand-edit), the later-created record
// wins wholesale and the other secret dies.
static std::vector<Ab481ExtRec> Ab481StoreMerge(const std::vector<Ab481ExtRec>& a,
                                                const std::vector<Ab481ExtRec>& b,
                                                long long now) {
    std::vector<Ab481ExtRec> out = a;
    for (const Ab481ExtRec& r : b) {
        Ab481ExtRec* e = nullptr;
        for (auto& x : out) if (x.id == r.id) { e = &x; break; }
        if (!e) { out.push_back(r); continue; }
        if (e->hashHex != r.hashHex) {
            if (r.created > e->created) *e = r;
            continue;
        }
        long long revokedAt = e->revokedAt > r.revokedAt ? e->revokedAt : r.revokedAt;
        bool approved = e->approved || r.approved;
        long long created = e->created < r.created ? e->created : r.created;
        long long expires = (e->expires == 0 || r.expires == 0)
            ? 0 : (e->expires > r.expires ? e->expires : r.expires);
        const Ab481ExtRec& newer = r.lastUsed > e->lastUsed ? r : *e;
        std::string label = newer.label;
        long long lastUsed = e->lastUsed > r.lastUsed ? e->lastUsed : r.lastUsed;
        e->revokedAt = revokedAt; e->approved = approved; e->created = created;
        e->expires = expires; e->label = label; e->lastUsed = lastUsed;
    }
    if (now > 0) Ab481StorePrune(out, now);
    return out;
}
// Issue into the store. Randomness is injected (id + secret hex) so the
// pure logic is deterministic under test; the Windows wrapper supplies
// RtlGenRandom output via AbRandomHex. expiryDays 0 = never expires.
// Returns the plaintext token (shown once, never stored) or "" on id
// collision / bad input. Capacity: prune first, then evict revoked, then
// expired, then least-recently-used active — pairing a new device must
// not fail mysteriously because of stale pairings.
static std::string Ab481StoreIssue(std::vector<Ab481ExtRec>& store,
                                   const std::string& id, const std::string& secretHex,
                                   const std::string& label, bool approved,
                                   long long now, long long expiryDays) {
    std::string token = Ab481TokenMake(id, secretHex);
    if (token.empty() || now <= 0) return "";
    for (auto& r : store) if (r.id == id) return "";   // caller regenerates
    Ab481StorePrune(store, now);
    while (store.size() >= AB481_EXT_MAX) {
        int victim = -1; long long victimKey = 0;
        for (int pass = 0; pass < 3 && victim < 0; ++pass) {
            for (size_t i = 0; i < store.size(); ++i) {
                const Ab481ExtRec& r = store[i];
                bool cand = pass == 0 ? r.revokedAt > 0
                          : pass == 1 ? (r.expires > 0 && now > r.expires)
                                      : true;
                long long key = r.lastUsed > 0 ? r.lastUsed : r.created;
                if (cand && (victim < 0 || key < victimKey)) {
                    victim = (int)i; victimKey = key;
                }
            }
        }
        if (victim < 0) break;
        store.erase(store.begin() + victim);
    }
    Ab481ExtRec r;
    r.id = id; r.hashHex = Ab481TokenHash(token);
    r.label = Ab481SanitizeLabel(label);
    r.created = now; r.lastUsed = 0; r.revokedAt = 0; r.approved = approved;
    r.expires = expiryDays > 0 ? now + expiryDays * 24 * 3600 : 0;
    store.push_back(r);
    return token;
}
enum Ab481Verify { AB481_V_OK = 0, AB481_V_MALFORMED = 1, AB481_V_UNKNOWN = 2,
                   AB481_V_BADSECRET = 3, AB481_V_REVOKED = 4,
                   AB481_V_EXPIRED = 5, AB481_V_PENDING = 6 };
// Verify a presented token. The hash compare runs (against a dummy for
// unknown ids) before any state is reported, so a wrong secret learns
// nothing about revocation/expiry/approval. idxOut = record index or -1.
static int Ab481StoreVerify(const std::vector<Ab481ExtRec>& store,
                            const std::string& token, long long now, int& idxOut) {
    idxOut = -1;
    std::string id;
    if (!Ab481TokenParse(token, id)) return AB481_V_MALFORMED;
    int idx = -1;
    for (size_t i = 0; i < store.size(); ++i)
        if (store[i].id == id) { idx = (int)i; break; }
    static const std::string kDummy(64, '0');
    bool hashOk = Ab478ConstTimeEq(Ab481TokenHash(token),
                                   idx >= 0 ? store[idx].hashHex : kDummy);
    if (idx < 0) return AB481_V_UNKNOWN;
    if (!hashOk) return AB481_V_BADSECRET;
    idxOut = idx;
    const Ab481ExtRec& r = store[idx];
    if (r.revokedAt > 0) return AB481_V_REVOKED;
    if (r.expires > 0 && now > r.expires) return AB481_V_EXPIRED;
    if (!r.approved) return AB481_V_PENDING;
    return AB481_V_OK;
}
// Resolve a revoke target: exact id, unique id prefix (>=6 hex), or exact
// label (case-insensitive; may match several). Returns match indices;
// ambiguous prefix (>1) returns empty with ambiguous=true.
static std::vector<int> Ab481StoreResolve(const std::vector<Ab481ExtRec>& store,
                                          const std::string& target, bool& ambiguous) {
    ambiguous = false;
    std::vector<int> out;
    std::string t = Ab478LowerAscii(target);
    for (size_t i = 0; i < store.size(); ++i)
        if (store[i].id == t) { out.push_back((int)i); return out; }
    if (t.size() >= 6 && Ab481IsHex(t, t.size())) {
        for (size_t i = 0; i < store.size(); ++i)
            if (store[i].id.compare(0, t.size(), t) == 0) out.push_back((int)i);
        if (out.size() > 1) { ambiguous = true; return {}; }
        if (out.size() == 1) return out;
    }
    for (size_t i = 0; i < store.size(); ++i)
        if (Ab478LowerAscii(store[i].label) == t) out.push_back((int)i);
    return out;
}
// Mark records revoked (tombstone). Returns how many newly revoked.
static int Ab481StoreRevoke(std::vector<Ab481ExtRec>& store,
                            const std::vector<int>& idxs, long long now) {
    int n = 0;
    for (int i : idxs) {
        if (i < 0 || i >= (int)store.size()) continue;
        if (store[i].revokedAt == 0) { store[i].revokedAt = now; ++n; }
    }
    return n;
}
// Canonical hash of serialized lines (order-insensitive) for change
// detection by the service watcher.
static std::string Ab481LinesHash(std::vector<std::string> lines) {
    std::sort(lines.begin(), lines.end());
    std::string joined;
    for (auto& l : lines) { joined += l; joined += '\n'; }
    return Ab478HexEncode(Ab478Sha256(joined));
}

// ---- pure: service settings snapshot diff ------------------------------------
// Mirrors exactly what Ab478ServiceSnapshotWrite copies HKCU -> HKLM
// (room/PIN/capacity/toggles/https/mdns/hub/vault). Strings are UTF-8.
// The PIN participates in the hash but its value is never reported: diff
// output names fields only.
struct Ab481SvcSnap {
    std::string room, pin, vault;
    int capacity = 0;
    bool uploads = true, clipSync = false, chat = true, whitelist = false;
    bool https = false, mdns = false, confetti = true;
    uint32_t accent = 0xFFFFFFFF;
    int theme = 0;
    long long extTokenDays = 30;   // 4.81: pairing expiry for new tokens
};
static std::string Ab481SnapCanonical(const Ab481SvcSnap& s) {
    std::string o;
    auto add = [&](const char* k, const std::string& v) {
        o += k; o += '='; o += std::to_string(v.size()); o += ':'; o += v; o += '\n';
    };
    add("room", s.room); add("pin", s.pin); add("vault", s.vault);
    add("capacity", std::to_string(s.capacity));
    add("uploads", s.uploads ? "1" : "0"); add("clip", s.clipSync ? "1" : "0");
    add("chat", s.chat ? "1" : "0"); add("whitelist", s.whitelist ? "1" : "0");
    add("https", s.https ? "1" : "0"); add("mdns", s.mdns ? "1" : "0");
    add("confetti", s.confetti ? "1" : "0");
    add("accent", std::to_string(s.accent)); add("theme", std::to_string(s.theme));
    add("extTokenDays", std::to_string(s.extTokenDays));
    return o;
}
static std::string Ab481SnapHash(const Ab481SvcSnap& s) {
    return Ab478HexEncode(Ab478Sha256(Ab481SnapCanonical(s)));
}
// Human field names that differ, for refresh/watcher reporting.
static std::vector<std::string> Ab481SnapDiff(const Ab481SvcSnap& a,
                                              const Ab481SvcSnap& b) {
    std::vector<std::string> d;
    if (a.room != b.room) d.push_back("room name");
    if (a.pin != b.pin) d.push_back("PIN");
    if (a.capacity != b.capacity) d.push_back("capacity");
    if (a.uploads != b.uploads) d.push_back("uploads");
    if (a.clipSync != b.clipSync) d.push_back("clipboard sync");
    if (a.chat != b.chat) d.push_back("chat");
    if (a.whitelist != b.whitelist) d.push_back("whitelist");
    if (a.https != b.https) d.push_back("HTTPS");
    if (a.mdns != b.mdns) d.push_back("mDNS");
    if (a.accent != b.accent || a.theme != b.theme || a.confetti != b.confetti)
        d.push_back("hub theme");
    if (a.vault != b.vault) d.push_back("vault folder");
    if (a.extTokenDays != b.extTokenDays) d.push_back("pairing expiry");
    return d;
}
// Push subscription lines are "devId \t endpoint \t p256dh \t auth"
// (4.78 format). Merge = union by endpoint; on conflict the second list
// (HKLM, where the running service may have refreshed keys) wins. Cap 64
// like the 4.78 store, oldest dropped first.
static std::vector<std::string> Ab481MergePushLines(const std::vector<std::string>& a,
                                                    const std::vector<std::string>& b) {
    auto endpointOf = [](const std::string& line) {
        size_t t1 = line.find('\t');
        if (t1 == std::string::npos) return std::string();
        size_t t2 = line.find('\t', t1 + 1);
        return line.substr(t1 + 1, t2 == std::string::npos ? std::string::npos
                                                            : t2 - t1 - 1);
    };
    std::vector<std::string> out;
    auto addAll = [&](const std::vector<std::string>& src) {
        for (auto& line : src) {
            std::string ep = endpointOf(line);
            if (ep.empty()) continue;
            out.erase(std::remove_if(out.begin(), out.end(),
                [&](const std::string& e) { return endpointOf(e) == ep; }),
                out.end());
            out.push_back(line);
        }
    };
    addAll(a); addAll(b);
    while (out.size() > 64) out.erase(out.begin());
    return out;
}

// ---- pure: drag evidence tracker ---------------------------------------------
// Sample mirrors the Ab477DragInputs fields the decision reads; cursor
// kinds mirror Ab477CursorKind values. Feed() returns the sample with
// latched evidence applied, ready for Ab477DragDecision (Windows section)
// — the decision table itself is not duplicated here.
enum Ab481CursorKind { AB481_CUR_ARROW = 0, AB481_CUR_IBEAM = 1,
                       AB481_CUR_NODROP = 2, AB481_CUR_SIZE = 3,
                       AB481_CUR_OTHER = 4, AB481_CUR_HAND = 5 };
struct Ab481DragSample {
    bool buttonDown = false;
    int movedPx = 0;
    long long heldMs = 0;
    bool dragImage = false, layeredDragImage = false;
    bool sourceAllowlisted = false, sourceFileSurface = false;
    bool sourceUserAllowed = false, sourceDenied = false, onCaption = false;
    int cursorKind = AB481_CUR_ARROW;
    bool cursorTransitionIn = false;  // 4.78 gather's any-change flag
    bool flyoutVisible = false, alreadyShownThisDrag = false;
    bool cursorTransition = false;    // output: tracker OLE-feedback verdict
};
struct Ab481DragTracker {
    bool veto = false;                // caption/deny source: rest of drag
    bool latchImage = false, latchLayered = false, latchOle = false;
    int firstKind = -1, otherStreak = 0;
    long long prevHeldMs = -1;
    void Reset() { *this = Ab481DragTracker(); }
    Ab481DragSample Feed(Ab481DragSample in) {
        if (!in.buttonDown) { Reset(); return in; }
        if (prevHeldMs >= 0 && in.heldMs < prevHeldMs) Reset();  // new drag
        prevHeldMs = in.heldMs;
        if (firstKind < 0) firstKind = in.cursorKind;
        if (in.sourceDenied || in.onCaption) veto = true;
        latchImage = latchImage || in.dragImage;
        latchLayered = latchLayered || in.layeredDragImage;
        otherStreak = in.cursorKind == AB481_CUR_OTHER ? otherStreak + 1 : 0;
        // OLE feedback shapes only: no-drop, or app-defined copy/move.
        // Arrow/hand/ibeam/size transitions are link/text/resize drags,
        // not file-drag feedback (4.78 counted them via cursorTransition).
        bool oleNow = in.cursorKind == AB481_CUR_NODROP ||
            otherStreak >= 2 ||   // app cursor from first eval, sustained
            (in.cursorKind == AB481_CUR_OTHER && firstKind != AB481_CUR_OTHER);
        latchOle = latchOle || oleNow;
        in.dragImage = latchImage;
        in.layeredDragImage = latchLayered;
        in.cursorTransition = latchOle;
        if (veto) in.sourceDenied = true;
        return in;
    }
};

// ---- pure self-test (host-compilable; called from V481AirSelfTest) -----------
static void Ab481PureSelfTest(int& checks, int& fails) {
    auto ok = [&](bool cond) { ++checks; if (!cond) ++fails; };
    const long long T0 = 1900000000LL;
    const std::string id1 = "0123456789abcdef", id2 = "fedcba9876543210";
    const std::string sec1(64, 'a'), sec2(64, 'b');
    // Issue: token format, hash-only storage, plaintext nowhere in the line.
    std::vector<Ab481ExtRec> store;
    std::string tok1 = Ab481StoreIssue(store, id1, sec1, "Chrome\tlaptop\n", true, T0, 30);
    ok(tok1 == "ab1." + id1 + "." + sec1);
    ok(store.size() == 1 && store[0].hashHex == Ab481TokenHash(tok1));
    ok(store[0].hashHex.size() == 64 && store[0].label == "Chrome laptop");
    ok(store[0].expires == T0 + 30LL * 24 * 3600 && store[0].created == T0);
    std::string line = Ab481RecSerialize(store[0]);
    ok(line.find(sec1) == std::string::npos && line.find(tok1) == std::string::npos);
    ok(Ab481StoreIssue(store, id1, sec2, "dup", true, T0, 30).empty());  // id collision
    // Serialize/parse round-trip = simulated restart: token still verifies
    // with no secret anywhere (the whole point vs the per-boot HMAC).
    std::vector<Ab481ExtRec> reloaded = Ab481StoreParse(Ab481StoreSerialize(store));
    int idx = -1;
    ok(reloaded.size() == 1 && reloaded[0].label == "Chrome laptop");
    ok(Ab481StoreVerify(reloaded, tok1, T0 + 3600, idx) == AB481_V_OK && idx == 0);
    // Wrong secret / unknown id / malformed / legacy HMAC shape.
    std::string bad = tok1; bad[bad.size() - 1] = 'c';
    ok(Ab481StoreVerify(reloaded, bad, T0, idx) == AB481_V_BADSECRET && idx == -1);
    ok(Ab481StoreVerify(reloaded, Ab481TokenMake(id2, sec2), T0, idx) == AB481_V_UNKNOWN);
    ok(Ab481StoreVerify(reloaded, "ab1.short", T0, idx) == AB481_V_MALFORMED);
    ok(Ab481StoreVerify(reloaded, id1 + ".2000000000." + std::string(64, 'd'),
                        T0, idx) == AB481_V_MALFORMED);   // legacy session shape
    ok(Ab481StoreVerify(reloaded, "", T0, idx) == AB481_V_MALFORMED);
    // Expiry: 30-day token dies after expiry; never-expiry token does not.
    ok(Ab481StoreVerify(reloaded, tok1, T0 + 31LL * 24 * 3600, idx) == AB481_V_EXPIRED);
    std::string tokNever = Ab481StoreIssue(store, id2, sec2, "Edge", true, T0, 0);
    ok(Ab481StoreVerify(store, tokNever, T0 + 3650LL * 24 * 3600, idx) == AB481_V_OK);
    // Pending (whitelist) token: valid secret, not yet approved.
    std::vector<Ab481ExtRec> pend;
    std::string tokP = Ab481StoreIssue(pend, id1, sec1, "Pending", false, T0, 30);
    ok(Ab481StoreVerify(pend, tokP, T0, idx) == AB481_V_PENDING && idx == 0);
    pend[0].approved = true;
    ok(Ab481StoreVerify(pend, tokP, T0, idx) == AB481_V_OK);
    // Revoke by unique prefix, by label, ambiguous prefix, revoke-all path.
    bool amb = false;
    ok(Ab481StoreResolve(store, "012345", amb).size() == 1 && !amb);
    ok(Ab481StoreResolve(store, "edge", amb).size() == 1);        // label, any case
    ok(Ab481StoreResolve(store, "nope", amb).empty());
    std::vector<Ab481ExtRec> ambStore;
    Ab481StoreIssue(ambStore, "aaaaaa0000000001", sec1, "A", true, T0, 30);
    Ab481StoreIssue(ambStore, "aaaaaa0000000002", sec2, "B", true, T0, 30);
    ok(Ab481StoreResolve(ambStore, "aaaaaa", amb).empty() && amb);
    ok(Ab481StoreRevoke(store, Ab481StoreResolve(store, id1, amb), T0 + 10) == 1);
    ok(Ab481StoreVerify(store, tok1, T0 + 20, idx) == AB481_V_REVOKED);
    ok(Ab481StoreRevoke(store, Ab481StoreResolve(store, id1, amb), T0 + 30) == 0);
    // Merge: tombstone in HKCU beats active+used-later copy in HKLM;
    // approval ORs; lastUsed/label from the newer side; expiry 0 = infinity.
    std::vector<Ab481ExtRec> hklm = Ab481StoreParse(Ab481StoreSerialize(store));
    hklm[0].revokedAt = 0; hklm[0].lastUsed = T0 + 9999; hklm[0].label = "Renamed";
    std::vector<Ab481ExtRec> merged = Ab481StoreMerge(store, hklm, T0 + 10000);
    ok(merged.size() == 2 && merged[0].revokedAt == T0 + 10);
    ok(merged[0].lastUsed == T0 + 9999 && merged[0].label == "Renamed");
    ok(Ab481StoreVerify(merged, tokNever, T0 + 10000, idx) == AB481_V_OK);
    std::vector<Ab481ExtRec> pendA, pendB;
    Ab481StoreIssue(pendA, id1, sec1, "P", false, T0, 30);
    Ab481StoreIssue(pendB, id1, sec1, "P", true, T0, 0);
    std::vector<Ab481ExtRec> pendM = Ab481StoreMerge(pendA, pendB, T0);
    ok(pendM.size() == 1 && pendM[0].approved && pendM[0].expires == 0);
    // Prune: old tombstone + long-expired go, active stays.
    std::vector<Ab481ExtRec> pr = merged;
    ok(Ab481StorePrune(pr, T0 + 91LL * 24 * 3600) == 1 && pr.size() == 1);
    // Capacity eviction: fill to max, next issue evicts LRU active.
    std::vector<Ab481ExtRec> full;
    for (size_t i = 0; i < AB481_EXT_MAX; ++i) {
        char idb[17]; snprintf(idb, sizeof(idb), "%016llx", (unsigned long long)i + 1);
        full.push_back(Ab481ExtRec());
        full.back().id = idb; full.back().hashHex = std::string(64, 'e');
        full.back().label = "d"; full.back().created = T0;
        full.back().lastUsed = T0 + (long long)i; full.back().approved = true;
    }
    ok(!Ab481StoreIssue(full, id1, sec1, "new", true, T0 + 1000, 30).empty());
    ok(full.size() == AB481_EXT_MAX);
    bool lruGone = true;
    for (auto& r : full) if (r.id == "0000000000000001") lruGone = false;
    ok(lruGone);
    // Corrupt lines skipped; duplicate id lines collapse.
    std::vector<std::string> messy = { "garbage", line, line, "v1\tzz\tzz" };
    ok(Ab481StoreParse(messy).size() == 1);
    ok(Ab481LinesHash({ "b", "a" }) == Ab481LinesHash({ "a", "b" }));
    ok(Ab481LinesHash({ "a" }) != Ab481LinesHash({ "a", "b" }));
    // Snapshot canonical/hash/diff (PIN value never in diff output).
    Ab481SvcSnap s1, s2;
    s1.room = "Room"; s1.pin = "1234"; s1.vault = "C:\\Vault";
    s2 = s1;
    ok(Ab481SnapHash(s1) == Ab481SnapHash(s2) && Ab481SnapDiff(s1, s2).empty());
    s2.pin = "9999"; s2.uploads = false; s2.https = true; s2.room = "Den";
    std::vector<std::string> diff = Ab481SnapDiff(s1, s2);
    ok(diff.size() == 4 && Ab481SnapHash(s1) != Ab481SnapHash(s2));
    bool pinLeaked = false;
    for (auto& d : diff) if (d.find("9999") != std::string::npos) pinLeaked = true;
    ok(!pinLeaked);
    Ab481SvcSnap s3 = s1; s3.vault = "D:\\Other";
    ok(Ab481SnapDiff(s1, s3).size() == 1);
    Ab481SvcSnap s4 = s1; s4.extTokenDays = 0;
    ok(Ab481SnapDiff(s1, s4).size() == 1 &&
       Ab481SnapHash(s1) != Ab481SnapHash(s4));
    // Push-line merge: union by endpoint, second list wins conflicts.
    std::vector<std::string> pa = { "d1\thttps://push/a\tk1\ta1",
                                    "d2\thttps://push/b\tk2\ta2" };
    std::vector<std::string> pb = { "d1\thttps://push/a\tk9\ta9",
                                    "d3\thttps://push/c\tk3\ta3", "junk" };
    std::vector<std::string> pm = Ab481MergePushLines(pa, pb);
    ok(pm.size() == 3);
    bool k9 = false;
    for (auto& l : pm) if (l.find("k9") != std::string::npos) k9 = true;
    ok(k9);
    // Drag tracker sequences (adjusted-sample level; decision-level
    // sequences run in V481AirSelfTest against Ab477DragDecision).
    auto sample = [](int kind, long long held) {
        Ab481DragSample s; s.buttonDown = true; s.movedPx = 80;
        s.heldMs = held; s.cursorKind = kind; return s;
    };
    {   // drag image latches after it disappears
        Ab481DragTracker tr;
        Ab481DragSample a = sample(AB481_CUR_ARROW, 250); a.dragImage = true;
        ok(tr.Feed(a).dragImage);
        ok(tr.Feed(sample(AB481_CUR_ARROW, 400)).dragImage);
    }
    {   // arrow -> hand is NOT OLE feedback (link drag)
        Ab481DragTracker tr;
        Ab481DragSample a = sample(AB481_CUR_ARROW, 250);
        a.cursorTransitionIn = true;
        tr.Feed(a);
        Ab481DragSample b = sample(AB481_CUR_HAND, 400);
        b.cursorTransitionIn = true;
        ok(!tr.Feed(b).cursorTransition);
    }
    {   // ibeam -> arrow is NOT OLE feedback (text drag)
        Ab481DragTracker tr;
        tr.Feed(sample(AB481_CUR_IBEAM, 250));
        ok(!tr.Feed(sample(AB481_CUR_ARROW, 400)).cursorTransition);
    }
    {   // arrow -> app-defined (copy/move) IS feedback, and latches
        Ab481DragTracker tr;
        tr.Feed(sample(AB481_CUR_ARROW, 250));
        ok(tr.Feed(sample(AB481_CUR_OTHER, 400)).cursorTransition);
        ok(tr.Feed(sample(AB481_CUR_ARROW, 550)).cursorTransition);
    }
    {   // app-defined from the first eval needs 2 consecutive evals
        Ab481DragTracker tr;
        ok(!tr.Feed(sample(AB481_CUR_OTHER, 250)).cursorTransition);
        ok(tr.Feed(sample(AB481_CUR_OTHER, 400)).cursorTransition);
    }
    {   // no-drop latches; caption veto sticks for the rest of the drag
        Ab481DragTracker tr;
        ok(tr.Feed(sample(AB481_CUR_NODROP, 250)).cursorTransition);
        Ab481DragTracker tr2;
        Ab481DragSample a = sample(AB481_CUR_ARROW, 250); a.onCaption = true;
        tr2.Feed(a);
        Ab481DragSample b = sample(AB481_CUR_ARROW, 400); b.dragImage = true;
        Ab481DragSample out = tr2.Feed(b);
        ok(out.sourceDenied && out.dragImage);   // decision must still say no
    }
    {   // new drag (heldMs goes backwards / button up) drops all latches
        Ab481DragTracker tr;
        Ab481DragSample a = sample(AB481_CUR_NODROP, 800); a.dragImage = true;
        tr.Feed(a);
        Ab481DragSample b = sample(AB481_CUR_ARROW, 250);
        Ab481DragSample out = tr.Feed(b);
        ok(!out.dragImage && !out.cursorTransition);
        Ab481DragTracker tr2;
        tr2.Feed(a);
        Ab481DragSample up; up.buttonDown = false;
        tr2.Feed(up);
        ok(!tr2.Feed(sample(AB481_CUR_ARROW, 300)).dragImage);
    }
}

#ifndef AB481_PURE_ONLY
// ============================================================================
// Windows section: registry-backed token store, auth/issue/revoke wiring,
// service refresh + watcher, commands/routes, drag-eval adapter, self-test.
// Included after 4.76 + 4.77 + 4.78, so Ab*/Ab477*/Ab478* state is visible.
// Lock order: g_ab481Cs -> g_abCs (never the reverse). Hooks that the
// parent calls from approve/kick/leave sites must be called outside g_abCs.
// ============================================================================
static void STCheck(bool ok, const std::wstring& what, const std::wstring& detail);
static void STAdd(const std::wstring& s);

static CRITICAL_SECTION g_ab481Cs; static bool g_ab481CsInit = false;
static std::vector<Ab481ExtRec> g_ab481Store;
static bool g_ab481Loaded = false;
static bool g_ab481Dirty = false;             // lastUsed newer than registry
static std::string g_ab481StoreHash;          // hash of lines as last read/written
static ULONGLONG g_ab481LastSaveTick = 0;
static long long g_ab481ExpiryDays = 30;      // AbExtTokenDays, 0 = never
static void Ab481EnsureCs() {
    if (!g_ab481CsInit) { InitializeCriticalSection(&g_ab481Cs); g_ab481CsInit = true; }
}
static std::vector<std::string> Ab481ReadStoreLines() {
    std::vector<std::wstring> linesW = Ab478ServiceMode()
        ? Ab478SvcRegGetMulti(L"AbExtTokens") : RegGetMulti(L"AbExtTokens");
    std::vector<std::string> lines;
    for (auto& w : linesW) lines.push_back(StToUtf8(w));
    return lines;
}
// Caller holds g_ab481Cs.
static bool Ab481SaveLocked() {
    std::vector<std::string> lines = Ab481StoreSerialize(g_ab481Store);
    std::vector<std::wstring> linesW;
    for (auto& l : lines) linesW.push_back(StFromUtf8(l));
    bool ok = true;
    if (Ab478ServiceMode()) ok = Ab478SvcRegSetMulti(L"AbExtTokens", linesW);
    else RegSetMulti(L"AbExtTokens", linesW);
    if (ok) {
        g_ab481StoreHash = Ab481LinesHash(lines);
        g_ab481Dirty = false;
        g_ab481LastSaveTick = GetTickCount64();
    }
    return ok;
}
// Caller holds g_ab481Cs. flushFirst preserves in-memory lastUsed (room
// restart in the same process); without it the registry wins wholesale
// (external change seen by the service watcher, e.g. a revocation merged
// in by `service refresh` — flushing first would resurrect it).
static void Ab481LoadLocked(bool flushFirst) {
    if (g_ab481Loaded && flushFirst && g_ab481Dirty) Ab481SaveLocked();
    std::vector<std::string> lines = Ab481ReadStoreLines();
    g_ab481Store = Ab481StoreParse(lines);
    Ab481StorePrune(g_ab481Store, (long long)time(nullptr));
    g_ab481StoreHash = Ab481LinesHash(lines);
    g_ab481Loaded = true;
    g_ab481Dirty = false;
    if (!Ab478ServiceMode())
        g_ab481ExpiryDays = (long long)RegGetDword(L"AbExtTokenDays", 30);
    else
        g_ab481ExpiryDays = (long long)Ab478SvcRegGetDword(L"AbExtTokenDays", 30);
    if (g_ab481ExpiryDays < 0) g_ab481ExpiryDays = 0;
    if (g_ab481ExpiryDays > 3650) g_ab481ExpiryDays = 3650;
}
static void Ab481EnsureLoaded() {
    Ab481EnsureCs();
    EnterCriticalSection(&g_ab481Cs);
    if (!g_ab481Loaded) Ab481LoadLocked(false);
    LeaveCriticalSection(&g_ab481Cs);
}
// Materialize paired extensions as device rows so presence, the people
// list, approve/kick and find-my-phone see them after a restart. Offline
// approved rows are filtered out of /api/state by the existing 30 s
// lastSeen rule; pending rows stay visible to the host for approval.
// Caller holds g_ab481Cs (takes g_abCs inside: the one lock order).
static void Ab481MaterializeLocked() {
    AbEnsureInit();
    EnterCriticalSection(&g_abCs);
    for (auto& r : g_ab481Store) {
        auto it = g_abDevices.find(r.id);
        if (r.revokedAt > 0) {
            if (it != g_abDevices.end()) it->second.kicked = true;
            continue;
        }
        if (it == g_abDevices.end()) {
            AbDevice d; d.id = r.id; d.name = r.label;
            d.approved = r.approved; d.lastSeen = 0;
            g_abDevices[r.id] = d;
        } else {
            it->second.approved = r.approved;
            if (it->second.name.empty()) it->second.name = r.label;
        }
    }
    LeaveCriticalSection(&g_abCs);
}
static void Ab481Reload(bool flushFirst) {
    Ab481EnsureCs();
    EnterCriticalSection(&g_ab481Cs);
    Ab481LoadLocked(flushFirst);
    Ab481MaterializeLocked();
    LeaveCriticalSection(&g_ab481Cs);
}
// Issue a persistent pairing token. Returns the plaintext token once
// ("" on failure); idOut receives the token/device id. The device row is
// materialized with the pairing IP so presence/approval work immediately.
static std::string Ab481ExtTokenIssue(const std::string& label, bool approved,
                                      const std::string& ip, std::string& idOut) {
    AbEnsureInit();
    Ab481EnsureLoaded();
    long long now = (long long)time(nullptr);
    std::string token, id;
    EnterCriticalSection(&g_ab481Cs);
    for (int attempt = 0; attempt < 8 && token.empty(); ++attempt) {
        id = AbRandomHex(8);
        token = Ab481StoreIssue(g_ab481Store, id, AbRandomHex(32), label,
                                approved, now, g_ab481ExpiryDays);
    }
    if (!token.empty()) {
        Ab481SaveLocked();
        Ab481MaterializeLocked();
        EnterCriticalSection(&g_abCs);
        auto it = g_abDevices.find(id);
        if (it != g_abDevices.end()) {
            it->second.ip = ip; it->second.lastSeen = GetTickCount64();
        }
        LeaveCriticalSection(&g_abCs);
    }
    LeaveCriticalSection(&g_ab481Cs);
    idOut = token.empty() ? "" : id;
    return token;
}
// Bearer auth: 4.81 persistent tokens first, legacy 4.78 HMAC tokens as
// fallback (same-boot only; they were never persisted). Drop-in for the
// Ab478ExtAuth call in AbConnThread.
static bool Ab481ExtAuth(const std::string& head, const std::string& ip,
                         std::string& devIdOut) {
    std::string auth = AbHeaderVal(head, "authorization");
    const std::string pre = "Bearer ";
    if (auth.compare(0, pre.size(), pre) != 0) return false;
    std::string token = auth.substr(pre.size());
    if (token.compare(0, 4, "ab1.") != 0)
        return Ab478ExtAuth(head, ip, devIdOut);   // legacy 4.78 token
    AbEnsureInit();
    Ab481EnsureLoaded();
    long long now = (long long)time(nullptr);
    bool ok = false;
    std::string id, label;
    EnterCriticalSection(&g_ab481Cs);
    int idx = -1;
    int verdict = Ab481StoreVerify(g_ab481Store, token, now, idx);
    if (verdict == AB481_V_OK && idx >= 0) {
        Ab481ExtRec& r = g_ab481Store[idx];
        id = r.id; label = r.label;
        if (now > r.lastUsed) {
            r.lastUsed = now;
            g_ab481Dirty = true;
            // Uploads authenticate per chunk: persist lastUsed at most
            // once a minute, flush on stop/issue/revoke.
            if (GetTickCount64() - g_ab481LastSaveTick >= 60000)
                Ab481SaveLocked();
        }
        ok = true;
    } else if (verdict == AB481_V_PENDING) {
        Ab481MaterializeLocked();   // host can approve it in the people list
    }
    LeaveCriticalSection(&g_ab481Cs);
    if (!ok) return false;
    EnterCriticalSection(&g_abCs);
    auto it = g_abDevices.find(id);
    if (it == g_abDevices.end()) {
        AbDevice d; d.id = id; d.name = label; d.approved = true;
        g_abDevices[id] = d;
        it = g_abDevices.find(id);
    }
    if (it->second.kicked) {   // kicked this boot but revoke hook unwired
        LeaveCriticalSection(&g_abCs);
        return false;
    }
    it->second.approved = true;
    it->second.lastSeen = GetTickCount64();
    it->second.ip = ip;
    LeaveCriticalSection(&g_abCs);
    devIdOut = id;
    return true;
}
// Revoke by id / unique prefix / label / "all". Returns count revoked,
// -1 on ambiguous prefix, 0 on no match. Kicks live devices + closes WS.
static int Ab481ExtRevoke(const std::string& target) {
    AbEnsureInit();
    Ab481EnsureLoaded();
    long long now = (long long)time(nullptr);
    std::vector<std::string> kickedIds;
    int revoked = 0;
    EnterCriticalSection(&g_ab481Cs);
    std::vector<int> idxs;
    if (Ab478LowerAscii(target) == "all") {
        for (size_t i = 0; i < g_ab481Store.size(); ++i)
            if (g_ab481Store[i].revokedAt == 0) idxs.push_back((int)i);
    } else {
        bool ambiguous = false;
        idxs = Ab481StoreResolve(g_ab481Store, target, ambiguous);
        if (ambiguous) { LeaveCriticalSection(&g_ab481Cs); return -1; }
    }
    for (int i : idxs)
        if (g_ab481Store[i].revokedAt == 0) kickedIds.push_back(g_ab481Store[i].id);
    revoked = Ab481StoreRevoke(g_ab481Store, idxs, now);
    if (revoked > 0) {
        Ab481SaveLocked();
        Ab481MaterializeLocked();   // marks device rows kicked
    }
    LeaveCriticalSection(&g_ab481Cs);
    for (auto& id : kickedIds) Ab477CloseDevice(id);
    if (revoked > 0) {
        Ab477PresenceChanged();
        Ab477Broadcast("{\"type\":\"state\"}");
    }
    return revoked;
}
// Approve/kick/leave persistence hooks (parent wiring note (i); call
// outside g_abCs). Each returns true when the device was a paired
// extension, so callers can word their confirmation accordingly.
static bool Ab481OnDeviceApproved(const std::string& id) {
    Ab481EnsureLoaded();
    bool hit = false;
    EnterCriticalSection(&g_ab481Cs);
    for (auto& r : g_ab481Store) {
        if (r.id == id && r.revokedAt == 0) {
            if (!r.approved) { r.approved = true; Ab481SaveLocked(); }
            hit = true;
        }
    }
    LeaveCriticalSection(&g_ab481Cs);
    return hit;
}
static bool Ab481OnDeviceKicked(const std::string& id) {
    // Kicking a paired extension revokes its token: otherwise the pairing
    // would silently resurrect at the next room start.
    Ab481EnsureLoaded();
    bool known = false;
    EnterCriticalSection(&g_ab481Cs);
    for (auto& r : g_ab481Store) if (r.id == id) known = true;
    LeaveCriticalSection(&g_ab481Cs);
    if (known) Ab481ExtRevoke(id);
    return known;
}
static bool Ab481OnDeviceLeave(const std::string& id) {
    // The extension's Unpair button POSTs /api/leave: that must revoke,
    // not just drop the in-memory device row.
    return Ab481OnDeviceKicked(id);
}
static int Ab481ActiveTokenCount() {
    Ab481EnsureLoaded();
    long long now = (long long)time(nullptr);
    int n = 0;
    EnterCriticalSection(&g_ab481Cs);
    for (auto& r : g_ab481Store)
        if (r.revokedAt == 0 && (r.expires == 0 || now <= r.expires)) ++n;
    LeaveCriticalSection(&g_ab481Cs);
    return n;
}
static std::wstring Ab481DateText(long long unix) {
    if (unix <= 0) return L"never";
    time_t t = (time_t)unix;
    struct tm tmv = {};
    if (localtime_s(&tmv, &t) != 0) return L"?";
    wchar_t buf[64] = {};
    swprintf_s(buf, L"%04d-%02d-%02d %02d:%02d", tmv.tm_year + 1900,
               tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min);
    return buf;
}
static std::wstring Ab481TokenListText() {
    Ab481EnsureLoaded();
    long long now = (long long)time(nullptr);
    std::wstring s = L"Paired extensions (tokens survive room restart; "
                     L"only hashes are stored):";
    int shown = 0;
    EnterCriticalSection(&g_ab481Cs);
    for (auto& r : g_ab481Store) {
        if (r.revokedAt > 0) continue;
        ++shown;
        s += L"\n• " + StFromUtf8(r.label) + L"  [" +
             StFromUtf8(r.id.substr(0, 8)) + L"]  paired " +
             Ab481DateText(r.created) + L", last used " +
             (r.lastUsed ? Ab481DateText(r.lastUsed) : std::wstring(L"never")) +
             L", expires " + Ab481DateText(r.expires) +
             (r.expires > 0 && now > r.expires ? L" (EXPIRED)" : L"") +
             (r.approved ? L"" : L" — waiting approval");
    }
    LeaveCriticalSection(&g_ab481Cs);
    if (!shown) s += L"\n(none — pair from the extension options page)";
    s += L"\nUsage: :airbridge exttokens list | revoke <name|id|all> | "
         L"expiry <days|never> (new pairings; currently " +
         (g_ab481ExpiryDays == 0 ? std::wstring(L"never")
                                 : std::to_wstring(g_ab481ExpiryDays) + L" days") +
         L")";
    return s;
}
// Host-only JSON for the hub people card; never includes hashes.
static std::string Ab481StateJsonExtra(bool isHost) {
    if (!isHost) return "";
    Ab481EnsureLoaded();
    std::string j = ",\"extTokens\":[";
    bool first = true;
    EnterCriticalSection(&g_ab481Cs);
    for (auto& r : g_ab481Store) {
        if (r.revokedAt > 0) continue;
        if (!first) j += ",";
        first = false;
        j += "{\"id\":\"" + r.id + "\",\"label\":\"" + JsonEsc(r.label) +
             "\",\"created\":" + std::to_string(r.created) +
             ",\"expires\":" + std::to_string(r.expires) +
             ",\"lastUsed\":" + std::to_string(r.lastUsed) +
             ",\"approved\":" + (r.approved ? "true" : "false") + "}";
    }
    LeaveCriticalSection(&g_ab481Cs);
    return j + "]";
}
// Host-only routes: list + revoke for the hub UI (wiring note (g)).
static bool Ab481HandleRoute(SOCKET s, const std::string& method,
                             const std::string& path, const std::string& target,
                             const std::string& head, const std::string& ip,
                             bool isHost, bool authed, const std::string& devId,
                             const std::function<std::string(long long)>& readBody) {
    (void)target; (void)head; (void)ip; (void)authed; (void)devId;
    if (path != "/api/ext-tokens" && path != "/api/ext-revoke") return false;
    if (!isHost) { AbJson(s, 403, "{\"error\":\"host only\"}"); return true; }
    if (method == "GET" && path == "/api/ext-tokens") {
        std::string extra = Ab481StateJsonExtra(true);
        // extra is ,"extTokens":[...]; wrap as a standalone object.
        AbJson(s, 200, "{" + extra.substr(1) + "}");
        return true;
    }
    if (method == "POST" && path == "/api/ext-revoke") {
        std::string id = AbJsonGetStr(readBody(65536), "id");
        int n = id.empty() ? 0 : Ab481ExtRevoke(id);
        if (n > 0) AbJson(s, 200, "{\"ok\":true,\"revoked\":" + std::to_string(n) + "}");
        else AbJson(s, 404, "{\"error\":\"no such pairing\"}");
        return true;
    }
    return false;
}

// ---- service settings refresh + live watcher ---------------------------------
// Current HKCU-side settings (what refresh would snapshot).
static Ab481SvcSnap Ab481CurrentSnap() {
    AbEnsureInit();
    Ab477EnsureSettings();
    Ab478EnsureSettings();
    Ab481SvcSnap s;
    EnterCriticalSection(&g_abCs);
    s.room = StToUtf8(g_abSet.room); s.pin = StToUtf8(g_abSet.pin);
    s.capacity = g_abSet.capacity; s.uploads = g_abSet.uploads;
    s.clipSync = g_abSet.clipSync; s.chat = g_abSet.chat;
    s.whitelist = g_abSet.whitelist;
    LeaveCriticalSection(&g_abCs);
    s.https = g_ab477Set.https; s.mdns = g_ab478Set.mdns;
    s.accent = g_ab477Set.accent; s.theme = g_ab477Set.theme;
    s.confetti = g_ab477Set.confetti;
    s.vault = StToUtf8(AbVaultDir());
    Ab481EnsureLoaded();
    s.extTokenDays = g_ab481ExpiryDays;
    return s;
}
// HKLM snapshot as the service sees it.
static Ab481SvcSnap Ab481ReadSvcSnap() {
    Ab481SvcSnap s;
    s.room = StToUtf8(Ab478SvcRegGetStr(L"AbRoom"));
    s.pin = StToUtf8(Ab478SvcRegGetStr(L"AbPin"));
    s.vault = StToUtf8(Ab478SvcRegGetStr(L"VaultDir"));
    s.capacity = (int)Ab478SvcRegGetDword(L"AbCapacity", 0);
    s.uploads = Ab478SvcRegGetDword(L"AbUploads", 1) != 0;
    s.clipSync = Ab478SvcRegGetDword(L"AbClipSync", 0) != 0;
    s.chat = Ab478SvcRegGetDword(L"AbChat", 1) != 0;
    s.whitelist = Ab478SvcRegGetDword(L"AbWhitelist", 0) != 0;
    s.https = Ab478SvcRegGetDword(L"AbHttps", 0) != 0;
    s.mdns = Ab478SvcRegGetDword(L"AbMdns", 0) != 0;
    s.accent = Ab478SvcRegGetDword(L"AbAccent", 0xFFFFFFFF);
    s.theme = Ab478SvcRegGetDword(L"AbTheme", 0) ? 1 : 0;
    s.confetti = Ab478SvcRegGetDword(L"AbConfetti", 1) != 0;
    s.extTokenDays = (long long)Ab478SvcRegGetDword(L"AbExtTokenDays", 30);
    return s;
}
static bool Ab481SvcRegSetDword(const wchar_t* name, DWORD v) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, AB478_SVC_REGKEY, 0, nullptr, 0,
                        KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return false;
    LONG r = RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof(v));
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}
static std::wstring Ab481JoinNames(const std::vector<std::string>& names) {
    std::wstring out;
    for (size_t i = 0; i < names.size(); ++i) {
        if (i) out += L", ";
        out += StFromUtf8(names[i]);
    }
    return out;
}
// `:airbridge service refresh` — re-snapshot HKCU -> HKLM without touching
// the SCM registration. Needs admin for the HKLM write (same as install);
// run StarDesktop elevated once. Tokens/push merge, VAPID preserved (see
// header). The running service applies it within ~5 s via its watcher.
static bool Ab481ServiceRefresh(std::wstring& msg) {
    if (Ab478ServiceMode()) {
        msg = L"Refresh runs in the interactive app, not inside the service.";
        return false;
    }
    AbEnsureInit();
    Ab481EnsureLoaded();
    long long now = (long long)time(nullptr);
    Ab481SvcSnap before = Ab481ReadSvcSnap();
    Ab481SvcSnap current = Ab481CurrentSnap();
    std::vector<std::string> diff = Ab481SnapDiff(before, current);
    // Capture service-side state the snapshot write would overwrite.
    std::vector<std::string> hklmTokenLines;
    for (auto& w : Ab478SvcRegGetMulti(L"AbExtTokens"))
        hklmTokenLines.push_back(StToUtf8(w));
    std::vector<std::string> hklmPushLines;
    for (auto& w : Ab478SvcRegGetMulti(L"AbPushSubs"))
        hklmPushLines.push_back(StToUtf8(w));
    std::wstring hklmVapid = Ab478SvcRegGetStr(L"AbVapidPriv");
    std::wstring err;
    if (!Ab478ServiceSnapshotWrite(err)) { msg = err; return false; }
    // Merge extension tokens both ways; write the union to HKCU + HKLM so
    // pairings/revocations from either side survive and propagate.
    int tokenCount = 0;
    EnterCriticalSection(&g_ab481Cs);
    Ab481LoadLocked(true);
    g_ab481Store = Ab481StoreMerge(g_ab481Store,
                                   Ab481StoreParse(hklmTokenLines), now);
    Ab481SaveLocked();   // HKCU (not service mode here)
    std::vector<std::wstring> mergedW;
    for (auto& l : Ab481StoreSerialize(g_ab481Store))
        mergedW.push_back(StFromUtf8(l));
    Ab478SvcRegSetMulti(L"AbExtTokens", mergedW);
    Ab481MaterializeLocked();
    for (auto& r : g_ab481Store) if (r.revokedAt == 0) ++tokenCount;
    LeaveCriticalSection(&g_ab481Cs);
    // Merge push subscriptions the same way (union by endpoint).
    std::vector<std::string> hkcuPushLines;
    for (auto& w : RegGetMulti(L"AbPushSubs")) hkcuPushLines.push_back(StToUtf8(w));
    std::vector<std::string> pushMerged = Ab481MergePushLines(hkcuPushLines,
                                                              hklmPushLines);
    std::vector<std::wstring> pushW;
    for (auto& l : pushMerged) pushW.push_back(StFromUtf8(l));
    RegSetMulti(L"AbPushSubs", pushW);
    Ab478SvcRegSetMulti(L"AbPushSubs", pushW);
    Ab478PushEnsureCs();
    EnterCriticalSection(&g_ab478PushCs);
    g_ab478Subs.clear(); g_ab478SubsLoaded = false;
    Ab478SubsLoadLocked();   // re-read merged HKCU lines
    LeaveCriticalSection(&g_ab478PushCs);
    // Never clobber a service-side VAPID key: subscriptions created while
    // the service hosted the room are bound to it. (If HKCU and HKLM keys
    // diverge, in-app push and service push each keep working with their
    // own subscriptions; the merge above keeps both sets.)
    bool vapidKept = false;
    if (!hklmVapid.empty() && hklmVapid != RegGetStr(L"AbVapidPriv")) {
        Ab478SvcRegSetStr(L"AbVapidPriv", hklmVapid);
        vapidKept = true;
    }
    Ab481SvcRegSetDword(L"AbExtTokenDays", (DWORD)g_ab481ExpiryDays);
    Ab478SvcRegSetStr(L"AbSnapshotStamp", std::to_wstring(now));
    Ab478SvcInfo info = Ab478ServiceQuery();
    msg = L"Service settings refreshed (no reinstall). ";
    msg += diff.empty() ? L"Snapshot already matched current settings."
                        : L"Changed: " + Ab481JoinNames(diff) + L".";
    msg += L"\nPaired extensions merged: " + std::to_wstring(tokenCount) +
           L" active · push subscriptions: " +
           std::to_wstring(pushMerged.size()) + L"." +
           (vapidKept ? L" Service push key preserved." : L"");
    if (!info.installed)
        msg += L"\nService is not installed; snapshot saved for a future "
               L":airbridge service install.";
    else if (info.state == SERVICE_RUNNING)
        msg += L"\nService is running: it applies this within ~5 seconds "
               L"without dropping the room (needs a 4.81+ service binary; "
               L"an older running service picks it up at next start).";
    else
        msg += L"\nService is " + Ab478ServiceStateText(info) +
               L"; it will use this snapshot at next start.";
    msg += L"\nStill needs reinstall/restart: exe moved, service account/"
           L"start-type change, new binary (stop/start), HTTPS cert after "
           L"a LAN-IP change.";
    return true;
}
// Watcher inside the service process: poll the HKLM snapshot + token store
// hashes; on a stable change, overlay settings and reload tokens live.
// Devices/sessions are untouched (LoadSnapshot only overlays settings).
static volatile LONG g_ab481WatchRunning = 0;
static DWORD WINAPI Ab481ServiceWatchThread(LPVOID) {
    Ab481SvcSnap applied = Ab481ReadSvcSnap();
    std::string appliedHash = Ab481SnapHash(applied);
    // A refresh that landed between Ab478ServiceLoadSnapshot and here
    // would otherwise become the baseline and never apply: compare the
    // HKLM snapshot against the settings actually in memory once.
    if (Ab481SnapHash(Ab481CurrentSnap()) != appliedHash) {
        Ab478ServiceLoadSnapshot();
        Ab477HttpsSync();
        Ab478MdnsSync();
        Ab477Broadcast("{\"type\":\"state\"}");
        Ab478ServiceLog(L"settings refresh applied at watcher start");
    }
    while (Ab478ServiceMode() && AirBridgeRunning()) {
        Sleep(5000);
        if (!AirBridgeRunning()) break;
        Ab481SvcSnap cur = Ab481ReadSvcSnap();
        std::string hash = Ab481SnapHash(cur);
        if (hash != appliedHash) {
            Sleep(1000);   // let a multi-value refresh finish writing
            cur = Ab481ReadSvcSnap();
            hash = Ab481SnapHash(cur);
            if (hash != appliedHash) {
                std::vector<std::string> diff = Ab481SnapDiff(applied, cur);
                Ab478ServiceLoadSnapshot();
                EnterCriticalSection(&g_ab481Cs);
                g_ab481ExpiryDays = cur.extTokenDays;
                LeaveCriticalSection(&g_ab481Cs);
                Ab477HttpsSync();   // start TLS listener if turned on
                Ab478MdnsSync();    // loops self-exit when turned off
                Ab477Broadcast("{\"type\":\"state\"}");
                Ab478ServiceLog(L"settings refresh applied live: " +
                    (diff.empty() ? std::wstring(L"(snapshot rewritten)")
                                  : Ab481JoinNames(diff)));
                applied = cur; appliedHash = hash;
            }
        }
        // Token store changed externally (refresh merge / revocation)?
        // Own saves update g_ab481StoreHash, so they never trigger this.
        std::vector<std::string> lines;
        for (auto& w : Ab478SvcRegGetMulti(L"AbExtTokens"))
            lines.push_back(StToUtf8(w));
        std::string linesHash = Ab481LinesHash(lines);
        EnterCriticalSection(&g_ab481Cs);
        bool external = g_ab481Loaded && linesHash != g_ab481StoreHash;
        LeaveCriticalSection(&g_ab481Cs);
        if (external) {
            Ab481Reload(false);   // registry wins; do not flush over it
            Ab477Broadcast("{\"type\":\"state\"}");
            Ab478ServiceLog(L"extension token store reloaded (" +
                std::to_wstring(Ab481ActiveTokenCount()) + L" active)");
        }
    }
    InterlockedExchange(&g_ab481WatchRunning, 0);
    return 0;
}
static void Ab481ServiceWatchStart() {
    if (!Ab478ServiceMode()) return;
    Ab481EnsureCs();
    if (InterlockedCompareExchange(&g_ab481WatchRunning, 1, 0) != 0) return;
    HANDLE th = CreateThread(nullptr, 0, Ab481ServiceWatchThread, nullptr, 0, nullptr);
    if (th) CloseHandle(th);
    else InterlockedExchange(&g_ab481WatchRunning, 0);
}
// Lifecycle hooks (wiring note (e)).
static void Ab481OnServerStart() {
    Ab481Reload(true);          // tokens survive restart: reload + materialize
    Ab481ServiceWatchStart();   // no-op outside service mode
}
static void Ab481OnServerStop() {
    Ab481EnsureCs();
    EnterCriticalSection(&g_ab481Cs);
    if (g_ab481Loaded && g_ab481Dirty) Ab481SaveLocked();
    LeaveCriticalSection(&g_ab481Cs);
}
static std::wstring Ab481StatusExtra() {
    std::wstring s = L"\nPaired extensions: " +
        std::to_wstring(Ab481ActiveTokenCount()) +
        L" (persistent tokens; :airbridge exttokens list|revoke)";
    std::wstring stamp = Ab478SvcRegGetStr(L"AbSnapshotStamp");
    if (!stamp.empty())
        s += L"\nService snapshot: " +
             Ab481DateText(_wtoi64(stamp.c_str())) +
             L" (:airbridge service refresh to update without reinstall)";
    return s;
}
// Commands (wiring note (f): checked BEFORE Ab477Command so "service
// refresh" is claimed here; every other "service ..." verb falls through
// to the 4.78 handler untouched).
static bool Ab481Command(const std::wstring& low, const std::wstring& arg) {
    auto tip = [](const std::wstring& t) {
        AbTip(L"AirBridge", t, 0, false, nullptr, 0, nullptr);
    };
    auto starts = [&](const wchar_t* p) { return low.compare(0, wcslen(p), p) == 0; };
    auto rest = [&](size_t n) { return Trim(arg.substr(n)); };
    if (starts(L"service")) {
        std::wstring v = Lower(rest(7));
        if (v != L"refresh") return false;   // install/start/... are 4.78's
        std::wstring msg;
        Ab481ServiceRefresh(msg);
        tip(msg);
        return true;
    }
    size_t kw = starts(L"exttokens") ? 9 : starts(L"pairings") ? 8 : 0;
    if (!kw) return false;
    std::wstring v = rest(kw);
    std::wstring vl = Lower(v);
    if (vl.empty() || vl == L"list") { tip(Ab481TokenListText()); return true; }
    if (vl.compare(0, 7, L"revoke ") == 0 || vl == L"revoke") {
        std::wstring who = Trim(v.substr(6));
        if (who.empty()) {
            tip(L"Usage: :airbridge exttokens revoke <name|id|all>");
            return true;
        }
        int n = Ab481ExtRevoke(StToUtf8(who));
        tip(n > 0 ? L"Revoked " + std::to_wstring(n) +
                        L" pairing(s). That extension must pair again."
            : n < 0 ? L"That id prefix matches more than one pairing — "
                      L"use the full id from :airbridge exttokens list."
                    : L"No pairing matches that. :airbridge exttokens list");
        return true;
    }
    if (vl.compare(0, 7, L"expiry ") == 0 || vl == L"expiry") {
        std::wstring days = Lower(Trim(v.substr(6)));
        Ab481EnsureLoaded();
        if (days.empty()) {
            tip(std::wstring(L"New pairings expire after ") +
                (g_ab481ExpiryDays == 0
                     ? std::wstring(L"never (no expiry).")
                     : std::to_wstring(g_ab481ExpiryDays) + L" days.") +
                L" Usage: :airbridge exttokens expiry <days|never> "
                L"(existing pairings keep their expiry)");
            return true;
        }
        long long d = days == L"never" ? 0 : _wtoi64(days.c_str());
        if (days != L"never" && (d < 1 || d > 3650)) {
            tip(L"Expiry must be 1-3650 days, or never.");
            return true;
        }
        g_ab481ExpiryDays = d;
        if (!Ab478ServiceMode()) RegSetDword(L"AbExtTokenDays", (DWORD)d);
        tip(std::wstring(L"New pairings will ") +
            (d == 0 ? std::wstring(L"never expire.")
                    : L"expire after " + std::to_wstring(d) + L" days.") +
            L" Existing pairings are unchanged.");
        return true;
    }
    tip(L"Usage: :airbridge exttokens list | revoke <name|id|all> | "
        L"expiry <days|never>");
    return true;
}
// Drag-eval adapter (wiring note (j)): tracker over one drag session,
// decision table unchanged. Session key = button-down tick + point, so a
// new drag always starts from a clean tracker.
static bool Ab481DragEval(Ab477DragInputs in, POINT down,
                          unsigned long long downTick) {
    static Ab481DragTracker tracker;
    static unsigned long long sessionKey = 0;
    unsigned long long key = downTick ^ ((unsigned long long)(uint32_t)down.x << 32) ^
                             (uint32_t)down.y;
    if (key != sessionKey) { tracker.Reset(); sessionKey = key; }
    Ab481DragSample s;
    s.buttonDown = in.buttonDown; s.movedPx = in.movedPx; s.heldMs = in.heldMs;
    s.dragImage = in.dragImage; s.layeredDragImage = in.layeredDragImage;
    s.sourceAllowlisted = in.sourceAllowlisted;
    s.sourceFileSurface = in.sourceFileSurface;
    s.sourceUserAllowed = in.sourceUserAllowed;
    s.sourceDenied = in.sourceDenied; s.onCaption = in.onCaption;
    s.cursorKind = in.cursorKind;
    s.cursorTransitionIn = in.cursorTransition;
    s.flyoutVisible = in.flyoutVisible;
    s.alreadyShownThisDrag = in.alreadyShownThisDrag;
    Ab481DragSample out = tracker.Feed(s);
    in.dragImage = out.dragImage;
    in.layeredDragImage = out.layeredDragImage;
    in.cursorTransition = out.cursorTransition;
    in.sourceDenied = out.sourceDenied;
    return Ab477DragDecision(in);
}
// Self-test (wiring note (l)): pure store/snapshot/tracker logic plus
// decision-level drag sequences against the real Ab477DragDecision.
// Touches no registry, no network, no live state.
static void V481AirSelfTest() {
    STAdd(L"AirBridge 4.81 (persistent ext tokens, service refresh, drag tracker)");
    int checks = 0, fails = 0;
    Ab481PureSelfTest(checks, fails);
    STCheck(fails == 0, L"token hash/store/revoke/merge, snapshot diff, "
                        L"drag tracker (in-memory)",
            std::to_wstring(checks - fails) + L"/" + std::to_wstring(checks) +
                L" checks");
    // Decision-level sequences: old per-eval decision vs tracker-fed.
    int dchecks = 0, dfails = 0;
    auto ok = [&](bool cond) { ++dchecks; if (!cond) ++dfails; };
    auto base = []() {
        Ab477DragInputs in;
        in.buttonDown = true; in.movedPx = 40; in.heldMs = 300;
        in.sourceFileSurface = true; in.sourceAllowlisted = true;
        return in;
    };
    POINT down = { 100, 100 };
    {   // drag image visible early, gone later: latch rescues the drag
        Ab477DragInputs a = base(); a.movedPx = 10; a.heldMs = 100;
        a.dragImage = true;
        ok(!Ab481DragEval(a, down, 1001));       // below thresholds yet
        Ab477DragInputs b = base();
        ok(!Ab477DragDecision(b));               // 4.78: evidence lost
        ok(Ab481DragEval(b, down, 1001));        // 4.81: latched
    }
    {   // arrow -> hand (link drag): 4.78 read transition as OLE feedback
        Ab477DragInputs a = base(); a.cursorTransition = true;
        ok(!Ab481DragEval(a, down, 1002));
        Ab477DragInputs b = base(); b.cursorKind = AB477_CUR_HAND;
        b.cursorTransition = true;
        ok(Ab477DragDecision(b));                // 4.78 false positive
        ok(!Ab481DragEval(b, down, 1002));       // 4.81: not feedback
    }
    {   // app-defined copy cursor from first eval, generic container:
        // needs the 2-eval sustain, then fires at generic thresholds
        Ab477DragInputs a = base(); a.sourceFileSurface = false;
        a.movedPx = 80; a.heldMs = 500; a.cursorKind = AB477_CUR_OTHER;
        ok(!Ab477DragDecision(a));               // no transition sampled
        ok(!Ab481DragEval(a, down, 1003));       // first eval: sustain
        a.heldMs = 650;
        ok(Ab481DragEval(a, down, 1003));        // second eval: feedback
    }
    {   // caption veto: drag image later in the same drag cannot fire
        Ab477DragInputs a = base(); a.onCaption = true;
        ok(!Ab481DragEval(a, down, 1004));
        Ab477DragInputs b = base(); b.dragImage = true;
        ok(Ab477DragDecision(b));
        ok(!Ab481DragEval(b, down, 1004));
    }
    {   // evidence never leaks into the next drag session
        Ab477DragInputs a = base(); a.dragImage = true;
        ok(Ab481DragEval(a, down, 1005));
        Ab477DragInputs b = base();
        ok(!Ab481DragEval(b, down, 1006));       // new downTick = new drag
    }
    STCheck(dfails == 0, L"drag evidence tracker sequences vs 4.78 decision",
            std::to_wstring(dchecks - dfails) + L"/" +
                std::to_wstring(dchecks) + L" checks");
}
#endif  // AB481_PURE_ONLY
