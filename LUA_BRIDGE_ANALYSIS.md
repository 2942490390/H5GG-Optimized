# Sky Lua Console dylib 反汇编分析 & H5GG 宿主 Lua 桥接器实现

> 分析对象：`归档.zip` 内的 `Lua.dylib` 与 `lua 事件.dylib`（均为 arm64 Mach-O dylib，约 1.1MB）
> 分析工具：`llvm-objdump --macho --disassemble`、`llvm-nm`、`strings`
> 产出：H5GG 新增 `H5GGLuaBridge` 模块，复刻其 Lua 执行器原理并暴露为 `h5gg.*` / `gg.*` API
> 构建产物：`build/H5GG.dylib`、`build/com.test.h5gg.optimized_7.9.0-gglua2_iphoneos-arm.deb`

---

## 1. 归档包内容

| 文件 | 架构 | 大小 | 说明 |
|---|---|---|---|
| `Lua.dylib` | arm64 | 1.1MB | 悬浮控制台 + 事件/地图目录 UI 版 |
| `lua 事件.dylib` | arm64 | 1.1MB | 完整版，含桥接/执行核心符号（**主要分析对象**） |

两者都导入 `_dlsym`、`_mach_task_self_`、`_task_threads`、`_vm_read_overwrite`、`_vm_region_64`、`_pthread_from_mach_thread_np` 等符号，**没有任何静态链接的 Lua VM**（无 `lua_State`/`luaL_newstate` 实现符号，只有运行时函数指针全局变量）。

---

## 2. 关键类与符号（反汇编提取）

### 2.1 Objective-C 类

```
SkyLuaConsole               悬浮控制台（单例 + 面板 + 编辑器 + 执行按钮）
SkyEventCatalogController   事件目录表（UISearchController + UITableView）
SkyMapCatalogController     地图目录表
FloatingWindowDylib         注入入口（+Mem / +MYioS）
```

`+[SkyLuaConsole load]` → `PrepareLuaBridge()` → `dispatch_after` → `+shared` → `-[SkyLuaConsole start]`（注册键盘通知 + 0.5s frontTimer 保持悬浮窗前置）。
`+[FloatingWindowDylib Mem]` → `[[SkyLuaConsole shared] start]`（注入调用入口）。

### 2.2 核心 C++ 桥接符号（`lua 事件.dylib` 匿名命名空间）

| 符号 | 作用 |
|---|---|
| `PrepareLuaBridge()` | 解析 Lua C API 函数指针（关键，见 §3） |
| `SkyExecutableHeader()` | 定位宿主主可执行文件的 Mach-O header 基址 |
| `FindLuaMainState()` | 遍历进程内存定位游戏主 `lua_State` |
| `ValidateLuaMainState(addr, ver)` | 按结构特征校验 lua_State（返回错误码） |
| `IsLuaMainState(addr)` | `ValidateLuaMainState(...)==0` 的封装 |
| `LuaStateHasGameGlobal(L)` | 检测 `lua_getglobal(L,"game")` 是否非 nil，确认游戏主状态 |
| `ExecuteLuaProgram(L, code, err)` | 在目标 lua_State 上执行脚本（核心，见 §4） |
| `ExecuteLuaAsync(code, block)` | 后台线程解析运行时目标后异步执行 |
| `ResolveRuntimeTargets(bool)` | 延迟解析运行时函数地址与线程/runloop |
| `FindGameRunLoop()` / `gGameRunLoop` | 定位游戏主运行循环，保证在正确线程执行 |
| `ReadMemory<T>()` / `ReadValue<T>()` / `RegionHasProtection()` | 跨进程内存读取原语 |
| `SetLuaCandidates()` / `LuaCandidatesSnapshot()` | 候选 lua_State 地址集合（带互斥锁） |
| `kSkyLuaHelpers` | 内嵌的 Lua helper 脚本（StartEvent/StopEvent/SetEventColor） |
| `kSkyEventCatalog` / `kSkyMapCatalog` | 内嵌的事件/地图名表（用于预设脚本生成） |

函数指针全局变量：`gLuaGetTop`、`gLuaSetTop`、`gLuaGetGlobal`、`gLuaType`、`gLuaToLString`、`gLuaLoadString`、`gLuaPCallK`、`gDebugDoString`，以及 `gLuaState`、`gBridgeValid`、`gExecutionPending`。

---

## 3. 原理一：解析宿主 Lua C API（`PrepareLuaBridge`）

