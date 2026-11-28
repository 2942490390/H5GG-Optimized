//
//  LuaBridge.mm
//  H5GG 宿主 Lua 桥接器 —— 复刻 Sky Lua Console dylib 的 Lua 执行器原理
//
//  反汇编得到的关键结论（详见 LUA_BRIDGE_ANALYSIS.md）：
//    · 游戏内嵌 Lua 引擎在进程内维护一个 lua_State（主线程状态）
//    · 通过 image header + 固定偏移得到 lua_* C API 函数地址
//    · 通过结构探针校验 lua_State（common.tt == LUA_TTHREAD(8)、栈指针关系、内存保护）
//    · 通过 lua_getglobal(L,"game") 判定游戏主状态
//    · 执行 = lua_gettop → luaL_loadstring → lua_pcallk → 取错 → lua_settop(恢复栈)
//
//  本实现把这些机制通用化：偏移可配置（含 sky-7.9 profile）、支持 dlsym 自动发现、
//  支持跨进程只读探测、注入模式下可真正执行。
//

#import "LuaBridge.h"
#import <Foundation/Foundation.h>
#include <mach/mach.h>
#include <mach/vm_map.h>
#include <mach/vm_region.h>
#include <mach-o/dyld.h>
#include <mach-o/nlist.h>
#include <mach-o/loader.h>
#include <dlfcn.h>
#include <pthread.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <errno.h>
#include <math.h>

// ---------------------------------------------------------------------------
// 安全边界（防御层）
//
// 所有来自 JavaScript / Lua 的参数都是一个「不可信输入」。历史实现中
// [nil UTF8String]、字典里混入 JSValue/NSNull、畸形偏移被当成函数指针等
// 都会导致 EXC_BAD_ACCESS 或 unrecognized selector 崩溃，进而中断宿主脚本。
// 这里统一把「脏数据」收敛为可预期的结果：要么返回 nil/NO，要么返回一条
// 可读的错误字符串，绝不把非法值传递给宿主 Lua C API。
// ---------------------------------------------------------------------------

// 字符串净化：nil/非字符串 → nil；NSNumber → 其十进制串（JS 传数字时兼容）
static NSString* H5GGSafeString(id obj)
{
    if ([obj isKindOfClass:NSString.class]) return (NSString*)obj;
    if ([obj isKindOfClass:NSNumber.class]) return [(NSNumber*)obj stringValue];
    return nil;
}

// 地址解析：支持 NSNumber 与 "0x..." / 十进制 NSString；严格拒绝溢出与尾随垃圾
static BOOL H5GGParseAddress(id obj, uint64_t* out)
{
    if (!out) return NO;
    *out = 0;
    if ([obj isKindOfClass:NSNumber.class]) {
        *out = [(NSNumber*)obj unsignedLongLongValue];
        return *out != 0;
    }
    NSString* s = H5GGSafeString(obj);
    if (!s || !s.length) return NO;
    const char* c = s.UTF8String;
    if (!c || !*c) return NO;
    char* end = NULL;
    int base = (c[0] == '0' && (c[1] == 'x' || c[1] == 'X')) ? 16 : 10;
    errno = 0;
    unsigned long long v = strtoull(c, &end, base);
    if (errno == ERANGE || (end && *end)) return NO;   // 溢出或尾部有非法字符
    *out = (uint64_t)v;
    return *out != 0;
}

// 偏移表深度校验：value 必须是 NSNumber 且 < 256MB，杜绝野指针偏移
static BOOL H5GGValidateOffsets(NSDictionary* offsets)
{
    if (![offsets isKindOfClass:NSDictionary.class]) return NO;
    const unsigned long long kMaxOffset = 0x10000000ULL;
    for (id key in offsets) {
        if (![key isKindOfClass:NSString.class]) return NO;
        id v = offsets[key];
        if (![v isKindOfClass:NSNumber.class]) return NO;
        if ([(NSNumber*)v unsignedLongLongValue] >= kMaxOffset) return NO;
    }
    return YES;
}

// 代码净化：拒绝 nil/非字符串/超长脚本，截断嵌入的 NUL（C 字符串安全）
static NSString* H5GGSanitizeCode(id obj)
{
    NSString* s = H5GGSafeString(obj);
    if (!s) return nil;
    if (s.length > 1024 * 1024) return nil;            // 1MB 上限
    NSRange z = [s rangeOfString:@"\0"];
    if (z.location != NSNotFound) s = [s substringToIndex:z.location];
    return s.length ? s : nil;
}

// 表达式净化：事件表达式只允许安全字符，防止把用户输入拼进 Lua 造成注入/语法错误
static NSString* H5GGSafeExpr(id obj, NSString* fallback)
{
    NSString* s = H5GGSafeString(obj);
    if (!s || !s.length) return fallback;
    NSCharacterSet* allowed = [NSCharacterSet characterSetWithCharactersInString:
        @"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.:()[]@ \t"];
    for (NSUInteger i = 0; i < s.length; i++) {
        if (![allowed characterIsMember:[s characterAtIndex:i]]) return fallback;
    }
    return s;
}

// iOS SDK 不提供 mach_vm.h，手动声明 64 位 mach_vm_* 原型（与 MemScan.h 一致）
extern "C" kern_return_t mach_vm_region(
    vm_map_t target_task, mach_vm_address_t* address, mach_vm_size_t* size,
    vm_region_flavor_t flavor, vm_region_info_t info,
    mach_msg_type_number_t* infoCnt, mach_port_t* object_name);
extern "C" kern_return_t mach_vm_read_overwrite(
    vm_map_t target_task, mach_vm_address_t address, mach_vm_size_t size,
    mach_vm_address_t data, mach_vm_size_t* outsize);

// iOS SDK 未暴露的 pthread / mach 线程辅助函数（光遇 find game runloop 需要）
extern "C" pthread_t pthread_from_mach_thread_np(mach_port_t thread);
extern "C" int pthread_getname_np(pthread_t thread, char* name, size_t len);
extern "C" int pthread_equal(pthread_t t1, pthread_t t2);
extern "C" pthread_t pthread_self(void);

// ---------------------------------------------------------------------------
// Lua C API 函数指针类型（与 Lua 5.1/5.2/5.3 ABI 兼容的子集）
// ---------------------------------------------------------------------------
typedef int     (*H5GG_lua_gettop_t)(void* L);
typedef void    (*H5GG_lua_settop_t)(void* L, int idx);
typedef int     (*H5GG_lua_getglobal_t)(void* L, const char* name);
typedef int     (*H5GG_lua_type_t)(void* L, int idx);
typedef const char* (*H5GG_lua_tolstring_t)(void* L, int idx, size_t* len);
typedef double  (*H5GG_lua_tonumber_t)(void* L, int idx);
typedef int     (*H5GG_lua_loadstring_t)(void* L, const char* s);
typedef int     (*H5GG_lua_pcallk_t)(void* L, int nargs, int nresults, int errfunc, void* ctx, void* k);
typedef int     (*H5GG_lua_pcall_t)(void* L, int nargs, int nresults, int errfunc);   // Lua 5.1
typedef void    (*H5GG_lua_pushnumber_t)(void* L, double n);
typedef void    (*H5GG_lua_pushstring_t)(void* L, const char* s);
typedef void    (*H5GG_lua_pushnil_t)(void* L);
typedef void    (*H5GG_lua_gettable_t)(void* L, int idx);
typedef void    (*H5GG_lua_pop_t)(void* L, int n);

#define H5GG_LUA_TNIL       0
#define H5GG_LUA_TBOOLEAN   1
#define H5GG_LUA_TNUMBER    3
#define H5GG_LUA_TSTRING    4
#define H5GG_LUA_TTABLE     5
#define H5GG_LUA_TFUNCTION  6
#define H5GG_LUA_TTHREAD    8
#define H5GG_LUA_MULTRET    (-1)

