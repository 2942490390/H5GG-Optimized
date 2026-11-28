# GG-LUA-API 13.0 — 游戏内 Lua 钩子分析 · 与 Android GameGuardian 对齐

本文分两部分：

1. **你上传的「光遇 Lua 注入源码」到底是什么**（`FloatingWindowDylib.mm` + `Lua.dylib`），
   它和 `gglua` 为什么不是同一个东西；
2. **gglua 与 Android GameGuardian 的 API 对照**，每个函数的实现状态、iOS 差异、性能与错误处理。

---

## 一、游戏内注入的 Lua ≠ gglua

### 1.1 源码结构

| 文件 | 内容 |
|---|---|
| `FloatingWindowDylib.mm`（2073 行） | 注入进《光·遇》进程的 dylib：悬浮窗 + 事件目录 + **宿主 Lua 执行器** |
| `Lua.dylib`（1.0 MB, arm64） | 游戏自带的 Lua 模块（stripped，`nm` 里没有任何 `lua_*` 导出） |

`Lua.dylib` **没有导出符号**——这说明游戏的 Lua 是静态编进主二进制的（或导出表被剥了），
所以注入方拿不到 `dlsym("lua_pcallk")`，只能用**硬编码 RVA**：

```objc
gLuaGetTop     = base + kLuaGetTopRva;
gLuaSetTop     = base + kLuaSetTopRva;
gLuaToLString  = base + kLuaToLStringRva;
gLuaPCallK     = base + kLuaPCallKRva;   // 注意是 pcallk，确认 Lua 5.2
gLuaLoadString = base + kLuaLoadStringRva;
```

### 1.2 它怎么确认"这个指针真的是 lua_State"

这是整份源码里最值得抄的一段。`ValidateLuaMainState()` 按 **Lua 5.2 的 `lua_State` 内存布局**
逐字段校验（arm64）：

```c
struct LuaStateProbe {
    ...
    ptrdiff_t top;        // +16
    global_State* global; // +24
    CallInfo* callInfo;   // +32
    StkId stackLast;      // +48
    StkId stack;          // +56
    int stackSize;        // +64
};
static_assert(offsetof(LuaStateProbe, top) == 16, ...);
```

校验顺序（返回码 1~9 对应不同失败原因）：

1. 指针 8 字节对齐、可读；
2. `state.type == LUA_TTHREAD`；
3. `20 ≤ stackSize ≤ 1M`；
4. `global / stack / top / stackLast / callInfo` 非空且 `stack ≤ top ≤ stackLast + EXTRA_STACK*sizeof(TValue)`；
5. `stackLast == stack + (stackSize - EXTRA_STACK) * sizeof(TValue)`（**这条几乎无法伪造**）；
6. `global`、`stack`、`callInfo` 所在内存页的 protection 正确（`VM_PROT_READ`，栈还要 `WRITE`）；
7. `global->mainthread == candidate`（主线程 state 才执行）；
8. `global->version` 指向可执行文件里的固定地址，且值 `== 502.0`（Lua 5.2）。

`FindLuaMainState()` 先走"游戏单例 → luaState 字段"的直连路径，失败才扫描。

### 1.3 执行方式

```objc
int st = gLuaLoadString(L, script);              // luaL_loadstring
st = gLuaPCallK(L, 0, 0, 0, NULL, NULL);         // 6 参，5.2 的 pcallk
```

并且通过 `ExecuteLuaAsync()` 投递到**游戏自己的 runloop**（`FindGameRunLoop()` 用 `_CFRunLoopGet0`），
而不是在注入线程里直接跑——因为游戏对象（`game:eventBarn()` 等）只能在游戏线程碰。

### 1.4 它和 gglua 的关系

