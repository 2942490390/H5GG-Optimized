# H5GG (Vanson UI · Optimized · gglua · Host Lua Bridge)

**Discuss in [Discord](https://discord.gg/FAs4MH7HMc) or [iosgods.com](https://iosgods.com/forum/595-h5gg-igamegod/)**

An iOS Mod Engine — **this fork** replaces the original single UIWebView floating window with a **VansonMod-style native, liquid-glass, multi-tab workbench**, and adds an optimized memory engine, a full Android GameGuardian-compatible Lua API (`gglua`), `hookLua`, and a **host Lua bridge** reproducing the Lua-executor technique found in reverse-engineered distribution dylibs.

> Base: official [H5GG/H5GG](https://github.com/H5GG/H5GG) v7.9 · Package version: `9.0.0-glassui` · UI inspired by [VansonMod-MiMo-AI](https://github.com/NmrodZ/VansonMod-MiMo-AI)

---

## What's new in this build

| # | Feature | Detail |
|---|---|---|
| 1 | **Compact adaptive native UI v9** (`H5GGNativeUI.h`) | 6 tabs, 26–30 pt controls, **portrait bottom floating glass capsule** / **landscape left vertical glass rail** (no more bottom bar eating the short landscape height), draggable + resizable + fullscreen panel, iPad Split View / Stage Manager |
| 2 | **Real liquid-glass tab bar** | `UIVisualEffectView` blur **+ specular highlight gradient + inner stroke + outer shadow + selected pill**; `UIGlassEffect` is used at runtime on iOS 26+. Pages scroll *under* the bar so the blur actually refracts content |
| 3 | **Crash fix: off-main-thread UIKit** | The archived log `These UI changes are not supported off the main thread` came from `UIWebView`'s **native `alert()` executed on WebCore/WebThread**. All dialogs now go through `H5GGAlert` (main-thread, non-blocking, self-drawn) and `showFloatWindowContinue` is main-thread guarded |
| 4 | **Dialog "OK does nothing" fix** | Old path presented `UIAlertController` on the app window (level 0) while the panel floats at `UIWindowLevelAlert-1`, so the panel swallowed touches; and `ModalShow` pumped `runMode:currentRunMode` (UITrackingRunLoopMode during touches) so transitions never completed. Alerts now mount on the floating window at the top layer, **no runloop pumping** |
| 5 | **Complete search types** | `I8 / U8 / I16 / U16 / I32 / U32 / I64 / U64 / F32 / F64` **+ `STR`** (UTF-8 string search, case-insensitive option). Old UI exposed only 5 of them |
| 6 | **New / Refine / Nearby / Group search** | Explicit **新搜索** (reset + full scan), **改善搜索** (refine current result set), **临近搜索** (nearby within 0x2–0x1000), **联合搜索** (`100;200;300` consecutive multi-value match) |
| 7 | **Search range & float tolerance in Settings** | Lower/upper bound (hex) and float tolerance are persisted via `NSUserDefaults`, applied globally; leaving the search page range empty uses these values |
| 8 | **Optimized memory engine** (`MemScan.h`) | Zero-copy region accessor, reusable 1 MB chunk buffer, vector result set, 4 M result cap, page-protection cache; new string scan uses `memchr` first-byte filtering and a reused hit vector |
| 9 | **Full `gglua` + `hookLua`** | Embedded Lua 5.3.6 + 59 `gg.*` functions/constants matching Android GameGuardian; `MSHookFunction` based `hookLua` |
| 10 | **Host Lua bridge** | Locate the host game's `lua_State`, resolve its Lua C API, execute scripts inside the game's own VM (reverse-engineered from the archived Sky Lua Console dylibs) |

Full reverse-engineering notes: [LUA_BRIDGE_ANALYSIS.md](LUA_BRIDGE_ANALYSIS.md) · Native UI details: [UI-DESIGN.md](UI-DESIGN.md) · Complete API syntax: [API-Reference.md](API-Reference.md) · Source analysis: [ANALYSIS.md](ANALYSIS.md)

---

## Native UI — Vanson-style workbench

The original H5GG floated a single 300×300 UIWebView. This build replaces it with a native Objective-C
workbench whose layout is fully adaptive. All engine features and the `h5gg.*` JS API are preserved —
the script tab embeds the original H5 menu WebView, so existing HTML/JS scripts keep working unchanged.

| Tab | Purpose |
|---|---|
| **主页 Home** | Engine status, target process/PID, result count, quick-action grid |
| **搜索 Memory** | Native search (value + type + range), nearby search, results table, single/batch edit, target-process picker |
| **脚本 Script** | Embedded original H5 menu (full `h5gg.*` / `gg.*` JS API compatibility) |
| **桥接 Bridge** | Host Lua bridge controls (init → dlsym → scan → setState → validate → helpers → exec), event template |
| **控制台 Console** | Embedded native Lua console (dual mode: embedded `gg.*` / host game Lua), print capture, error highlight |
| **设置 Settings** | Theme (dark/light/system), window scale slider, fullscreen toggle, follow-orientation toggle, reset, about |

- **Liquid glass**: the tab bar and header use `UIVisualEffectView`; on iOS 26+ it uses `UIGlassEffect` (looked up via `NSClassFromString` with `interactive` + theme tint), on older iOS it falls back to `UIBlurEffectStyleSystemUltraThinMaterial`.
- **Adaptive layout**: the panel rect is recomputed by `WindowManager` on rotation/split-view changes; every page reflows its controls in `layoutSubviews` / `viewDidLayoutSubviews`.
- **Window controls**: drag the header to move; the `─ / ▢ / ✕` buttons minimize, toggle fullscreen, and close; scale/fullscreen also controllable from JS (`setWindowScale`, `setWindowFullscreen`).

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

Produces `build/H5GG.dylib` (arm64, ldid-signed) and `build/com.test.h5gg.optimized_9.0.0-glassui_iphoneos-arm.deb`.

---

## Delivered artifacts

| File | Description |
|---|---|
| `build/H5GG.dylib` | arm64 iOS dynamic library, ldid-signed, contains all APIs + native Vanson UI |
| `build/com.test.h5gg.optimized_9.0.0-glassui_iphoneos-arm.deb` | tweak package, installs to `/usr/lib/H5GG.dylib` |
| `H5GG-Optimized-source.zip` | complete source archive (in parent workspace) |

---

## Screenshots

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
- [UI-DESIGN.md](UI-DESIGN.md) — native Vanson-style UI architecture, liquid glass, adaptive layout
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