// ---------------------------------------------------------------------------
// 事件 helper 脚本（还原自 dylib 内嵌的 kSkyLuaHelpers，通用化）
// ---------------------------------------------------------------------------
static NSString* const kH5GGEventHelpers = @"\
-- H5GG Host Lua helper layer (recovered from Sky Lua Console dylib)\n\
if _G.__h5gg_helpers_installed then return true end\n\
_G.__h5gg_helpers_installed = true\n\
function StartEvent(name)\n\
    assert(type(name) == 'string', 'StartEvent(name): name must be a string')\n\
    if type(MemfixGame) == 'table' and type(MemfixGame.AddEventAndStart) == 'function' then\n\
        return MemfixGame.AddEventAndStart(name)\n\
    end\n\
    if type(game) == 'table' and type(game.eventBarn) == 'function' then\n\
        local e = game:eventBarn():AddEventByMetaName(name)\n\
        if e and type(e.Start) == 'function' then e:Start(0) end\n\
        return e\n\
    end\n\
    return nil\n\
end\n\
function StopEvent(event)\n\
    if event == nil then return false end\n\
    if type(MemfixGame) == 'table' and type(MemfixGame.StopEvent) == 'function' then\n\
        local ok = pcall(MemfixGame.StopEvent, event)\n\
        if ok then return true end\n\
    end\n\
    local ok = pcall(function() event:Stop() end)\n\
    return ok\n\
end\n\
function SetEventColor(event, red, green, blue, alpha)\n\
    assert(event ~= nil, 'SetEventColor: event is nil')\n\
    red = tonumber(red) or 1.0; green = tonumber(green) or 1.0\n\
    blue = tonumber(blue) or 1.0; alpha = tonumber(alpha) or 1.0\n\
    if pcall(function() event:color(red, green, blue, alpha) end) then return 'rgba' end\n\
    if pcall(function() event:color(red, green, blue) end) then return 'rgb' end\n\
    local lgd = rawget(_G, 'lgd')\n\
    local V4 = rawget(_G, 'Vector4') or (lgd and lgd.Vector4)\n\
    local V3 = rawget(_G, 'Vector3') or (lgd and lgd.Vector3)\n\
    local color = nil\n\
    if type(V4) == 'table' and type(V4.new) == 'function' then color = V4.new(red, green, blue, alpha)\n\
    elseif type(V4) == 'function' then color = V4(red, green, blue, alpha)\n\
    elseif type(V3) == 'table' and type(V3.new) == 'function' then color = V3.new(red, green, blue)\n\
    elseif type(V3) == 'function' then color = V3(red, green, blue) end\n\
    if color and pcall(function() event:color(color) end) then return 'object' end\n\
    error('SetEventColor: this Lua context has no compatible Color binding')\n\
end\n\
return true\n";

// ---------------------------------------------------------------------------
// 内置 profile：偏移均为相对目标 image header 的字节偏移
// 说明：sky-7.9 的偏移来自对 lua 事件.dylib 反汇编 PrepareLuaBridge() 的还原，
//       仅供对应版本游戏参考；不同游戏/版本请通过 setOffsets 配置。
// ---------------------------------------------------------------------------
static NSDictionary* H5GGProfileSky79(void)
{
    return @{
        @"gettop"     : @(0x2CEF53C),
        @"settop"     : @(0x2CEF564),
        @"getglobal"  : @(0x2CF1140),
        @"type"       : @(0x2CEFB90),
        @"tolstring"  : @(0x2CF06C0),
        @"tonumber"   : @(0x2CF217C),
        @"loadstring" : @(0x2CF4A94),
        @"pcallk"     : @(0x1DA59D4),
        @"dostring"   : @(0x1DA59D4),
        @"imageIndex" : @(0),
        @"baseOffset" : @(0),
        @"note"       : @"Sky iOS 7.9 profile (from disassembly); offsets are image-header relative"
    };
}

// [v15.3] 光遇 0.16.2（Sky-iOS-Gold，Lua 5.2）权威 profile。
// 来自用户提供的 FloatingWindowDylib.mm 源码，偏移为相对主可执行文件 image header 的 RVA。
// 旧 sky-7.9 profile 的 0x2CEF... 系列在 0.16.2 上全部错位，只有 gettop 碰巧蒙对签名
// → 截图「函数 8/12」的根因。0.16.2 的正确常量如下（反汇编 dylib 与源码一致）：
static NSDictionary* H5GGProfileSky162(void)
{
    return @{
        @"gettop"     : @(0x02BE002C),
        @"settop"     : @(0x02BE0054),
        @"type"       : @(0x02BE0680),
        @"tolstring"  : @(0x02BE11B0),
        @"getglobal"  : @(0x02BE1C30),
        @"pcallk"     : @(0x02BE2C6C),
        @"loadstring" : @(0x02BE5584),
        @"dostring"   : @(0x01CBCAFC),   // luaL_dostring（可选，直接跑整段脚本）
        @"imageIndex" : @(-1),           // -1 = 主可执行文件（Sky-iOS-Gold）
        @"baseOffset" : @(0),
        @"note"       : @"Sky 0.16.2 profile (from FloatingWindowDylib.mm); Lua 5.2"
    };
}

// 0.16.2 的额外结构常量（用于精确验证与直链查找）
static const uint64_t kSky162VersionRva      = 0x03B931F8;  // version double 常量的地址
static const uint64_t kSky162SingletonRva    = 0x055CFB50;  // game 单例 slot
static const uint64_t kSky162LuaStateOffset  = 0x7CF8;      // game 对象内 lua_State 字段偏移
static const uint64_t kSky162GlobalMainThreadOff = 240;     // global->mainThread
static const uint64_t kSky162GlobalVersionOff    = 248;     // global->versionAddress

// ---------------------------------------------------------------------------
// 桥接器实现
// ---------------------------------------------------------------------------
@interface H5GGLuaBridge ()
{
    mach_port_t _port;
    pid_t _pid;
    uint64_t _luaState;
    NSString* _profile;
    NSString* _symbolSource;
    int _luaVersion;              // 51 / 52 / 53 / 0 = 未指定
    NSMutableDictionary* _offsets;
    NSString* _lastError;
    BOOL _helpersInstalled;

    H5GG_lua_gettop_t      _gettop;
    H5GG_lua_settop_t      _settop;
    H5GG_lua_getglobal_t   _getglobal;
    H5GG_lua_type_t        _luaType;
    H5GG_lua_tolstring_t   _tolstring;
    H5GG_lua_tonumber_t    _tonumber;
    H5GG_lua_loadstring_t  _loadstring;
    H5GG_lua_pcallk_t      _pcallk;
    H5GG_lua_pcall_t       _pcall;      // 5.1 的 lua_pcall（4 参），与 pcallk 分开保存
    H5GG_lua_pushnumber_t  _pushnumber;
    H5GG_lua_pushstring_t  _pushstring;
    H5GG_lua_pushnil_t     _pushnil;
    H5GG_lua_gettable_t    _gettable;
    H5GG_lua_pop_t         _pop;
    NSMutableArray<NSNumber*>* _candidates;
    BOOL _symtabDone;          // 符号表只扫一次：重复扫描既慢又是 v11 崩溃来源
    int  _symtabFound;
    CFRunLoopRef _gameRunLoop; // [v15.3] 游戏 "MainThread" 的 runloop，Lua 必须在它上面执行
    BOOL _gameLoopResolved;
}
- (BOOL)resolveFunctions;
- (uint64_t)imageHeaderForIndex:(int)index;
@end

@interface H5GGLuaBridge (PrivateLayoutProbe)
- (BOOL)probeStateLayout:(void*)L;
- (CFRunLoopRef)gameRunLoopForBridge;
@end

@implementation H5GGLuaBridge

+ (instancetype)sharedBridge
{
    static H5GGLuaBridge* s = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ s = [[self alloc] init]; });
    return s;
}

- (instancetype)init
{
    if (self = [super init]) {
        _port = mach_task_self();
        _pid = getpid();
        _luaState = 0;
        _profile = @"none";
        _offsets = [NSMutableDictionary dictionary];
        _lastError = @"";
        _candidates = [NSMutableArray array];
        [self resetPointers];
    }
    return self;
}

- (void)resetPointers
{
    _gettop = NULL; _settop = NULL; _getglobal = NULL; _luaType = NULL;
    _tolstring = NULL; _tonumber = NULL; _loadstring = NULL; _pcallk = NULL;
    _pcall = NULL;
    _pushnumber = NULL; _pushstring = NULL; _pushnil = NULL;
    _gettable = NULL; _pop = NULL;
}

- (void)reset
{
    [self resetPointers];
    [_offsets removeAllObjects];
    [_candidates removeAllObjects];
    _luaState = 0;
    _helpersInstalled = NO;
    _profile = @"none";
    _symbolSource = @"none";
    _lastError = @"";
    _symtabDone = NO;
    _symtabFound = 0;
}

#pragma mark - Lua 版本

- (void)setLuaVersion:(NSString*)ver
{
    NSString* v = [ver isKindOfClass:NSString.class] ? ver.lowercaseString : @"auto";
    if ([v containsString:@"5.1"]) _luaVersion = 51;
    else if ([v containsString:@"5.2"]) _luaVersion = 52;
    else if ([v containsString:@"5.3"]) _luaVersion = 53;
    else _luaVersion = 0;
    // 版本只影响 pcall 的调用约定（5.1 = 4 参 lua_pcall；5.2+ = 6 参 lua_pcallk），
    // 在 executeCode 里按版本选择即可。v11 在这里重新 resolveFunctions，
    // 用户每点一次版本 chip 就重扫一遍全进程符号表 → 卡顿 + 崩溃，v12 移除。
}

- (NSString*)luaVersion
{
    if (_luaVersion == 51) return @"5.1";
    if (_luaVersion == 52) return @"5.2";
    if (_luaVersion == 53) return @"5.3";
    return @"auto";
}

- (void)setTargetPort:(mach_port_t)port pid:(pid_t)pid
{
    _port = port;
    _pid = pid;
}

