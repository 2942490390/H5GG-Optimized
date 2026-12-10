# v16.1 修复报告 — deb 缺少注入 plist（游戏里没反应/悬浮窗打不开）

## 问题

用户反馈：越狱 deb、卸载后重装，「游戏里完全没反应，悬浮窗主界面都打不开」。

## 排查：不是 Lua 桥接，也不是 dylib 本身

- v15.8→v16.0 我一直在改 `LuaBridge.mm`（Lua 初始化逻辑），但 UI 启动代码（`Tweak.mm`/`FloatMenu.h`）一个字没改。
- dylib 结构校验完全正常：`MH_DYLIB`、26 条 load command 边界完整、`LC_ID_DYLIB=/usr/lib/H5GG.dylib`。
- 所以「游戏里调不出悬浮窗」不是 Lua 代码崩溃，而是 **dylib 根本没被注入游戏**。

## 真正的根因：deb 缺注入 plist

检查 v16.0 的 deb 内容：

```
./usr/lib/H5GG.dylib        ← 只有这一项
```

**没有 plist，也没有放到 `/Library/MobileSubstrate/DynamicLibraries/`。**

Tweak.mm 的 constructor 里明确依赖同名 plist 做注入判定：

```objc
NSString* plistPath = ... dli_fname ... 替换后缀为 plist;
NSDictionary* plist = [[NSDictionary alloc] initWithContentsOfFile:plistPath];
for (NSString* bundleId in plist[@"Filter"][@"Bundles"]) {
    if ([bundleId isEqualToString:app_package]) { g_systemapp_runmode = true; break; }
}
```

`Depends: mobilesubstrate` 的 Tweak deb 若不带 plist，Substrate 不知道该注入哪个 App → dylib 装了也不加载 → 游戏里毫无反应。**「卸载后重装反而彻底没反应」是因为卸载删掉了旧的（可能是手动放的）plist，新 deb 又不带，于是彻底没有注入配置。**

## 修复

`build_ios.sh` 的 deb 打包改为：

```
/Library/MobileSubstrate/DynamicLibraries/H5GG.dylib   (0755)
/Library/MobileSubstrate/DynamicLibraries/H5GG.plist   (0644)
/usr/lib/H5GG.dylib                                    (0755, 旧路径兼容)
```

plist 的 Filter Bundles 精确列出光遇的两个 bundle id + H5GG 自身：

```xml
<array>
  <string>com.netease.sky</string>   <!-- 网易国服 -->
  <string>com.tgc.sky</string>       <!-- 国际版 -->
  <string>com.tgc.sky.ios</string>
  <string>com.test.h5gg</string>
</array>
```

**为什么不用 `com.apple.UIKit` 宽泛注入**：Tweak.mm 的二次遍历逻辑会在 Filter 命中一个「已加载且非当前 App」的 bundle 时 `return` 不启动悬浮窗。用精确光遇 bundle id 可确保 `g_systemapp_runmode=YES` 直接 break，不会触发该 return。

## 诚实的说明

这个修复基于「deb 缺 plist 是客观缺陷」这一确定事实。但用户此前的版本曾能在游戏里出悬浮窗，说明其环境可能另有注入途径（手动 plist / 其他加载器）。若安装 v16.1 后仍无反应，请提供：

1. 游戏 App 的实际 Bundle ID（用 filza 看 `Info.plist` 的 `CFBundleIdentifier`）——确认是否在这两个之外；
2. 之前能出悬浮窗时，`/Library/MobileSubstrate/DynamicLibraries/` 下有哪些文件。

有这两条信息就能一次性对准，不再盲改。

## 产物

独立 dylib / deb 内 / tipa 内 MD5 一致：`c39d0ce73879417d81c0cfec230ca737`。版本 `16.1.0-studio`。
