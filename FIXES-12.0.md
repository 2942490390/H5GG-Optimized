# FIXES 12.0 — 崩溃 / 邻近搜索 / 对比度 / 多类型数值

v12 处理的是 v11 交付后暴露出来的 8 类问题。每节按「现象 → 根因（代码级）→ 修复」组织，
所有结论都在本仓库源码里可核对（附文件与函数名）。

| # | 你反馈的现象 | 根因一句话 | 章节 |
|---|---|---|---|
| 1 | 桥接页点「初始化」就崩 | JS 在 WebThread 里创建 UIView；符号表解析读了 shared cache 未映射的地址 | §1 |
| 2 | 脚本页同样崩 | Lua 栈被非主线程操作 / 调用约定按 5.1 传给 5.2 的 `lua_pcallk` | §2 |
| 3 | 浅色深色都看不清字 | 玻璃没有实色底，前景色是"固定白/固定灰"，不随背景亮度走 | §3 |
| 4 | 邻近搜索只能搜一次 | 0 命中时把**旧结果集删掉了**，所谓"回滚"回滚到空集 | §4 |
| 5 | 搜索卡顿、偶尔闪退 | 扫描在主线程；`clearResults` 直接 `delete` 引擎；`mach_vm_region` 的 in/out 参数只在循环外初始化了一次 | §5 |
| 6 | 内存页只能看一种类型 | 类型是单值 `self.type`，没有"同址多类型"的数据通路 | §6 |
| 7 | 指针链要"模块名+基址+偏移" | 结果只带了 `+0x…` 偏移，没有模块基址字段 | §7 |
| 8 | 主题切换后颜色还是错的 | 颜色在控件创建时就写死成 `CGColor`，只改 tint 不重建无效 | §8 |

---

## 1. 桥接页点「初始化」崩溃

这一条其实是**两条独立的崩溃路径**，日志里都出现过。

### 1.1 WebThread → UIKit（你提供的崩溃栈）

**现象**：桥接页点「初始化」立刻闪退，崩溃栈顶是 `-[H5GGRunner ensureContainer]`：

```
-[H5GGRunner ensureContainer]
-[H5GGRunner runHTML:title:]
-[h5ggEngine openHTML:title:]
JavaScriptCore …
```

**根因**：`h5gg.openHTML()` 是被 **UIWebView 的 JS 上下文**调用的，而 UIWebView 的 JS 跑在
**WebThread**（一条独立的二级线程），不是主线程。`ensureContainer` 里做的事情全是主线程专属：
`[[UIView alloc] initWithFrame:]`、往 `UIWindow` 上 `addSubview:`、创建 `UIWebView` 并
`loadHTMLString:`。UIKit 在主线程之外被调用，轻则 `CALayer` 断言，重则直接 `EXC_BAD_ACCESS`。

更隐蔽的一点：**不能**用 `dispatch_sync(主线程)` 去救。主线程此刻很可能正卡在
`stringByEvaluatingJavaScriptFromString:` 里等 WebThread 返回，而 WebThread 又在等主线程 →
经典双向死锁，表现为"点了没反应，几秒后 watchdog 杀掉"。

**修复**（`H5GGRunner.h`）：所有公开入口统一 marshal 到主线程，且**只用 `dispatch_async`**：

```objc
- (void)runHTML:(NSString*)html title:(NSString*)title
{
    NSString* h = [html isKindOfClass:NSString.class] ? [html copy] : @"";
    NSString* t = [title isKindOfClass:NSString.class] ? [title copy] : @"HTML";
    if ([NSThread isMainThread]) [self _runHTML:h title:t];
    else dispatch_async(dispatch_get_main_queue(), ^{ [self _runHTML:h title:t]; });
}
```

`runURL:` / `runJavaScript:` / `close` 同样处理；`_runHTML` / `_runURL` / `_runJavaScript`
内部再断言一次 `isMainThread`，任何以后新增的调用点都不可能绕过这道闸门。

另外补了三处配套：

- `_closing` 闸门：关闭过程中迟到的 `dispatch_after` 回调不再往已释放的 `UIWebView` 上写 JS
  （旧代码用 `dispatch_after` 注入 `h5gg`，关闭后回调仍会执行 → 野指针）。
- 注入判空：`ctx[@"window"][@"h5gg"] = nil` 在 `h5gg` 为 `nil` 时会写非法值，改成先判空。
- 右上角 ✕（tag 9003）+ `runnerDidClose` 代理，返回路径不再依赖长按。