| | 游戏内 Lua 注入（FloatingWindowDylib） | gglua（本项目） |
|---|---|---|
| Lua VM | **游戏自己的 Lua 5.2**，共享游戏全部全局表 | 独立 `luaL_newstate()`（Lua 5.3），与游戏无关 |
| 能做什么 | 调 `game:*` 业务对象、触发游戏事件（源码里带 **1337 个事件 + 108 张地图**目录） | `gg.*` 内存搜索/读写/UI/文件 |
| 地址来源 | 硬编码 RVA（游戏一更新就失效） | `LC_SYMTAB` 符号发现 + 运行时校验（v12 起） |
| 崩溃风险 | 偏移错了 = 跳到随机函数 | 找不到符号就报错，不会猜 |
| 线程 | 必须回游戏 runloop | 独立 VM，任意线程（v12 起 Lua 调用串行化到主线程） |

**结论**：两者是互补关系，不能互相替代。要改游戏逻辑（斗篷能量、事件）用宿主桥接
（`gg.hostLua*` / `hookLua`）；要搜内存改数值用 `gg.*`。本项目两条路都保留。

v13 把 1.2 的校验思路吸收进了 `LuaBridge.mm` 的 `probeStateLayout:`：在原有的
"类型 + 栈区间 + protection"之外，按 Lua 5.2 的 arm64 布局再看三样东西 ——
`CommonHeader.tt == LUA_TTHREAD`、`stackSize ∈ [20, 1M]`、`stack ≤ top ≤ stackLast + 5*TValue`
且 `global` 可读。刻意**没有**照抄 `stackLast` 的精确等式和 `version == 502.0`：
那两条依赖具体编译常量，误杀真状态比漏判更糟。其他 Lua 版本（5.1/5.3）布局不同，直接跳过这一层。

---

## 二、gglua ↔ Android GameGuardian 对照

### 2.1 搜索

| 函数 | 参数（与 Android 一致） | 状态 |
|---|---|---|
| `gg.searchNumber` | `(text, type, encrypted, sign, from, to, limit)` | ✅ 全部实现；`encrypted=true` 明确报错（见 2.6） |
| `gg.refineNumber` | 同上 | ✅ 走引擎 `ScanAgain`，只扫上一轮结果 |
| `gg.searchAddress` | `(text, mask, type, sign, from, to, limit)` | ✅ 全掩码字节模式；新搜索不支持 `??` 通配（见 2.6） |
| `gg.refineAddress` | 同上 | ✅ 在现有结果上按掩码逐条过滤，支持 `??` |
| `gg.startFuzzy` | `(type, from, to, limit)` | ⚠️ 对**当前结果集**建快照（Android 是整块内存起步） |
| `gg.searchFuzzy` | `(difference, sign, type, from, to, limit)` | ✅ 比较快照与当前值的变化量，EQUAL/NOT_EQUAL/LESS/GREATER |
| `gg.searchPointer` | `(maxOffset, from, to, limit)` | ✅ 复用反向指针扫描器做一层，结果为指针槽地址 |

实现要点：

- **参数顺序严格按 Android**（v12 的 `searchNumber` 把 `sign` 读成第 4 个参数是对的，
  但 `searchAddress`/`refineAddress` 直接转调数值搜索，语义完全错了）；
- 支持 `"1.4~1.6"` 区间写法与 `SIGN_LESS_OR_EQUAL` / `GREATER_OR_EQUAL` 单边搜索；
- 浮点搜索设置 `1e-6` 容差，避免 `1.4` 与 `1.4000001` 判不中；
- 返回值：Android 无返回值，这里返回结果条数（脚本忽略也不影响）。

### 2.2 结果

| 函数 | 状态 | 说明 |
|---|---|---|
| `gg.getResults(maxCount, skip, addressMin, addressMax, valueMin, valueMax, type, fractional, pointer)` | ✅ | 9 个参数全支持（`pointer` 忽略）；`type` 字段现在返回**真实类型**（v12 恒为 DWORD） |
| `gg.getResultsCount` / `getResultCount` | ✅ | O(1) |
| `gg.editAll(value, type)` | ✅ | 批量写，带类型校验 |
| `gg.clearResults` | ✅ | 不再 `delete` 引擎（v12 崩溃根因） |
| `gg.removeResults(table)` | ✅ | 按地址移除 |
| `gg.loadResults(table)` | ✅ | v12 只是 `getResults` 的别名；现在真的把表装回结果集（`JJSetResults`） |
| `gg.getSelectedResults()` | ⚠️ | 返回空表（iOS 没有 GG 的结果勾选状态机，见 2.6） |

