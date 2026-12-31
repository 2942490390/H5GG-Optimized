***************** H5GG JavaScript API Documentation *****************
Version: H5GG v0.0.1 (version number is fixed)
Sources: h5ggJSExport protocol in src/core/h5gg.h + JS injections in
         src/Tweak.mm / src/ui/FloatMenu.h / src/ui/H5GGRunner.h
Verified: 2026-12-31

【0. Overview and conventions】
This build exposes only the h5gg object and page-level global functions.
It does NOT provide any gg.* compatibility object, nor gg.TYPE_* /
gg.REGION_* constants. Appendix A lists Android GameGuardian Lua API syntax
( official docs: https://docs.gameguardian.net/classgg.html ) for migration
reference only; gg.* calls cannot be executed inside H5GG.

Conventions:
- API names are case-sensitive. h5gg must exist (it is injected into H5GG pages
  and runner pages automatically).
- address: string, decimal or 0x-prefixed hexadecimal (e.g. '0x100000',
  '1048576').
- Search range from / to: strings parsed as hexadecimal, 0x may be omitted
  ('1000' means 0x1000). Empty or omitted uses the global search range
  (default '0x0' ~ '0x200000000').
- type: string, one of I8 U8 I16 U16 I32 U32 I64 U64 F32 F64; string search /
  string read also accepts 'STR'.
- Every search-result item has string fields address / value / type. Convert
  with Number(...) before arithmetic.
- JS arrays are 0-based (GG Lua arrays are 1-based).

【1. Basic flow example】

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

【2. Search and results】

h5gg.require(minver)
    minver: number (e.g. 0.0.1). The version is fixed at 0.0.1; this API is kept
    for compatibility only, performs no minimum-version check and always returns true.

h5gg.setFloatTolerance(value)
    value: string, tolerance for F32/F64 search, >= 0 (internally clamped to
    100000). Invalid input shows a native alert and has no effect. No return.

h5gg.searchNumber(value, type, from, to)
    Numeric search / refine.
    value: string, a single number or a range "min~max" (ASCII ~ or full-width ～).
    type: numeric type string (see section 0).
    from, to: optional range strings (hex, 0x optional); empty uses global range.
    If a search has already been done and the result set is non-empty, this call
    refines the current results. If the result set is empty it alerts and returns
    without starting a new search. No return value.

h5gg.searchString(text, encoding, caseSensitive, from, to)
    String search.
    text: text to find; encoding: 'UTF8' or 'UTF16' (anything containing "16"
    selects UTF-16LE); caseSensitive: boolean; from, to: optional range.
    If the previous search was numeric, old results are cleared first; repeated
    string searches refine the previous string results. No return value.

h5gg.searchGroup(values, type, from, to)
    Group search: match several consecutive same-type values in memory.
    values: string separated by ASCII ';', e.g. '100;200;300', at most 32
    entries; a part containing '~' uses only the text before '~' (ranges are not
    supported here); type must be numeric.
    Always starts a new search (clears old results first). No return value.

h5gg.searchNearby(value, type, range)
    Nearby search (IGG-style; GG Lua has no equivalent API).
    Scans +/-range bytes around every current result address for value (type may
    be changed). On success the new results are the new hits plus neighboring old
    results. Requires an existing result set; 0 hits keeps the old results and
    alerts. range must be a 0x-prefixed hex string in the range 2 ~ 4096
    (e.g. '0x100'). No return value.

h5gg.getResults(maxCount, skipCount)
    Returns an array of { address, value, type }; all three fields are strings.
    maxCount: maximum items; skipCount: number of leading items to skip
    (optional, default 0). For string search results type is 'STR' and value is
    up to 64 bytes of text at the address.
    Fetch large result sets in chunks to avoid memory spikes.

h5gg.getResultsCount()
    Returns the total number of current results (number).

h5gg.getResultCount()
    Alias of getResultsCount, returns the total number of current results.

h5gg.editAll(value, type)
    Writes the same value to every current result. value is a single number
    string, type is a numeric type. Returns the number of successful writes
    (0 and an alert when the result set is empty).

h5gg.clearResults()
    Clears search results. No return value.

h5gg.getValue(address, type)
    Reads one address, returns a string; returns '' when type/address is invalid
    or the read fails.

h5gg.setValue(address, value, type)
    Writes one address, returns true / false.

h5gg.getValues(items)
    Batch read. items is an array of { address: '0x...', type: 'I32' }. type may
    be omitted (uses the last search type; it must be explicit after a string
    search). Returns a new array where each item is copied and gets a value
    string. Invalid items or failed reads produce {}.

h5gg.setValues(items)
    Batch write. items is an array of { address: '0x...', type: 'I32',
    value: '123' }. type may be omitted (uses the last search type); value may
    be a string or number. Returns the number of successful writes.

h5gg.setRanges(mask) / h5gg.getRanges()
    Compatibility API: stores / returns a 32-bit integer mask. In this build the
    scan range is controlled by from / to of searchNumber / searchString /
    searchGroup (or the global range); setRanges does not change the scan range,
    and no REGION_* constants are exposed.

h5gg.setSearchRangeFrom(from, to)
    Sets the persistent global search range (NSUserDefaults). from/to are parsed
    as hex; requires to > from, otherwise alerts and does nothing. No return.

h5gg.getSearchRange()
    Returns { from: '0x...', to: '0x...' }.

h5gg.getSearchConfig()
    Returns { from, to, floatTolerance, types }; types is the array of supported
    type strings (including 'STR').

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
    'auto' (recommended: symbol discovery then signature fallback),
    'sky-0.16.8', 'sky-0.16.2', 'sky-7.9', 'generic'. Returns boolean.

h5gg.luaBridgeSymtab()
    Resolves lua_* functions through Mach-O LC_SYMTAB; returns the number of
    newly resolved functions.

h5gg.luaBridgeDlsym()
    Resolves exported lua_* functions through dlsym(RTLD_DEFAULT); returns the
    number of newly resolved functions.

h5gg.luaBridgeSetOffsets(offsets)
    Sets a custom offset table relative to the image header; returns boolean.
    Keys: gettop, settop, getglobal, type, tolstring, tonumber, loadstring,
    pcallk, pushnumber, pushstring, gettable, pop, imageIndex, baseOffset;
    values are numbers (imageIndex may be -1 for the main executable).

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

【8. Globals and runner injections】

h5gg_internel_version       number, internal version (0.001).
h5gg_version_string         string, display version ('0.0.1').
h5gg_js_error_handler       global error handler (initial.js binds it to window.onerror).
__h5gg_close()              injected in runner pages only; same as h5gg.closeRunner().
__h5gg_version              injected in runner pages only; string '0.0.1'.

【9. Appendix A: Android GameGuardian Lua API comparison】

GG syntax below comes from the official docs
https://docs.gameguardian.net/classgg.html and
https://docs.gameguardian.net/classgg-members.html (verified 2026-12-31).
Reminder: these gg.* functions do not exist in this build; they are listed for
migration only.

Feature         | Android GG Lua                                                      | H5GG JavaScript
----------------|---------------------------------------------------------------------|---------------------------------------------------------
Numeric search  | gg.searchNumber(text, type, encrypted, sign, from, to, limit)        | h5gg.searchNumber(value, type, from, to)
Refine          | gg.refineNumber(text, type, encrypted, sign, from, to, limit)        | call h5gg.searchNumber(...) again
Group search    | gg.searchNumber('1;2;3', gg.TYPE_DWORD)                             | h5gg.searchGroup('1;2;3', 'I32', '', '')
String search   | gg.searchNumber(':text', gg.TYPE_BYTE) (query syntax)               | h5gg.searchString('text', 'UTF8', false, '', '')
Nearby search   | no equivalent API                                                    | h5gg.searchNearby(value, type, '0x100')
Get results     | gg.getResults(maxCount, skip, ...)                                  | h5gg.getResults(maxCount, skipCount)
Result count    | gg.getResultsCount()                                                 | h5gg.getResultsCount()
Edit all        | gg.editAll(value, type)                                              | h5gg.editAll(value, type)
Clear results   | gg.clearResults()                                                    | h5gg.clearResults()
Read one value  | gg.getValues({{address=..., flags=...}})                             | h5gg.getValue(address, type)
Write one value | gg.setValues({{address=..., flags=..., value=...}})                  | h5gg.setValue(address, value, type)
Batch read      | gg.getValues({{address, flags}, ...})                               | h5gg.getValues([{address, type}, ...])
Batch write     | gg.setValues({{address, flags, value}, ...})                        | h5gg.setValues([{address, type, value}, ...])
Set ranges      | gg.setRanges(mask) (REGION_* bitmask)                                | h5gg.setRanges(mask) (stored only, not used for scanning)
Get ranges      | gg.getRanges()                                                       | h5gg.getRanges()
Range list      | gg.getRangesList(filter) (wildcards supported)                      | h5gg.getRangesList(filter) (exact basename / '0')
Target process  | chosen in GG UI                                                      | h5gg.getProcList(filter) / h5gg.setTargetProc(pid)
UI visibility   | gg.setVisible(bool) / gg.isVisible()                                 | setWindowVisible(bool) (no isVisible)
Dialogs         | gg.alert / gg.choice / gg.multiChoice / gg.prompt                    | alert / confirm / prompt (no list pickers)

Type / constant mapping (GG values from community documentation):
GG constant       GG value  H5GG type string
TYPE_BYTE         1         I8 / U8
TYPE_WORD         2         I16 / U16
TYPE_DWORD        4         I32 / U32
TYPE_QWORD        32        I64 / U64
TYPE_FLOAT        16        F32
TYPE_DOUBLE       64        F64
TYPE_XOR          8         no equivalent (handle encrypted values yourself)
TYPE_AUTO         127       no equivalent (specify a type explicitly)

Parameter and semantic differences (important):
1) GG searchNumber order is (text, type, encrypted, sign, memoryFrom,
   memoryTo, limit); H5GG simplifies it to (value, type, from, to). There are no
   encrypted / sign / limit parameters; only equality or "a~b" ranges.
