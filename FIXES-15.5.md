# H5GG 15.5.0 修复说明

> 目标版本：光遇 iOS **0.16.8**（主二进制 `Sky-iOS-Gold`，79.8 MB，2026-11-24）
> 对应症状：初始化后 `核心 2/7 · 函数 2/12`、验证报「未找到 lua_* 符号」、扫描 `0 个 lua_State`

---

## 一、结论先行

v15.4 的三个独立缺陷叠加，表现成「全都无法使用」。**函数地址本身是对的**，
错的是验证地址的那段代码。

| # | 缺陷 | 造成的现象 |
|---|---|---|
| 1 | 特征偏移量 `entryDelta` 的符号方向写反 | `settop`/`tolstring` 校验必失败 → 只剩 2 个函数 |
| 2 | 一个函数校验失败就「连坐」清空 `loadstring`/`getglobal`/`type` | 2/7 → 无法执行 |
| 3 | `lua_State` 判定读了不存在的 `stackSize` 字段；扫描预算只有 9.6 MB | 扫描 0 命中、手填地址也被拒 |

---

## 二、根因 1：同一个偏移量被两处方向相反的代码复用

v15.4 的结构体是这样的：

```c
typedef struct {
    const char* name;
    const uint8_t* bytes;
    uint32_t len;
    int32_t entryDelta;   // 注释写「函数入口 - 命中位置」
} H5GGFuncSig;
```

它被两个地方使用，**要求的方向正好相反**：

```c
// ① 校验：已知入口，去入口附近找特征
uint64_t at = entry + entryDelta;

// ② 扫描：已知特征位置，反推入口
uint64_t entry = addrs[i] + entryDelta;
```

同一个值不可能同时满足。0.16.8 实测：

| 函数 | 函数入口 | 特征真实起点 | 正确偏移 | v15.4 写的 | 结果 |
|---|---|---|---|---|---|
| `gettop` | `0x2CEF53C` | 入口 +0 | `0` | `0` | ✅ 碰巧正确 |
| `settop` | `0x2CEF564` | 入口 **+4** | `+4` | `-4` | ❌ 必然失败 |
| `pcallk` | `0x2CF217C` | 入口 +0 | `0` | `0` | ✅ 碰巧正确 |
| `tolstring` | `0x2CF06C0` | 入口 **+0x10** | `+16` | `-16` | ❌ 必然失败 |
| `loadstring` | `0x2CF4A94` | 入口 +0 | `0` | `0` | ✅ |

`settop` 的入口是 `tbnz w1, #0x1f`（负索引分支），特征序列从第 2 条指令开始；
`tolstring` 的入口是 `stp/mov` 序言，特征从 `mov x19, x2` 开始。这两个偏移
**只可能是正数**，写成负数等于拿入口前 4/16 字节去比对别的函数的尾部。

**为什么截图是 2/12 而不是随机数**：只有偏移为 0 的 `gettop`、`pcallk` 能通过，
核心函数就剩这两个 —— 与截图完全吻合。

### 修复

字段改为单向的 `sigOffset`（恒 ≥ 0），两处各自换算：

```c
uint64_t at    = entry + sigOffset;   // 校验
uint64_t entry = hit   - sigOffset;   // 扫描
```

---

## 三、根因 2：连坐清零

v15.4 的校验逻辑：

```c
if (sigMismatch) {
    _symbolSource = @"mismatch";
    _loadstring = NULL;   // ← 明明没验过它
    _getglobal  = NULL;   // ← 也没验过
    _luaType    = NULL;   // ← 也没验过
}
```

`getglobal`/`type`/`loadstring` 没有可独立验证的唯一特征，就被「同源推定」一起废掉了。
于是一个特征写错，变成整条桥接不可用。

### 修复

- 每个函数**独立**校验，失败只把自己清零；
- `loadstring` 用「28 字节特征 + 函数体内 `adr` 自引用」复合判据单独复核；
- 特征扫描**无条件执行**（不再等 `sigMismatch`），唯一命中即采用、直接覆盖 profile 的 RVA。

---

## 四、根因 3：`lua_State` 判定用了不存在的字段

v15.4 的探针把 `+0x50` 当 `int stackSize` 读，注释写「Sky 删了 status，整体前移 8」。

反汇编证明**这条推断是错的**：0.16.8 的 `lua_State` 前段与上游 5.2 完全一致 ——

```
lua_gettop    : ldr x8,[x0,#0x10]   → top   @ +0x10
                ldr x9,[x0,#0x20]   → ci    @ +0x20
                ldr x9,[x9]         → ci->func
                sub / sub #0x10 / lsr #4
lua_getglobal : ldr x8,[x0,#0x18]   → l_G   @ +0x18
                ldr x0,[x8,#0x38]   → g->l_registry @ +0x38
                mov w1,#2           → LUA_RIDX_GLOBALS
                bl  luaH_getint
```