- (BOOL)useProfile:(NSString*)name
{
    NSDictionary* p = nil;
    if ([name isEqualToString:@"sky-7.9"] || [name isEqualToString:@"sky"]) {
        p = H5GGProfileSky79();
    } else if ([name isEqualToString:@"sky-0.16.2"] || [name isEqualToString:@"sky162"] ||
               [name isEqualToString:@"sky-16.2"] || [name isEqualToString:@"sky-0.16"]) {
        p = H5GGProfileSky162();
    } else if ([name isEqualToString:@"generic"]) {
        p = @{ @"imageIndex":@(0), @"baseOffset":@(0) }; // 仅 dlsym 发现
    }
    if (!p) { _lastError = [NSString stringWithFormat:@"未知 profile: %@", name]; return NO; }
    [_offsets removeAllObjects];
    [_offsets addEntriesFromDictionary:p];
    _profile = name;
    return [self resolveFunctions];
}

- (BOOL)setOffsets:(NSDictionary*)offsets
{
    if (!H5GGValidateOffsets(offsets)) {
        _lastError = @"偏移表无效: 值必须为数字且小于 0x10000000";
        return NO;
    }
    [_offsets removeAllObjects];
    [_offsets addEntriesFromDictionary:offsets];
    _profile = @"custom";
    return [self resolveFunctions];
}

- (uint64_t)imageHeaderForIndex:(int)index
{
    // [v15.3] -1 = 主可执行文件（MH_EXECUTE，Sky-iOS-Gold）
    if (index == -1) {
        uint32_t n = _dyld_image_count();
        uint64_t first = 0;
        for (uint32_t i = 0; i < n; i++) {
            const struct mach_header_64* h =
                (const struct mach_header_64*)_dyld_get_image_header(i);
            if (!h || h->magic != MH_MAGIC_64) continue;
            if (!first) first = (uint64_t)h;
            if (h->filetype == MH_EXECUTE) return (uint64_t)h;
        }
        return first;
    }
    uint32_t n = _dyld_image_count();
    if (index < 0 || (uint32_t)index >= n) return 0;
    return (uint64_t)_dyld_get_image_header((uint32_t)index);
}

// 前向声明：符号表扫描同样需要校验地址可执行，避免拿到脏地址当函数指针
static BOOL H5GGIsExecutablePointer(uint64_t addr);
static BOOL H5GGIsReadableRange(uint64_t addr, uint64_t len);

// [v15] 函数序言签名校验：strip 掉符号表的游戏（如光遇 Sky-iOS-Gold）无法用
// dlsym/LC_SYMTAB 找到 lua_*，但函数机器码本身还在。我们对候选地址反汇编前几条
// 指令，用 lua_gettop/lua_settop/lua_type 的稳定序言特征判定"这里到底是不是 Lua API"，
// 通过校验才允许套用 profile 偏移 —— 这是 v11「盲目套偏移→跳飞崩溃」和
// v12「一律不套→桥接永远失败」之间的正确平衡点。
//
// Lua 5.2 lua_gettop(L) 在 arm64 上的典型序言（本项目对 Sky-iOS-Gold 反汇编实测）：
//   ldr x8, [x0, #0x10]      ; L->top
//   ldr x9, [x0, #0x20]      ; L->ci
//   ldr x9, [x9]             ; ci->func
//   sub x8, x8, x9
//   sub x8, x8, #0x10
//   lsr x0, x8, #4           ; return (top - ci->func - 1)
// 我们放宽为：前 6 条里出现 [x0,#0x10] 与 [x0,#0x20] 两次 ldr + 一次 sub(reg,reg)，
// 且结尾附近 lsr #4 / ret，避免不同编译器优化等级误判。
static BOOL H5GGLooksLikeLuaGettop(uint64_t addr)
{
    if (!H5GGIsExecutablePointer(addr)) return NO;
    const uint32_t* code = (const uint32_t*)(uintptr_t)addr;
    BOOL sawTop16 = NO, sawCi20 = NO, sawSub = NO, sawLsr4 = NO;
    for (int i = 0; i < 12; i++) {
        uint32_t w = code[i];
        // ldr Xt, [Xn, #imm12]  = 0xF9400000 | (imm12<<10) | (Rn<<5) | Rt
        if ((w & 0xFFC00000) == 0xF9400000) {
            int byteOff = (int)((w >> 10) & 0xFFF) * 8;    // 64 位 ldr，imm12 以 8 字节为单位
            int rn = (w >> 5) & 0x1F;
            if (rn == 0 && byteOff == 0x10) sawTop16 = YES;   // ldr Xt,[x0,#0x10] (L->top)
            if (rn == 0 && byteOff == 0x20) sawCi20  = YES;   // ldr Xt,[x0,#0x20] (L->ci)
        }
        // sub Xd, Xn, Xm (shifted reg) = 0x8B200000|...；sub(imm) = 0xD1000000|...
        if ((w & 0xFFE0FC00) == 0x8B200000 || (w & 0xFFC00000) == 0xD1000000) sawSub = YES;
        // lsr Xd, Xn, #4 = 0xD3400000 | (immr<<16)|(imms<<10)|...  immr=4,imms=63
        if ((w & 0xFFC00000) == 0xD3400000 && ((w >> 16) & 0x3F) == 4) sawLsr4 = YES;
        if (w == 0xD65F03C0) break;  // ret
    }
    return sawTop16 && sawCi20 && sawSub && sawLsr4;
}

// v11 崩溃根因（真实崩溃日志指向 -[H5GGRunner ensureContainer]，但桥接页"初始化"
// 还有第二条独立崩溃路径）：LC_SYMTAB 的 symoff / stroff 是**文件偏移**，
// 只有当该 image 的 __TEXT 从文件 0 偏移、且 __LINKEDIT 连续映射时才等于内存偏移。
// iOS 的 dyld shared cache 把成百上千个系统库合并映射，hdr + symoff 指向的地址
// 根本不是符号表 → 读 nlist / strtab 直接 EXC_BAD_ACCESS。
// 修复：① 跳过 /usr/lib、/System 与自身镜像；② 每段区间先用 mach_vm_region
// 验证「整段可读」；③ nsyms 上限 + 只比较 "lua_" 前缀；④ 整表只扫一次。
- (BOOL)imagePathIsSystem:(uint32_t)index
{
    const char* path = _dyld_get_image_name(index);
    if (!path) return YES;
    if (strncmp(path, "/usr/lib/", 9) == 0) return YES;
    if (strncmp(path, "/System/", 8) == 0) return YES;
    if (strncmp(path, "/Developer/", 11) == 0) return YES;
    if (strstr(path, "/H5GG")) return YES;          // 跳过自身
    if (strstr(path, "JavaScriptCore")) return YES;
    if (strstr(path, "WebKit")) return YES;
    return NO;
}

