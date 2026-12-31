***************** H5GG JavaScript API Documentation *****************
Version: H5GG v0.0.1 (version number is fixed)
Sources: h5ggJSExport protocol in src/core/h5gg.h + JS injections in
         src/Tweak.mm / src/ui/FloatMenu.h / src/ui/H5GGRunner.h
Verified: 2026-12-31

【0. Overview and framework conventions】

This build adds a JS API framework (web/h5gg-api.js) on top of the native h5gg object:
- All original H5GG positional calls are preserved (e.g. h5gg.getValue(addr, 'I32')).
- Every API that takes arguments also accepts a named-options object:
  h5gg.getValue({ address: addr, type: 'I32' }). Parameter names shown in sections 2-8
  are the option keys (positional form keeps the original H5GG order).
- Arguments are validated in JS: missing/wrong types throw TypeError, out-of-range
  values throw RangeError, iOS-unsupported features throw H5GGUnsupportedError.
  All are catchable with try/catch.
- GameGuardian-equivalent capabilities are attached to the h5gg object (refineNumber,
  searchAddress, startFuzzy, searchFuzzy, searchPointer, loadResults, removeResults,
  getListItems, ...). There is no gg.* global object and gg.xxx cannot be executed.
- Constants: h5gg.TYPE_* (strings 'I8'..'F64'; TYPE_DWORD etc. are aliases),
  h5gg.SIGN_*, h5gg.PROT_*, h5gg.LOAD_* / SAVE_AS_TEXT, h5gg.FREEZE_NORMAL.
- JS array indices, choice/multiChoice results and alert button indices are 0-based.

Conventions:
- API names are case-sensitive; h5gg must exist (injected into H5GG pages/runner).
- address: string, decimal or 0x-prefixed hexadecimal; numbers are treated as addresses.
- Search range from/to: strings parsed as hexadecimal (0x optional; '1000' = 0x1000);
  numbers are converted to 0x hex; empty/omitted uses the global range
  (default '0x0' ~ '0x200000000').
- type: 'I8' 'U8' 'I16' 'U16' 'I32' 'U32' 'I64' 'U64' 'F32' 'F64'; string
  search/read also accepts 'STR'.
- Search result fields address/value/type are strings; convert with Number(...).
- Legacy searchNumber/searchString/searchGroup/searchNearby/editAll still return
  undefined; extended searchNumber (with sign/limit) and refineNumber return the count.
- More details (object options, filters, GG capabilities) are in section 8.

【1. Basic flow examples (legacy / object syntax / error handling)】

// Legacy positional calls (still supported)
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

// Object form + extended search + catchable errors (recommended)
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

【2. Search and results (legacy APIs; extended features in section 8)】

All APIs below accept legacy positional arguments; most also accept a named object
(e.g. h5gg.getResults({ maxCount: 50, skip: 0 })). Bad arguments throw TypeError / RangeError.

h5gg.require(minver)
    Compatibility only; always returns true (version is fixed at 0.0.1).

h5gg.setFloatTolerance(value)
    F32/F64 search tolerance; number or numeric string, >= 0 (clamped to 100000).
    Invalid input throws TypeError / RangeError.

h5gg.searchNumber(value, type, from, to)
    Legacy form: value is a number or range "min~max" (~ or ～); type is a numeric
    type string; from/to are optional hex ranges (empty = global range).
    Refines when results exist; alerts and returns when the result set is empty.
    Returns undefined.

h5gg.searchNumber(value, type, encrypted, sign, from, to, limit)
h5gg.searchNumber({ value, type, from, to, sign, limit, encrypted })
    Extended form (GG-style): returns the result count.
    sign: '=', '!=', '<', '<=', '>', '>=' or h5gg.SIGN_* constants;
    limit: keep only the first N results when > 0;
    encrypted=true throws H5GGUnsupportedError (no GG XOR key table on iOS).
    Value/type mismatch throws TypeError.

h5gg.searchString(text, encoding, caseSensitive, from, to)
h5gg.searchString({ text, encoding, caseSensitive, from, to })
    String search; encoding 'UTF8' (default) or 'UTF16'; caseSensitive default false;
    from/to optional. Returns undefined.

h5gg.searchGroup(values, type, from, to)
h5gg.searchGroup({ values, type, from, to })
    Group search; values is '100;200;300' or an array of strings (1..32 values);
    type is a numeric type. Always starts a new search. Returns undefined.

h5gg.searchNearby(value, type, range)
h5gg.searchNearby({ value, type, range })
    Nearby search (scan/merge algorithm aligned line-by-line with upstream
    H5GG/H5GG MemScan.h::JJNearBySearch):
    - For every old address s it scans [s - win, s + win); win = range rounded up to
      the type width, then +len (e.g. range='0x100', I32 -> win=0x104); windows of
      neighboring old addresses are merged so overlaps are scanned once.
    - Each window records the first hit foundfirst and the last hit foundlast; old
      results from the last position are checked: those inside
      (foundfirst - win, foundfirst + win) or (foundlast - win, foundlast + win) are
      merged back with their OWN type (fallback: last search type when the initial
      scan did not record types), so cross-type display stays correct.
    - Hit addresses use the new type; range must be 0x-prefixed hex in 2..4096;
      requires an existing result set; returns undefined.
    - Deliberate difference from upstream: 0 hits keeps the old results and alerts
      (upstream silently empties the list). The alert means the value is really
      outside every window: change the type or increase range and retry.

