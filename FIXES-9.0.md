# v9.0.0-glassui 修复与重构报告

> 对应产物：`build/H5GG.dylib`（arm64 / ldid 签名）、`build/com.test.h5gg.optimized_9.0.0-glassui_iphoneos-arm.deb`
> 上一版本：`8.0.0-vansonui`

本文件逐条回答你提出的问题：崩溃原因、弹窗点不动、按钮样式、横屏遮挡、搜索参数上移设置页、搜索类型/改善/联合/临近搜索为何缺失，以及底部 Tab 液态玻璃为何没效果。

---

## 1. 崩溃根因（你有日志的那一条）

日志关键行：

```
These UI changes are not supported off the main thread. This will become a hard exception in a future release.
Call stack: ... UIFoundation ... UIKitCore ... QuartzCore ... WebCore ... _pthread_start
```

栈顶是 `WebCore` 线程 → 说明**不是主线程**在改 UIKit，而且是文本排版（`UIFoundation`）路径。

定位到源码，问题出在 `FloatMenu.h` 的 `injectJS`：

```objc
// 旧代码（v8）
self.jscontext[@"h5gg_alert"] = self.jscontext[@"alert"];   // ← 这里是 UIWebView 的“系统原生 alert”
...
-(void)alert:(NSString*)message {
    if (self.usingCustomDialog)
        [ModalShow alert:@"H5GG" message:message InWindow:self.window];
    else
        [self.jscontext[@"h5gg_alert"] callWithArguments:@[message]];   // ← 在 WebThread 上弹系统弹窗
}
```

三件事叠加：

1. `h5gg.h` 里有 19 处 `[(id)floatH5 alert:...]`，全部在 JS 执行线程（WebThread）上调用；
2. `usingCustomDialog` 默认只在 iOS 13.0~13.4 为 YES，日常设备走 `else` 分支；
3. 该分支调用的是 **UIWebView 自带的系统 `alert()`** —— 它会创建 `UIAlertController` 并做文本排版，
   而这一切发生在 WebThread 上 → 正是日志里的 `UIFoundation/UIKitCore off main thread`。

另外 `showFloatWindowContinue(bool)` 全程构建 UIKit 视图，也可能被 JS 线程直接调用。

**v9 修复：**

| 位置 | 修复 |
|---|---|
| `H5GGAlert.h`（新增） | 自绘弹窗，`H5GGOnMain()` 强制主线程；`alert` 完全非阻塞 |
| `FloatMenu.alert:/confirm:/prompt:` | 全部改走 `H5GGAlert`，不再碰系统 `alert()` |
| `FloatMenu.injectJS` | `h5gg_alert/confirm/prompt` 改绑到安全实现（不再是系统弹窗） |
| `h5gg.h` 19 处弹窗 | 统一替换为 `H5GGAlert(...)` |
| `showFloatWindowContinue` | 函数入口加主线程守卫，非主线程自动 `dispatch_async` 后返回 |

---

## 2. 弹窗"确定"点不动 / 弹窗盖住界面

有两个独立原因：

**(a) 弹窗被悬浮窗盖住**
旧实现 `ModalShow` 把 `UIAlertController` present 在 App 自己的 window（`windowLevel = 0`），
而悬浮面板 `floatWindow.windowLevel = UIWindowLevelAlert - 1` 更高。
`FloatWindow.pointInside:` 只在自己子视图命中时才返回 YES —— 面板正好覆盖弹窗区域，
于是触摸被面板吞掉，弹窗看得见、点不动。

**(b) 主线程泵 runloop 导致转场永不完成**
`ModalShow present:` 在主线程用：

```objc
while (dispatch_semaphore_wait(semaphore, DISPATCH_TIME_NOW))
    [[NSRunLoop currentRunLoop] runMode:[[NSRunLoop currentRunLoop] currentMode] beforeDate:[NSDate distantFuture]];
```

`currentMode` 在触摸/滚动期间是 `UITrackingRunLoopMode`，弹窗的转场与按钮回调跑在默认模式，
永远得不到调度 → 界面像卡死。

**(c) 另外**，旧 `alert:` 里还有 `sendSubviewToBack/bringSubviewToFront:self`，
把 WebView 提到面板最上层，直接把原生 UI 遮住（你截图 1 里搜索页背后露出的就是 H5 页面）。

**v9 修复：**