- (int)discoverFunctionsViaSymtab
{
    // 幂等：同一 profile 下重复调用直接复用上次结果，避免"初始化失败→退回 profile"
    // 时对全部镜像再扫一遍（v11 既卡顿又崩溃的放大器）。
    if (_symtabDone) return _symtabFound;

    int found = 0;
    uint32_t total = _dyld_image_count();

    for (uint32_t i = 0; i < total && found < 14; i++) {
        if ([self imagePathIsSystem:i]) continue;
        const struct mach_header_64* hdr =
            (const struct mach_header_64*)_dyld_get_image_header(i);
        if (!hdr || hdr->magic != MH_MAGIC_64) continue;
        if (hdr->filetype != MH_EXECUTE && hdr->filetype != MH_DYLIB) continue;
        if (hdr->ncmds == 0 || hdr->ncmds > 8192) continue;
        if (hdr->sizeofcmds == 0 || hdr->sizeofcmds > (16u << 20)) continue;
        intptr_t slide = _dyld_get_image_vmaddr_slide(i);

        // load commands 自身必须可读，否则下面的指针游走就是野指针
        if (!H5GGIsReadableRange((uint64_t)hdr, sizeof(struct mach_header_64) + hdr->sizeofcmds))
            continue;

        const struct symtab_command* symtab = NULL;
        const uint8_t* cmdPtr = (const uint8_t*)(hdr + 1);
        const uint8_t* cmdEnd = cmdPtr + hdr->sizeofcmds;
        for (uint32_t c = 0; c < hdr->ncmds; c++) {
            if (cmdPtr + sizeof(struct load_command) > cmdEnd) break;
            const struct load_command* lc = (const struct load_command*)cmdPtr;
            if (lc->cmdsize < sizeof(struct load_command)) break;
            if (cmdPtr + lc->cmdsize > cmdEnd) break;
            if (lc->cmd == LC_SYMTAB) { symtab = (const struct symtab_command*)lc; break; }
            cmdPtr += lc->cmdsize;
        }
        if (!symtab || !symtab->nsyms || !symtab->strsize) continue;
        if (symtab->nsyms > 800000) continue;                 // 防御畸形/超大声符号表
        if (symtab->symoff < 0x1000 || symtab->stroff < 0x1000) continue;

        uint64_t symBytes = (uint64_t)symtab->nsyms * sizeof(struct nlist_64);
        uint64_t symAddr  = (uint64_t)hdr + symtab->symoff;
        uint64_t strAddr  = (uint64_t)hdr + symtab->stroff;
        if (!H5GGIsReadableRange(symAddr, symBytes)) continue;
        if (!H5GGIsReadableRange(strAddr, symtab->strsize)) continue;

        const struct nlist_64* syms = (const struct nlist_64*)symAddr;
        const char* strtab = (const char*)strAddr;

        for (uint32_t k = 0; k < symtab->nsyms; k++) {
            uint32_t strx = syms[k].n_un.n_strx;
            if (!strx || strx >= symtab->strsize) continue;
            if ((syms[k].n_type & N_TYPE) != N_SECT) continue;
            const char* raw = strtab + strx;
            if (raw[0] != '_') continue;
            const char* nm = raw + 1;
            // 先按前缀过滤，避免对每个符号都做 strcmp
            if (nm[0] != 'l' || nm[1] != 'u' || nm[2] != 'a' || nm[3] != '_') continue;

            uint64_t addr = (uint64_t)syms[k].n_value + (uint64_t)slide;
            if (!H5GGIsExecutablePointer(addr)) continue;

#define H5GG_SYM(field, literal) \
            if (!(field) && strcmp(nm, literal) == 0) { \
                (field) = (__typeof__(field))(uintptr_t)addr; found++; continue; \
            }
            H5GG_SYM(_gettop,     "lua_gettop")
            H5GG_SYM(_settop,     "lua_settop")
            H5GG_SYM(_getglobal,  "lua_getglobal")
            H5GG_SYM(_luaType,    "lua_type")
            H5GG_SYM(_tolstring,  "lua_tolstring")
            H5GG_SYM(_tonumber,   "lua_tonumber")
            H5GG_SYM(_loadstring, "luaL_loadstring")
            H5GG_SYM(_pcallk,     "lua_pcallk")
            H5GG_SYM(_pcall,      "lua_pcall")
            H5GG_SYM(_pushnumber, "lua_pushnumber")
            H5GG_SYM(_pushstring, "lua_pushstring")
            H5GG_SYM(_pushnil,    "lua_pushnil")
            H5GG_SYM(_gettable,   "lua_gettable")
#undef H5GG_SYM
        }
    }
    _symtabDone = YES;
    _symtabFound = found;
    if (found > 0) {
        _symbolSource = @"symtab";
        // 只找到 lua_pcall（没有 k）→ 基本可判定是 5.1
        if (!_pcallk && _pcall && _luaVersion == 0) _luaVersion = 51;
        if (!_pcall && _pcallk && _luaVersion == 0) _luaVersion = 52;   // 5.2/5.3 共用 pcallk
    }
    return found;
}

- (int)discoverFunctionsViaDlsym
{
    int found = 0;
#define TRY_DLSYM(field, name) do { \
    if (!(field)) { void* p = dlsym(RTLD_DEFAULT, name); if (p) { (field) = (__typeof__(field))p; found++; } } \
} while(0)
    TRY_DLSYM(_gettop,     "lua_gettop");
    TRY_DLSYM(_settop,     "lua_settop");
    TRY_DLSYM(_getglobal,  "lua_getglobal");
    TRY_DLSYM(_luaType,    "lua_type");
    TRY_DLSYM(_tolstring,  "lua_tolstring");
    TRY_DLSYM(_tonumber,   "lua_tonumber");
    TRY_DLSYM(_loadstring, "luaL_loadstring");
    TRY_DLSYM(_pcallk,     "lua_pcallk");
    if (!_pcallk) TRY_DLSYM(_pcallk, "lua_pcall");
    TRY_DLSYM(_pushnumber, "lua_pushnumber");
    TRY_DLSYM(_pushstring, "lua_pushstring");
    TRY_DLSYM(_pushnil,    "lua_pushnil");
    TRY_DLSYM(_gettable,   "lua_gettable");
    TRY_DLSYM(_pop,        "lua_pop");
#undef TRY_DLSYM
    return found;
}

// 校验函数指针是否落在可读且可执行的内核区域。
// 畸形偏移会产生指向随机内存的野指针，直接调用会 EXC_BAD_ACCESS 崩溃；
// 这里在赋值前拦截，把它降级为「解析失败」而不是让脚本崩溃。
static BOOL H5GGIsExecutablePointer(uint64_t addr){
    if (!addr) return NO;
    mach_vm_address_t region = (mach_vm_address_t)(addr & ~0xFFFULL);
    mach_vm_size_t size = 0;
    vm_region_basic_info_data_64_t info;
    mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
    mach_port_t object = MACH_PORT_NULL;
    kern_return_t kr = mach_vm_region(mach_task_self(), &region, &size,
                        VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &count, &object);
    if (kr != KERN_SUCCESS) return NO;
    // 必须可执行；对 __TEXT 段也要求可读
    return (info.protection & VM_PROT_EXECUTE) && (info.protection & VM_PROT_READ);
}

// 逐段校验 [addr, addr+len) 全部落在「可读」的 vm region 内。
// 这是符号表扫描的安全闸门：dyld shared cache 里的 image 用 hdr+symoff 得到的
// 地址往往没有映射，直接解引用必然 EXC_BAD_ACCESS，先校验再读才不会崩。
static BOOL H5GGIsReadableRange(uint64_t addr, uint64_t len)
{
    if (!addr || !len) return NO;
    uint64_t end = addr + len;
    if (end < addr) return NO;
    uint64_t cur = addr & ~0xFFFULL;
    int guard = 0;
    while (cur < end && guard++ < 1024) {
        mach_vm_address_t region = (mach_vm_address_t)cur;
        mach_vm_size_t size = 0;
        vm_region_basic_info_data_64_t info;
        mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
        mach_port_t object = MACH_PORT_NULL;
        kern_return_t kr = mach_vm_region(mach_task_self(), &region, &size,
                                          VM_REGION_BASIC_INFO_64,
                                          (vm_region_info_t)&info, &count, &object);
        if (kr != KERN_SUCCESS || size == 0) return NO;
        if (region > cur) return NO;                    // 中间有未映射的空洞
        if (!(info.protection & VM_PROT_READ)) return NO;
        cur = region + size;
    }
    return cur >= end;
}

// 从栈顶安全地取出 Lua 错误信息：先判类型，避免对 number/userdata 误用 tolstring，
// 并用长度构造字符串以兼容内嵌 NUL / 非 UTF8 字节，避免异常。
static NSString* H5GGSafeLuaError(void* L, H5GG_lua_tolstring_t tolstring,
                                  H5GG_lua_type_t luaType, NSString* fallback)
{
    if (!L || !tolstring) return fallback;
    int ty = luaType ? luaType(L, -1) : H5GG_LUA_TSTRING;
    if (ty != H5GG_LUA_TSTRING && ty != H5GG_LUA_TNUMBER) return fallback;
    size_t len = 0;
    const char* msg = tolstring(L, -1, &len);
    if (!msg) return fallback;
    NSString* s = [[NSString alloc] initWithBytes:msg length:len encoding:NSUTF8StringEncoding];
    return s.length ? s : fallback;
}