2) GG query-string syntax (e.g. hex 'h 5C E3', ARM '~A MOV', text ':text' /
   ';text', groups '1;2;3::') is not compatible with H5GG: H5GG parses plain
   decimal/float values; use searchString for text and searchGroup for groups
   (no group-size suffix).
3) GG result items are { address (number), value (number), flags (TYPE_* int) };
   H5GG items are { address (string), value (string), type (string) }.
4) GG getValues takes flags and setValues returns true or an error string;
   H5GG uses type and setValues returns the number of successful writes.
5) GG getRangesList(filter) supports ^ $ * ? wildcards; H5GG only does exact
   basename matching, with '0' / empty meaning main executable / all.
6) GG setRanges really limits the scan with REGION_*; H5GG setRanges only stores
   a 32-bit mask. Use from/to (or setSearchRangeFrom) for actual ranges.
7) GG gg.require(version, build) validates versions; H5GG h5gg.require(minver)
   always returns true (version permanently 0.0.1).
8) GG addresses/values participate in Lua arithmetic; H5GG address/value are
   strings, use Number(address) / Number(value) (JS + concatenates strings).
9) GG arrays / results are 1-based; H5GG JS arrays are 0-based.
10) Not provided in this build: gg.getTargetInfo / getTargetPackage / toast /
    sleep / choice / multiChoice / setSpeed / loadList, etc. Use JS setTimeout
    when waiting.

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