反汇编显示 `PrepareLuaBridge()` 的流程：

1. 若 8 个函数指针全局已全部非空 → 直接判定桥接就绪（原子 bool）；
2. 否则调用 `SkyExecutableHeader()` 得到宿主主程序 `__TEXT` 基址；
3. 用 **基址 + 硬编码偏移** 逐个计算函数地址并写入全局指针。从立即数还原的偏移（相对 image header）：

```
gDebugDoString   = base + 0x1DA59D4
gLuaGetTop       = base + 0x2CEF53C
gLuaSetTop       = base + 0x2CEF564
gLuaType         = base + 0x2CEFB90
gLuaToLString    = base + 0x2CF06C0
gLuaPCallK       = base + 0x2CF1140
gLuaLoadString   = base + 0x2CF217C
(第 8 个函数)     = base + 0x2CF4A94
```

> 这些偏移属于特定游戏/版本，硬编码在 dylib 中。H5GG 的实现把它们做成**可配置 profile**（`sky-7.9`）与 `setOffsets()`，并额外支持 `dlsym(RTLD_DEFAULT,"lua_*")` 自动发现。

`ExecuteLuaProgram()` 在每个关键调用前都检查这些指针非空，任一为空则返回 -1。

---

## 4. 原理二：定位游戏 lua_State（`FindLuaMainState` / `ValidateLuaMainState`）

`FindLuaMainState()` 从 `SkyExecutableHeader()` + 固定偏移（如 `base+0x3C713B8`、`base+0x55CFB50`）读取若干指针，得到候选 lua_State 地址；再用 `ReadValue<LuaStateProbe>()` 跨进程读取结构体校验。

`ValidateLuaMainState(addr, ver)` 的反汇编判定链（错误码 1~6）：

| 步骤 | 判定 | 错误码 |
|---|---|---|
| 1 | 地址 **8 字节对齐**，且能读出 `LuaStateProbe`(0x48 字节) | 1 |
| 2 | `probe.common.tt == 8`（即 `LUA_TTHREAD`，Lua thread 类型标签） | 2 |
| 3 | top/栈槽计数位于合理区间（`< 0x14` 或过大则失败） | 3 |
| 4 | 多个关键指针非空，且满足 `stack <= top <= stack_last` 等有序关系 | 4 |
| 5 | 栈顶与栈底指针差值符合 `sizeof(TValue)` 对齐（`(n-1)*16`） | 5 |
| 6 | 相关内存区域具备读/写保护（`RegionHasProtection`） | 6 |

`LuaStateHasGameGlobal(L)` 进一步确认：

```
top = lua_gettop(L)
lua_getglobal(L, "game")     // 压入全局 game
ty  = lua_type(L, -1)
lua_tolstring(L, -1, &len)
lua_pop / lua_settop(L, top)
return ty > LUA_TNIL         // game 存在 → 是游戏主状态
```

H5GG 的 `H5GGLuaBridge` 完全复刻了这套判定：`H5GGLooksLikeLuaState()`（对齐 + tt==LUA_TTHREAD + 指针关系）与 `validateCurrentState()`（`lua_getglobal("game")` + `lua_type` 检测）。

---

## 5. 原理三：执行脚本（`ExecuteLuaProgram`）

反汇编 `ExecuteLuaProgram(void* L, const char* code, NSString** err)` 的调用序列：

```
oldTop = gLuaGetTop(L)                          // 保存栈顶
st = gLuaLoadString(L, code)                    // luaL_loadstring：编译为 chunk
if st == 0:
    st = gLuaPCallK(L, 0, LUA_MULTRET, 0, 0, 0) // lua_pcallk：执行
if st != 0:
    msg = gLuaToLString(L, -1, &len)             // 从栈顶取错误信息
    *err = [NSString stringWithUTF8String:msg]
gLuaSetTop(L, oldTop)                           // 恢复栈（关键：不污染宿主状态）
```

`ExecuteLuaAsync()` 先把 NSString 用 `dataUsingEncoding:4`(UTF8) 转 buffer，经 `ResolveRuntimeTargets(true)` 找到游戏 runloop 后投递执行，避免跨线程操作 lua_State 崩溃。

H5GG 的 `-[H5GGLuaBridge executeCode:]` 逐指令对应上述流程，`executeCodeAsync:completion:` 对应异步版本。`luaBridgeExec` 返回**错误字符串**（空串 = 成功），与 dylib 的 `err` 出参语义一致。

