***************** H5GG JavaScript API 文档 *****************
适用版本: H5GG v0.0.1（版本号永久固定）
接口来源: src/core/h5gg.h 的 h5ggJSExport 协议 + src/Tweak.mm / src/ui/FloatMenu.h / src/ui/H5GGRunner.h 的 JS 注入
核对日期: 2026-12-31

【0. 总览与约定】
本版本只提供 h5gg 对象与页面级全局函数，不包含任何 gg.* 模拟对象，
也不提供 gg.TYPE_* / gg.REGION_* 等常量。文末「附录 A」给出安卓 GameGuardian
Lua API（官方文档 https://docs.gameguardian.net/classgg.html）的语法对照，
仅供从 GG 脚本迁移时参考，不能在 H5GG 中直接执行 gg.*。

约定:
- 所有 API 名称区分大小写；调用前必须存在 h5gg 对象（H5GG 页面 / 运行器自动注入）。
- address 参数: 字符串，十进制或 0x 十六进制自动识别，例如 '0x100000'、'1048576'。
- 搜索范围 from / to: 字符串，按十六进制解析，可省略 0x（'1000' 表示 0x1000）；
  留空或省略时使用全局搜索范围（默认 '0x0' ~ '0x200000000'）。
- type 参数: 字符串，取值为 I8 U8 I16 U16 I32 U32 I64 U64 F32 F64；
  字符串搜索 / 字符串读取另用 'STR'。
- 搜索结果对象的 address / value / type 全部是字符串；参与算术前请先 Number(...)。
- JS 数组下标从 0 开始（安卓 GG Lua 数组从 1 开始，迁移时注意）。
- 搜索类接口无返回值，结果通过 getResults / getResultsCount 读取。

【1. 核心流程示例】

h5gg.clearResults();
h5gg.searchNumber('100', 'I32', '', '');
var n = h5gg.getResultsCount();
if (n > 0) {
    var list = h5gg.getResults(50, 0);
    var addr = list[0].address;
    var oldValue = h5gg.getValue(addr, 'I32');
    h5gg.setValue(addr, '200', 'I32');
    h5gg.editAll('200', 'I32');
}

【2. 搜索与结果】

h5gg.require(minver)
    参数: minver 数字（例如 0.0.1）。版本号固定 0.0.1，本接口仅兼容保留，
    不做最低版本拦截，恒返回 true。

h5gg.setFloatTolerance(value)
    参数: value 字符串，F32/F64 搜索误差，>= 0（内部上限 100000）。
    格式非法时弹原生提示且不生效。无返回值。

h5gg.searchNumber(value, type, from, to)
    数值搜索 / 改善搜索。
    value: 字符串，单个数值或区间 "下限~上限"（半角 ~ 或全角 ～ 均可）。
    type: 数值类型字符串（见第 0 节）。
    from, to: 可选搜索范围（十六进制字符串，可省略 0x）；为空则用全局范围。
    已执行过搜索且结果集非空时，本次作为「改善搜索」在当前结果中筛选；
    结果集为空时会弹提示并返回，不会新开搜索。无返回值。

h5gg.searchString(text, encoding, caseSensitive, from, to)
    字符串搜索。
    text: 要搜索的文本；encoding: 'UTF8' 或 'UTF16'（含 "16" 即按 UTF-16LE）；
    caseSensitive: 布尔值，是否区分大小写；from, to: 可选范围。
    若上一次是数值搜索，会自动清空旧结果后新搜索；连续字符串搜索则在
    上一次字符串结果中筛选。无返回值。

h5gg.searchGroup(values, type, from, to)
    联合（分组）搜索：在内存中按顺序匹配连续存放的多个同类型数值。
    values: 字符串，用半角分号分隔，例如 '100;200;300'，一次最多 32 个；
    含 '~' 的片段只取 '~' 前的值（不支持区间）；type 必须为数值类型。
    每次调用都先清空旧结果（新搜索）。无返回值。

h5gg.searchNearby(value, type, range)
    邻近搜索（IGG 风格，GG Lua 无同名 API）。
    在当前结果地址前后 ±range 字节的窗口内搜索 value（可换类型），命中后
    以「新命中 + 邻近的旧结果」组成新结果集。
    value: 数值或区间字符串；type: 数值类型；range: 必须为 0x 开头的十六进制
    字符串，范围 2 ~ 4096（如 '0x100'）。
    要求当前已有搜索结果；0 命中时保留原结果并弹提示。无返回值。