h5gg.getResults(maxCount, skipCount)
h5gg.getResults(maxCount, skip, addressMin, addressMax, valueMin, valueMax, type, fractional, pointer)
h5gg.getResults({ maxCount, skip, addressMin, addressMax, valueMin, valueMax, type, fractional })
    Returns [{ address, value, type }] (all strings); string results have type 'STR'
    and value is up to 64 bytes of text.
    Legacy 1-2 args: maxCount and skipCount (default 0).
    Object/GG 9-arg form supports address/value/type/fractional filters; maxCount
    defaults to 100 in object mode.
    pointer (GG arg 9) is not implemented: a non-zero value throws
    H5GGUnsupportedError; addressMin/valueMin 0 or empty means "no filter" (GG style).
    Fetch large result sets in chunks.

h5gg.getResultsCount()
    Total number of current results (number).

h5gg.getResultCount()
    Alias of getResultsCount.

h5gg.editAll(value, type)
h5gg.editAll({ value, type })
    Write the same value to all current results; returns the number of writes.

h5gg.clearResults()
    Clear the result set. Returns undefined.

h5gg.getValue(address, type)
h5gg.getValue({ address, type })
    Read one address; returns a string ('' on read failure). Invalid arguments throw.

h5gg.setValue(address, value, type)
h5gg.setValue({ address, value, type })
    Write one address; returns true / false.

h5gg.getValues(items)
h5gg.getValues({ items: [...] })
    Batch read; each item { address, type, flags? }; type may be omitted (last search
    type). Returns a new array (original object + value string); failed items are {}.
    flags is a GG-compatible alias of type (both accept H5GG type strings).

h5gg.setValues(items)
h5gg.setValues({ items: [...] })
    Batch write; each item { address, type|flags?, value }. Returns success count.
    Missing address or value throws TypeError.

h5gg.getValuesRange(items)
    Reads items and returns { min, max } (numbers; both null if no valid value).

h5gg.setRanges(mask) / h5gg.getRanges()
    Compatibility: store/return a 32-bit mask. The scan range still comes from
    from/to or setSearchRangeFrom; no REGION_* constants are provided.

h5gg.setSearchRangeFrom(from, to)
h5gg.setSearchRangeFrom({ from, to })
    Sets and persists the global search range (hex, to > from). Returns undefined.

h5gg.getSearchRange()
    Returns { from: '0x...', to: '0x...' }.

h5gg.getSearchConfig()
    Returns { from, to, floatTolerance, types }.

【3. Memory view / modules / ranges】

h5gg.readRows(addresses, type)
    Batch read. addresses: array of address strings; type: numeric type or 'STR'.
    Returns an array of strings; invalid addresses or failed reads return ''.
    For 'STR' each item reads up to 48 bytes of text.

h5gg.readStringAt(address, maxLen)
    Reads a NUL-terminated string; maxLen 1 ~ 512 (<=0 or >512 falls back to 64).
    Returns a string, or '' on failure.

h5gg.hexDump(address, length)
    Hex + ASCII dump, 16 bytes per line; length 1 ~ 1024 (<=0 or >1024 falls
    back to 256). Returns a multi-line string, or '' on failure.

h5gg.getRangesList(filter)
    Returns module / range objects { name, start, end } (start/end are '0x...'
    strings; end is base + Mach-O virtual size, 0 if unknown).
    filter omitted, null or '': all loaded modules;
    filter '0': main executable only;
    filter as a file name (exact basename match, e.g. 'libSystem.B.dylib'):
    that module. In cross-process mode returns the target process module list.

h5gg.getModuleList()
    Returns modules of the current target process. Local items are
    { name, path, start, end, base }; the cross-process fallback may contain only
    name/start/end.

h5gg.moduleForAddress(address)
    Finds the module containing the address, returns
    { name, path, base, offset } (all strings); returns null if not found.

h5gg.cancelPointerScan()
    Cancels an in-progress pointer-chain scan. No return value.
    Note: the pointer-chain scan entry point takes block arguments and is not
    exported to JS; it is used by the native UI only.

【4. Cross-process】

h5gg.getProcList(filter)
    Returns running app processes as { pid, name } objects.
    filter omitted / null / empty: all processes; otherwise exact name match.
    Returns null when the underlying process list is unavailable.

h5gg.setTargetProc(pid)
    Switches the target process, returns true / false. On success resets the
    result set and cancels pointer-chain scans.

【5. Host Lua bridge (game Lua)】

