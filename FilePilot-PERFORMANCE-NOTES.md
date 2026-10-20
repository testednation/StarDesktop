# File Pilot performance study → applied to StarExplorer

`FilePilot/FPilot.exe` (File Pilot 0.8.5 by Voidstar) is a closed-source binary, so the
notes below come from its PE import table, its embedded shader/string resources and its
config files rather than from source.

## 1. What File Pilot actually does

**It draws the whole UI itself, on the GPU.**

| Evidence | Meaning |
|---|---|
| imports `OPENGL32.dll` (`wglCreateContext`, `SetPixelFormat`, `SwapBuffers`, `glGenTextures`, `glScissor`, `glViewport`, …) and `d3d11.dll` (`D3D11CreateDevice`) + `D3DCOMPILER_47.dll` (`D3DCompile`) | two GPU backends, selectable (`Setting_EnumValueOpenGL` / `Setting_EnumValueDirect3D`, `Setting_VSync`) |
| embedded GLSL **and** HLSL sources (`glShaderSource`, `vs(PS_INPUT input, uint vertexID : SV_VertexID)`, `// Triangle-strip corner order:`, `vertPos = positions[gl_VertexID]`) | rounded rects, borders and dashes are emitted as instanced quads generated from `SV_VertexID` — no vertex buffers, a handful of draw calls for the entire window |
| `DWrite.dll` (`DWriteCreateFactory`), `glBindTexture`/`glTexParameteri` | text is laid out with DirectWrite and drawn from a glyph atlas |
| GDI is used only for `BitBlt`/`CreateDIBSection`/`StretchBlt`/`GetDIBits`/`DrawTextW` | GDI is just the shell-icon/thumbnail **extractor**; the result is uploaded as a texture |
| `Setting_AssetCacheSize` ("maximum memory used for icons, thumbnails, and previews") | bounded texture cache with a user-visible budget |
| `Panel_RenderDirectoryItem` | only the rows on screen are turned into draw calls |

Consequence: its viewport cost scales with *visible pixels*, never with the number of
files, and there is no per-row control, no per-row text copy and no per-row image
handle. That is also why it can animate scroll at 60 fps.

**File system work is bulk, off the UI thread, and cancellable.**

| Evidence | Meaning |
|---|---|
| `NtQueryDirectoryFile` | one syscall returns a whole buffer of directory entries; no `FindFirstFile`/`FindNextFile` round-trip per entry |
| `CreateThreadpool`, `CreateThreadpoolWork`, `SubmitThreadpoolWork`, `SetThreadpoolThreadMinimum` | enumeration/thumbnail work runs on the Windows thread pool |
| `ReadDirectoryChangesW` (+ `'%S' - Initial ReadDirectoryChangesW failed`, `Wake up main thread, read %llu`) | a watcher thread wakes the UI thread when the folder changes, instead of polling |
| `CreateEventW`, `WaitForMultipleObjects`, `GetOverlappedResult`, `CancelIoEx` | overlapped I/O, so work for a folder the user has left is cancelled |
| `%S\Prefetch`, `Prewarm fallback dir with path: '%S', withSubfolders: %lu`, `Tooltip_FolderIndexTime` | directory contents are prefetched/warmed and the enumerate time is exposed as a tooltip |
| strings contain **no** `$MFT`/`USN`/`FSCTL_*` usage | it does *not* index the NTFS MFT; search is a recursive folder walk ("Search in subfolders"), so StarExplorer's Everything-backed search is actually ahead there |

## 2. What StarExplorer did before

A plain (non-virtual) `SysListView32` rebuilt from scratch:

* `ApplyToView()` did `ListView_DeleteAllItems()` and then, per item,
  `ListView_InsertItem()` + **three** `ListView_SetItem()` calls — 4N window messages and
  4N text copies per navigation, on the UI thread, for every row including off-screen ones.
* The same loop called `DecorateFromShell()` (a `SHGetFileInfoW(SHGFI_TYPENAME)` shell
  round-trip) and `IconIndexFor()` (shell icon lookup, or a **GDI+ thumbnail decode for
  every image in the folder**) for **every** item.