### 1.2 LC_SYMTAB 解析越界

**现象**：同一页面第二次点「初始化」也崩，栈在 `discoverFunctionsViaSymtab`。

**根因**：`LC_SYMTAB` 的 `symoff` / `stroff` 是**文件内偏移**，而 dyld shared cache 里的
image 是按 vmaddr 映射的，`hdr + symoff` 落在一个根本没有映射的地址上；直接解引用
`nlist` 数组就是 `EXC_BAD_ACCESS`。v11 只校验了 `hdr` 本身可读，没校验符号表区间。

**修复**（`LuaBridge.mm`）：

```c
static BOOL H5GGIsReadableRange(uint64_t addr, uint64_t len)
{
    if (!addr || !len) return NO;
    uint64_t end = addr + len, cur = addr & ~0xFFFULL;
    int guard = 0;
    while (cur < end && guard++ < 1024) {
        mach_vm_size_t size = 0; vm_region_basic_info_data_64_t info; mach_port_t object = 0;
        mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
        mach_vm_address_t region = cur;
        if (mach_vm_region(mach_task_self(), &region, &size, VM_REGION_BASIC_INFO_64,
                           (vm_region_info_t)&info, &count, &object) != KERN_SUCCESS || !size)
            return NO;
        if (region > cur) return NO;                       // 中间有空洞
        if (!(info.protection & VM_PROT_READ)) return NO;  // 不可读
        cur = region + size;
    }
    return cur >= end;
}
```

再叠四道限制：

| 限制 | 值 | 作用 |
|---|---|---|
| `nsyms` 上限 | 800000 | 损坏的 header 不会让我们去遍历天文数字条符号 |
| `symoff` / `stroff` 下限 | 0x1000 | 跳过 Mach-O 头部区域内不可能出现的取值 |
| 系统库跳过 | `/usr/lib`、`/System`、`/Developer`、JavaScriptCore、WebKit、自身 | 这些库符号多且用不上，扫它们只是纯耗时 + 风险 |
| 只扫一次 | `_symtabDone` / `_symtabFound` | v11 每次点「初始化」都全量重扫，越点越慢 |

`nlist` 遍历前还有一层快筛：`nm[0..3]` 必须命中 `lua_` 的前缀字节（`'l','u','a','_'`），
数组越界读到的随机数据基本过不了这一关。

---

## 2. 脚本页崩溃

**现象**：脚本页（Lua 控制台 / `h5gg.runLua`）执行时报 `EXC_BAD_ACCESS`，或直接卡死后闪退。

**根因三条**：

1. **`lua_State` 是单线程的**。Lua 没有内置锁，两个线程同时 `lua_pcall` 会把栈指针写坏。
   桥接的 `executeCode` / `callFunction` / `getGlobal` 可能在任意队列被调（JS 线程、扫描队列）。
2. **调用约定按版本不同**。5.1 是 4 参 `lua_pcall`，5.2+ 是 6 参 `lua_pcallk`
   （`func, nargs, nresults, errfunc, ctx, k`）。v11 无条件按 5.1 传参，在 5.2 的宿主上
   第 4 个参数被当成 `errfunc` 指针 → 跳到随机地址。
3. **失败后套错误偏移**。`luaBridgeInit(@"auto")` 符号发现失败时会退回 `sky-7.9` 的硬编码偏移，
   那组偏移对不上当前版本的二进制，等于把 `lua_pcallk` 指到别的函数上。

**修复**（`LuaBridge.mm`）：

```c
static BOOL H5GGRunOnMainSync(dispatch_block_t block, NSTimeInterval timeout)
{
    if (!block) return NO;
    if ([NSThread isMainThread]) { block(); return YES; }
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    dispatch_async(dispatch_get_main_queue(), ^{ block(); dispatch_semaphore_signal(sem); });
    return dispatch_semaphore_wait(sem,
        dispatch_time(DISPATCH_TIME_NOW, (int64_t)(timeout * NSEC_PER_SEC))) == 0;
}
```

- 非主线程调用时切到主线程执行，**4 秒超时**（脚本里如果有同步 JS 回调，宁可返回
  "执行超时"也不把主线程拖死）。
- `executeCode` / `callFunction` 外层包 `@synchronized (self)` + `@try/@finally`，
  即使 Lua 侧抛错也能把栈恢复回去（`lua_settop(L, oldTop)`）。
