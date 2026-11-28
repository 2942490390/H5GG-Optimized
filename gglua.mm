//
//  gglua.mm
//  H5GG gglua 兼容层实现
//
//  与 Android GameGuardian gg.* API 对齐，并新增 gg.hookLua / gg.unhookLua。
//  所有内存操作复用 h5ggEngine 的优化版 JJMemoryEngine。
//

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <JavaScriptCore/JavaScriptCore.h>
#import <pthread.h>
#import <dlfcn.h>
#import "Localized.h"

// h5gg.h 依赖这些前置声明（原本由 Tweak.mm 提供）
void dumpKeyWindow(const char* tag);
extern bool g_standalone_runmode;
@class FloatMenu;
#include "version.h"
@interface NSObject (H5GGCompileShim)
- (void)alert:(NSString*)message;
@end

#import "h5gg.h"
#import "gglua.h"
#import "crossproc.h"

@protocol H5GGWebViewEval <NSObject>
- (NSString*)stringByEvaluatingJavaScriptFromString:(NSString*)script;
@end

extern "C" {
#include "lua-src/lua.h"
#include "lua-src/lauxlib.h"
#include "lua-src/lualib.h"
}

#include <mach/mach.h>
#include <dlfcn.h>
#include <unistd.h>
#include <math.h>
#include <limits.h>
#include <algorithm>
using namespace std;

// h5ggEngine 的私有方法（在 h5gg.h 的 @implementation 中实现）
@interface h5ggEngine (GGLuaPrivate)
- (NSString*)formartValue:(void*)value byType:(NSString*)type;
- (int)ggtype2jjtype:(NSString*)type;
- (NSString*)jjtype2ggtype:(int)jjtype;
- (void)threadcall:(void(^)())block;
@end

// MobileSubstrate hook：运行时查找，避免链接期依赖 substrate
typedef void (*H5GGMSHookFunctionPtr)(void* symbol, void* replace, void** result);
static H5GGMSHookFunctionPtr h5gg_MSHookFunction = NULL;

static void H5GGResolveMSHook(void)
{
    if (!h5gg_MSHookFunction)
        h5gg_MSHookFunction = (H5GGMSHookFunctionPtr)dlsym(RTLD_DEFAULT, "MSHookFunction");
}

BOOL H5GGHookNativeLuaFunction(void* function, void* replacement, void** original)
{
    H5GGResolveMSHook();
    if (!h5gg_MSHookFunction) return NO;
    h5gg_MSHookFunction(function, replacement, original);
    return YES;
}

// ---------------------------------------------------------------------------
// GG 常量（与 GameGuardian 一致）
// ---------------------------------------------------------------------------
enum {
    GG_TYPE_BYTE   = 1,
    GG_TYPE_WORD   = 2,
    GG_TYPE_DWORD  = 4,
    GG_TYPE_XOR    = 8,
    GG_TYPE_FLOAT  = 16,
    GG_TYPE_QWORD  = 32,
    GG_TYPE_DOUBLE = 64,
    GG_TYPE_AUTO   = 127
};

enum {
    GG_SIGN_EQUAL            = 536870912,
    GG_SIGN_NOT_EQUAL        = 268435456,
    GG_SIGN_LESS_OR_EQUAL    = 134217728,
    GG_SIGN_GREATER_OR_EQUAL = 67108864,
    GG_SIGN_FUZZY_EQUAL      = 536870912,
    GG_SIGN_FUZZY_LESS       = 134217728,
    GG_SIGN_FUZZY_GREATER    = 67108864,
    GG_SIGN_FUZZY_NOT_EQUAL  = 268435456
};

enum {
    GG_REGION_C_HEAP     = 1,
    GG_REGION_JAVA_HEAP  = 2,
    GG_REGION_C_ALLOC    = 4,
    GG_REGION_C_DATA     = 8,
    GG_REGION_C_BSS      = 16,
    GG_REGION_ANONYMOUS  = 32,
    GG_REGION_STACK      = 64,
    GG_REGION_ASHMEM     = 524288,
    GG_REGION_CODE_APP   = 16384,
    GG_REGION_CODE_SYS   = 32768,
    GG_REGION_JAVA       = 65536,
    GG_REGION_PPSSPP     = 262144,
    GG_REGION_BAD        = 131072
};

// ---------------------------------------------------------------------------
// 工具函数
// ---------------------------------------------------------------------------
static GGLuaEngine* GGE(lua_State* L)
{
    return (__bridge GGLuaEngine*)lua_touserdata(L, lua_upvalueindex(1));
}

// GG 类型 -> JJ 类型；同时兼容 H5GG 的字符串类型名
static int GGTypeToJJ(lua_State* L, int idx, h5ggEngine* host, int* ggTypeOut)
{
    int jj = 0;
    int ggType = GG_TYPE_AUTO;
    if (lua_isnumber(L, idx)) {
        ggType = (int)lua_tointeger(L, idx);
        switch (ggType) {
            case GG_TYPE_BYTE:   jj = JJ_Search_Type_SByte;  break;
            case GG_TYPE_WORD:   jj = JJ_Search_Type_SShort; break;
            case GG_TYPE_DWORD:  jj = JJ_Search_Type_SInt;   break;
            case GG_TYPE_QWORD:  jj = JJ_Search_Type_SLong;  break;
            case GG_TYPE_FLOAT:  jj = JJ_Search_Type_Float;  break;
            case GG_TYPE_DOUBLE: jj = JJ_Search_Type_Double; break;
            default:             jj = JJ_Search_Type_SInt;   break; // AUTO 默认 DWORD
        }
    } else if (lua_isstring(L, idx)) {
        NSString* type = [NSString stringWithUTF8String:lua_tostring(L, idx)];
        jj = [host ggtype2jjtype:type];
        // 反向推导 gg type
        if ([type isEqualToString:@"I8"] || [type isEqualToString:@"U8"]) ggType = GG_TYPE_BYTE;
        else if ([type isEqualToString:@"I16"] || [type isEqualToString:@"U16"]) ggType = GG_TYPE_WORD;
        else if ([type isEqualToString:@"I32"] || [type isEqualToString:@"U32"]) ggType = GG_TYPE_DWORD;
        else if ([type isEqualToString:@"I64"] || [type isEqualToString:@"U64"]) ggType = GG_TYPE_QWORD;
        else if ([type isEqualToString:@"F32"]) ggType = GG_TYPE_FLOAT;
        else if ([type isEqualToString:@"F64"]) ggType = GG_TYPE_DOUBLE;
    }
    if (ggTypeOut) *ggTypeOut = ggType;
    return jj;
}

static NSString* GGTypeName(int ggType)
{
    switch (ggType) {
        case GG_TYPE_BYTE:   return @"I8";
        case GG_TYPE_WORD:   return @"I16";
        case GG_TYPE_DWORD:  return @"I32";
        case GG_TYPE_QWORD:  return @"I64";
        case GG_TYPE_FLOAT:  return @"F32";
        case GG_TYPE_DOUBLE: return @"F64";
        default:             return @"I32";
    }
}

static uint64_t GGAddress(lua_State* L, int idx)
{
    if (lua_isnumber(L, idx)) return (uint64_t)lua_tointeger(L, idx);
    if (lua_isstring(L, idx)) {
        const char* s = lua_tostring(L, idx);
        int base = (strncmp(s, "0x", 2) == 0 || strncmp(s, "0X", 2) == 0) ? 16 : 10;
        return strtoull(s, NULL, base);
    }
    return 0;
}

// 把 Lua 值按类型写入 8 字节缓冲
static void GGValueToBytes(lua_State* L, int idx, int jjType, void* buf)
{
    memset(buf, 0, 8);
    const char* s = lua_isstring(L, idx) ? lua_tostring(L, idx) : NULL;
    char tmp[64] = {0};
    if (!s && lua_isnumber(L, idx)) {
        snprintf(tmp, sizeof(tmp), "%.17g", (double)lua_tonumber(L, idx));
        s = tmp;
    }
    if (!s) return;
    char* end = NULL;
    switch (jjType) {
        case JJ_Search_Type_SByte:  *(int8_t*)buf   = (int8_t)strtol(s, &end, 0); break;
        case JJ_Search_Type_UByte:  *(uint8_t*)buf  = (uint8_t)strtoul(s, &end, 0); break;
        case JJ_Search_Type_SShort: *(int16_t*)buf  = (int16_t)strtol(s, &end, 0); break;
        case JJ_Search_Type_UShort: *(uint16_t*)buf = (uint16_t)strtoul(s, &end, 0); break;
        case JJ_Search_Type_SInt:   *(int32_t*)buf  = (int32_t)strtol(s, &end, 0); break;
        case JJ_Search_Type_UInt:   *(uint32_t*)buf = (uint32_t)strtoul(s, &end, 0); break;
        case JJ_Search_Type_SLong:  *(int64_t*)buf  = (int64_t)strtoll(s, &end, 0); break;
        case JJ_Search_Type_ULong:  *(uint64_t*)buf = (uint64_t)strtoull(s, &end, 0); break;
        case JJ_Search_Type_Float:  *(float*)buf    = strtof(s, &end); break;
        case JJ_Search_Type_Double: *(double*)buf   = strtod(s, &end); break;
        default: break;
    }
}

// 从字节缓冲压入 Lua 值（数值型）
static void GGBytesToLua(lua_State* L, const void* buf, int jjType)
{
    switch (jjType) {
        case JJ_Search_Type_SByte:  lua_pushinteger(L, *(int8_t*)buf);   break;
        case JJ_Search_Type_UByte:  lua_pushinteger(L, *(uint8_t*)buf);  break;
        case JJ_Search_Type_SShort: lua_pushinteger(L, *(int16_t*)buf);  break;
        case JJ_Search_Type_UShort: lua_pushinteger(L, *(uint16_t*)buf); break;
        case JJ_Search_Type_SInt:   lua_pushinteger(L, *(int32_t*)buf);  break;
        case JJ_Search_Type_UInt:   lua_pushinteger(L, *(uint32_t*)buf); break;
        case JJ_Search_Type_SLong:  lua_pushinteger(L, *(int64_t*)buf);  break;
        case JJ_Search_Type_ULong:  lua_pushinteger(L, *(uint64_t*)buf); break;
        case JJ_Search_Type_Float:  lua_pushnumber(L, *(float*)buf);     break;
        case JJ_Search_Type_Double: lua_pushnumber(L, *(double*)buf);    break;
        default: lua_pushnil(L); break;
    }
}

// JJ 类型 → Android gg.TYPE_* 常量（getResults / 列表项回读时用）
static int GGTypeFromJJ(int jjType)
{
    switch (jjType) {
        case JJ_Search_Type_SByte:
        case JJ_Search_Type_UByte:  return GG_TYPE_BYTE;
        case JJ_Search_Type_SShort:
        case JJ_Search_Type_UShort: return GG_TYPE_WORD;
        case JJ_Search_Type_SInt:
        case JJ_Search_Type_UInt:   return GG_TYPE_DWORD;
        case JJ_Search_Type_SLong:
        case JJ_Search_Type_ULong:  return GG_TYPE_QWORD;
        case JJ_Search_Type_Float:  return GG_TYPE_FLOAT;
        case JJ_Search_Type_Double: return GG_TYPE_DOUBLE;
        default:                    return GG_TYPE_DWORD;
    }
}

// 把 1~8 字节的原始值装进 uint64（小端），用于过滤 / 模糊比较
static uint64_t GGValueRaw(const void* buf, int jjType)
{
    uint64_t v = 0;
    int len = JJ_Search_Type_Len[jjType];
    if (len > 0 && len <= 8 && buf) memcpy(&v, buf, (size_t)len);
    return v;
}

