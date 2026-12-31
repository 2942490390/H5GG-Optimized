***************** H5GG JavaScript API 文档 *****************
适用版本: H5GG v0.0.1（版本号永久固定）
接口来源: src/core/h5gg.h 的 h5ggJSExport 协议 + src/Tweak.mm / src/ui/FloatMenu.h / src/ui/H5GGRunner.h 的 JS 注入
核对日期: 2026-12-31

【0. 总览与框架约定】

本版本在原生 h5gg 对象外增加了一层 JS API 框架（web/h5gg-api.js）：
- 原版 H5GG 的位置参数语法完全保留（如 h5gg.getValue(addr, 'I32')），已有能力行为不变。
- 所有带参数的接口同时接受命名对象参数：h5gg.getValue({ address: addr, type: 'I32' })；
  第 2~8 节标注的参数名就是对象键名（参数按原版顺序书写时仍可位置传参）。
- 参数校验在 JS 层完成：缺失/类型错误抛 TypeError，数值越界抛 RangeError，
  iOS 无法实现的能力抛 H5GGUnsupportedError，均可被 try/catch 捕获。
- 安卓 GG Lua 对应能力全部挂在 h5gg 对象上（refineNumber / searchAddress /
  startFuzzy / searchFuzzy / searchPointer / loadResults / removeResults /
  getListItems 等）；不提供 gg.* 全局对象，也不能执行 gg.xxx。
- 常量：h5gg.TYPE_*（字符串 'I8'..'F64'，TYPE_DWORD 等为别名）、h5gg.SIGN_*、
  h5gg.PROT_*、h5gg.LOAD_* / SAVE_AS_TEXT、h5gg.FREEZE_NORMAL。
- 数组下标、choice / multiChoice 返回值、alert 按钮索引均从 0 开始（JS 习惯）。

约定:
- 所有 API 名称区分大小写；调用前必须存在 h5gg 对象（H5GG 页面 / 运行器自动注入）。
- address 参数: 字符串，十进制或 0x 十六进制自动识别；输入数字时按整数地址处理。
- 搜索范围 from / to: 字符串按十六进制解析，可省略 0x（'1000' 表示 0x1000）；
  数字会转成 0x 十六进制；留空或省略使用全局搜索范围（默认 '0x0' ~ '0x200000000'）。
- type 参数: 'I8' 'U8' 'I16' 'U16' 'I32' 'U32' 'I64' 'U64' 'F32' 'F64'；
  字符串搜索 / 读取另可传 'STR'。
- 搜索结果对象的 address / value / type 全部是字符串；参与算术前请先 Number(...)。
- 旧接口 searchNumber / searchString / searchGroup / searchNearby / editAll
  仍返回 undefined；带 sign/limit 的扩展 searchNumber 与 refineNumber 返回结果条数。
- 搜索范围/对象参数等更多细节见第 8 节。

【1. 核心流程示例（原版语法 / 对象语法 / 错误捕获）】

// 原版位置参数（仍可用）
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

// 对象参数 + 扩展搜索 + 错误捕获（推荐）
try {
    h5gg.clearResults();
    var hits = h5gg.searchNumber({
        value: '100', type: h5gg.TYPE_I32, sign: '=', limit: 5000
    });
    var rows = h5gg.getResults({ maxCount: 50, valueMin: 0 });
    if (rows.length) h5gg.refineNumber({ value: '200', type: 'I32' });
} catch (e) {
    console.log(e.name + ': ' + e.message);   // TypeError / RangeError / H5GGUnsupportedError
}

【2. 搜索与结果（原版接口；扩展能力见第 8 节）】

说明：本节接口均支持原版位置参数；为便于阅读，多数也支持命名对象参数
（如 h5gg.getResults({ maxCount: 50, skip: 0 })）。参数错误抛 TypeError / RangeError。

h5gg.require(minver)
    兼容保留，恒返回 true（版本号固定 0.0.1，不做最低版本拦截）。

h5gg.setFloatTolerance(value)
    F32/F64 搜索误差，value 可为数字或数字字符串，必须 >= 0（内部上限 100000）。
    非法值抛 TypeError / RangeError。

h5gg.searchNumber(value, type, from, to)
    原版位置语法：value 为单个数值或区间 "下限~上限"（~ 或 ～ 均可）；
    type 为数值类型字符串；from/to 为可选十六进制范围，为空用全局范围。
    已搜索且结果非空时为改善搜索；结果为空会弹提示并返回。返回 undefined。