---

## 6. 原理四：事件 helper 脚本（`kSkyLuaHelpers`）

dylib 内嵌一段 Lua 脚本，在每次执行前注入到宿主状态，提供三个函数：

```lua
function StartEvent(name)     -- AddEventAndStart / game:eventBarn():AddEventByMetaName(name) + Start
function StopEvent(event)     -- 优先 MemfixGame.StopEvent，回退 event:Stop()
function SetEventColor(event, r,g,b,a)  -- 依次尝试 color(r,g,b,a) / color(r,g,b) / Vector4/Vector3 对象
```

H5GG 的 `kH5GGEventHelpers` 常量还原并通用化了这段脚本（去掉硬编码的 Sky 内部类型假设，保留多级回退逻辑），通过 `luaBridgeInstallHelpers` / `gg.hostLuaInstallHelpers()` 注入。

---

## 7. H5GG 桥接器实现（源码对照）

新增文件：

| 文件 | 内容 |
|---|---|
| `LuaBridge.h` | `H5GGLuaBridge` 单例接口（配置/定位/执行/事件 helper） |
| `LuaBridge.mm` | 完整实现：函数指针解析、profile、dlsym、内存扫描、lua_State 校验、loadstring+pcall 执行、helper 脚本 |
| `h5gg.h` | 新增 13 个 `h5gg.luaBridge*` JS API 协议与实现 |
| `gglua.mm` | 新增 11 个 `gg.hostLua*` Lua API 注册与实现 |
| `build_ios.sh` | 编译 `LuaBridge.mm`，版本号升级为 `7.9.0-gglua2` |

### 设计差异（通用化改进）

| 原 dylib | H5GG 实现 |
|---|---|
| 偏移硬编码、仅适配 Sky 特定版本 | `useProfile("sky-7.9")` + `setOffsets(dict)` 可配置任意游戏/版本 |
| 仅进程内 | 增加 `dlsym` 自动发现 + 跨进程只读探测（跨进程执行会被安全拒绝） |
| FF 类硬编码事件名表 | helper 脚本通用化，事件名由调用方传入 |
| 无对外 API（仅 UI 点击） | 完整暴露给 JS（`h5gg.*`）与 Lua（`gg.*`） |

---

## 8. 使用示例

### JavaScript（H5 页面）

```javascript
// 1. 初始化（注入模式，定位游戏 lua_State）
h5gg.luaBridgeInit('sky-7.9');                  // 加载偏移 profile 并解析 lua_* 函数
h5gg.luaBridgeDlsym();                          // 可选：若游戏导出符号，自动发现
h5gg.luaBridgeScan(16);                         // 扫描候选 lua_State，返回数量
h5gg.luaBridgeSetState('0x105A3C00');           // 或手动指定
console.log(h5gg.luaBridgeValidate());          // 检测 game 全局，确认为主状态
console.log(h5gg.luaBridgeStatus());            // 查看就绪状态

// 2. 在游戏自己的 Lua 环境执行脚本
var err = h5gg.luaBridgeExec("print('hp=' .. tostring(game:getHP()))");
if (err) console.log('执行失败: ' + err);

// 3. 调用全局函数 / 读全局
h5gg.luaBridgeCall('SomeGlobalFn', [1, 'abc', true]);
console.log(h5gg.luaBridgeGetGlobal('someValue'));

// 4. 事件 helper
h5gg.luaBridgeInstallHelpers();
h5gg.luaBridgeStartEvent('AvatarChargeEnergy');
```

### Lua（gglua 引擎脚本）

```lua
gg.hostLuaInit('sky-7.9')
local n = gg.hostLuaScan(16)
gg.toast('候选 lua_State: ' .. n)
gg.hostLuaSetState(0x105A3C00)
if gg.hostLuaValidate() then
    local err = gg.hostLuaExec("print('in game lua!')")
    if err then gg.alert('执行错误: ' .. err) end
    gg.hostLuaInstallHelpers()
    gg.hostLuaStartEvent('AvatarChargeEnergy')
end
local st = gg.hostLuaStatus()
for k,v in pairs(st) do print(k, v) end
```

---

## 9. 限制与注意事项