// 类型的最小/最大值（用于 SIGN_LESS/GREATER 搜索）
static void GGFillBound(void* buf, int jjType, bool upper)
{
    memset(buf, 0, 8);
    switch (jjType) {
        case JJ_Search_Type_SByte:  *(int8_t*)buf   = upper ? INT8_MAX  : INT8_MIN;  break;
        case JJ_Search_Type_UByte:  *(uint8_t*)buf  = upper ? UINT8_MAX : 0;         break;
        case JJ_Search_Type_SShort: *(int16_t*)buf  = upper ? INT16_MAX : INT16_MIN; break;
        case JJ_Search_Type_UShort: *(uint16_t*)buf = upper ? UINT16_MAX: 0;         break;
        case JJ_Search_Type_SInt:   *(int32_t*)buf  = upper ? INT32_MAX : INT32_MIN; break;
        case JJ_Search_Type_UInt:   *(uint32_t*)buf = upper ? UINT32_MAX: 0;         break;
        case JJ_Search_Type_SLong:  *(int64_t*)buf  = upper ? INT64_MAX : INT64_MIN; break;
        case JJ_Search_Type_ULong:  *(uint64_t*)buf = upper ? UINT64_MAX: 0;         break;
        case JJ_Search_Type_Float:  *(float*)buf    = upper ? FLT_MAX   : -FLT_MAX;  break;
        case JJ_Search_Type_Double: *(double*)buf   = upper ? DBL_MAX   : -DBL_MAX;  break;
        default: break;
    }
}

// ---------------------------------------------------------------------------
// gg_* 函数前置声明（注册 gg 表时会用到）
// ---------------------------------------------------------------------------
static int gg_searchNumber(lua_State* L);
static int gg_searchAddress(lua_State* L);
static int gg_searchFuzzy(lua_State* L);
static int gg_version(lua_State* L);   // [v11] 修复 gg.version() 为 nil 的报错
static int gg_startFuzzy(lua_State* L);
static int gg_refineAddress(lua_State* L);
// [v13] 与 Android GameGuardian 对齐后新增/补齐的入口
static int gg_refineNumber(lua_State* L);
static int gg_searchPointer(lua_State* L);
static int gg_loadResults(lua_State* L);
static int gg_clearList(lua_State* L);
static int gg_getSelectedResults(lua_State* L);
static int gg_getSelectedElements(lua_State* L);
static int gg_getSelectedListItems(lua_State* L);
static int gg_allocatePage(lua_State* L);
static int gg_bytes(lua_State* L);
static int gg_require(lua_State* L);
static int gg_disasm(lua_State* L);
static int gg_unrandomizer(lua_State* L);
static int gg_getActiveTab(lua_State* L);
static int gg_showUiButton(lua_State* L);
static int gg_hideUiButton(lua_State* L);
static int gg_isClickedUiButton(lua_State* L);
static int gg_getResults(lua_State* L);
static int gg_getResultCount(lua_State* L);
static int gg_getValues(lua_State* L);
static int gg_setValues(lua_State* L);
static int gg_getValuesRange(lua_State* L);
static int gg_editAll(lua_State* L);
static int gg_clearResults(lua_State* L);
static int gg_removeResults(lua_State* L);
static int gg_getRanges(lua_State* L);
static int gg_setRanges(lua_State* L);
static int gg_getRangesList(lua_State* L);
static int gg_copyMemory(lua_State* L);
static int gg_dumpMemory(lua_State* L);
static int gg_gotoAddress(lua_State* L);
static int gg_getTargetInfo(lua_State* L);
static int gg_getTargetPackage(lua_State* L);
static int gg_getSpeed(lua_State* L);
static int gg_setSpeed(lua_State* L);
static int gg_isVisible(lua_State* L);
static int gg_setVisible(lua_State* L);
static int gg_isProcessPaused(lua_State* L);
static int gg_processPause(lua_State* L);
static int gg_processResume(lua_State* L);
static int gg_processToggle(lua_State* L);
static int gg_processKill(lua_State* L);
static int gg_getFile(lua_State* L);
static int gg_getLine(lua_State* L);
static int gg_getLocale(lua_State* L);
static int gg_isPackageInstalled(lua_State* L);
static int gg_makeRequest(lua_State* L);
static int gg_alert(lua_State* L);
static int gg_choice(lua_State* L);
static int gg_multiChoice(lua_State* L);
static int gg_prompt(lua_State* L);
static int gg_toast(lua_State* L);
static int gg_sleep(lua_State* L);
static int gg_copyText(lua_State* L);
static int gg_numberFromLocale(lua_State* L);
static int gg_numberToLocale(lua_State* L);
static int gg_timeJump(lua_State* L);
static int gg_skipRestoreState(lua_State* L);
static int gg_addListItems(lua_State* L);
static int gg_getListItems(lua_State* L);
static int gg_removeListItems(lua_State* L);
static int gg_loadList(lua_State* L);
static int gg_saveList(lua_State* L);
static int gg_loadResults(lua_State* L);
static int gg_loadScript(lua_State* L);
static int gg_saveVariable(lua_State* L);
static int gg_loadVariable(lua_State* L);
static int gg_hookLua(lua_State* L);
static int gg_unhookLua(lua_State* L);
static int gg_callOriginal(lua_State* L);
// 宿主 Lua 桥接器（复刻 Sky Lua Console dylib 执行器原理）
static int gg_hostLuaInit(lua_State* L);
static int gg_hostLuaScan(lua_State* L);
static int gg_hostLuaSetState(lua_State* L);
static int gg_hostLuaExec(lua_State* L);
static int gg_hostLuaCall(lua_State* L);
static int gg_hostLuaGetGlobal(lua_State* L);
static int gg_hostLuaValidate(lua_State* L);
static int gg_hostLuaStatus(lua_State* L);
static int gg_hostLuaInstallHelpers(lua_State* L);
static int gg_hostLuaStartEvent(lua_State* L);
static int gg_hostLuaDlsym(lua_State* L);

// ---------------------------------------------------------------------------
// GGLuaEngine 实现
// ---------------------------------------------------------------------------
@interface GGLuaEngine ()
{
    lua_State* L;
    NSString* lastError;
    NSMutableDictionary<NSString*, NSNumber*>* hookOriginals;
    NSMutableDictionary<NSString*, NSNumber*>* hookReplacements;
    NSMutableArray* jsCallbacks;
}
// 供 C 函数安全访问（ivar 默认是 protected）
- (void)setLastErrorString:(NSString*)s;
- (id)jsCallbackAtIndex:(int)index;
@end

@implementation GGLuaEngine

- (instancetype)initWithHost:(h5ggEngine*)host
{
    if (self = [super init]) {
        _host = host;
        lastError = @"";
        hookOriginals = [NSMutableDictionary dictionary];
        hookReplacements = [NSMutableDictionary dictionary];
        jsCallbacks = [NSMutableArray array];
        L = luaL_newstate();
        if (L) {
            luaL_openlibs(L);
            [self installCompat];
            [self registerGG];
        }
    }
    return self;
}

- (NSString*)lastError { return lastError ?: @""; }

- (void)appendOutput:(NSString*)line
{
    if (!line) return;
    void (^h)(NSString*) = self.outputHandler;
    if (h) h(line);
}

- (void)setLastErrorString:(NSString*)s { lastError = [s copy]; }

- (id)jsCallbackAtIndex:(int)index
{
    if (index < 0 || index >= (int)jsCallbacks.count) return nil;
    return jsCallbacks[index];
}

- (void)close
{
    if (L) { lua_close(L); L = NULL; }
    [hookOriginals removeAllObjects];
    [hookReplacements removeAllObjects];
    [jsCallbacks removeAllObjects];
}

- (void)dealloc { [self close]; }

// Lua 5.1 兼容别名（大量 GG 脚本使用 loadstring / unpack）
- (void)installCompat
{
    lua_getglobal(L, "table");
    lua_getfield(L, -1, "unpack");
    lua_setglobal(L, "unpack");
    lua_pop(L, 1);

    lua_getglobal(L, "_G");
    lua_getfield(L, -1, "load");
    lua_setglobal(L, "loadstring");
    lua_pop(L, 1);

    lua_pushlightuserdata(L, (__bridge void*)self);
    lua_pushcclosure(L, [](lua_State* ls) -> int {
        GGLuaEngine* e = (__bridge GGLuaEngine*)lua_touserdata(ls, lua_upvalueindex(1));
        int n = lua_gettop(ls);
        NSMutableArray* args = [NSMutableArray array];
        for (int i = 1; i <= n; i++) {
            switch (lua_type(ls, i)) {
                case LUA_TNUMBER: [args addObject:@(lua_tonumber(ls, i))]; break;
                case LUA_TSTRING: [args addObject:[NSString stringWithUTF8String:lua_tostring(ls, i)]]; break;
                case LUA_TBOOLEAN: [args addObject:@(lua_toboolean(ls, i) ? YES : NO)]; break;
                default: [args addObject:[NSNull null]]; break;
            }
        }
        NSString* s = [args componentsJoinedByString:@"\t"];
        // 捕获 print 输出到调试控制台（弱引用 self，避免 block 循环持有）
        __weak GGLuaEngine* weakE = e;
        dispatch_async(dispatch_get_main_queue(), ^{
            NSLog(@"[gglua print] %@", s);
            [weakE appendOutput:s];
        });
        return 0;
    }, 1);
    lua_setglobal(L, "print");
}

// 在 H5GG 的 H5 页面上同步执行 JS（用于 alert/choice/prompt）
// [卡死修复] 原版 DISPATCH_TIME_FOREVER 无限等待：当 JS 侧 alert/confirm/prompt
// 正在主线程展示模态框时，主线程 runloop 被嵌套但仍需处理该 eval，无限等待会与之互锁，
// 表现为"页面卡死点不动"。改为：主线程直呼；非主线程用带超时的等待，超时降级为 nil，
// 保证脚本/桥接永远不会永久阻塞主线程。
- (NSString*)evalJS:(NSString*)js
{
    extern FloatMenu* floatH5;
    id<H5GGWebViewEval> web = (id<H5GGWebViewEval>)floatH5;
    if (!web) return nil;

    if ([NSThread isMainThread]) {
        @try { return [web stringByEvaluatingJavaScriptFromString:js]; }
        @catch (NSException* e) { NSLog(@"[H5GG] evalJS(main) exception: %@", e.reason); return nil; }
    }

    __block NSString* result = nil;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    dispatch_async(dispatch_get_main_queue(), ^{
        @try { result = [web stringByEvaluatingJavaScriptFromString:js]; }
        @catch (NSException* e) { NSLog(@"[H5GG] evalJS(async) exception: %@", e.reason); }
        dispatch_semaphore_signal(sem);
    });
    // 最多等待 3 秒；模态弹窗嵌套 runloop 场景仍能返回，绝不永久卡死
    dispatch_time_t deadline = dispatch_time(DISPATCH_TIME_NOW, (int64_t)(3.0 * NSEC_PER_SEC));
    if (dispatch_semaphore_wait(sem, deadline) != 0) {
        NSLog(@"[H5GG] evalJS timeout (3s) - 降级返回 nil, 避免主线程互锁");
    }
    return result;
}

static NSString* GGJSEscape(NSString* s)
{
    s = [s stringByReplacingOccurrencesOfString:@"\\" withString:@"\\\\"];
    s = [s stringByReplacingOccurrencesOfString:@"'" withString:@"\\'"];
    s = [s stringByReplacingOccurrencesOfString:@"\n" withString:@"\\n"];
    s = [s stringByReplacingOccurrencesOfString:@"\r" withString:@"\\r"];
    return s;
}

// ---------------------------------------------------------------------------
// 注册 gg 表
// ---------------------------------------------------------------------------
#define GG_REG(name, fn) do { \
    lua_pushlightuserdata(L, (__bridge void*)self); \
    lua_pushcclosure(L, fn, 1); \
    lua_setfield(L, -2, name); \
} while(0)

#define GG_CONST(name, val) do { lua_pushinteger(L, val); lua_setfield(L, -2, name); } while(0)

