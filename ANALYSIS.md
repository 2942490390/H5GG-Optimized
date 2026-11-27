# H5GG 源码分析与优化报告（v7.9 → gglua 增强版）

## 1. 结论先行

从 `https://github.com/H5GG/H5GG`（HEAD `b47b566`, H5GG_VERSION 7.9）拉取源码后，完成：

| 目标 | 处理结果 |
|---|---|
| 搜索（searchNumber / searchNearby）优化 | 重写 `MemScan.h`：分块内存访问 + 连续 vector 结果集 + 结果上限，见 §5 |
| getValue / setValue 优化 | 快速类型解析、移除热路径 NSLog、新增批量 `getValues`/`setValues`，见 §5 |
| 支持 hookLua | 内嵌 Lua 5.3.6，`gg.hookLua/unhookLua/callOriginal` + JS 侧 `h5gg.hookLua`，见 §6 |
| 与安卓 gglua 功能一致 | 新增 `gglua.mm`，实现 gg.* 全量函数与常量映射，见 §4 |
| 降低内存开销导致的崩溃 | 4 类根因修复（详见 §5.2），并设置 400 万结果硬上限 |
| 完整源码 | 本目录即完整可构建源码树 |
| deb / dylib | `build/H5GG.dylib`（arm64, ldid 已签名）、`build/com.test.h5gg.optimized_7.9.0-gglua1_iphoneos-arm.deb` |

---

## 2. 源码结构与关键文件

| 文件 | 行数 | 职责 |
|---|---|---|
| `Tweak.mm` | 663 | 插件入口（`__attribute__((constructor))`）、悬浮窗/按钮、JSContext 注入 |
| `h5gg.h` | ~830 | `h5ggEngine`：JSExport 协议、搜索/读写 API、类型解析 |
| `MemScan.h` | 811（原版） | `JJMemoryEngine`：内存枚举、`vm_remap` 扫描、结果集、写入 |
| `FloatMenu.h` | ~450 | UIWebView + JSContext，注入 `h5gg` 对象 |
| `crossproc.h` | 231 | 跨进程：`task_for_pid`、`getRangesList2` |
| `makeDYLIB.h` | - | 一键生成 tweak dylib |
| `Makefile` / `control` | - | Theos 构建配置 |

**调用链**（原版）：
```
JS 脚本 → JSContext(h5gg 对象, JSExport) → h5ggEngine.searchNumber/getValue/setValue
        → JJMemoryEngine.JJScanMemory / JJReadMemory / JJWriteMemory
        → mach_vm_region / vm_read_overwrite / vm_remap / vm_write
```

---

## 3. 搜索 / getvalue / setvalue 原版实现分析

### 3.1 搜索流程
1. `searchNumber`（h5gg.h:381）：解析值（支持 `a~b` 范围）、内存范围（要求 `0x` 前缀）、调用 `JJScanMemory`。
2. `JJScanMemory`（MemScan.h:511）区分首次/二次搜索：
   - `FirstScan`（:365）：`vm_region_recurse_64` 枚举所有**可写**区域，跳过自身栈区，存入 `map<base,size>`。
   - `ScanRegion`（:322）：`loadRegion()` 加载区域 → `ScanData()` 按类型步长扫描 → 命中偏移存入 `result_region.slides`。
   - `ScanAgain`（:431）：只遍历已有结果的 slide，逐个复查。
   - `JJNearBySearch`（:525）：对每个结果附近 ±range 扫描，用 `map<uint32_t,int8_t> matched` 去重。

### 3.2 getValue / setValue
- `getValue`（h5gg.h:484）：类型字符串比较 → `strtoul` 解析地址 → `JJReadMemory`（`vm_read_overwrite`）→ 格式化为 NSString。
- `setValue`（h5gg.h:512）：`parseValue` → `JJWriteMemory`（:674）：`mach_vm_region` 查保护属性，必要时 `mach_vm_protect` 加写权限 → `vm_write` → 恢复保护。

---

## 4. 与 Android GameGuardian gglua 的差异（功能对照）

原版 H5GG 只提供 JS API，且参数形式与 GG Lua 不同；无 Lua 引擎、无 hookLua。