h5gg.getResults(maxCount, skipCount)
    获取搜索结果数组，元素为 { address, value, type }，三个字段均为字符串。
    maxCount: 最多获取条数；skipCount: 跳过条数（可省略，默认 0）。
    字符串搜索结果的 type 为 'STR'，value 为地址处最多 64 字节文本。
    结果很多时请分段获取，避免内存暴涨。

h5gg.getResultsCount()
    返回当前结果总数（数字）。

h5gg.getResultCount()
    getResultsCount 的别名，返回当前结果总数（数字）。

h5gg.editAll(value, type)
    把当前结果集全部写成同一个值；value 为单个数值字符串，type 为数值类型。
    返回成功修改条数；结果集为空时弹提示并返回 0。

h5gg.clearResults()
    清空搜索结果。无返回值。

h5gg.getValue(address, type)
    读取单个地址的值，返回数值字符串；失败（类型/地址非法或读取失败）返回空串。

h5gg.setValue(address, value, type)
    写入单个地址，返回 true / false。

h5gg.getValues(items)
    批量读取。items 为数组，元素形如 { address: '0x...', type: 'I32' }；
    type 可省略（省略时使用上次搜索类型；上次是字符串搜索时需显式指定）。
    返回新数组，每个元素在原对象基础上补充 value 字符串；
    地址/类型非法或读取失败的元素返回 {}。

h5gg.setValues(items)
    批量写入。items 元素形如 { address: '0x...', type: 'I32', value: '123' }；
    type 可省略（使用上次搜索类型）；value 可为字符串或数字。
    返回成功写入条数。

h5gg.setRanges(mask) / h5gg.getRanges()
    兼容接口：保存 / 读取一个 32 位整数掩码并原样返回。
    当前 H5GG 的扫描范围由 searchNumber / searchString / searchGroup 的
    from / to（或全局搜索范围）决定，setRanges 不会改变扫描范围，
    本版本也不提供 REGION_* 常量。

h5gg.setSearchRangeFrom(from, to)
    设置全局搜索范围（持久化到 NSUserDefaults），from/to 按十六进制解析；
    要求 to > from，否则弹提示且不修改。无返回值。

h5gg.getSearchRange()
    返回 { from: '0x...', to: '0x...' }。

h5gg.getSearchConfig()
    返回 { from, to, floatTolerance, types }；types 为支持的类型字符串数组
    （含 'STR'）。

【3. 内存查看 / 模块 / 范围】

h5gg.readRows(addresses, type)
    批量读取。addresses: 地址字符串数组；type: 数值类型或 'STR'。
    返回字符串数组；地址非法或读取失败的位置返回空串。
    'STR' 每项最多读取 48 字节文本。

h5gg.readStringAt(address, maxLen)
    读取以 NUL 结尾的字符串；maxLen 1 ~ 512（<=0 或 >512 时按 64）。
    返回字符串，失败返回空串。

h5gg.hexDump(address, length)
    十六进制 + ASCII 转储，每行 16 字节；length 1 ~ 1024（<=0 或 >1024 时按 256）。
    返回多行字符串，失败返回空串。

h5gg.getRangesList(filter)
    返回模块 / 内存范围数组，元素为 { name, start, end }（后两者为 '0x...' 字符串，
    end 为基址 + Mach-O 虚拟大小，未知时为 0）。
    filter 省略、null 或空串: 返回全部已加载模块；
    filter 为 '0': 只返回主程序模块；
    filter 为文件名（basename 精确匹配，如 'libSystem.B.dylib'）: 返回该模块。
    跨进程模式下返回目标进程的模块列表。

h5gg.getModuleList()
    返回当前目标进程的模块数组。当前进程元素为
    { name, path, start, end, base }；跨进程回退时可能只有 name/start/end。

h5gg.moduleForAddress(address)
    查找地址所属模块，返回 { name, path, base, offset }（均为字符串）；
    未命中返回 null。

h5gg.cancelPointerScan()
    取消正在进行的指针链扫描。无返回值。
    说明: 指针链扫描入口带 block 参数，未导出到 JS，仅原生 UI 使用。

【4. 跨进程】

h5gg.getProcList(filter)
    返回运行中的 App 进程数组，元素为 { pid, name }。
    filter 省略 / null / 空串: 返回全部；否则按进程名精确匹配。
    底层无进程列表时返回 null。

