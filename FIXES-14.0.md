# H5GG v14.0.0 — 修复与架构分析（代码级）

> 基线：v13.0.0-studio。本文逐条给出「现象 → 根因 → 修复代码片段 → 验证」。
> 构建：`./build_ios.sh` 与 `./build_trollstore.sh` 均 EXIT=0（arm64 / iOS 13.7 SDK / ldid 签名）。

---

## 1. 邻近搜索跨类型连续搜索搜不到（用户实测：i32=1 → 邻近 F32=10.0 → 邻近 I64=100 无结果）

### 根因（两个地址空间相减）

`JJNearBySearch` 命中后写入结果集的 `slide` 由 `ScanMatches` 计算。其旧实现：

```cpp
// v11~v13（错误）
out.push_back((uint32_t)(p - regionBase));
```

- `p` = `RegionAccessor::data(pos)` 返回的**本进程**指针（vm_remap 映射地址，或 `chunk.data()+inChunk`）。
- `regionBase` = **目标进程**的远端 region 基址。

两者属于不同地址空间，相减得到的是垃圾值，截断成 `uint32_t` 后完全越界。用实测地址模拟：

```
region base (远端) = 0x104a2c000
本进程 chunk      = 0x16b120000
F32=10.0 命中在 region 偏移 704
  buggy slide  = 0x666f4280  (越界 17 亿)
  correct slide= 0x2c0       (= 704, 真实偏移)
```

第一次邻近搜索写入的就已经是错误地址；第二次邻近搜索以这些错误地址为中心再扫，必然 0 命中。
这解释了「跨类型连续邻近搜索搜不到」，也解释了历史上「只能邻近搜索一次」的残余现象。

### 修复

```cpp
// v14：slide 必须是相对 region 起始的偏移
size_t ScanMatches(uint64_t buffer, uint64_t size, const void* target, int type,
                   vector<uint32_t>& out, uint64_t posBuffer, size_t limit)
{
    ...
    if (JJMatch((const uint8_t*)p, type, target, float_tolerance)) {
        out.push_back((uint32_t)(posBuffer + (p - buffer)));  // 相对偏移
        ...
    }
}
// 调用处传 pos（本地指针对应的 region 偏移），不是远端的 rbase
ScanMatches((uint64_t)p, usable, target, type, hits, pos, ...);
```

### 验证

独立 C++ 测试 `/tmp/nearby_test.cpp` 复现了引擎的偏移计算：

```
F32 hit slide: corrected=704 (期望704), buggy=1718567616
I64 hit slide: corrected=800 (期望800), buggy=1718567712
以F32结果(704)为中心搜I64=100@800: 窗口[448,968] 命中=是   (TEST_EXIT=0)
```

链式的第二步（F32→I64）现在能在正确窗口内命中。

---

## 2. 脚本页输入框无法输入

### 根因（两条独立路径同时掐断了输入）

1. **注入的 CSS 全局禁用选择/长按**：
   `injectThemeCSS` 注入 `*{-webkit-user-select:none;-webkit-touch-callout:none;}`，
   它连 `input` / `textarea` 一起禁掉，输入框无法聚焦、无光标、无长按菜单。
2. **UIWebBrowserView 的所有长按手势被禁用**：
   `init` 里 `if ([gestureRecognizer isKindOfClass:UILongPressGestureRecognizer.class]) gestureRecognizer.enabled = NO;`
   把输入框的光标定位/选择/放大镜一并干掉了。

### 修复

```objc
// CSS：只禁非输入元素，输入框显式恢复
"*{ -webkit-user-select:none; -webkit-touch-callout:none; }"
"input,textarea,[contenteditable]{ -webkit-user-select:text!important; -webkit-touch-callout:default!important; }"

// 手势：保留 UIWebView 内部长按（输入必需），仅靠 drag.delegate 的 dragableRect 判定防止拖拽冲突
// （删除了 gestureRecognizer.enabled = NO 的长按分支）
```

另加 `focusScriptEditor`：原生层可主动把焦点/光标放进 `#code` textarea 并弹键盘。

---

## 3. 脚本页 / 桥接页崩溃闪退

### 根因

- `setAction:name callback:` 由 JS 桥接线程调用，却直接 `self.jscontext[name] = block`。
  JSContext 只能在创建它的线程写，跨线程写触发断言 → 崩溃。
