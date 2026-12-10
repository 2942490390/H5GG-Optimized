# v16.0 修复报告 — 「初始化卡住崩溃」根治

## 现象

0.16.9 主二进制（MD5 `e5b17b9b…`）上，点初始化即卡住/崩溃。

## 先确认：Lua 函数 RVA 全部正确

对用户反复提供的这份二进制做了完整复刻验证——用代码里的真实特征表跑 `H5GGScanLuaSignatures` 的等价逻辑：

```
gettop      hits=1 -> 0x2D73C40  (profile 一致)
settop      hits=1 -> 0x2D73C68  (profile 一致)
pcallk      hits=1 -> 0x2D76880  (profile 一致)
tolstring   hits=1 -> 0x2D74DC4  (profile 一致)
loadstring  hits=1 -> 0x2D79198  (profile 一致)
version 502.0 @ 0x3D44D08 唯一
```

5 个核心函数全部唯一命中、与 profile 逐项一致。**RVA 不是问题**。

## 真正的三个崩溃/卡住源

### 1. auto-relocated 全 image 主线程同步扫描（卡住元凶）

v15.9 引入的 `auto-relocated` 逻辑：两套 profile 都严格失败时，遍历**所有非系统 image**，对每个 __text 逐 4 字节做 28 字节 memcmp 找 gettop。这在主线程同步执行，扫几十 MB×N 个 image，直接把 UI 卡死。

**修复**：整段删除。执行链只需要 5 个核心函数，它们由 `H5GGRefineLuaFunctions` 在主二进制 __text 上一次遍历、带完整边界保护地自愈获得，不依赖 profile 是否匹配；getglobal/type/callk 执行链根本不用。

### 2. 假 state 上执行 Lua → EXC_BAD_ACCESS（崩溃元凶）

`probeStateResult` 用 `@try/@catch` 保护 Lua 执行，但 **EXC_BAD_ACCESS 是 SIGSEGV，@catch 根本抓不住**——一旦在假 lua_State 上执行 `loadstring`/`pcall`，进程直接崩溃。而旧的 `H5GGGlobalLooksLikeLua` 只检查"某偏移处有个 Table"，太宽松，假对象容易蒙混过关。

**修复**：加入 Lua 5.2 专属强判据。反汇编 `lua_version` 函数（`0x2D73BD8`）实证：

```
ldr x8,[x0,#0x18]      ; g = L->l_G
ldr x0,[x8,#0xF8]      ; g->version @ +0xF8
ldr ... 502.0          ; 常量 @ 0x3D44D08
```

即 `global_State->version` 在 **+0xF8**，指向 502.0。现在校验要求：从 `g+0xF8` 取指针，读出的 double 必须在 500~600 之间（502.0/503.0 等）。能同时对上 `mainthread(+0xF0)` 回指 + version≈502 的几乎不可能是假对象，从源头杜绝在假 state 上执行。

### 3. 1.5GB 扫描预算（卡顿放大器）

v15.5 把扫描预算从 9.6MB 提到 1.5GB。在游戏运行时后台逐段 `mach_vm_read` 扫 1.5GB，长时间抢占内存带宽，游戏卡顿甚至被系统看门狗杀掉，表现也是"卡住"。

**修复**：预算降到 **384MB**。真正的主 lua_State 通常在堆前部，且单例直链候选已排在首位，384MB 足够覆盖，不再长时间占用带宽。

## 证据：version 字段偏移实测

`lua_version` @ `0x2D73BD8`（0.16.9）：

| 指令 | 含义 |
|---|---|
| `ldr x8,[x0,#0x18]` | g = L->l_G |
| `ldr x0,[x8,#0xF8]` | g->version @ +0xF8 |
| `adrp 0x3d44000; add #0xd08` | L==NULL 时返回 502.0 常量地址 `0x3D44D08` |

这与代码里的 `H5GG_GS_VERSION_OFF = 248 (+0xF8)` 完全一致，强判据可靠。

## 保留的能力

v15.5–v15.9 全部有效修复保留：机器码特征自愈、严格 gettop 校验、双 profile 回退、game 单例直链、栈恢复 `oldTop>=0`、loadstring 三处同形唯一化、能力口径状态 + `diag` 诊断。

## 产物

独立 dylib / deb 内 / tipa 内 MD5 一致：`0e9550b3809dcc88631669108fff81b2`。版本 `16.0.0-studio`。
