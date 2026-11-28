# H5GG v15.2 — 多个页面交互修复（小版本）

## 1. 桥接页「扫描状态」候选弹窗文字重叠 / 无法滚动

- **根因**：`H5GGActionSheetView.layoutInBounds` 把所有候选项（16 个 `lua_State`）压进一屏，
  行高被压缩到 30pt，标题与副标题标签重叠，底部项被裁掉且没有滚动视图。
- **修复**：新增独立的 `UIScrollView.rowScroll` 承载候选项；行高固定 44pt，卡片总高设上限，
  超出部分在滚动视图内上下滑动。候选地址完整可读、可滚到底。

## 2. 设置页深浅色 / 跟随系统识别错误，Tab 无滑动液态玻璃效果

- **根因**：`H5GGTheme.isDark` 在「系统」模式用 `UITraitCollection.currentTraitCollection`，
  在自定义 window / 异步 block 下返回默认 Light，导致识别错误；主题选择未持久化；
  Tab 选中胶囊直接 `frame=` 跳位，无动画。
- **修复**：
  - 「系统」模式改用 `[UIScreen mainScreen].traitCollection.userInterfaceStyle`（真实系统外观）。
  - `setStyle:` 写入 `NSUserDefaults`，`loadSavedStyle` 在首次安装原生 UI 时恢复。
  - TabBar 选中胶囊改为 ` UIView animateWithDuration + usingSpringWithDamping` 弹簧滑动，
    目标位置由 `pillFrameForIndex:` 统一计算，液态玻璃随动。

## 3. 临近搜索弹窗总显示精确搜索的值

- **根因**：调用点 `showNearbySheet` 把 `self.valueField.text`（精确搜索框的值）传给弹窗，
  弹窗的 `value.length ? value : lastValue` 永远取到精确值，忽略"上次临近输入"。
- **修复**：调用点改传 `nil`。弹窗首次打开为空由用户填写；确定后记录到 `lastValue`，
  下次打开回填上次临近值；改成新值再确定则更新记忆。与精确搜索值完全解耦。

## 4. 内存页「跳转」后看不到高亮地址 / 无滚动动画

- **根因**：基准行位于第 `beforeRows`(256) 行，`refresh` 只 `reloadData` 不滚动，
  跳转后表格停在最顶部（基准地址之前 256 行），看不到高亮行。
- **修复**：新增 `scrollToBaseAnimated:`，跳转后把基准行滚到可视中部并做一次闪烁高亮动画；
  本地 `doJump` 与跨页 `jumpToAddress:` 都调用。

## 5. 脚本运行页新增「从设备文件夹选择」js/html

- `pickScriptFile` 原生文件选择器此前已实现但 H5 页面未接入。新增入口调用
  `h5gg.pickScriptFile(callback, ['public.source-code','public.html',...])`，
  选中后读取文件内容：`.html` 走 `openHTML`、`.js` 走 `openJS`。

## 6. 打开在线地址弹窗不可输入 / 卡死崩溃

- **根因**：运行页面的 `prompt`（HTML 源码、网址、保存文件名）走同步 `promptSync`。
  JS 在 WebThread 用信号量等主线程弹窗，而主线程可能正 `stringByEvaluatingJavaScriptFromString`
  等 WebThread → 互相等待死锁，表现为输入框不可输入、页面卡死最终崩溃。
- **修复**：新增异步原生输入 `h5gg.promptAsync(msg, def, callback)`：弹窗在主线程异步显示，
  结果通过 JSValue 回调切回 WebThread 执行，全程不阻塞 WebThread。
  HTML 源码 / 在线地址 / 保存文件名三处全部改用异步输入，并校验 URL 以 http(s) 开头。

## 7. HTML 运行为整个窗口切换 + 长按悬浮球切回

- Runner 的 container 已经是整个 host window（frame=host.bounds，bring 到最前），
  但这样会把悬浮球盖住，导致「长按悬浮球切回」失效。
- **修复**：给 FloatButton 固定 tag `0x48554747`，`ensureContainer` 挂上 container 后
  按 tag 找到悬浮球并重新 `bringSubviewToFront`，保证全屏 HTML 时长按仍可切回主界面；
  Runner 关闭时清空 JSContext 所有 h5gg 别名，避免从 HTML 切回的内存泄漏（v15 已做，保留）。

## 版本

升至 `15.2.0-studio`。产物：dylib / deb / TrollStore tipa / 源码包 / 校验和。
`build_ios.sh`、`build_trollstore.sh` 均 EXIT=0；tipa 内 dylib 与独立 dylib MD5 一致。