- `injectJS` 循环把 `actions` 里的 block 写进 JSContext，同样无线程/异常保护。
- `webViewDidFinishLoad` 里 `self.jscontext[@"FastClick"]` 在 hook 未命中（jscontext 为 nil）时解引用。
- `close`/`injectBridge` 历史上还有野回调与 `ctx[@"window"][@"h5gg"]=nil` 写非法值的问题（v12 已修）。

### 修复

- `setAction`：`@synchronized(actions)` 存快照；主线程 `@try/@catch` 写 JSContext，非主线程 `dispatch_async` 到主线程再写。
- `injectJS`：先 copy 快照，逐项 `@try` 写入，`NSNull` 归零。
- `webViewDidFinishLoad`：新增 KVC `documentView.webView.mainFrame.javaScriptContext` 兜底取 context，
  取到不同 context 则重新 `injectJS` + `injectThemeCSS`；FastClick 读取用 `@try` 包住。
- `evalJS`：`evaluateScript` 用 `@try/@catch`，异常返回空串而非抛出。

---

## 4. 内存查看：选了其它类型仍强制显示 I32

### 根因

- 默认 `selectedTypes = [I32, F32]`，且 `reloadValues` 里
  `if (!vals[self.type]) vals[self.type] = readRows(...)` **强制把主类型 I32 补回**读取列表。
- `typeTap:` 对主类型直接 `return`，导致 I32 无法取消勾选。

### 修复

- 默认只选 `I32` 一种，用户点选才叠加。
- 主类型也可取消；取消后把剩余第一种提升为主类型并自动设步进（`applyStepForType:`）。
- `reloadValues` 删除强制补回逻辑，只读用户实际勾选的类型。

---

## 5. UI 过大（地址条目 / 文字 / 按钮）

统一压缩（`H5GGUIBase.h` / `H5GGMemoryUI.h` / `H5GGNativeUI.h`）：

| 项目 | 旧 | 新 |
|---|---|---|
| 按钮/输入框字号 | 11.5 | 10.5 |
| Chip 字号 | 11.0 | 10.0 |
| 地址行标题/数值 | 11.5 | 10.5 |
| 地址行副标题 | 9.0 | 8.5 |
| 星标 | 15 | 13 |
| 搜索结果行高 | 44 | 36 |
| 内存页行高 | 54 | 42 |
| 收藏页行高 | 46 | 38 |
| 进程表行高 | 34 | 30 |

cell 内部 frame 同步上移收紧，深浅色仍走 WCAG 自适应前景色，对比度不受影响。

---

## 6. UIWebView → WKWebView 迁移分析（KanapoXY/h5gg-ios27）

克隆并审读了 `https://github.com/KanapoXY/h5gg-ios27.git`（基于 H5GG v7.9，面向 iOS 27.3 侧载）。
其核心实现（`FloatMenu.h` + `h5gg-shim.js`）：

1. **WKWebView 无 JSContext** → 单独维护一个原生 `JSContext* jscontext`，放在串行队列 `H5EngineQueue` 上；
   用户 `.js` 脚本与 `h5ggEngine` 的 JSExport 都在这个原生 context 里跑，旧脚本 API 完全兼容。
2. **页面 → 原生桥**：`WKUserContentController` + `H5GGMessageProxy`（`weak` 属性打破
   `UCC → handler → self → config → UCC` 循环引用），注册 `h5ggBridge` 消息名。
3. **同步语义**：第三方混淆菜单直接用 `h5gg.searchNumber()` 的返回值做运算，异步 messageHandler 不兼容。
   shim 改用 `prompt("__h5gg_sync__"+JSON)`，在 `WKUIDelegate` 的
   `runJavaScriptTextInputPanelWithPrompt` 里同步拦截 → 引擎队列执行 → JSON 回写，带 3s 超时闸门。
4. **事件通道**：`setButtonAction` / `setLayoutAction` 走异步 messageHandler；
   `window.__h5gg_evt` / `__h5gg_resp` / `__h5gg_fnresp` 回调页面。
5. **file:// 加载**：WKWebView 禁止 `loadRequest` 加载本地文件，必须用
   `loadFileURL:allowingReadAccessToURL:` 并显式授权目录；
   `decidePolicyForNavigationAction` 拦截 file:// 导航后**延迟一个 runloop**再重载（同步发起会被静默忽略）。
