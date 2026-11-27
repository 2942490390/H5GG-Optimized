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
