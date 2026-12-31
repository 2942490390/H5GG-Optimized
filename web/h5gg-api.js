// ============================================================================
//  H5GG API Framework (v0.0.1)
//
//  Two layers:
//    1) Native h5gg object (Objective-C JSExport) — narrow typed primitives.
//    2) This file — the public `h5gg.*` API:
//       · original H5GG calls keep working unchanged (positional signatures)
//       · every API also accepts a named-options object: h5gg.api({...})
//       · strict validation with catchable JS errors (TypeError / RangeError)
//       · GameGuardian-compatible capabilities attached to `h5gg`
//
//  Design rules:
//    · Never silently accept wrong types/orders.
//    · Never fake an unsupported capability; throw H5GGUnsupportedError.
//    · All new public methods are attached to the h5gg object.
// ============================================================================
(function (global) {
    'use strict';

    var native = global.h5gg;
    if (!native || native.__h5gg_api__) return;

    var hasOwn = Object.prototype.hasOwnProperty;
    var slice = Array.prototype.slice;

    // ------------------------------------------------------------------
    // 1. Capture bound native methods
    // ------------------------------------------------------------------
    var N = {};
    (function collect(obj) {
        if (!obj) return;
        var p = obj, guard = 0;
        while (p && p !== Object.prototype && guard++ < 8) {
            var keys = [];
            try { keys = Object.getOwnPropertyNames(p); } catch (e) { keys = []; }
            for (var i = 0; i < keys.length; i++) {
                var k = keys[i];
                if (k === 'constructor' || hasOwn.call(N, k)) continue;
                var v = null;
                try { v = obj[k]; } catch (e) { v = null; }
                if (typeof v === 'function') N[k] = v.bind(obj);
            }
            try { p = Object.getPrototypeOf(p); } catch (e) { p = null; }
        }
    })(native);

    // Fallback manifest: JSC JSExport objects may expose methods only through
    // their exotic prototype, so bind every known native method explicitly.
    var NATIVE_MANIFEST = [
        'require','setFloatTolerance','searchNumber','searchNearby','searchString','searchGroup',
        'setSearchRangeFrom','getSearchRange','getSearchConfig','getValue','setValue','getValues',
        'setValues','editAll','getResults','getResultsCount','clearResults','getResultCount',
        'setRanges','getRanges','getLocalScripts','pickScriptFile','getRangesList','getProcList',
        'setTargetProc','loadPlugin','makeTweak','luaBridgeInit','luaBridgeSetVersion','openHTML',
        'openURL','openJS','closeRunner','luaBridgeSymtab','luaBridgeScan','luaBridgeSetState',
        'luaBridgeExec','luaBridgeExecAsync','luaBridgeCall','luaBridgeGetGlobal',
        'luaBridgeValidate','luaBridgeStatus','luaBridgeInstallHelpers','luaBridgeStartEvent',
        'luaBridgeDlsym','luaBridgeSetOffsets','setWindowScale','setWindowFullscreen',
        'setWindowSize','getWindowRect','resetWindow','showLuaConsole','hideLuaConsole',
        'luaConsoleExec','nativeAlert','nativeConfirm','nativePrompt','promptAsync','readStringAt',
        'hexDump','readRows','moduleForAddress','getModuleList','cancelPointerScan',
        'listScriptFiles','readTextFile','writeTextFile','searchNumberSigned','searchAddress',
        'refineAddress','startFuzzy','searchFuzzy','searchPointer','loadResults','removeResults',
        'truncateResults','filterResults','getResultsFiltered','getTargetInfo','getTargetPackage',
        'getLocale','sleep','copyText','isPackageInstalled','copyMemory','dumpMemory',
        'allocatePage','processPause','processResume','processToggle','processKill',
        'isProcessPaused','freezeSetItems','freezeClear'
    ];
    for (var mi = 0; mi < NATIVE_MANIFEST.length; mi++) {
        var mn = NATIVE_MANIFEST[mi];
        if (!hasOwn.call(N, mn)) {
            try {
                if (typeof native[mn] === 'function') N[mn] = native[mn].bind(native);
            } catch (e) {}
        }
    }

    // ------------------------------------------------------------------
    // 2. Small utilities + error helpers
    // ------------------------------------------------------------------
    function isPlain(v) {
        return !!v && typeof v === 'object' && !Array.isArray(v) &&
            Object.prototype.toString.call(v) === '[object Object]';
    }
    function vtype(v) {
        if (v === null) return 'null';
        if (v === undefined) return 'undefined';
        if (Array.isArray(v)) return 'array';
        return typeof v;
    }
    function trim(s) {
        return String(s).replace(/^\s+|\s+$/g, '');
    }
    function makeError(name, code, message) {
        var e = new Error(message);
        e.name = name;
        e.code = code;
        return e;
    }
    function fail(method, message, Kind) {
        throw new (Kind || TypeError)('[h5gg.' + method + '] ' + message);
    }
    function unsupported(method, feature, hint) {
        throw makeError('H5GGUnsupportedError', 'ERR_H5GG_UNSUPPORTED',
            '[h5gg.' + method + '] ' + feature + ' is not supported on iOS' +
            (hint ? ': ' + hint : ''));
    }
    function runtimeError(method, message, code) {
        throw makeError('H5GGError', code || 'ERR_H5GG_RUNTIME',
            '[h5gg.' + method + '] ' + message);
    }
    function nativeFail(method, code, what) {
        throw makeError('H5GGError', 'ERR_H5GG_NATIVE',
            '[h5gg.' + method + '] ' + what + ' failed (native code ' + code + ')');
    }

    // ------------------------------------------------------------------
    // 3. Type / argument normalization
    // ------------------------------------------------------------------
    var TYPE_ALIASES = {
        BYTE: 'I8', WORD: 'I16', DWORD: 'I32', QWORD: 'I64',
        FLOAT: 'F32', DOUBLE: 'F64', STRING: 'STR'
    };
    var NUM_TYPES = {
        I8: 1, U8: 1, I16: 1, U16: 1, I32: 1, U32: 1, I64: 1, U64: 1, F32: 1, F64: 1
    };
    var SIGN_ALIASES = {
        '==': '=', 'EQUAL': '=', 'EQ': '=',
        'NOT_EQUAL': '!=', 'NE': '!=',
        'LESS': '<', 'LT': '<',
        'LESS_OR_EQUAL': '<=', 'LE': '<=',
        'GREATER': '>', 'GT': '>',
        'GREATER_OR_EQUAL': '>=', 'GE': '>='
    };
    var SIGN_NUM = {
        536870912: '=', 268435456: '!=', 134217728: '<=', 67108864: '>='
    };

    function normType(method, key, v, allowStr) {
        if (typeof v !== 'string') {
            fail(method, '"' + key + '" expected a type string (I8..F64' +
                (allowStr ? ', STR' : '') + '), got ' + vtype(v) + '. Use h5gg.TYPE_I32 etc.');
        }
        var u = trim(v).toUpperCase();
        if (hasOwn.call(TYPE_ALIASES, u)) u = TYPE_ALIASES[u];
        if (hasOwn.call(NUM_TYPES, u) || (allowStr && u === 'STR')) return u;
        fail(method, '"' + key + '" has unknown type "' + v + '". Valid: ' +
            (allowStr ? 'I8 U8 I16 U16 I32 U32 I64 U64 F32 F64 STR' : 'I8 U8 I16 U16 I32 U32 I64 U64 F32 F64'));
    }

    function normSign(method, key, v) {
        if (typeof v === 'number') {
            if (hasOwn.call(SIGN_NUM, v)) return SIGN_NUM[v];
            fail(method, '"' + key + '" has unknown sign constant ' + v + '. Use h5gg.SIGN_* or "=", "!=", "<", "<=", ">", ">=".');
        }
        if (typeof v === 'string') {
            var s = trim(v).toUpperCase();
            if (SIGN_ALIASES[s] !== undefined) return SIGN_ALIASES[s];
            if (s === '=' || s === '!=' || s === '<' || s === '<=' || s === '>' || s === '>=') return s;
        }
        fail(method, '"' + key + '" expected a sign (=, !=, <, <=, >, >=) or h5gg.SIGN_* constant, got ' + vtype(v));
    }

    function normAddress(method, key, v) {
        if (typeof v === 'number') {
            if (!isFinite(v) || v < 0) fail(method, '"' + key + '" expected a non-negative address, got ' + v, RangeError);
            return '0x' + Math.floor(v).toString(16);
        }
        if (typeof v === 'string') {
            var s = trim(v);
            if (/^(0x[0-9a-f]+|[0-9]+)$/i.test(s)) return s;
        }
        fail(method, '"' + key + '" expected an address string (0x... or decimal) or number, got ' + (typeof v === 'string' ? 'string "' + v + '"' : vtype(v)));
    }

    function normOptAddress(method, key, v) {
        if (v === undefined || v === null || v === '' || v === 0 || v === '0') return '';
        return normAddress(method, key, v);
    }

    function normRange(method, key, v) {
        if (v === undefined || v === null) return '';
        if (typeof v === 'number') {
            if (!isFinite(v)) fail(method, '"' + key + '" is not a finite number');
            if (v < 0) return '';     // GG uses -1 as "no upper bound"
            return '0x' + Math.floor(v).toString(16);
        }
        if (typeof v === 'string') {
            var s = trim(v);
            if (s === '' || s === '-1') return '';
            if (/^(0x)?[0-9a-f]+$/i.test(s)) return s;
        }
        fail(method, '"' + key + '" expected a hex range string (0x optional), -1, or number, got ' + (typeof v === 'string' ? 'string "' + v + '"' : vtype(v)));
    }

    function normValueString(method, key, v) {
        if (typeof v === 'string') return v;
        if (typeof v === 'number') {
            if (!isFinite(v)) fail(method, '"' + key + '" is not a finite number');
            return String(v);
        }
        if (typeof v === 'boolean') return v ? '1' : '0';
        fail(method, '"' + key + '" expected string or number, got ' + vtype(v));
    }

    function normInt(method, key, v, min, max) {
        if (typeof v === 'string' && /^[-+]?\d+$/.test(trim(v))) v = Number(trim(v));
        if (typeof v !== 'number' || !isFinite(v) || Math.floor(v) !== v) {
            fail(method, '"' + key + '" expected an integer, got ' + vtype(v) + (typeof v === 'string' ? ' "' + v + '"' : ''));
        }
        if ((min !== undefined && v < min) || (max !== undefined && v > max)) {
            fail(method, '"' + key + '" out of range: ' + v + ' (expected ' + min + '..' + (max === undefined ? '∞' : max) + ')', RangeError);
        }
        return v;
    }

    function normBool(method, key, v) {
        if (typeof v === 'boolean') return v;
        if (v === 0 || v === 1) return !!v;
        if (typeof v === 'string') {
            var s = trim(v).toLowerCase();
            if (s === 'true' || s === '1') return true;
            if (s === 'false' || s === '0' || s === '') return false;
        }
        fail(method, '"' + key + '" expected a boolean, got ' + vtype(v));
    }

    function coerce(method, key, p, v) {
        switch (p.type) {
            case 'string':
                if (typeof v === 'string') return v;
                if (typeof v === 'number') return String(v);
                fail(method, '"' + key + '" expected a string, got ' + vtype(v));
                break;
            case 'value':
                return normValueString(method, key, v);
            case 'type':
                return normType(method, key, v, p.allowStr === true);
            case 'numtype':
                return normType(method, key, v, false);
            case 'opttype': {
                if (v === undefined || v === null || v === '') return '';
                return normType(method, key, v, true);
            }
            case 'address':
                return normAddress(method, key, v);
            case 'optaddress':
                return normOptAddress(method, key, v);
            case 'range':
                return normRange(method, key, v);
            case 'sign':
                return normSign(method, key, v);
            case 'int':
                return normInt(method, key, v, p.min, p.max);
            case 'number': {
                if (typeof v === 'string' && trim(v) !== '' && isFinite(Number(trim(v)))) v = Number(trim(v));
                if (typeof v !== 'number' || !isFinite(v)) fail(method, '"' + key + '" expected a finite number, got ' + vtype(v));
                if ((p.min !== undefined && v < p.min) || (p.max !== undefined && v > p.max)) {
                    fail(method, '"' + key + '" out of range: ' + v, RangeError);
                }
                return v;
            }
            case 'bool':
                return normBool(method, key, v);
            case 'array':
                if (!Array.isArray(v)) fail(method, '"' + key + '" expected an array, got ' + vtype(v));
                return v;
            case 'plain':
                if (!isPlain(v)) fail(method, '"' + key + '" expected an object, got ' + vtype(v));
                return v;
            case 'func':
                if (typeof v !== 'function') fail(method, '"' + key + '" expected a function, got ' + vtype(v));
                return v;
            case 'optvalue':
                if (v === undefined || v === null || v === '') return '';
                return normValueString(method, key, v);
            case 'any':
                return v;
            default:
                return v;
        }
    }

    function sigOf(method, spec) {
        return 'Call h5gg.' + method + '({...}) or ' + (spec.sig || ('h5gg.' + method + '(...)')) + '.';
    }

    function pick(method, spec, argsLike) {
        var args = slice.call(argsLike);
        var b = {}, isObject = false, variant = -1;

        if (args.length === 1 && isPlain(args[0])) {
            isObject = true;
            var obj = args[0];
            for (var k in obj) {
                if (!hasOwn.call(obj, k)) continue;
                var key = (spec.aliases && hasOwn.call(spec.aliases, k)) ? spec.aliases[k] : k;
                if (!hasOwn.call(spec.params, key)) {
                    fail(method, 'unknown option "' + k + '". Supported: ' + Object.keys(spec.params).join(', ') + '. ' + sigOf(method, spec));
                }
                b[key] = obj[k];
            }
        } else {
            var variants = spec.variants || [{ positional: spec.positional || [] }];
            var chosen = -1;
            for (var i = 0; i < variants.length; i++) {
                var vr = variants[i];
                if (typeof vr.when === 'function' && !vr.when(args)) continue;
                if (args.length > vr.positional.length) continue;
                chosen = i;
                break;
            }
            if (chosen < 0) {
                var gotTypes = [];
                for (var t = 0; t < args.length; t++) gotTypes.push(vtype(args[t]));
                fail(method, 'no matching signature for ' + args.length + ' argument(s) (' + gotTypes.join(', ') + '). ' + sigOf(method, spec));
            }
            variant = chosen;
            var pos = variants[chosen].positional;
            for (var j = 0; j < args.length; j++) b[pos[j]] = args[j];
        }

        for (var key2 in spec.params) {
            if (!hasOwn.call(spec.params, key2)) continue;
            var p = spec.params[key2];
            if (b[key2] === undefined) {
                if (hasOwn.call(p, 'default')) {
                    b[key2] = (typeof p.default === 'function') ? p.default() : p.default;
                } else if (p.required) {
                    fail(method, 'missing required option "' + key2 + '". ' + sigOf(method, spec));
                } else {
                    continue;
                }
            }
            b[key2] = coerce(method, key2, p, b[key2]);
        }
        b.__object = isObject;
        b.__variant = variant;
        b.__argc = args.length;
        return b;
    }

    // Array of value items: [{address, type?, value?}]
    function normalizeItems(method, items, needValue) {
        if (!Array.isArray(items)) fail(method, '"items" expected an array of {address, type, value}, got ' + vtype(items));
        var out = [];
        for (var i = 0; i < items.length; i++) {
            var it = items[i];
            if (!isPlain(it)) fail(method, 'items[' + i + '] expected an object, got ' + vtype(it));
            if (it.address === undefined) fail(method, 'items[' + i + '].address is required');
            var o = { address: normAddress(method, 'items[' + i + '].address', it.address) };
            var tp = it.type !== undefined ? it.type : it.flags;
            if (tp !== undefined) o.type = normType(method, 'items[' + i + '].type', tp, false);
            if (needValue) {
                if (it.value === undefined) fail(method, 'items[' + i + '].value is required');
                o.value = normValueString(method, 'items[' + i + '].value', it.value);
            } else if (it.value !== undefined) {
                o.value = normValueString(method, 'items[' + i + '].value', it.value);
            }
            out.push(o);
        }
        return out;
    }

    // ------------------------------------------------------------------
    // 4. Public facade
    // ------------------------------------------------------------------
    var facade = {};
    for (var nk in N) if (hasOwn.call(N, nk)) facade[nk] = N[nk];

    // Internal native helpers are not part of the public API.
    (function () {
        var hidden = ['searchNumberSigned', 'truncateResults', 'filterResults', 'getResultsFiltered', 'freezeSetItems', 'freezeClear'];
        for (var i = 0; i < hidden.length; i++) delete facade[hidden[i]];
    })();

    // ------------------------------------------------------------------
    // 5. Original H5GG APIs (same behavior, positional syntax preserved)
    // ------------------------------------------------------------------
    facade.setFloatTolerance = function () {
        var b = pick('setFloatTolerance', {
            positional: ['value'],
            params: { value: { type: 'value', required: true } },
            sig: 'h5gg.setFloatTolerance(value)'
        }, arguments);
        var tol = Number(b.value);
        if (b.value === '' || !isFinite(tol)) fail('setFloatTolerance', '"value" must be a finite number, got "' + b.value + '"');
        if (tol < 0) fail('setFloatTolerance', '"value" must be >= 0, got ' + tol, RangeError);
        N.setFloatTolerance(String(b.value));
    };

    var SEARCH_NUMBER_SPEC = {
        aliases: { text: 'value', memoryFrom: 'from', memoryTo: 'to' },
        variants: [
            { positional: ['value', 'type', 'from', 'to'],
              when: function (a) { return a.length <= 4 && !(a.length >= 3 && typeof a[2] === 'boolean'); } },
            { positional: ['value', 'type', 'encrypted', 'sign', 'from', 'to', 'limit'],
              when: function (a) { return a.length >= 5 || (a.length >= 3 && typeof a[2] === 'boolean'); } }
        ],
        params: {
            value: { type: 'value', required: true },
            type: { type: 'numtype', required: true },
            from: { type: 'range', default: '' },
            to: { type: 'range', default: '' },
            encrypted: { type: 'bool', default: false },
            sign: { type: 'sign', default: '=' },
            limit: { type: 'int', default: 0, min: 0 }
        },
        sig: 'h5gg.searchNumber(value, type[, from, to]) | h5gg.searchNumber(value, type, encrypted, sign, from, to, limit) | h5gg.searchNumber({value, type, ...})'
    };

    facade.searchNumber = function () {
        var b = pick('searchNumber', SEARCH_NUMBER_SPEC, arguments);
        var extended = b.__object || b.__variant === 1;
        if (!extended) {
            var callArgs = [b.value, b.type];
            if (b.__argc >= 3) callArgs.push(b.from);
            if (b.__argc >= 4) callArgs.push(b.to);
            N.searchNumber.apply(null, callArgs);
            return undefined;
        }
        if (b.encrypted) unsupported('searchNumber', 'encrypted=true', 'iOS has no GG XOR key table; decrypt the value first');
        if (!trim(b.value)) fail('searchNumber', '"value" must not be empty');
        var n = N.searchNumberSigned(b.value, b.type, b.sign, b.from, b.to, b.limit, false);
        if (n < 0) {
            if (n === -13) fail('searchNumber', 'a range ("a~b") cannot be combined with sign "' + b.sign + '"');
            if (n === -16) fail('searchNumber', '"value" "' + b.value + '" does not parse as ' + b.type);
            if (n === -17) runtimeError('searchNumber', 'memory scan failed');
            nativeFail('searchNumber', n, 'search');
        }
        return n;
    };

    facade.refineNumber = function () {
        var b = pick('refineNumber', {
            aliases: { text: 'value', memoryFrom: 'from', memoryTo: 'to' },
            variants: SEARCH_NUMBER_SPEC.variants,
            params: {
                value: SEARCH_NUMBER_SPEC.params.value,
                type: SEARCH_NUMBER_SPEC.params.type,
                from: SEARCH_NUMBER_SPEC.params.from,
                to: SEARCH_NUMBER_SPEC.params.to,
                encrypted: SEARCH_NUMBER_SPEC.params.encrypted,
                sign: SEARCH_NUMBER_SPEC.params.sign,
                limit: SEARCH_NUMBER_SPEC.params.limit
            },
            sig: 'h5gg.refineNumber(value, type[, from, to]) | h5gg.refineNumber({value, type, sign, limit})'
        }, arguments);
        if (b.encrypted) unsupported('refineNumber', 'encrypted=true', 'iOS has no GG XOR key table');
        if (!trim(b.value)) fail('refineNumber', '"value" must not be empty');
        var n = N.searchNumberSigned(b.value, b.type, b.sign, b.from, b.to, b.limit, true);
        if (n < 0) {
            if (n === -13) fail('refineNumber', 'a range ("a~b") cannot be combined with sign "' + b.sign + '"');
            if (n === -16) fail('refineNumber', '"value" "' + b.value + '" does not parse as ' + b.type);
            nativeFail('refineNumber', n, 'refine');
        }
        return n;
    };

    facade.searchString = function () {
        var b = pick('searchString', {
            aliases: { value: 'text' },
            positional: ['text', 'encoding', 'caseSensitive', 'from', 'to'],
            params: {
                text: { type: 'string', required: true },
                encoding: { type: 'string', default: 'UTF8' },
                caseSensitive: { type: 'bool', default: false },
                from: { type: 'range', default: '' },
                to: { type: 'range', default: '' }
            },
            sig: 'h5gg.searchString(text, encoding[, caseSensitive, from, to])'
        }, arguments);
        if (!b.text.length) fail('searchString', '"text" must not be empty');
        var enc = trim(b.encoding).toUpperCase();
        if (enc.indexOf('16') >= 0) enc = 'UTF16';
        else if (enc === 'UTF-8' || enc === 'UTF8' || enc === '') enc = 'UTF8';
        else fail('searchString', '"encoding" must be UTF8 or UTF16, got "' + b.encoding + '"');
        N.searchString(b.text, enc, b.caseSensitive, b.from, b.to);
        return undefined;
    };

    facade.searchGroup = function () {
        var b = pick('searchGroup', {
            aliases: { text: 'values', value: 'values' },
            positional: ['values', 'type', 'from', 'to'],
            params: {
                values: { type: 'any', required: true },
                type: { type: 'numtype', required: true },
                from: { type: 'range', default: '' },
                to: { type: 'range', default: '' }
            },
            sig: 'h5gg.searchGroup("1;2;3", type[, from, to])'
        }, arguments);
        var s;
        if (Array.isArray(b.values)) {
            var arr = [];
            for (var i = 0; i < b.values.length; i++) arr.push(normValueString('searchGroup', 'values[' + i + ']', b.values[i]));
            s = arr.join(';');
        } else {
            s = normValueString('searchGroup', 'values', b.values);
        }
        var parts = s.split(';');
        var count = 0;
        for (var p = 0; p < parts.length; p++) if (trim(parts[p]).length) count++;
        if (count < 1 || count > 32) fail('searchGroup', 'expected 1..32 values separated by ";", got ' + count, RangeError);
        N.searchGroup(s, b.type, b.from, b.to);
        return undefined;
    };

    facade.searchNearby = function () {
        var b = pick('searchNearby', {
            aliases: { text: 'value' },
            positional: ['value', 'type', 'range'],
            params: {
                value: { type: 'value', required: true },
                type: { type: 'numtype', required: true },
                range: { type: 'string', required: true }
            },
            sig: 'h5gg.searchNearby(value, type, "0x100")'
        }, arguments);
        var r = trim(b.range);
        if (!/^0x[0-9a-f]+$/i.test(r)) fail('searchNearby', '"range" must be a 0x-prefixed hex string, got "' + b.range + '"');
        var rv = parseInt(r, 16);
        if (!(rv >= 2 && rv <= 4096)) fail('searchNearby', '"range" must be between 2 and 4096, got ' + rv, RangeError);
        N.searchNearby(b.value, b.type, r);
        return undefined;
    };

    facade.setSearchRangeFrom = function () {
        var b = pick('setSearchRangeFrom', {
            aliases: { memoryFrom: 'from', memoryTo: 'to' },
            positional: ['from', 'to'],
            params: {
                from: { type: 'range', required: true },
                to: { type: 'range', required: true }
            },
            sig: 'h5gg.setSearchRangeFrom(from, to)'
        }, arguments);
        N.setSearchRangeFrom(b.from, b.to);
    };

    facade.editAll = function () {
        var b = pick('editAll', {
            positional: ['value', 'type'],
            params: {
                value: { type: 'value', required: true },
                type: { type: 'numtype', required: true }
            },
            sig: 'h5gg.editAll(value, type)'
        }, arguments);
        return N.editAll(b.value, b.type);
    };

    facade.getValue = function () {
        var b = pick('getValue', {
            positional: ['address', 'type'],
            params: {
                address: { type: 'address', required: true },
                type: { type: 'numtype', required: true }
            },
            sig: 'h5gg.getValue(address, type)'
        }, arguments);
        return N.getValue(b.address, b.type);
    };

    facade.setValue = function () {
        var b = pick('setValue', {
            positional: ['address', 'value', 'type'],
            params: {
                address: { type: 'address', required: true },
                value: { type: 'value', required: true },
                type: { type: 'numtype', required: true }
            },
            sig: 'h5gg.setValue(address, value, type)'
        }, arguments);
        return N.setValue(b.address, b.value, b.type);
    };

    facade.getValues = function () {
        var b = pick('getValues', {
            positional: ['items'],
            params: { items: { type: 'array', required: true } },
            sig: 'h5gg.getValues([{address, type}, ...])'
        }, arguments);
        return N.getValues(normalizeItems('getValues', b.items, false));
    };

    facade.setValues = function () {
        var b = pick('setValues', {
            positional: ['items'],
            params: { items: { type: 'array', required: true } },
            sig: 'h5gg.setValues([{address, type, value}, ...])'
        }, arguments);
        return N.setValues(normalizeItems('setValues', b.items, true));
    };

    facade.getValuesRange = function () {
        var b = pick('getValuesRange', {
            positional: ['items'],
            params: { items: { type: 'array', required: true } },
            sig: 'h5gg.getValuesRange([{address, type}, ...])'
        }, arguments);
        var items = normalizeItems('getValuesRange', b.items, false);
        if (!items.length) return { min: null, max: null };
        var rows = N.getValues(items);
        var min = null, max = null;
        for (var i = 0; i < rows.length; i++) {
            if (!rows[i] || rows[i].value === undefined) continue;
            var v = Number(rows[i].value);
            if (!isFinite(v)) continue;
            if (min === null || v < min) min = v;
            if (max === null || v > max) max = v;
        }
        return { min: min, max: max };
    };

    facade.getResultsCount = function () { return N.getResultsCount(); };
    facade.getResultCount = function () { return N.getResultCount(); };
    facade.clearResults = function () { N.clearResults(); };

    var GET_RESULTS_SPEC = {
        aliases: { skipCount: 'skip', typeFilter: 'type' },
        variants: [
            { positional: ['maxCount', 'skip'],
              when: function (a) { return a.length <= 2; } },
            { positional: ['maxCount', 'skip', 'addressMin', 'addressMax', 'valueMin', 'valueMax', 'type', 'fractional', 'pointer'],
              when: function (a) { return a.length > 2; } }
        ],
        params: {
            maxCount: { type: 'int', default: 100, min: 0 },
            skip: { type: 'int', default: 0, min: 0 },
            addressMin: { type: 'optaddress', default: '' },
            addressMax: { type: 'optaddress', default: '' },
            valueMin: { type: 'optvalue', default: '' },
            valueMax: { type: 'optvalue', default: '' },
            type: { type: 'opttype', default: '' },
            fractional: { type: 'bool', default: false },
            pointer: { type: 'any', default: null }
        },
        sig: 'h5gg.getResults(maxCount[, skip]) | h5gg.getResults({maxCount, skip, addressMin, addressMax, valueMin, valueMax, type, fractional})'
    };

    facade.getResults = function () {
        var args = slice.call(arguments);
        var isObject = args.length === 1 && isPlain(args[0]);
        if (!isObject && args.length > 2) {
            // GG positional form: numeric 0 means "unset" for range filters.
            args = args.slice();
            for (var i = 2; i <= 5; i++) {
                if (args[i] === undefined || args[i] === null || args[i] === 0) args[i] = '';
            }
        }
        var b = pick('getResults', GET_RESULTS_SPEC, args);
        if (!b.__object && b.__variant === 0) {
            return N.getResults(b.__argc >= 1 ? b.maxCount : 0, b.__argc >= 2 ? b.skip : 0);
        }
        if (b.pointer !== null && b.pointer !== undefined && b.pointer !== 0 && b.pointer !== '' && b.pointer !== '0') {
            unsupported('getResults', 'pointer filter', 'use h5gg.searchPointer or filter addresses yourself');
        }
        var filtered = b.addressMin !== '' || b.addressMax !== '' || b.valueMin !== '' || b.valueMax !== '' ||
            b.type !== '' || b.fractional;
        if (!filtered) return N.getResults(b.maxCount, b.skip);
        return N.getResultsFiltered(b.maxCount, b.skip, b.addressMin, b.addressMax,
            b.valueMin, b.valueMax, b.type, b.fractional);
    };

    facade.setRanges = function () {
        var b = pick('setRanges', {
            positional: ['mask'],
            params: { mask: { type: 'int', required: true, min: 0, max: 0x7fffffff } },
            sig: 'h5gg.setRanges(mask)'
        }, arguments);
        return N.setRanges(b.mask);
    };
    facade.getRanges = function () { return N.getRanges(); };
    facade.getSearchRange = function () { return N.getSearchRange(); };
    facade.getSearchConfig = function () { return N.getSearchConfig(); };

    facade.getRangesList = function () {
        var b = pick('getRangesList', {
            positional: ['filter'],
            params: { filter: { type: 'any', default: '' } },
            sig: 'h5gg.getRangesList(filter)'
        }, arguments);
        var f = b.filter;
        if (f === undefined || f === null) f = '';
        else if (typeof f === 'number') f = String(f);
        else if (typeof f !== 'string') fail('getRangesList', '"filter" expected a string, number or null, got ' + vtype(f));
        return N.getRangesList(f);
    };
    facade.getModuleList = function () { return N.getModuleList(); };
    facade.moduleForAddress = function () {
        var b = pick('moduleForAddress', {
            positional: ['address'],
            params: { address: { type: 'address', required: true } },
            sig: 'h5gg.moduleForAddress(address)'
        }, arguments);
        return N.moduleForAddress(b.address);
    };
    facade.cancelPointerScan = function () { N.cancelPointerScan(); };

    facade.readRows = function () {
        var b = pick('readRows', {
            positional: ['addresses', 'type'],
            params: {
                addresses: { type: 'array', required: true },
                type: { type: 'type', required: true, allowStr: true }
            },
            sig: 'h5gg.readRows([address, ...], type)'
        }, arguments);
        if (b.addresses.length > 4096) fail('readRows', 'too many addresses (' + b.addresses.length + ', max 4096)', RangeError);
        var addrs = [];
        for (var i = 0; i < b.addresses.length; i++) {
            addrs.push(normAddress('readRows', 'addresses[' + i + ']', b.addresses[i]));
        }
        return N.readRows(addrs, b.type);
    };

    facade.readStringAt = function () {
        var b = pick('readStringAt', {
            positional: ['address', 'maxLen'],
            params: {
                address: { type: 'address', required: true },
                maxLen: { type: 'int', default: 64, min: 1, max: 512 }
            },
            sig: 'h5gg.readStringAt(address, maxLen)'
        }, arguments);
        return N.readStringAt(b.address, b.maxLen);
    };

    facade.hexDump = function () {
        var b = pick('hexDump', {
            positional: ['address', 'length'],
            params: {
                address: { type: 'address', required: true },
                length: { type: 'int', default: 256, min: 1, max: 1024 }
            },
            sig: 'h5gg.hexDump(address, length)'
        }, arguments);
        return N.hexDump(b.address, b.length);
    };

    // ------------------------------------------------------------------
    // 6. GG-compatible search
    // ------------------------------------------------------------------
    facade.searchAddress = function () {
        var b = pick('searchAddress', {
            aliases: { text: 'pattern', memoryFrom: 'from', memoryTo: 'to' },
            variants: [
                { positional: ['pattern', 'from', 'to'], when: function (a) { return a.length <= 3; } },
                { positional: ['pattern', 'mask', 'type', 'sign', 'from', 'to', 'limit'], when: function (a) { return a.length > 3; } }
            ],
            params: {
                pattern: { type: 'string', required: true },
                mask: { type: 'any', default: -1 },
                type: { type: 'any', default: 'AUTO' },
                sign: { type: 'any', default: '=' },
                from: { type: 'range', default: '' },
                to: { type: 'range', default: '' },
                limit: { type: 'int', default: 0, min: 0 }
            },
            sig: 'h5gg.searchAddress("AA BB ?? 11"[, from, to])'
        }, arguments);
        if (b.mask !== -1 && b.mask !== '-1' && b.mask !== undefined && b.mask !== null) {
            unsupported('searchAddress', 'address mask', 'omit mask (use -1)');
        }
        var sg = normSign('searchAddress', 'sign', b.sign);
        if (sg !== '=') unsupported('searchAddress', 'sign ' + sg, 'byte patterns are matched exactly');
        var pat = trim(b.pattern);
        if (!pat.length) fail('searchAddress', '"pattern" must not be empty');
        if (pat.indexOf('?') >= 0 || pat.indexOf('*') >= 0) {
            unsupported('searchAddress', 'wildcards in a new search', 'first narrow results, then call h5gg.refineAddress');
        }
        var n = N.searchAddress(pat, b.from, b.to);
        if (n === -2) fail('searchAddress', '"pattern" must be hex bytes like "AA BB 11", got "' + b.pattern + '"');
        if (n < 0) nativeFail('searchAddress', n, 'address search');
        if (b.limit > 0 && N.truncateResults) n = N.truncateResults(b.limit);
        return n;
    };

    facade.refineAddress = function () {
        var b = pick('refineAddress', {
            aliases: { text: 'pattern' },
            variants: [
                { positional: ['pattern'], when: function (a) { return a.length <= 1; } },
                { positional: ['pattern', 'mask', 'type', 'sign', 'from', 'to', 'limit'], when: function (a) { return a.length > 1; } }
            ],
            params: {
                pattern: { type: 'string', required: true },
                mask: { type: 'any', default: -1 },
                type: { type: 'any', default: 'AUTO' },
                sign: { type: 'any', default: '=' },
                from: { type: 'range', default: '' },
                to: { type: 'range', default: '' },
                limit: { type: 'int', default: 0, min: 0 }
            },
            sig: 'h5gg.refineAddress("AA ?? 11")'
        }, arguments);
        if (b.mask !== -1 && b.mask !== '-1' && b.mask !== undefined && b.mask !== null) {
            unsupported('refineAddress', 'address mask');
        }
        var n = N.refineAddress(trim(b.pattern));
        if (n === -2) fail('refineAddress', '"pattern" must be hex bytes with optional ?? wildcards, got "' + b.pattern + '"');
        if (n === -3) runtimeError('refineAddress', 'current result set is empty; run a search first');
        if (n < 0) nativeFail('refineAddress', n, 'address refine');
        if (b.limit > 0 && N.truncateResults) n = N.truncateResults(b.limit);
        return n;
    };

    facade.startFuzzy = function () {
        var b = pick('startFuzzy', {
            positional: ['type'],
            params: { type: { type: 'opttype', default: '' } },
            sig: 'h5gg.startFuzzy([type])'
        }, arguments);
        var n = N.startFuzzy(b.type);
        if (n === -2) fail('startFuzzy', 'unknown type "' + b.type + '"');
        if (n < 0) nativeFail('startFuzzy', n, 'fuzzy start');
        return n;
    };

    facade.searchFuzzy = function () {
        var b = pick('searchFuzzy', {
            positional: ['difference', 'sign'],
            params: {
                difference: { type: 'number', default: 0, min: 0 },
                sign: { type: 'sign', default: '=' }
            },
            sig: 'h5gg.searchFuzzy([difference, sign])'
        }, arguments);
        var fsign = b.sign;
        // GG fuzzy constants reuse the regular SIGN bits: map <= / >= to fuzzy < / >
        if (fsign === '<=') fsign = '<';
        else if (fsign === '>=') fsign = '>';
        if (fsign !== '=' && fsign !== '!=' && fsign !== '<' && fsign !== '>') {
            fail('searchFuzzy', '"sign" must be =, !=, < or >, got "' + b.sign + '"');
        }
        var n = N.searchFuzzy(b.difference, fsign);
        if (n === -2) runtimeError('searchFuzzy', 'no fuzzy snapshot; call h5gg.startFuzzy() first');
        if (n === -3) runtimeError('searchFuzzy', 'target process changed; call h5gg.startFuzzy() again');
        if (n < 0) nativeFail('searchFuzzy', n, 'fuzzy search');
        return n;
    };

    facade.searchPointer = function () {
        var b = pick('searchPointer', {
            positional: ['maxOffset'],
            params: { maxOffset: { type: 'int', default: 0x1000, min: 0, max: 0x100000 } },
            sig: 'h5gg.searchPointer([maxOffset])'
        }, arguments);
        var n = N.searchPointer(b.maxOffset);
        if (n === -2) runtimeError('searchPointer', 'current result set is empty; run a search first');
        if (n < 0) nativeFail('searchPointer', n, 'pointer search');
        return n;
    };

    // ------------------------------------------------------------------
    // 7. GG-compatible results editing
    // ------------------------------------------------------------------
    function normalizeResultItems(method, items) {
        if (!Array.isArray(items)) fail(method, '"items" expected an array, got ' + vtype(items));
        var out = [];
        for (var i = 0; i < items.length; i++) {
            var it = items[i];
            if (typeof it === 'number') {
                out.push(normInt(method, 'items[' + i + ']', it, 0));
            } else if (typeof it === 'string') {
                out.push(normAddress(method, 'items[' + i + ']', it));
            } else if (isPlain(it)) {
                if (it.address === undefined) fail(method, 'items[' + i + '].address is required');
                var o = { address: normAddress(method, 'items[' + i + '].address', it.address) };
                var tp = it.type !== undefined ? it.type : it.flags;
                if (tp !== undefined) o.type = normType(method, 'items[' + i + '].type', tp, true);
                out.push(o);
            } else {
                fail(method, 'items[' + i + '] expected an index, address string or {address}, got ' + vtype(it));
            }
        }
        return out;
    }

    facade.loadResults = function () {
        var b = pick('loadResults', {
            aliases: { results: 'items' },
            positional: ['items'],
            params: { items: { type: 'array', required: true } },
            sig: 'h5gg.loadResults([{address, type}, ...])'
        }, arguments);
        var items = normalizeResultItems('loadResults', b.items);
        var hasStr = false, hasNum = false;
        for (var i = 0; i < items.length; i++) {
            if (items[i].type === 'STR') hasStr = true;
            else if (items[i].type) hasNum = true;
        }
        if (hasStr && hasNum) fail('loadResults', 'cannot mix STR and numeric types in one result set');
        var n = N.loadResults(items);
        return n < 0 ? 0 : n;
    };

    facade.removeResults = function () {
        var b = pick('removeResults', {
            aliases: { results: 'items' },
            positional: ['items'],
            params: { items: { type: 'array', required: true } },
            sig: 'h5gg.removeResults([address|index|{address}, ...])'
        }, arguments);
        var items = normalizeResultItems('removeResults', b.items);
        var n = N.removeResults(items);
        return n < 0 ? 0 : n;
    };

    // ------------------------------------------------------------------
    // 8. Target / process / system
    // ------------------------------------------------------------------
    facade.getProcList = function () {
        var b = pick('getProcList', {
            positional: ['filter'],
            params: { filter: { type: 'any', default: undefined } },
            sig: 'h5gg.getProcList([filter])'
        }, arguments);
        var f = b.filter;
        if (f === undefined || f === null) f = '';
        else if (typeof f !== 'string' && typeof f !== 'number') fail('getProcList', '"filter" expected a string, got ' + vtype(f));
        return N.getProcList(f);
    };

    facade.setTargetProc = function () {
        var b = pick('setTargetProc', {
            positional: ['pid'],
            params: { pid: { type: 'int', required: true, min: 0 } },
            sig: 'h5gg.setTargetProc(pid)'
        }, arguments);
        var ok = N.setTargetProc(b.pid);
        if (ok) {
            try { if (N.freezeClear) N.freezeClear(); } catch (e) {}
        }
        return ok;
    };

    facade.getTargetInfo = function () { return N.getTargetInfo(); };
    facade.getTargetPackage = function () { return N.getTargetPackage(); };
    facade.getLocale = function () { return N.getLocale(); };

    facade.sleep = function () {
        var b = pick('sleep', {
            positional: ['ms'],
            params: { ms: { type: 'int', required: true, min: 0, max: 600000 } },
            sig: 'h5gg.sleep(ms)'
        }, arguments);
        N.sleep(b.ms);
    };

    facade.copyText = function () {
        var b = pick('copyText', {
            positional: ['text'],
            params: { text: { type: 'string', required: true } },
            sig: 'h5gg.copyText(text)'
        }, arguments);
        N.copyText(b.text);
    };

    facade.isPackageInstalled = function () {
        var b = pick('isPackageInstalled', {
            positional: ['package'],
            params: { package: { type: 'string', required: true } },
            sig: 'h5gg.isPackageInstalled(packageName)'
        }, arguments);
        if (!trim(b.package)) fail('isPackageInstalled', '"package" must not be empty');
        return N.isPackageInstalled(trim(b.package));
    };

    facade.processPause = function () { return N.processPause(); };
    facade.processResume = function () { return N.processResume(); };
    facade.processToggle = function () { return N.processToggle(); };
    facade.processKill = function () { return N.processKill(); };
    facade.isProcessPaused = function () { return N.isProcessPaused(); };

    facade.copyMemory = function () {
        var b = pick('copyMemory', {
            positional: ['from', 'to', 'bytes'],
            params: {
                from: { type: 'address', required: true },
                to: { type: 'address', required: true },
                bytes: { type: 'int', required: true, min: 1, max: 67108864 }
            },
            sig: 'h5gg.copyMemory(from, to, bytes)'
        }, arguments);
        return N.copyMemory(b.from, b.to, b.bytes);
    };

    facade.dumpMemory = function () {
        var b = pick('dumpMemory', {
            positional: ['from', 'to', 'dir'],
            params: {
                from: { type: 'address', required: true },
                to: { type: 'address', required: true },
                dir: { type: 'string', default: '' }
            },
            sig: 'h5gg.dumpMemory(from, to, dir)'
        }, arguments);
        var path = N.dumpMemory(b.from, b.to, b.dir);
        if (!path) runtimeError('dumpMemory', 'failed to read memory or write the dump file');
        return path;
    };

    facade.allocatePage = function () {
        var b = pick('allocatePage', {
            positional: ['mode', 'address'],
            params: {
                mode: { type: 'int', default: 5, min: 0, max: 7 },
                address: { type: 'optaddress', default: '' }
            },
            sig: 'h5gg.allocatePage([mode, address])'
        }, arguments);
        var addr = N.allocatePage(b.mode, b.address);
        if (!addr) runtimeError('allocatePage', 'vm_allocate failed');
        return addr;
    };

    // ------------------------------------------------------------------
    // 8b. Remaining original APIs: object form + validation
    // ------------------------------------------------------------------
    function simple(method, spec, fn) {
        facade[method] = function () {
            var b = pick(method, spec, arguments);
            return fn(b);
        };
    }

    simple('require', {
        positional: ['minver'],
        params: { minver: { type: 'number', default: 0, min: 0 } },
        sig: 'h5gg.require(minver)'
    }, function (b) { return N.require(b.minver); });

    simple('pickScriptFile', {
        positional: ['callback', 'types'],
        params: { callback: { type: 'func', required: true }, types: { type: 'any' } },
        sig: 'h5gg.pickScriptFile(callback[, types])'
    }, function (b) { return N.pickScriptFile(b.callback, b.types); });

    simple('loadPlugin', {
        positional: ['className', 'path'],
        params: {
            className: { type: 'string', required: true },
            path: { type: 'string', required: true }
        },
        sig: 'h5gg.loadPlugin(className, dylibPath)'
    }, function (b) { return N.loadPlugin(b.className, b.path); });

    simple('makeTweak', {
        aliases: { html: 'htmlPath', icon: 'iconPath' },
        positional: ['iconPath', 'htmlPath'],
        params: {
            iconPath: { type: 'string', required: true },
            htmlPath: { type: 'string', required: true }
        },
        sig: 'h5gg.makeTweak(iconPath, htmlPath)'
    }, function (b) { return N.makeTweak(b.iconPath, b.htmlPath); });

    simple('luaBridgeInit', {
        positional: ['profile'],
        params: { profile: { type: 'string', default: 'auto' } },
        sig: 'h5gg.luaBridgeInit(profile)'
    }, function (b) { return N.luaBridgeInit(b.profile); });

    simple('luaBridgeSetVersion', {
        positional: ['ver'],
        params: { ver: { type: 'string', required: true } },
        sig: 'h5gg.luaBridgeSetVersion("5.2")'
    }, function (b) { return N.luaBridgeSetVersion(b.ver); });

    simple('luaBridgeSetOffsets', {
        positional: ['offsets'],
        params: { offsets: { type: 'plain', required: true } },
        sig: 'h5gg.luaBridgeSetOffsets({...})'
    }, function (b) { return N.luaBridgeSetOffsets(b.offsets); });

    simple('luaBridgeScan', {
        positional: ['maxStates'],
        params: { maxStates: { type: 'int', default: 16, min: 1, max: 4096 } },
        sig: 'h5gg.luaBridgeScan(maxStates)'
    }, function (b) { return N.luaBridgeScan(b.maxStates); });

    simple('luaBridgeSetState', {
        positional: ['address'],
        params: { address: { type: 'address', required: true } },
        sig: 'h5gg.luaBridgeSetState(address)'
    }, function (b) { return N.luaBridgeSetState(b.address); });

    simple('luaBridgeExec', {
        positional: ['code'],
        params: { code: { type: 'string', required: true } },
        sig: 'h5gg.luaBridgeExec(code)'
    }, function (b) { return N.luaBridgeExec(b.code); });

    simple('luaBridgeExecAsync', {
        positional: ['code', 'callback'],
        params: {
            code: { type: 'string', required: true },
            callback: { type: 'func', required: true }
        },
        sig: 'h5gg.luaBridgeExecAsync(code, callback)'
    }, function (b) { return N.luaBridgeExecAsync(b.code, b.callback); });

    simple('luaBridgeCall', {
        positional: ['name', 'args'],
        params: {
            name: { type: 'string', required: true },
            args: { type: 'array' }
        },
        sig: 'h5gg.luaBridgeCall(name, [args])'
    }, function (b) { return N.luaBridgeCall(b.name, b.args || []); });

    simple('luaBridgeGetGlobal', {
        positional: ['name'],
        params: { name: { type: 'string', required: true } },
        sig: 'h5gg.luaBridgeGetGlobal(name)'
    }, function (b) { return N.luaBridgeGetGlobal(b.name); });

    simple('luaBridgeStartEvent', {
        positional: ['name'],
        params: { name: { type: 'string', required: true } },
        sig: 'h5gg.luaBridgeStartEvent(name)'
    }, function (b) { return N.luaBridgeStartEvent(b.name); });

    simple('openHTML', {
        positional: ['html', 'title'],
        params: {
            html: { type: 'string', required: true },
            title: { type: 'string', default: 'HTML' }
        },
        sig: 'h5gg.openHTML(html, title)'
    }, function (b) { return N.openHTML(b.html, b.title); });

    simple('openURL', {
        aliases: { url: 'url' },
        positional: ['url', 'title'],
        params: {
            url: { type: 'string', required: true },
            title: { type: 'string', default: '' }
        },
        sig: 'h5gg.openURL(url, title)'
    }, function (b) { return N.openURL(b.url, b.title); });

    simple('openJS', {
        positional: ['code', 'title'],
        params: {
            code: { type: 'string', required: true },
            title: { type: 'string', default: 'JS' }
        },
        sig: 'h5gg.openJS(code, title)'
    }, function (b) { return N.openJS(b.code, b.title); });

    simple('setWindowScale', {
        positional: ['percent'],
        params: { percent: { type: 'int', required: true, min: 0, max: 1000 } },
        sig: 'h5gg.setWindowScale(percent)'
    }, function (b) { return N.setWindowScale(b.percent); });

    simple('setWindowFullscreen', {
        positional: ['fullscreen'],
        params: { fullscreen: { type: 'bool', required: true } },
        sig: 'h5gg.setWindowFullscreen(fullscreen)'
    }, function (b) { return N.setWindowFullscreen(b.fullscreen); });

    simple('setWindowSize', {
        positional: ['width', 'height'],
        params: {
            width: { type: 'int', required: true, min: 1 },
            height: { type: 'int', required: true, min: 1 }
        },
        sig: 'h5gg.setWindowSize(width, height)'
    }, function (b) { return N.setWindowSize(b.width, b.height); });

    simple('luaConsoleExec', {
        positional: ['code'],
        params: { code: { type: 'string', required: true } },
        sig: 'h5gg.luaConsoleExec(code)'
    }, function (b) { return N.luaConsoleExec(b.code); });

    simple('nativeAlert', {
        positional: ['message'],
        params: { message: { type: 'string', required: true } },
        sig: 'h5gg.nativeAlert(message)'
    }, function (b) { return N.nativeAlert(b.message); });

    simple('nativeConfirm', {
        positional: ['message'],
        params: { message: { type: 'string', required: true } },
        sig: 'h5gg.nativeConfirm(message)'
    }, function (b) { return N.nativeConfirm(b.message); });

    simple('nativePrompt', {
        positional: ['message', 'def'],
        params: {
            message: { type: 'string', required: true },
            def: { type: 'string', default: '' }
        },
        sig: 'h5gg.nativePrompt(message[, defaultText])'
    }, function (b) { return N.nativePrompt(b.message, b.def); });

    simple('promptAsync', {
        positional: ['message', 'def', 'callback'],
        params: {
            message: { type: 'string', required: true },
            def: { type: 'string', default: '' },
            callback: { type: 'func', required: true }
        },
        sig: 'h5gg.promptAsync(message, defaultText, callback)'
    }, function (b) { return N.promptAsync(b.message, b.def, b.callback); });

    simple('readTextFile', {
        positional: ['path'],
        params: { path: { type: 'string', required: true } },
        sig: 'h5gg.readTextFile(path)'
    }, function (b) { return N.readTextFile(b.path); });

    simple('writeTextFile', {
        aliases: { text: 'content' },
        positional: ['path', 'content'],
        params: {
            path: { type: 'string', required: true },
            content: { type: 'string', required: true }
        },
        sig: 'h5gg.writeTextFile(path, text)'
    }, function (b) { return N.writeTextFile(b.path, b.content); });

    // ------------------------------------------------------------------
    // 9. Saved list + real freeze
    // ------------------------------------------------------------------
    var savedList = [];
    var LOAD_APPEND = 1, LOAD_VALUES = 2, LOAD_VALUES_FREEZE = 4;
    var FREEZE_NORMAL = 0;

    function normListItem(method, it, forWrite) {
        if (!isPlain(it)) fail(method, 'each list item must be an object, got ' + vtype(it));
        if (it.address === undefined) fail(method, 'list item address is required');
        var addr = normAddress(method, 'item.address', it.address);
        var tp = it.type !== undefined ? it.type : it.flags;
        if (tp === undefined) fail(method, 'list item type (or flags) is required');
        var type = normType(method, 'item.type', tp, false);
        var value = it.value !== undefined ? normValueString(method, 'item.value', it.value) : undefined;
        var freeze = it.freeze === undefined ? false : normBool(method, 'item.freeze', it.freeze);
        if (it.freezeType !== undefined) {
            var ft = normInt(method, 'item.freezeType', it.freezeType, 0, 3);
            if (ft !== FREEZE_NORMAL) unsupported(method, 'freezeType ' + ft, 'only FREEZE_NORMAL is implemented');
        }
        if (it.name !== undefined && typeof it.name !== 'string') fail(method, 'item.name expected a string');
        return { address: addr, type: type, value: value, freeze: freeze, name: it.name || '' };
    }

    function syncFreeze() {
        var frozen = [];
        for (var i = 0; i < savedList.length; i++) {
            var it = savedList[i];
            if (!it.freeze) continue;
            if (it.value === undefined || it.value === '') continue;
            frozen.push({ address: it.address, type: it.type, value: it.value });
        }
        if (N.freezeSetItems) N.freezeSetItems(frozen);
    }

    function ensureListValue(it) {
        if (it.value !== undefined && it.value !== '') return;
        var v = N.getValue(it.address, it.type);
        if (typeof v === 'string' && v !== '') it.value = v;
        else if (it.freeze) runtimeError('addListItems', 'cannot read initial value at ' + it.address + ' for a frozen item');
    }

    facade.addListItems = function () {
        var b = pick('addListItems', {
            positional: ['items'],
            params: { items: { type: 'array', required: true } },
            sig: 'h5gg.addListItems([{address, type, value, freeze}, ...])'
        }, arguments);
        var items = [];
        for (var i = 0; i < b.items.length; i++) items.push(normListItem('addListItems', b.items[i]));
        var changed = 0;
        for (var k = 0; k < items.length; k++) {
            var it = items[k];
            ensureListValue(it);
            var found = -1;
            for (var j = 0; j < savedList.length; j++) {
                if (savedList[j].address === it.address && savedList[j].type === it.type) { found = j; break; }
            }
            if (found >= 0) {
                if (it.value !== undefined) savedList[found].value = it.value;
                savedList[found].freeze = it.freeze;
                savedList[found].name = it.name;
            } else {
                savedList.push(it);
            }
            changed++;
        }
        syncFreeze();
        return changed;
    };

    facade.getListItems = function () {
        if (!savedList.length) return [];
        var readItems = [];
        for (var i = 0; i < savedList.length; i++) readItems.push({ address: savedList[i].address, type: savedList[i].type });
        var vals = [];
        try { vals = N.getValues(readItems) || []; } catch (e) { vals = []; }
        var out = [];
        for (var j = 0; j < savedList.length; j++) {
            var it = savedList[j];
            var v = (vals[j] && vals[j].value !== undefined) ? vals[j].value : it.value;
            out.push({
                address: it.address, type: it.type, value: v === undefined ? '' : v,
                freeze: !!it.freeze, name: it.name || ''
            });
        }
        return out;
    };

    facade.removeListItems = function () {
        var b = pick('removeListItems', {
            aliases: { items: 'items' },
            positional: ['items'],
            params: { items: { type: 'array', required: true } },
            sig: 'h5gg.removeListItems([address|index|{address,type}, ...])'
        }, arguments);
        var targets = normalizeResultItems('removeListItems', b.items);
        var removed = 0;
        for (var t = 0; t < targets.length; t++) {
            var tg = targets[t];
            for (var i = savedList.length - 1; i >= 0; i--) {
                var hit = false;
                if (typeof tg === 'number') hit = (tg === i);
                else if (typeof tg === 'string') hit = (savedList[i].address === tg);
                else if (tg && tg.address) hit = (savedList[i].address === tg.address);
                if (hit) { savedList.splice(i, 1); removed++; }
            }
        }
        syncFreeze();
        return removed;
    };

    facade.clearList = function () {
        var n = savedList.length;
        savedList = [];
        syncFreeze();
        return n;
    };

    facade.getListCount = function () { return savedList.length; };

    facade.saveList = function () {
        var b = pick('saveList', {
            positional: ['file', 'flags'],
            params: {
                file: { type: 'string', required: true },
                flags: { type: 'int', default: 0, min: 0, max: 7 }
            },
            sig: 'h5gg.saveList(file[, flags])'
        }, arguments);
        var lines = [];
        for (var i = 0; i < savedList.length; i++) {
            var it = savedList[i];
            var name = String(it.name || '').replace(/[\t\r\n]/g, ' ');
            lines.push([it.address, it.type, it.value === undefined ? '' : it.value, it.freeze ? '1' : '0', name].join('\t'));
        }
        var ok = N.writeTextFile(b.file, lines.join('\n') + (lines.length ? '\n' : ''));
        if (!ok) runtimeError('saveList', 'failed to write "' + b.file + '"');
        return lines.length;
    };

    facade.loadList = function () {
        var b = pick('loadList', {
            positional: ['file', 'flags'],
            params: {
                file: { type: 'string', required: true },
                flags: { type: 'int', default: 0, min: 0, max: 7 }
            },
            sig: 'h5gg.loadList(file[, flags])'
        }, arguments);
        var text = N.readTextFile(b.file);
        if (!text) runtimeError('loadList', 'file not found or empty: "' + b.file + '"');
        var append = (b.flags & LOAD_APPEND) !== 0;
        var freezeAll = (b.flags & LOAD_VALUES_FREEZE) !== 0;
        if (!append) savedList = [];
        var lines = text.split(/\r?\n/);
        var loaded = 0;
        for (var i = 0; i < lines.length; i++) {
            var line = trim(lines[i]);
            if (!line || line.charAt(0) === '#') continue;
            var f = line.split('\t');
            if (f.length < 2) continue;
            var it;
            try {
                it = normListItem('loadList', {
                    address: f[0], type: f[1], value: f[2] !== undefined ? f[2] : '',
                    freeze: freezeAll || ((f[3] || '0') === '1'), name: f[4] || ''
                });
            } catch (e) { continue; }
            var found = -1;
            for (var j = 0; j < savedList.length; j++) {
                if (savedList[j].address === it.address && savedList[j].type === it.type) { found = j; break; }
            }
            if (found >= 0) savedList[found] = it; else savedList.push(it);
            loaded++;
        }
        if (b.flags & LOAD_VALUES) {
            refreshListValues();
        }
        syncFreeze();
        return loaded;
    };

    function refreshListValues() {
        if (!savedList.length) return;
        var items = [];
        for (var i = 0; i < savedList.length; i++) items.push({ address: savedList[i].address, type: savedList[i].type });
        var vals = [];
        try { vals = N.getValues(items) || []; } catch (e) { vals = []; }
        for (var j = 0; j < savedList.length; j++) {
            if (vals[j] && vals[j].value !== undefined) savedList[j].value = vals[j].value;
        }
    }

    // ------------------------------------------------------------------
    // 10. Utilities (pure JS + file options)
    // ------------------------------------------------------------------
    facade.bytes = function () {
        var args = slice.call(arguments);
        var text, encoding;
        if (args.length === 1 && isPlain(args[0])) {
            text = args[0].text;
            encoding = args[0].encoding;
        } else {
            text = args[0];
            encoding = args[1];
        }
        if (typeof text !== 'string') fail('bytes', '"text" expected a string');
        var enc = String(encoding === undefined ? 'UTF-8' : encoding).toUpperCase().replace(/_/g, '-');
        var out = [];
        if (enc === 'UTF-8' || enc === 'UTF8') {
            var s;
            try { s = unescape(encodeURIComponent(text)); } catch (e) { fail('bytes', 'text contains an invalid surrogate pair'); }
            for (var i = 0; i < s.length; i++) out.push(s.charCodeAt(i));
        } else if (enc === 'UTF-16' || enc === 'UTF-16LE' || enc === 'UTF16LE' || enc === 'UTF16') {
            for (var j = 0; j < text.length; j++) {
                var c = text.charCodeAt(j);
                out.push(c & 0xff, (c >> 8) & 0xff);
            }
        } else if (enc === 'UTF-16BE' || enc === 'UTF16BE') {
            for (var k = 0; k < text.length; k++) {
                var c2 = text.charCodeAt(k);
                out.push((c2 >> 8) & 0xff, c2 & 0xff);
            }
        } else if (enc === 'ASCII') {
            for (var m = 0; m < text.length; m++) out.push(text.charCodeAt(m) & 0x7f);
        } else {
            fail('bytes', '"encoding" must be UTF-8, UTF-16LE, UTF-16BE or ASCII, got "' + encoding + '"');
        }
        return out;
    };

    facade.saveVariable = function () {
        var args = slice.call(arguments);
        var value, filename;
        if (args.length === 1 && isPlain(args[0]) && (args[0].name !== undefined || args[0].filename !== undefined)) {
            value = args[0].value;
            filename = args[0].filename !== undefined ? args[0].filename : args[0].name;
        } else {
            value = args[0];
            filename = args[1];
        }
        if (typeof filename !== 'string' || !trim(filename)) fail('saveVariable', '"filename" expected a non-empty string');
        var json;
        try { json = JSON.stringify(value); } catch (e) { fail('saveVariable', 'value is not JSON-serializable: ' + e.message); }
        if (json === undefined) fail('saveVariable', 'value is not JSON-serializable');
        var ok = N.writeTextFile(filename, json);
        if (!ok) runtimeError('saveVariable', 'failed to write "' + filename + '"');
        return true;
    };

    facade.loadVariable = function () {
        var args = slice.call(arguments);
        var filename = (args.length === 1 && isPlain(args[0])) ? (args[0].filename !== undefined ? args[0].filename : args[0].name) : args[0];
        if (typeof filename !== 'string' || !trim(filename)) fail('loadVariable', '"filename" expected a non-empty string');
        var text = N.readTextFile(filename);
        if (!text) runtimeError('loadVariable', 'file not found or empty: "' + filename + '"');
        try { return JSON.parse(text); } catch (e) { throw makeError('H5GGError', 'ERR_H5GG_JSON', '[h5gg.loadVariable] invalid JSON in "' + filename + '": ' + e.message); }
    };

    facade.makeRequest = function () {
        var args = slice.call(arguments);
        var url, headers, data, method;
        if (args.length === 1 && isPlain(args[0])) {
            url = args[0].url;
            headers = args[0].headers;
            data = args[0].data;
            method = args[0].method;
        } else {
            url = args[0];
            headers = args[1];
            data = args[2];
        }
        if (typeof url !== 'string' || !trim(url)) fail('makeRequest', '"url" expected a non-empty string');
        method = (method || (data !== undefined && data !== null ? 'POST' : 'GET')).toUpperCase();
        if (headers !== undefined && headers !== null && !isPlain(headers)) fail('makeRequest', '"headers" expected an object');
        if (data !== undefined && data !== null && typeof data === 'object') {
            try { data = JSON.stringify(data); } catch (e) { fail('makeRequest', 'data is not JSON-serializable'); }
        }
        return new Promise(function (resolve, reject) {
            if (typeof global.XMLHttpRequest !== 'function') {
                reject(makeError('H5GGError', 'ERR_H5GG_RUNTIME', '[h5gg.makeRequest] XMLHttpRequest is unavailable'));
                return;
            }
            var xhr = new global.XMLHttpRequest();
            xhr.open(method, url, true);
            if (headers) {
                for (var k in headers) if (hasOwn.call(headers, k)) {
                    try { xhr.setRequestHeader(k, String(headers[k])); } catch (e) {}
                }
            }
            xhr.onload = function () {
                resolve({ status: xhr.status, content: xhr.responseText || '' });
            };
            xhr.onerror = function () {
                reject(makeError('H5GGError', 'ERR_H5GG_NETWORK', '[h5gg.makeRequest] network error'));
            };
            xhr.ontimeout = function () {
                reject(makeError('H5GGError', 'ERR_H5GG_NETWORK', '[h5gg.makeRequest] request timed out'));
            };
            try { xhr.send(data === undefined || data === null ? null : String(data)); }
            catch (e) { reject(makeError('H5GGError', 'ERR_H5GG_NETWORK', '[h5gg.makeRequest] ' + e.message)); }
        });
    };

    // ------------------------------------------------------------------
    // 11. UI helpers (Promise-based DOM dialogs)
    // ------------------------------------------------------------------
    var UI_CSS = '' +
        '.h5gg-ui-mask{position:fixed;left:0;top:0;right:0;bottom:0;z-index:2147483646;' +
        'background:rgba(0,0,0,.45);display:flex;align-items:center;justify-content:center;' +
        'font:14px -apple-system,BlinkMacSystemFont,"Helvetica Neue",sans-serif;}' +
        '.h5gg-ui-card{width:min(86vw,360px);max-height:76vh;overflow:auto;background:#fff;color:#111;' +
        'border-radius:14px;box-shadow:0 12px 40px rgba(0,0,0,.35);padding:16px;box-sizing:border-box;}' +
        '.h5gg-ui-title{font-weight:600;font-size:15px;margin:0 0 10px;}' +
        '.h5gg-ui-msg{white-space:pre-wrap;line-height:1.5;margin:0 0 12px;}' +
        '.h5gg-ui-list{display:flex;flex-direction:column;gap:8px;margin:0 0 12px;}' +
        '.h5gg-ui-btn{display:block;width:100%;box-sizing:border-box;padding:10px 12px;border-radius:10px;' +
        'border:1px solid #d0d5dd;background:#f8fafc;color:#111;font-size:14px;text-align:left;}' +
        '.h5gg-ui-btn.primary{background:#1a8cff;border-color:#1a8cff;color:#fff;text-align:center;}' +
        '.h5gg-ui-btn.danger{color:#d92d20;}' +
        '.h5gg-ui-row{display:flex;gap:8px;margin-top:10px;}' +
        '.h5gg-ui-row .h5gg-ui-btn{text-align:center;}' +
        '.h5gg-ui-input{width:100%;box-sizing:border-box;padding:9px 10px;border-radius:9px;' +
        'border:1px solid #d0d5dd;font-size:14px;margin:4px 0 10px;}' +
        '.h5gg-ui-check{display:flex;align-items:center;gap:8px;padding:7px 2px;}' +
        '.h5gg-ui-toast{position:fixed;left:50%;bottom:12%;transform:translateX(-50%);z-index:2147483647;' +
        'background:rgba(17,24,39,.92);color:#fff;padding:9px 16px;border-radius:18px;font-size:13px;' +
        'max-width:80vw;text-align:center;pointer-events:none;}';

    var uiStyleDone = false;
    function uiDom() {
        return (typeof global.document !== 'undefined') ? global.document : null;
    }
    function uiEnsureStyle() {
        var d = uiDom();
        if (!d || uiStyleDone) return;
        var host = d.head || d.documentElement;
        if (!host) return;
        if (d.getElementById && d.getElementById('h5gg-api-style')) { uiStyleDone = true; return; }
        var st = d.createElement('style');
        st.id = 'h5gg-api-style';
        st.textContent = UI_CSS;
        host.appendChild(st);
        uiStyleDone = true;
    }
    function uiBody() {
        var d = uiDom();
        if (!d) return null;
        if (d.body) return d.body;
        if (d.documentElement) return d.documentElement;
        return null;
    }
    function uiShow(opts) {
        // opts: {title, message, items:[{label,value,primary,danger}], inputs:[...], promise}
        return new Promise(function (resolve) {
            var append = function () {
                var body = uiBody();
                if (!body) { setTimeout(append, 50); return; }
                uiEnsureStyle();
                var d = uiDom();
                var mask = d.createElement('div');
                mask.className = 'h5gg-ui-mask';
                var card = d.createElement('div');
                card.className = 'h5gg-ui-card';
                if (opts.title) {
                    var ti = d.createElement('div'); ti.className = 'h5gg-ui-title'; ti.textContent = opts.title;
                    card.appendChild(ti);
                }
                if (opts.message) {
                    var msg = d.createElement('div'); msg.className = 'h5gg-ui-msg'; msg.textContent = opts.message;
                    card.appendChild(msg);
                }
                var finish = function (v) {
                    try { if (mask.parentNode) mask.parentNode.removeChild(mask); } catch (e) {}
                    resolve(v);
                };
                if (opts.inputs) {
                    var vals = [];
                    for (var i = 0; i < opts.inputs.length; i++) {
                        var def = opts.inputs[i];
                        var row = d.createElement('div');
                        var lb = d.createElement('div'); lb.textContent = def.label; row.appendChild(lb);
                        if (def.type === 'checkbox') {
                            var cw = d.createElement('label'); cw.className = 'h5gg-ui-check';
                            var cb = d.createElement('input'); cb.type = 'checkbox'; cb.checked = !!def.value;
                            cw.appendChild(cb); cw.appendChild(d.createTextNode(def.label));
                            row.innerHTML = ''; row.appendChild(cw);
                            vals.push({ def: def, el: cb, checkbox: true });
                        } else {
                            var inp = d.createElement('input'); inp.className = 'h5gg-ui-input';
                            inp.type = 'text'; inp.value = def.value === undefined ? '' : String(def.value);
                            row.appendChild(inp);
                            vals.push({ def: def, el: inp, checkbox: false });
                        }
                        card.appendChild(row);
                    }
                    var row2 = d.createElement('div'); row2.className = 'h5gg-ui-row';
                    var cancel0 = d.createElement('button'); cancel0.className = 'h5gg-ui-btn'; cancel0.textContent = '取消';
                    cancel0.onclick = function () { finish(null); };
                    var ok0 = d.createElement('button'); ok0.className = 'h5gg-ui-btn primary'; ok0.textContent = '确定';
                    ok0.onclick = function () {
                        var result = {};
                        for (var k = 0; k < vals.length; k++) {
                            var it = vals[k];
                            result[it.def.key] = it.checkbox ? !!it.el.checked : it.el.value;
                        }
                        finish(result);
                    };
                    row2.appendChild(cancel0); row2.appendChild(ok0); card.appendChild(row2);
                } else if (opts.items) {
                    var listBox = d.createElement('div'); listBox.className = 'h5gg-ui-list';
                    for (var j = 0; j < opts.items.length; j++) {
                        (function (item, idx) {
                            var btn = d.createElement('button');
                            btn.className = 'h5gg-ui-btn' + (item.primary ? ' primary' : '') + (item.danger ? ' danger' : '');
                            btn.textContent = item.label;
                            btn.onclick = function () { finish(item.value !== undefined ? item.value : idx); };
                            listBox.appendChild(btn);
                        })(opts.items[j], j);
                    }
                    card.appendChild(listBox);
                    if (!opts.noCancel) {
                        var row3 = d.createElement('div'); row3.className = 'h5gg-ui-row';
                        var cancel1 = d.createElement('button'); cancel1.className = 'h5gg-ui-btn'; cancel1.textContent = '取消';
                        cancel1.onclick = function () { finish(null); };
                        row3.appendChild(cancel1); card.appendChild(row3);
                    }
                }
                mask.appendChild(card);
                mask.onclick = function (ev) { if (ev.target === mask && !opts.noCancel) finish(null); };
                body.appendChild(mask);
            };
            append();
        });
    }

    facade.toast = function () {
        var args = slice.call(arguments);
        var text = args[0];
        if (isPlain(text)) text = text.text;
        if (text === undefined || text === null) fail('toast', '"text" is required');
        var append = function () {
            var body = uiBody();
            if (!body) { setTimeout(append, 50); return; }
            uiEnsureStyle();
            var d = uiDom();
            var el = d.createElement('div');
            el.className = 'h5gg-ui-toast';
            el.textContent = String(text);
            body.appendChild(el);
            setTimeout(function () { try { if (el.parentNode) el.parentNode.removeChild(el); } catch (e) {} }, 1800);
        };
        append();
    };

    facade.alert = function () {
        var args = slice.call(arguments);
        var message, positive, negative, neutral;
        if (args.length === 1 && isPlain(args[0])) {
            message = args[0].message !== undefined ? args[0].message : args[0].text;
            positive = args[0].positive;
            negative = args[0].negative;
            neutral = args[0].neutral;
        } else {
            message = args[0]; positive = args[1]; negative = args[2]; neutral = args[3];
        }
        if (message === undefined) fail('alert', '"message" is required');
        var items = [];
        items.push({ label: String(positive === undefined ? 'OK' : positive), value: 0, primary: true });
        if (negative !== undefined) items.push({ label: String(negative), value: 1 });
        if (neutral !== undefined) items.push({ label: String(neutral), value: 2 });
        return uiShow({ title: 'H5GG', message: String(message), items: items, noCancel: true });
    };

    facade.choice = function () {
        var args = slice.call(arguments);
        var list, selected, message;
        if (args.length === 1 && isPlain(args[0]) && Array.isArray(args[0].items)) {
            list = args[0].items; selected = args[0].selected; message = args[0].message;
        } else {
            list = args[0]; selected = args[1]; message = args[2];
        }
        if (!Array.isArray(list) || !list.length) fail('choice', '"items" expected a non-empty array of strings');
        var items = [];
        var selIdx = (typeof selected === 'number') ? selected : -1;
        for (var i = 0; i < list.length; i++) {
            items.push({ label: String(list[i]), value: i, primary: i === selIdx });
        }
        return uiShow({ title: message === undefined ? '请选择' : String(message), items: items });
    };

    facade.multiChoice = function () {
        var args = slice.call(arguments);
        var list, selection, message;
        if (args.length === 1 && isPlain(args[0]) && Array.isArray(args[0].items)) {
            list = args[0].items; selection = args[0].selection; message = args[0].message;
        } else {
            list = args[0]; selection = args[1]; message = args[2];
        }
        if (!Array.isArray(list) || !list.length) fail('multiChoice', '"items" expected a non-empty array of strings');
        var sel = Array.isArray(selection) ? selection : [];
        var inputs = [];
        for (var i = 0; i < list.length; i++) {
            inputs.push({ key: String(i), label: String(list[i]), type: 'checkbox', value: sel.indexOf(i) >= 0 });
        }
        return new Promise(function (resolve) {
            uiShow({ title: message === undefined ? '请选择' : String(message), inputs: inputs }).then(function (res) {
                if (res === null) { resolve(null); return; }
                var out = [];
                for (var k = 0; k < list.length; k++) if (res[String(k)]) out.push(k);
                resolve(out);
            });
        });
    };

    facade.prompt = function () {
        var args = slice.call(arguments);
        var prompts, defaults, types;
        if (args.length === 1 && isPlain(args[0]) && (args[0].prompts !== undefined || args[0].fields !== undefined)) {
            prompts = args[0].prompts !== undefined ? args[0].prompts : args[0].fields;
            defaults = args[0].defaults;
            types = args[0].types;
        } else {
            prompts = args[0]; defaults = args[1]; types = args[2];
        }
        var inputs = [];
        var keys = [];
        if (Array.isArray(prompts)) {
            for (var i = 0; i < prompts.length; i++) {
                var label = String(prompts[i]);
                keys.push(label);
                inputs.push({
                    key: label, label: label,
                    type: (types && types[i] === 'checkbox') ? 'checkbox' : 'text',
                    value: Array.isArray(defaults) ? defaults[i] : (defaults ? defaults[label] : '')
                });
            }
        } else if (isPlain(prompts)) {
            for (var k in prompts) if (hasOwn.call(prompts, k)) {
                var spec = prompts[k];
                if (isPlain(spec)) {
                    keys.push(k);
                    inputs.push({
                        key: k, label: spec.label !== undefined ? String(spec.label) : k,
                        type: spec.type === 'checkbox' ? 'checkbox' : 'text',
                        value: spec.value !== undefined ? spec.value : (defaults ? defaults[k] : '')
                    });
                } else {
                    keys.push(k);
                    inputs.push({ key: k, label: String(spec), type: 'text', value: defaults ? defaults[k] : '' });
                }
            }
        } else {
            fail('prompt', '"prompts" expected an array of labels or an object');
        }
        return uiShow({ title: '输入', inputs: inputs });
    };

    // ------------------------------------------------------------------
    // 12. Explicitly unsupported GG-only capabilities
    // ------------------------------------------------------------------
    function unsupportedStub(method, feature) {
        facade[method] = function () { unsupported(method, feature, 'not available in the iOS engine'); };
    }
    unsupportedStub('getSpeed', 'speedhack');
    unsupportedStub('setSpeed', 'speedhack');
    unsupportedStub('timeJump', 'time jump');
    unsupportedStub('disasm', 'disassembler');
    unsupportedStub('unrandomizer', 'unrandomizer');
    unsupportedStub('getSelectedResults', 'result selection state');
    unsupportedStub('getSelectedListItems', 'saved-list selection state');
    unsupportedStub('getSelectedElements', 'memory-editor selection state');
    unsupportedStub('getActiveTab', 'UI tab query');
    unsupportedStub('getFile', 'script path introspection');
    unsupportedStub('getLine', 'script line introspection');
    unsupportedStub('showUiButton', 'GameGuardian floating icon');
    unsupportedStub('hideUiButton', 'GameGuardian floating icon');
    unsupportedStub('isClickedUiButton', 'GameGuardian floating icon');
    facade.skipRestoreState = function () { /* H5GG ranges are not auto-restored */ };

    // ------------------------------------------------------------------
    // 13. Constants (attached to h5gg)
    // ------------------------------------------------------------------
    facade.VERSION = '0.0.1';
    facade.TYPE_I8 = 'I8'; facade.TYPE_U8 = 'U8';
    facade.TYPE_I16 = 'I16'; facade.TYPE_U16 = 'U16';
    facade.TYPE_I32 = 'I32'; facade.TYPE_U32 = 'U32';
    facade.TYPE_I64 = 'I64'; facade.TYPE_U64 = 'U64';
    facade.TYPE_F32 = 'F32'; facade.TYPE_F64 = 'F64';
    facade.TYPE_STR = 'STR';
    // GG-compatible aliases (strings, not numeric GG flags)
    facade.TYPE_BYTE = 'I8';
    facade.TYPE_WORD = 'I16';
    facade.TYPE_DWORD = 'I32';
    facade.TYPE_QWORD = 'I64';
    facade.TYPE_FLOAT = 'F32';
    facade.TYPE_DOUBLE = 'F64';

    facade.SIGN_EQUAL = 536870912;
    facade.SIGN_NOT_EQUAL = 268435456;
    facade.SIGN_LESS_OR_EQUAL = 134217728;
    facade.SIGN_GREATER_OR_EQUAL = 67108864;
    facade.SIGN_FUZZY_EQUAL = 536870912;
    facade.SIGN_FUZZY_NOT_EQUAL = 268435456;
    facade.SIGN_FUZZY_LESS = 134217728;
    facade.SIGN_FUZZY_GREATER = 67108864;

    facade.FREEZE_NORMAL = 0;
    facade.LOAD_APPEND = LOAD_APPEND;
    facade.LOAD_VALUES = LOAD_VALUES;
    facade.LOAD_VALUES_FREEZE = LOAD_VALUES_FREEZE;
    facade.SAVE_AS_TEXT = 1;

    facade.PROT_NONE = 0;
    facade.PROT_READ = 1;
    facade.PROT_WRITE = 2;
    facade.PROT_EXEC = 4;

    // ------------------------------------------------------------------
    // 14. Install facade as the global h5gg object
    // ------------------------------------------------------------------
    try { Object.defineProperty(facade, '__h5gg_api__', { value: true, enumerable: false }); }
    catch (e) { facade.__h5gg_api__ = true; }

    try { global.h5gg = facade; }
    catch (e) {
        try { Object.defineProperty(global, 'h5gg', { value: facade, writable: true, configurable: true }); } catch (e2) {}
    }
    try { if (global.window && global.window !== global) global.window.h5gg = facade; } catch (e) {}

})(typeof window !== 'undefined' ? window : this);