* `RefreshView()` polled: `SetTimer(TIMER_AUTOREFRESH, 15000)` re-enumerated the whole
  folder and rebuilt the list every 15 s.
* Directory enumeration used `FindFirstFileW`/`FindNextFileW` with full `WIN32_FIND_DATAW`.

## 3. What was applied here

All of the following are in `src/browse.cpp`, `src/main.cpp` and `src/ui.h`:

1. **Owner-data ("virtual") list view** — `LVS_OWNERDATA` + `LVSICF_NOINVALIDATEALL`.
   The control now stores no rows at all: `ApplyToView()` only publishes the count, and
   `ListViewDispInfo()` (`LVN_GETDISPINFO`) serves text/image/group for the rows the
   control is actually painting. This is the ListView equivalent of File Pilot drawing
   only visible rows. Type-ahead is re-implemented for owner data through
   `LVN_ODFINDITEM` → `FindViewItemByPrefix()`.
2. **Lazy per-row decoration** — icons and thumbnails are resolved inside
   `ListViewDispInfo()` for visible rows only, which is what makes a 300-image folder
   cheap: only the visible thumbnails are decoded.
3. **Per-extension asset caches** (`typeNameCache`, `shellIconCache`) — type name and
   shell icon are functions of the extension, so 10 000 `.txt` files cost one shell
   round-trip instead of 10 000. Extensions whose picture lives in the file itself
   (`.exe`, `.ico`, `.lnk`, `.url`, `.dll`, …) stay per-path; `.lnk`/`.url` type names too.