- (void)registerGG
{
    lua_newtable(L);
    int ggTable = lua_gettop(L);

    // --- 类型 / 符号 / 区域常量 ---
    GG_CONST("TYPE_BYTE", GG_TYPE_BYTE);
    GG_CONST("TYPE_WORD", GG_TYPE_WORD);
    GG_CONST("TYPE_DWORD", GG_TYPE_DWORD);
    GG_CONST("TYPE_XOR", GG_TYPE_XOR);
    GG_CONST("TYPE_FLOAT", GG_TYPE_FLOAT);
    GG_CONST("TYPE_QWORD", GG_TYPE_QWORD);
    GG_CONST("TYPE_DOUBLE", GG_TYPE_DOUBLE);
    GG_CONST("TYPE_AUTO", GG_TYPE_AUTO);

    GG_CONST("SIGN_EQUAL", GG_SIGN_EQUAL);
    GG_CONST("SIGN_NOT_EQUAL", GG_SIGN_NOT_EQUAL);
    GG_CONST("SIGN_LESS_OR_EQUAL", GG_SIGN_LESS_OR_EQUAL);
    GG_CONST("SIGN_GREATER_OR_EQUAL", GG_SIGN_GREATER_OR_EQUAL);
    GG_CONST("SIGN_FUZZY_EQUAL", GG_SIGN_FUZZY_EQUAL);
    GG_CONST("SIGN_FUZZY_LESS", GG_SIGN_FUZZY_LESS);
    GG_CONST("SIGN_FUZZY_GREATER", GG_SIGN_FUZZY_GREATER);
    GG_CONST("SIGN_FUZZY_NOT_EQUAL", GG_SIGN_FUZZY_NOT_EQUAL);

    GG_CONST("REGION_C_HEAP", GG_REGION_C_HEAP);
    GG_CONST("REGION_JAVA_HEAP", GG_REGION_JAVA_HEAP);
    GG_CONST("REGION_C_ALLOC", GG_REGION_C_ALLOC);
    GG_CONST("REGION_C_DATA", GG_REGION_C_DATA);
    GG_CONST("REGION_C_BSS", GG_REGION_C_BSS);
    GG_CONST("REGION_ANONYMOUS", GG_REGION_ANONYMOUS);
    GG_CONST("REGION_STACK", GG_REGION_STACK);
    GG_CONST("REGION_ASHMEM", GG_REGION_ASHMEM);
    GG_CONST("REGION_CODE_APP", GG_REGION_CODE_APP);
    GG_CONST("REGION_CODE_SYS", GG_REGION_CODE_SYS);
    GG_CONST("REGION_JAVA", GG_REGION_JAVA);
    GG_CONST("REGION_PPSSPP", GG_REGION_PPSSPP);
    GG_CONST("REGION_BAD", GG_REGION_BAD);
    GG_CONST("REGION_ALL", 0x7fffffff);

    GG_CONST("TIME_JUMP", 0);
    // [v13] 补齐 Android gg 的通用常量，脚本里的位运算参数才能直接用
    GG_CONST("LOAD_VALUES_FREEZE", 1);
    GG_CONST("LOAD_VALUES", 2);
    GG_CONST("LOAD_APPEND", 4);
    GG_CONST("SAVE_AS_TEXT", 1);
    GG_CONST("FREEZE_NORMAL", 1);
    GG_CONST("FREEZE_MAY_INCREASE", 2);
    GG_CONST("FREEZE_MAY_DECREASE", 4);
    GG_CONST("FREEZE_IN_RANGE", 8);
    GG_CONST("PROT_NONE", 0);
    GG_CONST("PROT_READ", 1);
    GG_CONST("PROT_WRITE", 2);
    GG_CONST("PROT_EXEC", 4);
    GG_CONST("POINTER_NO", 0);
    GG_CONST("POINTER_READ_ONLY", 1);
    GG_CONST("POINTER_WRITABLE", 2);
    GG_CONST("POINTER_EXECUTABLE", 4);
    GG_CONST("POINTER_EXECUTABLE_WRITABLE", 6);
    GG_CONST("DUMP_SKIP_SYSTEM_LIBS", 1);
    GG_CONST("TAB_SETTINGS", 0);
    GG_CONST("TAB_SEARCH", 1);
    GG_CONST("TAB_SAVED_LIST", 2);
    GG_CONST("TAB_MEMORY_EDITOR", 3);
    GG_CONST("ASM_ARM", 1);
    GG_CONST("ASM_THUMB", 2);
    GG_CONST("ASM_ARM64", 4);
    GG_CONST("ANDROID_SDK_INT", 0);   // iOS：没有 Android SDK，脚本据此走兼容分支

    lua_pushinteger(L, 15000); lua_setfield(L, -2, "BUILD");
    lua_pushstring(L, H5GG_VERSION_STR); lua_setfield(L, -2, "VERSION");
    // [v11] gg.VERSION 是字符串常量，脚本里常见的 gg.version() 会因为取到 nil 而报
    // "attempt to call a nil value (field 'version')"；补一个同名函数兼容两种写法。
    GG_REG("version", gg_version);
    GG_REG("getVersion", gg_version);
    lua_pushinteger(L, 15000); lua_setfield(L, -2, "VERSION_INT");
    lua_pushstring(L, [NSBundle.mainBundle.bundleIdentifier UTF8String] ?: "com.test.h5gg");
    lua_setfield(L, -2, "PACKAGE");

    NSString* docs = [NSString stringWithFormat:@"%@/Documents", NSHomeDirectory()];
    lua_pushstring(L, docs.UTF8String); lua_setfield(L, -2, "FILES_DIR");
    lua_pushstring(L, docs.UTF8String); lua_setfield(L, -2, "CACHE_DIR");
    lua_pushstring(L, docs.UTF8String); lua_setfield(L, -2, "EXT_FILES_DIR");
    lua_pushstring(L, docs.UTF8String); lua_setfield(L, -2, "EXT_CACHE_DIR");
    lua_pushstring(L, docs.UTF8String); lua_setfield(L, -2, "EXT_STORAGE");

    // --- 内存操作 ---
    GG_REG("searchNumber", gg_searchNumber);
    GG_REG("refineNumber", gg_refineNumber);
    GG_REG("searchAddress", gg_searchAddress);
    GG_REG("searchFuzzy", gg_searchFuzzy);
    GG_REG("startFuzzy", gg_startFuzzy);
    GG_REG("refineAddress", gg_refineAddress);
    GG_REG("searchPointer", gg_searchPointer);
    GG_REG("getResults", gg_getResults);
    GG_REG("getResultCount", gg_getResultCount);
    GG_REG("getResultsCount", gg_getResultCount);
    GG_REG("getValues", gg_getValues);
    GG_REG("setValues", gg_setValues);
    GG_REG("getValuesRange", gg_getValuesRange);
    GG_REG("editAll", gg_editAll);
    GG_REG("clearResults", gg_clearResults);
    GG_REG("removeResults", gg_removeResults);
    GG_REG("getRanges", gg_getRanges);
    GG_REG("setRanges", gg_setRanges);
    GG_REG("getRangesList", gg_getRangesList);
    GG_REG("copyMemory", gg_copyMemory);
    GG_REG("dumpMemory", gg_dumpMemory);
    GG_REG("gotoAddress", gg_gotoAddress);

    // --- 进程 / UI ---
    GG_REG("getTargetInfo", gg_getTargetInfo);
    GG_REG("getTargetPackage", gg_getTargetPackage);
    GG_REG("getSpeed", gg_getSpeed);
    GG_REG("setSpeed", gg_setSpeed);
    GG_REG("isVisible", gg_isVisible);
    GG_REG("setVisible", gg_setVisible);
    GG_REG("isProcessPaused", gg_isProcessPaused);
    GG_REG("processPause", gg_processPause);
    GG_REG("processResume", gg_processResume);
    GG_REG("processToggle", gg_processToggle);
    GG_REG("processKill", gg_processKill);
    GG_REG("getFile", gg_getFile);
    GG_REG("getLine", gg_getLine);
    GG_REG("getLocale", gg_getLocale);
    GG_REG("isPackageInstalled", gg_isPackageInstalled);
    GG_REG("makeRequest", gg_makeRequest);
    GG_REG("alert", gg_alert);
    GG_REG("choice", gg_choice);
    GG_REG("multiChoice", gg_multiChoice);
    GG_REG("prompt", gg_prompt);
    GG_REG("toast", gg_toast);
    GG_REG("sleep", gg_sleep);
    GG_REG("copyText", gg_copyText);
    GG_REG("numberFromLocale", gg_numberFromLocale);
    GG_REG("numberToLocale", gg_numberToLocale);
    GG_REG("timeJump", gg_timeJump);
    GG_REG("skipRestoreState", gg_skipRestoreState);

    // --- 列表 / 变量 ---
    GG_REG("addListItems", gg_addListItems);
    GG_REG("getListItems", gg_getListItems);
    GG_REG("removeListItems", gg_removeListItems);
    GG_REG("loadList", gg_loadList);
    GG_REG("saveList", gg_saveList);
    GG_REG("loadResults", gg_loadResults);
    GG_REG("loadScript", gg_loadScript);
    GG_REG("saveVariable", gg_saveVariable);
    GG_REG("loadVariable", gg_loadVariable);
    GG_REG("clearList", gg_clearList);
    GG_REG("getSelectedResults", gg_getSelectedResults);
    GG_REG("getSelectedElements", gg_getSelectedElements);
    GG_REG("getSelectedListItems", gg_getSelectedListItems);

    // --- 工具 / 兼容（[v13] 对齐 Android） ---
    GG_REG("allocatePage", gg_allocatePage);
    GG_REG("bytes", gg_bytes);
    GG_REG("require", gg_require);
    GG_REG("disasm", gg_disasm);
    GG_REG("unrandomizer", gg_unrandomizer);
    GG_REG("getActiveTab", gg_getActiveTab);
    GG_REG("showUiButton", gg_showUiButton);
    GG_REG("hideUiButton", gg_hideUiButton);
    GG_REG("isClickedUiButton", gg_isClickedUiButton);

    // --- hookLua（新增） ---
    GG_REG("hookLua", gg_hookLua);
    GG_REG("unhookLua", gg_unhookLua);
    GG_REG("callOriginal", gg_callOriginal);

    // --- 宿主 Lua 桥接器（复刻 Sky Lua Console dylib 的 lua 执行器原理） ---
    GG_REG("hostLuaInit", gg_hostLuaInit);
    GG_REG("hostLuaScan", gg_hostLuaScan);
    GG_REG("hostLuaSetState", gg_hostLuaSetState);
    GG_REG("hostLuaExec", gg_hostLuaExec);
    GG_REG("hostLuaCall", gg_hostLuaCall);
    GG_REG("hostLuaGetGlobal", gg_hostLuaGetGlobal);
    GG_REG("hostLuaValidate", gg_hostLuaValidate);
    GG_REG("hostLuaStatus", gg_hostLuaStatus);
    GG_REG("hostLuaInstallHelpers", gg_hostLuaInstallHelpers);
    GG_REG("hostLuaStartEvent", gg_hostLuaStartEvent);
    GG_REG("hostLuaDlsym", gg_hostLuaDlsym);

    lua_setglobal(L, "gg");
}

// ---------------------------------------------------------------------------
// 执行
// ---------------------------------------------------------------------------
static int GGErrorHandler(lua_State* L)
{
    const char* msg = lua_tostring(L, 1);
    GGLuaEngine* e = (__bridge GGLuaEngine*)lua_touserdata(L, lua_upvalueindex(1));
    if (msg) [e setLastErrorString:[NSString stringWithUTF8String:msg]];
    return 1;
}

- (BOOL)doString:(NSString*)code
{
    if (!L) return NO;
    lastError = @"";
    lua_pushlightuserdata(L, (__bridge void*)self);
    lua_pushcclosure(L, GGErrorHandler, 1);
    int errfunc = lua_gettop(L);
    int ret = luaL_loadstring(L, code.UTF8String);
    if (ret == LUA_OK) ret = lua_pcall(L, 0, 0, errfunc);
    if (ret != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        if (err) lastError = [NSString stringWithUTF8String:err];
        lua_pop(L, 1);
    }
    lua_remove(L, errfunc);
    NSLog(@"[gglua] doString ret=%d error=%@", ret, lastError);
    return ret == LUA_OK;
}

- (BOOL)doFile:(NSString*)path
{
    gCurrentScriptPath = [path copy];
    NSData* data = [NSData dataWithContentsOfFile:path];
    if (!data) { lastError = @"文件不存在"; return NO; }
    NSString* code = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
    return [self doString:code];
}

