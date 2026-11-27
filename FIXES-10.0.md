# FIXES 10.0 —— 逐条根因与修复

这份文档对应 v10 反馈里提到的每一个问题：为什么坏、怎么改、改在哪个文件。

---

## 1. 液态玻璃效果"没有了"

### 现象
底部 Tab 是一块**纯色淡紫板**，没有模糊、没有折射、没有高光，和普通 View 没区别。

### 根因（四个叠加，缺一不可）
1. **玻璃后面没有内容可折射。**
   `panel.backgroundColor = H5GGTheme.bg`（alpha 0.90 的近不透明深色），页面卡片
   `H5GGTheme.card` 又是 0.92 不透明。玻璃模糊一块纯色，结果还是纯色。
2. **材质选错。**
   代码用的是 `UIBlurEffectStyleSystemThinMaterialDark`。这个材质本身不透明度很高
   （深色下接近 0.9），铺在深色底上就是一块灰板。
3. **没有任何色彩差。**
   玻璃上下都是同一块深灰，缺少 tint 与高光对比，人眼读不出"玻璃"。
4. **内容没有真的流到 Tab 下面。**
   v9 只加了 `contentInset.bottom`，但页面/表格自身是不透明卡片色，滚动时
   卡片边缘正好停在 Tab 上方，模糊区域始终对着空白。

### 修复（`H5GGUIBase.h` + `H5GGNativeUI.h`）
- 新增 **`H5GGAuroraView`**：深空渐变底 + 4 个彩色径向光斑（紫 / 青 / 品红 / 蓝），
  铺满整个面板、位于所有页面之下 —— 玻璃终于有东西可以折射。
- 页面卡片改为**半透明**：`card` alpha 0.62、`card2` 0.78，列表背景透明，行背景只
  0.035 白。滚动时极光会从行间透出来。
- 玻璃材质换成 **`systemUltraThinMaterialDark`**（iOS 13+），iOS 26+ 仍优先
  `UIGlassEffect`（`interactive = YES` + 主题 tint）。
- 新增 **`H5GGGlassView`**：模糊层 + 彩色 tint 渐变 + 顶部镜面高光带 + 0.8pt 内描边
  + 外阴影。Tab、顶栏、弹窗统一使用。
- Tab 改为**浮动胶囊**：左右 7pt、底部 5pt，圆角 22；选中胶囊带 accent 发光。
- 页面 frame 覆盖到面板底部，内容在 Tab 下方滚动（`contentInset.bottom = tabH + 10`）。

> 判断玻璃是否"真"的标准：让列表快速滚动，Tab 上应该能看到内容颜色的流动。
> 如果看不到，说明背后又变成纯色了。

---

## 2. 邻近搜索没有对应搜索类型的数值

### 现象
用 I32 搜到一堆结果，做一次邻近搜索后，列表里的值变成奇怪的小数/大数，类型也不对。

### 根因
`MemScan.h → JJNearBySearch()`：

```cpp
bool needType = hasType || type != lastNumberType;
...
newRegion->types.push_back((int8_t)(hasType ? lastNumberType : lastNumberType));
//                                              ^^^^^^^^^^^^^^^^ 两边都是旧类型
```

- 无论本次传入什么类型，存活结果都被打上 `lastNumberType`（**上一次**搜索的类型）。
- `lastNumberType` 本身在邻近搜索里没有更新。
- `getResults()` 读到 `results[i].type` 后按旧类型解释内存 → 数值全错。

### 修复
```cpp
lastNumberType = type;                 // 进入函数即同步
...
newRegion->types.push_back((int8_t)type);   // 用本次类型
```
`h5gg.h → searchNearby` 也会在成功后写 `lastSearchType = type`。
现在邻近搜索的结果类型、数值、二次写入全部一致。

---

## 3. 控制台页面显示异常（一片黑）

### 现象
控制台 Tab 只有一块黑底，看不到输入框、按钮、输出。

### 根因
`H5GGConsoleVC` 这样创建：

```objc
self.console = [[H5GGLuaConsoleView alloc] initWithFrame:CGRectZero];
```

而 `H5GGLuaConsoleView` 的初始化方法里，所有子视图坐标都是用
`self.frame.size.width` 算的：

```objc
CGFloat bw = (self.frame.size.width - 2*pad - 3*6) / 4.0;  // = -4.5
```

于是按钮宽度为负、输出区高度为 0；之后 `layoutContent` 只改了**容器**的 frame，
子视图仍然停留在负尺寸 —— 整页看起来就是空的。

### 修复（`LuaConsole.h` 重写）
- 所有子视图放到 `layoutSubviews` 里按真实 `bounds` 排布；
- 新增 `embedded` 模式：嵌入 Tab 时隐藏"浮窗/关闭"，只留运行/清屏；
- 顶栏 24pt、模式切换 24pt、编辑器 36%、输出区剩余，深色玻璃卡片风格；
- 输出区限制 20000 字，自动滚到底部。