6. **触摸修复**：扫描所有 `overflow:auto` 容器，把内部 `touch-action:none` 后代改回 `pan-y`；
   拖拽手势设 delegate 只在 dragableRect 内识别，`cancelsTouchesInView=NO`。
7. **导航/弹窗**：`didFailProvisionalNavigation` 补上明确报错（旧版静默卡死）；
   `WKUIDelegate` 用 `UIAlertController` 实现 alert/confirm/prompt。

### 本项目为何不整体切换

本项目的 `floatH5` 是 `UIWebView` 子类，其 `h5gg` API 通过私有 `didCreateJavaScriptContext` hook
把 JSExport 对象直接注入页面 JSContext，且被 `Tweak.mm` 中 36 处 `setAction` 深度依赖。
整体换成 WKWebView 会失去页面 JSContext，必须重写全部桥接（shim + prompt 同步通道），
回归风险远大于收益。因此 v14 **吸收其线程模型与输入/手势修复**（主线程串行、weak 代理思路、
触摸区域精准放行、导航失败兜底），保留已稳定的 UIWebView + JSContext 直注方案。
`H5GGRunner`（JS 调 `openHTML` 的运行时）继续沿用 v12 的主线程 marshal 方案。

---

## 7. 光遇 Lua 注入包与事件文档分析 / 事件模板重建

### 输入

- `光遇Lua注入源码.zip`：`FloatingWindowDylib.mm`（2073 行）+ `Lua.dylib`。
- `Lua(2).zip`：1MB 的 `Lua.dylib`（`nm` 无 `lua_*` 导出 → 只能按 RVA 调用）。
- `lua事件详细.md`：v0.15.0，1337 个事件 + 参数说明。

### dylib 的 hook 实现

不 hook 函数、而是**借用游戏自己的 Lua VM**：

1. 用 `_dyld_image_count` 找主可执行文件 `mach_header`，按硬编码 RVA 定位
   `lua_gettop@0x2BE002C`、`lua_settop@0x2BE0054`、`lua_pcallk@0x2BE2C6C`、
   `lua_loadstring@0x2BE5584`、`lua_debug_dostring@0x1CBC0BC`（Lua.dylib 无符号，只能这样）。
2. 用 `vm_region_recurse_64` + `vm_read_overwrite` 扫描可读写内存，
   按 `global->version` 指针（RVA `0x3B93238`，值须为 `502.0`）反查 `lua_State`。
3. `ValidateLuaMainState` 做 9 步强校验：`tt == LUA_TTHREAD`、`stackSize ∈ [20,1M]`、
   `stack ≤ top ≤ stackLast + EXTRA_STACK`、`stackLast == stack+(size-EXTRA)*16`、
   `global/mainthread/stack/callInfo` 的 protection、`mainthread == candidate`、`version==502.0`。
4. `loadstring → pcallk` 执行脚本，投递到游戏自己的 runloop（`_CFRunLoopGet0` via dlsym）。

### 与宿主桥接的关系

`gglua` 是独立 Lua 5.3 VM + `gg.*` 内存 API；光遇注入是**游戏内 Lua VM** 的桥。
两者互补：改游戏逻辑用 `gg.hostLua*` / `hookLua`，搜改数值用 `gg.*`。
v13 已把它的 `lua_State` 校验思路搬进 `LuaBridge.mm` 的 `probeStateLayout:`。

### v14 事件模板重建

新增 `H5GGEventCatalog.h`：由 `lua事件详细.md` 抽取 25 个常用事件（含参数名/类型/默认值），
`H5GGEventTemplate(entry)` 按文档默认值生成可直接编辑的 Lua 代码。
桥接页「事件模板」按钮从「写死一个模板」改为弹出可搜索/选择的操作面板，选中即生成：

```lua
local e = game:eventBarn():AddEventByMetaName("AvatarChargeEnergy")
e:addAmount(0.0)
e:chargeBreath(false)
...
e:Start()
```

---

## 8. 其它保持不变

- gglua ↔ Android GameGuardian API 对齐（v13）。
- 原生液态玻璃 Tab、深浅色 WCAG 对比度（v12/v13）。
- 巨魔 `.tipa` 由当前 dylib 重打包重签（v13）：v14 tipa 内 dylib MD5 与独立 dylib 一致。
- 崩溃主线程 marshal、符号表可读性校验、Lua 调用主线程串行（v12/v13）。