h5gg.searchNumber(value, type, encrypted, sign, from, to, limit)
h5gg.searchNumber({ value, type, from, to, sign, limit, encrypted })
    扩展语法（GG 风格）：返回结果条数。
    sign: '=', '!=', '<', '<=', '>', '>=', 或 h5gg.SIGN_* 常量；
    limit: >0 时只保留前 limit 条；encrypted=true 在 iOS 无 GG 密钥表，抛
    H5GGUnsupportedError（不会假装成功）。数值格式与类型不匹配时抛 TypeError。

h5gg.searchString(text, encoding, caseSensitive, from, to)
h5gg.searchString({ text, encoding, caseSensitive, from, to })
    字符串搜索；encoding 可为 'UTF8' 或 'UTF16'（默认 UTF8）；caseSensitive
    默认 false；from/to 可选。返回 undefined。

h5gg.searchGroup(values, type, from, to)
h5gg.searchGroup({ values, type, from, to })
    联合（分组）搜索；values 可为分号字符串 '100;200;300' 或字符串数组，
    1~32 个值；type 为数值类型。每次都是新搜索（先清空旧结果）。返回 undefined。

h5gg.searchNearby(value, type, range)
h5gg.searchNearby({ value, type, range })
    邻近搜索（扫描/合并算法与上游 H5GG/H5GG 的 JJNearBySearch 逐行对齐）：
    · 对每个旧地址 s 扫描 [s - win, s + win)；win = range 向上对齐到类型宽度
      后再 +len（例：range='0x100'、I32 → win=0x104）；相邻旧地址的窗口合并，
      重叠区域只扫一次；
    · 每个窗口记录第一个命中 foundfirst 与最后一个命中 foundlast；
      旧结果从上次位置起检查：落在 (foundfirst - win, foundfirst + win) 或
      (foundlast - win, foundlast + win) 内的旧地址合并保留，并保留自己的类型
      （首扫结果未记录类型时回退为上次搜索类型），跨类型显示不再错乱；
    · 命中地址使用本次类型；range 必须是 0x 十六进制且 2~4096；要求已有结果；
      返回 undefined；
    · 与上游刻意保留的差异：0 命中时回滚旧结果并弹提示（上游会直接清空结果），
      提示出现说明该值确实不在任何窗口内，可换类型或加大 range 再试。

h5gg.getResults(maxCount, skipCount)
h5gg.getResults(maxCount, skip, addressMin, addressMax, valueMin, valueMax, type, fractional, pointer)
h5gg.getResults({ maxCount, skip, addressMin, addressMax, valueMin, valueMax, type, fractional })
    获取结果数组，元素为 { address, value, type }（均为字符串）；
    字符串搜索的 type 为 'STR'，value 最多 64 字节文本。
    原版 1~2 个参数：maxCount 最多条数、skipCount 跳过条数（默认 0）。
    对象/GG 9 参数形式支持按地址、数值、类型、fractional 过滤；默认 maxCount=100。
    说明：pointer（GG 第 9 参数）在 iOS 未实现，传入非 0 值会抛
    H5GGUnsupportedError；addressMin/valueMin 等传 0 或空表示不过滤（GG 语义）。
    结果很多时请分批获取。

h5gg.getResultsCount()
    返回当前结果总数（数字）。

h5gg.getResultCount()
    getResultsCount 的别名。

h5gg.editAll(value, type)
h5gg.editAll({ value, type })
    把当前结果全部写成同一值，返回成功条数；结果为空时弹提示并返回 0。

h5gg.clearResults()
    清空结果集。返回 undefined。

h5gg.getValue(address, type)
h5gg.getValue({ address, type })
    读取单个地址，返回字符串；读取失败返回空串。地址/类型非法抛 TypeError。

h5gg.setValue(address, value, type)
h5gg.setValue({ address, value, type })
    写入单个地址，返回 true / false。

h5gg.getValues(items)
h5gg.getValues({ items: [...] })
    批量读取；每项 { address, type, flags? }，type 可省略（用上次搜索类型）。
    返回新数组（原对象 + value 字符串）；读取失败的元素为 {}。
    flags 为 GG 兼容别名，与 type 等价（都接受 H5GG 类型字符串）。