4. **Bulk enumeration** — `CollectFolder()` now uses
   `FindFirstFileExW(..., FindExInfoBasic, ..., FIND_FIRST_EX_LARGE_FETCH)` (the Win32
   form of File Pilot's bulk `NtQueryDirectoryFile`), with a `FindFirstFileW` fallback.
5. **`ListView_SetItemState(lv, -1, …)` / `SetItemCountEx` / one `RedrawWindow`** replace
   the delete+insert storm, so a rebuild no longer half-paints behind the parent window.
6. **A folder watcher instead of the 15 s poll** (`WatchFolderStart`/`WatchFolderStop`/
   `UpdateFolderWatch` in `src/browse.cpp`). A worker thread owns an overlapped
   `CreateFileW(FILE_LIST_DIRECTORY)` handle and keeps one `ReadDirectoryChangesW`
   outstanding; it posts `WM_APP_DIRCHANGED` to the main window, which coalesces a burst
   into a single refresh 600 ms after the last notification. The old timer survives only
   as the fallback for folders that cannot be watched (virtual folders, network,
   permission failures) and is killed whenever the watcher is live. Search mode stops the
   watcher so results are never clobbered by folder traffic, and `WM_DESTROY` joins the
   thread before the window goes away.

## 4. Measured result

Same machine, same window size, same saved layout; measured with bounded cross-process
`SendMessageTimeout` probes on the live control (`tmp_paint.ps1`, `tmp_clip.ps1`):

| Scenario | Before (build73) | After | |
|---|---|---|---|
| `C:\Windows\System32` (4 245 entries) cold | – | 282 ms | |
| 2 500 `.txt` files, Details, cold | **44 651 ms** (a re-run had not finished after 120 s) | **205–233 ms** | ~200× |
| 2 500 `.txt` files, full refresh — longest UI stall | **4 001 ms** | **4–9 ms** | ~500× |
| 300 × 165 KB PNG, Thumbnails, cold | **21 057 ms** | **294 ms** | ~70× |
| 300 × 165 KB PNG, switching to Thumbnails | **5 241 ms** | **799 ms** | ~6.5× |
| painted output, 300 PNG folder | 877 colours / 19 % non-background | **877 colours / 19 %** | identical |
| Select All → Copy Paths, 2 500 files | (still loading) | **2 500 paths on the clipboard** | works |

Change notification (`tmp_watch.ps1`, `tmp_burst.ps1`, `tmp_storm.ps1`; latency from the
file-system change to the updated list, measured on the live control):

| Scenario | Before (15 s timer) | After (watcher) |
|---|---|---|
| file created in the shown folder, 5-file folder | 14 842 ms | **645 ms** |
| file deleted, 5-file folder | 14 999 ms | **652 ms** |
| file created/deleted, 2 500-file folder | – | **650 / 666 ms** |
| 200 files created in one burst — time to converge | 17 590 ms | **954 ms** |
| same burst — longest UI stall of a probe | **2 708 ms** | **1 ms** |
| `WM_CLOSE` → process gone (watcher joined) | 108 ms | **109 ms** |
| 8 s parked in `System32` (a folder Windows is constantly writing to) | – | 0.38 s CPU, no refresh storm |

The 4 245-entry `System32` list is shown in 282 ms including process start; the
2 500-file folder's *rebuild* cost is now below the noise floor, and the identical
"877 colours / 19 %" figures for old and new on the image folder are the evidence that
the lazy path paints exactly what the eager path painted.

Screen captures of the reimplemented list: `tmp_perf_new_txt_details.png`,
`tmp_perf_new_imgs_thumbs.png`, `tmp_perf_old_imgs_thumbs.png`.

## 5. What File Pilot does that is *not* applied (and why)

* **GPU rendering of the whole window.** This is where its last 10× lives, but it means
  replacing ~8 000 lines of GDI/comctl32 chrome with a D3D11 or OpenGL renderer, glyph
  atlas and input layer. It is a rewrite, not a patch; a bounded first step would be to
  keep the ListView for rows and composite the painted chrome through one cached DIB per
  frame.
* **`NtQueryDirectoryFile` directly.** `FindFirstFileExW` with large fetch gets most of
  the win without hand-parsing `FILE_ID_BOTH_DIR_INFORMATION`.
* **Thread-pool enumeration/thumbnails + `CancelIoEx`.** Still on the UI thread here. The
  `g.searchSeq` pattern already used for Everything results is the template; thumbnails
  are the next obvious candidate because a cold cache still decodes on the UI thread.
* **Watching subfolders** (`bWatchSubtree`). Deliberately left off: watching a whole tree
  from a single handle would refresh on activity anywhere below it, and the tree in the
  navigation pane is not live either.

## 6. Verification notes / limitations

* Everything above was compiled with the project's own flags (`/std:c++17 /W3 /EHsc /O2
  /utf-8`, UNICODE) — clean, no warnings — and linked against the same libraries as
  `build.bat`. The binaries used for the measurements are `bin/StarExplorer_perf1.exe`
  (list work) and `bin/StarExplorer_perf2.exe` (watcher); `cmd.exe` cannot be launched
  from the agent sandbox, so `build.bat` was replicated by hand rather than run. Run
  `build.bat` to produce a properly version-stamped build.
* Behaviour checked on the live app: item counts, painted pixels, per-row click
  selection, Select-All → `SelectedItems()` → clipboard, folder navigation, view switching,
  process survival. The measured crash reports in the Windows event log during the study
  came from the *test harness* passing a local pointer to `LVM_SETITEMSTATE`/
  `LVM_GETITEMRECT` across processes, not from the app.
* Not yet verified interactively: rename (F2/label editing), checkbox state, group
  headers in the grouped views, and keyboard type-ahead, since those need real input
  driving; owner data keeps native support for all of them, but they deserve a manual pass.
* Watcher paths that were reasoned about but not exercised end-to-end: the polling
  **fallback** (needs a folder that refuses `FILE_LIST_DIRECTORY`), the **search-mode**
  stop (the Everything service is not running on this machine, so a live search could not
  be driven), and **watcher restart** after the watched folder is deleted or renamed away.
  Two behaviours are deliberate and worth knowing: a folder that is being written to
  continuously postpones its refresh until 600 ms after the writes stop, and a change made
  *while a refresh is already running* is folded into the next one.
* The harness switched the saved view layout while measuring thumbnails and restored
  "Details" afterwards.
