# H5GG Optimized 15.6.0-studio

## 一句话

**这次修的不是地址，是「能力被绑架」。** 15.2–15.5 一直在对 RVA，但 0.16.8 的 8 个地址经反汇编复核全部正确；真正让功能「全都无法使用」的是执行链只认 12 个函数指针，而跨版本自愈只能恢复 5 个。

## 三个真实病灶

1. **只恢复 5 个函数，却硬依赖另外 7 个**
   `getGlobal` 缺 `lua_getglobal` 就 `return NSNull`，`callFunction` 缺它就报「未就绪」。
   特征自愈路径下 `getglobal/type/push*` 永远是 0 → 脚本能点，但读不到、调不动。

2. **扫描完绑「第一个候选」**
   协程也是合法 `lua_State`，内存里还有大量形状相似的假对象。绑错 = 执行成功但影响不到游戏，或直接崩溃。

3. **验证会「假装通过」**
   `if (!_getglobal || !_luaType) return YES;` —— 没函数就跳过验证并报通过，故障被伪装成健康。

## 修复

### 执行链降到 5 个函数，其余全部用 Lua 自举

```
需要：gettop + settop + tolstring + loadstring + pcall
```

- `getGlobal` → 执行 `local v=名字; ... return tostring(v)`
- `callFunction` → 执行 `pcall(函数, 参数...)`，参数由宿主安全序列化成 Lua 字面量
- 缺 `getglobal/push*/type` 不再报错，自动走自举；齐全时仍走原生的快路径

### 用「三元自洽」识别真状态，并归一化到主状态

`lua_pushthread` 反汇编实证 `global_State->mainthread` 在 **+0xF0**：

```
L →(+0x18) g →(+0xF0) mt，且 mt →(+0x18) 同一个 g，且 mt.tt == 8
```

命中即把任意协程折算到主状态；不命中即判为假对象。**不依赖任何 RVA。**

### 绑定前真跑一次

在游戏线程执行 `pcall(type, game)`：

| 结果 | 处理 |
|---|---|
| `table` | 确认主状态，绑定 |
| `nil` 等 | 可执行但未进场景，仍绑定并如实提示 |
| 执行失败 | 换下一个候选 |

`validateCurrentState` 改用同一判定，不再「缺函数就放行」。

### 指标诚实化 + 链路诊断

界面旧文案 `核心 2/7 · 函数 2/12` 会把可用版本显示成故障。现在：

```
能力 3/3（执行✓ 读全局✓ 调用✓） · 函数 8/12 · sky-0.16.8 · Lua 5.2 · 特征自愈
核心 5/5 · state 0x16F2A4008 · pid 1234 · helper 未装
hdr=0x102A48000 text=61000KB/@0x102A4C000 hits=1,1,1,1,1 mask=0x1F
state 自检: 0x16F2A4008=table
```

`hits` 里 `1` = 唯一命中、`0` = 该版本特征失效、`>1` = 不可信、`-1` = 未扫描。
出问题截图这三行即可定位，不用再猜。

## 产物

| 文件 | 说明 |
|---|---|
| `H5GG.dylib` | 注入用动态库（arm64, iOS 11+） |
| `com.test.h5gg.optimized_15.6.0-studio_iphoneos-arm.deb` | 越狱 tweak |
| `TrollStore_H5GG_15.6.0.tipa` | TrollStore 独立包 |
| `H5GG-Optimized-source.zip` | 完整源码 |
| `CHECKSUMS-15.6.0.txt` | MD5 + SHA256 |

## 升级提示

- **必须先卸载旧版再装**（TrollStore 覆盖安装可能残留旧 dylib）。
- 安装后进入游戏场景，再打开桥接页点「初始化」；`state 自检` 出现 `=table` 即成功。
- 若 `hits` 出现 `0` 或 `text=0KB`，请把状态区截图反馈，那说明是定位链而非执行链的问题。

完整技术细节见 `FIXES-15.6.md`。
