# FIXES 11.0 — 根因对照

v11 集中处理了 10 个问题。每节按「现象 → 根因（代码级）→ 修复」组织，便于核对。

---

## 1. 整体文字看不清

**现象**：所有页面的次要文字（状态行、类型标签、行内数值）在游戏画面背景下几乎不可读。

**根因**：不是字体颜色写错了，而是**玻璃后面没有压暗层**。

`H5GGGlassView` 使用的是 `systemUltraThinMaterialDark` —— 它几乎全透，只做轻微模糊。v10 的 tint 层是：

```objc
@[(id)[[H5GGTheme accent] colorWithAlphaComponent:0.16].CGColor,
  (id)[[H5GGTheme accent2] colorWithAlphaComponent:0.07].CGColor,
  (id)[UIColor colorWithWhite:1.0 alpha:0.015].CGColor]
```

三种颜色全是**叠加亮色**，没有任何压暗。当后方是光遇的白天场景（高亮度大面积色块）时，合成结果是浅底 + `text2`（62% 白），对比度掉到 2:1 附近，肉眼就是"糊成一片"。

**修复**（`H5GGUIBase.h`）：

```objc
_tintLayer.colors = @[
    accent 0.20,                       // 保留品牌色
    white 0.01 @ 0.44,                 // 压暗层：把背景亮度压到 ~56%
    black 0.30                         // 底部再压一档，形成上浅下深
];
```

同时：
- `text` 0.96 → **0.99**，`text2` 0.62 → **0.80**
- `card` alpha 0.62 → **0.80**（页面卡片本身更实，文字不再"浮"在透光背景上）
- 控制台输出区底色 0.35 → **0.58** 黑，正文 0.88 白

压暗层放在 `_effectView.contentView` 里、业务子视图之前，所以模糊仍然发生（玻璃质感保留），只是透上来的内容被压暗了。

---

## 2. 桥接页无法初始化、无法解析符号（光遇 = Lua 5.2）

**现象**：点「初始化」提示"内置配置不匹配"，点「解析符号」返回"解析到 0 个 Lua 函数"，但「扫描状态」能扫到 16 个 `lua_State`。

**根因有三层**：

1. **`dlsym` 只能拿到导出符号**。`discoverFunctionsViaDlsym` 用 `dlsym(RTLD_DEFAULT, "lua_gettop")`，而光遇的 Lua 是**静态链进主二进制**的，`lua_*` 没有导出（不在 `LC_DYLD_INFO` 的导出表里），所以一个都找不到。能扫到 16 个 state 说明结构探针没问题 —— 缺的只是函数地址。

2. **内置 profile 是一组硬编码偏移**（`H5GGProfileSky79`：`gettop = 0x2CEF53C` 等），对应某个特定版本的二进制。游戏一更新，整组偏移全部失效，而 `resolveFunctions` 只做 `H5GGIsExecutablePointer` 校验（地址落在可执行页），旧偏移可能仍指向"某段可执行代码"，于是既不报错也不可用。

3. **版本语义没有区分**。Lua 5.1 的 `lua_getglobal` 走 `LUA_GLOBALSINDEX`，5.2/5.3 走 registry 的 `LUA_RIDX_GLOBALS`；5.1 只有 4 参数的 `lua_pcall`，5.2+ 才有 6 参数的 `lua_pcallk`。之前统一按 `pcallk` 调用，选错版本时调用约定不匹配。

**修复**：

- 新增 `discoverFunctionsViaSymtab`：遍历所有已加载 image 的 `LC_SYMTAB`，读 `nlist_64`，按名字精确匹配 13 个 `lua_*` 函数，`n_value + slide` 得到运行时地址，再过一遍可执行校验。**只要二进制没被完全 strip，这条路能一次拿全** —— 这是"无法解析符号"的正解。
- 解析顺序改为 **dlsym → symtab → profile 偏移**，并记录 `symbolSource`。
- 新增 `setLuaVersion:`（`5.1` / `5.2` / `5.3` / `auto`）；`auto` 时按"有 pcallk 无 pcall → 5.2/5.3、有 pcall 无 pcallk → 5.1"推断。`_pcall` 与 `_pcallk` 分开保存，调用时按存在性选择。
- 内置 profile 的 `note` 明确标注"仅对应特定版本"，失败时错误信息改成可操作的提示（缺哪些函数 + 该选哪个版本）。

**桥接页 UI**：新增 `自动 / 5.1 / 5.2 / 5.3` 四个 chips；状态行从"把所有键拼成一行"改为三条要点：

```
函数 9/12 · 来源 symtab · Lua 5.2 · 候选 16
state 0x16BCD1234 · pid 25310 · helper 未装
⚠ 缺少 loadstring, pcall/pcallk
```

---

## 3. 邻近搜索不能输入数值和类型

**现象**：点「邻近」只弹一个"邻近范围"输入框，数值和类型取自主搜索框，用户无法为邻近搜索单独指定。

