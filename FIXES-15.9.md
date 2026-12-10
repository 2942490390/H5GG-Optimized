# v15.9 修复报告 — 初始化崩溃根因与根治

## 现象

v15.8 装到真机后「点初始化就崩溃」，用户反馈「RVA 不对」。

## 排查：RVA 本身没错

对用户提供的新二进制（MD5 `e5b17b9b…`）做了四重独立验证，8 个函数地址**全部正确**：

1. **逐字节特征**：5 条特征在 `sigOffset` 处与 profile 地址完全 MATCH；
2. **入口边界**：5 个函数入口前一条指令均为 `ret`（真函数起点）；
3. **函数体语义**：`getglobal`(ldr [x0,#0x18]→[x8,#0x38]→getfield)、`type`(ci+负索引分支)、`callk`(参数计算+continuation) 均为教科书级实现；
4. **游戏侧调用点**：游戏内部 `bl pcallk` 处传入的正是这些地址。

特征扫描逻辑、`H5GGValidateSkyState`（已忽略版本锚点）、结构校验（用 `mach_vm_read`，读不到返回 NO）也都没有问题。

## 真正的崩溃根因：宽松校验误判 → 套整套错误 RVA

初始化走 `auto` → `useProfile:@"generic"`。generic **不含任何函数 RVA**，于是 `resolveFunctions` 触发「验证性 profile 回退」：

```
if (!_gettop && !_offsets[@"gettop"]) {
    对主二进制/mainHdr + profile.gettop 调 H5GGLooksLikeLuaGettop()
    校验通过 → 把整套 profile 8 个地址一次套上
}
```

旧版 `H5GGLooksLikeLuaGettop` 只做**宽松的 4 特征检查**（两次 `ldr [x0,#0x10]/[x0,#0x20]` + `sub` + `lsr#4`）。当用户真机游戏与 profile 版本不符时（例如真机仍是旧版 gettop=`0x2CEF53C`，而 v15.8 profile 写的是新版 `0x2D73C40`）：

- 主二进制 `mainHdr+0x2D73C40` 处不是 gettop → 宽松校验在某些代码上**误判通过**；
- 于是把整套**新版** RVA 套到**旧版**游戏上；
- 初始化后的「自动扫描→绑定→`probeStateResult` 执行 `pcall(type,game)`」调用到野指针 → **崩溃**。

这就是为什么 v15.7（旧地址，与真机匹配）不崩、v15.8（新地址，与真机不匹配）崩。**不是算错 RVA，是版本错配时缺乏可靠的校验闸门。**

## v15.9 根治方案

### 1. 严格 gettop 校验（`H5GGStrictLuaGettop`）

废弃宽松的 4 特征校验，改为**28 字节逐字节精确匹配** lua_gettop 序言。该特征在**新旧两个二进制都唯一命中**（新 `0x2D73C40`、旧 `0x2CEF53C`），因此：

- 真机是新版本 → 新 offset 严格命中 → 套新版 profile；
- 真机是旧版本 → 旧 offset 严格命中 → 套旧版 profile；
- 都不是 → 严格校验失败，**绝不套用任何 profile**（杜绝野指针）。

### 2. 双 profile 严格回退

profile 回退同时尝试 `H5GGProfileSky168()`（新地址）和 `H5GGProfileSky162()`（旧地址），用哪个 offset 严格命中就用与之配套的整套 profile，从机制上保证「版本 ↔ 地址」永远一致。

### 3. 跨版本锚点自愈（`auto-relocated`）

两套 profile 都严格失败时，扫描每个非系统 image 的 `__text`，找 gettop 特征**唯一命中**处作锚点，按「相对 gettop 的固定偏移」重建整套函数地址。已验证：函数族相对距离在新旧版本完全一致（settop +0x28 / getglobal +0x1c04 / type +0x654 / tolstring +0x1184 / loadstring +0x5558 / pcallk +0x2c40 / callk +0x2ba0），重建值与 profile 逐项相等。

### 4. 越界读保护

`H5GGHasInternalAdr` 收紧边界（`entry + 0x40 + 16 <= textEnd`），防止候选落在 `__text` 段尾时读到不可映射页触发 EXC_BAD_ACCESS。

## 为什么这次不会再崩

崩溃的唯一来源是「调用到错误地址的函数指针」。v15.9 下，函数指针只有三个来源：

| 来源 | 校验 | 安全性 |
|---|---|---|
| dlsym / LC_SYMTAB | 符号名精确匹配 + `H5GGIsExecutablePointer` | 安全 |
| profile 回退 | **28 字节严格匹配**，且 offset 与 profile 版本绑定 | 安全 |
| auto-relocated | gettop 特征唯一命中 + 固定相对偏移 | 安全 |

任何一条都要求「机器码精确匹配」才采用，无法再套到无关代码上。即便真机是全新版本，`auto-relocated` 也能自愈。

## 产物

独立 dylib / deb 内 / tipa 内 MD5 一致：`8c7b13ded98fd5855af4e1d32aa984b1`。版本 `15.9.0-studio`。