1. **同一进程空间**：直接调用宿主 `lua_*` 函数要求 H5GG 注入在目标游戏内（`targetport == mach_task_self()`）。跨进程独立版下 `executeCode` 会返回错误提示，仅保留内存探测能力。
2. **偏移版本相关**：`sky-7.9` profile 的偏移来自对该 dylib 的还原，仅适配对应游戏版本；游戏更新后需用 `setOffsets()` 更新。
3. **线程安全**：执行必须发生在游戏 lua 主状态所在线程；`executeCodeAsync` 在后台队列执行，实际项目应投放到游戏 runloop（dylib 用 `FindGameRunLoop` 实现）。H5GG 已提供异步接口，具体线程投放由脚本侧按需调用。
4. **栈平衡**：执行前后严格 `lua_gettop`/`lua_settop` 配对，避免污染宿主状态导致游戏逻辑异常。
5. **合法性**：本模块用于分析/学习与自有 App 的调试；请勿用于违反目标应用服务条款或法律法规的场景。

---

## 10. 异常与畸形传参防护（本次重构重点）

宿主 Lua 桥接器把来自 JS / Lua 的每一个参数都视为**不可信输入**。反汇编对象 dylib 只服务自身 UI，不做防御；但 H5GG 暴露为通用 API 后，用户脚本可能传入 `null`、错误类型、非法地址、NaN 等，任何一处未校验都可能 `EXC_BAD_ACCESS` 崩溃或抛出 Lua `error()` 中断整份脚本。本次重构建立统一的安全边界。

### 10.1 风险清单与修复

| 风险点 | 触发示例 | 旧行为 | 修复 |
|---|---|---|---|
| nil 地址字符串 | `luaBridgeSetState(null)` | `[nil UTF8String]`→NULL→`strtoull(NULL)` 崩溃 | `isKindOfClass` + 空指针校验，返回 `NO` |
| 非法地址字符串 | `setState("bad")` | 解析出 0 或读野指针 | `errno/尾随字符` 严格校验，返回 `NO` |
| 偏移表混入非数字 | `setOffsets({gettop:null})` | NSNull 触发 `unrecognized selector` 或野指针 | `H5GGValidateOffsets` 深度校验，非 NSNumber/超 0x10000000 拒绝 |
| 畸形偏移→非可执行地址 | 错误 profile 偏移 | 调用野指针崩溃 | `H5GGIsExecutablePointer` 用 `mach_vm_region` 校验 `VM_PROT_EXECUTE` |
| nil 全局名 | `getGlobal(nil)`/`callFunction(nil)` | `strlen(NULL)` 崩溃 | `H5GGSafeString` 判空，返回 `nil`/错误串 |
| 参数数组类型错误 | `args=数字` | fast enumeration 异常 | 非 NSArray 退化为 `@[]`；数量上限 64 |
| 事件表达式注入 | `startEvent("x'); os.execute(...)")` | 拼进 Lua 源码造成语法错误/注入 | `H5GGSafeExpr` 字符白名单；`luaQuote` 转义 `\n\r\\'` |
| NaN/Inf 颜色 | `setEventColor(..., 0/0, ...)` | 生成 `nan` 非法字面量 | clamp 到 `[0,1]`，非有限值归 1.0 |
| 超大扫描数 | `hostLuaScan(1e9)` | 长时间扫描卡死 | clamp 到 `[1,4096]` |
| 缺少函数参数 | `gg.hostLuaExec()` | `luaL_checkstring` 抛 error 中断脚本 | `GG_safeString` 返回 NULL，`GG_bridgeError` 返回 `nil,err` |
| 错误信息类型错误 | 错误对象为 table/userdata | `tolstring` 误用崩溃 | `H5GGSafeLuaError` 先判类型，按长度安全构造 |
| 异步回调已释放 | JSContext 被 GC | 调用崩溃 | `@try/@catch` 包裹 `callWithArguments` |
| 执行中途异常 | 宿主状态异常 | 栈污染导致后续逻辑错乱 | `@try/@catch` + `@finally` 中 `settop` 恢复栈 |

### 10.2 返回值约定（脚本侧无需 pcall 也能安全判断）

- **JS 执行类 API**（`luaBridgeExec/Call/InstallHelpers/StartEvent`）：返回**错误字符串**，`""` 表示成功；失败返回可读错误。查询类 `getGlobal` 返回 `null`/值；`Validate/SetState/SetOffsets/Init` 返回布尔。
- **Lua `gg.hostLua*`**：执行类成功返回 `nil`，失败返回 `nil, "错误信息"`；`SetState/StartEvent/InstallHelpers` 成功返回 `true`，失败返回 `false, "错误信息"`；查询类非法参数返回 `nil`。
- 若脚本希望进一步兜底，可用 `pcall(gg.hostLuaExec, code)` —— 双重保护。