// GG Lua:
// local r = gg.getValues({{address=0x100000000, flags=gg.TYPE_DWORD}})
// r[1].value = 123
// gg.setValues(r)
var r = h5gg.getValues([{ address: '0x100000000', type: 'I32' }]);
if (r[0] && r[0].value !== undefined) {
    var ok = h5gg.setValues([{ address: '0x100000000', type: 'I32', value: '123' }]);
}

【10. Appendix B: Notes and common mistakes】

1) address accepts decimal or 0x hex, but search range from/to and
   setSearchRangeFrom are parsed as hexadecimal: '1000' means 0x1000, not 1000.
2) searchNearby range must be 0x-prefixed hex in 2 ~ 4096, and a result set must
   already exist.
3) Result sets can be huge; fetch with getResults in chunks (maxCount).
4) String search/read results have type 'STR'; to edit them, write bytes/words
   with setValue using numeric types, or replace with equal-length searchString
   logic.
5) h5gg.getResultsCount returns the current result set size; it is 0 after
   clearResults.
6) h5gg.loadPlugin resolves paths not starting with '/' relative to .app;
   className must be an Objective-C class present in the dylib.
7) h5gg.makeTweak takes file paths (not HTML/image content); icon < 512 KB,
   HTML < 2 MB; an already-customized dylib cannot be used as the source again.
8) Runner pages (openHTML / openURL / openJS) inject only h5gg and
   __h5gg_close(); menu globals such as setButtonImage / setWindowRect are not
   available there.
9) This build provides no gg.* or compatibility shim; any gg.xxx call throws.