`+0x50` 实际是 `twups`（**指针**）。把指针低 32 位当 `stacksize` 比较
`20 ≤ v ≤ 1M`，几乎必然越界 → 每一个真状态都被否决 → **扫描 0 命中**，
用户手填的正确地址也会被同一段代码拒掉。

叠加第二个问题：扫描预算 `600000 探针 × 16 B = 9.6 MB`。光遇堆动辄数百 MB，
9.6 MB 往往连主状态都没扫到（截图里「已扫描 75 MB」是 region 累计大小，
不是真正探测过的字节数）。

### 修复：只用「反汇编实证过」的字段 + 结构不变式

```c
tt == 8                              // CommonHeader.tt @ +0x08
ci->func ∈ (0, top]                  // 都 8 字节对齐，差值 16 的整数倍
global->l_registry 指向 Table(tt==5) // 版本无关的强指纹
```

只要这三条成立，就一定是活着的 Lua 5.2 主状态 / 协程。不再依赖 `stacksize`、
`stack_last`、`mainthread` 这些「猜出来的偏移」。

扫描改成**块读 + 本地预筛**：一次 `mach_vm_read_overwrite` 读 1 MB 到本地
buffer，在 buffer 里逐 8 字节看 `tt`，只有极少数候选才走系统调用做完整校验。
预算从 9.6 MB 提到 **1.5 GB**，实际耗时仍是百毫秒级。

---

## 五、附带改进

1. **初始化后自动扫描**：`初始化` 成功且尚未绑定 state 时，后台自动扫一次并绑定首个
   候选。旧流程要用户依次点「初始化 → 扫描 → 设置State → 验证」，漏一步就「不可用」。
2. **宽松的 profile 选择**：`sky-0.16` 现在指向 0.16.8；即使一个 profile 都没命中，
   只要 5 个核心函数特征唯一命中，也会把版本标成 5.2 并走「切游戏主线程执行」。
3. **找不到游戏主线程时不硬调**：`validate` 阶段若拿不到游戏 `MainThread` 的 runloop，
   直接放行（结构校验已过），**绝不退回 UI 线程**去调宿主 lua_State —— 那正是
   v15.3 崩溃的原因。
4. **诊断字段**：`luaBridgeStatus.functions` 返回每个函数的实际地址，
   出问题时一眼看出「哪个是 0 / 哪个地址跑偏」。

---

## 六、验证证据（可复现）

用脚本从 `LuaBridge.mm` **源码里提取**特征字节（不是手抄），在真实 0.16.8
主二进制（79,819,536 B，`__text` 60,055,176 B）上复刻 C 端算法：

```
源码特征表：
  gettop      sigOffset=+0 len=28
  settop      sigOffset=+4 len=24
  pcallk      sigOffset=+0 len=32
  tolstring   sigOffset=+16 len=24
  loadstring  sigOffset=+0 len=28

复刻 H5GGScanLuaSignatures（含 loadstring 的 adr 判据）：
  gettop      hits=1  entry=0x2CEF53C  OK
  settop      hits=1  entry=0x2CEF564  OK
  pcallk      hits=1  entry=0x2CF217C  OK
  tolstring   hits=1  entry=0x2CF06C0  OK
  loadstring  hits=1  entry=0x2CF4A94  OK

与 profile(0.16.8) 对照：5 个函数全部一致
```

即：**5 个执行必需函数在 60 MB 代码段里各自唯一命中，且反推出的入口与
profile RVA 逐字节一致**。`getglobal` / `type` 无唯一特征，由 profile 提供，
其语义已由反汇编确认（`luaH_getint(registry, 2)` / `LUA_REGISTRYINDEX` 分支）。

---

## 七、仍然存在的限制（如实说明）

1. `getglobal` / `type` 是「取 registry[2]」「index2addr + 类型分支」的通用形态，
   在 `__text` 里有 20+ 处同形代码，无法用机器码唯一定位，只能依赖 profile。
   若游戏大版本更新导致这两个函数偏移失效，症状会是「能执行脚本但读不到 `game` 全局」，
   不会崩溃（`validate` 会降级为结构校验）。
2. 结构判据允许「协程」通过。协程与主状态共享 `global_State`，执行脚本效果一致；
   若候选列表里首个是协程，可在「扫描」结果里切换其它候选。
3. 游戏若把脚本引擎从 Lua 5.2 换成别的版本，特征全部失效 —— 此时会明确报
   「缺少 gettop/settop/...」，不会拿错地址去调用。