- 弹窗直接 `addSubview` 到**悬浮 window 最上层**（与面板同一 window，层级最高），不存在被面板遮挡；
- 不再使用 `UIAlertController`、不再 `presentViewController`、不再泵 runloop；
- `confirm/prompt` 保留同步返回值：仅在**非主线程**用信号量等待（WebThread 等主线程是安全的），
  主线程调用则异步弹出并返回默认值，避免死锁；
- 删除所有 `bringSubviewToFront:self`，WebView 不再遮挡原生界面。

---

## 3. 底部 Tab 没有液态玻璃效果

旧实现 `H5GGGlassTabBar` 确实建了 `UIVisualEffectView`，但视觉上看不出来，原因有三：

1. **背后没有内容可模糊**：面板背景是 `[H5GGTheme bg]`（alpha 0.92 的近乎不透明色），
   页面内容又正好止于 TabBar 上沿，模糊层采样到的是一片纯色；
2. **只用了模糊，没有玻璃质感**：没有高光、没有描边、没有阴影，看起来就是一块灰；
3. **`masksToBounds` 与外阴影冲突**：阴影被裁掉，失去悬浮感。

**v9 重构：**

- 页面内容**延伸到 Tab 之下**（Tab 浮动在内容上），模糊采样到真实文字与卡片 → 有折射感；
- 玻璃 = `模糊层 + 顶部镜面高光渐变 + 0.7pt 高光描边 + 外阴影(shadowPath) + 选中胶囊`；
- 竖屏为**底部浮动胶囊**（左右各留 8pt，圆角 24），横屏改为**左侧竖向玻璃导轨**；
- iOS 26+ 运行时仍会尝试 `UIGlassEffect`（`NSClassFromString` + `NSInvocation`，不依赖新 SDK），
  失败自动回退 `systemThinMaterialDark`。

---

## 4. 横屏遮挡 / 按钮太大

旧版竖屏与横屏共用「顶部 40pt + 底部 58pt + 每行 34~38pt 控件」的布局，
横屏高度本就只有 ~390pt，去掉上下栏后内容区不足 290pt，控件占满 → 表格几乎不可见。

**v9 改为真正的两套布局：**

| 项目 | 竖屏 | 横屏 |
|---|---|---|
| 导航 | 底部浮动胶囊 48pt | **左侧竖向导轨 56pt** |
| 顶栏 | 32pt | 32pt |
| 按钮高度 | 26–30pt | 26–30pt |
| 搜索页 | 上下堆叠 | **左控制列 / 右结果表 双栏** |
| 设置页 | 单列 | **双列** |

按钮统一 `H5GGBtn()`：圆角 = 高度 × 0.30（最大 9），字号 12，自动缩字，
深色底自动切白字、亮色底自动切深字。

---

## 5. 为什么之前不支持「改善 / 联合 / 临近」搜索，类型也不全

### 5.1 类型不全

底层 `MemScan.h` 其实早就支持 `I8/U8/I16/U16/I32/U32/I64/U64/F32/F64`
（`JJ_Search_Type_Len[]` + `JJMatch()` 全部实现），
`h5gg.h` 的 `H5GGFastGGType()` 也能解析全部。

**真正的问题在 UI 层**：`H5GGSearchVC` 里写死了

```objc
[[UISegmentedControl alloc] initWithItems:@[@"I32",@"F32",@"I64",@"F64",@"U32"]]
```

只有 5 个类型，且 **完全没有字符串类型**（引擎侧也没有字符串扫描）。

v9：

- UI 改为可横向滚动的 11 个类型胶囊：`I8 U8 I16 U16 I32 U32 I64 U64 F32 F64 STR`；
- 引擎新增 `JJScanString()`（UTF-8 / UTF-16LE、可选大小写敏感、`memchr` 首字节过滤）；
- `getResults` 对字符串结果按 UTF-8 读回，表格直接显示文本；
- `h5gg.searchString(value, encoding, caseSensitive, from, to)` 已导出到 JS。

### 5.2 改善搜索（refine）

引擎本来就有 `ScanAgain()`，`JJScanMemory` 在 `firstScanDone` 时自动走筛选。
问题是**入口语义坏了**：