h5gg.setTargetProc(pid)
    切换目标进程，返回成功 / 失败。切换成功会重置结果集并取消指针链扫描。

【5. 宿主 Lua 桥接（游戏内 Lua）】

说明: 本桥接直接定位宿主进程的 lua_State 并调用宿主 Lua C API，
不携带独立 Lua VM。执行类接口返回错误字符串，空串表示成功。

h5gg.luaBridgeSetVersion(ver)
    设置目标 Lua 版本，'5.1' / '5.2' / '5.3' / 'auto'。
    返回当前函数是否已就绪（布尔）。建议在 luaBridgeInit 之前调用。

h5gg.luaBridgeInit(profile)
    解析 / 校验宿主 Lua 函数指针。profile:
    'auto'（推荐，先符号发现再按函数签名回退）、'sky-0.16.8'、'sky-0.16.2'、
    'sky-7.9'、'generic'。返回是否初始化成功（布尔）。

h5gg.luaBridgeSymtab()
    通过 Mach-O LC_SYMTAB 符号表查找 lua_* 函数，返回新解析到的函数数量。

h5gg.luaBridgeDlsym()
    通过 dlsym(RTLD_DEFAULT) 查找已导出的 lua_* 函数，返回新解析到的数量。

h5gg.luaBridgeSetOffsets(offsets)
    设置自定义偏移表（相对 image header），返回是否成功。
    可用键: gettop, settop, getglobal, type, tolstring, tonumber, loadstring,
    pcallk, pushnumber, pushstring, gettable, pop, imageIndex, baseOffset；
    值均为数字（imageIndex 可省略，-1 表示主可执行文件）。

h5gg.luaBridgeScan(maxStates)
    扫描目标进程内存定位 lua_State 候选，返回候选数量。
    maxStates 省略 / <=0 时默认 16，上限 4096。
    候选地址可通过 luaBridgeStatus().candidateList 获取。

h5gg.luaBridgeSetState(address)
    绑定指定的 lua_State 地址（'0x...' 或十进制字符串；非法输入返回 false）。

h5gg.luaBridgeValidate()
    用宿主 game 全局 / lua_State 结构校验当前绑定的状态，返回布尔值。

h5gg.luaBridgeExec(code)
    在当前绑定的 lua_State 上同步执行 Lua 代码，返回错误字符串（'' 为成功）。

h5gg.luaBridgeExecAsync(code, callback)
    异步执行 Lua 代码；callback(err) 在完成后回调，err 为错误字符串（'' 为成功）。

h5gg.luaBridgeCall(name, args)
    调用宿主 Lua 全局函数；args 为数组（元素支持数字 / 字符串 / null）。
    返回错误字符串（'' 为成功）。

h5gg.luaBridgeGetGlobal(name)
    读取宿主 Lua 全局变量，返回可转换为 JS 的值（数字 / 字符串 / null 等）。

h5gg.luaBridgeStatus()
    返回状态字典，常用字段:
    profile, state（'0x...'）, pid, inProcess, candidates, candidateList,
    functionsReady, helpersInstalled, error, luaVersion, symbolSource,
    canExecute, canReadGlobal, canCallFunction, capabilities, bootstrap,
    resolved, resolvedTotal, coreResolved, coreTotal, functions（函数地址表）。

h5gg.luaBridgeInstallHelpers()
    注入事件 helper（StartEvent / StopEvent / SetEventColor），返回错误字符串。

h5gg.luaBridgeStartEvent(name)
    启动指定游戏事件，返回错误字符串（内部会先安装 helper）。

h5gg.showLuaConsole() / h5gg.hideLuaConsole()
    显示 / 隐藏原生 Lua 调试控制台。无返回值。

h5gg.luaConsoleExec(code)
    在控制台通道执行 Lua 代码，返回错误字符串；桥接未就绪时返回提示文本。

【6. 窗口、悬浮球与布局】

说明: 以下同名函数同时作为「全局函数」注入页面（setButtonImage 等仅全局），
以及作为 h5gg 对象方法存在（setWindowScale / setWindowFullscreen /
setWindowSize / getWindowRect / resetWindow / showLuaConsole / hideLuaConsole）。
全局函数只在 H5GG 主菜单页面可用；运行器页面只注入 h5gg 对象。

setButtonImage(source)
    设置悬浮球图标。source 支持: http(s) URL、file:// 或绝对路径、
    base64 DataURL（data:image/png;base64,...）。返回 true / false（仅全局函数）。

