# 代码审计：对照《版本更新指南_0.16.2到0.16.8》与《RVA验证结果_0.16.8》

> 两份文档为 ouo × WorkBuddy 分享对话的产物（需登录查看正文，本次依据上一轮已完整读取的对话原文逐项核对）。
> 对照对象：当前 v15.7.0 `LuaBridge.mm`。结论：**Lua 注入相关常量与调用约定全部正确，无残留 bug**；v15.7 已修复历史唯一实质缺陷。

## 一、文档验证的 11 个常量 vs 当前代码

| 常量 | 文档（0.16.8 实测） | 代码 v15.7 | 一致 |
|---|---|---|---|
| lua_gettop | `0x2CEF53C` | profile `0x2CEF53C` | ✅ |
| lua_settop | `0x2CEF564` | `0x2CEF564` | ✅ |
| lua_type | `0x2CEFB90` | `0x2CEFB90` | ✅ |
| lua_tolstring | `0x2CF06C0` | `0x2CF06C0` | ✅ |
| lua_getglobal | `0x2CF1140` | `0x2CF1140` | ✅ |
| luaL_loadstring | `0x2CF4A94` | `0x2CF4A94` | ✅ |
| lua_pcallk | `0x2CF217C` | `0x2CF217C` | ✅ |
| lua_callk | `0x2CF20DC` | `0x2CF20DC` | ✅ |
| 版本锚点 502.0 | `0x3C713B8` | `kSky168VersionRva` | ✅ |
| game 单例 slot | `0x55CFB50` | `kSkySingletonRva` | ✅ |
| lua_State 字段 | `0x7CF8` | `kSkyLuaStateOffset` | ✅ |

本次用 capstone 对 8 个函数入口重新反汇编：全部是合法序言（`stp x29,x30` / `sub sp` 等），非 ret 桩，函数地址确凿。

## 二、调用约定核对

- `loadstring(L, const char*)` → `int`：与 `luaL_loadstring` 标准签名一致 ✅
- `pcallk(L, nargs, nresults, errfunc, ctx, k)` → `int`：Lua 5.2 六参 `lua_pcallk` ✅
- `type(L, idx)` / `tolstring(L, idx, len*)` / `gettop(L)` / `settop(L, idx)`：均标准签名 ✅

## 三、历史唯一实质缺陷 —— 已在 v15.7 修复

文档与分享对话反复强调："注入的 Lua 必须在游戏 MainThread 上执行" + "从 game 单例取 lua_State 是主路径"。

- v15.3–v15.6：`scanForLuaStates` 把单例直链 gate 在 `versionRVA == 0x3B931F8`（仅 0.16.2），0.16.8 被排除 → 退化成 1.5GB 盲扫 → 假阳性/协程 → 自检不过 → "功能全废"。这正是文档方案能用、本桥接不行的根因。
- v15.7：取消版本门槛，注入模式先走 `[[base+0x55CFB50]+0x7CF8]` 直链，`auto` 纯特征模式同样生效；命中候选仍过 `pcall(type,game)==table` 自检。已构建、推送（`b67e5bf`）、发布 `v15.7.0-studio`。

## 四、审计中排查并排除的疑点（非 bug）

1. **`_luaVersion` 在 auto/generic 模式是否为 52？** —— 是。`resolveFunctions` 特征命中后强制 `_luaVersion=52`（line 819），UI 初始化也会 `luaBridgeSetVersion`。所以 `gameRunLoopForBridge` 的线程守卫生效，executeCode 会在游戏 MainThread 执行，不会退回 UI 线程与帧逻辑抢栈（v15.3 崩溃点已排除）。
2. **`loadstring` 判据（`H5GGHasInternalAdr`）会不会误杀真函数？** —— 不会。判据要求 `ADR x1` + 落点在本函数之前 + 后随 `mov x2,sp`，上轮用真实二进制验证唯一命中 `0x2CF4A94`。
3. **0.16.8 profile 没有 `dostring` 常量是否有害？** —— 无害。v15.6 起执行链用 `loadstring+pcall` 自举，不再依赖 `luaL_dostring`；且文档验证的 `0x1CBCAFC` 是 hook 包装函数，本就非必要。
4. **删掉 version==502.0 硬校验（v15.5）是否危险？** —— 不危险。结构校验（`tt==8` + `ci->func∈(0,top]` + 主线程自引用）+ 真实执行自检（`type(game)==table`）已构成更强判据；把可能被编译器移到别处的 502.0 当硬条件反而会误杀真状态（v15.3/v15.4 的教训）。

## 五、结论

对照两份文档，当前 v15.7 代码在 Lua 注入这一块**没有问题**：常量全对、调用约定全对、线程路径正确、自举执行链不依赖缺失函数、历史唯一缺陷（直链被版本门槛挡住）已修复并发布。

若真机上仍异常，剩下的只可能是两类非代码因素：
- **游戏 build 与文档基准不符**（非 `Sky-iOS-Gold` 那份）→ 全部 RVA 需重新计算，用 `compute_rva.py` 对新二进制重算。
- **注入/环境层面**（plist 未生效、旧 dylib 残留、多 tweak hook 冲突）→ 卸载旧版重装、单插件隔离测试。