### 10.3 设计原则

1. **宁可返回错误，不可崩溃**：任何非法输入都降级为可预期返回值，绝不把脏值传给宿主 `lua_*`。
2. **前置校验优于事后捕获**：`EXC_BAD_ACCESS`/Lua `longjmp` 无法被 `@catch` 捕获，因此关键在调用前的类型/范围/内存保护校验。
3. **永远恢复栈**：所有 Lua C API 序列在 `@finally` 中执行 `lua_settop(oldTop)`，与反汇编 `ExecuteLuaProgram` 一致。
4. **错误可读**：错误信息包含原因（如“地址不符合 lua_State 特征”），可从 `luaBridgeStatus().error` 获取最近错误。

### 10.4 可运行示例

- `examples-JavaScript/LuaBridge-Demo.js` —— 含“异常传参防护测试”段
- `examples-Lua/luabridge-demo.lua` —— 用 `pcall` + 错误字符串双重处理
- `examples-HTML5/LuaBridge-Console.html` —— 带屏幕错误日志的交互控制台

---

## 11. 如何执行游戏自己的 `game:*` 脚本 & 控制台说明

### 11.1 两套 Lua 执行器不要混用

| 执行器 | API | Lua 环境 | 有没有 `game` 全局 |
|---|---|---|---|
| H5GG 内嵌 Lua 5.3.6 | `h5gg.doLuaString` / `gg.*` | 独立 VM | **没有** |
| 宿主 Lua 桥接器 | `h5gg.luaBridgeExec` / `gg.hostLuaExec` | 游戏自己的 `lua_State` | **有** |

`game:eventBarn()` 属于后者，必须走 `luaBridge*`，不能走 `doLuaString`/`gg.*`。

### 11.2 执行示例（Sky 斗篷能量事件）

```javascript
var code = [
  'local e = game:eventBarn():AddEventByMetaName("AvatarChargeEnergy")',
  'e:addAmount(1.0)',
  'e:duration(1.0)',
  'e:chargeBreath(true)',
  'e:Start(0)'
].join('\n');
var err = h5gg.luaBridgeExec(code);   // "" 成功；否则为错误信息
```

前置条件：`luaBridgeInit('sky-7.9')` → `luaBridgeScan(16)` → `luaBridgeSetState(地址)` →
`luaBridgeValidate()==true`，且 H5GG 注入在游戏进程内（同地址空间）。

### 11.3 `local` 作用域陷阱（务必注意）

`executeCode` 每次调用都是一次独立的 `luaL_loadstring + lua_pcallk`（与反汇编
`ExecuteLuaProgram` 一致），因此 **`local e` 不会跨调用保留**。分步操作必须存全局：

```javascript
h5gg.luaBridgeExec('_G.__e = game:eventBarn():AddEventByMetaName("AvatarChargeEnergy")');
h5gg.luaBridgeExec('__e:addAmount(1.0); __e:duration(1.0); __e:chargeBreath(true); __e:Start(0)');
```

helper 里的 `StartEvent(name)` 只做了 `AddEventByMetaName + e:Start(0)`，**不含**
`addAmount/duration/chargeBreath`，需要细粒度控制时请用上面的 `luaBridgeExec` 直写。

### 11.4 控制台现状（如实说明）

| 形态 | 是否已提供 | 位置 |
|---|---|---|
| HTML5 通用 Lua 控制台（输入代码执行 + 错误日志） | ✅ 已提供 | `examples-HTML5/LuaBridge-Console.html` |
| HTML5 Sky 事件充能专用控制台（一次性/分步两种模式） | ✅ 已提供 | `examples-HTML5/Sky-Event-Console.html` |
| dylib 内**原生悬浮控制台**（归档 dylib 的 `SkyLuaConsole`：键盘唤起、悬浮窗、编辑器面板） | ❌ 未复刻 | 当前 dylib 仅含桥接 API，无原生 UI |

如果需要与归档 dylib 一致的原生悬浮控制台（`SkyLuaConsole` 风格），需新增一个 ObjC
悬浮视图类并挂到 H5GG 悬浮菜单/键盘通知，属于独立 UI 功能，可按需求补做。