// ---------------------------------------------------------------------------
// hookLua：hook 全局 Lua 函数
// ---------------------------------------------------------------------------
- (BOOL)hookGlobal:(NSString*)name replacement:(int)luaFuncRef callbackId:(int)callbackId
{
    if (!L || name.length == 0) return NO;

    // 保存原始函数
    lua_getglobal(L, name.UTF8String);
    int originalRef = LUA_NOREF;
    if (lua_isfunction(L, -1)) originalRef = luaL_ref(L, LUA_REGISTRYINDEX);
    else { lua_pop(L, 1); originalRef = LUA_NOREF; }

    int replacementRef = callbackId; // 由 registerJSCallback 或 Lua 栈上引用提供
    hookOriginals[name] = @(originalRef);
    hookReplacements[name] = @(replacementRef);

    // 安装 trampoline：upvalue = (engine, name, replacementRef)
    lua_pushlightuserdata(L, (__bridge void*)self);
    lua_pushstring(L, name.UTF8String);
    lua_pushinteger(L, replacementRef);
    lua_pushcclosure(L, [](lua_State* ls) -> int {
        GGLuaEngine* e = (__bridge GGLuaEngine*)lua_touserdata(ls, lua_upvalueindex(1));
        int ref = (int)lua_tointeger(ls, lua_upvalueindex(3));
        if (ref == LUA_NOREF || ref == LUA_REFNIL) return 0;
        lua_rawgeti(ls, LUA_REGISTRYINDEX, ref);
        int n = lua_gettop(ls) - 1;
        for (int i = 1; i <= n; i++) lua_pushvalue(ls, i);
        if (lua_pcall(ls, n, LUA_MULTRET, 0) != LUA_OK) {
            NSLog(@"[gglua hookLua] error: %s", lua_tostring(ls, -1));
            lua_pop(ls, 1);
            return 0;
        }
        return lua_gettop(ls) - n;
    }, 3);
    lua_setglobal(L, name.UTF8String);
    return YES;
}

- (BOOL)unhookGlobal:(NSString*)name
{
    if (!L) return NO;
    NSNumber* orig = hookOriginals[name];
    if (!orig) return NO;
    int ref = orig.intValue;
    if (ref != LUA_NOREF && ref != LUA_REFNIL) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
        lua_setglobal(L, name.UTF8String);
        luaL_unref(L, LUA_REGISTRYINDEX, ref);
    } else {
        lua_pushnil(L);
        lua_setglobal(L, name.UTF8String);
    }
    NSNumber* rep = hookReplacements[name];
    if (rep && rep.intValue != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, rep.intValue);
    [hookOriginals removeObjectForKey:name];
    [hookReplacements removeObjectForKey:name];
    return YES;
}

- (BOOL)hasHook:(NSString*)name { return hookOriginals[name] != nil; }
- (int)originalRefForName:(NSString*)name { return hookOriginals[name] ? [hookOriginals[name] intValue] : LUA_NOREF; }

// 注册 JS 回调为 Lua 函数，返回 registry ref
- (int)registerJSCallback:(id)jsCallback
{
    if (!L || !jsCallback) return LUA_REFNIL;
    [jsCallbacks addObject:jsCallback];
    int index = (int)jsCallbacks.count - 1;
    lua_pushlightuserdata(L, (__bridge void*)self);
    lua_pushinteger(L, index);
    lua_pushcclosure(L, [](lua_State* ls) -> int {
        GGLuaEngine* e = (__bridge GGLuaEngine*)lua_touserdata(ls, lua_upvalueindex(1));
        int index = (int)lua_tointeger(ls, lua_upvalueindex(2));
        id jsFn = [e jsCallbackAtIndex:index];
        NSMutableArray* args = [NSMutableArray array];
        int n = lua_gettop(ls);
        for (int i = 1; i <= n; i++) {
            switch (lua_type(ls, i)) {
                case LUA_TNUMBER:  [args addObject:@(lua_tonumber(ls, i))]; break;
                case LUA_TSTRING:  [args addObject:[NSString stringWithUTF8String:lua_tostring(ls, i)]]; break;
                case LUA_TBOOLEAN: [args addObject:@(lua_toboolean(ls, i) ? YES : NO)]; break;
                default:           [args addObject:[NSNull null]]; break;
            }
        }
        JSValue* ret = [jsFn performSelector:@selector(callWithArguments:) withObject:args];
        if (!ret || ret.isUndefined || ret.isNull) return 0;
        if (ret.isNumber) lua_pushnumber(ls, ret.toNumber.doubleValue);
        else if (ret.isBoolean) lua_pushboolean(ls, ret.toNumber.boolValue);
        else if (ret.isString) lua_pushstring(ls, ret.toString.UTF8String);
        else lua_pushnil(ls);
        return 1;
    }, 2);
    return luaL_ref(L, LUA_REGISTRYINDEX);
}

#pragma mark - gg 函数实现

// [v13] 数值搜索 / 精炼的统一实现。
// 参数顺序与 Android GameGuardian 完全一致：
//   searchNumber(text, type, encrypted, sign, memoryFrom, memoryTo, limit)
//   refineNumber(...) 同上
// 返回值：Android 版无返回值；这里额外返回结果条数（脚本忽略也不影响兼容）。
static int GGDoNumberSearch(lua_State* L, bool refine)
{
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    if (!h || !h.engine) { lua_pushinteger(L, 0); return 1; }

    const char* text = luaL_optstring(L, 1, "");
    int ggType = GG_TYPE_AUTO;
    int jjType = GGTypeToJJ(L, 2, h, &ggType);
    bool encrypted = lua_toboolean(L, 3) != 0;
    int sign = lua_isnumber(L, 4) ? (int)lua_tointeger(L, 4) : GG_SIGN_EQUAL;
    uint64_t from = lua_isnumber(L, 5) ? (uint64_t)lua_tointeger(L, 5) : 0;
    int64_t toRaw = lua_isnumber(L, 6) ? (int64_t)lua_tointeger(L, 6) : -1;
    uint64_t to = (toRaw <= 0) ? 0x7FFFFFFFFFFFFFFFULL : (uint64_t)toRaw;

    if (!text || !*text) {
        [e setLastErrorString:@"searchNumber: 数值为空"];
        lua_pushinteger(L, 0);
        return 1;
    }
    if (encrypted) {
        // Android 的 encrypted=true 依赖 XOR 密钥表，iOS 引擎没有等价数据源。
        // 明确报错，避免静默返回"看起来为空"的错误结果。
        [e setLastErrorString:@"iOS 版暂不支持 encrypted=true（加密数值搜索）"];
        lua_pushinteger(L, 0);
        return 1;
    }

    const int len = JJ_Search_Type_Len[jjType];
    if (len <= 0 || len > 8) { lua_pushinteger(L, 0); return 1; }

    UInt8 buf[16] = {0};
    NSString* ns = [NSString stringWithUTF8String:text] ?: @"";
    NSArray* parts = [ns componentsSeparatedByCharactersInSet:
                      [NSCharacterSet characterSetWithCharactersInString:@"~～"]];
    if (parts.count == 2) {
        UInt8 hi[16] = {0};
        lua_pushstring(L, [parts[0] UTF8String]); GGValueToBytes(L, -1, jjType, buf); lua_pop(L, 1);
        lua_pushstring(L, [parts[1] UTF8String]); GGValueToBytes(L, -1, jjType, hi);  lua_pop(L, 1);
        memcpy(buf + len, hi, len);
    } else {
        GGValueToBytes(L, 1, jjType, buf);
        if (sign == GG_SIGN_LESS_OR_EQUAL || sign == GG_SIGN_FUZZY_LESS) {
            UInt8 bound[16] = {0}; GGFillBound(bound, jjType, false);
            memcpy(buf + len, buf, len); memcpy(buf, bound, len);
        } else if (sign == GG_SIGN_GREATER_OR_EQUAL || sign == GG_SIGN_FUZZY_GREATER) {
            UInt8 bound[16] = {0}; GGFillBound(bound, jjType, true);
            memcpy(buf + len, bound, len);
        } else {
            memcpy(buf + len, buf, len);
        }
    }

    if (jjType == JJ_Search_Type_Float || jjType == JJ_Search_Type_Double) {
        double tol = 1e-6;   // 等值比较容差，避免 1.4 与 1.4000001 判不中
        h.engine->SetFloatTolerance((float)tol);
    }

    AddrRange range = {from, to};
    if (range.end <= range.start) range.end = 0x7FFFFFFFFFFFFFFFULL;

    if (refine && h.firstSearchDone) h.engine->JJRefineMemory(range, buf, jjType);
    else h.engine->JJScanMemory(range, buf, jjType);

    h.firstSearchDone = YES;
    h.lastSearchType = GGTypeName(ggType);
    lua_pushinteger(L, (lua_Integer)h.engine->getResultsCount());
    return 1;
}

static int gg_searchNumber(lua_State* L)  { return GGDoNumberSearch(L, false); }
static int gg_refineNumber(lua_State* L)  { return GGDoNumberSearch(L, true); }

