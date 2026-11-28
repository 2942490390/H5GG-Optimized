# H5GG Studio v15.5.0

**这一版修的是「验证地址的代码」，不是地址本身。** v15.4 的函数 RVA 在 0.16.8 上
是对的，但特征校验的偏移量符号写反，把 7 个核心函数判成只剩 2 个，还连坐清空了
另外 3 个 —— 于是初始化报「缺少 settop, tolstring, loadstring」，扫描也 0 命中。

## 三个根因

### 1. 特征偏移量 `entryDelta` 被两处方向相反的代码复用

```c
uint64_t at    = entry + entryDelta;   // 校验：从入口找特征
uint64_t entry = hit   + entryDelta;   // 扫描：从特征反推入口
```

同一个值不可能同时满足。0.16.8 实测 `settop` 的特征在入口 **+4**、`tolstring` 在
入口 **+0x10**，v15.4 却写成 `-4` / `-16`。只有偏移为 0 的 `gettop`、`pcallk` 能通过
—— 正好是截图里的「核心 2/7 · 函数 2/12」。

修复：改成单向的 `sigOffset`（恒 ≥ 0），两处各自换算。

### 2. 一个函数失败 → 连坐清空另外三个

`settop` 校验失败后，代码顺手把 `loadstring` / `getglobal` / `type` 也置空了。
修复：每个函数独立校验，失败只清自己；特征扫描改为无条件执行、唯一命中即采用。

### 3. `lua_State` 判定读了不存在的 `stackSize`

v15.4 把 `+0x50` 当 `int stackSize`，但反汇编证明 0.16.8 的前段布局与上游 5.2 一致
（`top@+0x10`、`l_G@+0x18`、`ci@+0x20`），`+0x50` 是 `twups` **指针**。
把指针低 32 位当栈容量比较，必然越界 → 每个真状态都被否决 → 扫描 0 命中。

修复：只用实证字段 —— `tt==8`、`ci->func ∈ (0, top]`、`global->l_registry` 指向
`Table(tt==5)`。扫描改块读（1 MB/次）+ 本地预筛，预算 9.6 MB → **1.5 GB**。

## 另外

- **初始化后自动扫描并绑定**，不用再手动点「扫描 → 设置State」。
- 找不到游戏 `MainThread` 的 runloop 时**不再退回 UI 线程**硬调（v15.3 崩溃的根因）。
- `luaBridgeStatus.functions` 暴露每个函数的实际地址，便于定位。

## 验证

用脚本从源码提取特征字节，在真实 0.16.8 主二进制（79.8 MB，`__text` 60 MB）上复刻：

| 函数 | 命中次数 | 反推入口 | 与 profile |
|---|---|---|---|
| `gettop` | 1 | `0x2CEF53C` | 一致 |
| `settop` | 1 | `0x2CEF564` | 一致 |
| `pcallk` | 1 | `0x2CF217C` | 一致 |
| `tolstring` | 1 | `0x2CF06C0` | 一致 |
| `loadstring` | 1 | `0x2CF4A94` | 一致 |

## 产物

| 文件 | MD5 |
|---|---|
| `H5GG.dylib` | 见 CHECKSUMS |
| `com.test.h5gg.optimized_15.5.0-studio_iphoneos-arm.deb` | 见 CHECKSUMS |
| `TrollStore_H5GG_15.5.0.tipa` | 见 CHECKSUMS |
| `H5GG-Optimized-source.zip` | 见 CHECKSUMS |

详见 `FIXES-15.5.md`。