- `pcall` 分派：

```objc
int st = (_luaVersion == 51)
       ? _pcall(L, 0, 0, 0)
       : _pcallk(L, 0, 0, 0, NULL, NULL);
```

- **删掉 sky-7.9 偏移兜底**。`luaBridgeInit:@"auto"` 现在只走 `useProfile:@"generic"` 的
  符号发现；找不到就如实报错，不再"猜一个函数指针"。

- `setLuaVersion:` 只记录版本，不再触发 `resolveFunctions`。v11 每点一次版本下拉框就把
  全进程符号表重扫一遍 —— 这一条也是"脚本页卡顿"的主要来源之一。

---

## 3. 浅色 / 深色都看不清

**现象**：v11 只修了深色模式，浅色模式下次要文字依旧糊；深色下遇到明亮游戏画面也还是发灰。

**根因**：v11 的做法是"给玻璃加一层黑色压暗"，然后**把前景色写死成白/浅灰**。
这套逻辑只在"背景一定暗"时成立。浅色主题下压暗层变浅，写死的白色文字就消失了；
反过来在深色主题里，游戏画面是高亮蓝天时，压暗层又被后面的亮色抬起来。

问题的本质是：**前景色没有跟背景亮度联动**，而且玻璃本身**没有实色填充**（只有 tint 渐变 +
模糊），透光率不可控。

**修复**（`H5GGUIBase.h`）：

1. `H5GGGlassView` 增加一个**真正的填充层** `_fillLayer`，`layoutSubviews` 里上色：

   ```objc
   _fillLayer.backgroundColor = [H5GGTheme panelFill].CGColor;
   ```

   `panelFill` 深色是 `0.055/0.067/0.098 @ 0.90`（近乎不透明的深蓝黑），浅色是
   `0.99 @ 0.94`。tint 层只保留品牌色的微弱染色（specular 从 0.34 降到 0.18），
   不再承担"压暗"职责 —— 透光率被锁死，背景再亮也影响不到文字对比度。

2. `H5GGAdaptiveText` 用 WCAG 公式现算前景色，而不是查表：

   ```objc
   static CGFloat H5GGChannelLum(CGFloat c) { return c <= 0.03928 ? c / 12.92 : powf((c + 0.055) / 1.055, 2.4); }
   static CGFloat H5GGRelLum(UIColor* c)    { return 0.2126*R + 0.7152*G + 0.0722*B; }
   // 与 panelFill 合成后，比较"用白字"和"用黑字"哪个对比度高
   ```

   `H5GGMakeChip` / `H5GGChip.setOn` 全部改走它，所以同一套控件在两种主题下都自动取到
   对比度更高的那一侧。

3. 语义色重新取（浅色下整体加深一档）：

   | Token | 深色 | 浅色 |
   |---|---|---|
   | `text` | `#FFFFFF` | `0.043`（近黑） |
   | `text2` | `0.812/0.847/0.914` | `0.235/0.275/0.349` |
   | `separator` | 白 12% | 黑 12% |

4. 代码控制台 `LuaConsole.h` 的输出区改成**实色底**（深色 `0.035/0.043/0.063`、浅色 `0.99`），
   字号 11，不再叠在玻璃上。

---

## 4. 邻近搜索为什么只能搜一次

这是 v11 修过但**没修干净**的一条。`JJNearBySearch` 里同时存在三个 bug，前两个叠起来就是你
看到的"只能一次"。

### 4.1 0 命中时把旧结果集删了（主因）

**根因**：v11 的收尾顺序是「先 `delete old`，再判断 `newCount == 0`」：

```cpp
delete old;
if (newCount == 0) {
    freeResults();          // 释放的是本轮的"空结果"
    result = new Result;    // 换成一个空结果集
    return 0;
}
```

旧结果集在上一步已经连同全部 `result_region` 一起 `delete` 了。所以这里的"回滚"回滚到的是
**空集**：第二次点邻近搜索，`result->count == 0`，直接提示"当前列表为空"。
只要第一次没命中（很常见：类型选错、范围太小），这个会话就再也用不了邻近搜索了。

**修复**：把"候选结果"和"当前结果"分开，只有**确认有命中**才销毁旧结果：