setButtonAction(callback)
    callback: function()，悬浮球点击时调用（开启自定义按钮行为）。无返回值。

setWindowRect(x, y, width, height)
    设置悬浮窗位置与尺寸（单位 point，尺寸会被限制在屏幕内）。
    x、y 同时为负数时保持当前位置。无返回值。

setWindowScale(percent)  /  h5gg.setWindowScale(percent)
    按屏幕可用区域的百分比设置窗口大小，20 ~ 100（超出会被钳制）。无返回值。

setWindowFullscreen(fullscreen)  /  h5gg.setWindowFullscreen(fullscreen)
    进入 / 退出全屏（布尔值）；退出时恢复之前的比例。无返回值。

setWindowSize(width, height)  /  h5gg.setWindowSize(width, height)
    只修改尺寸、保持当前位置（单位 point）。无返回值。

getWindowRect()  /  h5gg.getWindowRect()
    返回当前窗口信息字典（数字）:
    { x, y, width, height, scale, fullscreen, screenWidth, screenHeight }。

resetWindow()  /  h5gg.resetWindow()
    复位为默认布局（屏幕 94%，居中）。无返回值。

setWindowDrag(x, y, width, height)
    设置悬浮窗中可拖动的矩形区域（相对悬浮窗，单位 point）。无返回值。

setWindowTouch(flag)  或  setWindowTouch(x, y, width, height)
    控制悬浮窗触摸穿透。
    单位置参数: true = 整个悬浮窗响应触摸（不可穿透）；false = 整个悬浮窗触摸穿透。
    四参数形式: 仅 (x, y, width, height) 矩形内响应触摸，其余区域穿透。
    无返回值。

setWindowVisible(visible)
    显示 / 隐藏悬浮窗（布尔值）。无返回值。

showLuaConsole() / hideLuaConsole()
    全局同名函数：显示 / 隐藏原生 Lua 调试控制台（等价于 h5gg.showLuaConsole() /
    h5gg.hideLuaConsole()）。无返回值。

setLayoutAction(callback)
    设置横竖屏 / iPad 分屏布局变化回调；callback(width, height)。
    注册后会立即按当前屏幕尺寸回调一次。无返回值。

closeMenu() / setFloatButton() / setFloatWindow()
    已废弃的兼容占位函数，调用会弹出「已废弃请勿调用」提示。无返回值。

【7. 运行器、插件、文件与弹窗】

h5gg.openHTML(html, title)
    打开全屏 HTML 运行器（透明可拖动 WebView 浮窗），注入 h5gg 对象；
    页面可调用 __h5gg_close() 退出。无返回值。

h5gg.openURL(url, title)
    打开在线地址（必须带 scheme，如 https://）。无返回值。

h5gg.openJS(code, title)
    在空白页面中执行 JS 并回显 console 输出。无返回值。

h5gg.closeRunner()
    关闭运行器窗口。无返回值。

h5gg.loadPlugin(className, dylibPath)
    加载 dylib 并返回其中 Objective-C 类的实例（按 className 缓存）；
    路径不以 '/' 开头时相对 .app 目录。失败返回 null。

h5gg.makeTweak(iconPath, htmlPath)
    用当前 H5GG.dylib 制作定制插件：iconPath 为图标文件（< 512 KB），
    htmlPath 为 HTML 文件（< 2 MB），输出到当前 App 的 Documents/H5GG.dylib
    （沙盒不可写时 /var/tmp/H5GG.dylib）并重新签名。
    返回结果说明字符串（成功时包含输出路径）。

h5gg.listScriptFiles()
    列出 Documents 下 .lua / .js / .txt / .html 文件，
    元素为 { name, path, size }。

h5gg.readTextFile(path)
    读取文本文件；相对路径相对 Documents。返回字符串，失败返回空串。

h5gg.writeTextFile(path, text)
    写入文本文件；相对路径相对 Documents。返回 true / false。
    .lua / .js 仅允许写入当前 App 沙盒内。

h5gg.getLocalScripts()
    列出 Documents 与 .app 内的 .js / .html 脚本，元素为 { name, path }。

h5gg.pickScriptFile(callback, types)
    打开系统文件选择器；callback(path) 返回所选路径。
    types 可选，为 UTI 字符串数组（默认 ['public.executable', 'public.html']）。
    无返回值。

