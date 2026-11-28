# H5GG Studio v15.4 — Lua 桥接崩溃的最终定位

> 样本：`Sky-iOS-Gold`（0.16.8 主二进制，79,819,536 字节，构建时间 2026-11-24 22:54）
> 方法：完整 Mach-O 解析 + ARM64 定点反汇编 + 全 `__text`（60MB）特征扫描

---

## 一、结论先行

**v15.3 及之前所有版本的桥接崩溃，根因只有一个：`lua_pcallk` 的地址错了。**

`sky-7.9` profile 里 8 个偏移，**有 6 个在 0.16.8 上完全正确**：

| 函数 | profile 值 | 0.16.8 实测 | 结论 |
|---|---|---|---|
| gettop | `0x2CEF53C` | `0x2CEF53C` | ✅ 正确 |
| settop | `0x2CEF564` | `0x2CEF564` | ✅ 正确 |
| getglobal | `0x2CF1140` | `0x2CF1140` | ✅ 正确 |
| type | `0x2CEFB90` | `0x2CEFB90` | ✅ 正确 |
| tolstring | `0x2CF06C0` | `0x2CF06C0` | ✅ 正确 |
| loadstring | `0x2CF4A94` | `0x2CF4A94` | ✅ 正确 |
| **pcallk** | `0x1DA59D4` | **`ret` 指令（函数尾部）** | ❌ **错** |
| **tonumber** | `0x2CF217C` | **这才是 `lua_pcallk`** | ❌ **错** |

也就是说：表格里 `tonumber` 和 `pcallk` 两行是**错位**的。

`0x1DA59D4` 反汇编只有两条指令：

```asm
01da59d4  ldp  x20, x19, [sp], #0x20
01da59d8  ret
```

这是某个函数的**结尾**，不是入口。把它当 `lua_pcallk` 调用时：
- 参数寄存器（x0=L, w1=nargs, w2=nresults, w3=errfunc, x4=ctx, x5=k）完全不被读取
- 函数立刻 `ldp/ret` 弹栈返回，把调用者的栈帧破坏掉
- 返回后 `L->top` 未按 Lua 期望更新 → 下一次 `gettop`/`settop` 读到垃圾
- 游戏主线程继续跑帧逻辑时栈已错乱 → **EXC_BAD_ACCESS / 崩溃**

而 UI 上「函数 8/12」看起来"解析成功"，是因为 `H5GGIsExecutablePointer` 只校验
"地址落在 `__text` 段内"——`0x1DA59D4` 确实在 `__text` 里，所以蒙混过关。

---

## 二、真正的 `lua_pcallk` 在哪

按 Lua 5.2.4 `lapi.c` 的语义特征逐条比对，在 `0x2CF217C` 找到完整实现：

```asm
02cf217c  sub  sp, sp, #0x40          ; 栈帧（lua_longjmp lj 在栈上）
02cf2180  stp  x22, x21, [sp, #0x10]
02cf2184  stp  x20, x19, [sp, #0x20]
02cf2188  stp  x29, x30, [sp, #0x30]
02cf218c  add  x29, sp, #0x30
02cf2190  mov  x20, x2                ; nresults
02cf2194  mov  x19, x0                ; L
02cf2198  cbz  w3, #0x102cf21c8       ; if (errfunc == 0) func = 0
02cf219c  ldr  x8, [x19, #0x20]       ; L->ci
02cf21a0  cmp  w3, #1
02cf21a4  b.lt #0x102cf21e4
...
02cf21e4  mov  w9, #0xb9d8
02cf21e8  movk w9, #0xfff0, lsl #16   ; 0xFFF0B9D8 = LUA_REGISTRYINDEX (-1001000)
...
02cf226c  str  w20, [sp, #8]          ; c.ctx = ctx
02cf2270  ldr  x9, [x19, #0x38]       ; L->stack
02cf2274  sub  x3, x1, x9             ; func 偏移
02cf2278  adr  x1, #0x102cf2340       ; f_call 回调
02cf228c  bl   #0x102cfd19c           ; luaD_pcall
```

`errfunc` 的 `LUA_REGISTRYINDEX` 分支、`ci->u.c.k/ctx` 写入、`luaD_pcall` 调用，
三处特征同时吻合——这是唯一的 `lua_pcallk`。

同族的 `lua_callk` 在 `0x2CF20DC`（`ci->u.c.k = k` 后直接 `luaD_call`），也一并收录。

