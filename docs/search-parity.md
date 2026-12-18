# Search parity matrix — StarDesktop 4.75.0 vs UltraSearch / UltraFinder

Honest status as of 4.75.0. **Done** = implemented and covered by `--self-test`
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
| Live updates on walk volumes (FAT/network) | Partial | Rescanned on startup, hot-plug and `:reindex`; no `ReadDirectoryChangesW` live tail yet. NTFS volumes are live via USN |
| Central index server (UltraSearch DataCentral) | Not done | |
| SharePoint / cloud search | Not done | Local synced folders are covered as normal files |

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
| Saved/named searches, search presets UI | Not done | History only |

## Content search (UltraFind)

| Feature | Status | Notes |
| --- | --- | --- |
| Plain text / code / logs, UTF-8 + UTF-16LE/BE | Done | Streaming chunked scan; line number + snippet |
| Large files | Partial | Plain-text scan streams up to 512 MB; container files capped at 64 MB, entries at 32 MB |
| ZIP archives | Done | Stored + DEFLATE entries (built-in inflate); text-like entries; match location shown |
| Office Open XML (docx/xlsx/pptx, odt, epub) | Done | XML parts extracted, tags stripped, entities decoded |
| PDF | Partial | FlateDecode streams + `Tj`/`TJ` literal strings. Subset-font ToUnicode maps are **not** decoded, so some PDFs yield partial or no text |
| Legacy Office (.doc/.xls/.ppt binary) | Not done | Searched as binary (skipped), not parsed |
| RAR/7z/CAB archives | Not done | ZIP-family only |
| Whole-word / case options for content | Done | Same toggles as name search |
| Negative content search (files NOT containing) | Not done | |
| Highlighted preview snippet | Done | Accent wash behind the matched text; archive entry/part named |
| Full-text index of contents | Not done | Content search is on-demand scan (like UltraSearch), not a pre-built content index |

## Results / actions

| Feature | Status | Notes |
| --- | --- | --- |
| Sortable columns (name/folder/size/modified/type) | Done | |
| Open / open containing folder / copy path | Done | Plus StarDrop/QR/shelf/shred right-click actions |
| Export CSV | Done | |
| Export TSV / HTML / JSON | Done | Shift-click Export cycles format |
| Export Excel/PDF/RTF | Not done | CSV/TSV open in Excel; no native xlsx/pdf writer |
| Duplicate finder | Done | `Dupes` toggle or `dup:` / `dup:name` / `dup:date`; grouped by size (+name/date), confirmed by full-file FNV-1a-64 hash; hashing capped at 5,000 files per run with truncated indicator |
| Bulk move/copy/rename of results | Partial | Single-file right-click actions only; no multi-select bulk operations |
| FTP search (UltraFinder) | Not done | |

## Dim inactive windows (new in 4.75.0, not an UltraSearch feature)

Per-window dimming distinct from the `:spotlight` overlay: inactive visible
top-level windows fade to 75% opacity **immediately** when they lose foreground
(default delay 0; `:dimwindows 3s` / `60%` / `off`), restore instantly on
activation, and are fully restored on feature-off and shell exit. Windows that
are already transparent, colour-keyed, fullscreen, cloaked, tool/overlay
windows, shell surfaces, or elevated beyond our reach are never touched.