- (BOOL)resolveFunctions
{
    _symbolSource = @"none";

    // 1) dlsym：游戏导出 lua_* 时最稳妥
    int viaDlsym = [self discoverFunctionsViaDlsym];
    if (viaDlsym > 0) _symbolSource = @"dlsym";

    // 2) Mach-O 符号表（LC_SYMTAB）：静态链入、未导出但未 strip 的情况
    if (!_gettop || !_settop || !_getglobal || !_loadstring || (!_pcallk && !_pcall)) {
        if ([self discoverFunctionsViaSymtab] > 0) _symbolSource = @"symtab";
    }

    // [v15.3] 验证性 profile 回退（按版本优先级）：符号被 strip（光遇等）时
    // dlsym/symtab 都是 0，遍历主可执行文件用相对偏移定位候选 gettop，函数序言
    // 签名校验通过才采用整套偏移，杜绝「盲套偏移→跳飞崩溃」。
    // 优先 0.16.2（gettop 0x02BE002C），再回退 7.9（0x2CEF53C）。
    if (!_gettop && !_offsets[@"gettop"]) {
        NSArray* profiles = @[ H5GGProfileSky162(), H5GGProfileSky79() ];
        NSArray* names = @[ @"sky-0.16.2", @"sky-7.9" ];
        uint64_t mainHdr = [self imageHeaderForIndex:-1];
        BOOL matched = NO;
        for (NSUInteger pi = 0; pi < profiles.count && !matched; pi++) {
            NSDictionary* sky = profiles[pi];
            uint64_t gettopOff = [sky[@"gettop"] unsignedLongLongValue];
            // 先试主可执行文件（0.16.2 的 RVA 都相对它）
            uint64_t cand = mainHdr + gettopOff;
            if (mainHdr && H5GGLooksLikeLuaGettop(cand)) {
                NSMutableDictionary* p = [sky mutableCopy];
                p[@"imageIndex"] = @(-1);            // -1 = 主可执行文件
                [_offsets removeAllObjects];
                [_offsets addEntriesFromDictionary:p];
                _profile = names[pi];
                if ([_profile containsString:@"0.16"]) _luaVersion = 52;
                matched = YES;
            } else {
                // 再兼容遍历其它非系统 image（旧版本游戏把 Lua 链入 dylib）
                uint32_t n = _dyld_image_count();
                for (uint32_t i = 0; i < n && !matched; i++) {
                    if ([self imagePathIsSystem:i]) continue;
                    const struct mach_header_64* hdr =
                        (const struct mach_header_64*)_dyld_get_image_header(i);
                    if (!hdr || hdr->magic != MH_MAGIC_64) continue;
                    uint64_t c = (uint64_t)hdr + gettopOff;
                    if (H5GGLooksLikeLuaGettop(c)) {
                        NSMutableDictionary* p = [sky mutableCopy];
                        p[@"imageIndex"] = @((int)i);
                        [_offsets removeAllObjects];
                        [_offsets addEntriesFromDictionary:p];
                        _profile = names[pi];
                        if ([_profile containsString:@"0.16"]) _luaVersion = 52;
                        matched = YES;
                    }
                }
            }
        }
    }

    // 3) profile / 自定义偏移兜底（相对 image header）
    int idx = (int)[_offsets[@"imageIndex"] integerValue];
    uint64_t base = [self imageHeaderForIndex:idx];
    uint64_t baseOff = [_offsets[@"baseOffset"] unsignedLongLongValue];
    if (base) base += baseOff;

#define RESOLVE(field, keystr) do { \
    if (!(field) && base) { \
        NSString* _k = [NSString stringWithUTF8String:keystr]; \
        NSNumber* off = _offsets[_k]; \
        if (off && [off isKindOfClass:NSNumber.class]) { \
            uint64_t _a = base + [off unsignedLongLongValue]; \
            if (H5GGIsExecutablePointer(_a)) { \
                (field) = (__typeof__(field))(uintptr_t)_a; \
            } \
        } \
    } \
} while(0)
    RESOLVE(_gettop,     "gettop");
    RESOLVE(_settop,     "settop");
    RESOLVE(_getglobal,  "getglobal");
    RESOLVE(_luaType,    "type");
    RESOLVE(_tolstring,  "tolstring");
    RESOLVE(_tonumber,   "tonumber");
    RESOLVE(_loadstring, "loadstring");
    RESOLVE(_pcallk,     "pcallk");
    RESOLVE(_pcall,      "pcall");
    if (!_pcallk) RESOLVE(_pcallk, "dostring");
#undef RESOLVE

    BOOL hasCall = (_pcallk != NULL) || (_pcall != NULL);
    if ([_symbolSource isEqualToString:@"none"] &&
        (_gettop || _settop || _getglobal || _loadstring)) _symbolSource = @"offsets";
    BOOL ok = _gettop && _settop && _getglobal && _luaType && _tolstring &&
              _loadstring && hasCall;

    if (!ok) {
        NSMutableArray* missing = [NSMutableArray array];
        if (!_gettop) [missing addObject:@"gettop"];
        if (!_settop) [missing addObject:@"settop"];
        if (!_getglobal) [missing addObject:@"getglobal"];
        if (!_luaType) [missing addObject:@"type"];
        if (!_tolstring) [missing addObject:@"tolstring"];
        if (!_loadstring) [missing addObject:@"loadstring"];
        if (!hasCall) [missing addObject:@"pcall/pcallk"];
        _lastError = [NSString stringWithFormat:
            @"Lua 函数解析不完整（缺少 %@）。该游戏的 Lua 常被静态链入并 strip，"
             "请先在「版本」里选择游戏使用的 Lua 版本（光遇=5.2），"
             "仍失败则需按版本填入自定义偏移。",
            [missing componentsJoinedByString:@", "]];
    } else {
        _lastError = @"";
    }
    return ok;
}

// 读取目标进程内存（注入模式等价于读自身）
static BOOL H5GGReadMem(mach_port_t port, uint64_t addr, void* buf, size_t len)
{
    if (!addr) return NO;
    mach_vm_size_t out = 0;
    kern_return_t kr = mach_vm_read_overwrite(port, (mach_vm_address_t)addr,
                                              (mach_vm_size_t)len,
                                              (mach_vm_address_t)buf, &out);
    return kr == KERN_SUCCESS && out == len;
}

// [v15.3] 区域保护校验（复刻光遇 RegionHasProtection）
static BOOL H5GGRegionHasProtection(uint64_t address, vm_prot_t protection)
{
    if (!address) return NO;
    mach_vm_address_t region = (mach_vm_address_t)address;
    mach_vm_size_t regionSize = 0;
    vm_region_basic_info_data_64_t info;
    memset(&info, 0, sizeof(info));
    mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
    mach_port_t object = MACH_PORT_NULL;
    kern_return_t kr = mach_vm_region(mach_task_self(), &region, &regionSize,
                        VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &count, &object);
    if (object != MACH_PORT_NULL) mach_port_deallocate(mach_task_self(), object);
    return kr == KERN_SUCCESS && region <= address && address < region + regionSize &&
           (info.protection & protection) == protection;
}

// [v15.3] 光遇 0.16.2 完整验证（复刻 ValidateLuaMainState 返回 0 的判定）
// 校验：结构布局 + stackLast 精确等式 + 三段内存保护 + mainThread==candidate
//       + versionAddress==header+VersionRva + version==502.0
// 只有全部吻合才认定是游戏主 lua_State，从根本上杜绝「假候选→执行→崩溃」。
static BOOL H5GGValidateSky162State(uint64_t candidate, uint64_t header)
{
    H5GGLuaStateProbe s;
    memset(&s, 0, sizeof(s));
    if ((candidate & 0x7) || !H5GGReadMem(mach_task_self(), candidate, &s, sizeof(s))) return NO;
    if (s.tt != H5GG_LUA_TTHREAD) return NO;
    if (s.stackSize < 20 || s.stackSize > (1 << 20)) return NO;
    if (!s.global || !s.stack || !s.top || !s.stackLast || !s.callInfo ||
        s.stack > s.top || s.top > s.stackLast + 5 * 16 || s.stackLast < s.stack) return NO;
    uint64_t expectedStackLast = s.stack + (uint64_t)(s.stackSize - 5) * 16;
    if (s.stackLast != expectedStackLast) return NO;
    if (!H5GGRegionHasProtection(s.global, VM_PROT_READ) ||
        !H5GGRegionHasProtection(s.stack, VM_PROT_READ | VM_PROT_WRITE) ||
        !H5GGRegionHasProtection(s.callInfo, VM_PROT_READ)) return NO;
    uint64_t mainThread = 0, versionAddress = 0;
    double version = 0.0;
    if (!H5GGReadMem(mach_task_self(), s.global + kSky162GlobalMainThreadOff, &mainThread, 8) ||
        !H5GGReadMem(mach_task_self(), s.global + kSky162GlobalVersionOff, &versionAddress, 8) ||
        !H5GGReadMem(mach_task_self(), versionAddress, &version, 8)) return NO;
    if (mainThread != candidate) return NO;
    if (versionAddress != header + kSky162VersionRva || version != 502.0) return NO;
    return YES;
}

// [v15.3] 通过 game 单例直链查找 lua_State（光遇 FindLuaMainState 第一步）
// header + SingletonRva -> gameObject -> gameObject + LuaStateOffset -> lua_State
static uint64_t H5GGFindSky162StateDirect(uint64_t header)
{
    uint64_t slot = header + kSky162SingletonRva;
    if (!H5GGIsReadableRange(slot, 8)) return 0;
    uint64_t gameObject = 0, candidate = 0;
    if (!H5GGReadMem(mach_task_self(), slot, &gameObject, 8) || !gameObject) return 0;
    if (!H5GGReadMem(mach_task_self(), gameObject + kSky162LuaStateOffset, &candidate, 8)) return 0;
    if (H5GGValidateSky162State(candidate, header)) return candidate;
    return 0;
}

