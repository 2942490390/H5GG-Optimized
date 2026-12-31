// ============================================================================
//  H5GG JS API 进阶示例（地址搜索 / 模糊 / 指针 / 进程 / 内存工具 / UI / 工具）
//
//  说明：
//   · 所有新增能力都挂在 h5gg 对象上，不提供 gg.* 全局对象。
//   · 弹窗（alert / choice / multiChoice / prompt）返回 Promise，需要 await。
//   · 无法在 iOS 忠实实现的能力会抛 H5GGUnsupportedError，不会假装成功。
// ============================================================================

(async function () {
    function log(s) { console.log('[GGCompat-Advanced] ' + s); }

    // -------- 1. 地址模式搜索 --------
    // 新搜索不支持 ?? 通配；先用精确字节模式缩小结果，再 refineAddress 掩码过滤。
    h5gg.clearResults();
    var addrHits = h5gg.searchAddress('AA BB 11 CC');
    log('address hits: ' + addrHits);
    if (addrHits > 0) {
        var refined = h5gg.refineAddress('AA ?? 11 CC');
        log('address refined: ' + refined);
    }

    // -------- 2. 模糊搜索（先 searchNumber 建结果，再 startFuzzy 建快照） --------
    h5gg.clearResults();
    h5gg.searchNumber('100', 'I32', '', '');
    if (h5gg.getResultsCount() > 0) {
        var snap = h5gg.startFuzzy('I32');
        log('fuzzy snapshot: ' + snap);
        // 让游戏数值发生变化后，再调用 searchFuzzy 比较变化量
        // sign: '=' 变化量 <= difference；'!=' 变化量 > difference；'<' 减少；'>' 增加
        // var changed = h5gg.searchFuzzy({ difference: 2, sign: '>' });
    }

    // -------- 3. 指针搜索（找出指向当前结果的指针槽） --------
    if (h5gg.getResultsCount() > 0) {
        var ptrs = h5gg.searchPointer(0x2000);
        log('pointer slots: ' + ptrs);
    }

    // -------- 4. 结果集装载 / 移除 --------
    var loaded = h5gg.loadResults([
        { address: '0x100000000', type: 'I32' },
        { address: '0x100000004', type: 'I32' }
    ]);
    log('loadResults: ' + loaded);
    var removed = h5gg.removeResults([{ address: '0x100000004', type: 'I32' }]);
    log('removeResults: ' + removed);

    // -------- 5. 目标进程信息 / 系统工具 --------
    log('target package: ' + h5gg.getTargetPackage());
    log('target info: ' + JSON.stringify(h5gg.getTargetInfo()));
    log('locale: ' + h5gg.getLocale());
    h5gg.copyText('copied by H5GG');
    log('package installed: ' + h5gg.isPackageInstalled('com.netease.sky'));

    // 进程暂停/恢复只在跨进程模式下有效；注入同进程模式会返回 false
    if (h5gg.processPause()) {
        log('target paused');
        h5gg.processResume();
    }

    // -------- 6. 内存工具 --------
    var page = '';
    try {
        page = h5gg.allocatePage(h5gg.PROT_READ | h5gg.PROT_WRITE);
        log('allocated page: ' + page);
        log('copyMemory: ' + h5gg.copyMemory('0x100000000', page, 16));
        var pageEnd = '0x' + (Number(page) + 16).toString(16);
        log('dump path: ' + h5gg.dumpMemory(page, pageEnd, 'dumps'));
    } catch (e) {
        log('memory tool error: ' + e.message);
    }

    // -------- 7. Promise UI（0-based 索引） --------
    var which = await h5gg.choice(['选项 A', '选项 B', '选项 C'], 0, '请选择一个操作');
    log('choice result (0-based index or null): ' + which);

    var picked = await h5gg.multiChoice(['读取', '写入', '冻结'], [0]);
    log('multiChoice result (indices): ' + JSON.stringify(picked));

    var input = await h5gg.prompt(
        { hp: '生命值（十进制）', gold: '金币（十进制）' },
        { hp: '100', gold: '0' }
    );
    log('prompt result: ' + JSON.stringify(input));

    var button = await h5gg.alert('示例提示', '好的', '取消');
    log('alert button index: ' + button);

    h5gg.toast('H5GG 示例提示');

    // -------- 8. 数据转换 / 变量持久化 --------
    log('bytes: ' + JSON.stringify(h5gg.bytes('AB', 'UTF-8')));
    h5gg.saveVariable({ hp: 100, gold: 200 }, 'demo-var.json');
    log('loaded variable: ' + JSON.stringify(h5gg.loadVariable('demo-var.json')));

    // -------- 9. 不支持的能力会抛异常，可被 catch --------
    try { h5gg.setSpeed(2); } catch (e) { log('caught: ' + e.name + ' - ' + e.message); }

    // -------- 10. 网络请求（Promise，受页面 CORS 限制） --------
    // h5gg.makeRequest({ url: 'https://example.com/', method: 'GET' })
    //     .then(function (r) { log('status=' + r.status + ' len=' + r.content.length); })
    //     .catch(function (e) { log('request failed: ' + e.message); });
})();
