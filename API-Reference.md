# H5GG 优化版（v8.0.0-vansonui）完整函数语法参考

> 适用产物：`build/H5GG.dylib`、`build/com.test.h5gg.optimized_8.0.0-vansonui_iphoneos-arm.deb`
>
> 本版本新增 Vanson 风格原生多 Tab UI（液态玻璃 / 横竖屏自适应），详见 [UI-DESIGN.md](UI-DESIGN.md)；下方全部 JS / Lua / 桥接 API 均保持兼容。
>
> 本文按 **优化版实际源码** 整理，覆盖三类接口：
>
> 1. **JavaScript API**：H5 页面中通过全局对象 `h5gg` 调用（`h5ggJSExport` 协议，27 个方法）；
> 2. **Lua API**：Lua 脚本中通过全局表 `gg` 调用（gglua 兼容层，67 个注册项，与 Android GameGuardian 对齐）；
> 3. **原生接口**：插件/宿主代码可调用的 `JJMemoryEngine`、`GGLuaEngine`、原生 hook 函数（附录）。
>
> 所有示例均为本版本可直接使用的写法。

---

## 目录

- [0. 快速开始](#0-快速开始)
- [1. 类型系统与通用约定](#1-类型系统与通用约定)
- [2. JavaScript API（`h5gg.*`）](#2-javascript-apih5gg)
- [3. Lua / gglua API（`gg.*`）](#3-lua--gglua-apigg)
- [4. hookLua 完整语法](#4-hooklua-完整语法)
- [5. 原生接口附录](#5-原生接口附录)
- [6. 完整脚本示例](#6-完整脚本示例)
- [7. 与原版差异及已知限制](#7-与原版差异及已知限制)

---

## 0. 快速开始

```javascript
// ===== H5 页面（JavaScript）=====
h5gg.require(7.9);                          // 可选：声明最低版本
h5gg.searchNumber('100', 'I32', '0x0', '0x7FFFFFFF');
var list = h5gg.getResults(100, 0);
h5gg.editAll('999', 'I32');
h5gg.clearResults();
```

```lua
-- ===== Lua 脚本（gglua 引擎）=====
gg.searchNumber('100', gg.TYPE_DWORD)       -- 或传 'I32'
local n = gg.getResultsCount()
local list = gg.getResults(100, 0)
gg.editAll('999', gg.TYPE_DWORD)
gg.clearResults()
```

两种环境互操作：`h5gg.doLuaString(...)` 执行 Lua；`h5gg.hookLua(name, jsFn)` / `gg.hookLua(name, luaFn)` 可 hook 全局 Lua 函数。

---

## 1. 类型系统与通用约定

### 1.1 数值类型

| JS 类型字符串 | Lua 常量 | 数值 | 字节数 | 说明 |
|---|---|---:|---:|---|
| `I8` | `gg.TYPE_BYTE` | 1 | 1 | 有符号 8 位 |
| `U8` | — | — | 1 | 无符号 8 位（H5GG 扩展） |
| `I16` | `gg.TYPE_WORD` | 2 | 2 | 有符号 16 位 |
| `U16` | — | — | 2 | 无符号 16 位（H5GG 扩展） |
| `I32` | `gg.TYPE_DWORD` | 4 | 4 | 有符号 32 位（默认） |
| `U32` | — | — | 4 | 无符号 32 位（H5GG 扩展） |
| `I64` | `gg.TYPE_QWORD` | 32 | 8 | 有符号 64 位 |
| `U64` | — | — | 8 | 无符号 64 位（H5GG 扩展） |
| `F32` | `gg.TYPE_FLOAT` | 16 | 4 | 单精度浮点 |
| `F64` | `gg.TYPE_DOUBLE` | 64 | 8 | 双精度浮点 |
| — | `gg.TYPE_XOR` | 8 | — | 异或类型（常量保留，搜索退化为整型） |
| — | `gg.TYPE_AUTO` | 127 | — | 自动类型，默认按 `I32` 处理 |

> Lua 侧的全部类型参数**同时接受 GG 数字常量和 H5GG 字符串**（如 `gg.TYPE_DWORD` 与 `'I32'` 等价）。

### 1.2 地址与数值格式

| 场景 | 格式 | 示例 |
|---|---|---|
| JS `address` 参数 | `"0x..."` 十六进制 或十进制字符串 | `'0x102A3F00'` / `'271657728'` |
| Lua `address` 参数 | 数字、字符串（自动识别 `0x` 前缀） | `0x102A3F00` / `'0x102A3F00'` |
| JS `value` 参数 | **必须是字符串** | `'123'` / `'2.5'` |
| Lua `value` 参数 | 数字或字符串 | `123` / `'123'` |
| 范围搜索值 | `值1~值2`（`~` 或全角 `～` 均可） | `'50~100'` / `'2.3~7.8'` |
| JS 搜索范围 `memoryFrom/memoryTo` | **必须以 `0x` 开头**的十六进制字符串 | `'0x0'`, `'0x7FFFFFFF'` |

### 1.3 搜索符号常量（Lua）

| 常量 | 数值 | 含义 |
|---|---:|---|
| `gg.SIGN_EQUAL` | 536870912 | 等于（默认） |
| `gg.SIGN_NOT_EQUAL` | 268435456 | 不等于（当前实现退化为等值搜索，见 §7） |
| `gg.SIGN_LESS_OR_EQUAL` | 134217728 | 小于等于 |
| `gg.SIGN_GREATER_OR_EQUAL` | 67108864 | 大于等于 |
| `gg.SIGN_FUZZY_EQUAL` | 536870912 | 模糊等于（浮点容差 1e-6） |
| `gg.SIGN_FUZZY_LESS` | 134217728 | 模糊小于 |
| `gg.SIGN_FUZZY_GREATER` | 67108864 | 模糊大于 |
| `gg.SIGN_FUZZY_NOT_EQUAL` | 268435456 | 模糊不等于 |

### 1.4 内存区域常量（Lua）

| 常量 | 数值 | 常量 | 数值 |
|---|---:|---|---:|
| `gg.REGION_C_HEAP` | 1 | `gg.REGION_STACK` | 64 |
| `gg.REGION_JAVA_HEAP` | 2 | `gg.REGION_CODE_APP` | 16384 |
| `gg.REGION_C_ALLOC` | 4 | `gg.REGION_CODE_SYS` | 32768 |
| `gg.REGION_C_DATA` | 8 | `gg.REGION_BAD` | 131072 |
| `gg.REGION_C_BSS` | 16 | `gg.REGION_JAVA` | 65536 |
| `gg.REGION_ANONYMOUS` | 32 | `gg.REGION_ASHMEM` | 524288 |
| `gg.REGION_PPSSPP` | 262144 | `gg.REGION_ALL` | 0x7FFFFFFF |

### 1.5 结果对象结构

**JS `h5gg.getResults()` 返回的元素：**

```javascript
{ address: '0x102A3F00',  // 十六进制字符串
  value:   '999',         // 格式化后的数值字符串
  type:    'I32' }        // H5GG 类型字符串
```

**Lua `gg.getResults()` 返回的元素：**

```lua
{ address = 271657728,    -- 数字（整数地址）
  value   = 999,          -- 数字（按类型解析）
  type    = gg.TYPE_DWORD }
```

**批量读写的条目结构（JS `getValues`/`setValues` 与 Lua `getValues`/`setValues` 通用）：**

```javascript
{ address: '0x102A3F00', type: 'I32', value: '123' }  // value 在 getValues 时可选，会被填充
```

---

## 2. JavaScript API（`h5gg.*`）

> 全局引擎对象名固定为 `h5gg`，所有参数均为字符串（除特别标注）。

### 2.1 `h5gg.require(minver)`

声明脚本要求的最低 H5GG 版本，通常放在首行。

| 参数 | 类型 | 说明 |
|---|---|---|
| `minver` | number | 最低版本号，如 `7.9` |

返回：`boolean`——版本满足返回 `true`，否则写入 JS 异常并返回 `false`。

```javascript
h5gg.require(7.9);
```

---

### 2.2 `h5gg.setFloatTolerance(tolerance)`

设置 F32/F64 浮点搜索的容差，默认 `0.0`。

| 参数 | 类型 | 说明 |
|---|---|---|
| `tolerance` | string | 非负浮点字符串，如 `'0.001'` |

返回：`void`。格式非法时弹出提示且不生效。

```javascript
h5gg.setFloatTolerance('0.001');
```

---

### 2.3 `h5gg.searchNumber(value, type, memoryFrom, memoryTo)`

数值搜索 / 二次（改善）搜索。优化版采用零拷贝分块扫描与连续结果集。

| 参数 | 类型 | 说明 |
|---|---|---|
| `value` | string | 数值或范围，如 `'100'`、`'50~100'`、`'2.3~7.8'` |
| `type` | string | 类型：`I8/U8/I16/U16/I32/U32/I64/U64/F32/F64` |
| `memoryFrom` | string | 起始地址，必须以 `0x` 开头 |
| `memoryTo` | string | 结束地址，必须以 `0x` 开头且非 0 |

返回：`void`。结果通过 `getResultsCount()` / `getResults()` 获取。首次搜索后再次调用即为在现有结果中改善。

```javascript
h5gg.searchNumber('100', 'I32', '0x0', '0x7FFFFFFF');
h5gg.searchNumber('95~105', 'I32', '0x0', '0x7FFFFFFF'); // 范围搜索
h5gg.searchNumber('100', 'I32', '0x10000000', '0x20000000'); // 指定区域改善
```

---

### 2.4 `h5gg.searchNearby(value, type, range)`

邻近（联合）搜索：在每个已有结果的附近 `range` 字节内查找匹配值。

| 参数 | 类型 | 说明 |
|---|---|---|
| `value` | string | 数值或范围 |
| `type` | string | 类型字符串 |
| `range` | string | 以 `0x` 开头的十六进制字节数，有效范围 **2 ~ 4096** |

返回：`void`。结果列表为空时会弹窗提示。

```javascript
h5gg.searchNearby('200', 'I32', '0x40');
```

---

### 2.5 `h5gg.getValue(address, type)`  ★ 已优化

读取指定地址的值。

| 参数 | 类型 | 说明 |
|---|---|---|
| `address` | string | `0x` 开头十六进制或十进制地址 |
| `type` | string | 类型字符串 |

返回：`string`——数值字符串；地址无效/类型错误/读取失败返回空串 `''`。

> 优化点：移除了原版每次调用的 `NSLog` 与最多 10 次字符串比较，改用 `H5GGFastGGType` 与页保护缓存，适合锁值脚本高频轮询。

```javascript
var v = h5gg.getValue('0x102A3F00', 'I32');
var hp = Number(h5gg.getValue('0x10300000', 'F32')); // 注意 JS 需手动转数字
```

---

### 2.6 `h5gg.setValue(address, value, type)`  ★ 已优化

修改指定地址的值。

| 参数 | 类型 | 说明 |
|---|---|---|
| `address` | string | 地址 |
| `value` | string | 新值（字符串形式） |
| `type` | string | 类型字符串 |

返回：`boolean`——写入成功 `true`。

```javascript
h5gg.setValue('0x102A3F00', '999', 'I32');
```

---

### 2.7 `h5gg.getValues(items)`  ★ 新增

**批量读取**，一次桥接完成全部地址的读取，显著减少 JS↔Native 开销。

| 参数 | 类型 | 说明 |
|---|---|---|
| `items` | Array&lt;Object&gt; | 条目 `{address, type}`，`type` 缺省时沿用上次搜索类型 |

返回：`Array<Object>`——每项为原条目副本并填充 `value` 字符串；读取失败的条目返回 `{}`。

```javascript
var items = [
  { address: '0x102A3F00', type: 'I32' },
  { address: '0x102A3F04', type: 'F32' }
];
var result = h5gg.getValues(items);
// result[0].value === '999'
```

---

### 2.8 `h5gg.setValues(items)`  ★ 新增

**批量写入**。

| 参数 | 类型 | 说明 |
|---|---|---|
| `items` | Array&lt;Object&gt; | 条目 `{address, value, type}` |

返回：`number`——成功写入的条目数（int）。

```javascript
var n = h5gg.setValues([
  { address: '0x102A3F00', value: '999', type: 'I32' },
  { address: '0x102A3F04', value: '88.5', type: 'F32' }
]);
```

---

### 2.9 `h5gg.editAll(value, type)`

批量修改当前全部搜索结果。

| 参数 | 类型 | 说明 |
|---|---|---|
| `value` | string | 新值 |
| `type` | string | 类型字符串 |

返回：`number`——成功修改的数量；结果为空或类型错误返回 `0`。

```javascript
h5gg.editAll('999', 'I32');
```

---

### 2.10 `h5gg.getResults(maxCount, skipCount)`

分页获取搜索结果。优化版内部为零分配连续 `vector`，400 万条结果硬上限。

| 参数 | 类型 | 说明 |
|---|---|---|
| `maxCount` | number | 最多返回条数（建议分段，如 1000） |
| `skipCount` | number | 跳过的条数（分页偏移） |

返回：`Array<{address,value,type}>`，见 [§1.5](#15-结果对象结构)。

```javascript
var first = h5gg.getResults(1000, 0);
var next  = h5gg.getResults(1000, 1000);
```

---

### 2.11 `h5gg.getResultsCount()` / `h5gg.getResultCount()`

获取当前结果总数。两者等价（`getResultCount` 为 GG 风格别名）。返回：`number`。

```javascript
var total = h5gg.getResultsCount();
```

---

### 2.12 `h5gg.clearResults()`

清空搜索结果，开启新一轮搜索（同时重置搜索引擎与 Lua 侧状态）。返回：`void`。

```javascript
h5gg.clearResults();
```

---

### 2.13 `h5gg.setRanges(mask)` / `h5gg.getRanges()`

设置/读取搜索区域掩码（含义同 `gg.REGION_*` 常量）。

| 方法 | 参数 | 返回 |
|---|---|---|
| `setRanges(mask)` | number，区域掩码 | number——回显的掩码 |
| `getRanges()` | 无 | number——当前掩码 |

```javascript
h5gg.setRanges(0x7fffffff);   // REGION_ALL
var mask = h5gg.getRanges();
```

---

### 2.14 `h5gg.hookLua(functionName, callback)`  ★ 新增

把 **JS 回调挂到 Lua 全局函数**。当 Lua 脚本调用该函数名时，实际执行 JS 回调。

| 参数 | 类型 | 说明 |
|---|---|---|
| `functionName` | string | 要 hook 的 Lua 全局函数名 |
| `callback` | function | JS 回调，参数来自 Lua 调用（number/string/boolean 自动转换） |

返回：`boolean`——hook 安装成功 `true`。

> Lua 回调返回值会转回 Lua 值（number/boolean/string）。详见 [第 4 节](#4-hooklua-完整语法)。

```javascript
h5gg.hookLua('calculateDamage', function(base, mult) {
    console.log('Lua 调用了 calculateDamage: ' + base + ', ' + mult);
    base = Number(base) * 2;
    return base;                 // 返回给 Lua 脚本
});
```

---

### 2.15 `h5gg.unhookLua(functionName)`  ★ 新增

解除对 Lua 全局函数的 hook，恢复原函数。

返回：`boolean`——存在 hook 并成功恢复 `true`。

```javascript
h5gg.unhookLua('calculateDamage');
```

---

### 2.16 `h5gg.doLuaString(code)`  ★ 新增

在内置 Lua 5.3.6 引擎中执行 Lua 代码。

| 参数 | 类型 | 说明 |
|---|---|---|
| `code` | string | Lua 源码 |

返回：`boolean`——执行成功 `true`；错误可用 `luaLastError()` 查看。

```javascript
var ok = h5gg.doLuaString("gg.searchNumber('100', gg.TYPE_DWORD); return true");
```

---

### 2.17 `h5gg.doLuaFile(path)`  ★ 新增

执行指定路径的 Lua 文件。返回：`boolean`。

```javascript
h5gg.doLuaFile('/var/mobile/Documents/script.lua');
```

---

### 2.18 `h5gg.luaLastError()`  ★ 新增

返回最近一次 `doLuaString`/`doLuaFile` 的错误信息字符串，无错误返回空串。

---

### 2.19 `h5gg.getLocalScripts()`

列出 Documents 目录与 App Bundle 内的 `.js` / `.html` 脚本文件。

返回：`Array<{name, path}>`。

```javascript
h5gg.getLocalScripts().forEach(function(f) { console.log(f.name, f.path); });
```

---

### 2.20 `h5gg.pickScriptFile(callback, types)`

打开系统文件选择器。

| 参数 | 类型 | 说明 |
|---|---|---|
| `callback` | function | 选中后回调，参数为文件路径字符串 |
| `types` | Array&lt;string&gt; | 可选，UTI 类型，默认 `['public.executable','public.html']` |

返回：`void`。

```javascript
h5gg.pickScriptFile(function(path) { console.log('选中: ' + path); }, ['public.html']);
```

---

### 2.21 `h5gg.getRangesList(filter)`

获取内存区域/模块列表。

| 参数 | 类型 | 说明 |
|---|---|---|
| `filter` | string | 可选。模块文件名；传 `"0"` 只返回主程序模块；不传返回全部 |

返回：`Array<{name, start, end}>`——路径名、起始地址、结束地址（均为 `0x` 字符串）。

```javascript
var mods = h5gg.getRangesList();
var main = h5gg.getRangesList('0');
```

---

### 2.22 `h5gg.getProcList(filter)`  ★ 仅跨进程独立版

获取进程列表。

| 参数 | 类型 | 说明 |
|---|---|---|
| `filter` | string | 可选，进程名筛选 |

返回：JS 数组（元素含 `pid`、`name`），获取失败返回 `null`。可定时调用判断目标进程是否结束。

```javascript
var procs = h5gg.getProcList('Game');
```

---

### 2.23 `h5gg.setTargetProc(pid)`  ★ 仅跨进程独立版

设置目标进程（内部调用 `task_for_pid`）。返回：`boolean`。切换后自动清空搜索结果。

```javascript
h5gg.setTargetProc(1234);
```

---

### 2.24 `h5gg.loadPlugin(className, dylibPath)`

加载 dylib 插件并返回 Objective-C 类实例（可直接从 JS 调用其方法）。

| 参数 | 类型 | 说明 |
|---|---|---|
| `className` | string | Objective-C 类名 |
| `dylibPath` | string | 绝对路径，或相对 `.app` 的路径 |

返回：`NSObject` 实例；文件不存在/类不存在/`dlopen` 失败返回 `null`。实例按类名缓存。

```javascript
var plugin = h5gg.loadPlugin('MyPlugin', 'plugins/MyPlugin.dylib');
```

---

### 2.25 `h5gg.makeTweak(iconPath, htmlPath)`

把悬浮按钮图标与菜单 HTML 打包为 dylib（未越狱设备会附加提示文案）。

返回：`string`——生成结果/提示信息。

```javascript
var msg = h5gg.makeTweak('/path/H5Icon.png', '/path/H5Menu.html');
```

---

### 2.26 H5GG 页面 UI 辅助函数（非 `h5gg` 对象）

| 函数 | 说明 |
|---|---|
| `setButtonImage(icon)` | 设置悬浮按钮图标（http URL 或 base64 DataURL） |
| `setButtonAction(callback)` | 设置悬浮按钮点击回调 |
| `setWindowRect(x, y, w, h)` | 设置悬浮窗位置与大小 |
| `setWindowDrag(x, y, w, h)` | 设置悬浮窗可拖拽区域 |
| `setWindowTouch(enabled)` | `true`=整窗不可穿透触摸，`false`=可触摸 |
| `setWindowVisible(visible)` | 显示/隐藏悬浮窗 |
| `setLayoutAction(callback)` | 屏幕旋转/分屏变化回调，参数 `(width, height)` |

---

## 3. Lua / gglua API（`gg.*`）

> 内嵌 **Lua 5.3.6**，并兼容 Lua 5.1 习惯：`unpack`（=`table.unpack`）、`loadstring`（=`load`）、`print`（重定向到 NSLog）。
> `os.execute` 在 iOS 上被安全禁用（返回 -1）。标准库 `string/table/math/io/os/coroutine/package/debug` 均可用。

### 3.1 内存搜索与结果

#### `gg.searchNumber(value, type, [reserved], [sign], [memoryFrom], [memoryTo])`

搜索数值。与 Android GG 的调用形式兼容，本版本实际按 **6 参数** 读取：

| 位置 | 参数 | 类型 | 说明 |
|---:|---|---|---|
| 1 | `value` | string/number | 数值或 `'a~b'` 范围 |
| 2 | `type` | number/string | `gg.TYPE_*` 或 `'I32'` 等字符串 |
| 3 | `reserved` | any | 占位参数，**当前实现忽略** |
| 4 | `sign` | number | 搜索符号，默认 `gg.SIGN_EQUAL` |
| 5 | `memoryFrom` | number | 起始地址，默认 0 |
| 6 | `memoryTo` | number | 结束地址，默认 `UINT64_MAX` |

返回：`boolean`（始终 `true`）。

> **兼容提示**：Android GG 常见写法是 5 参数 `gg.searchNumber(v, t, sign, from, to)`。本版本 `sign` 位于第 4 位，按 GG 写法传 5 个参数时 `sign/from/to` 不会落到预期位置。推荐写法：
> `gg.searchNumber('100', gg.TYPE_DWORD, nil, gg.SIGN_EQUAL, 0, 0x7FFFFFFFFFFFFFFF)`
> 或省略后 4 个参数只用前 2 个（搜索全部内存）。

```lua
gg.searchNumber('100', gg.TYPE_DWORD)                       -- 全内存搜索
gg.searchNumber('10~20', 'F32', nil, gg.SIGN_EQUAL, 0, 0x7FFFFFFFFFFFFFFF)
gg.searchNumber('50', gg.TYPE_DWORD, nil, gg.SIGN_LESS_OR_EQUAL)  -- 小于等于
```

#### `gg.searchAddress(value)` / `gg.refineAddress(value)`

按字节序列/地址搜索，内部复用 `searchNumber`（字符串数值搜索）。返回：`boolean`。

#### `gg.searchFuzzy([value])` / `gg.startFuzzy([value])`

模糊搜索。`startFuzzy` 会先清空结果再以宽范围启动模糊搜索。返回：`boolean`。

#### `gg.getResults([count], [skip])`

获取结果列表。

| 参数 | 类型 | 说明 |
|---|---|---|
| `count` | number | 可选，默认全部结果 |
| `skip` | number | 可选，默认 0 |

返回：结果表数组，元素 `{address=整数, value=数值, type=gg.TYPE_DWORD}`（见 [§1.5](#15-结果对象结构)）。

```lua
local list = gg.getResults(100, 0)
for i, v in ipairs(list) do print(string.format('0x%X = %s', v.address, tostring(v.value))) end
```

#### `gg.getResultCount()` / `gg.getResultsCount()`

返回结果数量（number）。两者等价。

#### `gg.getValues(items)`  ★ 批量读

原地填充每个条目的 `value` 字段，并返回同一个表。

| 参数 | 说明 |
|---|---|
| `items` | 条目数组，每项 `{address, type}` |

返回：表（含填充后的 `value`）。

```lua
local t = { {address = 0x102A3F00, type = gg.TYPE_DWORD}, {address = 0x102A3F04, type = gg.TYPE_FLOAT} }
gg.getValues(t)
print(t[1].value)
```

#### `gg.setValues(items)`  ★ 批量写

| 参数 | 说明 |
|---|---|
| `items` | 条目数组，每项 `{address, type, value}` |

返回：`boolean`——至少一条写入成功为 `true`。

#### `gg.getValuesRange(items)`

计算条目当前值的范围。返回：`{min=number, max=number}`；空表返回 `{min=0,max=0}`。

#### `gg.editAll(value, type)`

修改全部搜索结果。返回：写入数量（integer）。

#### `gg.clearResults()`

清空搜索结果。返回：`void`。

#### `gg.removeResults([items])`

从结果列表移除指定项（简化实现）。返回：`boolean`（`true`）。

---

### 3.2 内存区域与地址操作

#### `gg.getRanges()` / `gg.setRanges(mask)`

读取/设置搜索区域掩码。`setRanges` 缺省掩码为 `gg.REGION_ALL`（0x7FFFFFFF）。`setRanges` 返回 `void`。

#### `gg.getRangesList([filter])`

| 参数 | 说明 |
|---|---|
| `filter` | 可选字符串，模块名筛选 |

返回：表数组，每项 `{start=整数, end=整数, name=字符串}`。

#### `gg.copyMemory(from, to, bytes)`

复制目标进程内存。`from`/`to` 支持数字或 `'0x...'` 字符串。

成功返回 `boolean true`；失败返回错误信息字符串（如 `"读取失败: ..."`）。`bytes` 为 0 时返回错误提示。

#### `gg.dumpMemory(from, to, directory)`

把 `[from, to)` 内存转储为 `directory/dump_<hex>.bin`。

成功返回 `true`；范围错误/读写失败返回错误信息字符串。

#### `gg.gotoAddress(address)`

地址跳转占位接口（当前无操作，返回 `void`）。

---

### 3.3 进程与系统信息

| 函数 | 语法 | 返回 |
|---|---|---|
| `gg.getTargetInfo()` | `gg.getTargetInfo()` | `{pid=整数, name=BundleID, packageName=BundleID, versionCode=79000}` |
| `gg.getTargetPackage()` | `gg.getTargetPackage()` | 目标 Bundle ID（string） |
| `gg.getSpeed()` | `gg.getSpeed()` | `1.0`（占位） |
| `gg.setSpeed(speed)` | `gg.setSpeed(2.0)` | `false`（iOS 占位） |
| `gg.isVisible()` | `gg.isVisible()` | `true` |
| `gg.setVisible(v)` | `gg.setVisible(false)` | `void`（占位） |
| `gg.isProcessPaused()` | `gg.isProcessPaused()` | `false`（占位） |
| `gg.processPause()` | `gg.processPause()` | `true`（占位） |
| `gg.processResume()` | `gg.processResume()` | `true`（占位） |
| `gg.processToggle()` | `gg.processToggle()` | `true`（占位） |
| `gg.processKill()` | `gg.processKill()` | `false`（占位） |
| `gg.getFile()` | `gg.getFile()` | `''` |
| `gg.getLine()` | `gg.getLine()` | `0` |
| `gg.getLocale()` | `gg.getLocale()` | `'zh_CN'` |
| `gg.isPackageInstalled(pkg)` | `gg.isPackageInstalled('com.x')` | `true`（占位） |
| `gg.timeJump(seconds)` | `gg.timeJump(10)` | `false`（占位） |
| `gg.skipRestoreState()` | `gg.skipRestoreState()` | `void`（占位） |

> 标为「占位」的函数为保持 GG 脚本语法兼容而保留，在 iOS 上不执行实际系统级操作。

---

### 3.4 UI 与网络交互

#### `gg.alert(message[, duration])`

显示弹窗（通过 H5 页面 `prompt` 实现）。

返回：`1`（已调用）；无 WebView 时返回 `0`。

```lua
gg.alert('搜索完成，共 ' .. gg.getResultCount() .. ' 条结果')
```

#### `gg.choice(items[, title])`

单选列表。

| 参数 | 说明 |
|---|---|
| `items` | 字符串表 `{ '选项1', '选项2' }` |

返回：用户输入的字符串；取消返回 `nil`。

#### `gg.multiChoice(items[, selected[, title]])`

多选列表（当前与 `gg.choice` 共用实现）。

返回：用户输入的字符串。

#### `gg.prompt(labels[, defaults[, title]])`

多输入框表单。

| 参数 | 说明 |
|---|---|
| `labels` | 标签字符串表 |

返回：表 `{ [标签] = 输入字符串 }`。

```lua
local r = gg.prompt({'血量', '等级'})
print(r['血量'])
```

#### `gg.toast(message)`

显示短提示（调用 H5 页面 `ggToast()`）。返回：`void`。

#### `gg.makeRequest(url[, postData])`

HTTP 请求（同步，超时 10 秒）。

| 参数 | 说明 |
|---|---|
| `url` | 请求地址 |
| `postData` | 可选；提供则使用 POST 方法并以此作为 body |

返回：`{content = 响应字符串, status = HTTP 状态码}`；失败时 `content` 为空串、`status` 为 0。

```lua
local r = gg.makeRequest('https://example.com/api', 'a=1')
print(r.status, r.content)
```

#### `gg.sleep(ms)`

阻塞指定毫秒数。返回：`void`。

#### `gg.copyText(text)`

复制文本到 iOS 剪贴板。返回：`void`。

#### `gg.numberFromLocale(text)` / `gg.numberToLocale(value)`

本地化数字转换（当前直接原值返回，兼容语法）。

---

### 3.5 列表、脚本与变量

| 函数 | 语法 | 返回 |
|---|---|---|
| `gg.addListItems(items)` | `gg.addListItems(t)` | `true`（占位） |
| `gg.getListItems()` | `gg.getListItems()` | 同 `gg.getResults()` |
| `gg.removeListItems(items)` | `gg.removeListItems(t)` | `true`（占位） |
| `gg.loadList()` | `gg.loadList()` | `true`（占位） |
| `gg.saveList()` | `gg.saveList()` | `true`（占位） |
| `gg.loadResults()` | `gg.loadResults()` | 同 `gg.getResults()` |
| `gg.loadScript(path)` | `gg.loadScript('/path/a.lua')` | `boolean`——文件执行成功 |
| `gg.saveVariable(name, value)` | `gg.saveVariable('k', 1)` | `true`（占位） |
| `gg.loadVariable(name)` | `gg.loadVariable('k')` | `nil`（占位） |

---

### 3.6 hookLua 系列（新增）

| 函数 | 语法 | 返回 |
|---|---|---|
| `gg.hookLua(name, fn)` | `gg.hookLua('calc', function(...) ... end)` | `boolean` |
| `gg.unhookLua(name)` | `gg.unhookLua('calc')` | `boolean` |
| `gg.callOriginal(name, ...)` | `gg.callOriginal('calc', 1, 2)` | 原函数返回值（支持多返回） |

详细说明见 [第 4 节](#4-hooklua-完整语法)。

---

### 3.7 gg 表常量总览

| 常量 | 值 |
|---|---|
| `gg.BUILD` | `7900` |
| `gg.VERSION` | `'7.9.0-gglua'` |
| `gg.VERSION_INT` | `79000` |
| `gg.PACKAGE` | 当前 App Bundle ID |
| `gg.FILES_DIR` | `<Home>/Documents` |
| `gg.CACHE_DIR` | `<Home>/Documents` |
| `gg.TYPE_*` | 见 [§1.1](#11-数值类型) |
| `gg.SIGN_*` | 见 [§1.3](#13-搜索符号常量lua) |
| `gg.REGION_*` | 见 [§1.4](#14-内存区域常量lua) |

---

## 4. hookLua 完整语法

hookLua 提供三种层次的能力，从脚本层到原生层：

### 4.1 Lua 脚本内 hook 全局函数（`gg.hookLua`）

```lua
-- 原脚本中已有全局函数
function calculateDamage(base, mult)
    return base * mult
end

-- 安装 hook：替换全局函数，原函数被保存到 registry
local ok = gg.hookLua('calculateDamage', function(base, mult)
    print('hook 捕获参数: ' .. tostring(base) .. ', ' .. tostring(mult))
    local result = gg.callOriginal('calculateDamage', base, mult)  -- 调用原函数
    return result * 2                                               -- 改写返回值
end)

-- 后续对 calculateDamage 的调用都会走 hook
local v = calculateDamage(10, 3)   -- 原函数 30，hook 后返回 60

-- 解除 hook，恢复原函数
gg.unhookLua('calculateDamage')
```

**规则：**
- `name` 必须是当前 Lua 环境中的全局函数名；hook 时若该名称不是函数，解除 hook 后会被置为 `nil`；
- hook 回调的所有参数按 Lua 原样透传；
- `gg.callOriginal(name, ...)` 调用被保存的原函数，避免递归调用 hook 自身；
- 重复 hook 同一名称会覆盖前一个 hook（原函数仍以第一次保存的为准）；
- `gg.unhookLua` 返回 `false` 表示该名称没有被 hook。

### 4.2 JS 回调 hook Lua 函数（`h5gg.hookLua`）

```javascript
// Lua 脚本中调用 calculateDamage(10, 3) 时，实际执行这里的 JS 回调
h5gg.hookLua('calculateDamage', function(base, mult) {
    console.log('来自 JS 的 hook: ' + base + ', ' + mult);
    var result = Number(base) * Number(mult);
    return result * 2;          // 返回值传回 Lua
});

// Lua 脚本执行
h5gg.doLuaString('local r = calculateDamage(10, 3); gg.toast("结果=" .. r)');

// 解除
h5gg.unhookLua('calculateDamage');
```

**参数/返回值转换规则：**

| Lua → JS | JS → Lua |
|---|---|
| number → `number` | number → number |
| string → `string` | string → string |
| boolean → `boolean` | boolean → boolean |
| table/userdata → `null` | object/array/undefined → `nil` |

### 4.3 原生 Lua C 函数 hook（`H5GGHookNativeLuaFunction`）

供插件/宿主代码使用，基于 MobileSubstrate 的 `MSHookFunction`（运行时通过 `dlsym` 查找，弱依赖）：

```cpp
extern "C" BOOL H5GGHookNativeLuaFunction(void* function, void* replacement, void** original);

static void* g_originalLuaFunc = nullptr;
H5GGHookNativeLuaFunction((void*)lua_getglobal, (void*)my_replacement, &g_originalLuaFunc);
```

成功返回 `YES`，运行环境中没有 `MSHookFunction` 符号（非越狱注入）时返回 `NO`。

---

## 5. 原生接口附录

### 5.1 `JJMemoryEngine`（优化版内存引擎，`MemScan.h`）

| 方法 | 说明 |
|---|---|
| `JJScanMemory(AddrRange range, const void* target, int type)` | 首搜/二次搜索（自动判断），带结果上限与内存预算 |
| `JJNearBySearch(size_t range, const void* target, int type)` | 邻近搜索（优化后不再逐结果建 map） |
| `bool JJReadMemory(void* buf, uint64_t addr, int type)` | 按类型读取一个值 |
| `bool JJReadValues(void* out, const uint64_t* addrs, const int* types, size_t count, size_t stride)` | 批量读取 |
| `bool JJWriteMemory(void* address, const void* target, int type)` | 按类型写入（含页保护缓存） |
| `int JJWriteValues(const void* values, const uint64_t* addrs, const int* types, size_t count, size_t stride)` | 批量写入 |
| `int JJWriteAll(const void* target, int type)` | 写入全部搜索结果 |
| `size_t getResultsCount() const` | 结果数量 |
| `vector<void*> getResults(size_t count, size_t skip = 0)` | 取地址结果 |
| `vector<JJResultItem> getResultsVector(int count, int skip = 0)` | 取带类型的结果（连续内存） |
| `vector<JJResultItem> getResultsAndTypes(int count, int skip = 0)` | 同上（兼容旧名） |
| `void getResultAt(size_t index, void** address, int8_t* type)` | 取单条结果 |
| `void clearResults()` | 清空结果 |
| `void SetFloatTolerance(float d)` / `uint64_t GetRanges() const` / `void SetRanges(uint64_t mask)` | 容差与区域掩码 |
| `bool isResultLimitHit() const` | 是否触发结果上限（400 万条） |

### 5.2 `GGLuaEngine`（`gglua.h`）

| 方法 | 说明 |
|---|---|
| `- (instancetype)initWithHost:(h5ggEngine*)host` | 创建引擎（自动注册 gg 表与兼容别名） |
| `- (BOOL)doString:(NSString*)code` | 执行 Lua 代码 |
| `- (BOOL)doFile:(NSString*)path` | 执行 Lua 文件 |
| `- (NSString*)lastError` | 最近一次错误 |
| `- (BOOL)hookGlobal:(NSString*)name replacement:(int)ref callbackId:(int)cb` | hook 全局函数（内部使用） |
| `- (BOOL)unhookGlobal:(NSString*)name` | 解除 hook |
| `- (BOOL)hasHook:(NSString*)name` | 查询 hook 状态 |
| `- (int)originalRefForName:(NSString*)name` | 取原函数的 registry ref |
| `- (int)registerJSCallback:(id)jsCallback` | 注册 JS 回调为 Lua 函数 |
| `- (void)close` | 释放 Lua 状态机 |

### 5.3 类型枚举

```cpp
enum JJ_Search_Type {
    JJ_Search_Type_Error, JJ_Search_Type_Double, JJ_Search_Type_ULong,
    JJ_Search_Type_SLong, JJ_Search_Type_Float, JJ_Search_Type_UInt,
    JJ_Search_Type_SInt, JJ_Search_Type_UShort, JJ_Search_Type_SShort,
    JJ_Search_Type_UByte, JJ_Search_Type_SByte, JJ_Search_Type_Max
};
// 长度表：{0, 8, 8, 8, 4, 4, 4, 2, 2, 1, 1}
```

---

## 6. 完整脚本示例

### 6.1 JavaScript：分批读取 + 批量修改 + hook

```javascript
h5gg.require(7.9);
h5gg.searchNumber('100', 'I32', '0x0', '0x7FFFFFFF');

var total = h5gg.getResultsCount();
console.log('结果总数: ' + total);

// 分页读取，避免一次性申请过大内存
for (var skip = 0; skip < total; skip += 500) {
    var page = h5gg.getResults(500, skip);
    var batch = [];
    for (var i = 0; i < page.length; i++) {
        batch.push({ address: page[i].address, value: '999', type: 'I32' });
    }
    h5gg.setValues(batch);          // 一次桥接批量写入
}

// hook Lua 全局函数
h5gg.hookLua('onTick', function(delta) { return Number(delta) + 1; });
h5gg.doLuaString('onTick(16)');
h5gg.unhookLua('onTick');

h5gg.clearResults();
```

### 6.2 Lua：GG 风格脚本 + hookLua

```lua
local ok = gg.hookLua('onDamage', function(base)
    local origin = gg.callOriginal('onDamage', base)
    return origin * 2
end)

gg.setRanges(gg.REGION_C_ALLOC + gg.REGION_ANONYMOUS)
gg.searchNumber('100', gg.TYPE_DWORD)
local list = gg.getResults(1000, 0)
gg.setValues({{address = list[1].address, type = list[1].type, value = 999}})
gg.toast('完成, 结果数: ' .. gg.getResultCount())
gg.clearResults()

gg.unhookLua('onDamage')
```

---

## 7. 与原版差异及已知限制

| 项目 | 说明 |
|---|---|
| **新增 JS API** | `getValues`/`setValues`（批量）、`hookLua`/`unhookLua`、`doLuaString`/`doLuaFile`/`luaLastError`、`getResultCount`/`setRanges`/`getRanges` |
| **新增 Lua API** | 全套 `gg.*` 函数与常量、`gg.hookLua`/`unhookLua`/`callOriginal` |
| **`getResults` 优化** | 原版 `std::map` 每节点一次堆分配；本版 `vector` 连续内存，400 万条硬上限 |
| **`getValue` 优化** | 移除热路径 `NSLog` 与字符串比较；`setValue` 增加页保护缓存 |
| **`searchNumber` 参数位置** | 本版 `sign` 是第 4 参数、第 3 参数占位；与 Android GG 5 参数写法不同（见 §3.1） |
| **`SIGN_NOT_EQUAL`** | 当前退化为等值搜索，不等值语义待实现 |
| **Android 专有区域常量** | `REGION_JAVA`/`REGION_ASHMEM`/`REGION_PPSSPP` 等保留兼容，iOS 上无对应区域 |
| **占位函数** | `getSpeed/setSpeed/isVisible/setVisible/processPause/processResume/processToggle/processKill/getFile/getLine/isPackageInstalled/timeJump/skipRestoreState/addListItems/...` 等仅保持语法兼容 |
| **`gg.getResults` 的 type** | 固定返回 `gg.TYPE_DWORD`（除非搜索类型可通过结果类型表还原，见源码 `gg_getResults`） |
| **原生 hook 依赖** | `H5GGHookNativeLuaFunction` 依赖运行时存在 `MSHookFunction`（越狱/substrate 环境）；非越狱环境返回 `NO` |
| **执行环境** | 产物为 arm64 iOS dylib，需越狱注入环境；建议真机回归验证 |

---

## 8. 宿主 Lua 桥接器 API（v7.9.0-gglua2 新增）

> 复刻 Sky Lua Console dylib 的 Lua 执行器原理：**定位宿主游戏进程内的 `lua_State`，解析其 Lua C API 函数指针，直接在游戏的 Lua 环境执行脚本**。
> 与 §2/§3 的「H5GG 内嵌 Lua 引擎」（`doLuaString` / `gg.*`）是**两套独立执行器**。
> 完整反汇编分析见 `LUA_BRIDGE_ANALYSIS.md`。

### 8.1 JavaScript（`h5gg.luaBridge*`）

| 函数 | 参数 | 返回 | 说明 |
|---|---|---|---|
| `h5gg.luaBridgeInit(profile)` | profile 名（`'sky-7.9'`/`'generic'`，默认 `'sky-7.9'`） | boolean | 加载偏移 profile 并解析 `lua_*` 函数指针 |
| `h5gg.luaBridgeDlsym()` | 无 | number | 用 `dlsym` 自动发现已导出的 `lua_*` 符号，返回找到的数量 |
| `h5gg.luaBridgeSetOffsets(offsets)` | 偏移字典（`{gettop,settop,getglobal,type,tolstring,loadstring,pcallk,imageIndex,...}`） | boolean | 自定义函数地址（适配任意游戏/版本） |
| `h5gg.luaBridgeScan(maxStates)` | 最大候选数（默认 16） | number | 扫描进程内存中符合 lua_State 特征的候选地址数 |
| `h5gg.luaBridgeSetState(address)` | 地址字符串（`0x...` 或十进制） | boolean | 手动指定 lua_State（会做结构校验） |
| `h5gg.luaBridgeValidate()` | 无 | boolean | 检测全局 `game` 存在，确认为游戏主状态 |
| `h5gg.luaBridgeExec(code)` | Lua 代码字符串 | string | 执行脚本；**空串=成功**，否则返回错误信息 |
| `h5gg.luaBridgeExecAsync(code, callback)` | 代码 + JS 回调 | void | 异步执行，回调参数错误信息（空串=成功） |
| `h5gg.luaBridgeCall(name, args)` | 全局函数名 + 参数数组 | string | 调用宿主 Lua 全局函数；空串=成功 |
| `h5gg.luaBridgeGetGlobal(name)` | 全局变量名 | number/string/null | 读取宿主 Lua 全局变量 |
| `h5gg.luaBridgeStatus()` | 无 | object | 状态字典（profile/state/functionsReady/candidates/error 等） |
| `h5gg.luaBridgeInstallHelpers()` | 无 | string | 注入 StartEvent/StopEvent/SetEventColor helper 脚本 |
| `h5gg.luaBridgeStartEvent(name)` | 事件元数据名 | string | 触发游戏事件（空串=成功） |

### 8.2 Lua（`gg.hostLua*`）

| 函数 | 语法 | 返回 |
|---|---|---|
| `gg.hostLuaInit(profile)` | `gg.hostLuaInit('sky-7.9')` | boolean |
| `gg.hostLuaDlsym()` | `gg.hostLuaDlsym()` | 找到的符号数 |
| `gg.hostLuaScan(max)` | `gg.hostLuaScan(16)` | 候选数量 |
| `gg.hostLuaSetState(addr)` | `gg.hostLuaSetState(0x105A3C00)` | boolean |
| `gg.hostLuaValidate()` | `gg.hostLuaValidate()` | boolean |
| `gg.hostLuaExec(code)` | `gg.hostLuaExec("print('hi')")` | `nil`=成功，否则错误字符串 |
| `gg.hostLuaCall(name, ...)` | `gg.hostLuaCall('Fn', 1, 'a')` | `nil`=成功，否则错误字符串 |
| `gg.hostLuaGetGlobal(name)` | `gg.hostLuaGetGlobal('x')` | number/string/nil |
| `gg.hostLuaStatus()` | `gg.hostLuaStatus()` | table |
| `gg.hostLuaInstallHelpers()` | `gg.hostLuaInstallHelpers()` | `true` 或 `false,err` |
| `gg.hostLuaStartEvent(name)` | `gg.hostLuaStartEvent('Event')` | `true` 或 `false,err` |

### 8.3 限制

- 直接执行要求 H5GG 注入在目标游戏进程内（同地址空间）；跨进程模式仅支持内存探测，执行返回错误。
- `sky-7.9` 偏移来自对示例 dylib 的反汇编还原，游戏版本更新后需用 `luaBridgeSetOffsets` 更新。
- 执行前后严格 `lua_gettop`/`lua_settop` 配对，不污染宿主 Lua 状态。

---

## 9. 窗口布局 API（gglua3 新增）

默认窗口改为**屏幕可用区的 60%**（原版固定 370×370 / HTML 300px），横竖屏切换自动重排，避免遮挡。

两种方法调用等价：`h5gg.xxx(...)` 或全局函数 `xxx(...)`。

| 函数 | 语法 | 说明 / 返回 |
|---|---|---|
| `setWindowScale` | `h5gg.setWindowScale(80)` | 缩放百分比 20~100；100=铺满可用区（扣状态栏 20pt 与边距 4pt） |
| `setWindowFullscreen` | `h5gg.setWindowFullscreen(true)` | 全屏开关；`false` 恢复进入全屏前的比例 |
| `setWindowSize` | `h5gg.setWindowSize(500, 400)` | 仅改尺寸，保持左上角位置；最小 160×120 |
| `setWindowRect` | `setWindowRect(60,60,500,400)` | 原版兼容，改走布局管理器；`x=y=-1` 保持位置 |
| `getWindowRect` | `var r = getWindowRect()` | 返回 `{x,y,width,height,scale,fullscreen,screenWidth,screenHeight}` |
| `resetWindow` | `resetWindow()` | 复位到默认 60% 居中 |

示例：横屏全屏 → 退出 → 缩放到 50%：

```javascript
h5gg.setWindowFullscreen(true);
setTimeout(function(){ h5gg.setWindowFullscreen(false); h5gg.setWindowScale(50); }, 2000);
console.log(getWindowRect());
```

## 10. 原生 Lua 调试控制台（gglua3 新增）

dylib 内置原生控制台（输入框 + 执行按钮 + 输出区），无需 HTML 即可输入 Lua 代码即时验证。

| 函数 | 语法 | 说明 |
|---|---|---|
| `showLuaConsole` | `h5gg.showLuaConsole()` / `showLuaConsole()` | 打开 dylib 原生 Lua 控制台 |
| `hideLuaConsole` | `h5gg.hideLuaConsole()` / `hideLuaConsole()` | 关闭控制台 |
| `luaConsoleExec` | `h5gg.luaConsoleExec("print(1+1)")` | 直接执行代码，返回错误字符串（`""`=成功）；按控制台当前模式选择内嵌/宿主 |

控制台特性：
- **拖拽/全屏/关闭**：标题栏拖动；`全屏` 按钮铺满；`关闭` 按钮收起。
- **双模式**：`gg.* 内嵌引擎`（Lua 5.3.6 + 全部 gg API，print 实时显示）；`宿主游戏 Lua`（走 luaBridgeExec，执行 `game:*` 脚本）。
- **输出捕获**：脚本 `print(...)` 通过 `outputHandler` 回调实时显示在输出区；错误红色显示。
- **回车执行**：在输入框按回车即运行；预置 Sky 事件充能示例代码。
- **异常保护**：`@try/@catch` + 有界超时，语法/运行时错误显示为可读信息，不崩溃、不卡死 WebView。

详见 [WEBVIEW_FREEZE_ANALYSIS.md](WEBVIEW_FREEZE_ANALYSIS.md) 的卡死根因与性能对照表。

## 11. 搜索能力扩展（v9.0.0-glassui 新增）

### 11.1 完整搜索类型

| 类型 | 说明 | 输入示例 |
|---|---|---|
| `I8` / `U8` | 8 位有/无符号 | `100` |
| `I16` / `U16` | 16 位有/无符号 | `1000` |
| `I32` / `U32` | 32 位有/无符号 | `100` |
| `I64` / `U64` | 64 位有/无符号 | `9876543210` |
| `F32` / `F64` | 浮点 | `1.5`，区间 `1.0~2.0` |
| `STR` | UTF-8 字符串 | `PlayerName` |

### 11.2 新增函数

| 函数 | 语法 | 说明 |
|---|---|---|
| `searchString` | `h5gg.searchString("abc", "UTF8", false, "", "")` | 字符串搜索；`encoding` 支持 `UTF8`/`UTF16`，第三参 `caseSensitive`；范围留空用全局设置 |
| `searchGroup` | `h5gg.searchGroup("100;200;300", "I32", "", "")` | 联合（分组）搜索：连续多个同类型值一次性匹配，分号分隔，最多 32 个 |
| `setSearchRangeFrom` | `h5gg.setSearchRangeFrom("0x0", "0x200000000")` | 设置全局搜索范围（持久化到 NSUserDefaults） |
| `getSearchRange` | `h5gg.getSearchRange()` | 返回 `{from, to}` |
| `getSearchConfig` | `h5gg.getSearchConfig()` | 返回 `{from, to, floatTolerance, types[...]}` |
| `setFloatTolerance` | `h5gg.setFloatTolerance("0.01")` | 浮点误差（全局持久化，clamp ≤ 100000） |

### 11.3 语义变化（重要）

- `searchNumber` 的 `param3/param4`（范围）**现在可以传空字符串**，会自动使用设置页的全局范围；
  传值时可省略 `0x` 前缀（自动补全）。
- 首次搜索 → 全新扫描；已有结果后再次调用同类型 → **自动改善搜索（refine）**。
- `searchString` / `searchGroup` 语义为「新搜索」：会先清空旧结果集。
- `searchNearby` 仍要求已有结果集，范围为十六进制 `0x2 ~ 0x1000`。

### 11.4 页面弹窗转发（避免 WebThread 改 UI 崩溃）

`window.alert / confirm / prompt` 以及 `h5gg_alert / h5gg_confirm / h5gg_prompt`
已全部改绑到主线程安全的原生弹窗。也可直接调用：

```javascript
h5gg.nativeAlert("提示内容");
var ok = h5gg.nativeConfirm("确定继续？");
var text = h5gg.nativePrompt("请输入名称", "默认值");
```

> 这三个方法内部强制主线程、不使用 `UIAlertController`、不泵 runloop，
> 因此不会出现「弹窗可见但确定点不动」或
> `These UI changes are not supported off the main thread` 崩溃。

### 11.5 设置页集中项（v9）

| 项目 | 位置 | 持久化键 |
|---|---|---|
| 搜索下限 / 上限 | 设置 → 搜索范围 | `h5gg.searchFrom` / `h5gg.searchTo` |
| 浮点误差 | 设置 → 浮点误差 | `h5gg.floatTol` |
| 窗口缩放 / 全屏 / 跟随横竖屏 | 设置 → 窗口与外观 | 运行时 |
| 主题（深色/浅色/系统） | 设置 → 窗口与外观 | 运行时 |

---

## 12. v10 新增 API（内存查看 / 收藏 / 指针链 / 脚本文件）

### 12.1 内存读取

| 函数 | 语法 | 返回 | 说明 |
|---|---|---|---|
| `readRows` | `h5gg.readRows(["0x1000","0x1004"], "I32")` | `["100","200"]` | 一次桥接批量读一屏；`STR` 按 UTF-8 读到 `\0`（最多 48 字节）。失败项为空串 |
| `readStringAt` | `h5gg.readStringAt("0x1000", 64)` | `"Player"` | 读取 C 字符串，`maxLen` 上限 512 |
| `hexDump` | `h5gg.hexDump("0x1000", 256)` | 多行文本 | 每行 `0x%012llX  XX XX …  \|ascii\|`，`len` 上限 1024 |
| `getValue` / `setValue` | 见 §3 | | 未变；`setValues` 批量写仍是最快的多地址写入方式 |

### 12.2 模块解析

| 函数 | 语法 | 返回 |
|---|---|---|
| `getModuleList` | `h5gg.getModuleList()` | `[{name, path, start, end}]`（目标进程已加载 image） |
| `moduleForAddress` | `h5gg.moduleForAddress("0x104A2C318")` | `{name:"Game", offset:"0x2C318", base:"0x104A00000", path:"/var/..."}` 或 `null` |

> 原生 UI 内部还有 2 秒 TTL 的模块缓存，列表滚动时不会反复解析 dyld。

### 12.3 指针链反向搜索（原生 UI 调用）

```objc
[h5gg startPointerScan:@"0x16BCDFA20" depth:3 maxOffset:0x400
              progress:^(int level, int found, BOOL finished) { /* 后台线程 */ }
            completion:^(NSArray* chains, NSString* error) { /* 主线程 */ }];
[h5gg cancelPointerScan];
```

`chains` 元素：

```json
{
  "depth": 2,
  "text": "[0x1048B0A40 + 0x18] → [0x104A2C318 + 0x20] → 0x16BCDFA20",
  "base": 27269699904,
  "module": "Game",
  "moduleOffset": "0xB0A40",
  "hops": [{"where": 27269699904, "offset": 24}, {"where": 27269988120, "offset": 32}]
}
```

- `depth` 1–4，`maxOffset` 0x40–0x4000（UI 提供 0x100/0x400/0x1000/0x4000）。
- 每层扫描一遍**可写**内存，8 字节对齐；64 字节桶哈希匹配，单层最多保留 6000 个候选。
- 只有最外层指针落在已加载 image 内（静态基址）才会输出，同时给出 `module + offset`。
- `progress` 在后台队列回调，UI 需自行切主线程。

### 12.4 脚本文件（内置 IDE 使用）

| 函数 | 语法 | 说明 |
|---|---|---|
| `listScriptFiles` | `h5gg.listScriptFiles()` | 列出 `Documents/` 下 `.lua/.js/.txt/.html`，返回 `[{name,path,size}]` |
| `readTextFile` | `h5gg.readTextFile("a.lua")` | 相对名自动拼 `Documents/`；也接受绝对路径 |
| `writeTextFile` | `h5gg.writeTextFile("a.lua", code)` | 写 UTF-8；脚本扩展名限制在沙盒内 |
| `pollLuaOutput` | `h5gg.pollLuaOutput()` | 取出并清空内嵌 Lua 的 `print` 输出（HTML 控制台每 700 ms 轮询） |

### 12.5 收藏地址（原生，持久化）

存储键 `h5gg.favorites.v2`，元素 `{address, type, alias, note, createdAt, lastValue}`。
UI 通过 `H5GGAddressBook` 单例读写：

```objc
[[H5GGAddressBook shared] addAddress:@"0x104A2C318" type:@"I32" alias:@"生命值"];
[[H5GGAddressBook shared] renameAddress:@"0x104A2C318" alias:@"HP"];
NSArray* list = [[H5GGAddressBook shared] filteredBy:@"生命"];  // 别名/地址/数值/类型
```

### 12.6 邻近搜索类型修复（行为变更）

v9 的 `JJNearBySearch` 把存活结果的类型写成了**上一次**的 `lastNumberType`，
导致邻近搜索后列表按旧类型解释内存（例如用 I32 搜索却显示 F32 的值）。
v10 起：

- 存活结果统一标记为**本次传入的类型**；
- `lastNumberType` 同步更新，后续 `getResults` / `getValues` 读取正确；
- 搜索页刷新后，`type` 字段与所选类型一致。

---

*本文档对应源码版本：`/workspace/H5GG-Optimized/`（基于 H5GG v7.9，当前构建 `10.0.0-studio`；7 Tab 原生工作台、内存查看、收藏地址、指针链反向搜索、液态玻璃 UI、全套搜索类型、宿主 Lua 桥接器、原生 Lua 控制台、Studio 脚本 IDE）。*

---

## 13. v11 新增与修复

### 13.1 原版页面运行（JSExport）

```js
h5gg.openHTML(html, title);   // 运行一段 HTML，整个悬浮窗替换为页面
h5gg.openJS(code, title);     // 执行 JS，console.log 回显在页面里
h5gg.openURL(url, title);     // 打开在线地址（同样注入 h5gg）
```

运行期间 `h5gg.*` 全部可用（等价原版 index.html 环境）。返回方式：左上 `← H5GG`、全页长按 1.5s、长按悬浮图标。

### 13.2 Lua 桥接版本与符号解析

```js
h5gg.luaBridgeSetVersion("5.2");   // "auto" / "5.1" / "5.2" / "5.3"
h5gg.luaBridgeSymtab();            // 返回通过 Mach-O 符号表解析到的函数个数
h5gg.luaBridgeInit("auto");        // dlsym → symtab → 内置 profile
h5gg.luaBridgeStatus();
// { resolved, resolvedTotal, symbolSource, luaVersion, candidates, state, error, ... }
```

`symbolSource` 取值：`dlsym` / `symtab` / `offsets` / `none`。

### 13.3 Lua 侧

```lua
print(gg.version())      -- "11.0.0-studio"（新增函数，修复 attempt to call a nil value）
print(gg.getVersion())   -- 同上
print(gg.VERSION)        -- 字符串常量，保留兼容
```

### 13.4 邻近搜索

```js
h5gg.searchNearby("120", "I32", "0x100");   // 数值 / 类型 / 范围 三段独立
```

UI 侧 `H5GGNearbySheet` 提供同样的三段输入；引擎侧 `JJNearBySearch` 修复了
"遍历中 push_back 导致自反馈膨胀"的崩溃点，匹配改为二分查找。

### 13.5 内存读取

`h5gg.readRows([addr...], type)` 行为不变，内存页现在会对**每个叠加类型**各调用一次（22 行/次），
用于同屏展示 i32/f32/i64/u64 等多类型读数。

---

*本文档对应源码版本：`/workspace/H5GG-Optimized/`（基于 H5GG v7.9，当前构建 `11.0.0-studio`）。*