h5gg.setValues(items)
h5gg.setValues({ items: [...] })
    批量写入；每项 { address, type|flags?, value }，返回成功条数。
    缺少 address 或 value 会抛 TypeError。

h5gg.getValuesRange(items)
    读取一组地址并返回 { min, max }（数字；无有效值时均为 null）。

h5gg.setRanges(mask) / h5gg.getRanges()
    兼容接口：保存 / 读取 32 位掩码并原样返回。实际扫描范围仍由 from/to 或
    setSearchRangeFrom 决定；本版本不提供 REGION_* 常量。

h5gg.setSearchRangeFrom(from, to)
h5gg.setSearchRangeFrom({ from, to })
    设置并持久化全局搜索范围（from/to 十六进制，to 必须大于 from）。返回 undefined。

h5gg.getSearchRange()
    返回 { from: '0x...', to: '0x...' }。

h5gg.getSearchConfig()
    返回 { from, to, floatTolerance, types }。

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
    'auto'（推荐）：按「502.0 版本锚点 + gettop 机器码特征」自动识别
      sky-0.17.1 / sky-0.16.9 / sky-0.16.2，全部失效时就地扫主二进制 __TEXT
      重取 502.0 锚点自适配新版本（无需改源码重编译）；
    'sky-0.17.1'：光遇 0.17.1 实测 RVA（Sky-Lua-Console）；
    'sky-0.16.9' / 'sky-0.16.8'（同义）：0.16.9 主二进制实测 RVA；
    'sky-0.16.2'：0.16.2 实测 RVA；'generic'：仅 dlsym 发现。
    返回是否初始化成功（布尔）。

h5gg.luaBridgeSymtab()
    通过 Mach-O LC_SYMTAB 符号表查找 lua_* 函数，返回新解析到的函数数量。

h5gg.luaBridgeDlsym()
    通过 dlsym(RTLD_DEFAULT) 查找已导出的 lua_* 函数，返回新解析到的数量。

h5gg.luaBridgeSetOffsets(offsets)
    设置自定义偏移表（相对 image header），返回是否成功。
    可用键: gettop, settop, getglobal, type, tolstring, tonumber, loadstring,
    pcallk, dostring, pushnumber, pushstring, gettable, pop, imageIndex,
    baseOffset, versionRVA, singletonRVA, stateOffset；
    值均为数字（imageIndex 可省略，-1 表示主可执行文件）。
    versionRVA = 502.0 版本常量地址（状态校验与扫描锚点）；singletonRVA/stateOffset =
    game 单例槽 / lua_State 字段偏移（直链用；0.16.x=0x55CFB50、0.17.1=0x55C07C8）。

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

【8. GG 兼容扩展 API（全部挂在 h5gg 对象上）】

说明：以下能力按安卓 GameGuardian Lua 的语义实现，但改用 JS 参数约定：
- 每个接口都支持「命名对象参数」和「位置参数」；推荐对象参数。
- 参数错误抛 TypeError / RangeError；不支持的能力抛 H5GGUnsupportedError。
- 结果集与原版 H5GG 共用同一份引擎数据；所有 search* 都会更新当前结果集。

--- 8.1 扩展搜索 ---

h5gg.refineNumber(value, type, [from, to])
h5gg.refineNumber(value, type, encrypted, sign, from, to, limit)
h5gg.refineNumber({ value, type, from, to, sign, limit, encrypted })
    在当前结果集上做改善搜索（只扫上一轮结果），返回结果条数。
    参数与扩展 searchNumber 相同；encrypted=true 抛 H5GGUnsupportedError。

h5gg.searchAddress(pattern, [from, to])
h5gg.searchAddress(pattern, mask, type, sign, from, to, limit)
h5gg.searchAddress({ pattern, from, to, mask, type, sign, limit })
    按字节模式搜索，pattern 形如 'AA BB 11'（空格/逗号分隔，1~64 字节）。
    返回结果条数；结果按当前类型读作 I8 字节值。
    新搜索只接受完全确定的字节：含 ? / ?? / * 通配符会抛 H5GGUnsupportedError，
    需先缩小结果再 refineAddress；mask 仅接受 -1（省略），sign 仅接受 '='。
    GG 的 type 参数在字节模式下被忽略。

h5gg.refineAddress(pattern)
h5gg.refineAddress(pattern, mask, type, sign, from, to, limit)
h5gg.refineAddress({ pattern })
    在当前结果地址上按字节模式过滤（支持 ?? / ** 通配），返回剩余条数。
    pattern 不合法抛 TypeError；当前结果为空抛 H5GGError。