alert(message) / confirm(message) / prompt(message, defaultText)
    页面级原生弹窗（主线程安全实现，会替代 WebView 自带弹窗）。
    confirm 返回布尔值；prompt 返回字符串（取消时为空串）。
    h5gg_alert / h5gg_confirm / h5gg_prompt 为同功能别名。

h5gg.nativeAlert(message) / h5gg.nativeConfirm(message)
    直接调用原生弹窗；nativeConfirm 返回布尔值。

h5gg.nativePrompt(message, defaultText)
    同步原生输入框，返回字符串（取消时为空串）。

h5gg.promptAsync(message, defaultText, callback)
    异步原生输入框；callback(text) 在主线程回调，取消时 text 为空串。无返回值。

【8. 全局属性与运行器注入】

h5gg_internel_version       数字，内部版本号（0.001）。
h5gg_version_string         字符串，显示版本号（'0.0.1'）。
h5gg_js_error_handler       全局错误处理函数（initial.js 绑定到 window.onerror）。
__h5gg_close()              仅运行器页面注入，等价于 h5gg.closeRunner()。
__h5gg_version              仅运行器页面注入，字符串 '0.0.1'。

【9. 附录 A：安卓 GameGuardian Lua API 语法对照】

以下 GG 语法来自官方文档 https://docs.gameguardian.net/classgg.html 与
https://docs.gameguardian.net/classgg-members.html（核对日期 2026-12-31）。
再次强调: 这些 gg.* 函数在本版本中不存在，仅用于迁移对照。

功能            | 安卓 GG Lua                                                            | H5GG JavaScript
----------------|------------------------------------------------------------------------|---------------------------------------------------------
数值搜索        | gg.searchNumber(text, type, encrypted, sign, from, to, limit)          | h5gg.searchNumber(value, type, from, to)
改善搜索        | gg.refineNumber(text, type, encrypted, sign, from, to, limit)          | 再次调用 h5gg.searchNumber(...)
联合搜索        | gg.searchNumber('1;2;3', gg.TYPE_DWORD)                                 | h5gg.searchGroup('1;2;3', 'I32', '', '')
字符串搜索      | gg.searchNumber(':text', gg.TYPE_BYTE)（查询串语法）                   | h5gg.searchString('text', 'UTF8', false, '', '')
邻近搜索        | 无同名 API                                                              | h5gg.searchNearby(value, type, '0x100')
取结果          | gg.getResults(maxCount, skip, ...)                                     | h5gg.getResults(maxCount, skipCount)
结果数量        | gg.getResultsCount()                                                    | h5gg.getResultsCount()
全部改写        | gg.editAll(value, type)                                                 | h5gg.editAll(value, type)
清空结果        | gg.clearResults()                                                       | h5gg.clearResults()
读单个值        | gg.getValues({{address=..., flags=...}})                                | h5gg.getValue(address, type)
写单个值        | gg.setValues({{address=..., flags=..., value=...}})                     | h5gg.setValue(address, value, type)
批量读          | gg.getValues({{address, flags}, ...})                                   | h5gg.getValues([{address, type}, ...])
批量写          | gg.setValues({{address, flags, value}, ...})                            | h5gg.setValues([{address, type, value}, ...])
设置内存范围    | gg.setRanges(mask)（REGION_* 位掩码）                                   | h5gg.setRanges(mask)（保存掩码，不参与扫描）
读取内存范围    | gg.getRanges()                                                          | h5gg.getRanges()
模块 / 范围列表 | gg.getRangesList(filter)（支持通配符）                                  | h5gg.getRangesList(filter)（basename 精确匹配 / '0'）
注册 / 目标进程 | 由 GG 界面选择进程                                                      | h5gg.getProcList(filter) / h5gg.setTargetProc(pid)
显隐悬浮窗      | gg.setVisible(bool) / gg.isVisible()                                    | setWindowVisible(bool)（无 isVisible）
弹窗            | gg.alert / gg.choice / gg.multiChoice / gg.prompt                       | alert / confirm / prompt（无列表选择）

类型 / 常量对照（GG 常量值来自社区整理的常用参数表）:
GG 类型常量       GG 值    H5GG type 字符串
TYPE_BYTE         1        I8 / U8
TYPE_WORD         2        I16 / U16
TYPE_DWORD        4        I32 / U32
TYPE_QWORD        32       I64 / U64
TYPE_FLOAT        16       F32
TYPE_DOUBLE       64       F64
TYPE_XOR          8        无对应（加密值需自行处理）
TYPE_AUTO         127      无对应（需显式指定类型）