// lua_State 结构探针 —— [v15.3 关键修复]
// 光遇 0.16.2 注入源码 FloatingWindowDylib.mm 的 LuaStateProbe 权威布局（arm64）：
//   +0  next (uintptr_t)          ← 旧代码在此读 tt，把 next 指针低字节当成类型！
//   +8  type (uint8_t)            ← 真正的 CommonHeader.tt，LUA_TTHREAD = 8
//   +9  marked, +10 status, +11..15 padding
//   +16 top, +24 global, +32 callInfo, +40 oldProgramCounter,
//   +48 stackLast, +56 stack, +64 stackSize (int32)
// 截图「lua_State 类型字节异常（112 ≠ 8）」正是旧探针按 +0 取 next 低字节(0x70=112)
// 误判候选导致的：扫描器用错偏移找到假候选，验证器用 +8 当然校验失败；若跳过验证直接
// 执行就会把假地址当 lua_State 调用 → EXC_BAD_ACCESS 崩溃。这里统一为权威布局。
typedef struct _H5GGLuaStateProbe {
    uint64_t next;        // +0
    uint8_t  tt;          // +8  common header type (LUA_TTHREAD=8)
    uint8_t  marked;      // +9
    uint8_t  status;      // +10
    uint8_t  _pad[5];     // +11..15
    uint64_t top;         // +16
    uint64_t global;      // +24
    uint64_t callInfo;    // +32
    uint64_t oldPC;       // +40
    uint64_t stackLast;   // +48
    uint64_t stack;       // +56
    int32_t  stackSize;   // +64
} H5GGLuaStateProbe;

// 复刻光遇 ValidateLuaMainState 的结构判定（不含版本地址——那需要 image header，
// 由更强的 H5GGValidateStateFull 处理）。这里做纯结构级筛选：tt==8、栈指针关系、
// stackSize 合理、指针可读，足够作为扫描候选；最终有效性由完整校验 + game 全局确认。
static BOOL H5GGLooksLikeLuaState(uint64_t addr, mach_port_t port)
{
    if (addr & 0x7) return NO; // 8 字节对齐
    H5GGLuaStateProbe s;
    memset(&s, 0, sizeof(s));
    if (!H5GGReadMem(port, addr, &s, sizeof(s))) return NO;
    if (s.tt != H5GG_LUA_TTHREAD) return NO;          // +8，权威位置
    if (s.stackSize < 20 || s.stackSize > (1 << 20)) return NO;
    if (!s.global || !s.stack || !s.top || !s.stackLast || !s.callInfo) return NO;
    if (s.stack > s.top || s.top > s.stackLast + 5 * 16 || s.stackLast < s.stack) return NO;
    return YES;
}

- (int)scanForLuaStates:(int)maxStates
{
    [_candidates removeAllObjects];
    // 防畸形输入：负数/零归默认值，超大值截断，避免长时间扫描阻塞主线程
    if (maxStates <= 0) maxStates = 16;
    if (maxStates > 4096) maxStates = 4096;

    // [v15.3] 光遇 0.16.2：优先走 game 单例直链，精确验证通过就直接返回，
    // 不做全内存盲扫（既快又不会误判假候选）。
    if (_luaVersion == 52 && ([_profile containsString:@"0.16"] || [_profile containsString:@"162"])) {
        uint64_t header = [self imageHeaderForIndex:-1];
        uint64_t direct = header ? H5GGFindSky162StateDirect(header) : 0;
        if (direct) {
            [_candidates addObject:@(direct)];
            _lastError = @"";
            return 1;
        }
    }

    mach_port_t port = _port;
    mach_vm_address_t address = 0;
    mach_vm_size_t size = 0;
    uint64_t scanned = 0;
    uint64_t budget = 600000;             // 探针上限：约 0.3~0.8s，避免冻住主线程
    uint64_t bytesSeen = 0;

    // 扫描可读/可写的数据段区域（跳过 __TEXT 执行段）
    while (_candidates.count < (NSUInteger)maxStates && scanned < budget) {
        // 关键 bug（v11）：count / object 在循环外只初始化一次，
        // 第一次调用后 count 会被内核改写，后面每次都传错长度 → 只扫到第一个 region。
        vm_region_basic_info_data_64_t info;
        memset(&info, 0, sizeof(info));
        mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
        mach_port_t object = MACH_PORT_NULL;

        kern_return_t kr = mach_vm_region(port, &address, &size,
                                          VM_REGION_BASIC_INFO_64,
                                          (vm_region_info_t)&info, &count, &object);
        if (kr != KERN_SUCCESS || size == 0) break;
        bytesSeen += size;

        BOOL usable = (info.protection & VM_PROT_READ) &&
                      (info.protection & VM_PROT_WRITE);
        // lua_State 只会出现在堆/数据段：1GB 以上的巨型映射（图形缓冲）直接跳过
        if (usable && size <= (512ULL << 20)) {
            uint64_t step = 0x10;
            for (uint64_t off = 0; off + sizeof(H5GGLuaStateProbe) <= size; off += step) {
                uint64_t addr = address + off;
                if (H5GGLooksLikeLuaState(addr, port)) {
                    [_candidates addObject:@(addr)];
                    if (_candidates.count >= (NSUInteger)maxStates) break;
                }
                scanned++;
                if (scanned >= budget) break;
            }
        }
        address += size;
    }

    if (!_candidates.count) {
        _lastError = [NSString stringWithFormat:
            @"未发现候选 lua_State（已扫描 %.0f MB / %llu 个探针）。"
             "可先「初始化」解析符号，或手动填入 lua_State 地址。",
            bytesSeen / 1048576.0, (unsigned long long)scanned];
    } else {
        _lastError = @"";
    }
    return (int)_candidates.count;
}

- (BOOL)setLuaState:(uint64_t)address
{
    if (address == 0) { _luaState = 0; return YES; }
    if (!H5GGLooksLikeLuaState(address, _port)) {
        _lastError = [NSString stringWithFormat:@"地址 0x%llX 不符合 lua_State 结构特征", address];
        return NO;
    }
    _luaState = address;
    _lastError = @"";
    return YES;
}

- (BOOL)validateCurrentState
{
    if (!_luaState) { _lastError = @"未设置 lua_State"; return NO; }
    if (!_getglobal || !_luaType || !_settop || !_tolstring) {
        _lastError = @"Lua 函数指针未就绪"; return NO;
    }
    // 注入模式（同地址空间）才可直接调用；跨进程拒绝执行
    if (_port != mach_task_self()) {
        _lastError = @"跨进程模式不支持直接执行宿主 Lua 函数（请注入到目标进程）";
        return NO;
    }
    // [v15.3] 结构校验（读内存）任意线程可做，不依赖具体执行线程。
    void* L = (void*)(uintptr_t)_luaState;
    if (_luaVersion == 52 && ([_profile containsString:@"0.16"] || [_profile containsString:@"162"])) {
        uint64_t header = [self imageHeaderForIndex:-1];
        if (!H5GGValidateSky162State(_luaState, header)) {
            _lastError = @"lua_State 未通过 0.16.2 精确校验（版本地址/主线程自引用不符）";
            return NO;
        }
    } else if (![self probeStateLayout:L]) {
        return NO;
    }

    // getglobal/type 是真实 Lua 调用，必须在正确的 Lua 线程执行。
    CFRunLoopRef grl = [self gameRunLoopForBridge];
    __block int ty = H5GG_LUA_TNIL;
    dispatch_block_t work = ^{
        int top = _gettop(L);
        _getglobal(L, "game");
        ty = _luaType(L, -1);
        _settop(L, top);
    };
    if (grl) {
        if (!H5GGRunOnGameSync(grl, work, 4.0)) { _lastError = @"验证超时：游戏主线程无响应"; return NO; }
    } else if ([NSThread isMainThread]) {
        work();
    } else {
        if (!H5GGRunOnMainSync(work, 4.0)) { _lastError = @"验证超时：主线程无响应"; return NO; }
    }
    BOOL ok = ty > H5GG_LUA_TNIL;
    _lastError = ok ? @"" : @"该 lua_State 中不存在 game 全局（可能不是游戏主状态）";
    return ok;
}

// [v13] 从《光遇》注入源码学来的结构校验：
//   lua_State 只靠"能不能读出 game 全局"来判断太弱 —— 随便一个可读指针都可能蒙对。
//   这里按 Lua 5.2 在 arm64 上的固定布局做保守校验（type / stackSize / 指针区间）。
//   刻意不做 stackLast 的精确等式：不同编译选项下 EXTRA_STACK 可能不同，误杀真状态
//   比漏判更糟。其他 Lua 版本布局不同，直接跳过。
- (BOOL)probeStateLayout:(void*)L
{
    if (_luaVersion != 52) return YES;
    const uint64_t addr = (uint64_t)L;
    if (!H5GGIsReadableRange(addr, 96)) {
        _lastError = @"lua_State 指针不可读";
        return NO;
    }
    const uint8_t* p = (const uint8_t*)L;
    uint8_t tt = p[8];                       // CommonHeader: next(8) + tt(1)
    if (tt != 8) {                            // LUA_TTHREAD
        _lastError = [NSString stringWithFormat:@"lua_State 类型字节异常（%u ≠ 8）", tt];
        return NO;
    }
    int stackSize = 0;
    memcpy(&stackSize, p + 64, sizeof(int));
    if (stackSize < 20 || stackSize > (1 << 20)) {
        _lastError = [NSString stringWithFormat:@"lua_State 栈容量异常（%d）", stackSize];
        return NO;
    }
    uint64_t top = 0, global = 0, stack = 0, stackLast = 0;
    memcpy(&top, p + 16, 8);
    memcpy(&global, p + 24, 8);
    memcpy(&stack, p + 56, 8);
    memcpy(&stackLast, p + 48, 8);
    if (!global || !stack || !top || !stackLast ||
        stack > top || top > stackLast + 5 * 16) {
        _lastError = @"lua_State 栈指针区间非法";
        return NO;
    }
    if (!H5GGIsReadableRange(global, 64)) {
        _lastError = @"lua_State->global 不可读";
        return NO;
    }
    return YES;
}