h5gg.startFuzzy([type])
h5gg.startFuzzy({ type })
    对当前结果集建立模糊快照；type 省略时用上次搜索类型。
    返回快照条数（0 表示当前没有结果）。Android 的 startFuzzy 可从整块内存起步，
    iOS 版本要求先有一次搜索结果再建快照（内存限制）。

h5gg.searchFuzzy([difference, sign])
h5gg.searchFuzzy({ difference, sign })
    比较快照与当前值的变化量并收窄结果集；difference 默认 0，sign 仅支持
    '=', '!=', '<', '>'（默认 '='）；返回剩余条数。
    必须先 startFuzzy；目标进程改变后需重新 startFuzzy。

h5gg.searchPointer([maxOffset])
h5gg.searchPointer({ maxOffset })
    将当前结果地址作为目标，反向扫描指向它们（偏移 0~maxOffset）的指针槽；
    maxOffset 默认 0x1000，上限 0x100000；返回命中的指针槽数量（结果类型 I64）。
    当前结果为空时抛 H5GGError。

--- 8.2 结果集编辑 ---

h5gg.loadResults(items)
h5gg.loadResults({ items: [...] })
    把数组装回当前结果集；每项 { address, type? }（type 可省略，用上次类型）。
    全部 STR 或全部数值类型；混用会抛 TypeError。返回装入条数（非法项忽略）。

h5gg.removeResults(items)
h5gg.removeResults({ items: [...] })
    从当前结果集移除指定项；items 可为结果对象 { address }、地址字符串，
    或 0-based 数组下标。返回移除条数。

h5gg.getResults(...) 的地址/数值/类型/fractional 过滤见第 2 节。

--- 8.3 目标进程与系统 ---

h5gg.getTargetInfo()
    返回目标进程信息: { pid, name, processName, packageName, bundleId,
    versionName, versionCode, executablePath, inProcess, x64, pointerSize, arch }。

h5gg.getTargetPackage()
    返回目标进程 bundle id（取不到时为空串）。

h5gg.getLocale()
    返回当前系统 locale 标识，例如 'zh_CN'。

h5gg.sleep(ms)
    同步等待 ms 毫秒（0~600000）。注意会阻塞当前 JS 线程；异步等待请用 setTimeout。

h5gg.copyText(text)
    复制文本到系统剪贴板（主线程异步写入）。无返回值。

h5gg.isPackageInstalled(packageName)
    检查 App 是否已安装，返回布尔值。

h5gg.processPause() / processResume() / processToggle() / processKill()
    暂停 / 恢复 / 切换 / 杀死目标进程，返回布尔值。
    注入同进程模式（target 即当前 App）不允许暂停/杀死自己，恒返回 false；
    仅跨进程模式生效。

h5gg.isProcessPaused()
    返回由本 API 暂停的状态（仅跟踪通过 processPause 暂停的目标）。

--- 8.4 内存工具 ---

h5gg.copyMemory(from, to, bytes)
    把目标进程 from 处 bytes 字节复制到 to；bytes 1~64MB；返回布尔值。

h5gg.dumpMemory(from, to, dir?)
    导出 [from, to) 内存到 dir（相对 Documents 或沙盒内绝对路径，默认 Documents），
    文件名 dump_0x<addr>.bin；范围上限 256MB。返回写入路径；
    读取/写入失败抛 H5GGError。

h5gg.allocatePage(mode?, address?)
    在目标进程分配一页（4KB）内存；mode 为 h5gg.PROT_* 位或（默认 PROT_READ|PROT_EXEC），
    address 可选指定地址；返回分配到的地址字符串，失败抛 H5GGError。

--- 8.5 保存列表与真实冻结 ---

列表项字段: { address, type|flags, value?, freeze?, name?, freezeType? }
    address / type 必填；value 省略时会尝试从内存读取当前值；
    freeze=true 时由原生 100ms 定时器持续写回（真实冻结，不只是保存标记）；
    freezeType 目前只支持 h5gg.FREEZE_NORMAL（0），其他值抛 H5GGUnsupportedError。

h5gg.addListItems(items)
    添加或更新列表项（同一 address+type 视为同一项）；返回新增/更新条数。
    冻结项缺少 value 且读取失败时抛 H5GGError。

