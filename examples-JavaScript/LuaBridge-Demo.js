// ============================================================
// H5GG 宿主 Lua 桥接器示例 (JavaScript)
//
// 复刻 Sky Lua Console dylib 的执行器原理：
//   定位宿主游戏进程内的 lua_State → 解析 lua_* C API →
//   在游戏自己的 Lua 环境中 loadstring + pcall 执行脚本。
//
// 本示例重点演示「防御式调用」：所有参数在传给桥接器前都做校验，
// 并检查返回的错误字符串，避免畸形传参导致脚本中断或崩溃。
// ============================================================

function log(s) { console.log("[LuaBridge] " + s); }

// -------- 通用防御工具 --------
// 桥接器所有「执行类」API 返回错误字符串：空串 = 成功，非空 = 错误信息。
// 统一封装，保证任何调用都不会因为异常而中断后续脚本。
function safeCall(label, fn) {
    try {
        var err = fn();
        if (err === undefined || err === null || err === "") {
            log(label + " ✓");
            return true;
        }
        log(label + " ✗ " + err);   // 把桥接器返回的错误显示出来，而不是忽略
        return false;
    } catch (e) {
        log(label + " 异常: " + (e && e.message ? e.message : e));
        return false;
    }
}

// 地址校验：只接受非空、格式为 0x 十六进制或十进制的字符串
function validAddressString(s) {
    return typeof s === "string" && /^(0x[0-9a-fA-F]+|[0-9]+)$/.test(s);
}

// -------- 1. 初始化桥接器 --------
// profile 名字非法时桥接器返回 NO 并在 status().error 里给出原因
var profile = "sky-7.9";
if (!h5gg.luaBridgeInit(profile)) {
    log("初始化失败: " + (h5gg.luaBridgeStatus().error || "未知原因"));
}

// 可选：若游戏导出 lua_* 符号，用 dlsym 自动发现（返回发现的个数）
var found = h5gg.luaBridgeDlsym();
log("dlsym 发现函数数: " + found);

// -------- 2. 定位 lua_State --------
var count = h5gg.luaBridgeScan(16);           // 上限 4096，非法值会被自动截断
log("候选 lua_State 数: " + count);

var stateAddr = "0x105A3C00";                 // 实际使用时替换为扫描到的地址
if (validAddressString(stateAddr)) {
    safeCall("setState(" + stateAddr + ")", function () {
        // 传 null/undefined/对象会返回 NO（桥接器已做类型校验，不会崩溃）
        return h5gg.luaBridgeSetState(stateAddr) ? "" : "地址不符合 lua_State 特征";
    });
} else {
    log("跳过 setState: 地址格式非法 " + stateAddr);
}

// 危险调用示范：下面这些在旧版会崩溃，现在会安全返回 false/错误字符串
log("--- 异常传参防护测试（应安全失败，不崩溃）---");
log("setState(null) => " + h5gg.luaBridgeSetState(null));
log("setState(非法字符串) => " + h5gg.luaBridgeSetState("not-an-address"));
log("setOffsets(含 null 值) => " + JSON.stringify(h5gg.luaBridgeSetOffsets({gettop: null})));

// -------- 3. 校验是否为游戏主状态 --------
var ok = h5gg.luaBridgeValidate();            // 内部检测 game 全局
log("validate: " + ok);
log("status: " + JSON.stringify(h5gg.luaBridgeStatus()));

// -------- 4. 在游戏 Lua 环境执行代码 --------
// 返回错误字符串；脚本本身有语法/运行时错误时会显示错误信息而不是崩溃
if (ok) {
    safeCall("exec(print hp)", function () {
        return h5gg.luaBridgeExec("print('hp=' .. tostring(game:getHP()))");
    });

    // 故意传入语法错误的代码 —— 应返回错误信息，不中断脚本
    safeCall("exec(语法错误)", function () {
        return h5gg.luaBridgeExec("this is not valid lua +++");
    });

    // 空代码 / 非字符串：应返回友好错误
    log("exec('') => " + h5gg.luaBridgeExec(""));
    log("exec(null) => " + h5gg.luaBridgeExec(null));

    // 异步执行 + 回调
    h5gg.luaBridgeExecAsync("print('async ok')", function (err) {
        log("async 回调: " + (err ? "错误 " + err : "成功"));
    });

    // -------- 5. 调用全局函数 / 读全局 --------
    safeCall("call(不存在函数)", function () {
        return h5gg.luaBridgeCall("__no_such_function__", [1, "abc", true]);
    });
    log("getGlobal(game) type: " + typeof h5gg.luaBridgeGetGlobal("game"));
    log("getGlobal(null) => " + JSON.stringify(h5gg.luaBridgeGetGlobal(null)));

    // -------- 6. 事件 helper --------
    safeCall("installHelpers", function () { return h5gg.luaBridgeInstallHelpers(); });
    safeCall("startEvent", function () {
        return h5gg.luaBridgeStartEvent("AvatarChargeEnergy");
    });
    log("startEvent(null) => " + h5gg.luaBridgeStartEvent(null));
}

log("示例结束 —— 所有异常传参均被安全处理。");
