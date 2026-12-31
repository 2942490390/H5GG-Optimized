// ============================================================================
//  H5GG JS API 核心示例（对象参数 / 严格校验 / 结果筛选 / 保存列表）
//
//  所有接口都支持两种调用方式：
//    1) 原版 H5GG 位置参数： h5gg.getValue(addr, 'I32')
//    2) 命名对象参数：       h5gg.getValue({ address: addr, type: 'I32' })
//
//  参数错误会抛 TypeError / RangeError / H5GGUnsupportedError，
//  可以用 try/catch 捕获，不会再静默失败或弹原生提示。
// ============================================================================

(async function () {
    function log(s) { console.log('[GGCompat-Core] ' + s); }

    // -------- 1. 搜索：原版位置参数仍然可用 --------
    h5gg.clearResults();
    h5gg.searchNumber('100', 'I32', '', '');
    log('legacy search results: ' + h5gg.getResultsCount());

    // -------- 2. 搜索：对象参数 + 符号 + 限制条数 --------
    h5gg.clearResults();
    var found = h5gg.searchNumber({
        value: '100',
        type: h5gg.TYPE_I32,      // 可用 'I32' 或 h5gg.TYPE_I32 / h5gg.TYPE_DWORD
        from: '0x0',
        to: '0x200000000',
        sign: '=',                // = != < <= > >=
        limit: 5000               // 最多保留 5000 条
    });
    log('extended search returned ' + found + ' rows');

    // -------- 3. 读取结果：筛选 + 分页 --------
    var rows = h5gg.getResults({
        maxCount: 50,
        skip: 0,
        valueMin: 0,
        type: h5gg.TYPE_I32
    });
    log('filtered rows: ' + rows.length);
    if (rows.length) {
        log('first row: ' + rows[0].address + ' = ' + rows[0].value + ' (' + rows[0].type + ')');
    }

    // -------- 4. 改善搜索（只在当前结果里筛选） --------
    if (found > 0) {
        var refined = h5gg.refineNumber({ value: '200', type: 'I32' });
        log('refined to ' + refined + ' rows');
    }

    // -------- 5. 批量读写 --------
    if (rows.length) {
        var read = h5gg.getValues([{ address: rows[0].address, type: rows[0].type }]);
        log('getValues[0].value = ' + read[0].value);

        var written = h5gg.setValues([{
            address: rows[0].address,
            type: rows[0].type,
            value: '999'
        }]);
        log('setValues wrote ' + written + ' row(s)');
    }

    // -------- 6. 保存列表 + 真实冻结 --------
    if (rows.length) {
        var added = h5gg.addListItems([{
            address: rows[0].address,
            type: rows[0].type,
            value: rows[0].value,
            freeze: true,
            name: 'demo'
        }]);
        log('list items added: ' + added + ', total: ' + h5gg.getListItems().length);

        h5gg.saveList('h5gg-core-demo.txt');
        h5gg.clearList();
        var loaded = h5gg.loadList('h5gg-core-demo.txt');
        log('list reloaded: ' + loaded);
        h5gg.clearList();
    }

    // -------- 7. 错误可以被 JS 引擎捕获 --------
    try {
        h5gg.searchNumber({ value: '100' });   // 缺少 type
    } catch (e) {
        log('caught: ' + e.name + ' - ' + e.message);
    }
    try {
        h5gg.searchNumber({ value: '100', type: 'I32', encrypted: true });
    } catch (e) {
        log('caught: ' + e.name + ' - ' + e.message);
    }
    try {
        h5gg.getValue({ address: 'not-an-address', type: 'I32' });
    } catch (e) {
        log('caught: ' + e.name + ' - ' + e.message);
    }
})();