h5gg.getListItems()
    返回列表副本（数组），会批量刷新当前内存值:
    [{ address, type, value, freeze, name }, ...]。

h5gg.removeListItems(items)
    按结果对象 { address }、地址字符串或 0-based 下标移除；返回移除条数。

h5gg.clearList() / h5gg.getListCount()
    清空列表（返回清空条数）/ 返回当前条数。

h5gg.saveList(file, flags?)
    保存列表（文本格式，每行 address<TAB>type<TAB>value<TAB>freeze<TAB>name）。
    file 相对 Documents；flags 可传 h5gg.SAVE_AS_TEXT（默认就是文本）。返回保存条数。

h5gg.loadList(file, flags?)
    读取列表文件；返回载入条数。flags 位:
      h5gg.LOAD_APPEND        追加到现有列表（否则先清空）
      h5gg.LOAD_VALUES        载入后从内存刷新各地址当前值
      h5gg.LOAD_VALUES_FREEZE 载入后把所有项设为冻结
    文件不存在或为空抛 H5GGError。

--- 8.6 Promise UI（0-based） ---

说明：以下弹窗基于页面 DOM 实现，返回 Promise；需要 await 或 .then()。
选择/按钮索引均从 0 开始（与 JS 数组一致；不是 GG Lua 的 1-based）。

h5gg.alert(message, positive?, negative?, neutral?)
h5gg.alert({ message, positive, negative, neutral })
    按钮顺序: positive（默认 'OK'）、negative、neutral；
    Promise 解析为被点按钮的 0-based 下标，点取消/遮罩为 null。

h5gg.choice(items, selected?, message?)
h5gg.choice({ items, selected, message })
    items 为字符串数组；selected 为 0-based 预选下标；
    Promise 解析为选中下标（0-based）或 null（取消）。

h5gg.multiChoice(items, selection?, message?)
h5gg.multiChoice({ items, selection, message })
    items 为字符串数组；selection 为默认勾选的 0-based 下标数组；
    Promise 解析为勾选下标数组（升序，0-based）或 null（取消）。

h5gg.prompt(prompts, defaults?, types?)
h5gg.prompt({ prompts, defaults, types })
    prompts 可为标签数组（如 ['name','hp']）或对象（{ hp: '生命值' }）；
    defaults 可为数组或按标签/键索引的对象；types 数组元素为 'checkbox' 时显示勾选框；
    Promise 解析为按键名索引的对象（值为字符串/布尔），取消返回 null。

h5gg.toast(text)
    在页面底部显示 1.8 秒的轻提示（不阻塞、不返回 Promise）。

--- 8.7 数据与网络 ---

h5gg.bytes(text, encoding?)
    返回文本的字节数组；encoding: 'UTF-8'（默认）、'UTF-16LE'、'UTF-16BE'、'ASCII'。
    编码名非法抛 TypeError。例: h5gg.bytes('AB') => [65, 66]。

h5gg.saveVariable(value, filename) / h5gg.saveVariable({ value, filename })
    JSON 序列化并写入 filename（相对 Documents）；返回 true；
    不可序列化或写入失败抛 TypeError / H5GGError。

h5gg.loadVariable(filename)
    读取并 JSON.parse 变量；文件缺失或 JSON 非法抛 H5GGError。

h5gg.makeRequest(url, headers?, data?)
h5gg.makeRequest({ url, method, headers, data })
    用页面 XMLHttpRequest 发请求，返回 Promise<{ status, content }>；
    method 默认 GET（有 data 时 POST），对象 data 会 JSON.stringify；
    网络失败 reject H5GGError。受页面同源/CORS 限制。

--- 8.8 常量 ---

h5gg.VERSION = '0.0.1'
h5gg.TYPE_I8/U8/I16/U16/I32/U32/I64/U64/F32/F64/STR
h5gg.TYPE_BYTE='I8' / TYPE_WORD='I16' / TYPE_DWORD='I32' / TYPE_QWORD='I64' /
h5gg.TYPE_FLOAT='F32' / TYPE_DOUBLE='F64'（GG 名称的字符串别名）
h5gg.SIGN_EQUAL / SIGN_NOT_EQUAL / SIGN_LESS_OR_EQUAL / SIGN_GREATER_OR_EQUAL
h5gg.SIGN_FUZZY_EQUAL / SIGN_FUZZY_NOT_EQUAL / SIGN_FUZZY_LESS / SIGN_FUZZY_GREATER
h5gg.FREEZE_NORMAL = 0
h5gg.LOAD_APPEND = 1, h5gg.LOAD_VALUES = 2, h5gg.LOAD_VALUES_FREEZE = 4
h5gg.SAVE_AS_TEXT = 1
h5gg.PROT_NONE = 0, PROT_READ = 1, PROT_WRITE = 2, PROT_EXEC = 4