Note: this bridge locates the host process lua_State and calls the host Lua C
API directly; it carries no standalone Lua VM. Execution APIs return an error
string, where '' means success.

h5gg.luaBridgeSetVersion(ver)
    Sets target Lua version: '5.1' / '5.2' / '5.3' / 'auto'.
    Returns whether functions are ready (boolean). Call before luaBridgeInit.

h5gg.luaBridgeInit(profile)
    Resolves / validates host Lua function pointers. profile:
    'auto' (recommended): picks sky-0.17.1 / sky-0.16.9 / sky-0.16.2 by
      verifying the 502.0 version constant + gettop machine-code signature;
      if all fail, re-scans the main binary __TEXT for the 502.0 anchor so a
      new game build works without recompiling;
    'sky-0.17.1': measured 0.17.1 RVAs (Sky-Lua-Console);
    'sky-0.16.9' / 'sky-0.16.8' (aliases): 0.16.9 main binary RVAs;
    'sky-0.16.2': measured 0.16.2 RVAs; 'generic': dlsym discovery only.
    Returns boolean.

h5gg.luaBridgeSymtab()
    Resolves lua_* functions through Mach-O LC_SYMTAB; returns the number of
    newly resolved functions.

h5gg.luaBridgeDlsym()
    Resolves exported lua_* functions through dlsym(RTLD_DEFAULT); returns the
    number of newly resolved functions.

h5gg.luaBridgeSetOffsets(offsets)
    Sets a custom offset table relative to the image header; returns boolean.
    Keys: gettop, settop, getglobal, type, tolstring, tonumber, loadstring,
    pcallk, dostring, pushnumber, pushstring, gettable, pop, imageIndex,
    baseOffset, versionRVA, singletonRVA, stateOffset;
    values are numbers (imageIndex may be -1 for the main executable).
    versionRVA = address of the 502.0 constant (validation & scan anchor);
    singletonRVA/stateOffset = game singleton slot / lua_State field offset
    for the direct chain (0.16.x=0x55CFB50, 0.17.1=0x55C07C8).

h5gg.luaBridgeScan(maxStates)
    Scans target memory for lua_State candidates; returns the candidate count.
    maxStates <= 0 or omitted defaults to 16, capped at 4096.
    Candidate addresses are available in luaBridgeStatus().candidateList.

h5gg.luaBridgeSetState(address)
    Binds a lua_State address ('0x...' or decimal string; invalid input returns false).

h5gg.luaBridgeValidate()
    Validates the bound state through the host game global / lua_State
    structure; returns boolean.

h5gg.luaBridgeExec(code)
    Executes Lua code synchronously on the bound lua_State; returns an error
    string ('' on success).

h5gg.luaBridgeExecAsync(code, callback)
    Executes Lua asynchronously; callback(err) runs on completion, err is ''
    on success.

h5gg.luaBridgeCall(name, args)
    Calls a host Lua global function; args is an array (numbers / strings / null
    supported). Returns an error string ('' on success).

h5gg.luaBridgeGetGlobal(name)
    Reads a host Lua global, returns a JS-convertible value (number / string /
    null, etc.).

h5gg.luaBridgeStatus()
    Returns a status dictionary. Common fields:
    profile, state ('0x...'), pid, inProcess, candidates, candidateList,
    functionsReady, helpersInstalled, error, luaVersion, symbolSource,
    canExecute, canReadGlobal, canCallFunction, capabilities, bootstrap,
    resolved, resolvedTotal, coreResolved, coreTotal, functions (address map).

h5gg.luaBridgeInstallHelpers()
    Installs event helpers (StartEvent / StopEvent / SetEventColor); returns an
    error string.

h5gg.luaBridgeStartEvent(name)
    Starts the named game event; returns an error string (installs helpers first).

h5gg.showLuaConsole() / h5gg.hideLuaConsole()
    Shows / hides the native Lua debug console. No return value.

h5gg.luaConsoleExec(code)
    Executes Lua code through the console channel; returns an error string, or a
    hint when the bridge is not ready.

【6. Window, floating button and layout】

Note: the following functions are also injected as page-level globals (only
setButtonImage etc. are global-only) and exist as h5gg methods (setWindowScale,
setWindowFullscreen, setWindowSize, getWindowRect, resetWindow,
showLuaConsole, hideLuaConsole). Globals are available only in the H5GG main
menu page; runner pages inject only the h5gg object.

setButtonImage(source)
    Sets the floating button icon. source supports http(s) URLs, file:// or an
    absolute path, and base64 DataURLs (data:image/png;base64,...). Returns
    true / false (global function only).

setButtonAction(callback)
    callback: function() invoked when the floating button is tapped (custom
    button action). No return value.

setWindowRect(x, y, width, height)
    Sets window position and size (points; size is clamped to the screen).
    When both x and y are negative the current origin is kept. No return value.

setWindowScale(percent)  /  h5gg.setWindowScale(percent)
    Sets window size as a percentage of the usable screen area, 20 ~ 100
    (clamped). No return value.