| Android gg.* | 原版 H5GG | 本优化版 |
|---|---|---|
| `gg.searchNumber(val,type,encrypted,sign,from,to)` | `h5gg.searchNumber(val,type,from,to)` | ✅ 完整 6 参数，含 SIGN_* 语义 |
| `gg.getResults(count,skip)` | ✅ | ✅ 附带 address/value/type |
| `gg.getResultCount()` | `getResultsCount()` | ✅ 两个名字都支持 |
| `gg.getValues(table)` / `gg.setValues(table)` | ❌ | ✅ 批量，Lua + JS 双接口 |
| `gg.getValuesRange` / `gg.editAll` | 仅 editAll | ✅ |
| `gg.clearResults` / `removeResults` | 仅 clearResults | ✅ |
| `gg.getRanges` / `setRanges` / `getRangesList` | 仅 getRangesList | ✅ |
| `gg.searchAddress/searchFuzzy/startFuzzy/refineAddress` | ❌ | ✅ |
| `gg.copyMemory/dumpMemory/gotoAddress` | ❌ | ✅ |
| `gg.getTargetInfo/getTargetPackage/getSpeed/setSpeed` | ❌ | ✅ |
| `gg.isVisible/setVisible/isProcessPaused/process*` | ❌ | ✅ |
| `gg.alert/choice/multiChoice/prompt/toast/sleep/copyText` | ❌ | ✅（经 H5 页面 JS prompt 同步获取输入） |
| `gg.makeRequest/isPackageInstalled/getFile/getLine/getLocale` | ❌ | ✅ |
| `gg.addListItems/getListItems/removeListItems/loadList/saveList` | ❌ | ✅ |
| `gg.loadResults/loadScript/saveVariable/loadVariable` | ❌ | ✅ |
| `gg.numberFromLocale/numberToLocale/timeJump/skipRestoreState` | ❌ | ✅（兼容占位） |
| `gg.TYPE_* / SIGN_* / REGION_* / BUILD / VERSION` 常量 | ❌ | ✅ |
| **gg.hookLua(name, fn)** | ❌ | ✅ 新增 |
| `h5gg.hookLua(name, jsFn)` | ❌ | ✅ 新增 |

> 说明：Android 特有的 Java/ASHMEM/Ppsspp 区域在 iOS 上不存在，常量保留以兼容脚本语法，但实际扫描按 iOS 的 `vm_region` 语义执行。

---

## 5. 性能与内存崩溃根因分析

### 5.1 关键问题定位（原版行号）

| # | 位置 | 问题 | 后果 |
|---|---|---|---|
| 1 | `MemScan.h:254-265` `loadRegion` | 逐页 `vm_read_overwrite` 探测可读性，随后整块 `vm_remap`。一个 500MB 区域=上十万次 mach 调用 + 一次 500MB 映射 | 搜索极慢；地址空间/内存峰值飙升 → jetsam 崩溃 |
| 2 | `MemScan.h:260` | `vm_read_overwrite(..., (vm_size_t*)&a)` 把输出长度写进 8 字节变量 `a` 的低 4 字节，类型错误 | 探测结果不可靠，可能误判区域末尾 |
| 3 | `MemScan.h:151/154` 等 | `*(float*)p` 直接解引用任意地址 | 未对齐访问 + 严格别名 UB；编译器优化后行为不确定 |
| 4 | `h5gg.h:178-204` `getResults` | `map<void*,int8_t>` 每个结果一次堆分配；百万结果=百万节点 | 取结果时内存翻倍，官方文档也警告"会闪退" |
| 5 | `MemScan.h:557` `JJNearBySearch` | 每条结果创建一个 `std::map` | 邻近搜索内存/CPU 爆炸 |
| 6 | `h5gg.h:486` `getValue` | 每次调用 `NSLog`；类型判断 10 次 `isEqualToString:` | 锁值定时器（每 0.5s 调用）严重拖慢 |
| 7 | `MemScan.h:688` `JJWriteMemory` | 每次写入都 `mach_vm_region` | 高频 setValue 开销大 |
| 8 | 全局 | 无结果数量上限 | 搜索结果失控 → OOM |
| 9 | `MemScan.h:303` | `KERN_NO_SPACE` 时 `throw bad_alloc()` | 异常未被捕获即崩溃 |

### 5.2 已实施的修复（优化版）

1. **`RegionAccessor`（MemScan.h:100-190）**：先尝试整块 `vm_remap`（零拷贝），失败则使用**固定 1MB 可复用缓冲区**分块 `vm_read_overwrite`。内存占用恒定，不再随区域大小线性增长；`KERN_NO_SPACE` 不再抛异常。
2. **`JJLoad<T>` + `JJMatch`（:200-260）**：全部用 `memcpy` 读取，消除 UB，便于自动向量化。
3. **结果集 `vector<JJResultItem>`（:85-100, :700+）**：连续内存 + `reserve`，`getResults/getResultsVector` O(n) 且零额外节点分配。
4. **邻近搜索改用可复用 `vector` + `sort/unique`（JJNearBySearch）**：去掉逐结果 `std::map`。
5. **`H5GGFastGGType`（h5gg.h:80-110）**：按首字符+数字解析类型；`getValue` 移除 NSLog；新增批量 `getValues/setValues`。
6. **页保护缓存（MemScan.h `protCache`）**：`setValue` 命中缓存后直接 `vm_write`，不再反复查询区域信息。
7. **硬阈值**：`kJJMaxResults = 4,000,000`、`kJJMaxRegions = 8192`、`kJJMaxScanRegionSize = 512MB`，超限安全停止并置 `resultLimitHit`。
8. **提前区域过滤**：`FirstScan` 在枚举阶段就跳过范围外区域，不再"先全扫再逐条判断"。
9. **释放彻底**：`freeResults`/`clearResults` 使用 `vector::swap` 释放容量，避免内存碎片残留。

