# H5GG Native UI 设计说明（Vanson 风格 · 液态玻璃 · 自适应布局）

## 1. 目标

原版 H5GG 的界面是一个直接贴在 `UIWindow` 上的 `UIWebView`（默认 300×300 悬浮窗），存在以下问题：

- 布局硬编码，横屏 / iPad 分屏 / Stage Manager 下易被遮挡、拖拽把手点不到；
- 单页承载全部功能，交互信息密度高、层级混乱；
- 视觉停留在早期 iOS 风格，无现代化质感。

本版本（**9.0.0-glassui**）用 Objective-C 原生控件重写整套界面，设计参考 [VansonMod-MiMo-AI](https://github.com/NmrodZ/VansonMod-MiMo-AI)：

1. **原生多 Tab 工作台**（不再是 WebView 悬浮窗）；
2. **液态玻璃（Liquid Glass）Tab 栏与标题栏**；
3. **全自适应**：横竖屏、iPad 分屏、窗口任意缩放；
4. **全部功能移植**到原生页面，同时保留 `h5gg.*` / `gg.*` JS API 兼容。

实现集中在 `H5GGNativeUI.h`，由 `Tweak.mm` 在 `h5gg.h`、`LuaConsole.h` 之后 `#include`（同一翻译单元，避免重复符号）。

## 2. 界面结构

```
UIWindow (FloatWindow, windowLevel = Alert-1)
└── H5GGTabBarController : FloatController        ← rootViewController，继承旋转逻辑
    └── view (全屏透明)
        └── panel (悬浮面板；由 WindowManager 控制 frame，可拖拽/缩放/全屏)
            ├── header (UIVisualEffectView 液态玻璃)  拖动手柄 + ─/▢/✕ 窗口按钮
            ├── pages[6] (内容区，随 panel 尺寸 reflow)
            │   ├── 0 主页 Home        状态卡 + 目标进程 + 结果数 + 快捷入口
            │   ├── 1 搜索 Memory      数值/类型/范围 + 搜索/邻近/全改/清空 + 结果表 + 写入
            │   ├── 2 脚本 Script      内嵌原 H5 菜单 WebView（完整 JS API）
            │   ├── 3 桥接 Bridge      宿主 Lua 桥接全流程按钮 + 代码框 + 事件模板
            │   ├── 4 控制台 Console   内嵌原生 Lua 控制台（双模式 + print 捕获）
            │   └── 5 设置 Settings    主题 / 缩放 / 全屏 / 跟随横竖屏 / 复位 / 关于
            └── tabBar (H5GGGlassTabBar, 液态玻璃)  6 个 Tab item + 选中指示条
```

## 3. 液态玻璃实现

`H5GGMakeGlassEffect()` 在运行时分级选择效果：

| 系统 | 效果 | 实现 |
|---|---|---|
| iOS 26+ | 真正的液态玻璃 | `NSClassFromString(@"UIGlassEffect")`，KVC 设置 `interactive = YES`、`tintColor = accent 18%` |
| iOS 13 ~ 25 | 系统极薄材质毛玻璃 | `UIBlurEffectStyleSystemUltraThinMaterial` |
| iOS 11 ~ 12 | 传统毛玻璃 | `UIBlurEffectStyleExtraLight` |

> 由于交叉编译使用 iPhoneOS13.7 SDK，无法在编译期引用 `UIGlassEffect` 符号，故统一用
> `NSClassFromString` + `NSInvocation` 运行时调用，`@try/@catch` 兜底，低版本自动回退，绝不崩溃。

`UIVisualEffectView` 统一设置 `cornerRadius = 16`、`masksToBounds`、半透明描边，TabBar 选中态用紫蓝主色（`accent`）/青色辅色（`accent2`）指示条。SF Symbols（`systemImageNamed:`，iOS 13+）作为 Tab 图标，低版本回退纯文字。

## 4. 自适应横竖屏 / 分屏

- **面板矩形**：`WindowManager.computeRectForSize` 按可用区百分比计算，`relayoutForScreenSize`
  在旋转 / 分屏（`FloatController.viewWillTransitionToSize` → `onResizeCallback`）后重算，
  并把 `lastAppliedRect` / `PGVSharedData->floatMenuRect` 同步更新；操作目标通过
  `H5GGWinTargetView()` 优先指向原生 `gNativePanel`。
- **内部控件**：每个页面用 frame 流式布局，在 `viewDidLayoutSubviews` / `layoutSubviews`
  中依据当前 `bounds.size.width/height` 重新排布（列数随宽度变化，如主页快捷入口 2 列/3 列）。
- **iPad**：`H5GGTabBarController` 继承 `FloatController` 的 `shouldAutorotate` /
  `supportedInterfaceOrientations`，跟随宿主方向；Split View / Stage Manager 改变窗口尺寸时，
  `onResizeCallback` 同时触发引擎布局重算与各页 reflow。
- **主题**：设置页可切深色 / 浅色 / 跟随系统；`H5GGTheme` 提供统一配色，`refreshAll` 通知各页刷新。

## 5. 功能映射（全部移植）

| 原功能 | 新位置 |
|---|---|
| 进程列表 / 选择目标 | 主页快捷“选择进程” + 搜索页“选择目标进程” |
| `searchNumber` / `searchNearby` / `clearResults` / `editAll` | 搜索页 |
| `getValue` / `setValue` | 搜索页结果表（点击行 → 填入新值 → 写入选中） |
| `getResults` | 搜索页结果表（最多展示 300 条） |
| 宿主 Lua 桥接（`luaBridge*` 全套） | 桥接页（按钮流程 + 代码框 + 事件模板） |
| `doLuaString` / `gg.*` 脚本 | 脚本页（内嵌 H5 菜单，完整 JS API） |
| 原生 Lua 控制台（`print` 捕获、双模式） | 控制台页；另保留 `h5gg.showLuaConsole()` 独立浮窗 |
| `setWindowScale` / `setWindowFullscreen` / `resetWindow` / 主题 | 设置页 + 标题栏 `▢` 按钮 + JS API |
| `hookLua` / 批量读写 / gglua 59 函数 | 引擎层保留，脚本页经 `h5gg.*` / `gg.*` 调用 |

## 6. 兼容性

- `h5ggEngine`、JSExport 协议、全部 `setAction` 回调**未改动**，旧 HTML 脚本零修改可用。
- `showLuaConsole` / `hideLuaConsole` / `luaConsoleExec` JS API 保留。
- `setWindowRect` / `setWindowScale` / `setWindowFullscreen` / `getWindowRect` 现在作用于原生面板，
  语义与旧版一致（百分比 / 全屏 / 坐标查询）。
- WebView 卡死修复（3 秒有界 JS 等待、0.5s CommonModes timer、手势竞争禁用长按）继续生效，见
  [WEBVIEW_FREEZE_ANALYSIS.md](WEBVIEW_FREEZE_ANALYSIS.md)。


---

## 9. v9.0.0-glassui 重构要点

### 9.1 双形态导航（解决横屏遮挡）

| | 竖屏 | 横屏 |
|---|---|---|
| 导航 | 底部**浮动玻璃胶囊**（左右各留 8pt，高 48，圆角 24） | 左侧**竖向玻璃导轨**（宽 56，图标 20 + 标签 9pt） |
| 顶栏 | 32pt（标题 12pt + 三个 24×22 窗口按钮） | 同左 |
| 页面 | 内容延伸到胶囊之下（`contentInset.bottom = 60`） | 内容左移让出导轨 |

横屏不再消耗底部 58pt 高度，搜索页还能切「左控制列 / 右结果表」双栏。

### 9.2 液态玻璃配方

单个 `UIVisualEffectView` 只能得到"毛玻璃色块"，本版做了 5 层叠加：

1. `UIVisualEffectView`（`systemThinMaterialDark`，iOS 26+ 尝试 `UIGlassEffect`）；
2. 顶部 `CAGradientLayer` 镜面高光（白 0.30 → 0.06 → 0）；
3. `0.7pt` 白色 0.20 高光描边；
4. 外壳 `layer.shadowPath` 外阴影（圆角 24，offset 0/6，radius 16）；
5. 选中项胶囊（accent 0.26 半透明 + accent2 描边）。

关键前提：**页面内容必须延伸到 Tab 之下**，模糊层才有真实内容可折射。

### 9.3 紧凑尺寸规范

| 控件 | 高度 | 圆角 | 字号 |
|---|---|---|---|
| 主按钮 | 27–30 | min(9, h×0.30) | 12 粗 |
| 窗口按钮 | 22 | 7 | 13 粗 |
| 类型胶囊 | 26 | 8 | 10 粗 |
| 输入框 | 28–30 | min(8, h×0.28) | 12 |
| 结果行 | 30 | — | 10（Menlo） |
| 间距 | 5–8 | — | — |

按钮文字颜色由背景亮度自动推导（`H5GGAdaptiveText`），浅色主题不会出现白字白底。

### 9.4 页面布局差异

- **搜索页**：竖屏「进程 → 类型胶囊 → 数值+搜索 → 改善/邻近/联合/清空 → 结果表 → 新值+写入」；
  横屏改为左列控制 + 右列结果表，表格高度提升约 3 倍。
- **设置页**：竖屏单列；横屏双列（左：搜索范围；右：浮点误差 + 窗口与外观）。
- **主页**：状态卡 + 3 列快捷入口（30pt 高）。
- **桥接页**：8 个 27pt 按钮排成 4×2，下方状态 + State 输入 + 代码编辑区。
- **脚本页**：内嵌原 H5 页面并注入深色紧凑 CSS，与原生 UI 视觉统一。

### 9.5 弹窗层级

`H5GGAlert` 直接挂到 `FloatWindow`（`windowLevel = Alert-1`）的最上层子视图，
不再 `presentViewController`，因此：

- 不会被悬浮面板遮挡（旧版面板 `pointInside` 会吞掉触摸 → 确定点不动）；
- 不泵 runloop（旧版 `runMode:currentMode` 在触摸跟踪模式下永不完成转场 → 卡死）；
- `alert` 完全异步；`confirm/prompt` 仅在非主线程用信号量等待。

---

# v10（10.0.0-studio）—— 7 Tab 工作台

## 10.1 结构

```
panel (圆角 14 / 0.8pt 描边 / maskToBounds)
├── H5GGAuroraView            深空渐变 + 4 个径向光斑（玻璃的折射来源）
├── header  H5GGGlassView     28pt：标题 + ─ / ▢ / ✕（可拖动整块面板）
├── pages[7]                  y=36 起，纵向铺满（内容可穿过 Tab 之下）
│   ├── 0 主页    状态卡 + 8 个快捷入口
│   ├── 1 搜索    [结果 | 收藏] 分段 + 多选工具行 + 批量写入
│   ├── 2 内存    类型 6×2 + 步进 4 + 22 行地址窗口 + Hex
│   ├── 3 脚本    H5GG Studio（内嵌 WebView）
│   ├── 4 桥接    8 按钮 + 状态 + 日志 + 编辑器
│   ├── 5 控制台  H5GGLuaConsoleView(embedded)
│   └── 6 设置    范围 / 误差 / 外观 / 收藏清理
├── tabBar   H5GGGlassTabBar  竖屏底部胶囊(46pt) / 横屏左导轨(52pt)
└── pointerPanel               指针链全屏面板（按需创建）
```

## 10.2 玻璃配方（缺一不可）

| 层 | 参数 | 作用 |
|---|---|---|
| 背景 | `H5GGAuroraView`：`#0E1019→#17132C` 渐变 + 4 个 34% 透明彩色光斑 | 提供可折射的色彩 |
| 页面 | 卡片 alpha 0.62 / 0.78，列表透明，行 0.035 白 | 让极光透上来 |
| 模糊 | `systemUltraThinMaterialDark`（iOS 13+）/ `UIGlassEffect`（iOS 26+） | 真实背景模糊 |
| Tint | 紫 0.16 → 青 0.07 → 白 0.015 的 135° 渐变 | 品牌色、去除"灰板感" |
| 高光 | 顶部 56pt 白色 0.34→0.10→0 渐变 | 镜面反射，玻璃厚度 |
| 描边 | 0.8pt 白 0.22 + 外阴影 0.42/14/offset 7 | 边界与悬浮感 |
| 选中 | accent 0.30 胶囊 + 0.7pt accent2 边 + 8pt 发光 | 焦点 |

**关键约束**：页面必须延伸到 Tab 之下（`contentInset.bottom = tabH + 10`，页面 frame 到面板底），
否则模糊区域永远对着空白，看起来还是纯色。

## 10.3 尺寸规范（v10 更紧凑）

| 控件 | 高度 | 圆角 | 字号 |
|---|---|---|---|
| 主按钮 | 26–30 | 8–9 | 11–11.5 粗 |
| 工具/类型胶囊 | 24 | 7–8 | 10–11 粗 |
| 输入框 | 26–30 | 8 | 11.5（Menlo） |
| 地址行 | 44（内存 44 / 收藏 46） | — | 11.5 地址 + 9 副行 |
| Tab 项 | 竖屏 46 / 横屏 ≤46 | 22 | 图标 19 / 文字 8.5 |
| 页间距 | 4–6 | — | — |

## 10.4 内存查看页

```
[地址输入……………] [跳转] [↻] [Hex]
[i8][i16][i32][i64][f32][str]
[u8][u16][u32][u64][f64][hex]
[±1][±2][±4][±8]
0x…+0x1C  ·  Game    ·  I32  ·  步进 4
┌──────────────────────────────────────┐
│ 0x1023BFF4     100      ★            │  ← 行1
│ +0x4 · i32 100 · f32 1.4e-43         │
│ 0x1023BFF8  ◀ 基准  200  ★           │  ← 点任意行 → 该行变成 ±0
└──────────────────────────────────────┘
```

- 22 行窗口，基准行上方 6 行、下方 15 行；
- 每屏 3 次批量读取（当前类型 / I32 / F32），不逐行桥接；
- 类型 `HEX` 显示 8 字节十六进制；`STR` 读 32 字节 UTF-8；
- 长按行 → 统一动作面板。

## 10.5 收藏页

```
[过滤：别名/地址/数值/类型……] [刷新数值]
共 12 条 · 长按可跳转 / 改名 / 指针链
别名(或地址)                     当前值 ★
0x…  ·  I32  ·  Game+0x2C318
```

- 按类型分组批量刷新数值；
- 过滤同时匹配别名、地址、当前值、类型；
- 点行跳内存，长按改名/删除/指针链。

## 10.6 指针链面板

```
目标 0x16BCDFA20 · I32                    ✕
深度 [1][2][3][4]   偏移 [0x100][0x400][0x1000][0x4000]
[开始扫描]  第 2 层：1234 个候选，继续向上…
▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬
Game+0xB0A40   深度 2
[0x1048B0A40 + 0x18] → [0x104A2C318 + 0x20] → 0x16BCDFA20
```

- 全屏覆盖面板（含顶栏），关闭后销毁；
- 进度条 + 文案按层更新（后台扫描，主线程刷新）；
- 点结果 → 确认后跳到基址（U64 视图）；长按 → 复制整条链。

## 10.7 自适应

| 场景 | 竖屏 | 横屏 |
|---|---|---|
| 导航 | 底部浮动胶囊，左右 7pt | 左侧竖导轨 52pt，页面右移 |
| 搜索 | 单列上下堆叠 | 结果表仍单列（宽度足够，行更高） |
| 内存 | 6 列类型 ×2 | 同左，表格更高 |
| 桥接 | 日志 34% / 编辑器剩余 | 日志 45% / 编辑器剩余 |
| 设置 | 单列 | 双列 |

所有页面在 `layoutContent` 里按 `bounds` 重排，`H5GGTabReserve()` 为竖屏 Tab 预留 54pt。
默认窗口 94%（`WindowManager`），最小 160×120 仍可用。

---

## 11. v11 视觉与布局增补

### 11.1 玻璃压暗层（可读性）

ultraThin 材质几乎全透，亮色游戏画面透进来会把白字压成"灰糊"。v11 在 tint 层中间插了一档黑色：

| 层 | 颜色 | 作用 |
|---|---|---|
| accent tint | `accent @0.20` | 品牌色，左上偏紫 |
| **压暗** | `white 0.01 @0.44` | 把背景亮度压到约 56% |
| 底部 | `black @0.30` | 下缘更沉，形成厚度 |
| specular | `white 0.34 → 0.10 → 0`，高 56pt | 顶部镜面高光（保留） |
| rim | `white 0.42 / 0.08 / 0.16`，0.8pt | 玻璃边缘（保留） |

文字色阶同步：`text` 0.99、`text2` 0.80；页面卡片 alpha 0.80、次级 0.88。

### 11.2 邻近搜索面板（`H5GGNearbySheet`）

```
┌──────────────────────────────┐
│ 邻近搜索                     │
│ 目标数值                     │
│ [ 100                    ]   │
│ 数值类型                     │
│ [I8][U8][I16][U16][I32]      │
│ [U32][I64][U64][F32][F64]    │   ← 5 列 × 2 行，选中态带 accent 发光
│ 邻近范围（十六进制…）        │
│ [ 0x100                  ]   │
│ [   取消   ] [   确定   ]    │
└──────────────────────────────┘
```

- 宽度 `min(360, W-28)`，垂直居中，键盘弹出时整体上移（最多 260pt）
- 半透明 dim 承接点击关闭；卡片用 `H5GGGlassView`，圆角 18

### 11.3 内存页多类型叠加

```
[i8][u8][i16][u16][i32] [u32][i64][u64][f32][f64] [STR][HEX]
  ↑ 主类型（长按切换）    ↑ 点击 = 叠加/取消，最多 4 个
0x104DFBFF4  +0 · i32 100 · f32 1.4E-43 · u64 1234567890123 · LiveContainer+0x1F2A4
```

主类型决定步进（i8→1、i16→2、i32/f32→4、i64/f64→8）；叠加类型每屏一次批量 `readRows`。

### 11.4 指针链结果两行式

```
UnityFramework  0x104ABC000        ← 模块名 + 基址地址（13pt 主标题）
+0x1F2A4   深度 3
0x104ABD0A0 +0x10 → 0x16B2C4000 +0x8 → 0x16B2C5000
```

### 11.5 脚本页弹层

- `.sheet` 最大高度 72%，超出滚动，顶部 34×3 圆角把手
- 遮罩改为 `body.dim .app{filter:brightness(.45)}`（不依赖 fixed 合成）
- 「页面」面板：运行 HTML / 编辑器 JS / 在线 URL / Documents 下的 .html·.js 列表
