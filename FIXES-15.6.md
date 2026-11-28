# H5GG 15.6.0 修复说明 —— 「函数明明解析出来了，功能却全都无法使用」

> 面向 0.16.8 主二进制（Sky-iOS-Gold，2026-11-24）实测；RVA 与机器码均经 capstone 反汇编核对。

## 一、这次到底坏在哪：不是地址错，是「能力被绑架」

v15.2 ~ v15.5 一直在修 RVA。可 0.16.8 的 profile 地址经复核**全部是对的**：

| 函数 | RVA | 反汇编佐证 |
|---|---|---|
| lua_gettop | `0x2CEF53C` | `ldr x8,[x0,#0x10]` / `ldr x9,[x0,#0x20]` / `sub` / `lsr #4` |
| lua_settop | `0x2CEF564` | `tbnz w1,#31` 负索引分支 + `add x8,x9,w1,uxtw #4` |
| lua_getglobal | `0x2CF1140` | `ldr x8,[x0,#0x18]` / `ldr x0,[x8,#0x38]` / `mov w1,#2` / `bl luaH_get` |
| lua_type | `0x2CEFB90` | `index2addr` + 越界返 `-1` |
| lua_tolstring | `0x2CF06C0` | `mov x19,x2` / `mov x21,x1` / `cmp w1,#1` |
| lua_loadstring | `0x2CF4A94` | `bl strlen` + `adr` 自引用 reader |
| lua_pcallk | `0x2CF217C` | `sub sp,sp,#0x40` + `cbz w3` errfunc 分支 |
| lua_callk | `0x2CF20DC` | `mvn w9,w1` / `ldrh w8,[x19,#0x44]` |

真正的病灶有三处，全部在「执行链」而不是「定位链」。

### 病灶 1：只恢复 5 个函数，却有 7 个功能硬依赖另外 7 个

特征扫描（跨版本自愈的唯一手段）只覆盖
`gettop / settop / pcallk / tolstring / loadstring`。

而旧代码里：

```objc
// getGlobal:
if (!_luaState || !_gettop || !_getglobal || !_luaType || !_settop) return [NSNull null];
// callFunction:
if (!_luaState || !_gettop || !_getglobal || ... ) return @"Lua 桥接器未就绪";
```

`getglobal`、`type`、`pushnumber/pushstring/pushnil` 只有 profile 才给，特征路径**永远是 0**。
于是：`executeCode` 能跑（只需要 5 个），但**读全局返回 null、调用返回「未就绪」**——
用户感知就是「脚本能点，什么都读不到、什么都调不动」。

### 病灶 2：扫描完「绑第一个候选」，经常绑到协程或假阳性

`lua_State` 的判据此前只看 `tt==8` + `ci->func` 在栈内 + `l_registry` 是 table。
进程里每个协程都是合法 `lua_State`，内存里也大量存在恰好满足该形状的假对象。
按地址升序取第一个，绑错的概率远大于绑对。绑错的后果是**执行成功但影响不到游戏**，
或者直接 EXC_BAD_ACCESS。

### 病灶 3：验证在缺函数时「直接放行」，把故障伪装成健康

```objc
if (!_getglobal || !_luaType) { _lastError = @""; return YES; }   // v15.4 起
```

没有 getglobal 就跳过验证并返回 YES —— 界面显示「验证通过」，实际一次都没跑过。

## 二、15.6 的修法

### 1. 执行链降到 5 个函数：其余全部自举（核心改动）

Lua 5.2 的 `lua_getglobal` 本质就是 `lua_getfield(L, LUA_GLOBALSINDEX, name)`。
只要能 `loadstring + pcall`，就没有拿不到的东西。于是：

```lua
-- getGlobal 自举
local _v = game
local _t = type(_v)
if _t=='table' or _t=='function' or _t=='userdata' or _t=='thread' then return _t end
return tostring(_v)
```

```lua
-- callFunction 自举（参数由宿主序列化成 Lua 字面量）
local _f = Foo.Bar
if type(_f) ~= 'function' then return 'ERR:全局函数不存在或不是函数' end
local _ok, _r = pcall(_f, 1, true, [==[文本]==])
if not _ok then return 'ERR:'..tostring(_r) end
return tostring(_r)
```

现在**只要 5 个核心函数在，读全局 / 调用函数 / 执行脚本全部可用**，不再有「未就绪」。

参数序列化细节：`NSNumber` 按 `objCType` 区分 `BOOL`（`true/false`）与数值（`%.17g`，
`nan/inf` 归零，避免生成非法字面量）；`NSString` 用长括号 `[==[ ]==]` 免转义；
`NSNull` → `nil`。

### 2. state 识别：用「三元自洽」把协程归一化到主状态

`lua_pushthread` 的反汇编给出了 `global_State->mainthread` 的真实偏移：

```
0x2cf112c: ldr x8, [x9, #0xf0]     ; g->mainthread   (+0xF0)
0x2cf1130: cmp x8, x0              ; == L ?
0x2cf1134: cset w0, eq
```

于是得到一条几乎不可能被内存巧合满足的判据：

```
L --[+0x18]--> g --[+0xF0]--> mt，且 mt --[+0x18]--> 同一个 g，且 mt.tt == 8
```