`JJSetResults` 的性能：地址先排序、再按 region 归组，10 万条只调用
`mach_vm_region` 十几次，而不是十万次。

### 2.3 值操作 / 保存列表

| 函数 | 状态 | 说明 |
|---|---|---|
| `gg.getValues(table)` / `gg.setValues(table)` | ✅ | 逐项读写，失败项保留原值 |
| `gg.getValuesRange(table)` | ✅ | 返回 `{start, end}` |
| `gg.addListItems` / `getListItems` / `removeListItems` / `clearList` | ✅ | **v12 全是 `return true` 的空壳**，现在有真实的列表存储 |
| `gg.loadList(file, flags)` / `gg.saveList(file, flags)` | ✅ | 文本格式 `0xADDR\tTYPE\tRAW\tFREEZE`，可用文本编辑器改 |
| `gg.saveVariable(v, file)` / `gg.loadVariable(file)` | ✅ | **v12 也是空壳**；现在把 Lua 值序列化成 `return {...}` 存盘，读回用 `luaL_loadstring` |

### 2.4 内存区域 / 进程 / 工具

| 函数 | 状态 |
|---|---|
| `gg.getRanges` / `setRanges` / `getRangesList` | ✅（`REGION_*` 位掩码） |
| `gg.copyMemory(from, to, bytes)` / `dumpMemory` | ✅ |
| `gg.allocatePage(prot, addr)` | ✅ 目标进程 `vm_allocate` + `vm_protect` |
| `gg.processPause` / `Resume` / `Toggle` / `isProcessPaused` | ✅ 真 `task_suspend` / `task_resume`（v12 是假返回 true） |
| `gg.processKill` | ✅ `kill(pid, SIGKILL)` |
| `gg.getTargetInfo` / `getTargetPackage` | ✅ |
| `gg.getFile` / `getLine` | ✅ 路径 / ⚠️ 行号恒 0 |
| `gg.isVisible` / `setVisible` | ✅ 真正收放悬浮窗（v12 恒 true / 空实现） |
| `gg.getSpeed` / `setSpeed` | ✅ |
| `gg.timeJump` / `skipRestoreState` | ✅ 兼容占位 |
| `gg.getLocale` / `numberToLocale` / `numberFromLocale` | ✅ |
| `gg.bytes(text, encoding)` | ✅ UTF-8 / UTF-16LE / UTF-16BE / ASCII |
| `gg.require(version, build)` | ✅ 版本不足直接 `luaL_error` |
| `gg.copyText` / `makeRequest` / `sleep` / `toast` | ✅ |
| `gg.alert` / `choice` / `multiChoice` / `prompt` | ✅ 阻塞式 UI，带 3 秒超时降级 |
| `gg.isPackageInstalled` | ⚠️ 恒 true（iOS 没有 `PackageManager`） |

### 2.5 iOS 扩展（Android 没有）

| 函数 | 用途 |
|---|---|
| `gg.hookLua(name, fn)` / `unhookLua` / `callOriginal` | hook 全局 Lua 函数 |
| `gg.hostLuaInit/Scan/SetState/Exec/Call/GetGlobal/Validate/Status/InstallHelpers/StartEvent/Dlsym` | 宿主（游戏内）Lua 桥接 |

### 2.6 已知差异（明确降级，不假装成功）