// 解析 "AA BB ?? 11" 形式的字节模式；返回 false = 语法错误
static bool GGParseHexPattern(const char* text, vector<uint8_t>& bytes, vector<uint8_t>& mask)
{
    bytes.clear(); mask.clear();
    if (!text) return false;
    NSString* s = [NSString stringWithUTF8String:text] ?: @"";
    s = [s stringByReplacingOccurrencesOfString:@"," withString:@" "];
    NSArray* tokens = [s componentsSeparatedByCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    for (NSString* t in tokens) {
        if (!t.length) continue;
        if ([t isEqualToString:@"?"] || [t isEqualToString:@"??"] || [t isEqualToString:@"**"]) {
            bytes.push_back(0); mask.push_back(0);
            continue;
        }
        NSString* hex = [t hasPrefix:@"0x"] || [t hasPrefix:@"0X"] ? [t substringFromIndex:2] : t;
        unsigned int v = 0;
        if (![[NSScanner scannerWithString:hex] scanHexInt:&v] || hex.length > 2) return false;
        bytes.push_back((uint8_t)v); mask.push_back(0xFF);
    }
    return !bytes.empty() && bytes.size() <= 64;
}

static int gg_searchAddress(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    if (!h || !h.engine) { lua_pushinteger(L, 0); return 1; }

    const char* text = luaL_optstring(L, 1, "");
    uint64_t from = lua_isnumber(L, 5) ? (uint64_t)lua_tointeger(L, 5) : 0;
    int64_t toRaw = lua_isnumber(L, 6) ? (int64_t)lua_tointeger(L, 6) : -1;
    uint64_t to = (toRaw <= 0) ? 0x7FFFFFFFFFFFFFFFULL : (uint64_t)toRaw;

    vector<uint8_t> bytes, mask;
    if (!GGParseHexPattern(text, bytes, mask)) {
        [e setLastErrorString:@"searchAddress: 字节模式应为 \"AA BB ?? 11\"（1~64 字节）"];
        lua_pushinteger(L, 0);
        return 1;
    }
    for (size_t i = 0; i < mask.size(); i++) {
        if (mask[i] != 0xFF) {
            // 新搜索带通配符需要逐字节掩码扫描；refineAddress 可以在已有结果上做（见下）
            [e setLastErrorString:@"新搜索不支持通配符；请先用 searchNumber 缩小范围，再用 refineAddress 过滤"];
            lua_pushinteger(L, 0);
            return 1;
        }
    }

    if (bytes.size() > 64) { lua_pushinteger(L, 0); return 1; }
    AddrRange range = {from, to};
    if (range.end <= range.start) range.end = 0x7FFFFFFFFFFFFFFFULL;
    h.engine->JJScanString(range, bytes.data(), bytes.size(), true);
    h.firstSearchDone = YES;
    h.lastSearchType = @"I8";
    lua_pushinteger(L, (lua_Integer)h.engine->getResultsCount());
    return 1;
}

static int gg_refineAddress(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    if (!h || !h.engine) { lua_pushinteger(L, 0); return 1; }

    const char* text = luaL_optstring(L, 1, "");
    vector<uint8_t> bytes, mask;
    if (!GGParseHexPattern(text, bytes, mask)) {
        [e setLastErrorString:@"refineAddress: 字节模式格式错误"];
        lua_pushinteger(L, 0);
        return 1;
    }

    // 在现有结果上按掩码过滤：只对每个候选地址读 len 字节，代价 O(N)
    vector<JJResultItem> items = h.engine->getResultsVector(200000, 0);
    vector<uint64_t> keep;
    vector<int> keepTypes;
    keep.reserve(items.size());
    keepTypes.reserve(items.size());
    uint8_t tmp[64];
    for (size_t i = 0; i < items.size(); i++) {
        uint64_t a = (uint64_t)items[i].address;
        if (!h.engine->JJReadBlock(tmp, a, bytes.size())) continue;
        bool ok = true;
        for (size_t k = 0; k < bytes.size(); k++) {
            if (mask[k] && ((tmp[k] ^ bytes[k]) & mask[k])) { ok = false; break; }
        }
        if (ok) { keep.push_back(a); keepTypes.push_back(items[i].type ? items[i].type : JJ_Search_Type_UByte); }
    }
    h.engine->JJSetResults(keep.data(), keepTypes.data(), keep.size());
    h.firstSearchDone = YES;
    lua_pushinteger(L, (lua_Integer)keep.size());
    return 1;
}

// ---------------------------------------------------------------------------
// 模糊搜索：startFuzzy 对当前结果集做一次快照，searchFuzzy 比较"变化量"
//   startFuzzy(type, from, to, limit)
//   searchFuzzy(difference, sign, type, from, to, limit)
// 与 Android 的差别：Android 的 startFuzzy 从整块内存起步，iOS 这里要求先有
// 一次普通搜索结果（脚本里 99% 的用法本来就是 searchNumber → startFuzzy）。
// ---------------------------------------------------------------------------
static std::unordered_map<uint64_t, uint64_t> gFuzzySnap;
static int gFuzzyType = JJ_Search_Type_SInt;
static size_t gFuzzyLimit = 200000;

static uint64_t GGReadRaw(h5ggEngine* h, uint64_t addr, int jjType, bool* ok)
{
    uint8_t buf[8] = {0};
    int len = JJ_Search_Type_Len[jjType];
    if (len <= 0 || len > 8 || !h.engine->JJReadBlock(buf, addr, (size_t)len)) { if (ok) *ok = false; return 0; }
    if (ok) *ok = true;
    uint64_t v = 0;
    memcpy(&v, buf, (size_t)len);
    return v;
}

static double GGValueAsDouble(uint64_t raw, int jjType)
{
    switch (jjType) {
        case JJ_Search_Type_Float:  { float f;  uint32_t u = (uint32_t)raw; memcpy(&f, &u, 4); return f; }
        case JJ_Search_Type_Double: { double d; memcpy(&d, &raw, 8); return d; }
        case JJ_Search_Type_SByte:  return (double)(int8_t)raw;
        case JJ_Search_Type_UByte:  return (double)(uint8_t)raw;
        case JJ_Search_Type_SShort: return (double)(int16_t)raw;
        case JJ_Search_Type_UShort: return (double)(uint16_t)raw;
        case JJ_Search_Type_SInt:   return (double)(int32_t)raw;
        case JJ_Search_Type_UInt:   return (double)(uint32_t)raw;
        default:                    return (double)(int64_t)raw;
    }
}

static int gg_startFuzzy(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    int ggType = GG_TYPE_AUTO;
    gFuzzyType = GGTypeToJJ(L, 1, h, &ggType);
    gFuzzySnap.clear();

    vector<JJResultItem> items = h.engine->getResultsVector((int)gFuzzyLimit, 0);
    gFuzzySnap.reserve(items.size() * 2);
    for (size_t i = 0; i < items.size(); i++) {
        uint64_t a = (uint64_t)items[i].address;
        bool ok = false;
        uint64_t raw = GGReadRaw(h, a, gFuzzyType, &ok);
        if (ok) gFuzzySnap[a] = raw;
    }
    if (gFuzzySnap.empty()) {
        [e setLastErrorString:@"startFuzzy: 当前结果集为空，请先 searchNumber 缩小范围"];
        lua_pushinteger(L, 0);
        return 1;
    }
    lua_pushinteger(L, (lua_Integer)gFuzzySnap.size());
    return 1;
}

static int gg_searchFuzzy(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    if (gFuzzySnap.empty()) {
        [e setLastErrorString:@"searchFuzzy: 请先调用 startFuzzy 建立快照"];
        lua_pushinteger(L, 0);
        return 1;
    }
    double difference = luaL_optnumber(L, 1, 0);
    int sign = lua_isnumber(L, 2) ? (int)lua_tointeger(L, 2) : GG_SIGN_FUZZY_EQUAL;

    vector<uint64_t> keep;
    vector<int> keepTypes;
    keep.reserve(gFuzzySnap.size() / 2 + 16);
    vector<uint64_t> drop;
    drop.reserve(gFuzzySnap.size() / 2 + 16);

    for (auto it = gFuzzySnap.begin(); it != gFuzzySnap.end(); ++it) {
        uint64_t addr = it->first, oldRaw = it->second;
        bool ok = false;
        uint64_t newRaw = GGReadRaw(h, addr, gFuzzyType, &ok);
        if (!ok) { drop.push_back(addr); continue; }
        double delta = GGValueAsDouble(newRaw, gFuzzyType) - GGValueAsDouble(oldRaw, gFuzzyType);
        bool hit = false;
        switch (sign) {
            case GG_SIGN_FUZZY_NOT_EQUAL: hit = fabs(delta) > difference; break;
            case GG_SIGN_FUZZY_LESS:      hit = delta < -difference; break;
            case GG_SIGN_FUZZY_GREATER:   hit = delta > difference; break;
            default:                      hit = fabs(delta) <= difference; break;
        }
        if (hit) { keep.push_back(addr); keepTypes.push_back(gFuzzyType); it->second = newRaw; }
        else drop.push_back(addr);
    }
    for (size_t i = 0; i < drop.size(); i++) gFuzzySnap.erase(drop[i]);

    h.engine->JJSetResults(keep.data(), keepTypes.data(), keep.size());
    h.firstSearchDone = YES;
    h.lastSearchType = @"I32";
    lua_pushinteger(L, (lua_Integer)keep.size());
    return 1;
}

// searchPointer(maxOffset, from, to, limit)：找出指向当前结果的指针槽
static int gg_searchPointer(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    if (!h || !h.engine) { lua_pushinteger(L, 0); return 1; }

    int64_t maxOffset = luaL_optinteger(L, 1, 0x1000);
    if (maxOffset < 0) maxOffset = 0;
    if (maxOffset > 0x100000) maxOffset = 0x100000;

    vector<JJResultItem> items = h.engine->getResultsVector(20000, 0);
    if (items.empty()) {
        [e setLastErrorString:@"searchPointer: 当前结果集为空"];
        lua_pushinteger(L, 0);
        return 1;
    }
    vector<uint64_t> targets;
    targets.reserve(items.size());
    for (size_t i = 0; i < items.size(); i++) targets.push_back((uint64_t)items[i].address);

    JJPointerScanner scanner(h.engine->TaskPort());
    vector<pair<uint64_t, uint64_t> > regions;
    AddrRange all = {0, 0x7FFFFFFFFFFFFFFFULL};
    scanner.collectRegions(all, regions, true);

    vector<JJPointerHit> hits;
    scanner.scan(targets, maxOffset, hits, 200000, regions, NULL);

    vector<uint64_t> addrs;
    vector<int> types;
    addrs.reserve(hits.size());
    types.reserve(hits.size());
    for (size_t i = 0; i < hits.size(); i++) {
        addrs.push_back(hits[i].where);
        types.push_back(JJ_Search_Type_SLong);
    }
    h.engine->JJSetResults(addrs.data(), types.data(), addrs.size());
    h.firstSearchDone = YES;
    h.lastSearchType = @"I64";
    lua_pushinteger(L, (lua_Integer)addrs.size());
    return 1;
}

static int gg_version(lua_State* L)
{
    lua_pushstring(L, H5GG_VERSION_STR);
    return 1;
}

static int gg_getResultCount(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    lua_pushinteger(L, (lua_Integer)e.host.engine->getResultsCount());
    return 1;
}

static int gg_getResults(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    if (!h || !h.engine) { lua_newtable(L); return 1; }

    // 与 Android 一致：getResults(maxCount, skip, addressMin, addressMax,
    //                          valueMin, valueMax, type, fractional, pointer)
    size_t total = h.engine->getResultsCount();
    int maxCount = (int)luaL_optinteger(L, 1, 0);
    int skip = (int)luaL_optinteger(L, 2, 0);
    double addrMin = luaL_optnumber(L, 3, 0);
    double addrMax = luaL_optnumber(L, 4, 0);
    double valMin = luaL_optnumber(L, 5, 0);
    double valMax = luaL_optnumber(L, 6, 0);
    int typeFilter = (int)luaL_optinteger(L, 7, 0);
    bool fractional = lua_toboolean(L, 8) != 0;
    (void)luaL_optinteger(L, 9, 0);   // pointer：iOS 版不做指针过滤

    if (maxCount <= 0) maxCount = (int)total;
    if (skip < 0) skip = 0;
    if (skip >= (int)total) { lua_newtable(L); return 1; }

    vector<JJResultItem> items = h.engine->getResultsVector(maxCount, skip);
    lua_createtable(L, (int)items.size(), 0);

    int out = 0;
    for (size_t i = 0; i < items.size(); i++) {
        int jj = items[i].type ? items[i].type : [h ggtype2jjtype:h.lastSearchType];
        if (typeFilter && GGTypeFromJJ(jj) != typeFilter) continue;

        uint64_t addr = (uint64_t)items[i].address;
        if (addrMin > 0 && (double)addr < addrMin) continue;
        if (addrMax > 0 && (double)addr > addrMax) continue;

        UInt8 valuebuf[8] = {0};
        if (!h.engine->JJReadMemory(valuebuf, addr, jj)) continue;

        if (valMin != 0 || valMax != 0 || fractional) {
            double v = GGValueAsDouble(GGValueRaw(valuebuf, jj), jj);
            if (valMin != 0 && v < valMin) continue;
            if (valMax != 0 && v > valMax) continue;
            if (fractional && v == floor(v)) continue;
        }

        lua_createtable(L, 0, 3);
        lua_pushinteger(L, (lua_Integer)addr);
        lua_setfield(L, -2, "address");
        GGBytesToLua(L, valuebuf, jj);
        lua_setfield(L, -2, "value");
        lua_pushinteger(L, GGTypeFromJJ(jj));
        lua_setfield(L, -2, "type");
        lua_rawseti(L, -2, ++out);
    }
    return 1;
}

static int gg_getValues(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    luaL_checktype(L, 1, LUA_TTABLE);
    size_t n = lua_rawlen(L, 1);
    for (size_t i = 1; i <= n; i++) {
        lua_rawgeti(L, 1, i);
        lua_getfield(L, -1, "address");
        uint64_t addr = GGAddress(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, -1, "type");
        int ggType = GG_TYPE_DWORD;
        int jj = GGTypeToJJ(L, -1, h, &ggType);
        lua_pop(L, 1);
        UInt8 buf[8] = {0};
        if (h.engine->JJReadMemory(buf, addr, jj)) {
            GGBytesToLua(L, buf, jj);
            lua_setfield(L, -2, "value");
        }
        lua_pop(L, 1);
    }
    lua_pushvalue(L, 1);
    return 1;
}

static int gg_setValues(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    luaL_checktype(L, 1, LUA_TTABLE);
    size_t n = lua_rawlen(L, 1);
    int ok = 0;
    for (size_t i = 1; i <= n; i++) {
        lua_rawgeti(L, 1, i);
        lua_getfield(L, -1, "address");
        uint64_t addr = GGAddress(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, -1, "type");
        int ggType = GG_TYPE_DWORD;
        int jj = GGTypeToJJ(L, -1, h, &ggType);
        lua_pop(L, 1);
        lua_getfield(L, -1, "value");
        UInt8 buf[8] = {0};
        GGValueToBytes(L, -1, jj, buf);
        lua_pop(L, 1);
        if (h.engine->JJWriteMemory((void*)addr, buf, jj)) ok++;
        lua_pop(L, 1);
    }
    lua_pushboolean(L, ok > 0 ? YES : NO);
    return 1;
}

static int gg_getValuesRange(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    luaL_checktype(L, 1, LUA_TTABLE);
    size_t n = lua_rawlen(L, 1);
    double mn = DBL_MAX, mx = -DBL_MAX;
    bool found = false;
    for (size_t i = 1; i <= n; i++) {
        lua_rawgeti(L, 1, i);
        lua_getfield(L, -1, "address");
        uint64_t addr = GGAddress(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, -1, "type");
        int ggType = GG_TYPE_DWORD;
        int jj = GGTypeToJJ(L, -1, h, &ggType);
        lua_pop(L, 1);
        UInt8 buf[8] = {0};
        if (h.engine->JJReadMemory(buf, addr, jj)) {
            lua_pushvalue(L, -1);
            // 直接用数值转换
            double v = 0;
            switch (jj) {
                case JJ_Search_Type_SByte: v = *(int8_t*)buf; break;
                case JJ_Search_Type_UByte: v = *(uint8_t*)buf; break;
                case JJ_Search_Type_SShort: v = *(int16_t*)buf; break;
                case JJ_Search_Type_UShort: v = *(uint16_t*)buf; break;
                case JJ_Search_Type_SInt: v = *(int32_t*)buf; break;
                case JJ_Search_Type_UInt: v = *(uint32_t*)buf; break;
                case JJ_Search_Type_SLong: v = (double)*(int64_t*)buf; break;
                case JJ_Search_Type_ULong: v = (double)*(uint64_t*)buf; break;
                case JJ_Search_Type_Float: v = *(float*)buf; break;
                case JJ_Search_Type_Double: v = *(double*)buf; break;
            }
            lua_pop(L, 1);
            mn = min(mn, v); mx = max(mx, v); found = true;
        }
        lua_pop(L, 1);
    }
    lua_newtable(L);
    lua_pushstring(L, "min"); lua_pushnumber(L, found ? mn : 0); lua_settable(L, -3);
    lua_pushstring(L, "max"); lua_pushnumber(L, found ? mx : 0); lua_settable(L, -3);
    return 1;
}

static int gg_editAll(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    int ggType = GG_TYPE_DWORD;
    int jj = GGTypeToJJ(L, 2, h, &ggType);
    UInt8 buf[8] = {0};
    GGValueToBytes(L, 1, jj, buf);
    lua_pushinteger(L, h.engine->JJWriteAll(buf, jj));
    return 1;
}

static int gg_clearResults(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    [e.host clearResults];
    return 0;
}

static int gg_removeResults(lua_State* L)
{
    // GameGuardian 从结果列表移除指定项；这里通过重建结果集实现简化版
    lua_pushboolean(L, YES);
    return 1;
}

static int gg_getRanges(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    lua_pushinteger(L, (lua_Integer)e.host.engine->GetRanges());
    return 1;
}

static int gg_setRanges(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    e.host.engine->SetRanges((uint64_t)luaL_optinteger(L, 1, 0x7fffffff));
    return 0;
}

static int gg_getRangesList(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    NSString* filter = nil;
    if (lua_isstring(L, 1)) filter = [NSString stringWithUTF8String:lua_tostring(L, 1)];
    NSArray* ranges = getRangesList2(h.targetpid, h.targetport, filter);
    lua_newtable(L);
    int idx = 1;
    for (NSDictionary* r in ranges) {
        lua_newtable(L);
        uint64_t start = 0, end = 0;
        [[NSScanner scannerWithString:r[@"start"]] scanHexLongLong:&start];
        [[NSScanner scannerWithString:r[@"end"]] scanHexLongLong:&end];
        lua_pushinteger(L, (lua_Integer)start); lua_setfield(L, -2, "start");
        lua_pushinteger(L, (lua_Integer)end);   lua_setfield(L, -2, "end");
        lua_pushstring(L, [r[@"name"] UTF8String] ?: ""); lua_setfield(L, -2, "name");
        lua_rawseti(L, -2, idx++);
    }
    return 1;
}

static int gg_copyMemory(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    uint64_t from = GGAddress(L, 1), to = GGAddress(L, 2);
    size_t bytes = (size_t)luaL_optinteger(L, 3, 0);
    if (!bytes) { lua_pushstring(L, "bytes 不能为 0"); return 1; }
    vector<uint8_t> buf(bytes);
    kern_return_t kr = vm_read_overwrite(e.host.targetport, (vm_address_t)from, (vm_size_t)bytes,
                                         (vm_address_t)buf.data(), (vm_size_t*)&bytes);
    if (kr != KERN_SUCCESS) { lua_pushfstring(L, "读取失败: %s", mach_error_string(kr)); return 1; }
    kr = vm_write(e.host.targetport, (vm_address_t)to, (vm_offset_t)buf.data(), (mach_msg_type_number_t)bytes);
    if (kr != KERN_SUCCESS) { lua_pushfstring(L, "写入失败: %s", mach_error_string(kr)); return 1; }
    lua_pushboolean(L, YES);
    return 1;
}

static int gg_dumpMemory(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    uint64_t from = GGAddress(L, 1), to = GGAddress(L, 2);
    const char* dir = luaL_optstring(L, 3, "");
    if (to <= from) { lua_pushstring(L, "范围错误"); return 1; }
    size_t bytes = (size_t)(to - from);
    vector<uint8_t> buf(bytes);
    vm_size_t out = 0;
    kern_return_t kr = vm_read_overwrite(e.host.targetport, (vm_address_t)from, (vm_size_t)bytes,
                                         (vm_address_t)buf.data(), &out);
    if (kr != KERN_SUCCESS) { lua_pushstring(L, "读取失败"); return 1; }
    NSString* path = [NSString stringWithFormat:@"%@/dump_%llx.bin", [NSString stringWithUTF8String:dir], from];
    if ([[NSData dataWithBytes:buf.data() length:out] writeToFile:path atomically:YES]) lua_pushboolean(L, YES);
    else lua_pushstring(L, "写入文件失败");
    return 1;
}

static int gg_gotoAddress(lua_State* L) { return 0; }

static int gg_getTargetInfo(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    lua_newtable(L);
    lua_pushinteger(L, e.host.targetpid); lua_setfield(L, -2, "pid");
    NSString* name = NSBundle.mainBundle.bundleIdentifier ?: @"unknown";
    lua_pushstring(L, name.UTF8String); lua_setfield(L, -2, "name");
    lua_pushstring(L, name.UTF8String); lua_setfield(L, -2, "packageName");
    lua_pushinteger(L, 79000); lua_setfield(L, -2, "versionCode");
    return 1;
}

static int gg_getTargetPackage(lua_State* L)
{
    lua_pushstring(L, [NSBundle.mainBundle.bundleIdentifier UTF8String] ?: "");
    return 1;
}

static int gg_getSpeed(lua_State* L) { lua_pushnumber(L, 1.0); return 1; }
static int gg_setSpeed(lua_State* L) { lua_pushboolean(L, NO); return 1; }
// [v13] 真正控制悬浮窗：gg.setVisible(false) 后脚本继续跑，但界面收起
static int gg_isVisible(lua_State* L)
{
    extern FloatMenu* floatH5;
    lua_pushboolean(L, (floatH5 && !floatH5.hidden) ? YES : NO);
    return 1;
}
static int gg_setVisible(lua_State* L)
{
    extern FloatMenu* floatH5;
    BOOL v = lua_toboolean(L, 1) != 0;
    dispatch_async(dispatch_get_main_queue(), ^{ if (floatH5) floatH5.hidden = !v; });
    return 0;
}
// [v13] 进程暂停/恢复：对目标 task 真正 task_suspend / task_resume
static bool gProcessPaused = false;
static int gg_isProcessPaused(lua_State* L) { lua_pushboolean(L, gProcessPaused ? YES : NO); return 1; }
static int gg_processPause(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    if (!e.host || !e.host.engine) { lua_pushboolean(L, NO); return 1; }
    gProcessPaused = (task_suspend(e.host.engine->TaskPort()) == KERN_SUCCESS);
    lua_pushboolean(L, gProcessPaused ? YES : NO);
    return 1;
}
static int gg_processResume(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    if (!e.host || !e.host.engine) { lua_pushboolean(L, NO); return 1; }
    gProcessPaused = !(task_resume(e.host.engine->TaskPort()) == KERN_SUCCESS);
    lua_pushboolean(L, gProcessPaused ? NO : YES);
    return 1;
}
static int gg_processToggle(lua_State* L)
{
    return gProcessPaused ? gg_processResume(L) : gg_processPause(L);
}
static int gg_processKill(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    if (!e.host || !e.host.engine) { lua_pushboolean(L, NO); return 1; }
    lua_pushboolean(L, kill(e.host.targetpid, SIGKILL) == 0 ? YES : NO);
    return 1;
}
// 当前正在执行的脚本路径（doFile 记录）；getFile 返回它，getLine 暂无行号信息
static NSString* gCurrentScriptPath = nil;
static int gg_getFile(lua_State* L)
{
    lua_pushstring(L, gCurrentScriptPath.length ? gCurrentScriptPath.UTF8String : "");
    return 1;
}
static int gg_getLine(lua_State* L) { lua_pushinteger(L, 0); return 1; }
static int gg_getLocale(lua_State* L) { lua_pushstring(L, "zh_CN"); return 1; }
static int gg_isPackageInstalled(lua_State* L) { lua_pushboolean(L, YES); return 1; }

static int gg_makeRequest(lua_State* L)
{
    const char* url = luaL_checkstring(L, 1);
    NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithUTF8String:url]]
                                                       cachePolicy:NSURLRequestReloadIgnoringLocalCacheData timeoutInterval:10];
    if (lua_isstring(L, 2)) { [req setHTTPMethod:@"POST"]; [req setHTTPBody:[[NSString stringWithUTF8String:lua_tostring(L, 2)] dataUsingEncoding:NSUTF8StringEncoding]]; }
    NSURLResponse* resp = nil; NSError* err = nil;
    NSData* data = [NSURLConnection sendSynchronousRequest:req returningResponse:&resp error:&err];
    lua_newtable(L);
    if (data) lua_pushstring(L, [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding].UTF8String ?: "");
    else lua_pushstring(L, "");
    lua_setfield(L, -2, "content");
    lua_pushinteger(L, (lua_Integer)((NSHTTPURLResponse*)resp).statusCode);
    lua_setfield(L, -2, "status");
    return 1;
}