- 命中 → `mt` 就是主状态，**无论用户/扫描给的是哪个协程，一律折算到它**；
- 不命中 → 该对象不是真 `lua_State`，丢弃。

这条判据同时解决「绑错」和「假阳性」两个问题，且不依赖任何 RVA。

### 3. 绑定前先「真跑一次」

扫描出候选后不再直接采信，而是逐个在游戏线程上执行：

```lua
local ok,t = pcall(type, game); if ok then return t end; return 'ERR:'..tostring(t)
```

- 返回 `table` → 确认是游戏主状态，绑定并结束；
- 返回其它（如 `nil`，还没进场景）→ 记为可执行候选，仍然绑定，但如实提示；
- 完全执行不了 → 换下一个。

验证按钮 `validateCurrentState` 也改用同一套判定，不再「缺函数就放行」。

### 4. 指标诚实化：从「函数 N/12」改为「能力 N/3」

界面旧文案 `核心 2/7 · 函数 2/12` 会让**已经可用的版本**看起来像坏的。
现在首行是：

```
能力 3/3（执行✓ 读全局✓ 调用✓） · 函数 8/12 · sky-0.16.8 · Lua 5.2 · 特征自愈
核心 5/5 · state 0x... · pid ... · helper 未装
```

`核心` 只统计真正必需的 5 个（gettop/settop/tolstring/loadstring/pcall），
`resolved/12` 仅作参考，不再作为可用性门槛。

### 5. `luaL_loadstring` 判据收紧：3 处同形代码只剩 1 个

`luaL_loadstring` 的序言特征（`sub sp,#0x30` / `mov x19,x1` / `mov x20,x0` / `mov x0,x1`）
在 0.16.8 里命中 **3 处**：

| 入口 | 真实身份 | 有 `adr x1`？ | 后随 `mov x2,sp`？ |
|---|---|---|---|
| `0x2AB5878` | 另一 loader 变体（`mov w1,#0` + 自有 `bl`） | 无 | 无 |
| `0x2CA8CC4` | 带统计计数的 loader（`mov w8,#0x5fffff`） | 无 | 无 |
| `0x2CF4A94` | **真正的 luaL_loadstring** | `adr x1,#0x2cf4a64`（entry-0x30） | 有 |

旧判据只要求「函数体内出现任意 `adr` 且落点靠近入口」，3 个候选全过 → `counts=3 ≠ 1`
→ 特征结果被整体丢弃。**在没有任何 profile 的场景下，`loadstring` 因此永远为 0，
`canRun` 直接为假，整条执行链全废** —— 这是「换版本后彻底不能用」的隐藏死因。

新判据三条同时成立才认：`adr` 的 `Rd` 必须是 `x1`、落点必须在本函数**之前**、
且其后 8 字节内必须出现 `mov x2, sp`（`lua_load` 的 `ud` 参数）。实测三选一，唯一命中。

### 6. 链路诊断（这次能一眼定位）
新增 `diag` 字段，直接显示在状态区：

```
hdr=0x102A48000 text=61000KB/@0x102A4C000 hits=1,1,1,1,1 mask=0x1F
state 自检: 0x16F2A4008=table
```

- `hdr`：主可执行文件基址（为 0 说明没找到 MH_EXECUTE）
- `text`：`__TEXT,__text` 的大小与运行时地址（为 0 说明 Mach-O 解析失败）
- `hits`：5 条机器码特征各自的命中数（`-1` = 没扫；`1` = 唯一命中可用；`>1` = 不可信）
- `mask`：最终恢复的函数位掩码
- `state 自检`：每个候选的真实执行结果

出问题时，这三行足以区分「定位失败」「扫描失败」「执行失败」，不必再靠猜。

## 三、验证记录

| 项目 | 结果 |
|---|---|
| 5 条特征在 60MB `__text` 唯一性 | 全部唯一命中 |
| 特征反推入口 vs profile RVA | 逐字节一致（`settop` 特征在入口 **+0x4**、`tolstring` 在 **+0x10**） |
| `g->mainthread` 偏移 | `+0xF0`（lua_pushthread 反汇编实证） |
| `g->version` 偏移 | `+0xF8`（lua_version 反汇编实证，返回 double） |
| 交叉编译 | arm64-apple-ios13.7 通过，无警告错误 |
| dylib / deb / tipa 三处 MD5 | 一致（见 CHECKSUMS-15.6.0.txt） |

> 说明：`versionRVA = 0x3C713B8` 经反汇编确认是 `lua_version(NULL)` 分支返回的**只读常量 502.0**
> （`adrp x0,#0x3c71000; add x0,x0,#0x3b8`），它位于 `__TEXT`，**不是** `global_State` 实例字段。
> 因此不能用它反推 `g`，15.3 的「版本锚点直链」思路对 0.16.8 不成立。

## 四、遗留与建议

- 若 `diag` 显示 `text=0KB`：说明主二进制解析异常（越狱环境 dyld 包装），请把该行截图反馈。
- 若 `hits` 中有 `0`：说明游戏的 Lua 编译方式变了（换编译器/开了 LTO），需要按新二进制重取特征；
  此时 profile 仍可作为兜底（0.16.8 的 8 个地址已实证正确）。
- 若 `state 自检` 全为「失败」：通常是还没进入场景，或反作弊屏蔽了外部 `loadstring`。