**根因**：`H5GGSearchVC` 的 `case 2` 用了单字段的 `H5GGAlert prompt`，只收集 range：

```objc
[h5gg searchNearby:(ss.valueField.text ?: @"") param2:ss.currentType param3:t];
```

引擎侧 `searchNearby:param2:param3:` 本来就接收 `value` 和 `type`，是 UI 没给入口。

**修复**：新增 `H5GGNearbySheet`（`H5GGUIBase.h`），三段式自绘面板：

| 字段 | 内容 |
|---|---|
| 目标数值 | 文本框，预填主搜索框的值 |
| 数值类型 | 10 个 chips（I8…F64），预选当前类型 |
| 邻近范围 | `0x100`，校验 `0x` 前缀与 2~4096 区间 |

面板带键盘避让（`UIKeyboardWillChangeFrameNotification` 上移卡片），确定后走后台搜索队列。

---

## 4. 搜索卡顿甚至崩溃

**根因 A：全内存扫描跑在主线程。**

`searchNumber:` / `searchString:` / `searchGroup:` / `searchNearby:` 都是同步方法，UI 按钮直接调用。一次全量首扫要遍历所有可写 region，主线程被占住数秒到数十秒 → 系统 watchdog 判定无响应并杀掉进程（用户感知为"点搜索就闪退"）。

**根因 B：邻近搜索里有自反馈循环。**

```cpp
for (size_t m = 0; m < scratch.size(); m++) {     // ← 边界每轮都在变
    uint32_t hit = scratch[m];
    if (oldSlide 落在 hit 附近) {
        scratch.push_back(oldSlide);              // ← 往正在遍历的容器里追加
    }
}
```

`oldSlide == hit` 时条件必然成立（`hit - range - len < hit < hit + range`），于是每个旧地址都会把自己再 push 一次，`scratch.size()` 持续增长，循环永不结束，内存一路涨到 OOM。结果集越大越快触发 —— 这与"结果多的时候更容易崩"完全吻合。

**根因 C：O(N×M) 的嵌套比较。** 即使不崩，百万级旧结果 × 百万级命中也是天文数字。

**修复**：

- UI 侧新增串行队列 `com.h5gg.search`，`runSearchTask:hint:block:` 统一调度；搜索期间按钮 `userInteractionEnabled = NO` 且 alpha 0.45，防止连点并发；完成后回主线程 `refresh`。
- `JJNearBySearch` 重写匹配段：命中集合先 `sort + unique` 后**固定不变**，匹配结果写入独立的 `vector matched`，最后合并；查找改用 `lower_bound` 二分，复杂度降到 O(N log M)。

---

## 5. 脚本页 UI 遮挡

**现象**：点「模板」后，模板列表像是直接压在编辑器上，背景没有变暗，视觉上"错位遮挡"。

**根因**：

1. `.scrim` 虽然 `z-index:20`，但本轮定位时发现 **`opacity` 过渡在 WebView 里不落到终值**（`inline.op=1`，`computed.op=0`），元素在命中测试里位于最上层（`elementFromPoint` 返回 `scrim on`）却不绘制。
2. 面板没有高度上限，6 个模板在 390pt 高的横屏里几乎铺满，进一步强化"盖住编辑器"的观感。
3. 模板标题是单行 `white-space:normal` 且容器无 `min-width:0`，长标题会把右侧 tag 挤出去。

**修复**：

- 遮罩改为 **`body.dim .app{filter:brightness(.45)}`** —— 直接作用于内容层，不依赖 fixed 元素的合成，任何 WebView 都生效；`.scrim` 退化为点击关闭层（`display` 切换）。
- `.sheet` 加 `max-height:72%; overflow-y:auto` 与顶部把手。
- `.sheet .it` 加 `min-width:0`，标题 `ellipsis` 单行省略。

---

## 6. 没有 HTML / JS 运行能力

**现象**：v10 把内置菜单换成了 H5GG Studio，原版"浏览文件 / 运行 HTML / 运行 JS / 运行在线链接"整套能力丢失。

**根因**：v10 只保留了 `FloatMenu`（UIWebView）加载内置 `Index.html` 这一条路径，没有对外暴露任何加载任意页面/脚本的入口。

**修复**：新增 `H5GGRunner`（`H5GGRunner.h`）：

| 能力 | 实现 |
|---|---|
| 运行 HTML | `loadHTMLString:` + `JSContext` 注入 `h5gg` |
| 运行 JS | 空白控制台页 + 包一层 `try/catch` 执行，`console.log/error` 回显 |
| 运行 URL | `loadRequest:`（同一套注入，页面可直接调 `h5gg.*`） |
| 整窗替换 | 容器铺满 `H5GGAlertHostWindow`，覆盖面板与 Tab 栏 |
| 返回 | 左上 `← H5GG` 胶囊 / 全页长按 1.5s / **长按悬浮图标**（`FloatButton` 新增长按 → 发 `H5GGRunnerShouldClose` 通知） |

