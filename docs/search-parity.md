# Search parity matrix — StarDesktop 4.77.0 vs UltraSearch / UltraFinder

Honest status as of 4.77.0 (next parity slice: PDF ObjStm/encrypted, legacy Office, CAB/7z/RAR/TAR/GZ/XZ, FTP/WebDAV, PDF export, opt-in content index, LAN central index). **Done** = implemented and covered by `--self-test`
pure-logic checks where applicable. **Partial** = works with stated limits.
**Not done** = not implemented; no fake parity.

## Indexing / coverage

| Feature | Status | Notes |
| --- | --- | --- |
| NTFS MFT direct enumeration (no crawl) | Done | `FSCTL_ENUM_USN_DATA` + USN journal catch-up, fixed **and removable** NTFS |
| All fixed drives | Done | |
| Removable drives auto-scanned | Done | MFT when NTFS+admin, parallel walk otherwise; hot-plug via `WM_DEVICECHANGE` (debounced, per-volume, no full reindex) |
| Mapped network drives auto-scanned | Done | Parallel directory walk on a per-volume worker; an offline share stalls only its own worker, never search |
| UNC roots | Done | Opt-in via `:searchroots \\server\share;...` (registry `SearchUncRoots`) |
| FAT/exFAT volumes | Done | Directory walk (MFT does not exist there) |
| Every file (no folder skip-list, no depth/entry cap) | Done | Hidden/system included; exclusions opt-in only (`:searchexclude`, default none). Reparse-point directories are indexed but not descended (cycle safety). A 16M-entry-per-volume memory ceiling remains |
| Non-admin full coverage | Done | Whole-root parallel walk instead of the old profile-only fallback |
| Instant open from cache, no startup lag | Done | Cache publishes immediately and reconciles with present drives; USN catch-up and rescans run afterwards on below-normal per-volume workers, deferred ~2.5 s after the desktop is up; searches hold a shared lock, stat/grep run unlocked |
| Cache format | Done | `SDMFT3` (root path, drive type, volume serial); `SDMFT2` caches still read and rescanned in the background |
| Live updates on walk volumes (FAT/network) | Done | 4.76.0: `ReadDirectoryChangesW` recursive overlapped live tail per walk root, debounced/coalesced, create/delete/rename/modify applied to the index (moved-in subtrees scanned); overflow/`ERROR_NOTIFY_ENUM_DIR` = targeted rescan of that volume; notification-less shares fall back to periodic rescan (`SearchWatchRescanMinutes`, default 10). CD-ROM changes arrive via `WM_DEVICECHANGE`. NTFS live via USN |
| Central index server (UltraSearch DataCentral) | Partial | 4.77.0: `:indexserver on` serves this PC's filename index on :8975 (token auth, private-IP only, off by default); `:indexserver remote <host> <token>` merges another StarDesktop's results marked [host]. Plain HTTP, no TLS/accounts/replication/central admin, filename index only (no shared full-text) |
| SharePoint / cloud search | Partial | 4.77.0: `:davsearch <url>` WebDAV PROPFIND walk (SharePoint/OneDrive libraries where WebDAV + app-password/Bearer is accepted; Basic/Digest/NTLM/Bearer, name + content grep). No OAuth2/Microsoft Graph consent flow, no SEARCH method. Local synced folders are covered as normal files |

## Query / filters

| Feature | Status | Notes |
| --- | --- | --- |
| Instant as-you-type name search | Done | Launcher + UltraSearch window |
| Wildcards `*` `?` | Done | |
| Regular expressions | Done | Compiled once per query (was per entry) |
| Boolean `AND`/`OR`/`NOT` + parentheses + quoted terms | Done | Implicit AND; `-term`/`!term` = NOT |
| Whole-word toggle | Done | `Word` button or `word:1` |
| Case-sensitive toggle | Done | `Aa` button or `case:1` |
| File-type filter groups | Done | Chips: Docs/Images/Video/Audio/Code/Archives/Apps/Folders/>50MB/Today |
| Extension filter | Done | `ext:pdf;docx` |
| Size filter | Done | `size:>10mb`, `size:<1gb`, `size:5mb` |
| Date filter | Done | `dm:today|yesterday|thisweek|thismonth|thisyear|YYYY-MM-DD|>…|<…` |
| Attribute filter | Done | `attr:hidden|system|readonly|dir|file` |
| Drive multi-select | Done | Drive button cycles; Shift-click toggles drives in a set; `drive:C,E` in query |
| Exclusion list | Done | Opt-in `:searchexclude` (default: exclude nothing) |
| Honest totals | Done | Footer shows "Showing X of at least Y" when capped/budget-limited instead of silently truncating |
| Saved search history | Done | Last 20, persisted, Ctrl+Up/Down in the search window |
| Saved/named searches | Done | 4.76.0: **Saved** button saves query+content+chip+drives+toggles under a name, recall/delete, persisted (`ultrasearch-saved.txt`) |

## Content search (UltraFind)