---

## 4. 桥接页面按钮"点击无反应"

### 现象
点「初始化 / 解析符号 / 扫描状态 / 验证」没有任何反馈。

### 根因
1. 这些方法返回 `BOOL`/`int`，旧代码**丢弃了返回值**，也没有 toast；
2. `luaBridgeInit` 在未选择目标进程时直接返回 `NO`；
3. 失败路径只在 `NSLog` 里，界面上完全静默。

### 修复（`H5GGNativeUI.h → H5GGBridgeVC`）
- 每个按钮都有明确的结果文案：`✓ 配置已加载 (sky)` / `✗ 初始化失败：…`；
- 顶部状态行实时显示 `luaBridgeStatus` 的全部键值；
- 新增**带时间戳的日志区**，保留最近 4000 字；
- 执行前检查 `targetpid`、`lua_State` 地址，给出可操作的提示；
- 所有提示同时走 `H5GGNativeToast`，不会"点了没动静"。

---

## 5. 脚本页 HTML 太丑 / 不要原版 index

### 根因
`Index.html` 是 H5GG 上游自带的 300×300 手机菜单页，为小悬浮窗设计：
固定宽度、密集小按钮、无响应式，放进工作台后既不好看也不好用。

### 修复
用全新 **H5GG Studio** 页面替换（同时覆盖 `Index-en.html`）：

- 深空 + 极光背景，玻璃面板，和原生 UI 同一套视觉语言；
- 顶部：品牌、引擎状态、结果数、脚本库、API 速查；
- 工具条：Lua / JS 切换、运行、保存、新建、模板；
- 编辑器：行号、Tab 缩进、⌘/Ctrl+Enter 运行、光标行列/字符数；
- 输出区：分级着色（ok / err / warn / sys）、时间戳、自动滚动；
- 抽屉：脚本库（读写 `Documents`）、API 速查（点一下插入调用）；
- 模板：内存搜索改写、范围搜索、改善/邻近、JS 批量写、读取内存块、宿主事件；
- 响应式：竖屏三段式，横屏（≥620px）编辑器 + 控制台左右分栏；
- 内嵌 Lua 的 `print` 通过 `h5gg.pollLuaOutput()` 轮询进控制台。

---

## 6. 弹窗点击无反应（回归复查）

v9 已把弹窗挂到悬浮 window 最上层，但 v10 新增了**动作面板**与 **Hex 面板**，
如果沿用"给整个遮罩加 tap 手势"的写法，点子项时会被背景手势抢先 dismiss。

修复：背景手势只加在 `dim` 视图上（`H5GGUIBase.h` / `H5GGMemoryUI.h`），
卡片区域不接收背景点击；动作行用独立 `UIButton` 命中，dismiss 后再延迟 0.12s 执行。

---

## 7. 性能

| 位置 | v9 | v10 |
|---|---|---|
| 搜索结果渲染 | 每次 `refresh` 全表 reload，无上限 | 最多 1000 行；批量 `getResults` 一次取回 |
| 内存查看 | 每行 4 次桥接（hex + 3 类型） | 每屏 3 次批量 `readRows`（22 行） |
| 模块偏移 | 每行调 `getRangesList2` 解析 dyld | 全局缓存 2 秒 TTL |
| 指针链匹配 | —（新增） | 64 字节桶 `unordered_map`，单层单遍扫描 |
| 收藏数值 | 逐条 `getValue` | 按类型分组，每类一次 `readRows` |
| Tab 切换 | 每次重建样式 | 复用页面，仅 `hidden` 切换 |

---

## 8. 新增功能清单（对应需求）

- **内存查看 Tab**：12 类型、±1/2/4/8 步进、跳转、22 行窗口、±偏移高亮、i32/f32 预览、
  模块+偏移、Hex 视图、星标收藏、长按菜单。
- **搜索列表多选**：勾选框、全选、反选、清空选择、批量写入（选中/全部确认）、批量收藏。
- **收藏地址页**：搜索页「结果 / 收藏」分段；别名、按数值/别名/地址/类型过滤、实时刷新。
- **长按动作**：转到内存、收藏/取消、指针链、写入、复制地址、改别名、删除。
- **指针链 UI**：目标地址、深度 1–4、偏移窗口、进度、结果链（基址+模块偏移）、
  点击跳转基址、长按复制。
- **自适应**：竖屏底部胶囊 / 横屏左侧导轨；内存页、桥接页、搜索结果都按可用高度重排；
  默认窗口 94%（v9 的 60% 在手机上只有 220pt 宽，放不下 7 个 Tab）。