--- 8.9 明确不支持（会抛 H5GGUnsupportedError，不假装成功） ---

- h5gg.searchNumber / refineNumber 的 encrypted=true（缺少 GG 私有 XOR 密钥表）
- h5gg.getResults 的 pointer 过滤（请用 h5gg.searchPointer 或自行过滤）
- h5gg.searchAddress 新搜索中的 ? / ?? 通配符（改用 refineAddress）
- h5gg.setSpeed / getSpeed（速度修改）/ timeJump / disasm / unrandomizer
- h5gg.getSelectedResults / getSelectedListItems / getSelectedElements（无勾选状态机）
- h5gg.getActiveTab / getFile / getLine（iOS 面板与脚本来源不同）
- h5gg.showUiButton / hideUiButton / isClickedUiButton（iOS 用悬浮窗/悬浮球）
- h5gg.setRanges 的 REGION_* 过滤（只保存掩码，不参与扫描）
- 冻结模式仅支持 FREEZE_NORMAL；FREEZE_IN_RANGE / MAY_INCREASE / MAY_DECREASE 不支持
- h5gg.skipRestoreState() 为空操作（H5GG 范围不会被自动恢复）

【9. 全局属性与运行器注入】

h5gg_internel_version       数字，内部版本号（0.001）。
h5gg_version_string         字符串，显示版本号（'0.0.1'）。
h5gg_js_error_handler       全局错误处理函数（initial.js 绑定到 window.onerror）。
__h5gg_close()              仅运行器页面注入，等价于 h5gg.closeRunner()。
__h5gg_version              仅运行器页面注入，字符串 '0.0.1'。

【10. 附录 A：安卓 GameGuardian Lua API 写法对照】

以下 GG 语法来自官方文档 https://docs.gameguardian.net/classgg.html 与
https://docs.gameguardian.net/classgg-members.html（核对日期 2026-12-31）。
本版本不提供 gg.* 全局对象；所有能力都挂在 h5gg 上，推荐用对象参数。