---

## 三、`lua_State` 布局：Sky 删掉了 `status`

反汇编 `lua_gettop`（`0x2CEF53C`）得到：

```asm
ldr  x8, [x0, #0x10]     ; L->top      ← 上游 5.2.4 是 +0x18
ldr  x9, [x0, #0x20]     ; L->ci       ← 上游是 +0x28
ldr  x9, [x9]            ; ci->func
sub  x8, x8, x9
sub  x8, x8, #0x10
lsr  x0, x8, #4
```

`lua_getglobal`（`0x2CF1140`）进一步确认：

```asm
ldr  x8, [x0, #0x18]     ; G(L) = L->l_G  ← 上游是 +0x20
ldr  x0, [x8, #0x38]     ; G->l_registry
mov  w1, #2              ; LUA_RIDX_GLOBALS
```

再结合 `lua_pcallk` 里的 `[x19,#0x38]`（stack）与 `[x19,#0x78]`（errorJmp），
可确定 **Sky 删除了 `lu_byte status` 字段，其后所有成员整体前移 8 字节**：

| 成员 | 上游 5.2.4 | Sky 0.16.8 |
|---|---|---|
| `tt` | +0x08 | +0x08 |
| `top` | +0x18 | **+0x10** |
| `l_G` | +0x20 | **+0x18** |
| `ci` | +0x28 | **+0x20** |
| `stack_last` | +0x38 | **+0x30** |
| `stack` | +0x40 | **+0x38** |
| `stacksize` | +0x58 | **+0x50** |
| `errorJmp` | +0xA0 | **+0x78** |

**v15.3 的第二个 bug**：`probeStateLayout` 把 `stacksize` 读在 `+0x40`，
那里实际是 `end_ci`（一个指针），必然远超 `1<<20`，于是**正常的 lua_State 被判为非法**，
报「栈容量异常」。现已修正到 `+0x50`。

---

## 四、为什么 0.16.2 的偏移在 0.16.8 上全废

实测（字节级搜索，全文件）：

| 常量 | 0.16.2 RVA | 在 0.16.8 中 4 字节命中 | 8 字节命中 |
|---|---|---|---|
| gettop | `0x02BE002C` | 0 | 0 |
| settop | `0x02BE0054` | 0 | 0 |
| getglobal | `0x02BE1C30` | 0 | 0 |
| pcallk | `0x02BE2C6C` | 0 | 0 |
| loadstring | `0x02BE5584` | 0 | 0 |
| versionAddr | `0x03B931F8` | 0 | 0 |

而且 `0x2BE002C` 处在 0.16.8 里是一条 `bl`（`94000DEF`），根本不是 `gettop` 序言。

跨 6 个小版本，二进制前面的代码改动会让后面所有函数整体平移。
**固定坐标描述会变形的物体，必然失效** —— 这就是 v15.3 换用 0.16.2 profile 后
反而更差的物理原因。

---

## 五、v15.4 的两层防御

### 1. 调用前逐函数特征校验（防止 stale profile 拿去调用）

从 0.16.8 实测提取的机器码特征，已在整个 `__text`（约 1500 万条指令）验证**唯一**：

| 函数 | 特征长度 | 命中位置相对入口 |
|---|---|---|
| `lua_gettop` | 28 B | 入口 |
| `lua_settop` | 24 B | 入口 + 0x0C |
| `lua_pcallk` | 32 B | 入口 |
| `lua_tolstring` | 24 B | 入口 + 0x10 |
| `luaL_loadstring` | 28 B | 入口（另需函数内 `adr` 自引用） |

所有特征**都不含 `bl`**（相对分支偏移会随布局变化），因此可跨小版本复用。

任何函数地址在使用前先比对函数体字节；不匹配立即置 NULL 并标注
`symbolSource = mismatch`，UI 显示「⚠偏移失效」，**绝不调用可疑地址**。

### 2. 运行期特征自愈（RVA 失效后仍能工作）

profile 校验失败时，按上述特征在 `__text` 里重新认定函数，要求**整段代码唯一命中**；
命中多处视为不可信直接跳过——宁可报错，也不猜。恢复成功后 UI 显示「特征自愈」。

### 3. `luaL_loadstring` 的唯一性判定

该函数的 28 字节序列在 0.16.8 中有 3 处命中。真正的 `luaL_loadstring` 会
`adr x1, <自身内部的 getS>`（静态 reader），另外两处没有这个自引用。
用「函数体内 0x40 字节内存在指向自身的 `adr`」即可唯一确定。