参数与语义差异（重点）:
1) GG 的 searchNumber 参数顺序是 (text, type, encrypted, sign, memoryFrom,
   memoryTo, limit)；H5GG 简化为 (value, type, from, to)，没有 encrypted、
   sign、limit 参数，只支持「等于」或 "a~b" 区间匹配。
2) GG 的查询串语法（如十六进制 'h 5C E3'、ARM 指令 '~A MOV'、文本 ':text' /
   ';text'、分组 '1;2;3::'）在 H5GG 中不兼容：H5GG 只按十进制/浮点解析数值，
   文本用 searchString，联合用 searchGroup（不支持组大小后缀）。
3) GG 结果元素为 { address (数字), value (数字), flags (TYPE_* 数字) }；
   H5GG 结果元素为 { address (字符串), value (字符串), type (字符串) }。
4) GG 的 getValues 输入用 flags，setValues 返回 true 或错误字符串；
   H5GG 输入用 type，setValues 返回成功条数（数字）。
5) GG 的 getRangesList(filter) 支持 ^ $ * ? 通配符；H5GG 只做 basename 精确匹配，
   且 '0'/空串分别表示主程序/全部。
6) GG 的 setRanges 配合 REGION_* 真正限制扫描区域；H5GG 的 setRanges 仅保存
   32 位掩码，实际范围用 from/to（或 setSearchRangeFrom）指定。
7) GG 的 gg.require(version, build) 会校验版本；H5GG 的 h5gg.require(minver)
   固定返回 true（版本永久 0.0.1）。
8) GG 的地址和数值可参与 Lua 算术；H5GG 的 address/value 都是字符串，
   请用 Number(address) / Number(value)，JS 中 + 号会做字符串拼接。
9) GG 的数组 / 结果索引从 1 开始；H5GG 的 JS 数组从 0 开始。
10) 本版本未提供: gg.getTargetInfo / getTargetPackage / toast / sleep /
    choice / multiChoice / setSpeed / loadList 等；需要等待请用 JS setTimeout。

迁移示例:
// GG Lua:
// gg.clearResults()
// gg.searchNumber('100', gg.TYPE_DWORD, false, gg.SIGN_EQUAL, 0, -1)
// local t = gg.getResults(10)
// gg.editAll('200', gg.TYPE_DWORD)
h5gg.clearResults();
h5gg.searchNumber('100', 'I32', '', '');
var t = h5gg.getResults(10, 0);
h5gg.editAll('200', 'I32');

// GG Lua:
// local r = gg.getValues({{address=0x100000000, flags=gg.TYPE_DWORD}})
// r[1].value = 123
// gg.setValues(r)
var r = h5gg.getValues([{ address: '0x100000000', type: 'I32' }]);
if (r[0] && r[0].value !== undefined) {
    var ok = h5gg.setValues([{ address: '0x100000000', type: 'I32', value: '123' }]);
}

【10. 附录 B：注意事项与常见错误】

1) 地址参数是十进制 / 0x 自动识别，但搜索范围 from/to 以及 setSearchRangeFrom
   按十六进制解析，'1000' 表示 0x1000 而不是 1000。
2) searchNearby 的 range 必须带 0x 且是十六进制，范围 2 ~ 4096；调用前必须
   已有搜索结果。
3) 搜索结果数量可能很大，getResults 请分批获取（maxCount 控制），否则容易
   内存暴涨。
4) 字符串搜索/读取结果 type 为 'STR'；编辑字符串结果请用 setValue 配合
   数值类型逐字节写入，或使用 searchString 的同长度替换思路。
5) h5gg.getResultsCount 返回的是「当前结果集」数量；clearResults 后为 0。
6) h5gg.loadPlugin 的 dylib 路径不以 '/' 开头时相对 .app 目录；className
   必须是 dylib 内实际存在的 Objective-C 类名。
7) h5gg.makeTweak 接收的是文件路径（不是 HTML/图片内容），图标 < 512 KB，
   HTML < 2 MB；已定制过的 dylib 不能再作为母体再次制作。
8) 运行器页面（openHTML / openURL / openJS）只注入 h5gg 与 __h5gg_close()，
   不注入 setButtonImage / setWindowRect 等主菜单全局函数。
9) 本版本不提供 gg.* 与任何兼容模拟接口，脚本中若出现 gg.xxx 会直接报错。