// [v15.3] 懒加载游戏 runloop。仅 0.16.2 profile + 注入模式时才需要；
// 找不到就返回 NULL，调用方退化为 UI 主线程（保持旧版本兼容）。
- (CFRunLoopRef)gameRunLoopForBridge
{
    if (_gameLoopResolved) return _gameRunLoop;
    _gameLoopResolved = YES;
    if (_port == mach_task_self() &&
        (_luaVersion == 52) &&
        ([_profile containsString:@"0.16"] || [_profile containsString:@"162"])) {
        _gameRunLoop = H5GGFindGameRunLoop();
    }
    return _gameRunLoop;
}

- (NSDictionary*)status
{
    NSMutableDictionary* d = [NSMutableDictionary dictionary];
    d[@"profile"] = _profile ?: @"none";
    d[@"state"] = [NSString stringWithFormat:@"0x%llX", _luaState];
    d[@"pid"] = @(_pid);
    d[@"inProcess"] = @(_port == mach_task_self());
    d[@"candidates"] = @(_candidates.count);
    // [v15.1] 把候选地址一并返回，否则用户只看到"扫描到 N 个"却拿不到具体地址，
    // 无法填进桥接页的「设置State」输入框。
    NSMutableArray* candidateList = [NSMutableArray arrayWithCapacity:_candidates.count];
    for (NSNumber* num in _candidates) {
        [candidateList addObject:[NSString stringWithFormat:@"0x%llX", num.unsignedLongLongValue]];
    }
    d[@"candidateList"] = candidateList;
    d[@"functionsReady"] = @(_gettop && _settop && _getglobal && _luaType && _tolstring && _loadstring && (_pcallk || _pcall));
    d[@"helpersInstalled"] = @(_helpersInstalled);
    d[@"error"] = _lastError ?: @"";
    // [v11] 诊断字段：让 UI 能明确告诉用户"卡在哪一步"
    d[@"luaVersion"] = [self luaVersion];
    d[@"symbolSource"] = _symbolSource ?: @"none";
    int resolved = 0;
    if (_gettop) resolved++; if (_settop) resolved++; if (_getglobal) resolved++;
    if (_luaType) resolved++; if (_tolstring) resolved++; if (_tonumber) resolved++;
    if (_loadstring) resolved++; if (_pcallk || _pcall) resolved++;
    if (_pushnumber) resolved++; if (_pushstring) resolved++; if (_pushnil) resolved++;
    if (_gettable) resolved++;
    d[@"resolved"] = @(resolved);
    d[@"resolvedTotal"] = @(12);
    // [v15.3] 核心 7 函数（ExecuteLuaProgram 真正需要的）单独统计，
    // 0.16.2 只需这 7 个即可执行；避免「8/12 看似不全是错地址」的误导。
    int core = 0;
    if (_gettop) core++; if (_settop) core++; if (_getglobal) core++;
    if (_luaType) core++; if (_tolstring) core++; if (_loadstring) core++;
    if (_pcallk || _pcall) core++;
    d[@"coreResolved"] = @(core);
    d[@"coreTotal"] = @(7);
    return d;
}

#pragma mark - 执行

// 同步切主线程执行（带超时）。游戏 Lua 状态是主线程状态，从 WebThread 直接调用
// 会和正在跑帧逻辑的主线程抢同一个 lua_State → 栈错乱 / 崩溃。
// 这里用带超时的信号量：即使主线程正阻塞在同步 JS 调用里，也只返回错误，不死锁。
static BOOL H5GGRunOnMainSync(dispatch_block_t block, NSTimeInterval timeout)
{
    if (!block) return NO;
    if ([NSThread isMainThread]) { block(); return YES; }
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    dispatch_async(dispatch_get_main_queue(), ^{
        block();
        dispatch_semaphore_signal(sem);
    });
    return dispatch_semaphore_wait(sem,
        dispatch_time(DISPATCH_TIME_NOW, (int64_t)(timeout * NSEC_PER_SEC))) == 0;
}

// [v15.3 核心崩溃修复] 找到游戏名为 "MainThread" 的 pthread 的 CFRunLoop。
// 光遇 0.16.2 的 lua_State 属于游戏主线程，不是 UI 主线程。旧代码把 Lua 调用
// marshal 到 dispatch_get_main_queue（UI 线程），在错误线程操作游戏 lua_State
// 会与帧逻辑抢栈 → EXC_BAD_ACCESS / 卡死崩溃。权威注入源码用 _CFRunLoopGet0 +
// CFRunLoopPerformBlock 在游戏 MainThread 上执行，这里完整复刻。
typedef CFRunLoopRef (*H5GG_CFRunLoopGetForThreadFn)(pthread_t);
static pthread_t sGameThread = (pthread_t)0;
static CFRunLoopRef H5GGFindGameRunLoop(void)
{
    H5GG_CFRunLoopGetForThreadFn getRunLoop =
        (H5GG_CFRunLoopGetForThreadFn)dlsym(RTLD_DEFAULT, "_CFRunLoopGet0");
    if (!getRunLoop) return NULL;
    thread_act_array_t threads = NULL;
    mach_msg_type_number_t threadCount = 0;
    if (task_threads(mach_task_self(), &threads, &threadCount) != KERN_SUCCESS) return NULL;
    CFRunLoopRef result = NULL;
    for (mach_msg_type_number_t i = 0; i < threadCount; i++) {
        pthread_t th = pthread_from_mach_thread_np(threads[i]);
        char name[64] = {};
        if (th && pthread_getname_np(th, name, sizeof(name)) == 0 &&
            strcmp(name, "MainThread") == 0) {
            CFRunLoopRef rl = getRunLoop(th);
            if (rl) { result = (CFRunLoopRef)CFRetain(rl); sGameThread = th; }
        }
        mach_port_deallocate(mach_task_self(), threads[i]);
        if (result) {
            for (++i; i < threadCount; i++) mach_port_deallocate(mach_task_self(), threads[i]);
            break;
        }
    }
    vm_deallocate(mach_task_self(), (vm_address_t)threads, threadCount * sizeof(thread_t));
    return result;
}

// 在游戏线程同步执行 block（带超时）。若没有游戏 runloop 或非 0.16.2 场景，
// 退化为 UI 主线程执行（兼容旧行为）。
static BOOL H5GGRunOnGameSync(CFRunLoopRef rl, dispatch_block_t block, NSTimeInterval timeout)
{
    if (!block) return NO;
    if (!rl) {
        if ([NSThread isMainThread]) { block(); return YES; }
        return H5GGRunOnMainSync(block, timeout);
    }
    // 已经在游戏线程则直接执行，避免 PerformBlock 排队 + 等待信号量自死锁。
    if (sGameThread && pthread_equal(pthread_self(), sGameThread)) { block(); return YES; }
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    CFRetain(rl);
    CFRunLoopPerformBlock(rl, kCFRunLoopCommonModes, ^{
        @autoreleasepool {
            block();
            dispatch_semaphore_signal(sem);
        }
        CFRelease(rl);
    });
    CFRunLoopWakeUp(rl);
    return dispatch_semaphore_wait(sem,
        dispatch_time(DISPATCH_TIME_NOW, (int64_t)(timeout * NSEC_PER_SEC))) == 0;
}