setWindowFullscreen(fullscreen)  /  h5gg.setWindowFullscreen(fullscreen)
    Enters / leaves fullscreen (boolean); leaving restores the previous scale.
    No return value.

setWindowSize(width, height)  /  h5gg.setWindowSize(width, height)
    Changes size only, keeping the current origin (points). No return value.

getWindowRect()  /  h5gg.getWindowRect()
    Returns a dictionary of numbers:
    { x, y, width, height, scale, fullscreen, screenWidth, screenHeight }.

resetWindow()  /  h5gg.resetWindow()
    Resets to the default layout (94% of screen, centered). No return value.

setWindowDrag(x, y, width, height)
    Sets the draggable rectangle inside the floating window (window-relative,
    points). No return value.

setWindowTouch(flag)  or  setWindowTouch(x, y, width, height)
    Controls touch pass-through.
    Single flag: true = the whole floating window receives touches (no
    pass-through); false = the whole floating window passes touches through.
    Four arguments: only the (x, y, width, height) rectangle receives touches.
    No return value.

setWindowVisible(visible)
    Shows / hides the floating window (boolean). No return value.

showLuaConsole() / hideLuaConsole()
    Global functions: show / hide the native Lua debug console (same as
    h5gg.showLuaConsole() / h5gg.hideLuaConsole()). No return value.

setLayoutAction(callback)
    Sets the orientation / iPad split-screen layout callback;
    callback(width, height). It is called immediately once with the current
    screen size after registration. No return value.

closeMenu() / setFloatButton() / setFloatWindow()
    Deprecated compatibility stubs; calling them shows a "deprecated" alert.
    No return value.

【7. Runner, plugins, files and dialogs】

h5gg.openHTML(html, title)
    Opens the fullscreen HTML runner (transparent draggable WebView overlay)
    with h5gg injected; the page may call __h5gg_close() to exit. No return.

