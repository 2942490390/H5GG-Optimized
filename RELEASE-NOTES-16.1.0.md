# H5GG Optimized v16.1.0-studio

## 修复：deb 缺少注入配置（游戏里没反应 / 悬浮窗打不开）

根因不在 Lua 桥接，也不在 dylib 本身——是 **deb 打包漏了注入 plist**：

- 旧 deb 只有 `/usr/lib/H5GG.dylib`，没有 `/Library/MobileSubstrate/DynamicLibraries/H5GG.plist`；
- Substrate 因此不知道该把 dylib 注入哪个 App → 游戏里完全没反应；
- 「卸载后重装反而彻底没反应」是因为卸载删掉了旧的（可能手动放的）plist，新 deb 不带。

## 修复内容

deb 现在正确安装：

```
/Library/MobileSubstrate/DynamicLibraries/H5GG.dylib
/Library/MobileSubstrate/DynamicLibraries/H5GG.plist   ← 新增
/usr/lib/H5GG.dylib                                    （旧路径兼容）
```

plist Filter 精确指向光遇：`com.netease.sky`（国服）、`com.tgc.sky` / `com.tgc.sky.ios`（国际版）、`com.test.h5gg`。

## 保留

v15.5–v16.0 的全部 Lua 桥接修复保留：特征自愈、严格 gettop 校验、双 profile 回退、game 单例直链、version≈502 强判据、384MB 扫描预算。

## 若仍无反应

请提供：① 游戏的真实 Bundle ID（Info.plist 的 `CFBundleIdentifier`）；② 之前能出悬浮窗时 `/Library/MobileSubstrate/DynamicLibraries/` 下的文件列表。这两条能定位你的具体注入环境，避免继续盲改。
