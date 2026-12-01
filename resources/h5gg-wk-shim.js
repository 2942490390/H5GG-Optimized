// h5gg-wk-shim.js — WKWebView 下的 h5gg 兼容桥（精简同步/异步）
// 由 H5GGWKRunner 以 WKUserScript(documentStart) 注入。
// 同步 API 用 prompt("__h5gg_sync__"+JSON) 走 WKUIDelegate 拦截；
// 事件/加载类 API 用 webkit.messageHandlers.h5ggBridge.postMessage 异步。
(function () {
  if (window.__h5gg_shim_installed) return;
  window.__h5gg_shim_installed = true;
  var seq = 0, pending = {}, fnTable = {}, evtTable = {};
  var SYNC = '__h5gg_sync__';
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
  window.__h5gg_evt = function (name) {
    var fn = evtTable[name]; if (!fn) return;
    try { fn.apply(null, Array.prototype.slice.call(arguments, 1)); } catch (e) { console.error(e); }
  };
  var h = {};
  // 同步内存/引擎 API
  ['require','setFloatTolerance','searchNumber','searchNearby','getValue','setValue','editAll',
   'getResults','getResultsCount','clearResults','getLocalScripts','getRangesList','getProcList',
   'setTargetProc','makeTweak','getWindowRect','setWindowScale','setWindowFullscreen',
   'luaBridgeExec','luaBridgeStatus','readTextFile','hexDump','readStringAt','getModuleList',
   'pollLuaOutput','doLuaString'].forEach(function (name) {
    h[name] = function () { return sync(name, Array.prototype.slice.call(arguments)); };
  });
  // 执行 Lua / 打开页面
  h.doLuaString = function (code) { return sync('doLuaString', [code]); };
  h.closeRunner = function () { return sync('closeRunner', []); };
  h.close = h.closeRunner;
  h.openURL = function (u, t) { return sync('openURL', [u, t || u]); };
  h.openHTML = function (html, t) { return sync('openHTML', [html, t || 'HTML']); };
  h.openJS = function (code, t) { return sync('openJS', [code, t || 'JS']); };
  // 异步事件类
  h.setButtonAction = function (fn) { evtTable.buttonAction = fn; return asyncCall('setButtonAction', []); };
  h.setLayoutAction = function (fn) { evtTable.layoutAction = fn; return asyncCall('setLayoutAction', []); };
  h.pickScriptFile = function (fn, types) {
    var id = ++seq; fnTable[id] = fn;
    return asyncCall('pickScriptFile', [{ __fn: id }, types]);
  };
  h.loadScript = function (p) { return asyncCall('loadScript', [p]); };
  h.promptAsync = function (msg, def, cb) {
    var id = ++seq; fnTable[id] = cb;
    return asyncCall('promptAsync', [msg, def, { __fn: id }]);
  };
  window.h5gg = h;
  window.gg = h;
  // 页面 alert/confirm/prompt 由 WKUIDelegate 接管（主线程安全）
})();