| API | Android 行为 | iOS 实现 | 原因 |
|---|---|---|---|
| `searchNumber(..., encrypted=true, ...)` | 按 XOR 密钥表搜加密数值 | 返回 0 + `lastError` | 加密表是 GG 私有数据，无法获得 |
| 新搜索带 `??` 通配的 `searchAddress` | 支持 | 报错，提示先 `searchNumber` 再 `refineAddress` | 逐字节掩码全内存扫描在 iOS 上会跑几分钟 |
| `getResults` 的 `pointer` 过滤 | 过滤指针类值 | 忽略 | 语义与 `searchPointer` 重叠 |
| `disasm` | ARM/Thumb/ARM64 反汇编 | 返回 `nil` | 不内置反汇编器，避免几 MB 的 Capstone |
| `unrandomizer` | 随机数扰动 | 返回 false | Android 专属 |
| `getActiveTab` | 当前 GG 标签页 | 恒 1（搜索） | iOS 面板结构不同 |
| `showUiButton` / `hideUiButton` / `isClickedUiButton` | GG 悬浮按钮 | 空实现 / false | iOS 用悬浮窗本身 |
| `getSelectedResults` / `getSelectedElements` / `getSelectedListItems` | 返回用户勾选项 | 空表 | iOS 的勾选在多选批量编辑流程里，未暴露给 Lua |
| `startFuzzy` | 从整块内存起步 | 需要先有一次搜索结果 | 无法为 4 GB 内存建快照 |

---

## 三、性能与内存

| 位置 | 做法 |
|---|---|
| 搜索 | 引擎按 region 分块 `RegionAccessor`，块内 `ScanData`/`ScanMatches` 向量化比较；结果按 region 合并 |
| 结果集 | `recursive_mutex` 保护；`getResultsVector` 一次加锁返回，Lua 侧不再逐条进引擎 |
| `getResults` | 预分配 `lua_createtable(n, 0)`；只有设了过滤条件才计算 `double` 值 |
| 保存列表 | `std::vector` + `mutex`，去重 O(n)，10 万条内存约 2.4 MB |
| 模糊快照 | `unordered_map<addr, raw>`，只在 `startFuzzy` 时建一次 |
| `JJSetResults` | 排序 + 分组合并 `mach_vm_region` |
| 内存页 | 22 行一次批量 `readRows`，1 秒定时器，拖动时暂停 |
| 符号表 | 只扫一次、只扫可读区间、`nsyms ≤ 800000` |

## 四、错误处理

- 所有 `gg.*` 入口先做 `luaL_checktype/opt*`，参数错只报错不崩；
- 引擎层异常（`std::bad_alloc`、`mach` 调用失败）在 C++ 侧 catch，转成 `lastError` + 返回值 0/nil/false；
- Lua 调用统一挂 `GGErrorHandler`（`lua_pcall` 的 `errfunc`），错误信息带脚本行号；
- 宿主桥接 `H5GGRunOnMainSync` 4 秒超时，宁可返回"执行超时"也不把主线程拖死。

## 五、TrollStore 版交付检查

**结论：v12 及以前的 `.tipa` 是错的。**

`appstand/Makefile` 的 `before-package` 会 `cp ./.theos/obj/H5GG.dylib` 打包，但仓库里
`appstand/packages/TrollStore_H5GG.tipa` 是**上游 7.9 的成品**（1.7 MB，dylib 是旧的），
装上去等于回退到 7.9，v10~v13 的修复一个都不生效。

v13 新增 `build_trollstore.sh`：

```bash
./build_ios.sh            # 先出 build/H5GG.dylib
./build_trollstore.sh     # → build/TrollStore_H5GG_13.0.0.tipa
```

它做四件事：

1. 复制宿主 app（`h5ggapp.app`，其 LC_LOAD_DYLIB 指向 `@executable_path/H5GG.dylib`）；
2. 换入当前 `build/H5GG.dylib`；
3. `ldid -S app.entitlements` 重签宿主（`platform-application`、`task_for_pid-allow` 等）+ 签 dylib；
4. 把 `CFBundleShortVersionString` 改成 `13.0.0`，打成 `Payload/` 结构的 zip。

产物已同步覆盖 `appstand/packages/TrollStore_H5GG.tipa`，并额外作为 Release 资产。