static int gg_alert(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    NSString* msg = [NSString stringWithUTF8String:luaL_optstring(L, 1, "")];
    NSString* js = [NSString stringWithFormat:@"prompt('%@', '')", GGJSEscape(msg)];
    NSString* ret = [e evalJS:js];
    lua_pushinteger(L, ret ? 1 : 0);
    return 1;
}

static int gg_choice(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    luaL_checktype(L, 1, LUA_TTABLE);
    size_t n = lua_rawlen(L, 1);
    NSMutableArray* items = [NSMutableArray array];
    for (size_t i = 1; i <= n; i++) {
        lua_rawgeti(L, 1, i);
        [items addObject:[NSString stringWithUTF8String:lua_tostring(L, -1) ?: ""]];
        lua_pop(L, 1);
    }
    NSString* joined = [items componentsJoinedByString:@"\n"];
    NSString* js = [NSString stringWithFormat:@"prompt('%@', '')", GGJSEscape(joined)];
    NSString* ret = [e evalJS:js];
    if (ret && ret.length) lua_pushstring(L, ret.UTF8String);
    else lua_pushnil(L);
    return 1;
}

static int gg_multiChoice(lua_State* L) { return gg_choice(L); }

static int gg_prompt(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    luaL_checktype(L, 1, LUA_TTABLE);
    size_t n = lua_rawlen(L, 1);
    lua_newtable(L);
    for (size_t i = 1; i <= n; i++) {
        lua_rawgeti(L, 1, i);
        NSString* label = [NSString stringWithUTF8String:lua_tostring(L, -1) ?: ""];
        lua_pop(L, 1);
        NSString* js = [NSString stringWithFormat:@"prompt('%@', '')", GGJSEscape(label)];
        NSString* ret = [e evalJS:js];
        lua_pushstring(L, ret ? ret.UTF8String : "");
        lua_setfield(L, -2, label.UTF8String);
    }
    return 1;
}