h5gg.openURL(url, title)
    Opens a remote URL (a scheme such as https:// is required). No return value.

h5gg.openJS(code, title)
    Executes JS in a blank page and echoes console output. No return value.

h5gg.closeRunner()
    Closes the runner window. No return value.

h5gg.loadPlugin(className, dylibPath)
    Loads a dylib and returns an instance of className (cached by className).
    Paths not starting with '/' are relative to the .app directory. Returns
    null on failure.

h5gg.makeTweak(iconPath, htmlPath)
    Builds a custom plugin from the running H5GG.dylib: iconPath is an image
    (< 512 KB), htmlPath is an HTML file (< 2 MB). Output goes to the app's
    Documents/H5GG.dylib (/var/tmp/H5GG.dylib when the sandbox is not writable)
    and is re-signed. Returns a result message (contains the output path on
    success).

h5gg.listScriptFiles()
    Lists .lua / .js / .txt / .html files under Documents as
    { name, path, size }.

h5gg.readTextFile(path)
    Reads a text file; relative paths are under Documents. Returns a string,
    or '' on failure.

h5gg.writeTextFile(path, text)
    Writes a text file; relative paths are under Documents. Returns true / false.
    .lua / .js files may only be written inside the app sandbox.

h5gg.getLocalScripts()
    Lists .js / .html scripts in Documents and the .app bundle as
    { name, path }.

h5gg.pickScriptFile(callback, types)
    Opens the system file picker; callback(path) receives the chosen path.
    types is an optional UTI string array (default ['public.executable',
    'public.html']). No return value.

alert(message) / confirm(message) / prompt(message, defaultText)
    Page-level native dialogs (main-thread safe, replacing default WebView
    dialogs). confirm returns boolean; prompt returns a string ('' on cancel).
    h5gg_alert / h5gg_confirm / h5gg_prompt are aliases.

h5gg.nativeAlert(message) / h5gg.nativeConfirm(message)
    Direct native dialogs; nativeConfirm returns boolean.

h5gg.nativePrompt(message, defaultText)
    Synchronous native input; returns a string ('' on cancel).

h5gg.promptAsync(message, defaultText, callback)
    Asynchronous native input; callback(text) runs on the main thread, text is
    '' on cancel. No return value.

【8. GG-compatible extended API (all on the h5gg object)】

These capabilities follow Android GameGuardian Lua semantics with JS conventions:
- Each API accepts a named-options object and positional arguments; prefer objects.
- Bad arguments throw TypeError / RangeError; unsupported features throw
  H5GGUnsupportedError.
- They share the same engine result set as the original H5GG APIs.

--- 8.1 Extended search ---

h5gg.refineNumber(value, type, [from, to])
h5gg.refineNumber(value, type, encrypted, sign, from, to, limit)
h5gg.refineNumber({ value, type, from, to, sign, limit, encrypted })
    Refines the current result set only; returns the result count. Same parameters
    as extended searchNumber; encrypted=true throws H5GGUnsupportedError.

h5gg.searchAddress(pattern, [from, to])
h5gg.searchAddress(pattern, mask, type, sign, from, to, limit)
h5gg.searchAddress({ pattern, from, to, mask, type, sign, limit })
    Byte-pattern search, pattern like 'AA BB 11' (space/comma separated, 1..64 bytes).
    Returns the result count; results are read as I8 bytes.
    A new search only accepts fully specified bytes: ?/??/* wildcards throw
    H5GGUnsupportedError (narrow first, then refineAddress). mask only accepts -1
    (omitted), sign only '='. GG's type parameter is ignored for byte patterns.

h5gg.refineAddress(pattern)
h5gg.refineAddress(pattern, mask, type, sign, from, to, limit)
h5gg.refineAddress({ pattern })
    Filters current result addresses by a byte pattern (supports ?? / ** wildcards);
    returns the remaining count. Bad pattern throws TypeError; empty result set
    throws H5GGError.

h5gg.startFuzzy([type])
h5gg.startFuzzy({ type })
    Snapshots the current result set; type defaults to the last search type.
    Returns the snapshot size (0 if no current results). Unlike Android, iOS requires
    an existing result set before startFuzzy.

h5gg.searchFuzzy([difference, sign])
h5gg.searchFuzzy({ difference, sign })
    Compares the snapshot with current values and narrows results; difference
    defaults to 0; sign supports '=', '!=', '<', '>' (default '='). Returns count.
    Requires startFuzzy; call startFuzzy again after changing target process.

h5gg.searchPointer([maxOffset])
h5gg.searchPointer({ maxOffset })
    Reverse-scans for pointer slots pointing to current result addresses with
    offset 0..maxOffset. maxOffset defaults to 0x1000, max 0x100000; returns the
    number of slots (type I64). Throws H5GGError if results are empty.

--- 8.2 Result-set editing ---

h5gg.loadResults(items)
h5gg.loadResults({ items: [...] })
    Loads [{ address, type? }] into the result set (type defaults to the last type).
    All STR or all numeric; mixing throws TypeError. Returns loaded count.

h5gg.removeResults(items)
h5gg.removeResults({ items: [...] })
    Removes result objects { address }, address strings, or 0-based indices.
    Returns the removed count.

--- 8.3 Target process and system ---

h5gg.getTargetInfo()
    Returns { pid, name, processName, packageName, bundleId, versionName,
    versionCode, executablePath, inProcess, x64, pointerSize, arch }.

h5gg.getTargetPackage()
    Target bundle id ('' when unavailable).

h5gg.getLocale()
    Current system locale identifier, e.g. 'zh_CN'.

h5gg.sleep(ms)
    Blocks synchronously for ms milliseconds (0..600000). Blocks the JS thread;
    use setTimeout for async waiting.

h5gg.copyText(text)
    Copies text to the system clipboard asynchronously on the main thread.

h5gg.isPackageInstalled(packageName)
    Returns whether the app is installed (boolean).

h5gg.processPause() / processResume() / processToggle() / processKill()
    Pause / resume / toggle / kill the target; return boolean.
    In-process mode cannot pause or kill itself and returns false; only meaningful
    in cross-process mode.

h5gg.isProcessPaused()
    Returns the pause state tracked from processPause.

--- 8.4 Memory tools ---

h5gg.copyMemory(from, to, bytes)
    Copies bytes (1..64 MB) from 'from' to 'to' in the target; returns boolean.

h5gg.dumpMemory(from, to, dir?)
    Dumps [from, to) to dir (Documents-relative or sandbox absolute; default
    Documents) as dump_0x<addr>.bin; max 256 MB. Returns the path; throws H5GGError
    on failure.

h5gg.allocatePage(mode?, address?)
    Allocates one 4 KB page in the target; mode is a mask of h5gg.PROT_* (default
    PROT_READ|PROT_EXEC); address optional. Returns the allocated address string;
    throws H5GGError on failure.

--- 8.5 Saved list and real freeze ---

Item fields: { address, type|flags, value?, freeze?, name?, freezeType? }
    address/type required; missing value is read from memory;
    freeze=true uses a native 100 ms timer to keep writing the value back (real freeze);
    freezeType currently only supports h5gg.FREEZE_NORMAL (0), others throw
    H5GGUnsupportedError.

h5gg.addListItems(items)
    Adds or updates items (same address+type is the same item); returns count changed.
    A frozen item with no value and failed read throws H5GGError.

h5gg.getListItems()
    Returns a copy of the list with refreshed memory values:
    [{ address, type, value, freeze, name }, ...].

h5gg.removeListItems(items)
    Removes by result object { address }, address string or 0-based index; returns count.

h5gg.clearList() / h5gg.getListCount()
    Clears the list (returns count cleared) / returns current count.

h5gg.saveList(file, flags?)
    Saves as text lines address<TAB>type<TAB>value<TAB>freeze<TAB>name.
    file relative to Documents; flags may be h5gg.SAVE_AS_TEXT. Returns saved count.

h5gg.loadList(file, flags?)
    Loads a saved list file; returns loaded count. Flags:
      h5gg.LOAD_APPEND        append to the current list (else clear first)
      h5gg.LOAD_VALUES        refresh values from memory after loading
      h5gg.LOAD_VALUES_FREEZE set all loaded items to frozen
    Missing/empty file throws H5GGError.

--- 8.6 Promise UI (0-based) ---

Dialogs use page DOM and return Promises; await or .then() them. All indices are
0-based (JS arrays), NOT GameGuardian's 1-based indices.

h5gg.alert(message, positive?, negative?, neutral?)
h5gg.alert({ message, positive, negative, neutral })
    Button order: positive (default 'OK'), negative, neutral.
    Resolves to the 0-based button index, or null on cancel/mask tap.

h5gg.choice(items, selected?, message?)
h5gg.choice({ items, selected, message })
    items is a string array; selected is the 0-based pre-selected index.
    Resolves to the selected 0-based index or null.

h5gg.multiChoice(items, selection?, message?)
h5gg.multiChoice({ items, selection, message })
    selection is an array of 0-based pre-selected indices.
    Resolves to an ascending array of 0-based indices or null.

h5gg.prompt(prompts, defaults?, types?)
h5gg.prompt({ prompts, defaults, types })
    prompts is an array of labels or an object ({ hp: 'HP' });
    defaults is an array or an object keyed by label/key; types[i] === 'checkbox'
    renders a checkbox. Resolves to an object keyed by label/key (string/boolean),
    or null on cancel.

h5gg.toast(text)
    Shows a 1.8 s toast at the bottom (non-blocking, no Promise).

--- 8.7 Data and network ---

h5gg.bytes(text, encoding?)
    Returns the byte array; encoding: 'UTF-8' (default), 'UTF-16LE', 'UTF-16BE',
    'ASCII'; invalid encoding throws TypeError. Example: h5gg.bytes('AB') => [65, 66].

h5gg.saveVariable(value, filename) / h5gg.saveVariable({ value, filename })
    JSON-serializes and writes filename (Documents-relative); returns true;
    non-serializable value or write failure throws TypeError / H5GGError.

h5gg.loadVariable(filename)
    Reads and JSON.parses the file; missing file or invalid JSON throws H5GGError.

h5gg.makeRequest(url, headers?, data?)
h5gg.makeRequest({ url, method, headers, data })
    Uses page XMLHttpRequest, returns Promise<{ status, content }>; method defaults
    to GET (POST when data is present); object data is JSON.stringify'd; network
    failure rejects with H5GGError. Subject to page same-origin/CORS rules.

--- 8.8 Constants ---

h5gg.VERSION = '0.0.1'
h5gg.TYPE_I8/U8/I16/U16/I32/U32/I64/U64/F32/F64/STR
h5gg.TYPE_BYTE='I8' / TYPE_WORD='I16' / TYPE_DWORD='I32' / TYPE_QWORD='I64' /
h5gg.TYPE_FLOAT='F32' / TYPE_DOUBLE='F64' (string aliases of GG type names)
h5gg.SIGN_EQUAL / SIGN_NOT_EQUAL / SIGN_LESS_OR_EQUAL / SIGN_GREATER_OR_EQUAL
h5gg.SIGN_FUZZY_EQUAL / SIGN_FUZZY_NOT_EQUAL / SIGN_FUZZY_LESS / SIGN_FUZZY_GREATER
h5gg.FREEZE_NORMAL = 0
h5gg.LOAD_APPEND = 1, h5gg.LOAD_VALUES = 2, h5gg.LOAD_VALUES_FREEZE = 4
h5gg.SAVE_AS_TEXT = 1
h5gg.PROT_NONE = 0, PROT_READ = 1, PROT_WRITE = 2, PROT_EXEC = 4

--- 8.9 Explicitly unsupported (throws H5GGUnsupportedError) ---

- searchNumber/refineNumber encrypted=true (no GG XOR key table)
- getResults pointer filter (use h5gg.searchPointer or filter yourself)
- Wildcards ?/?? in a new searchAddress (use refineAddress)
- setSpeed/getSpeed (speedhack), timeJump, disasm, unrandomizer
- getSelectedResults/getSelectedListItems/getSelectedElements (no selection state machine)
- getActiveTab/getFile/getLine (different iOS UI / script source)
- showUiButton/hideUiButton/isClickedUiButton (iOS uses the floating window/ball)
- setRanges REGION_* filtering (mask is stored only)
- freezeType other than FREEZE_NORMAL
- skipRestoreState() is a no-op (H5GG ranges are not auto-restored)

【9. Globals and runner injections】

h5gg_internel_version       number, internal version (0.001).
h5gg_version_string         string, display version ('0.0.1').
h5gg_js_error_handler       global error handler (initial.js binds it to window.onerror).
__h5gg_close()              injected in runner pages only; same as h5gg.closeRunner().
__h5gg_version              injected in runner pages only; string '0.0.1'.

【10. Appendix A: Android GameGuardian Lua API comparison】

GG syntax below comes from https://docs.gameguardian.net/classgg.html and
https://docs.gameguardian.net/classgg-members.html (verified 2026-12-31).
This build does not provide a gg.* global object; all capabilities are on h5gg.
Prefer named option objects.

Feature           | Android GG Lua                                                | H5GG JavaScript
------------------|---------------------------------------------------------------|------------------------------------------------------------
Numeric search    | gg.searchNumber(text, type, encrypted, sign, from, to, limit)  | h5gg.searchNumber({value, type, sign, from, to, limit})
Refine            | gg.refineNumber(...)                                          | h5gg.refineNumber({value, type, sign, from, to, limit})
Address search    | gg.searchAddress(...)                                         | h5gg.searchAddress({pattern, from, to})
Address refine    | gg.refineAddress(...)                                         | h5gg.refineAddress({pattern}) (supports ??)
String search     | gg.searchNumber(':text', gg.TYPE_BYTE)                       | h5gg.searchString({text, encoding, caseSensitive})
Group search      | gg.searchNumber('1;2;3', gg.TYPE_DWORD)                       | h5gg.searchGroup({values:'1;2;3', type:'I32'})
Nearby search     | no equivalent API                                             | h5gg.searchNearby(value, type, '0x100')
Fuzzy search      | gg.startFuzzy / gg.searchFuzzy                                | h5gg.startFuzzy({type}) / h5gg.searchFuzzy({difference, sign})
Pointer search    | gg.searchPointer(maxOffset, from, to, limit)                  | h5gg.searchPointer(maxOffset)
Get results       | gg.getResults(maxCount, skip, addressMin, ..., pointer)       | h5gg.getResults({maxCount, skip, addressMin, addressMax, valueMin, valueMax, type, fractional})
Result count      | gg.getResultsCount()                                          | h5gg.getResultsCount()
Remove results    | gg.removeResults(table)                                       | h5gg.removeResults([...])
Load results      | gg.loadResults(table)                                         | h5gg.loadResults([{address, type}])
Edit all          | gg.editAll(value, type)                                       | h5gg.editAll({value, type})
Clear results     | gg.clearResults()                                             | h5gg.clearResults()
Read one value    | gg.getValues({{address, flags}})                              | h5gg.getValue({address, type})
Write one value   | gg.setValues({{address, flags, value}})                       | h5gg.setValue({address, value, type})
Batch read/write  | gg.getValues / gg.setValues                                   | h5gg.getValues / h5gg.setValues (type or flags)
Value range       | gg.getValuesRange(table)                                      | h5gg.getValuesRange(items)
Saved list        | gg.addListItems / getListItems / removeListItems / clearList  | h5gg.addListItems({items}), same names + h5gg.getListCount()
List files        | gg.loadList / saveList                                        | h5gg.loadList / h5gg.saveList (h5gg.LOAD_* / SAVE_AS_TEXT)
Memory ranges     | gg.getRanges / setRanges                                      | h5gg.getRanges / h5gg.setRanges (mask stored only)
Range list        | gg.getRangesList(filter)                                      | h5gg.getRangesList(filter) (exact basename / '0' / empty)
Target process    | chosen in GG UI                                               | h5gg.getProcList / h5gg.setTargetProc
Target info       | gg.getTargetInfo / getTargetPackage                           | h5gg.getTargetInfo() / h5gg.getTargetPackage()
Process control   | gg.processPause / processResume / processToggle / processKill | h5gg.processPause / processResume / processToggle / processKill
Paused state      | gg.isProcessPaused()                                          | h5gg.isProcessPaused()
Memory tools      | gg.copyMemory / dumpMemory / allocatePage                     | h5gg.copyMemory / h5gg.dumpMemory / h5gg.allocatePage
Dialogs           | gg.alert / choice / multiChoice / prompt / toast              | h5gg.alert / choice / multiChoice / prompt (Promise) / toast
Wait / clipboard  | gg.sleep / copyText                                           | h5gg.sleep / h5gg.copyText
Bytes / variables | gg.bytes / saveVariable / loadVariable                        | h5gg.bytes / h5gg.saveVariable / h5gg.loadVariable
Network           | gg.makeRequest(url, headers, data)                            | h5gg.makeRequest({url, method, headers, data})
Package check     | gg.isPackageInstalled(pkg)                                    | h5gg.isPackageInstalled(pkg)
Script location   | gg.getFile / getLine                                          | unsupported (H5GGUnsupportedError)
Speed / disasm    | gg.setSpeed / getSpeed / timeJump / disasm / unrandomizer     | unsupported (H5GGUnsupportedError)

Type / constant mapping:
GG constant       GG value  H5GG type       Note
TYPE_BYTE         1         'I8' (or 'U8')  GG BYTE is 1-byte signed
TYPE_WORD         2         'I16' (or 'U16')
TYPE_DWORD        4         'I32' (or 'U32')
TYPE_QWORD        32        'I64' (or 'U64')
TYPE_FLOAT        16        'F32'
TYPE_DOUBLE       64        'F64'
TYPE_XOR          8         no equivalent
TYPE_AUTO         127       no equivalent (specify a type)

H5GG constants are strings (SIGN_* are numeric):
h5gg.TYPE_DWORD === 'I32', h5gg.TYPE_FLOAT === 'F32';
h5gg.SIGN_EQUAL === 536870912, etc.; h5gg.PROT_READ === 1, etc.

Parameter and semantic differences:
1) GG query-string syntax (hex 'h 5C E3', ARM '~A MOV', text ':text' / ';text',
   groups '1;2;3::') is not compatible: H5GG parses decimal/float values only;
   use searchString for text and searchGroup for groups (no group-size suffix).
2) searchNumber encrypted=true is unsupported (no GG XOR key table; throws
   H5GGUnsupportedError); sign supports = != < <= > >=; limit is supported.
3) GG result items are { address(number), value(number), flags(TYPE_* number) };
   H5GG items are { address(string), value(string), type(string) }.
4) getValues/setValues accept type or flags (both H5GG type strings); setValues
   returns the number of successful writes (GG returns true or error string).
5) getRangesList only does exact basename matching (GG supports ^ $ * ? wildcards);
   '' / null / omitted = all, '0' = main executable.
6) setRanges stores a 32-bit mask only and does not limit scanning; no REGION_* constants.
7) require(minver) always returns true (version fixed at 0.0.1), no version gate.
8) address/value are strings; use Number(...) for arithmetic (JS + concatenates).
9) JS array indices, choice/multiChoice results and alert button indices are 0-based;
   GG Lua is 1-based.
10) startFuzzy requires an existing result set (Android can start from unknown memory).
11) New searchAddress does not accept ?; narrow with searchNumber, then refineAddress.
12) getResults pointer filter is not implemented; use h5gg.searchPointer or filter yourself.
13) Speedhack, timeJump, disasm, unrandomizer, selection state, GG floating icon and
    getFile/getLine are unavailable on iOS and throw H5GGUnsupportedError.
14) Dialogs are Promise-based (DOM) and need await; toast returns no Promise.
15) Saved-list freeze uses a native 100 ms write-back timer and only supports
    FREEZE_NORMAL; list files use the H5GG text format
    (address<TAB>type<TAB>value<TAB>freeze<TAB>name), not GG binary format.

Migration examples:
// GG Lua:
// gg.clearResults()
// gg.searchNumber('100', gg.TYPE_DWORD, false, gg.SIGN_EQUAL, 0, -1)
// local t = gg.getResults(10)
// gg.editAll('200', gg.TYPE_DWORD)
h5gg.clearResults();
h5gg.searchNumber('100', 'I32', '', '');
var t = h5gg.getResults(10, 0);
h5gg.editAll('200', 'I32');

// Equivalent object/extended form (returns count, catchable errors):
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

【11. Appendix B: Notes and common mistakes】

1) address accepts decimal or 0x hex; search range from/to and setSearchRangeFrom
   are parsed as hexadecimal ('1000' = 0x1000); numeric values in object options are
   converted to 0x hex automatically.
2) Every API supports both calling styles. Positional arguments keep the original
   H5GG order; when unsure use the object form. Missing/extra/unknown options throw
   TypeError instead of being ignored.
3) Error types: TypeError (missing/wrong type/unknown option), RangeError (out of
   range), H5GGError (runtime/native failure with code), H5GGUnsupportedError
   (unsupported on iOS). Catch them with try/catch; bad arguments never crash.
4) Extended searchNumber (object or 7-arg GG order) returns the count; legacy 2-4 arg
   searchNumber still returns undefined. refineNumber always returns the count.
5) searchNearby range must be 0x-prefixed and 2..4096; results must exist first.
6) Result sets can be large; fetch in chunks with maxCount (object form defaults to 100).
7) String search results have type 'STR'; edit them byte-by-byte with numeric setValue.
8) h5gg.loadPlugin paths not starting with '/' are relative to .app; className must
   exist in the dylib.
9) h5gg.makeTweak takes file paths; icon < 512 KB, HTML < 2 MB; a customized dylib
   cannot be used as the source again.
10) Runner pages inject only h5gg and __h5gg_close(); menu globals such as
    setButtonImage/setWindowRect are not available there.
11) List freeze is a native 100 ms write-back loop; switching target clears the freeze
    timer but keeps list contents; freezeType other than FREEZE_NORMAL throws.
12) Dialogs (alert/choice/multiChoice/prompt) require await; alert/choice return
    0-based indices, prompt returns an object keyed by label/key, cancel returns null.
13) Unsupported features (speedhack/disasm/encrypted search/pointer filter/selection
    state, etc.) explicitly throw H5GGUnsupportedError; there is no gg.* object.
14) This build provides no gg.* or compatibility shim; any gg.xxx call throws.