```cpp
Result* old  = result;
Result* next = new Result;          // 候选

for (每个 region) {
    vector<uint32_t> slides = region->slides;   // 快照，旧 result 全程只读
    ... 扫描命中写进 next ...
}

if (newCount == 0) {                // 0 命中：丢弃候选，旧结果原封不动
    for (r : next->regions) dropRegion(r);
    delete next;
    return 0;
}

for (r : old->regions) dropRegion(r);   // 收窄成功，此刻才释放旧结果
delete old;
result = next;
result->count = newCount;
return (int)newCount;
```

现在 0 命中可以无限次重试：换类型、加大范围，旧列表一直都在。

### 4.2 重叠窗口把旧地址丢了

**根因**：每个命中地址前后各开一个 `range` 大小的窗口，窗口天然重叠。v11 在窗口已经覆盖过
时用 `continue` 跳过 —— 跳过的不是"重复扫描"，而是**这一整个地址**，于是命中集里出现了
"明明附近有值却漏掉"的空洞。

**修复**：重叠时不是跳过，而是**把窗口起点往后续**：

```cpp
lo = lo / len * len;              // 与引擎的扫描对齐一致
if (lo < lastEnd) lo = lastEnd;   // 重叠部分不重扫，但地址不丢
if (lo >= hi) continue;
lastEnd = hi;
```

### 4.3 旧 region 从来没被 free（内存泄漏）

**根因**：v11 在循环里先把 `old->regions[i] = NULL` 转移所有权，成功路径上却**一个都没还**，
最后的清理循环因为全是 `NULL` 而空转。做一次邻近搜索就泄漏一整份旧结果集；几十万条结果的
场景连做两三次就是几百 MB —— 表现为"越搜越卡，最后闪退"。

**修复**：统一的 `dropRegion` lambda（`swap` 掉两个 vector 再 `delete`），成功路径逐个归还，
0 命中路径归还候选集。

---

## 5. 搜索卡顿甚至崩溃

### 5.1 扫描跑在主线程

**根因**：全内存扫描是同步调用，主线程被占住几秒 → 系统 watchdog 直接杀进程。

**修复**：`H5GGNativeUI.h` 的 `runSearchTask` 全部搬到串行队列，主线程只做三件事：
置 `busy`、按钮禁用、完成后回填结果表。扫描期间 `refresh` 直接 return（v11 会在扫描中
重入 `reloadData`，把 UITableView 刷成不一致状态）。

### 5.2 `clearResults` 把引擎删了

**根因**：v11 的 `clearResults` 是 `delete engine; engine = new …`。后台队列此刻可能正握着
旧引擎的 `this` 指针在扫，下一行就是 `EXC_BAD_ACCESS`。

**修复**（`h5gg.h`）：

```objc
self.engine->clearResults();   // 只清数据，不动对象
```

引擎内部所有结果集操作都加了 `std::recursive_mutex`（`MemScan.h` 的 `mtx`），
`JJScanMemory` / `JJScanString` / `JJScanGroup` / `JJWriteMemory` / `getResults*` /
`clearResults` 全部 `lock_guard`。用递归锁是因为 `JJWriteAll` 内部会回调 `getResults`。

### 5.3 `mach_vm_region` 只能扫到第一个 region

**根因**：`count` 和 `object` 是 **in/out 参数**，`mach_vm_region` 会改写它们。v11 在循环外
只初始化一次，第二圈传进去的 `count` 已不是 `VM_REGION_BASIC_INFO_COUNT_64`，调用失败 →
循环立刻结束 → "扫了一遍只找到一个区域"。

**修复**：`memset` + 重新赋值放进循环体：

```c
for (…) {
    vm_region_basic_info_data_64_t info; memset(&info, 0, sizeof(info));
    mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
    mach_port_t object = 0;
    …
}
```

同时给 `scanForLuaStates` 加了预算：最多 600000 次探针、跳过 >512MB 的映射，
返回文案里带扫描统计，方便判断"是不是根本没扫到"。

### 5.4 符号表重复扫描

见 §2 最后一条（`setLuaVersion:` 不再触发 `resolveFunctions`）与 §1.2（`_symtabDone`）。

---

## 6. 内存页：多类型同址实时数值

**需求**：勾选多种类型后，列表里**每一个地址**都要同时显示这几种类型的当前值，并且实时刷新。

**实现**（`H5GGMemoryUI.h`）：

- 状态：`selectedTypes`（默认 `I32` + `F32`，**上限 4 种**）、`type`（主类型）、
  `valuesByType`（`type -> 22 行读数`）、`primaryValues`（主类型那一列，用于右侧大字）。
