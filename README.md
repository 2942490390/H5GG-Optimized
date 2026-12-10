# H5GG (Studio UI v15 · Optimized · gglua · Host Lua Bridge)

**Discuss in [Discord](https://discord.gg/FAs4MH7HMc) or [iosgods.com](https://iosgods.com/forum/595-h5gg-igamegod/)**

An iOS Mod Engine — this fork replaces the original single-UIWebView floating window with a **native,
liquid-glass, adaptive 7-tab workbench**, adds a **memory viewer**, **address favorites**, a
**reverse pointer-chain scanner**, multi-select batch editing, an optimized memory engine, a full
Android GameGuardian-compatible Lua API (`gglua`), `hookLua`, and a **host Lua bridge** reproducing
the Lua-executor technique found in reverse-engineered distribution dylibs.

> Base: official [H5GG/H5GG](https://github.com/H5GG/H5GG) v7.9 · Package version: `16.1.0-studio`

## Download

Latest: **[v16.1.0-studio](https://github.com/2942490390/H5GG-Optimized/releases/tag/v16.1.0-studio)**

| File | Size | Note |
|---|---|---|
| [`com.test.h5gg.optimized_16.1.0-studio_iphoneos-arm.deb`](https://github.com/2942490390/H5GG-Optimized/releases/download/v16.1.0-studio/com.test.h5gg.optimized_16.1.0-studio_iphoneos-arm.deb) | ~852 KB | jailbreak — `dpkg -i`, then respring |
| [`H5GG.dylib`](https://github.com/2942490390/H5GG-Optimized/releases/download/v16.1.0-studio/H5GG.dylib) | 4.3 MB | drop-in to `/usr/lib/H5GG.dylib` (arm64, ldid-signed) |
| [`TrollStore_H5GG_16.1.0.tipa`](https://github.com/2942490390/H5GG-Optimized/releases/download/v16.1.0-studio/TrollStore_H5GG_16.1.0.tipa) | 2.1 MB | TrollStore / 巨魔 — rebuilt from this dylib |
| [`H5GG-Optimized-source.zip`](https://github.com/2942490390/H5GG-Optimized/releases/download/v16.1.0-studio/H5GG-Optimized-source.zip) | ~26 MB | complete source tree |

MD5 / SHA-256 in `CHECKSUMS-16.1.0.txt` · API parity & internals: **[GG-LUA-API.md](GG-LUA-API.md)** · fix analysis: **[FIXES-16.1.md](FIXES-16.1.md)**

## What's new in v16.1

- **Fixed "no reaction in-game / floating window won't open" for the jailbreak deb.** The deb shipped only `/usr/lib/H5GG.dylib` with **no injection plist** in `/Library/MobileSubstrate/DynamicLibraries/`, so Substrate never injected the dylib into the game — uninstall+reinstall made it worse by deleting any previously manual plist. The deb now installs dylib + plist together, with the Filter precisely targeting 光遇 (`com.netease.sky` / `com.tgc.sky` / `com.tgc.sky.ios`) instead of the unsafe wildcard `com.apple.UIKit` (which Tweak.mm's return-logic would suppress).
- See [FIXES-16.1.md](FIXES-16.1.md). If it still doesn't appear, the report explains the two pieces of device info needed to pin down your exact injection setup.

## What's new in v16.0 (superseded by v16.1)

- **Fixed "init hangs/crashes" on 0.16.9 — RVA was never the problem.** All 5 core functions verified as unique signature hits matching the profile. Three real causes: (1) v15.9's `auto-relocated` scanned every image's `__text` synchronously on the main thread — removed; execution only needs 5 core functions obtained by the single-pass, bounds-checked signature healer. (2) `@catch` cannot trap EXC_BAD_ACCESS — a fake lua_State would crash the process; disassembly of `lua_version` pins `global_State->version` at **+0xF8** pointing to 502.0, so state validation now requires version≈502 + mainthread back-reference, making fake states virtually impossible. (3) Scan budget cut 1.5GB → 384MB to stop memory-bandwidth starvation.

See [FIXES-16.1.md](FIXES-16.1.md) for full evidence.

## What's new in v15.9 (superseded by v16.0)

- **Fixed the init crash from v15.8 — root cause was NOT wrong RVAs.** All 8 addresses passed four independent verification methods. The crash came from the profile fallback using a loose 4-feature gettop check: when the device's game build mismatched the profile, unrelated code was misidentified as gettop and a whole wrong RVA set was applied, so the post-init self-test called a wild pointer.
- **Strict 28-byte gettop signature** (uniquely matches both old and new binaries) replaced the loose check, and **dual-profile fallback** now binds each gettop offset to its matching profile — version and addresses can no longer mismatch.
- **Cross-version anchor self-healing (`auto-relocated`)**: when both profiles fail, scan `__text` for the unique gettop hit and rebuild the whole API set by fixed relative offsets, so even a brand-new game version self-adapts instead of crashing.

See [FIXES-16.1.md](FIXES-16.1.md) for the full root-cause analysis.

## What's new in v15.8 (superseded by v15.9)

- **All Lua RVA re-computed for a newer game binary.** The supplied `Sky-iOS-Gold` (MD5 `e5b17b9b…`) is a different build: the Lua function family shifted by **+0x84704** and the 502.0 version anchor moved from `0x3C713B8` to `0x3D44D08`. All 8 API addresses were updated and cross-verified three independent ways (unique machine-code signature hits, uniform-delta derivation, and in-game call-site argument inspection).
- **No single-delta shortcut.** The version anchor's delta (`0xD3950`) differs from the function family's (`0x84704`), proving interspersed data — so the anchor was measured independently rather than shifted with the rest.
- **Self-healing retained.** Signature-based relocation, the game-singleton direct chain, execution self-test, and the Lua bootstrap chain all remain; 5 core functions still auto-relocate on future version drift.

See [FIXES-16.1.md](FIXES-16.1.md) for the full disassembly evidence.

## What's new in v15.7 (superseded by v15.8)

- **Root cause of "everything unusable" on 0.16.8: the game-singleton direct chain was gated to 0.16.2 only.** Disassembly of the 0.16.8 main binary (`Sky-iOS-Gold`) proves the singleton slot (`0x55CFB50`) and the in-instance lua_State field (`0x7CF8`) are **identical** to 0.16.2 — only the Lua function family shifted +0xF510 and the version anchor changed. v15.3–v15.6 hard-gated the direct chain behind `versionRVA == 0x3B931F8`, so 0.16.8 never took it and fell back to a 1.5GB heap scan full of false positives. That is exactly why a stock dylib worked while this bridge did not.
- **Direct chain restored and made version-independent.** Injection mode now always attempts `[[base+0x55CFB50] + 0x7CF8]` first, including the pure-signature `auto` path users actually call. The hit is still verified by `pcall(type, game) == table` before binding, so a bogus singleton cannot slip through. `diag` now reports `direct=0x...`.
- See [FIXES-16.1.md](FIXES-16.1.md) for the full evidence chain.

## What's new in v15.6 (superseded by v15.7)

- **The real reason "everything is unusable" — the bridge was hostage to 12 function pointers.** 15.2–15.5 kept chasing RVAs, but all eight 0.16.8 addresses were re-verified correct by disassembly. What actually broke: signature self-healing can only recover **5** functions (`gettop`/`settop`/`tolstring`/`loadstring`/`pcallk`), while `getGlobal` and `callFunction` hard-required `getglobal`/`type`/`push*`. Result: scripts ran, but every read returned `null` and every call returned "not ready".
- **Execute chain reduced to 5 functions — the rest is synthesised in Lua.** `getGlobal` now runs `local v=name; ... return tostring(v)`; `callFunction` runs `pcall(f, args...)` with host-side argument serialisation (`BOOL`→`true/false`, numbers `%.17g` with `nan/inf` clamped, strings in `[==[ ]==]`, `NSNull`→`nil`). Missing `getglobal`/`push*` no longer matters; when present, the native fast path is still used.
- **Coroutines normalised to the main state via a three-way self-consistency check.** `lua_pushthread` disassembly pins `global_State->mainthread` at **+0xF0**, giving `L →(+0x18) g →(+0xF0) mt` with `mt →(+0x18) g` and `mt.tt==8`. Anything failing that is a fake object; anything passing resolves to the real main state regardless of which coroutine the scan found. No RVA involved.
- **Bind only after actually running something.** Each candidate executes `pcall(type, game)` on the game thread: `table` → confirmed main state; `nil` (pre-scene) → still bound with an honest warning; failure → next candidate. `validateCurrentState` uses the same test instead of silently passing.
- **Honest metrics + chain diagnostics.** The old `核心 2/7 · 函数 2/12` made working builds look broken. The header now reads `能力 3/3（执行✓ 读全局✓ 调用✓）`, and a `diag` line exposes `hdr` / `__text` range / per-signature hit counts / final mask, plus a `state 自检` line per candidate — one screenshot is enough to tell "locate failed" from "scan failed" from "execute failed".

See [FIXES-16.1.md](FIXES-16.1.md) for the full disassembly evidence and the three root causes.


## What's new in v15.5 (superseded by v15.6)

- **Signature-offset sign bug fixed — the reason v15.4 reported "2/12 functions"**: a single `entryDelta` field was consumed by two code paths with opposite conventions (`entry + delta` when validating, `hit + delta` when scanning). Measured on 0.16.8, `settop`'s signature starts at entry **+4** and `tolstring`'s at **+0x10**, yet the table said `-4` / `-16`. Only the two zero-offset entries (`gettop`, `pcallk`) could ever pass — exactly the "core 2/7" in the report. Replaced with a one-way `sigOffset` (always ≥ 0).
- **No more collateral wipe**: a failed `settop` check used to null out `loadstring` / `getglobal` / `type` "by association". Every function is now verified independently and failure only voids itself; the signature scan runs unconditionally and **overrides** any profile RVA when it hits exactly once.
- **`lua_State` detection rewritten**: v15.4 read `+0x50` as `int stackSize`, but disassembly shows 0.16.8 keeps the upstream 5.2 layout (`top`+0x10, `l_G`+0x18, `ci`+0x20) and `+0x50` is the `twups` **pointer**. Comparing a pointer's low 32 bits against `20..1M` rejected every real state → scan returned 0. New checks use only verified fields: `tt==8`, `ci->func ∈ (0, top]`, `global->l_registry → Table(tt==5)`.
- **Scan budget 9.6 MB → 1.5 GB**: 1 MB chunked reads plus in-buffer prescan, so the whole heap is covered in about a hundred milliseconds instead of probing 600k addresses one by one.
- **Auto-scan after init**: no more manual 「初始化 → 扫描 → 设置State → 验证」 sequence; binding happens automatically when a candidate is found.
- **Never fall back to the UI thread**: if the game's `MainThread` runloop can't be resolved, validation passes on structure instead of calling the host `lua_State` from the wrong thread (the v15.3 crash).
- **Diagnostics**: `luaBridgeStatus().functions` exposes every resolved address.

Verified against the real 0.16.8 binary (79.8 MB, `__text` 60 MB): all five signatures hit exactly once and the back-computed entries match the profile byte-for-byte.


## What's new in v15.3

- **Lua bridge hook crash fixed (root cause)**: corrected `lua_State` probe `tt` offset (+0 → +8), added the authentic Sky 0.16.2 profile (`0x02BE...` RVAs) with signature-validated auto-detection, and moved all Lua calls onto the game's `MainThread` CFRunLoop (was wrongly using the UI thread → stack corruption/crash). State validation now verifies `stackLast`, `mainThread` self-reference and `version == 502.0`; core functions align 7/7.
- **Pure full-screen HTML window**: running HTML now shows only the HTML page — no native back pill / title / close button / floating ball (original H5GG behavior). Exit via `h5gg.closeRunner()` / `__h5gg_close()` or an invisible long-press; no overlay.

## What's new in v15.2

- Scrollable bridge candidate sheet; fixed deep/light/system theme detection + spring-animated liquid-glass tab; nearby-search remembers only its own last input; animated memory jump; native device file picker for .js/.html; async prompt fixes online-URL dialog freeze/crash; full-window HTML with long-press float-ball return.

## What's new in v15.1

- **lua_State 地址可见化**：「扫描状态」现在列出全部候选地址并自动选用首个，多候选可点按切换（`luaBridgeStatus().candidateList`）。

## What's new in v15

| # | Change | Detail |
|---|---|---|
| 1 | **Bridge init failure fixed (Sky/stripped games)** | Disassembled the uploaded 79MB `Sky-iOS-Gold` arm64 Mach-O: Lua 5.2 is statically linked and **stripped** (no `lua_*` symbols), so dlsym/symtab found 0 functions. Old hardcoded RVAs pointed into FMOD code. Verified the `sky-7.9` profile offsets really are `lua_gettop/settop/type/getglobal` by instruction prologue. v15 adds a **signature-validated profile fallback**: only applies offsets after disassembling the candidate and confirming the Lua API prologue — no v11-style jump-to-random-function crash. |
| 2 | **VansonMod-style native colors** | `H5GGTheme` rebuilt on iOS system colors (`systemBlue` accent, `systemOrange` values, dynamic grouped backgrounds / labels), matching `NmrodZ/VansonMod-MiMo-AI`. |
| 3 | **Liquid Glass lag / page freeze fixed** | `UIVisualEffect` cached process-wide (was rebuilt on every refresh); aurora background cut from 4 animated radial gradients to 1 static gradient; switched to lighter `systemThinMaterial`. |
| 4 | **Unbounded memory browser** | Row count 22 → 512 with infinite paging (to 20000); no more "only a few dozen addresses". |
| 5 | **Tap address = edit value (all types)** | Tapping an address now opens an edit dialog with every type (was jumping to that address). "Goto address" moved to the long-press menu. |
| 6 | **Console error fixed** | Host-mode detection no longer relies on the global `gLuaConsole` (embedded console isn't it); runs through the bridge directly. |
| 7 | **Float ball rewritten + leak fix** | Timer uses `__weak` capture (was a retain cycle → ball never released); `dealloc` invalidates timer; long-press returns to the main UI and fully closes the HTML runner (clears JSContext closures). |
| 8 | **Kept** | v14 nearby-search fix, script input, multi-type live values, compact UI, Sky event templates; v13 gglua/GG parity and TrollStore tipa. |

## What's new in v14

| # | Change | Detail |
|---|---|---|
| 1 | **Nearby search cross-type chaining fixed** | `ScanMatches` subtracted the target region base (remote address space) from a local `RegionAccessor` pointer → garbage slides → the 1st nearby produced wrong addresses, so the 2nd nearby searched around garbage and found nothing. Now slides are region-relative (`posBuffer + (p - buffer)`). i32 → F32 → I64 chains work. |
| 2 | **Script editor input restored** | The injected CSS disabled `-webkit-user-select` / `-webkit-touch-callout` globally (including `textarea`), and all long-press gestures were disabled — no focus, no caret. Inputs now opt back in, internal long-press restored, plus a native `focusScriptEditor` hook. |
| 3 | **Crash hardening** | `setAction` / `injectJS` now marshal JSContext writes to the main thread with `@synchronized` + `@try`; `webViewDidFinishLoad` gained a KVC context fallback and exception guards. |
| 4 | **Memory viewer type selection** | Default is I32 only; any type (including I32) can be deselected; removing the primary auto-promotes another and updates step. No forced I32 column. |
| 5 | **Compact UI** | Smaller fonts (11.5→10.5), chips, cells and row heights (44→36 / 54→42). Dark/light contrast still WCAG-computed. |
| 6 | **Sky event templates** | `H5GGEventCatalog.h` holds 25 common events from `lua事件详细.md` (1337 total) with parameter defaults; the bridge page's 事件模板 button now opens a picker that generates editable Lua. |
| 7 | **UIWebView→WKWebView analysis** | Cloned and analysed `KanapoXY/h5gg-ios27`: weak message proxy, `prompt()` sync bridge on a serial engine queue, `loadFileURL` scoping, touch-action fix. Its thread/input fixes were absorbed while keeping the stable JSContext-direct-inject architecture. |

## What's new in v13

| # | Change | Detail |
|---|---|---|
| 1 | **gglua ≈ GameGuardian API** | `searchNumber` / `refineNumber` / `searchAddress` / `refineAddress` / `startFuzzy` / `searchFuzzy` / `searchPointer` all take the **exact Android argument order** `(text, type, encrypted, sign, from, to, limit)`. `getResults` gained all 9 parameters (address/value range, type, fractional) and now reports the **real type** instead of a hard-coded DWORD |
| 2 | **Dead APIs made real** | `addListItems` / `getListItems` / `removeListItems` / `loadList` / `saveList` used to `return true` and do nothing; `loadResults` was an alias of `getResults`; `saveVariable` / `loadVariable` were stubs; `isVisible` always said true; `processPause/Resume/Toggle` lied. All of them now have real storage / real `task_suspend` / real serialization |
| 3 | **New in gg** | `refineNumber`, `searchPointer`, `clearList`, `allocatePage`, `bytes`, `require`, `disasm` (graceful nil), `getActiveTab`, `showUiButton` / `hideUiButton` / `isClickedUiButton`, plus `LOAD_*` `SAVE_*` `FREEZE_*` `PROT_*` `POINTER_*` `DUMP_*` `TAB_*` `ASM_*` `EXT_*` constants |
| 4 | **`JJSetResults`** | Load an address list back into the engine (used by `loadResults`, fuzzy and pointer search). Sorts addresses, groups them by region, so 100k items cost a dozen `mach_vm_region` calls instead of 100k |
| 5 | **Native Liquid Glass tab bar** | iOS 26 uses the real `UIGlassEffect` (interactive, refracts the game behind it); iOS 13–25 falls back to `systemUltraThinMaterial` + specular band + 0.8 pt rim. The fallback is now **theme-aware** — light mode used to get a dark blur |
| 6 | **Glass that can actually be seen** | The tab bar fill alpha is 0.42 instead of the 90 % panel fill, so blur/refraction is visible; everything else stays opaque for text contrast |
| 7 | **Host-state validation** | Learned from the Sky injection source: `probeStateLayout:` checks `tt == LUA_TTHREAD`, `stackSize`, `stack ≤ top ≤ stackLast` and `global` readability before touching a foreign `lua_State` |
| 8 | **TrollStore delivery fixed** | The `.tipa` shipped in `appstand/packages/` was the **upstream 7.9 app**, so installing it silently downgraded everything. `build_trollstore.sh` now rebuilds the app around the current dylib, re-signs it with `app.entitlements` and bumps `CFBundleShortVersionString` |

## What's new in v12## What's new in v12

Full root-cause write-up: **[FIXES-12.0.md](FIXES-12.0.md)**

| # | Change | Detail |
|---|---|---|
| 1 | **Bridge-page crash fixed (WebThread → UIKit)** | `h5gg.openHTML()` runs on **WebThread**, not the main thread. `ensureContainer` was allocating `UIView` / `UIWebView` and touching `UIWindow` there → `EXC_BAD_ACCESS`. Every public entry (`runHTML:` / `runURL:` / `runJavaScript:` / `close`) now marshals to the main queue with `dispatch_async` only — a `dispatch_sync` would deadlock against `stringByEvaluatingJavaScriptFromString:` |
| 2 | **Bridge init crash fixed (LC_SYMTAB out of range)** | `symoff` / `stroff` are **file offsets**; on a dyld shared-cache image `hdr + symoff` has no mapping. New `H5GGIsReadableRange()` walks `mach_vm_region` page by page before any dereference, plus `nsyms ≤ 800000`, `symoff ≥ 0x1000`, system-library skip list, and a one-shot `_symtabDone` cache |
| 3 | **Script page crash fixed (Lua thread + ABI)** | `lua_State` is single-threaded: `executeCode` / `callFunction` / `getGlobal` now run via `H5GGRunOnMainSync` (4 s guard) inside `@synchronized`, and `lua_pcall` vs `lua_pcallk` is dispatched by version. The `sky-7.9` hard-coded offset fallback is gone — a wrong offset jumps into a random function |
| 4 | **Nearby search works more than once** | v11 deleted the old result set **before** checking `newCount == 0`, so a 0-hit search "rolled back" to an empty list and every later attempt said *list is empty*. Now a candidate result is built alongside the old one and only swapped in on success; 0 hits keep the previous set intact — retry with another type or a bigger range as often as you want |
| 5 | **Nearby search window merge** | Overlapping windows used to `continue`, dropping the address entirely (holes in the hit set). Now `lo = max(lo, lastEnd)` merges the overlap instead of skipping it |
| 6 | **Nearby search leak** | Old `result_region`s were unlinked (`= NULL`) and never freed; one nearby search leaked a whole result set. Unified `dropRegion()` on both the success and rollback paths |
| 7 | **Search stutter / crash** | Scans run on a serial queue (main thread only updates UI), `clearResults` no longer `delete`s the engine object (background scans held a dangling `this`), and `mach_vm_region`'s in/out `count` / `object` are re-initialised **inside** the loop — previously only the first region was ever scanned |
| 8 | **Contrast in both themes** | Glass now has a real `fillLayer` (dark `#0E1119` @90%, light `#FCFCFC` @94%) so background brightness cannot bleed through; `H5GGAdaptiveText` picks white or black by **WCAG contrast ratio** against that fill. Light theme's `text2` / accent / danger are darkened one step |
| 9 | **Memory viewer: multi-type live values** | Tick up to 4 type chips and every address row shows all of them (`i32 100   f32 1.4`) on a second sub-line, refreshed once per second and paused while scrolling. Long-press a chip → becomes the primary type and snaps the step (i8→1, i16→2, i32/f32→4, i64/f64→8) |
| 10 | **Pointer chains: module + base + offset** | Results read `UnityFramework   基址 0x104ABC000` / `+0x1F2A4  深度 3  槽位 0x104ABD0A0`. Module base comes from the real dyld image (`base` = Mach-O header), not a region start |
| 11 | **Theme switch rebuilds the panel** | Colours are baked into `CGColor` at creation, so tinting alone did nothing. `reloadForTheme` → `H5GGReinstallNativeUI` rebuilds while keeping the panel frame and the active tab |
| 12 | **Smaller fixes** | Script page no longer sits under the tab bar (`H5GGTabReserve`); Lua console no longer prints the previous `lastError` on success; bridge page shows `st[@"error"]` instead of failing silently; `gg.VERSION` / `gg_version()` / package name / UI all read `H5GG_VERSION_STR` |

## What's new in v11

| # | Change | Detail |
|---|---|---|
| 1 | **Readability pass** | Root cause: the ultra-thin material had **no darkening layer**, so a bright game scene passed straight through and white text lost contrast. v11 adds a 0.44/0.30 black scrim inside the glass tint, raises `text2` to 80% white, and makes page cards 80% opaque. Console output gets a 0.58 black bed |
| 2 | **Lua 5.1 / 5.2 / 5.3 selector** | Sky uses Lua **5.2**. v11 lets you pick the version explicitly; 5.1 has no `lua_pcallk` and uses a 4-arg `lua_pcall`, so the call convention is now version-aware |
| 3 | **Symbol resolution via LC_SYMTAB** | `dlsym` only sees exported symbols; Sky's Lua is statically linked. New `discoverFunctionsViaSymtab` walks every loaded image's `nlist` table, so an unstripped (but unexported) `lua_*` still resolves. Bridge page now reports `resolved/12 · source · version` and the missing-function list |
| 4 | **Nearby search takes value + type** | New bottom sheet with three fields: target value, numeric type (10 chips), hex range. Previously only the range was asked and value/type were silently taken from the search bar |
| 5 | **Search runs off the main thread** | Full-memory scans were synchronous on the main thread → watchdog kills ("卡死/闪退"). Now a serial queue owns scanning, entry buttons disable while busy, and the result table refreshes on completion |
| 6 | **Nearby-search runaway loop fixed** | `JJNearBySearch` pushed into `scratch` while iterating it; since `oldSlide == hit` self-matches, the vector grew without bound. Hits are now frozen, matches go to a separate vector, and lookup is a binary search (O(N log M) instead of O(N·M)) |
| 7 | **HTML / JS / URL runner** | Restores the original H5GG capability. `h5gg.openHTML/openJS/openURL` plus a "页面" panel in the IDE (paste HTML, pick a file from Documents, run editor JS, open a URL). The runner replaces the whole floating window and injects `h5gg` through a real `JSContext` |
| 8 | **Leak-safe return path** | Return via the `← H5GG` capsule, a 1.5 s long-press anywhere, or a long-press on the floating icon. Teardown clears `ctx["h5gg"]`, loads a blank page, nils the context, and drops the delegate — see [FIXES-11.0.md](FIXES-11.0.md) §7 |
| 9 | **`gg.version()` fix** | The built-in Lua exposed `gg.VERSION` (string constant) but no `gg.version` function, so `gg.version()` raised *attempt to call a nil value*. Both `gg.version()` and `gg.getVersion()` now exist |
| 10 | **Memory viewer multi-type** | Tap extra type chips to stack up to 4 readings per row (`i32 100 · f32 1.4 · u64 …`); long-press a chip to make it the primary type, which also snaps the step width (i8→1, i16→2, i32/f32→4, i64/f64→8) |
| 11 | **Pointer chain format** | Results now read `Module  0xBASE` on the first line and `+0xOFFSET → 0xPTR +0x… → target` on the second, i.e. module name + base address + offset pointer |
| 12 | **IDE overlay fix** | The template/page sheets had no working scrim (fixed-position overlay was not composited, and `scrim` sat under `.app`), so panels looked pasted on top of the editor. Now `body.dim .app{filter:brightness(.45)}` dims the content and sheets are capped at 72% height with a grab handle |

## What's new in v10

| # | Feature | Detail |
|---|---|---|
| 1 | **Memory viewer tab** (`内存`) | 12 types (i8/i16/i32/i64/f32/f64 · u8/u16/u32/u64 · STR · HEX), step ±1/±2/±4/±8, jump-to-address, page up/down by tapping a row, live secondary readings (`i32` / `f32`), module+offset annotation, Hex dump sheet |
| 2 | **Address favorites page** | Star any address from search / memory / menu, give it an **alias**, filter by **alias / address / current value / type**, batch refresh values, persisted in `NSUserDefaults` |
| 3 | **Multi-select on search results** | Checkbox per row, **select all / invert / clear**, **batch write** (selected or all-with-confirm), **batch favorite** |
| 4 | **Long-press actions everywhere** | Search rows, favorites, memory rows: *jump to address · favorite / unfavorite · **reverse pointer chain** · write value · copy address · rename alias · delete* |
| 5 | **Reverse pointer-chain scanner** | BFS over writable memory (64-byte bucket hash, 8-byte aligned), depth 1–4, offset window 0x100–0x4000, per-level progress, results shown as `[module+off] +0x.. → … → target`, tap to jump to the static base, long-press to copy |
| 6 | **Liquid glass actually visible** | Root cause of the v9 "flat panel": opaque panel + opaque page cards = nothing to refract, plus `systemThinMaterialDark` (nearly opaque) on a dark base. v10 adds an **aurora backdrop**, translucent page cards, `systemUltraThinMaterialDark`, accent tint gradient, specular top band, 0.8 pt rim and a floating pill — content scrolls **under** the bar |
| 7 | **New script IDE page** | The original H5GG `Index.html` menu is replaced by a purpose-built **H5GG Studio** page: Lua/JS switch, line-numbered editor, tab & ⌘/Ctrl+Enter, output console with live `print` capture (`h5gg.pollLuaOutput`), script library (read/write files), templates, API cheat-sheet; CSS grid adapts portrait/landscape |
| 8 | **Bridge page feedback fix** | Every button now reports its result (toast + timestamped log) and checks the preconditions; previously a failing `luaBridgeInit` returned `NO` silently, so it looked "unresponsive" |
| 9 | **Console layout fix** | `H5GGLuaConsoleView` was created with `CGRectZero` while its initializer computed every subview frame from `self.frame.size` → negative widths / zero height (blank black panel). v10 lays out in `layoutSubviews`, adds an `embedded` mode and compact toolbar |
| 10 | **Nearby-search type fix** | `JJNearBySearch` wrote the **previous** `lastNumberType` into surviving results (`hasType ? lastNumberType : lastNumberType`), so values were re-read with the wrong type. It now records the type passed to the call and syncs `lastNumberType` |
| 11 | **Performance** | Batch `readRows` (one bridge call per screen instead of per cell), cached module table (2 s TTL), `unordered_map` pointer buckets, 1000-row display cap, no per-row `dyld` parsing |

Search still supports **新搜索 / 改善 / 邻近 / 联合 / STR** with all types, plus global range and float
tolerance in Settings.

Full root-cause write-ups: [FIXES-10.0.md](FIXES-10.0.md) · UI details: [UI-DESIGN.md](UI-DESIGN.md) ·
API: [API-Reference.md](API-Reference.md) · Engine: [ANALYSIS.md](ANALYSIS.md)

---

## Native UI — 7-tab adaptive workbench

| Tab | Purpose |
|---|---|
| **主页 Home** | Engine status, PID, result count, range, quick actions (search / memory / favorites / pointer chain / console / IDE) |
| **搜索 Search** | Process picker, 11 type chips, value/range field, new/refine/nearby/group search, **results ⇄ favorites** segmented page, checkbox multi-select, batch write |
| **内存 Memory** | **Multi-type live readings** (up to 4 chips per row), type × step × jump, 22-row window with ±offset highlight, module+offset, Hex sheet, star |
| **脚本 Script** | New **H5GG Studio** IDE (Lua/JS, script library, templates, console) |
| **桥接 Bridge** | Host Lua bridge with per-action result log |
| **控制台 Console** | Embedded native Lua console (gg.* / host Lua), `print` capture |
| **设置 Settings** | Search range, float tolerance, theme, scale, fullscreen, follow-orientation, clear favorites, about |

- **Portrait**: floating bottom capsule (46 pt) with 7 items; **landscape**: left vertical glass rail (52 pt) — no bottom bar stealing the short landscape height.
- **Glass recipe**: `H5GGAuroraView` (4 radial color blobs on a dark gradient) → page cards at 62 % alpha → `UIVisualEffectView(ultraThinMaterialDark)` (or `UIGlassEffect` on iOS 26+) → accent/cyan tint gradient → specular band → 0.8 pt rim + shadow.
- **Panel**: drag by the header, `─ / ▢ / ✕`, scale slider, fullscreen, `setWindowScale` / `setWindowFullscreen` from JS.

---

## Memory tools in detail

### Favorites

Long-press any address → **收藏地址**, optionally name it (`生命值`, `金币`…). The favorites page
(in the Search tab, segmented control) shows alias, address, type, module offset and the **live value**;
the filter box matches alias, address, value and type in one pass.

### Pointer chain

```
UnityFramework   基址 0x104ABC000
+0x1F2A4   深度 3   槽位 0x104ABD0A0
+0x1F2A4 → 0x16F2A3B40 +0x10 → 0x16F2A3C00 +0x0 → 0x16BCDFA20
```

The scanner walks **outwards**: level 1 finds 8-byte values within `target - offset … target`;
level 2 finds pointers to those slots, and so on. Only writable regions are scanned, addresses are
8-byte aligned, and matching uses a 64-byte bucket hash so each level is a single pass. A chain is
reported only when its outermost slot lies inside a loaded image (static base); the first line gives
the **dynamically resolved module name and its Mach-O base**, the second the module-relative offset,
chain depth, pointer-slot address and the full hop list.

---

---

## Host Lua executor — reverse-engineered principle

The archived `Lua.dylib` / `lua 事件.dylib` (arm64 Mach-O) **do not embed a Lua VM**. Instead they dynamically locate the game's own `lua_State` and call its Lua C API. This fork reproduces that mechanism generically:

| Principle | Evidence from disassembly | H5GG implementation |
|---|---|---|
| Resolve host Lua C API | `PrepareLuaBridge()` → `SkyExecutableHeader()` + hardcoded offsets for `lua_gettop / settop / getglobal / tolstring / loadstring / pcallk` | `useProfile("sky-7.9")` + `setOffsets(dict)` + `dlsym` auto-discovery |
| Locate game `lua_State` | `FindLuaMainState()` + `ValidateLuaMainState()` — 8-byte alignment, `common.tt==8` (`LUA_TTHREAD`), stack pointer ordering, memory protection, `lua_getglobal(L,"game")` | `scanForLuaStates()` + `setLuaState()` + `validateCurrentState()` |
| Execute script | `ExecuteLuaProgram()` — `gettop → loadstring → pcallk → tolstring(error) → settop` | `executeCode()` (sync) / `executeCodeAsync()` (async) |
| Event helpers | Embedded `kSkyLuaHelpers`: `StartEvent` / `StopEvent` / `SetEventColor` | `installHelpers()` / `startEvent()` + generalized helper script |

> **Note:** direct `lua_*` calls require H5GG to be injected into the target game process (same address space). Cross-process mode supports memory probing only. The `sky-7.9` offsets were recovered from the archived dylib and must be updated via `luaBridgeSetOffsets` after game updates.

### Quick example (JavaScript)

```javascript
h5gg.luaBridgeInit('sky-7.9');
h5gg.luaBridgeDlsym();
h5gg.luaBridgeScan(16);
h5gg.luaBridgeValidate();
var err = h5gg.luaBridgeExec("print('hp=' .. tostring(game:getHP()))");
if (err) console.log('error: ' + err);
h5gg.luaBridgeInstallHelpers();
h5gg.luaBridgeStartEvent('AvatarChargeEnergy');
```

### Quick example (Lua / gglua)

```lua
gg.hostLuaInit('sky-7.9')
gg.hostLuaScan(16)
if gg.hostLuaValidate() then
    local err = gg.hostLuaExec("print('in game lua!')")
    gg.hostLuaInstallHelpers()
    gg.hostLuaStartEvent('AvatarChargeEnergy')
end
```

---

## APIs at a glance

- **JavaScript** (`h5gg.*`): 27 original methods + batch read/write, hookLua, Lua execution, **13 `luaBridge*` methods** (`luaBridgeInit / Scan / SetState / Exec / ExecAsync / Call / GetGlobal / Validate / Status / InstallHelpers / StartEvent / Dlsym / SetOffsets`), **6 window-layout methods** (`setWindowScale / setWindowFullscreen / setWindowSize / getWindowRect / resetWindow` + global aliases), and **3 native Lua console methods** (`showLuaConsole / hideLuaConsole / luaConsoleExec`).
- **Lua** (`gg.*`): 59 registered functions/constants + **11 `hostLua*` functions** (`hostLuaInit / Scan / SetState / Exec / Call / GetGlobal / Validate / Status / InstallHelpers / StartEvent / Dlsym`).
- **Native Lua debug console** (in dylib): draggable input+output window, dual mode (embedded `gg.*` engine / host game Lua), live `print` capture, error highlighting — open with `h5gg.showLuaConsole()`.

See [API-Reference.md](API-Reference.md) for full signatures, constants, and caveats.

### Defensive calls — bad arguments never crash your script

All bridge entry points treat JS/Lua arguments as **untrusted input**. A shared guard layer
(`LuaBridge.mm`) plus opt-arg handling (`gglua.mm`) turn malformed input into predictable
results instead of `EXC_BAD_ACCESS` / `unrecognized selector` / Lua `error()` aborts:

| Bad input | Old behavior | New behavior |
|---|---|---|
| `luaBridgeSetState(null)` | `strtoull(NULL)` → crash | returns `false` |
| `luaBridgeSetOffsets({gettop:null})` | NSNull → bad function pointer → crash | returns `false`, offset ignored |
| wild offset → non-executable pointer | `EXC_BAD_ACCESS` on call | rejected by `VM_PROT_EXECUTE` check |
| `getGlobal(nil)` / `callFunction(nil)` | `strlen(NULL)` in Lua → crash | returns `nil` / error string |
| `gg.hostLuaExec()` (no arg) | `luaL_checkstring` raises error, aborts script | returns `nil, "参数1必须是代码字符串"` |
| `startEvent(nil)` | string injected into Lua source | rejected before code generation |
| NaN/Inf color, huge scan count | `nan` literal / long hang | clamped to `[0,1]` / `<=4096` |

Execution methods return an **error string** (`""` = success); Lua side returns `nil` on
success or `nil, err`. Every Lua C-API call is wrapped in `@try/@catch` with the stack
restored in `@finally` (mirroring the dylib's `gettop → loadstring → pcallk → settop`
sequence). See [LUA_BRIDGE_ANALYSIS.md §10](LUA_BRIDGE_ANALYSIS.md) for the full analysis.

---

## H5GG supported 4 modes to run

1. [inject H5GG.dylib to ipa for non-jailbreak devices](/packages/)
2. [tweak(deb) auto load into all app for jailbroken devices](/packages/)
3. [standalone APP for jailbroken devices (compatible with iPad's SlideOver+SplitView)](/appstand/packages/)
4. [Float On Screen for jailbroken devices (not compatible with iPad's SlideOver+SplitView), tested on ios11~ios14](/globalview/packages/)

  There is also [a special version for TrollStore](/appstand/packages/).

> **v14 note** — the `.tipa` that used to sit in `appstand/packages/` was the upstream 7.9 app,
> so installing it rolled everything back. Build a correct one from the current source:
>
> ```bash
> ./build_ios.sh          # build/H5GG.dylib
> ./build_trollstore.sh   # build/TrollStore_H5GG_16.1.0.tipa (re-signs app + swaps dylib)
> ```

## h5gg-official-plugin [h5frida](/examples-h5frida)

1. support invoke any C/C++/Objective-C function (without jailbroken)
2. support hook any module's Objective-C method (without jailbroken)
3. support hook any module's C/C++ export function (without jailbroken)
4. support hook any module's C/C++ internal function/instruction (jailbroken only)
5. **support MSHookFunction for app's C/C++ function/instruction (without jailbroken)**
6. **support code-patch (patch-offset) with bytes dynamically (without jailbroken)**

---

## Build from source

Two paths are supported (both verified):

### A. Theos (on macOS / jailbreak toolchain)

```bash
make clean && make package
```

`Makefile` already includes `LuaBridge.mm` and the Lua 5.3.6 sources.

### B. Pure clang cross-build (verified in a Linux sandbox)

Requires an iOS SDK (e.g. `theos/sdks` iPhoneOS13.7), `ld64.lld`, and libc++ headers:

```bash
IOS_SDK=/path/to/iPhoneOS13.7.sdk \
LIBCXX_INCLUDE=/path/to/libcxx/include \
./build_ios.sh
```

`H5GGNativeUI.h` is included into `Tweak.mm` (single translation unit) and needs no separate compilation entry.

Produces `build/H5GG.dylib` (arm64, ldid-signed) and `build/com.test.h5gg.optimized_16.1.0-studio_iphoneos-arm.deb`.

---

## Delivered artifacts

| File | Description |
|---|---|
| `build/H5GG.dylib` | arm64 iOS dynamic library, ldid-signed, 4.2 MB — contains all APIs + Studio UI |
| `build/com.test.h5gg.optimized_16.1.0-studio_iphoneos-arm.deb` | tweak package (~845 KB), installs to `/usr/lib/H5GG.dylib` |
| `build/TrollStore_H5GG_16.1.0.tipa` | TrollStore / 巨魔 package, rebuilt from the current dylib |
| `H5GG-Optimized-source.zip` | complete source archive (in parent workspace), ~41 MB |
| `CHECKSUMS-16.1.0.txt` | MD5 / SHA-256 of all four packages |
| `GG-LUA-API.md` | gglua ↔ GameGuardian parity table + game-hook analysis |
| `FIXES-16.1.md` | v15 root-cause write-up for every reported bug |

---

## Screenshots

v12 script IDE (portrait 390×844 / landscape 844×390):

![v12 portrait](/docs-preview-portrait.png)

![v12 landscape](/docs-preview-landscape.png)

Native Studio UI (memory / search / bridge):

![text](/pictures/h5gg1.png)

![text](/pictures/h5gg2.png)

![text](/pictures/h5gg3.png)

![text](/pictures/h5gg4.PNG)

## Design Html Menu UI in EasyHtml on iPhone/iPad
(**install EasyHtml from AppStore!**)

![text](/pictures/easyhtml.png)

## [Debug the js/html of H5GG running on ios through macOS safari](https://www.lifewire.com/activate-the-debug-console-in-safari-445798)
the host app need get-task-allow entitlement (jailbroken or sign by Developer Certificate, not sign by Distribution Certificate)

![text](/pictures/macos.png)

## Dependences

the GlobalView module of Floating APP requires these tweaks and may need to update for new ios version.

+ [BackgrounderAction](https://github.com/akusio) : libH5GG.B12.dylib (jp.akusio.backgrounderaction12) for ios11~ios12
+ [BackgrounderAction2](https://github.com/akusio) : libH5GG.B.dylib (jp.akusio.backgrounderaction13) for ios13+
+ [libAPAppView](https://github.com/Baw-Appie/libAPAppView) : libH5GG.A.dylib (com.rpgfarm.libapappview) for ios13+

## Documents

- [H5GG JavaScript Engine Document](/h5gg-js-doc-en.js)
- [ANALYSIS.md](ANALYSIS.md) — memory engine optimization & source diff
- [API-Reference.md](API-Reference.md) — full JS / Lua / bridge API syntax
- [UI-DESIGN.md](UI-DESIGN.md) — v10 UI architecture: 7 tabs, memory viewer, favorites, pointer chain, liquid glass
- [FIXES-10.0.md](FIXES-10.0.md) — root cause + fix for every reported v9 issue (glass, nearby type, console, bridge, HTML)
- [LUA_BRIDGE_ANALYSIS.md](LUA_BRIDGE_ANALYSIS.md) — dylib reverse engineering & bridge implementation
- [examples-Lua/gglua-demo.lua](examples-Lua/gglua-demo.lua) — gglua (embedded engine) sample script

### Runnable examples (all newly added for the host Lua bridge)

| Example | What it shows |
|---|---|
| [examples-JavaScript/LuaBridge-Demo.js](examples-JavaScript/LuaBridge-Demo.js) | full JS flow: init → scan → setState → validate → exec → call → events, with bad-argument tests |
| [examples-Lua/luabridge-demo.lua](examples-Lua/luabridge-demo.lua) | `gg.hostLua*` flow with `pcall` + error-string handling |
| [examples-HTML5/LuaBridge-Console.html](examples-HTML5/LuaBridge-Console.html) | self-contained interactive console UI with an on-screen error log |
| [examples-HTML5/Sky-Event-Console.html](examples-HTML5/Sky-Event-Console.html) | run the game's own `game:eventBarn()` script (addAmount/duration/chargeBreath/Start); shows the `local e` scope trap |
| [examples-HTML5/WindowAndConsole-Demo.html](examples-HTML5/WindowAndConsole-Demo.html) | resize / fullscreen / scale window slider + open the native Lua console + quick-eval |
| [WEBVIEW_FREEZE_ANALYSIS.md](WEBVIEW_FREEZE_ANALYSIS.md) | WebView freeze root-cause analysis (JS-bridge deadlock, high-freq timer, long-press gesture) & fixes |

> **Console note:** the consoles above are HTML5 pages. This build additionally ships a **native
> in-dylib Lua console** — available as the "控制台" tab in the Vanson UI and via
> `h5gg.showLuaConsole()` as a floating window (dual mode, `print` capture, error highlighting).
> See [UI-DESIGN.md](UI-DESIGN.md) and [LUA_BRIDGE_ANALYSIS.md §11](LUA_BRIDGE_ANALYSIS.md).

### Running the game's own `game:*` script (e.g. Sky cape energy)

Use `h5gg.luaBridgeExec` (host `lua_State`), **not** `doLuaString`/`gg.*` (separate VM, no `game`):

```javascript
h5gg.luaBridgeExec([
  'local e = game:eventBarn():AddEventByMetaName("AvatarChargeEnergy")',
  'e:addAmount(1.0)', 'e:duration(1.0)', 'e:chargeBreath(true)', 'e:Start(0)'
].join('\n'));
```

Because each `luaBridgeExec` call is an independent chunk, `local e` does **not** persist —
store it globally (`_G.__e = ...`) when you need to call methods across multiple calls.
Requires injection into the game process (same address space).

## Legal

This module is provided for analysis, learning, and debugging of applications you own. Do not use it to violate any target application's terms of service or applicable laws.

it's all completely free & open source!