功能              | 安卓 GG Lua                                                   | H5GG JavaScript
------------------|---------------------------------------------------------------|------------------------------------------------------------
数值搜索          | gg.searchNumber(text, type, encrypted, sign, from, to, limit)  | h5gg.searchNumber({value, type, sign, from, to, limit})
改善搜索          | gg.refineNumber(...)                                          | h5gg.refineNumber({value, type, sign, from, to, limit})
地址搜索          | gg.searchAddress(...)                                         | h5gg.searchAddress({pattern, from, to})
地址改善          | gg.refineAddress(...)                                         | h5gg.refineAddress({pattern})（支持 ??）
字符串搜索        | gg.searchNumber(':text', gg.TYPE_BYTE)                       | h5gg.searchString({text, encoding, caseSensitive})
联合搜索          | gg.searchNumber('1;2;3', gg.TYPE_DWORD)                       | h5gg.searchGroup({values:'1;2;3', type:'I32'})
邻近搜索          | 无同名 API                                                    | h5gg.searchNearby(value, type, '0x100')
模糊搜索          | gg.startFuzzy / gg.searchFuzzy                                | h5gg.startFuzzy({type}) / h5gg.searchFuzzy({difference, sign})
指针搜索          | gg.searchPointer(maxOffset, from, to, limit)                  | h5gg.searchPointer(maxOffset)
取结果            | gg.getResults(maxCount, skip, addressMin, ..., pointer)       | h5gg.getResults({maxCount, skip, addressMin, addressMax, valueMin, valueMax, type, fractional})
结果数量          | gg.getResultsCount()                                          | h5gg.getResultsCount()
移除结果          | gg.removeResults(table)                                       | h5gg.removeResults([...])
装载结果          | gg.loadResults(table)                                         | h5gg.loadResults([{address, type}])
全部改写          | gg.editAll(value, type)                                       | h5gg.editAll({value, type})
清空结果          | gg.clearResults()                                             | h5gg.clearResults()
读单个值          | gg.getValues({{address, flags}})                              | h5gg.getValue({address, type})
写单个值          | gg.setValues({{address, flags, value}})                       | h5gg.setValue({address, value, type})
批量读/写         | gg.getValues / gg.setValues                                   | h5gg.getValues / h5gg.setValues（支持 type 或 flags）
取值区间          | gg.getValuesRange(table)                                      | h5gg.getValuesRange(items)
保存列表          | gg.addListItems / getListItems / removeListItems / clearList  | h5gg.addListItems({items}) 等同名方法 + h5gg.getListItems() + h5gg.getListCount()
列表文件          | gg.loadList / saveList                                        | h5gg.loadList / h5gg.saveList（h5gg.LOAD_* / SAVE_AS_TEXT）
内存范围          | gg.getRanges / setRanges                                      | h5gg.getRanges / h5gg.setRanges（只保存掩码，不参与扫描）
范围列表          | gg.getRangesList(filter)                                      | h5gg.getRangesList(filter)（basename 精确匹配 / '0' / 空）
目标进程          | GG 界面选择进程                                                | h5gg.getProcList / h5gg.setTargetProc
目标信息          | gg.getTargetInfo / getTargetPackage                           | h5gg.getTargetInfo() / h5gg.getTargetPackage()
进程控制          | gg.processPause / processResume / processToggle / processKill | h5gg.processPause / processResume / processToggle / processKill
暂停状态          | gg.isProcessPaused()                                          | h5gg.isProcessPaused()
内存复制/导出     | gg.copyMemory / dumpMemory / allocatePage                     | h5gg.copyMemory / h5gg.dumpMemory / h5gg.allocatePage
弹窗              | gg.alert / choice / multiChoice / prompt / toast              | h5gg.alert / choice / multiChoice / prompt（Promise）/ toast
等待/剪贴板       | gg.sleep / copyText                                           | h5gg.sleep / h5gg.copyText
字节/变量         | gg.bytes / saveVariable / loadVariable                        | h5gg.bytes / h5gg.saveVariable / h5gg.loadVariable
网络              | gg.makeRequest(url, headers, data)                            | h5gg.makeRequest({url, method, headers, data})
安装检查          | gg.isPackageInstalled(pkg)                                    | h5gg.isPackageInstalled(pkg)
脚本位置          | gg.getFile / getLine                                          | 不支持（抛 H5GGUnsupportedError）
速度/反汇编       | gg.setSpeed / getSpeed / timeJump / disasm / unrandomizer     | 不支持（抛 H5GGUnsupportedError）

类型 / 常量对照:
GG 常量           GG 值   H5GG type          说明
TYPE_BYTE         1       'I8'（或 'U8'）     GG 的 BYTE 为 1 字节有符号
TYPE_WORD         2       'I16'（或 'U16'）
TYPE_DWORD        4       'I32'（或 'U32'）
TYPE_QWORD        32      'I64'（或 'U64'）
TYPE_FLOAT        16      'F32'
TYPE_DOUBLE       64      'F64'
TYPE_XOR          8       无对应
TYPE_AUTO         127     无对应（需显式指定类型）

H5GG 的常量是字符串（除 SIGN_* 为数字位）：
h5gg.TYPE_DWORD === 'I32'，h5gg.TYPE_FLOAT === 'F32'；
h5gg.SIGN_EQUAL === 536870912 等；h5gg.PROT_READ === 1 等。

参数与语义差异（重点）:
1) GG 的查询串语法（十六进制 'h 5C E3'、ARM 指令 '~A MOV'、文本 ':text' /
   ';text'、分组 '1;2;3::'）在 H5GG 中不兼容：数值只按十进制/浮点解析，文本用
   searchString，联合用 searchGroup（不支持组大小后缀）。
2) searchNumber 的 encrypted=true 不支持（iOS 无 GG XOR 密钥表，抛
   H5GGUnsupportedError）；sign 支持 = != < <= > >=；limit 支持。
3) GG 结果项是 { address(数字), value(数字), flags(TYPE_* 数字) }；
   H5GG 结果是 { address(字符串), value(字符串), type(字符串) }。
4) getValues / setValues 的输入用 type 或 flags 都可以（值是 H5GG 类型字符串），
   setValues 返回成功条数（GG 返回 true 或错误字符串）。