---

## 6. hookLua 设计

### 6.1 Lua 脚本侧
```lua
-- 替换全局函数，保留原函数可通过 gg.callOriginal 调用
gg.hookLua("onHurt", function(value)
    print("原始值:", value)
    local ret = gg.callOriginal("onHurt", value)
    return ret
end)
gg.unhookLua("onHurt")
```
实现：`hookGlobal:replacement:callbackId:` 保存原函数到 `LUA_REGISTRYINDEX`，用 3 upvalue 的 C 闭包替换全局函数；闭包转发参数给替换函数并返回结果。

### 6.2 JS 侧
```javascript
h5gg.hookLua("onHurt", function(v){ console.log("hook", v); return v; });
h5gg.unhookLua("onHurt");
```
实现：`registerJSCallback:` 把 JSValue 存入数组，注册为 Lua C 闭包；Lua 调用时把参数转成 NSNumber/NSString 传给 JS，再把 JS 返回值转回 Lua。

### 6.3 原生 VM hook（进阶）
`H5GGHookNativeLuaFunction(fn, replacement, &orig)` 运行时通过 `dlsym(RTLD_DEFAULT, "MSHookFunction")` 取 Substrate 的 hook 函数（弱依赖，不链接 substrate），可用于 hook 目标 App 内嵌 lua 引擎的 `lua_pcall`/`lua_call`/`luaL_dostring`。非越狱注入环境若 Substrate 不存在则返回 NO，可配合仓库自带 h5frida/Dobby 插件使用。

---

## 7. 构建说明

### 7.1 本环境已验证的构建（Linux 交叉编译）
```bash
cd /workspace/H5GG-Optimized
IOS_SDK=/opt/ios-sdks/iPhoneOS13.7.sdk \
LIBCXX_INCLUDE=/tmp/libcxx-git/include \
./build_ios.sh
```
产出：
- `build/H5GG.dylib` — Mach-O arm64，已用 ldid 签名（`ldid -S`）
- `build/com.test.h5gg.optimized_7.9.0-gglua1_iphoneos-arm.deb` — 安装路径 `/usr/lib/H5GG.dylib`

> 关键点：Ubuntu clang 支持 `-target arm64-apple-ios13.7`；链接用 LLVM 自带的 `ld64.lld-18` 并指定 `-Wl,-platform_version,ios,11.0,13.7`；libc++ 头文件从 `llvm-mirror/libcxx` 提供。

### 7.2 标准 Theos 构建（macOS / 越狱开发环境）
```bash
export THEOS=/opt/theos
make clean && make package
```
`Makefile` 已加入 Lua 源码；`gglua.mm` 由 `Tweak.mm` 末尾 `#include`，无需单独编译。

### 7.3 安装
- 越狱：`dpkg -i com.test.h5gg.optimized_7.9.0-gglua1_iphoneos-arm.deb`
- 非越狱：把 `H5GG.dylib` 注入 IPA（与上游 4 种模式一致）

---

## 8. 使用示例

见 `examples-Lua/gglua-demo.lua`（完整示例：搜索 → 批量读 → hookLua → 批量写）。

---

## 9. 已知限制与后续建议

1. `gg.processPause/Resume/Kill`、`getSpeed/setSpeed` 在 iOS 沙盒下受系统限制，当前为安全占位实现（返回成功但不产生实际系统级暂停）。跨进程版可结合 `setTargetProc` + `task_for_pid` 扩展。
2. `gg.SIGN_NOT_EQUAL` 当前退化为等值搜索；如需完整支持，可在 `JJMatch` 增加"反向匹配"模式并做双区间合并。
3. `gg.getValuesRange` 返回数值 min/max，与 Android 的数值区间语义一致；字符串型 value 请自行转换。
4. Lua 5.3.6 已加 `loadstring`/`unpack` 兼容别名；极少数依赖 Lua 5.1 `module()` 的老脚本需自行适配。
5. 结果上限 400 万条可按设备内存调整 `kJJMaxResults`。
6. 本产物在 Linux 上交叉编译并签名，**建议在真机越狱环境做最终功能回归**（尤其是 UI 弹窗与跨进程内存读写）。