```objc
// 旧代码：即使只是改善搜索，也强制要求 range 非空
if(!([value length] && [type length] && [memoryFrom length] && [memoryTo length])) {
    alert(@"数值搜索:参数有误"); return;   // ← 你截图里那条报错
}
// 且要求必须以 0x 开头
if(![memoryFrom hasPrefix:@"0x"] || ![memoryTo hasPrefix:@"0x"]) { ... return; }
```

而 UI 把空范围传成了 `@""`（`rangeField.text ?: @"0"` 对空字符串不生效），
于是第一次搜索就报「参数有误」。

v9：

- 范围参数可为空，自动回退到**设置页的全局范围**；
- 自动补 `0x` 前缀；
- UI 拆成明确的 **搜索（清空后全新扫描）** 与 **改善（沿用结果集筛选）**；
- 类型与上次不一致时提示改用「搜索」，避免拿数值结果做字符串筛选。

### 5.3 联合搜索（group）

旧引擎完全没有多值连续匹配能力，`JJNearBySearch` 只是"在已有结果附近找值"。

v9 新增 `JJScanGroup()` / `ScanAgainGroup()`：

- `pattern` 为 `count × sizeof(type)` 字节，按类型对齐逐值比较（浮点走容差）；
- UI 走「联合」按钮，输入 `100;200;300`；
- 单次上限 32 个值，避免长模式在全内存扫描时过慢。

### 5.4 临近搜索（nearby）

引擎有 `JJNearBySearch()`，但 UI 把范围写死成 `0x1000`、且没有前置校验，
结果为空时只弹一句报错。

v9：点击「邻近」弹出输入框（默认 `0x1000`），校验 2~4096，结果为空时提前提示。

### 5.5 搜索上下限 / 浮点范围

旧版范围输入框在搜索页每次手填，浮点误差只有 JS API、没有 UI。

v9：集中到**设置页**：

- 搜索下限 / 上限（十六进制，`NSUserDefaults` 持久化，`h5gg.setSearchRangeFrom:to:`）；
- 浮点误差（`h5gg.setFloatTolerance:`，clamp 到 100000 上限，避免容差过大把整片内存命中）；
- 清空结果 / 切换目标进程后会自动恢复容差（旧版会被重置为 0，这是一个隐藏 bug）。

---

## 6. 性能相关改动

| 项目 | 说明 |
|---|---|
| 字符串搜索 | `memchr` 首字节过滤 + 命中 vector 复用（不每块重新分配）；分块推进留 `len-1` 重叠，跨块不漏匹配 |
| 数值搜索 | 沿用 v8 的零拷贝 `RegionAccessor`、分块 1MB、连续结果集、400 万条上限、页保护缓存 |
| 结果表 | 最多取 500 条展示，避免 `getResults` 在动画/旋转时反复分配 |
| 布局 | 所有页面 `layoutSubviews` 纯 frame 计算，无 AutoLayout 约束求解开销 |
| 旋转 | 旋转回调只重算面板矩形与页面 frame，不再触发全量 `refresh`（旧版会重建结果表） |

---

## 7. 与 VansonMod 的对照

参考项目 [VansonMod-MiMo-AI](https://github.com/NmrodZ/VansonMod-MiMo-AI) 的关键设计，本版已对齐：

| VansonMod | 本版实现 |
|---|---|
| 底部多 Tab（可长按重排） | 底部浮动玻璃胶囊（6 Tab）；横屏自动切左侧导轨 |
| 设置页集中管理 search range / float tolerance / result limit | 设置页集中管理搜索上下限、浮点误差（结果上限固定 400 万，防止 OOM） |
| 精确 / 模糊 / 分组 / 范围 / 邻近 搜索 | 新搜索 / 改善 / 联合(分组) / 邻近 + 字符串搜索 |
| iPad 分屏 / 横屏 / Stage Manager | 面板矩形由 `WindowManager` 在旋转/分屏时重算，页面流式重排 |

---

## 8. 验证清单

- [x] `Tweak.mm` 单独编译通过（clang, arm64-apple-ios13.7）
- [x] 全量构建通过，`H5GG.dylib` 为 arm64 Mach-O、`ldid` 签名
- [x] deb 版本 `9.0.0-glassui`，包内 dylib 与交付 dylib MD5 一致
- [x] 新增符号已编入：`searchString` / `searchGroup` / `setSearchRangeFrom` / `getSearchConfig` / `H5GGAlertView` / `nativeAlert` / `nativeConfirm` / `nativePrompt` / `glassShell`
- [x] 源码包完整
