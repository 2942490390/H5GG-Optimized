// h5gg-wk-shim.js — WKWebView 下的 h5gg 完整兼容桥（v17.2）
//
// [v17.2 核心修复] 旧 shim 自己实现了一份"精简 API"，用 JS 短名经 prompt 桥传给 OC，
// OC 端再用 NSSelectorFromString(api) 查方法 —— 但真实 h5ggEngine 的 selector 都是带
// 冒号参数或 JSExportAs 别名（searchNumber:param2:param3:param4: 等），短名根本查不到，
// 于是"h5gg 对象全部用不了"。
//
// 新方案：宿主进程内维护一个真正的 JSContext（WKRunner 的 engineCtx），把真实的
// h5ggEngine 对象注入进去（ctx[@"h5gg"] = h5gg）。JSExport 协议会自动完成：
//   · JSExportAs 别名映射（h5gg.searchNumber(...) → OC searchNumber:param2:...）
//   · 参数类型转换（JS number/string/array → OC int/NSString/NSArray）
//   · 返回值转换（OC NSArray/NSString/BOOL → JS 值）
// 页面里所有 h5gg.xxx() 调用经 prompt 同步桥转给 engineCtx 里的真实对象执行，
// 拿到结果 JSON 化回传。这样页面看到的 h5gg 与 UIWebView 原版行为完全一致。
//
// 同步 API 用 prompt("__h5gg_sync__"+JSON) 走 WKUIDelegate 拦截；
// 事件/回调类 API 用 webkit.messageHandlers.h5ggBridge.postMessage 异步。
(function () {
  if (window.__h5gg_shim_installed) return;
  window.__h5gg_shim_installed = true;
  var seq = 0, pending = {}, fnTable = {}, evtTable = {};
  var SYNC = '__h5gg_sync__';

  // 同步桥：把 api 名 + 参数 JSON 传给宿主，宿主在真实 JSContext 里调 h5ggEngine。
  function sync(api, args) {
    var resp;
    try { resp = window.prompt(SYNC + JSON.stringify({ api: api, args: args || [] })); }
    catch (e) { throw new Error('h5gg sync bridge failed: ' + e); }
    if (resp == null) return null;
    var r; try { r = JSON.parse(resp); } catch (e2) { return resp; }
    if (!r) return null;
    if (r.ok === false) throw new Error(r.error || 'h5gg error');
    var d = r.data;
    if (d == null) return null;
    if (typeof d === 'string') { try { return JSON.parse(d); } catch (e3) { return d; } }
    return d;
  }

  function asyncCall(api, args) {
    return new Promise(function (resolve, reject) {
      var id = ++seq; pending[id] = { resolve: resolve, reject: reject };
      try { window.webkit.messageHandlers.h5ggBridge.postMessage({ api: api, args: args || [], cbid: id }); }
      catch (e) { delete pending[id]; reject(e); }
    });
  }

  window.__h5gg_resp = function (id, ok, data) {
    var p = pending[id]; if (!p) return; delete pending[id];
    if (!ok) { p.reject(new Error(data || 'h5gg error')); return; }
    var v = data; try { v = JSON.parse(data); } catch (e) {}
    p.resolve(v);
  };
  // 由原生回调 JS 函数（pickScriptFile / promptAsync 的 callback）
  window.__h5gg_fnresp = function (id, arg) {
    var fn = fnTable[id]; if (!fn) return; delete fnTable[id];
    try { fn(arg); } catch (e) { console.error(e); }
  };
  window.__h5gg_evt = function (name) {
    var fn = evtTable[name]; if (!fn) return;
    try { fn.apply(null, Array.prototype.slice.call(arguments, 1)); } catch (e) { console.error(e); }
  };

  var h = {};

  // ---- 回调/事件类：走异步 messageHandler，由原生转给真实 JSContext ----
  h.setButtonAction = function (fn) { evtTable.buttonAction = fn; return asyncCall('setButtonAction', []); };
  h.setLayoutAction = function (fn) { evtTable.layoutAction = fn; return asyncCall('setLayoutAction', []); };
  h.pickScriptFile = function (fn, types) {
    var id = ++seq; fnTable[id] = fn;
    return asyncCall('pickScriptFile', [{ __fn: id }, types || []]);
  };
  h.promptAsync = function (msg, def, cb) {
    var id = ++seq; if (typeof cb === 'function') fnTable[id] = cb;
    return asyncCall('promptAsync', [msg, def || '', { __fn: id }]);
  };
  h.hookLua = function (name, cb) {
    var id = ++seq;
    if (typeof cb === 'function') { fnTable[id] = cb; return sync('hookLua', [name, { __fn: id }]); }
    return sync('hookLua', [name, cb]);
  };
  h.luaBridgeExecAsync = function (code, cb) {
    var id = ++seq;
    if (typeof cb === 'function') fnTable[id] = cb;
    return sync('luaBridgeExecAsync', [code, { __fn: id }]);
  };

  // ---- 关闭 / 打开页面：同步桥（host 侧有特殊处理，避免递归 openURL）----
  h.closeRunner = function () { return sync('closeRunner', []); };
  h.close = h.closeRunner;
  h.openURL = function (u, t) { return sync('openURL', [u, t || u]); };
  h.openHTML = function (html, t) { return sync('openHTML', [html, t || 'HTML']); };
  h.openJS = function (code, t) { return sync('openJS', [code, t || 'JS']); };

  // ---- 其余全部同步 API：统一走真实 JSContext，由 JSExport 自动映射 ----
  // 覆盖 Index.html / 原版 H5GG 脚本需要的所有方法。宿主侧放在 engineCtx 里执行，
  // 只要 h5ggEngine 的 JSExport 协议暴露了该方法即可（绝大多数已暴露）。
  var SYNC_APIS = [
    'require', 'setFloatTolerance',
    'searchNumber', 'searchNearby', 'searchString', 'searchGroup',
    'getValue', 'setValue', 'getValues', 'setValues', 'editAll',
    'getResults', 'getResultsCount', 'clearResults', 'getResultCount',
    'setRanges', 'getRanges', 'getRangesList', 'getProcList', 'setTargetProc',
    'doLuaString', 'doLuaFile', 'luaLastError', 'getLocalScripts',
    'makeTweak', 'loadPlugin',
    'getWindowRect', 'setWindowScale', 'setWindowFullscreen', 'setWindowSize', 'resetWindow',
    'luaBridgeExec', 'luaBridgeStatus', 'luaBridgeCall', 'luaBridgeGetGlobal',
    'luaBridgeScan', 'luaBridgeSetState', 'luaBridgeSetVersion', 'luaBridgeInit',
    'luaBridgeStartEvent', 'luaBridgeValidate',
    'luaBridgeSymtab', 'luaBridgeDlsym', 'luaBridgeSetOffsets',
    'luaBridgeAutoConnect', 'luaBridgeDetectVersion', 'luaBridgeInstallHelpers',
    'readTextFile', 'listScriptFiles', 'pollLuaOutput', 'readStringAt',
    'hexDump', 'readRows', 'getModuleList', 'moduleForAddress',
    'nativeAlert', 'nativeConfirm', 'nativePrompt',
    'showLuaConsole', 'hideLuaConsole', 'luaConsoleExec',
    'unhookLua'
  ];
  (function () {
    for (var i = 0; i < SYNC_APIS.length; i++) {
      (function (name) {
        if (h[name]) return;  // 上面已定义的特殊方法不覆盖
        h[name] = function () { return sync(name, Array.prototype.slice.call(arguments)); };
      })(SYNC_APIS[i]);
    }
  })();

  window.h5gg = h;
  window.gg = h;
  // 版本/内部标记：Index.html 与脚本常用
  window.h5gg_internel_version = 12.0;
  window.__h5gg_version = '17.2';
  try { window.__h5gg_close = function () { h.closeRunner(); }; } catch (e) {}
  // 页面 alert/confirm/prompt 由 WKUIDelegate 接管（主线程安全）
})();
