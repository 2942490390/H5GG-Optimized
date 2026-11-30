# H5GG Lua 桥接 v15.7 修复说明

## 一句话根因

**game 单例直链（最可靠的一条 state 定位路径）在 v15.3–v15.6 被一个版本门槛挡住，只对 0.16.2 生效；0.16.8 被强制走 1.5GB 盲扫。**

分享对话（ouo × WorkBuddy）对 0.16.8 主二进制 `Sky-iOS-Gold` 的反汇编给出了决定性证据：

| 链上常量 | 0.16.2 | 0.16.8（实测） | 结论 |
|---|---|---|---|
| Lua 函数族基址 | `0x2BE002C` 起 | `0x2CEF53C` 起（+0xF510） | 变了 |
| game 单例 slot RVA | `0x55CFB50` | `0x55CFB50` | **没变** |
| 实例内 lua_State 字段偏移 | `0x7CF8` | `0x7CF8` | **没变** |
| 版本锚点 502.0 | `0x3B931F8` | `0x3C713B8` | 变了 |

只有「Lua 函数地址」和「版本锚点」随版本漂移；**单例直链的两个常量两版完全相同**。

## 为什么对方成品 dylib 能用，而我之前的代码不行

- 对方成品 `FloatingWindowDylib.dylib` 的定位方式是 `[[base + 0x55CFB50] + 0x7CF8]` —— **game 单例直链**，一次读指针就拿到 lua_State，不做内存盲扫，命中率接近 100%。
- 我的 `scanForLuaStates` 里其实**早就有同一条直链函数**（`H5GGFindSky162StateDirect`），但入口 gate 写成：
  ```objc
  if (_luaVersion == 52 && versionRVA == kSky162VersionRva /* 0x3B931F8 */) { ... 直链 ... }
  ```
  0.16.8 的 profile 带的是 `versionRVA=0x3C713B8`，条件恒假 → **直链从不执行** → 只能靠扫 1.5GB 堆找候选。盲扫找到的候选大量是假阳性/协程，执行自检过不了 → 状态长期卡在"校验失败/未连接"，表现为「功能全都无法使用」。
- 也就是说：不是 RVA 算错了（profile 里 8 个函数地址全对），而是**明明有直链却没让它跑**。

## 本次改动（LuaBridge.mm）

1. **常量通用化**：`kSky162SingletonRva` → `kSkySingletonRva`、`kSky162LuaStateOffset` → `kSkyLuaStateOffset`，注释写明两版相同，不再误导。
2. **直链函数参数化**：`H5GGFindSky162StateDirect(header)` → `H5GGFindSkyStateDirect(header, singletonRva, luaOffset)`。
3. **取消版本门槛**：`scanForLuaStates` 中删掉 `versionRVA == 0x3B931F8` 判断。只要是注入模式（`_port == mach_task_self()`）就先跑直链；因此**纯特征模式 `luaBridgeInit:@"auto"`（用户实际入口，profile=generic、不带 versionRVA）也能命中直链**——这是本次修复能覆盖用户真实使用场景的关键。
4. **直链结果走自检**：命中后放入候选首位并 `return` 掉盲扫之前的旧逻辑已删除；现在直链候选和其他候选一样进入 `probeStateResult` 执行自检（`pcall(type, game)` 必须返回 `table`），避免误绑到假单例状态。
5. **诊断增强**：`diag` 追加 `direct=0x...`，一眼看出直链是否命中。
6. 版本升至 `15.7.0-studio`。

## 预期效果

- 0.16.8 注入后，状态应从「校验失败/未连接」变为 `Lua 5.2 已连接`：直链读到真主状态 → 执行自检 `type(game)==table` 通过 → 绑定成功。
- 若直链命中但自检失败（`direct=0x...` 有值、但 `pickLog` 全是失败），说明读到的对象不是真主状态，需要核对游戏 build 是否就是 `Sky-iOS-Gold` 那份；此时把 `diag` 与 `pickLog` 两行截图即可继续定位。

## 与分享对话方案的关系

分享对话里的 ouo 最终也没有交付一个"通用修复版"，他的结论同样是「问题在运行时校验、不在 RVA」，并给出 Frida 诊断方向。v15.7 走的是同一判断，但把修复落在了桥接代码本身：**恢复被版本门槛挡住的单例直链**，同时保留 v15.6 的执行自检兜底，两者互补。
