# H5GG v0.0.1

> **Version policy: this project's version is always `0.0.1`.** All releases, artifacts,
> `version.h` (`H5GG_VERSION_STR`) and package metadata stay on `0.0.1`. Do not bump it.

**Discuss in [Discord](https://discord.gg/FAs4MH7HMc) or [iosgods.com](https://iosgods.com/forum/595-h5gg-igamegod/)**

An iOS mod engine based on official [H5GG/H5GG](https://github.com/H5GG/H5GG) v7.9, with a
**native, adaptive 7-tab workbench**, optimized memory scanner, memory viewer, address favorites,
reverse pointer-chain scanner, **host Lua bridge** for injected games, and the original
**「制作 dylib 插件」** button.

**The embedded Lua engine has been removed.** Lua execution goes exclusively through the
host Lua bridge (`h5gg.luaBridge*`), which runs scripts against the target game's own `lua_State`.

## Download

Latest (and only) release: **[H5GG v0.0.1](https://github.com/2942490390/H5GG-Optimized/releases/tag/v0.0.1)**

| File | Note |
|---|---|
| [`com.test.h5gg.optimized_0.0.1_iphoneos-arm.deb`](https://github.com/2942490390/H5GG-Optimized/releases/download/v0.0.1/com.test.h5gg.optimized_0.0.1_iphoneos-arm.deb) | jailbreak — installs `H5GG.dylib` + injection plist into `/Library/MobileSubstrate/DynamicLibraries/` |
| [`H5GG.dylib`](https://github.com/2942490390/H5GG-Optimized/releases/download/v0.0.1/H5GG.dylib) | arm64, ldid-signed, drop-in to `/usr/lib/H5GG.dylib` |
| [`TrollStore_H5GG_0.0.1.tipa`](https://github.com/2942490390/H5GG-Optimized/releases/download/v0.0.1/TrollStore_H5GG_0.0.1.tipa) | TrollStore / 巨魔 |
| [`H5GG-Optimized-source.zip`](https://github.com/2942490390/H5GG-Optimized/releases/download/v0.0.1/H5GG-Optimized-source.zip) | complete source tree |
| [`CHECKSUMS-0.0.1.txt`](https://github.com/2942490390/H5GG-Optimized/releases/download/v0.0.1/CHECKSUMS-0.0.1.txt) | MD5 / SHA-256 |

Uninstall the previous version before installing.

## What's new in v0.0.1

- **JS API framework + GameGuardian-compatible capabilities (v0.0.1):** `web/h5gg-api.js` wraps the native `h5gg` object. Original H5GG positional calls keep working; every API also accepts named-option objects (`h5gg.searchNumber({value, type, sign})`), with catchable `TypeError/RangeError/H5GGUnsupportedError`. New methods on `h5gg`: `refineNumber`, `searchAddress/refineAddress`, `startFuzzy/searchFuzzy`, `searchPointer`, filtered `getResults`, `loadResults/removeResults`, saved list + real freeze (`addListItems/getListItems/...`), Promise dialogs (`alert/choice/multiChoice/prompt`), `getTargetInfo`, process/memory tools, `bytes/saveVariable/makeRequest`. Unsupported GG-only features throw explicitly instead of faking success. See `docs/h5gg-js-doc.js` and `examples/JavaScript/GGCompat-*.js`.
- **「制作 dylib 插件」 button restored on the Settings page** (`复位窗口 · 显示悬浮球 · 隐藏面板 · 制作dylib插件 · 关于`). Pick an icon (≤512 KB) and an HTML menu (≤2 MB); `makeTweak:with:` replaces `H5ICON_STUB_FILE` / `H5MENU_STUB_FILE` inside `H5GG.dylib` and re-signs with `ldid -S`, exactly like the original H5GG.
- **Custom dylib shows ONLY your HTML page.** A built custom dylib is detected at startup via the stub marker (no `NSString.hash`); the native search/workbench TabBar is **not** installed — the floating window hosts only your `H5Menu.html` (identical to original H5GG behavior).
- **Real-time orientation updates.** Orientation / status-bar / screen-change notifications trigger immediate panel relayout and page refresh; portrait uses a bottom capsule, landscape a left rail.
- **Theme system fixed.** Dark / Light / Follow-System now use explicit colors instead of system dynamic colors (manual selection actually takes effect), **Light theme is pure white**, and switching animates with a cross-fade transition.
- **Nearby search keeps exact-search results.** Restored the original behavior: old results near a new hit are merged back into the result set instead of being discarded.
- **Settings button layout fixed.** Button rows are computed from the actual button count so the added button no longer overlaps or clips 「清空收藏」.
- **Embedded Lua engine removed (including all simulated `gg.*` APIs).** Only the host Lua bridge (`LuaBridge.mm`) remains, with version-pointer scan + 9-point state validation, native `getglobal`+`type` game check, per-execution state self-heal, auto-bootstrap on entering the Bridge tab, and correct 0.16.9 RVA. The Native Lua console is host-Lua only.
- **Running an HTML/JS file shows it in a transparent draggable WebView popup** (original H5GG behavior): no full-screen cover, no white backdrop, the floating button stays visible, and the window can be dragged or resized through the usual `setWindowScale` / `setWindowSize` APIs.
- **iOS 17 keyboard-focus crash fixed.** Tapping the floating button while a WebView input is focused crashed in `FloatWindow setHidden:` (`UIThreadSafeNode _isWritingToolsActive` unrecognized selector). Hiding now resigns the first responder / dismisses the keyboard first, with an `@try/@catch` guard.
- **Unified typography & theme colors.** The Studio page (Index.html) now uses a single 4-step font scale (10 / 11 / 12 / 13 px) and the same blue/orange accent palette as the native UI (no more purple/cyan), plus a light theme (`data-theme=light`) driven by the native Dark/Light/System setting. Injected CSS no longer forces colors/sizes.
- **Version always `0.0.1`.** The UI/IDE reports `0.0.1`; `require()` no longer raises a version error.

## Native UI — 7-tab adaptive workbench

| Tab | Purpose |
|---|---|
| **主页 Home** | Engine status, PID, result count, range, quick actions |
| **搜索 Search** | Process picker, 11 type chips, new/refine/nearby/group search, results ⇄ favorites, batch write |
| **内存 Memory** | Multi-type live readings, type × step × jump, Hex sheet, star |
| **脚本 Script** | H5GG Studio IDE (Lua/JS, script library, templates, console) |
| **桥接 Bridge** | Host Lua bridge, auto-bootstrap, per-action result log |
| **控制台 Console** | Native Lua console (host bridge), `print` capture |
| **设置 Settings** | Search range, float tolerance, theme, scale, fullscreen, follow-orientation, **制作dylib插件**, clear favorites, about |

- **Portrait**: floating bottom capsule (46 pt); **landscape**: left vertical glass rail (52 pt).
- Panel: drag by header, `─ / ▢ / ✕`, scale slider, fullscreen, `setWindowScale` / `setWindowFullscreen` from JS.

## Memory tools in detail

### Favorites
Long-press any address → **收藏地址**, optionally name it. The favorites page shows alias, address,
type, module offset and live value; the filter box matches alias, address, value and type.

### Pointer chain
The scanner walks **outwards** from a target address through writable regions, 8-byte aligned,
using a 64-byte bucket hash so each level is a single pass. A chain is reported only when its
outermost slot lies inside a loaded image; output gives the resolved module name, Mach-O base,
module-relative offset, depth, slot address and full hop list.

## Host Lua executor

Runs scripts against the target game's own `lua_State` (injected into the game process):

- Locates `lua_State` by searching memory for `global_State->version` pointer + 9-point validation
  (`stackSize` @ `+0x40`, `stackLast == stack + (stackSize-5)*16`, `mainthread == candidate`,
  `version == 502.0`).
- Game global check uses native `lua_getglobal(L,"game")` + `lua_type` (not a loadstring chunk),
  and re-checks on every execution so it self-heals when the game switches states.
- Auto-bootstraps on entering the Bridge tab: init → scan → bind, no manual button sequence.
- **Version auto-detect (v0.0.1):** `auto` picks the profile by verifying the 502.0 version
  constant + gettop machine-code signature — built-in measured RVAs for **Sky 0.17.1**
  (from [Sky-Lua-Console](https://github.com/2942490390/Sky-Lua-Console): gettop `0x2C301EC`,
  version `0x3A71F40`, singleton `0x55C07C8`) and **0.16.9** (gettop `0x2D73C40`,
  version `0x3D44D08`, singleton `0x55CFB50`); unknown builds fall back to re-scanning `__TEXT`
  for the unique 502.0 anchor, so new game builds work without recompiling.
- Direct chain tries the profile's singleton slot (both known slots otherwise), and `luaL_dostring`
  is an independent execution path (never aliased to `pcallk` — different calling convention).

```javascript
h5gg.luaBridgeExec([
  'local e = game:eventBarn():AddEventByMetaName("AvatarChargeEnergy")',
  'e:addAmount(1.0)', 'e:duration(1.0)', 'e:chargeBreath(true)', 'e:Start(0)'
].join('\n'));
```

Because each `luaBridgeExec` call is an independent chunk, `local e` does not persist — use
`_G.__e = ...` when calling methods across multiple calls.

## Build from source

### A. Pure clang cross-build (verified in Linux)

```bash
IOS_SDK=/path/to/iPhoneOS13.7.sdk \
LIBCXX_INCLUDE=/path/to/libcxx/include \
./build_ios.sh
./build_trollstore.sh
```

`H5GGNativeUI.h` is included into `Tweak.mm` (single translation unit). `LuaBridge.mm` is a
separate translation unit. Produces `build/H5GG.dylib`,
`build/com.test.h5gg.optimized_0.0.1_iphoneos-arm.deb`, `build/TrollStore_H5GG_0.0.1.tipa`.

## Repository layout

```
.
├── build_ios.sh              # cross-compile H5GG.dylib + jailbreak .deb
├── build_trollstore.sh       # package TrollStore .tipa
├── CHECKSUMS-0.0.1.txt
├── LICENSE
├── README.md
├── src/
│   ├── Tweak.mm              # dylib entry: constructor, float window, JS actions
│   ├── core/                 # engine: h5gg.h, MemScan.h, LuaBridge.mm/.h, H5GGStore.h,
│   │                         #         H5GGEventCatalog.h, makeDYLIB.h, Localized.h, version.h
│   ├── ui/                   # native workbench: H5GGNativeUI.h, H5GGUIBase.h, H5GGMemoryUI.h,
│   │                         #   H5GGAlert.h, H5GGRunner.h, FloatMenu.h, FloatWindow.h, FloatButton.h,
│   │                         #   WindowManager.h, LuaConsole.h, TopShow.h, ModalShow.h, makeWindow.h
│   ├── globalview/           # floating-app (BackgrounderAction) module
│   └── vendor/               # incbin.h, ldid-master/
├── web/                      # embedded at build time: Index.html, Index-en.html, initial.js, h5gg-api.js, jquery.min.js
├── resources/                # embedded at build time: icon.png, H5ICON_STUB_FILE, H5MENU_STUB_FILE
├── packaging/                # control, app.entitlements, layout/, appstand/, h5ggapp-src/
├── examples/                 # HTML5/, JavaScript/, h5frida/
├── docs/                     # UI-DESIGN.md, LUA_BRIDGE_ANALYSIS.md, h5gg-js-doc(.en).js
└── build/                    # H5GG.dylib, com.test.h5gg.optimized_0.0.1_iphoneos-arm.deb, TrollStore_H5GG_0.0.1.tipa
```

`web/*` and `resources/*` are embedded into the dylib by `INCTXT` / `INCBIN`
(see `src/Tweak.mm`, `src/ui/FloatMenu.h`, `src/core/makeDYLIB.h`); the build script
runs from the repository root so those relative paths resolve.

## Documents

- [docs/UI-DESIGN.md](docs/UI-DESIGN.md) — native UI architecture
- [docs/LUA_BRIDGE_ANALYSIS.md](docs/LUA_BRIDGE_ANALYSIS.md) — host Lua bridge design & analysis
- [docs/h5gg-js-doc-en.js](docs/h5gg-js-doc-en.js) — H5GG JavaScript API reference (all `h5gg.*` exports) + Android GG Lua syntax mapping
- [docs/h5gg-js-doc.js](docs/h5gg-js-doc.js) — 同上（中文）
- [examples/JavaScript/GGCompat-Core.js](examples/JavaScript/GGCompat-Core.js) — object args, validation, filters, saved list/freeze
- [examples/JavaScript/GGCompat-Advanced.js](examples/JavaScript/GGCompat-Advanced.js) — address/fuzzy/pointer search, target/process, memory tools, Promise UI
- [examples/JavaScript/LuaBridge-Demo.js](examples/JavaScript/LuaBridge-Demo.js) — full bridge flow
- [examples/JavaScript/fixInputCrashes.js](examples/JavaScript/fixInputCrashes.js) — input crash notes
- [examples/HTML5/Sky-Event-Console.html](examples/HTML5/Sky-Event-Console.html) — game event script example
- [examples/HTML5/LuaBridge-Console.html](examples/HTML5/LuaBridge-Console.html) — bridge console example

## H5GG supported 4 modes to run

1. Inject `H5GG.dylib` into an IPA for non-jailbroken devices
2. tweak (deb) auto-load into all apps for jailbroken devices
3. standalone app for jailbroken devices (iPad SlideOver+SplitView compatible)
4. Float On Screen for jailbroken devices (iOS 11~14)
5. [TrollStore special version](packaging/appstand/packages/)

## Dependences

the GlobalView module of Floating APP requires these tweaks:

- [BackgrounderAction](https://github.com/akusio) — `libH5GG.B12.dylib` (iOS 11~12)
- [BackgrounderAction2](https://github.com/akusio) — `libH5GG.B.dylib` (iOS 13+)
- [libAPAppView](https://github.com/Baw-Appie/libAPAppView) — `libH5GG.A.dylib` (iOS 13+)

## Legal

This module is provided for analysis, learning, and debugging of applications you own. Do not use it to violate any target application's terms of service or applicable laws.

it's all completely free & open source!