对外 API（`h5gg.h`，走 `NSClassFromString` 解耦头文件顺序）：

```objc
h5gg.openHTML(html, title);
h5gg.openJS(code, title);
h5gg.openURL(url, title);
```

IDE 侧新增「页面」按钮，四路入口：粘贴 HTML / 运行编辑器 JS / 打开 URL / **列出 Documents 下的 .html 与 .js 直接运行**。

---

## 7. 从 HTML 切回为什么容易泄漏，怎么避免

`UIWebView` + `JSContext` 的引用关系是**双向**的：

```
JSContext ──强──> window.h5gg (JSExport 包装) ──强──> h5ggEngine
    │
    └──强──> 页面 DOM / 闭包 / 定时器 / console 缓冲
```

只做 `removeFromSuperview` 时，视图没了，但 `JSContext` 仍被 `UIWebView` 内部的 `WebFrame` 持有，页面里的闭包与 `window.h5gg` 仍然可达，**整棵 JS 堆不会回收**。反复打开几个页面后内存曲线持续上涨，最终被 jetsam 杀掉。

v11 的关闭顺序（`-[H5GGRunner close]`）：

1. `stopLoading` → `delegate = nil`（先停网络与回调，避免销毁过程中还有 `didFinishLoad` 进来重新注入）
2. `ctx[@"h5gg"] = nil; ctx[@"window"][@"h5gg"] = nil;`（**断开 JS → OC 的强引用**，这是关键一步）
3. `ctx.exceptionHandler = nil`（block 持有外部变量）
4. `loadHTMLString:` 一个空页（让 WebKit 拆掉 DOM 与 JS 堆）
5. `ctx = nil; webView = nil; container = nil`
6. 运行器本身是**单例复用**：不反复 new `UIWebView`，避免 WebThread 与进程内缓存随打开次数累积

另外两处容易遗漏的持有：`NSTimer`（本模块未使用）与通知中心（`dealloc` 里 `removeObserver`）。`H5GGRunner` 注册了 `H5GGRunnerShouldClose`，在 `dealloc` 中注销。

---

## 8. 控制台 `gg.version()` 报错

**报错原文**：

```
[string "print('hello from H5GG Lua', gg and gg.version())"]:1:
attempt to call a nil value (field 'version')
```

**根因**：`gglua.mm` 只注册了**常量** `gg.VERSION`（字符串 `"7.9.0-gglua"`）和 `gg.VERSION_INT`，没有注册同名**函数** `gg.version`。Lua 里 `gg.version` 取到 `nil`，再 `()` 调用就抛这个错。

**修复**：

```c
static int gg_version(lua_State* L) { lua_pushstring(L, "11.0.0-studio"); return 1; }
...
GG_REG("version", gg_version);
GG_REG("getVersion", gg_version);
```

`gg.VERSION` 常量保留（脚本兼容），字符串同步更新为 `11.0.0-studio`。

---

## 9. 内存页只能选一种类型

**现象**：类型 chips 是单选，行内固定显示 `i32` / `f32` 两列，想同时看 i64 与 f32 只能来回切。

**根因**：`H5GGMemoryVC` 只有一个 `type` 字段，`cellForRow` 硬编码读 `i32Values` / `f32Values`。

**修复**：

- 新增 `extraTypes`（最多 4 个）与 `extraValues`（类型 → 该屏 22 行的值数组）。
- chips 语义：**点击 = 叠加/取消叠加**，**长按 = 设为主类型**（主类型决定步进与地址对齐）。
- `reloadValues` 对每种叠加类型各做一次 `readRows:`（22 行一次桥接，开销可忽略）。
- 行内副标题按勾选顺序拼接：`+0 · i32 100 · f32 1.4E-43 · u64 1234567890123 · UnityFramework+0x1F2A4`。
- 切主类型时步进自动匹配：`i8→1 / i16→2 / i32,f32→4 / i64,f64→8`（之前选 i64 仍按 4 字节步进，会读到半截值）。

---

## 10. 指针链结果格式

**原格式**：`[0x104ABD0A0 + 0x10] → [0x16B2C4000 + 0x8] → 0x16B2C5000`

模块名只在标题里出现一次，基址与偏移混在方括号里，看不出"哪一段是静态基址"。

**新格式**（两行）：

```
UnityFramework  0x104ABC000
+0x1F2A4   深度 3
0x104ABD0A0 +0x10  →  0x16B2C4000 +0x8  →  0x16B2C5000
```

- 主标题：**动态识别出的模块名 + 基址绝对地址**
- 副标题：**相对模块的偏移** + 链路（指针地址 + 偏移 → … → 目标）
- 点击仍跳转到基址（`gMemNav jumpToMemoryAddress:type:@"U64"`），长按复制整条链
