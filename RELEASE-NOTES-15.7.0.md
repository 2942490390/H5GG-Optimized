# H5GG Optimized v15.7.0 Release Notes

## 修复：恢复 game 单例直链（0.16.8 从"盲扫"改回"直连"）

对 0.16.8 主二进制 `Sky-iOS-Gold` 的反汇编实证：game 单例 slot（`0x55CFB50`）与实例内 lua_State 字段偏移（`0x7CF8`）与 0.16.2 **完全相同**，只有 Lua 函数族（+0xF510）和版本锚点漂移。

v15.3–v15.6 把直链入口限死在 `versionRVA == 0x3B931F8`（仅 0.16.2），导致 0.16.8 从不走直链、只能 1.5GB 盲扫，候选大量为假阳性/协程、执行自检过不了 → 界面长期"未连接"、功能全废。这正是分享对话中"成品 dylib 能用、自写桥接不行"的确切原因。

v15.7 取消版本门槛：注入模式先走单例直链（纯特征模式 `auto` 也生效），命中候选仍须通过 `pcall(type,game)==table` 执行自检才绑定。`diag` 新增 `direct=0x...` 诊断。

## 完整交付

- `H5GG.dylib` — arm64e/iOS 13.7 独立动态库
- `com.test.h5gg.optimized_15.7.0-studio_iphoneos-arm.deb`
- `TrollStore_H5GG_15.7.0.tipa`
- `H5GG-Optimized-source.zip` — 完整源码
- `CHECKSUMS-15.7.0.txt` — MD5 / SHA-256

## 安装提示

务必先卸载旧版再安装；TrollStore 覆盖安装残留旧 dylib 是"装了没变化"的最常见原因。装完进入一次游戏场景，状态栏应显示 `Lua 5.2 已连接`。若仍是"校验失败"，截图状态区 4 行（含 `diag` 与 `state 自检`）反馈。