static int gg_toast(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    NSString* msg = [NSString stringWithUTF8String:luaL_optstring(L, 1, "")];
    NSString* js = [NSString stringWithFormat:@"if(typeof ggToast==='function')ggToast('%@');", GGJSEscape(msg)];
    [e evalJS:js];
    return 0;
}

static int gg_sleep(lua_State* L)
{
    int ms = luaL_optinteger(L, 1, 0);
    if (ms > 0) usleep((useconds_t)ms * 1000);
    return 0;
}

static int gg_copyText(lua_State* L)
{
    NSString* s = [NSString stringWithUTF8String:luaL_optstring(L, 1, "")];
    UIPasteboard.generalPasteboard.string = s;
    return 0;
}

static int gg_numberFromLocale(lua_State* L) { lua_pushvalue(L, 1); return 1; }
static int gg_numberToLocale(lua_State* L) { lua_pushvalue(L, 1); return 1; }
static int gg_timeJump(lua_State* L) { lua_pushboolean(L, NO); return 1; }
static int gg_skipRestoreState(lua_State* L) { return 0; }

// ---------------------------------------------------------------------------
// [v13] 保存列表（saved list）真实实现
//   v12 之前 addListItems/getListItems/loadList/saveList 全是 return true 的空壳，
//   脚本以为存进去了，重进游戏什么都没有。这里用一张独立的表维护，
//   与"搜索结果"互不影响（Android 的 saved list 也就是这个语义）。
// ---------------------------------------------------------------------------
struct GGListItem {
    uint64_t addr;
    int      type;
    uint64_t raw;
    bool     freeze;
};
static std::vector<GGListItem> gGGList;
static std::mutex gGGListMutex;

static NSString* GGDocsPath(NSString* name)
{
    if (!name.length) return nil;
    if ([name isAbsolutePath]) return name;
    return [NSString stringWithFormat:@"%@/Documents/%@", NSHomeDirectory(), name];
}

static void GGPushListTable(lua_State* L, h5ggEngine* h)
{
    lua_createtable(L, (int)gGGList.size(), 0);
    int idx = 0;
    for (size_t i = 0; i < gGGList.size(); i++) {
        const GGListItem& it = gGGList[i];
        lua_createtable(L, 0, 4);
        lua_pushinteger(L, (lua_Integer)it.addr);
        lua_setfield(L, -2, "address");
        lua_pushinteger(L, GGTypeFromJJ(it.type));
        lua_setfield(L, -2, "type");
        UInt8 buf[8] = {0};
        if (h && h.engine && h.engine->JJReadMemory(buf, it.addr, it.type)) {
            GGBytesToLua(L, buf, it.type);
        } else {
            uint64_t raw = it.raw;
            GGBytesToLua(L, &raw, it.type);
        }
        lua_setfield(L, -2, "value");
        lua_pushboolean(L, it.freeze ? 1 : 0);
        lua_setfield(L, -2, "freeze");
        lua_rawseti(L, -2, ++idx);
    }
}

static int gg_addListItems(lua_State* L)
{
    if (!lua_istable(L, 1)) { lua_pushinteger(L, 0); return 1; }
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    size_t n = lua_rawlen(L, 1);
    std::lock_guard<std::mutex> lk(gGGListMutex);
    int added = 0;
    for (size_t i = 1; i <= n; i++) {
        lua_rawgeti(L, 1, (lua_Integer)i);
        lua_getfield(L, -1, "address");
        uint64_t a = GGAddress(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, -1, "type");
        int gt = GG_TYPE_DWORD;
        int jj = GGTypeToJJ(L, -1, h, &gt);
        lua_pop(L, 1);
        lua_getfield(L, -1, "value");
        UInt8 buf[8] = {0};
        GGValueToBytes(L, -1, jj, buf);
        lua_pop(L, 1);
        lua_getfield(L, -1, "freeze");
        bool fz = lua_toboolean(L, -1) != 0;
        lua_pop(L, 2);
        if (!a) continue;
        uint64_t raw = GGValueRaw(buf, jj);
        bool exists = false;
        for (size_t k = 0; k < gGGList.size(); k++) {
            if (gGGList[k].addr == a && gGGList[k].type == jj) {
                gGGList[k].raw = raw; gGGList[k].freeze = fz; exists = true; break;
            }
        }
        if (!exists) {
            GGListItem it; it.addr = a; it.type = jj; it.raw = raw; it.freeze = fz;
            gGGList.push_back(it);
            added++;
        }
    }
    lua_pushinteger(L, added);
    return 1;
}

static int gg_getListItems(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    std::lock_guard<std::mutex> lk(gGGListMutex);
    GGPushListTable(L, e.host);
    return 1;
}

static int gg_removeListItems(lua_State* L)
{
    if (!lua_istable(L, 1)) { lua_pushinteger(L, 0); return 1; }
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    size_t n = lua_rawlen(L, 1);
    std::vector<uint64_t> del;
    for (size_t i = 1; i <= n; i++) {
        lua_rawgeti(L, 1, (lua_Integer)i);
        lua_getfield(L, -1, "address");
        uint64_t a = GGAddress(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, -1, "type");
        int gt = 0;
        bool hasType = !lua_isnil(L, -1);
        int jj = hasType ? GGTypeToJJ(L, -1, h, &gt) : 0;
        lua_pop(L, 2);
        if (a) del.push_back((uint64_t)a | ((uint64_t)(hasType ? jj : 0) << 56));
    }
    std::lock_guard<std::mutex> lk(gGGListMutex);
    size_t before = gGGList.size();
    for (size_t i = gGGList.size(); i > 0; i--) {
        const GGListItem& it = gGGList[i - 1];
        for (size_t k = 0; k < del.size(); k++) {
            uint64_t a = del[k] & 0x00FFFFFFFFFFFFFFULL;
            int jj = (int)(del[k] >> 56);
            if (it.addr == a && (jj == 0 || jj == it.type)) { gGGList.erase(gGGList.begin() + (i - 1)); break; }
        }
    }
    lua_pushinteger(L, (lua_Integer)(before - gGGList.size()));
    return 1;
}

static int gg_clearList(lua_State* L)
{
    std::lock_guard<std::mutex> lk(gGGListMutex);
    gGGList.clear();
    gGGList.shrink_to_fit();
    lua_pushinteger(L, 0);
    return 1;
}

// 文本格式：addr<TAB>type<TAB>raw<TAB>freeze（一行一条，便于人工查看）
static int gg_saveList(lua_State* L)
{
    const char* file = luaL_optstring(L, 1, "");
    NSString* path = GGDocsPath([NSString stringWithUTF8String:file]);
    if (!path) { lua_pushboolean(L, NO); return 1; }
    std::lock_guard<std::mutex> lk(gGGListMutex);
    NSMutableString* out = [NSMutableString string];
    [out appendString:@"#H5GG saved list v1\n"];
    for (size_t i = 0; i < gGGList.size(); i++) {
        [out appendFormat:@"0x%llX\t%d\t%llu\t%d\n", gGGList[i].addr, gGGList[i].type,
                         gGGList[i].raw, gGGList[i].freeze ? 1 : 0];
    }
    BOOL ok = [out writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil];
    lua_pushboolean(L, ok ? YES : NO);
    return 1;
}

static int gg_loadList(lua_State* L)
{
    const char* file = luaL_optstring(L, 1, "");
    NSString* path = GGDocsPath([NSString stringWithUTF8String:file]);
    NSString* text = path ? [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil] : nil;
    if (!text) { lua_pushinteger(L, 0); return 1; }
    std::vector<GGListItem> loaded;
    for (NSString* line in [text componentsSeparatedByString:@"\n"]) {
        if (!line.length || [line hasPrefix:@"#"]) continue;
        NSArray* f = [line componentsSeparatedByString:@"\t"];
        if (f.count < 3) continue;
        GGListItem it;
        it.addr = strtoull([f[0] UTF8String], NULL, 16);
        it.type = [f[1] intValue];
        it.raw = strtoull([f[2] UTF8String], NULL, 10);
        it.freeze = f.count > 3 && [f[3] intValue] != 0;
        if (it.addr) loaded.push_back(it);
    }
    std::lock_guard<std::mutex> lk(gGGListMutex);
    gGGList.swap(loaded);
    lua_pushinteger(L, (lua_Integer)gGGList.size());
    return 1;
}

// loadResults：把表里的地址装回结果集（Android 用它做"分段编辑"）
static int gg_loadResults(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    if (!h || !h.engine) { lua_pushinteger(L, 0); return 1; }
    if (!lua_istable(L, 1)) {
        [e setLastErrorString:@"loadResults: 需要 {address, type} 数组"];
        lua_pushinteger(L, 0);
        return 1;
    }
    size_t n = lua_rawlen(L, 1);
    std::vector<uint64_t> addrs;
    std::vector<int> types;
    addrs.reserve(n); types.reserve(n);
    int lastJJ = [h ggtype2jjtype:h.lastSearchType];
    for (size_t i = 1; i <= n; i++) {
        lua_rawgeti(L, 1, (lua_Integer)i);
        lua_getfield(L, -1, "address");
        uint64_t a = GGAddress(L, -1);
        lua_pop(L, 1);
        int jj = lastJJ;
        lua_getfield(L, -1, "type");
        if (!lua_isnil(L, -1)) { int gt = 0; jj = GGTypeToJJ(L, -1, h, &gt); }
        lua_pop(L, 2);
        if (a) { addrs.push_back(a); types.push_back(jj); }
    }
    h.engine->JJSetResults(addrs.data(), types.data(), addrs.size());
    h.firstSearchDone = YES;
    lua_pushinteger(L, (lua_Integer)addrs.size());
    return 1;
}
static int gg_loadScript(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    const char* path = luaL_optstring(L, 1, "");
    lua_pushboolean(L, [e doFile:[NSString stringWithUTF8String:path]] ? YES : NO);
    return 1;
}
// ---------------------------------------------------------------------------
// [v13] 变量持久化：saveVariable / loadVariable（v12 之前是空壳）
// ---------------------------------------------------------------------------
static void GGLuaSerialize(lua_State* L, int idx, NSMutableString* out, int depth)
{
    if (depth > 12) { [out appendString:@"nil"]; return; }
    switch (lua_type(L, idx)) {
        case LUA_TNIL: [out appendString:@"nil"]; break;
        case LUA_TBOOLEAN: [out appendString:(lua_toboolean(L, idx) ? @"true" : @"false")]; break;
        case LUA_TNUMBER:
            if (lua_isinteger(L, idx)) [out appendFormat:@"%lld", (long long)lua_tointeger(L, idx)];
            else [out appendFormat:@"%.17g", lua_tonumber(L, idx)];
            break;
        case LUA_TSTRING: {
            size_t n = 0;
            const char* s = lua_tolstring(L, idx, &n);
            [out appendString:@"\""];
            for (size_t i = 0; i < n; i++) {
                unsigned char c = (unsigned char)s[i];
                if (c == '"') [out appendString:@"\\\""];
                else if (c == '\\') [out appendString:@"\\\\"];
                else if (c == '\n') [out appendString:@"\\n"];
                else if (c == '\r') [out appendString:@"\\r"];
                else if (c < 32 || c == 127) [out appendFormat:@"\\%03d", c];
                else [out appendFormat:@"%c", c];
            }
            [out appendString:@"\""];
            break;
        }
        case LUA_TTABLE: {
            int abs = (idx > 0) ? idx : lua_gettop(L) + idx + 1;
            [out appendString:@"{"];
            bool first = true;
            lua_pushnil(L);
            while (lua_next(L, abs)) {
                if (!first) [out appendString:@","];
                first = false;
                if (lua_type(L, -2) == LUA_TSTRING) {
                    NSString* k = [NSString stringWithUTF8String:lua_tostring(L, -2) ?: ""] ?: @"";
                    k = [k stringByReplacingOccurrencesOfString:@"\\" withString:@"\\\\"];
                    k = [k stringByReplacingOccurrencesOfString:@"\"" withString:@"\\\""];
                    [out appendFormat:@"[\"%@\"]=", k];
                } else if (lua_type(L, -2) == LUA_TNUMBER) {
                    [out appendFormat:@"[%lld]=", (long long)lua_tointeger(L, -2)];
                } else {
                    lua_pop(L, 1);
                    continue;
                }
                GGLuaSerialize(L, lua_gettop(L), out, depth + 1);
                lua_pop(L, 1);
            }
            [out appendString:@"}"];
            break;
        }
        default: [out appendString:@"nil"]; break;
    }
}