- (NSString*)executeCode:(NSString*)code
{
    // 前置检查在任意线程均可（只读 ivar）；实际应用要保证在正确的 Lua 线程执行。
    NSString* safeCode = H5GGSanitizeCode(code);
    if (!safeCode) return @"代码为空或类型无效（需非空字符串，且长度 < 1MB）";
    if (!_luaState) return @"未设置 lua_State（先 luaBridgeScan / luaBridgeSetState）";
    if (!_gettop || !_settop || !_loadstring || (!_pcallk && !_pcall) || !_tolstring) {
        return @"Lua 函数指针未就绪（先 luaBridgeInit / luaBridgeSetOffsets / luaBridgeDlsym）";
    }
    if (_port != mach_task_self()) {
        return @"跨进程模式不支持直接执行宿主 Lua 函数（请注入到目标进程）";
    }

    // [v15.3] 关键：0.16.2 的 lua_State 属于游戏 MainThread，必须在它的 CFRunLoop
    // 上执行；否则与帧逻辑抢栈 → 崩溃。非该 profile 时退回 UI 主线程（旧行为）。
    CFRunLoopRef grl = [self gameRunLoopForBridge];
    __block NSString* error = @"";
    dispatch_block_t work = ^{
        void* L = (void*)(uintptr_t)_luaState;
        __block int oldTop = 0;
        @synchronized (self) {
        @try {
            oldTop = _gettop(L);
            // 复刻反汇编 ExecuteLuaProgram：loadstring → pcall → 取错 → 恢复栈
            int st = _loadstring(L, safeCode.UTF8String);
            if (st != 0) {
                error = H5GGSafeLuaError(L, _tolstring, _luaType, @"loadstring 编译失败");
            } else {
                if (_luaVersion == 51 && _pcall)      st = _pcall(L, 0, H5GG_LUA_MULTRET, 0);
                else if (_pcallk)                     st = _pcallk(L, 0, H5GG_LUA_MULTRET, 0, NULL, NULL);
                else                                  st = _pcall(L, 0, H5GG_LUA_MULTRET, 0);
                if (st != 0) {
                    error = H5GGSafeLuaError(L, _tolstring, _luaType, @"pcall 执行失败");
                }
            }
        }
        @catch (NSException* ex) {
            error = [NSString stringWithFormat:@"执行时发生异常: %@", ex.reason ?: @"未知"];
        }
        @finally {
            // 无论成功/失败/异常都恢复栈，避免污染宿主 Lua 状态
            if (oldTop > 0 && _settop) _settop(L, oldTop);
        }
        }
    };

    if (grl) {
        if (!H5GGRunOnGameSync(grl, work, 4.0))
            return @"执行超时：游戏主线程无响应（脚本可能阻塞在同步调用中）";
    } else if ([NSThread isMainThread]) {
        work();
    } else {
        if (!H5GGRunOnMainSync(work, 4.0))
            return @"执行超时：主线程无响应（脚本可能阻塞在同步 JS 调用中）";
    }
    return error ?: @"";
}

- (void)executeCodeAsync:(NSString*)code completion:(void (^)(NSString* error))completion
{
    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        NSString* err = [self executeCode:code];
        if (completion) dispatch_async(dispatch_get_main_queue(), ^{ completion(err); });
    });
}

- (id)getGlobal:(NSString*)name
{
    NSString* safeName = H5GGSafeString(name);
    if (!safeName || !safeName.length) return [NSNull null];
    if (!_luaState || !_gettop || !_getglobal || !_luaType || !_settop) return [NSNull null];
    if (_port != mach_task_self()) return [NSNull null];

    CFRunLoopRef grl = [self gameRunLoopForBridge];
    __block id result = [NSNull null];
    dispatch_block_t work = ^{
        void* L = (void*)(uintptr_t)_luaState;
        __block int top = 0;
        @try {
            top = _gettop(L);
            _getglobal(L, safeName.UTF8String);
            int ty = _luaType(L, -1);
            if (ty == H5GG_LUA_TNUMBER && _tonumber) {
                result = @(_tonumber(L, -1));
            } else if (ty == H5GG_LUA_TSTRING && _tolstring) {
                size_t len = 0; const char* s = _tolstring(L, -1, &len);
                result = s ? [[NSString alloc] initWithBytes:s length:len encoding:NSUTF8StringEncoding] : @"";
            } else if (ty == H5GG_LUA_TBOOLEAN) {
                result = @(NO);
            }
        }
        @catch (NSException* ex) {
            result = [NSNull null]; // 读取失败返回 null，绝不让异常冒泡中断脚本
        }
        @finally {
            if (top > 0 && _settop) _settop(L, top);
        }
    };
    if (grl) {
        if (!H5GGRunOnGameSync(grl, work, 4.0)) return [NSNull null];
    } else if ([NSThread isMainThread]) {
        work();
    } else {
        if (!H5GGRunOnMainSync(work, 4.0)) return [NSNull null];
    }
    return result ?: [NSNull null];
}

- (NSString*)callFunction:(NSString*)name args:(NSArray*)args
{
    NSString* safeName = H5GGSafeString(name);
    if (!safeName || !safeName.length) return @"函数名无效（需非空字符串）";
    if (!_luaState || !_gettop || !_getglobal || (!_pcallk && !_pcall) || !_settop || !_tolstring) {
        return @"Lua 桥接器未就绪";
    }
    if (_port != mach_task_self()) return @"跨进程模式不支持直接执行宿主 Lua 函数";

    // 参数必须是数组，且数量受限（防止畸形输入压爆宿主 Lua 栈）
    NSArray* safeArgs = [args isKindOfClass:NSArray.class] ? args : @[];
    if (safeArgs.count > 64) return @"参数过多（最多 64 个）";

    CFRunLoopRef grl = [self gameRunLoopForBridge];
    __block NSString* error = @"";
    dispatch_block_t work = ^{
        void* L = (void*)(uintptr_t)_luaState;
        __block int oldTop = 0;
        @synchronized (self) {
        @try {
            oldTop = _gettop(L);
            _getglobal(L, safeName.UTF8String);
            if (_luaType && _luaType(L, -1) != H5GG_LUA_TFUNCTION) {
                error = [NSString stringWithFormat:@"全局函数 %@ 不存在或不是函数", safeName];
            } else {
                int argc = 0;
                for (id a in safeArgs) {
                    if ([a isKindOfClass:NSNumber.class]) {
                        if (_pushnumber) { _pushnumber(L, [a doubleValue]); argc++; }
                    } else if ([a isKindOfClass:NSString.class]) {
                        if (_pushstring) { _pushstring(L, [(NSString*)a UTF8String]); argc++; }
                    } else {
                        if (_pushnil) { _pushnil(L); argc++; } // NSNull / 其他类型 → nil
                    }
                }
                int st;
                if (_luaVersion == 51 && _pcall) st = _pcall(L, argc, 0, 0);
                else if (_pcallk)                st = _pcallk(L, argc, 0, 0, NULL, NULL);
                else                             st = _pcall(L, argc, 0, 0);
                if (st != 0) error = H5GGSafeLuaError(L, _tolstring, _luaType, @"pcall 调用失败");
            }
        }
        @catch (NSException* ex) {
            error = [NSString stringWithFormat:@"调用时发生异常: %@", ex.reason ?: @"未知"];
        }
        @finally {
            if (oldTop > 0 && _settop) _settop(L, oldTop);
        }
        }
    };
    if (grl) {
        if (!H5GGRunOnGameSync(grl, work, 4.0)) return @"调用超时：游戏主线程无响应";
    } else if ([NSThread isMainThread]) {
        work();
    } else {
        if (!H5GGRunOnMainSync(work, 4.0)) return @"调用超时：主线程无响应";
    }
    return error ?: @"";
}

#pragma mark - 事件 helper

- (NSString*)installHelpers
{
    if (_helpersInstalled) return @"";
    NSString* err = [self executeCode:kH5GGEventHelpers];
    if (err.length == 0) _helpersInstalled = YES;
    return err;
}

- (NSString*)startEvent:(NSString*)name
{
    NSString* safeName = H5GGSafeString(name);
    if (!safeName || !safeName.length) return @"事件名无效（需非空字符串）";
    NSString* e = [self installHelpers]; if (e.length) return e;
    NSString* code = [NSString stringWithFormat:@"StartEvent(%@)", [self luaQuote:safeName]];
    return [self executeCode:code];
}

- (NSString*)stopEvent:(NSString*)eventExpr
{
    NSString* e = [self installHelpers]; if (e.length) return e;
    // 表达式只允许安全字符，非法输入退化为 nil，避免拼出语法错误或注入代码
    NSString* expr = H5GGSafeExpr(eventExpr, @"nil");
    return [self executeCode:[NSString stringWithFormat:@"StopEvent(%@)", expr]];
}

- (NSString*)setEventColor:(NSString*)eventExpr red:(double)r green:(double)g blue:(double)b alpha:(double)a
{
    NSString* e = [self installHelpers]; if (e.length) return e;
    NSString* expr = H5GGSafeExpr(eventExpr, @"nil");
    // NaN / Infinity 会产生 "nan"/"inf" 这类非法 Lua 数字字面量 → clamp 到 [0,1]
    double (^clamp)(double) = ^double(double v){
        if (!isfinite(v)) return 1.0;
        return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
    };
    return [self executeCode:[NSString stringWithFormat:@"SetEventColor(%@, %.6g, %.6g, %.6g, %.6g)",
                              expr, clamp(r), clamp(g), clamp(b), clamp(a)]];
}

- (NSString*)luaQuote:(NSString*)s
{
    if (![s isKindOfClass:NSString.class]) return @"''";
    s = [s stringByReplacingOccurrencesOfString:@"\\" withString:@"\\\\"];
    s = [s stringByReplacingOccurrencesOfString:@"'" withString:@"\\'"];
    s = [s stringByReplacingOccurrencesOfString:@"\n" withString:@"\\n"];
    s = [s stringByReplacingOccurrencesOfString:@"\r" withString:@"\\r"];
    return [NSString stringWithFormat:@"'%@'", s];
}

@end