---

## 六、状态定位

`global_State` 里 Sky 追加了两个字段（0.16.2 注入源码 `kLuaGlobal*` 常量）：

- `+0xF0` → `mainthread`（指向自身）
- `+0xF8` → `versionAddress`（指向 `double 502.0`）

`double 502.0` 在 0.16.8 中**全文件唯一**，位于 RVA `0x03C713B8`（`__TEXT.__const`），
且只被 `luaL_checkversion_` 一处引用。

因此校验链为：

1. `tt == 8`（`+0x08`）
2. 栈关系：`stack <= ci->func <= top <= stack_last`
3. `stackLast == stack + (stacksize - 5) * 16`（精确等式）
4. 三段内存保护可读
5. **`*(global + 0xF0) == 候选地址`**（mainthread 自引用，最强指纹）
6. 可选：`*(global + 0xF8) == base + 0x3C713B8` 且解引用为 `502.0`

第 5 条是关键——协程（`lua_State`）的 `global+0xF0` 指向**主线程**而非自己，
所以扫描器不会把协程误判成主状态。

> 注：0.16.8 的 `502.0` 仅被 `luaL_checkversion_` 引用，`global+0xF8` 可能指向内部副本。
> 因此第 6 条作为**加分项**而非否决项：只要第 5 条成立 + 结构完整，即认定有效。

---

## 七、执行线程

宿主 `lua_State` 属于游戏的 `"MainThread"`（`pthread_getname_np` 可读）。
在 UI 线程调用会与正在跑帧逻辑的线程抢同一个状态 → 栈错乱。

v15.3 已实现的 `H5GGFindGameRunLoop`（`_CFRunLoopGet0` + 线程名匹配）在 v15.4 中
**扩大到所有 Sky profile**（原先只对 `"0.16"` 子串生效，而 `sky-0.16.8` 虽含该子串，
但 0.16.2 的 singleton 直链判断会先误命中）。现改用 `versionRVA` 字段精确判断代次。

---

## 八、版本判断的最后一个坑

v15.3 用 `[_profile containsString:@"0.16"]` 区分 0.16.2 与 7.9。
但 `"sky-0.16.8"` 同样包含 `"0.16"` → 会误走 0.16.2 的
`kLuaVersionAddressRva = 0x3B931F8` 校验 → 在 0.16.8 上必然失败。

v15.4 改为读 profile 的 `versionRVA` 数值字段判断，彻底消除子串歧义。

---

## 九、`useProfile` 语义变更

| 名称 | v15.3 | v15.4 |
|---|---|---|
| `sky-0.16` | → 0.16.2 | → **0.16.8**（最新实测） |
| `sky-0.16.8` / `sky168` | 不存在 | → 0.16.8 |
| `sky-0.16.2` / `sky162` | → 0.16.2 | → 0.16.2（需显式指定） |
| `sky-7.9` / `sky` | → 7.9 | → 7.9（pcallk 已修正） |

---

## 十、验证清单

- [x] `double 502.0` 全文件唯一：RVA `0x3C713B8`
- [x] 唯一引用点：`0x2CEF4F0`（`luaL_checkversion_`，紧邻 `lua_gettop`）
- [x] 5 个特征在 `__text` 唯一命中，`delta` 正确回推入口
- [x] `pcallk` 真址 `0x2CF217C`、`callk` 真址 `0x2CF20DC`
- [x] `lua_State` 7 个成员偏移与 3 处独立反汇编交叉一致
- [x] 独立 dylib / deb 内 / tipa 内 MD5 一致：`c7756aa744e8e95ddab91f647839448d`

---

## 十一、仍需注意

1. **本版修的是 0.16.8**。若游戏升到 0.16.9+，`gettop..loadstring` 的 RVA 会再次失效；
   届时特征扫描可自动恢复这 5 个函数，但 `getglobal`/`type` 没有唯一特征，
   需要更新 profile 才能做深度校验（执行脚本本身不受影响）。
2. **特征码依赖编译器不改变函数序言**。若未来用不同优化等级重编译，
   特征可能失配——此时会明确报「⚠偏移失效」，不会崩溃。
3. `tonumber` 已从表中移除（旧值指向 `pcallk`）。`getGlobal` 读到数字类型时
   返回 `null` 而非误调 `pcallk`——这是刻意的安全取舍。