5) getRangesList 只做 basename 精确匹配（GG 支持 ^ $ * ? 通配）；'' / null /
   不传 = 全部，'0' = 主程序。
6) setRanges 仅保存 32 位掩码，不限制实际扫描范围；没有 REGION_* 常量。
7) require(minver) 恒返回 true（版本固定 0.0.1），不做版本门槛。
8) address/value 是字符串，算术请先 Number(...)；JS 的 + 会拼接字符串。
9) JS 数组下标、choice/multiChoice 结果、alert 按钮索引从 0 开始；GG Lua 从 1 开始。
10) startFuzzy 需要先有一次搜索结果（Android 可从未知内存起步）。
11) 新 searchAddress 不支持 ?：先用 searchNumber 缩小结果，再 refineAddress 掩码过滤。
12) getResults 的 pointer 过滤未实现；请用 h5gg.searchPointer 或自行过滤。
13) 速度修改、时间跳转、反汇编、随机数解除、UI 勾选状态、GG 悬浮按钮和
    getFile/getLine 在 iOS 不可用，调用会抛 H5GGUnsupportedError。
14) 弹窗是 Promise（DOM 实现），需要 await；toast 不返回 Promise。
15) 保存列表冻结为原生 100ms 回写，只支持 FREEZE_NORMAL；列表文件是 H5GG 的
    文本格式（address<TAB>type<TAB>value<TAB>freeze<TAB>name），不是 GG 二进制格式。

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

// 等价的对象/扩展写法（返回条数，可捕获错误）:
try {
    var hits = h5gg.searchNumber({
        value: '100', type: h5gg.TYPE_DWORD, sign: h5gg.SIGN_EQUAL, limit: 10000
    });
    if (hits > 0) {
        var rows = h5gg.getResults({ maxCount: 10, valueMin: 0 });
        h5gg.editAll({ value: '200', type: 'I32' });
    }
} catch (e) {
    console.log(e.name + ': ' + e.message);
}

【11. 附录 B：注意事项与常见错误】

1) 地址参数是十进制 / 0x 自动识别；搜索范围 from/to 与 setSearchRangeFrom
   按十六进制解析（'1000' 表示 0x1000）；对象参数里的数字地址会自动转成 0x 十六进制。
2) 所有接口都有两种调用方式。位置参数仍按原版 H5GG 顺序；不确定顺序时用对象参数，
   缺参数/多参数/未知选项会抛 TypeError，不会静默忽略。
3) 错误类型: TypeError（参数类型/缺失/选项错误）、RangeError（越界）、
   H5GGError（运行时/native 失败，带 code）、H5GGUnsupportedError（iOS 不支持）。
   统一用 try/catch 捕获；不会因为参数错误崩溃。
4) searchNumber 的扩展写法（对象或 7 参数 GG 顺序）返回结果条数；原版 2~4 参数写法
   仍返回 undefined。refineNumber 始终返回条数。
5) searchNearby 的 range 必须带 0x 且 2~4096；调用前必须先有搜索结果。
6) getResults 结果集可能很大，务必用 maxCount 分批获取；对象形式默认 100 条。
7) 字符串搜索/读取结果的 type 是 'STR'；编辑字符串结果请用数值类型逐字节 setValue。
8) h5gg.loadPlugin 的路径不以 '/' 开头时相对 .app；className 必须是 dylib 内类名。
9) h5gg.makeTweak 接收文件路径（不是内容）；图标 < 512KB，HTML < 2MB；已定制
   过的 dylib 不能再次作为母体。
10) 运行器页面只注入 h5gg 与 __h5gg_close()，不注入 setButtonImage /
    setWindowRect 等主菜单全局函数。
11) 列表冻结值由原生死循环写入（100ms），切目标进程会清空冻结定时器但保留列表内容；
    freezeType 非 FREEZE_NORMAL 会抛异常。
12) 弹窗（alert/choice/multiChoice/prompt）需要 await；alert/choice 返回 0-based 索引，
    prompt 返回按标签/键索引的对象，取消返回 null。
13) 不支持的能力（速度/反汇编/加密搜索/pointer 过滤/选中状态等）会明确抛
    H5GGUnsupportedError；不要依赖不存在的 gg.* 对象。
14) 本版本不提供 gg.* 或任何兼容模拟接口；脚本中若出现 gg.xxx 会直接报错。
