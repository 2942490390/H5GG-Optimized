# H5GG Optimized v16.0.0-studio

## 本次修复：初始化卡住/崩溃（0.16.9）

先确认：Lua 函数 RVA 全部正确（5 个核心函数特征唯一命中、与 profile 逐项一致，502.0 锚点唯一）。**RVA 不是问题**。真正的三个根源：

1. **卡住元凶**：v15.9 的 `auto-relocated` 在主线程同步遍历所有 image、逐 4 字节扫几十 MB `__text` 做 memcmp。已整段删除——执行链只需 5 个核心函数，由带边界保护的特征自愈一次遍历获得，不依赖 profile 匹配。
2. **崩溃元凶**：`@catch` 抓不住 EXC_BAD_ACCESS(SIGSEGV)，在假 lua_State 上执行 Lua 必崩。反汇编 `lua_version` 实证 `global_State->version` 在 **+0xF8** 指向 502.0，据此加入强判据（version≈502 + mainthread 回指），假 state 几乎无法蒙混过关，从源头杜绝野指针执行。
3. **卡顿放大器**：1.5GB 扫描预算降回 384MB，避免长时间抢占内存带宽被系统杀掉。

## 保留能力

特征自愈、严格 gettop 校验、双 profile 回退、单例直链、栈恢复修正、loadstring 唯一化、能力口径状态 + `diag` 诊断，全部保留。

## 安装

**先卸载旧版再装**。进入游戏场景后点初始化。仍异常请把含 `diag` 行的整块状态截图回传——`symbolSource` 会显示走的是 `signature` / 具体 profile，一眼定位。