- 交互：
  - **点**类型 chip = 叠加 / 取消（至少保留 1 种，超过 4 种给 toast）；
  - **长按** 0.45s = 设为主类型，主类型自动决定步进（i8→1、i16→2、i32/f32→4、i64/f64→8），
    这样"看 f32 时步进还是 4"这种别扭事不会发生。
- 数据：`reloadValues` 对每个已选类型各调一次 `[h5gg readRows:addrs type:t]`，22 个地址一次
  批量读，避免 22 次跨进程往返。
- 刷新：`liveTimer` 1 秒一次；**拖动表格 / 面板隐藏时跳过**（检查 `dragging` 与 `window`），
  不会跟滚动抢主线程。
- 渲染：`H5GGAddrCell` 新增 `twoLineSub`，副标题两行：

  ```
  +0   ·   UnityFramework+0x1F2A4
  i32 100   f32 1.4
  ```

  第一行是相对基准的偏移 + 所属模块，第二行是各类型读数（`H5GGTypeDisplay` 统一显示名）。

---

## 7. 指针链：模块名 + 基址 + 偏移

**需求**：结果要能直接拿去做偏移，而不是一串 `+0x…`。

**实现**：

- `h5gg.h` 的 `startPointerScan` 优先用真实的 dyld image 表（`H5GGCollectImages`，按
  `LC_SEGMENT_64` 的 vmaddr 求 min/max，名字取路径 basename），而不是 v11 的 region 列表。
  每个 image 同时记录 `base`（mach header 地址）—— 这才是"模块基址"，
  `start` 只是可执行段的起点，两者在带 `__PAGEZERO`/非零 `__TEXT.vmaddr` 的二进制上并不相等。
- 输出字段：`module`（动态识别出的模块名）、`moduleBase`、`moduleOffset`、`base`（指针槽地址）、
  `depth`、`hops`、`text`。
- 列表渲染（`H5GGMemoryUI.h`）：

  ```
  UnityFramework   基址 0x104ABC000
  +0x1F2A4   深度 3   槽位 0x104ABD0A0
  +0x1F2A4 → 0x16F2A3B40 +0x10 → 0x16F2A3C00
  ```

- `h5gg.getModuleList` / `moduleForAddress:` 同步改成优先 dyld image（带 `base`），
  远端进程才退回 region 列表。

---

## 8. 其它修复

| 问题 | 根因 | 修复 |
|---|---|---|
| 切主题后颜色还是旧的 | 颜色在控件创建时就写进 `CGColor` / `backgroundColor`，`themeChanged` 只改了 tint | 新增 `reloadForTheme` → `H5GGReinstallNativeUI(tab)`，保留面板 frame 与当前 Tab 重建控件 |
| 脚本页底部被 Tab 栏盖住 | `layoutContent` 用的是 `self.view.bounds`，没扣 Tab 高度 | 扣 `H5GGTabReserve` |
| Lua 控制台"运行成功却显示红字" | 成功分支仍读取并打印上一次的 `lastError` | 成功时不再读 `lastError`；`H5GGLuaConsoleExec` 包 `@try/@catch` |
| 桥接页初始化失败时什么都不显示 | `case 0` 只看 `ok`，不看 `error` | 失败时把 `st[@"error"]` 原样贴出来 |
| 指针链/内存页跳转后状态不刷新 | 跳转只改了 `base`，没同步 chip 与读数 | `jumpToAddress:type:` 统一 `syncChips` + `refresh` |
| 版本号四处手写、容易不一致 | `version.h` / `gglua.mm` / `control` / `build_ios.sh` 各写一份 | 统一 `H5GG_VERSION_STR`，`gg.VERSION`、`gg_version()`、包名、界面显示全部引用它 |

---

## 附：v12 构建与验证

```
$ ./build_ios.sh
  CC Tweak.mm
  CC LuaBridge.mm
  CC ldid-master/ldid.cpp
  … (lua-src/*.c)
==> 链接 dylib
==> 签名 (ldid)
==> 打包 deb
构建完成:
  dylib: build/H5GG.dylib
  deb:   build/com.test.h5gg.optimized_12.0.0-studio_iphoneos-arm.deb
```

- 目标：`arm64-apple-ios13.7`，`-mios-version-min=11.0`
- 产物：`H5GG.dylib`（arm64，ldid 签名）+ `com.test.h5gg.optimized_12.0.0-studio_iphoneos-arm.deb`
- 校验和见 `CHECKSUMS-12.0.0.txt`