| Feature | Status | Notes |
| --- | --- | --- |
| Plain text / code / logs, UTF-8 + UTF-16LE/BE | Done | Streaming chunked scan; line number + snippet |
| Large files | Done | 4.76.0: plain text streams at any size; ZIP/Office walked by local headers with streaming inflate (ZIP64 sizes; data-descriptor zips via central directory, still streaming) — container/entry never loaded whole. Guards: 8 GiB extracted per container, 200:1 ratio abort past 100 MB. PDF: per-stream 64 MB decompressed ceiling, files >256 MB streamed pass-wise |
| ZIP archives | Done | Stored + DEFLATE entries (built-in inflate); text-like entries; match location shown |
| Office Open XML (docx/xlsx/pptx, odt, epub) | Done | XML parts extracted, tags stripped, entities decoded |
| PDF | Partial | 4.77.0: object streams (/ObjStm) + xref streams, Standard-handler decryption RC4 (R2–R4) + AES-128 (AESV2) with empty/supplied password, ToUnicode CMaps, Flate/ASCIIHex/ASCII85/RunLength. Still not: AES-256 R5/R6, LZW/DCT/JPX/CCITT streams, Type3 glyph procs; ≤256 MB in 4.77 engine (larger falls back to 4.76 streaming) |
| Legacy Office (.doc/.xls/.ppt binary) | Done | 4.77.0: OLE2/CFB parser (FAT/DIFAT/miniFAT), .doc piece table (ANSI + UTF-16) + fallback, .xls BIFF SST/LABEL with sheet name, .ppt text atoms. Encrypted Office files refused, not decrypted |
| RAR/7z/CAB/TAR/GZ/XZ archives | Partial | 4.77.0: CAB stored+MSZIP (LZX/Quantum skipped), 7z Copy/LZMA/LZMA2/Delta/Deflate incl. encoded headers (BCJ/BZip2/PPMd/AES coders skipped), RAR4/5 stored only (compressed skipped — proprietary), TAR ustar/pax/GNU, GZIP single-member + .tgz, XZ LZMA2+Delta + .tar.xz (BCJ skipped). BZip2 content Not done. Text-like entries, entry name shown, zip-bomb guards |
| Whole-word / case options for content | Done | Same toggles as name search |
| Negative content search (files NOT containing) | Done | 4.76.0: `not:<text>` or `!<text>` in the content field, combined with all name/filter criteria |
| Highlighted preview snippet | Done | Accent wash behind the matched text; archive entry/part named |
| Full-text index of contents | Partial | 4.77.0 opt-in (`:contentindex on`, default OFF): background below-normal indexer over chosen roots (default Documents/Desktop/Downloads, text/code/HTML/XML; containers/PDF/Office still on-demand scan), on-disk inverted index with positions (phrase + AND/OR), merged deduped into content results, stale docs dropped on query. Invalidation is mtime/size on rebuild + vanish check, not live USN/watcher tail yet |

## Results / actions

| Feature | Status | Notes |
| --- | --- | --- |
| Sortable columns (name/folder/size/modified/type) | Done | |
| Open / open containing folder / copy path | Done | Plus StarDrop/QR/shelf/shred right-click actions |
| Export CSV | Done | |
| Export TSV / HTML / JSON | Done | Shift-click Export cycles format |
| Export Excel (XLSX) / RTF | Done | 4.76.0: native XLSX (stored-ZIP SpreadsheetML, inline strings) and RTF table export; Shift-click Export cycles CSV/TSV/HTML/JSON/RTF/XLSX |
| Export PDF | Done | 4.77.0: native PDF 1.4 writer (Helvetica, paginated table, correct xref); Shift-click Export cycles 7 formats. WinAnsi text (non-Latin-1 shown as ?) |
| Duplicate finder | Done | `Dupes` toggle or `dup:` / `dup:name` / `dup:date`; grouped by size (+name/date), confirmed by full-file FNV-1a-64 hash; hashing capped at 5,000 files per run with truncated indicator |
| Bulk move/copy/rename of results | Done | 4.76.0: Ctrl/Shift-click + Ctrl+A multi-select, right-click **Selected (N)** submenu (copy paths, copy/move to folder, rename pattern `{name}`/`{ext}`/`{n}`/`{n:000}`, delete to Recycle Bin), async with progress/cancel, collision rename/skip prompt (never silent overwrite), per-file failure counts, rename/move undo |
| FTP search (UltraFinder) | Done | 4.77.0: `:ftpsearch [ftps://]host[/root] [query] [content:text]` passive EPSV/PASV, MLSD/LIST (Unix+DOS), recursive walk, content RETR grep with cap, results merge into UltraSearch. FTPS explicit+implicit via Schannel (no TLS session reuse on data channels — some servers require it; failure reported, never silent downgrade). No active mode. Live-server runtime unverified |

## Dim inactive windows (new in 4.75.0, not an UltraSearch feature)

Per-window dimming distinct from the `:spotlight` overlay: inactive visible
top-level windows fade to 75% opacity **immediately** when they lose foreground
(default delay 0; `:dimwindows 3s` / `60%` / `off`), restore instantly on
activation, and are fully restored on feature-off and shell exit. Windows that
are already transparent, colour-keyed, fullscreen, cloaked, tool/overlay
windows, shell surfaces, or elevated beyond our reach are never touched.