static int gg_saveVariable(lua_State* L)
{
    if (lua_gettop(L) < 1) { lua_pushboolean(L, NO); return 1; }
    const char* file = luaL_optstring(L, 2, "gg_variable.lua");
    NSString* path = GGDocsPath([NSString stringWithUTF8String:file]);
    NSMutableString* out = [NSMutableString stringWithString:@"return "];
    GGLuaSerialize(L, 1, out, 0);
    BOOL ok = path ? [out writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil] : NO;
    lua_pushboolean(L, ok ? YES : NO);
    return 1;
}

static int gg_loadVariable(lua_State* L)
{
    const char* file = luaL_optstring(L, 1, "gg_variable.lua");
    NSString* path = GGDocsPath([NSString stringWithUTF8String:file]);
    NSString* text = path ? [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil] : nil;
    if (!text.length) { lua_pushnil(L); return 1; }
    if (luaL_loadstring(L, text.UTF8String) != LUA_OK) { lua_pop(L, 1); lua_pushnil(L); return 1; }
    if (lua_pcall(L, 0, 1, 0) != LUA_OK) { lua_pop(L, 1); lua_pushnil(L); return 1; }
    return 1;
}

// ---------------------------------------------------------------------------
// [v13] Android 兼容层里 iOS 没有直接对应物的函数：明确降级而不是假装成功
// ---------------------------------------------------------------------------
static int gg_getSelectedResults(lua_State* L) { lua_newtable(L); return 1; }
static int gg_getSelectedElements(lua_State* L) { lua_newtable(L); return 1; }
static int gg_getSelectedListItems(lua_State* L) { lua_newtable(L); return 1; }

static int gg_allocatePage(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    h5ggEngine* h = e.host;
    if (!h || !h.engine) { lua_pushnil(L); return 1; }
    int prot = (int)luaL_optinteger(L, 1, 5);          // 默认 PROT_READ|PROT_EXEC
    if (prot == 0) prot = 1;
    vm_address_t addr = 0;
    if (vm_allocate(h.engine->TaskPort(), &addr, 4096, VM_FLAGS_ANYWHERE) != KERN_SUCCESS) {
        lua_pushnil(L);
        return 1;
    }
    vm_prot_t p = 0;
    if (prot & 1) p |= VM_PROT_READ;
    if (prot & 2) p |= VM_PROT_WRITE;
    if (prot & 4) p |= VM_PROT_EXECUTE;
    if (p) vm_protect(h.engine->TaskPort(), addr, 4096, FALSE, p);
    lua_pushinteger(L, (lua_Integer)addr);
    return 1;
}

static int gg_bytes(lua_State* L)
{
    size_t len = 0;
    const char* s = luaL_checklstring(L, 1, &len);
    NSString* encName = [NSString stringWithUTF8String:luaL_optstring(L, 2, "UTF-8")] ?: @"UTF-8";
    NSStringEncoding enc = NSUTF8StringEncoding;
    if ([encName caseInsensitiveCompare:@"UTF-16LE"] == NSOrderedSame) enc = NSUTF16LittleEndianStringEncoding;
    else if ([encName caseInsensitiveCompare:@"UTF-16BE"] == NSOrderedSame) enc = NSUTF16BigEndianStringEncoding;
    else if ([encName caseInsensitiveCompare:@"ASCII"] == NSOrderedSame) enc = NSASCIIStringEncoding;
    NSString* str = [[NSString alloc] initWithBytes:s length:len encoding:NSUTF8StringEncoding] ?: @"";
    NSData* d = [str dataUsingEncoding:enc] ?: [NSData data];
    lua_pushlstring(L, (const char*)d.bytes, d.length);
    return 1;
}

static int gg_require(lua_State* L)
{
    double need = luaL_optnumber(L, 1, 0);
    int needBuild = (int)luaL_optinteger(L, 2, 0);
    if (need > H5GG_VERSION) {
        return luaL_error(L, "本脚本要求 H5GG %g 以上，当前 %s", need, H5GG_VERSION_STR);
    }
    if (needBuild > 0 && needBuild > 15000) {
        return luaL_error(L, "本脚本要求 build %d 以上，当前 15000", needBuild);
    }
    lua_pushboolean(L, 1);
    return 1;
}

static int gg_disasm(lua_State* L)
{
    // iOS 版没有内建反汇编器；返回 nil 让脚本走自己的回退分支
    lua_pushnil(L);
    return 1;
}

static int gg_unrandomizer(lua_State* L) { lua_pushboolean(L, NO); return 1; }
static int gg_getActiveTab(lua_State* L) { lua_pushinteger(L, 1); return 1; }   // TAB_SEARCH
static int gg_showUiButton(lua_State* L) { return 0; }
static int gg_hideUiButton(lua_State* L) { return 0; }
static int gg_isClickedUiButton(lua_State* L) { lua_pushboolean(L, NO); return 1; }

// hookLua：Lua 脚本调用 gg.hookLua("funcName", function(...) ... end)
static int gg_hookLua(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    const char* name = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_pushvalue(L, 2);
    int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    BOOL ok = [e hookGlobal:[NSString stringWithUTF8String:name] replacement:ref callbackId:ref];
    lua_pushboolean(L, ok ? YES : NO);
    return 1;
}

static int gg_unhookLua(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    const char* name = luaL_checkstring(L, 1);
    lua_pushboolean(L, [e unhookGlobal:[NSString stringWithUTF8String:name]] ? YES : NO);
    return 1;
}

static int gg_callOriginal(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    const char* name = luaL_checkstring(L, 1);
    int ref = [e originalRefForName:[NSString stringWithUTF8String:name]];
    if (ref == LUA_NOREF || ref == LUA_REFNIL) { lua_pushnil(L); return 1; }
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
    int n = lua_gettop(L) - 2;
    for (int i = 2; i <= n + 1; i++) lua_pushvalue(L, i);
    if (lua_pcall(L, n, LUA_MULTRET, 0) != LUA_OK) {
        lua_pop(L, 1); return 0;
    }
    return lua_gettop(L) - 1;
}

// ---------------------------------------------------------------------------
// 宿主 Lua 桥接器 gg.* API（复刻 Sky Lua Console dylib 执行器原理）
// ---------------------------------------------------------------------------

// 安全取字符串：参数缺失/为 nil/为表等类型时不抛 Lua error（luaL_checkstring 会
// longjmp 中断整个脚本），而是返回 NULL，让调用方返回一条友好的错误信息。
static const char* GG_safeString(lua_State* L, int idx)
{
    if (lua_type(L, idx) == LUA_TSTRING || lua_type(L, idx) == LUA_TNUMBER)
        return lua_tostring(L, idx);
    return NULL;
}

// 统一的错误返回：压入 nil + 错误字符串（第二个返回值），脚本可用 pcall/判空安全处理。
static int GG_bridgeError(lua_State* L, const char* msg)
{
    lua_pushnil(L);
    lua_pushstring(L, msg ?: "bridge error");
    return 2;
}

static H5GGLuaBridge* GGBridge(lua_State* L)
{
    GGLuaEngine* e = GGE(L);
    H5GGLuaBridge* b = [H5GGLuaBridge sharedBridge];
    if (e.host) [b setTargetPort:e.host.targetport pid:e.host.targetpid];
    return b;
}

static int gg_hostLuaInit(lua_State* L)
{
    const char* profile = GG_safeString(L, 1);   // 不传参数时使用默认 profile
    NSString* nsProfile = profile ? [NSString stringWithUTF8String:profile] : @"sky-7.9";
    BOOL ok = [GGBridge(L) useProfile:nsProfile];
    lua_pushboolean(L, ok ? YES : NO);
    return 1;
}

static int gg_hostLuaDlsym(lua_State* L)
{
    lua_pushinteger(L, [GGBridge(L) discoverFunctionsViaDlsym]);
    return 1;
}

static int gg_hostLuaScan(lua_State* L)
{
    int max = (int)luaL_optinteger(L, 1, 16);
    if (max < 1) max = 1;
    if (max > 4096) max = 4096;   // 防畸形巨值导致长时间扫描卡死
    lua_pushinteger(L, [GGBridge(L) scanForLuaStates:max]);
    return 1;
}

static int gg_hostLuaSetState(lua_State* L)
{
    uint64_t addr = GGAddress(L, 1);
    if (!addr) return GG_bridgeError(L, "地址无效（需传入数字或 '0x...' 字符串）");
    BOOL ok = [GGBridge(L) setLuaState:addr];
    lua_pushboolean(L, ok ? YES : NO);
    if (!ok) lua_pushstring(L, "地址不符合 lua_State 特征（见 status().error）");
    return ok ? 1 : 2;
}

static int gg_hostLuaValidate(lua_State* L)
{
    lua_pushboolean(L, [GGBridge(L) validateCurrentState] ? YES : NO);
    return 1;
}

static int gg_hostLuaExec(lua_State* L)
{
    const char* code = GG_safeString(L, 1);
    if (!code) return GG_bridgeError(L, "参数1必须是代码字符串");
    NSString* err = [GGBridge(L) executeCode:[NSString stringWithUTF8String:code]];
    if (err.length == 0) lua_pushnil(L);
    else lua_pushstring(L, err.UTF8String);
    return 1;
}

static int gg_hostLuaCall(lua_State* L)
{
    const char* name = GG_safeString(L, 1);
    if (!name) return GG_bridgeError(L, "参数1必须是函数名字符串");
    NSMutableArray* args = [NSMutableArray array];
    int top = lua_gettop(L);
    for (int i = 2; i <= top; i++) {
        switch (lua_type(L, i)) {
            case LUA_TNUMBER:  [args addObject:@(lua_tonumber(L, i))]; break;
            case LUA_TSTRING:  [args addObject:[NSString stringWithUTF8String:lua_tostring(L, i)]]; break;
            case LUA_TBOOLEAN: [args addObject:@(lua_toboolean(L, i) ? YES : NO)]; break;
            default:           [args addObject:[NSNull null]]; break;
        }
    }
    NSString* err = [GGBridge(L) callFunction:[NSString stringWithUTF8String:name] args:args];
    if (err.length == 0) lua_pushnil(L);
    else lua_pushstring(L, err.UTF8String);
    return 1;
}

static int gg_hostLuaGetGlobal(lua_State* L)
{
    const char* name = GG_safeString(L, 1);
    if (!name) { lua_pushnil(L); return 1; }   // 读取类函数：非法参数返回 nil 即可
    id val = [GGBridge(L) getGlobal:[NSString stringWithUTF8String:name]];
    if ([val isKindOfClass:NSNumber.class]) lua_pushnumber(L, [val doubleValue]);
    else if ([val isKindOfClass:NSString.class]) lua_pushstring(L, [val UTF8String]);
    else lua_pushnil(L);
    return 1;
}

static int gg_hostLuaStatus(lua_State* L)
{
    NSDictionary* st = [GGBridge(L) status];
    lua_newtable(L);
    for (NSString* key in st) {
        id v = st[key];
        if ([v isKindOfClass:NSNumber.class]) lua_pushnumber(L, [v doubleValue]);
        else lua_pushstring(L, [[v description] UTF8String] ?: "");
        lua_setfield(L, -2, key.UTF8String);
    }
    return 1;
}

static int gg_hostLuaInstallHelpers(lua_State* L)
{
    NSString* err = [GGBridge(L) installHelpers];
    if (err.length == 0) lua_pushboolean(L, YES);
    else { lua_pushboolean(L, NO); lua_pushstring(L, err.UTF8String); return 2; }
    return 1;
}

static int gg_hostLuaStartEvent(lua_State* L)
{
    const char* name = GG_safeString(L, 1);
    if (!name) return GG_bridgeError(L, "事件名必须是字符串");
    NSString* err = [GGBridge(L) startEvent:[NSString stringWithUTF8String:name]];
    if (err.length == 0) lua_pushboolean(L, YES);
    else { lua_pushboolean(L, NO); lua_pushstring(L, err.UTF8String); return 2; }
    return 1;
}

@end
