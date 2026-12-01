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

// [v15.6] 执行调度前向声明：probeStateResult 定义在 scan 附近，早于下面两个实现
static BOOL H5GGRunOnMainSync(dispatch_block_t block, NSTimeInterval timeout);
static BOOL H5GGRunOnGameSync(CFRunLoopRef rl, dispatch_block_t block, NSTimeInterval timeout);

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

// [v15.4] 光遇版本锚点常量（必须定义在 profile 之前）
// 0.16.2 主二进制：double 502.0 位于 RVA 0x03B931F8
// 0.16.8 主二进制（Sky-iOS-Gold 2026-11-24，79.8MB）：全二进制唯一，位于 RVA 0x03C713B8
static const uint64_t kSky162VersionRva      = 0x03B931F8;
static const uint64_t kSky162SingletonRva    = 0x055CFB50;  // game 单例 slot
static const uint64_t kSky162LuaStateOffset  = 0x7CF8;      // game 对象内 lua_State 字段偏移
static const uint64_t kSky168VersionRva      = 0x03C713B8;

// ===========================================================================
// [v16.0 核心重写] 光遇 0.16.8 权威直链（原样移植自实机验证的 FloatingWindowDylib.mm）
//
// 为什么重写：v9~v15 把这套「简单直链」过度工程化——dlsym（命中 H5GG 自身内嵌
// Lua 5.1 → 版本误判）、LC_SYMTAB 符号表、机器码特征扫描、1.5GB 全内存盲扫、
// 弱化校验（丢掉 stackLast 精确等式与 502.0 版本锚点、lua_State 布局 stackSize
// 误用 +0x50）。这些叠加起来就是「注入即闪退 / 自动初始化卡住就崩」的根因。
//
// 这里恢复成光遇源码里唯一被实机验证可用的机制：
//   · 函数指针 = 主可执行文件 header + 固定 RVA（纯算术，不查符号、不扫内存）；
//   · lua_State = header + game 单例 RVA -> gameObject -> +lua 字段偏移（直链）；
//   · 校验 = 与源码逐字一致的 9 项 ValidateLuaMainState（含 stackLast 等式 +
//     502.0 版本锚点），任何一项不过就拒绝，绝不把野指针交给 Lua。
// 直链拿不到时才回退到「502.0 版本指针扫描」（光遇源码里同样存在的回退路径），
// 该扫描是只读、有界、命中即用 memchr 定位，不会再无脑扫 1.5GB。
// ===========================================================================
// 与光遇源码 FloatingWindowDylib.mm 顶部的 constexpr 逐值一致：
static const uintptr_t kSkyDoStringRva   = 0x01CBCAFC;
static const uintptr_t kSkyGetTopRva     = 0x02CEF53C;
static const uintptr_t kSkySetTopRva     = 0x02CEF564;
static const uintptr_t kSkyTypeRva       = 0x02CEFB90;
static const uintptr_t kSkyToLStringRva  = 0x02CF06C0;
static const uintptr_t kSkyGetGlobalRva  = 0x02CF1140;
static const uintptr_t kSkyPCallKRva     = 0x02CF217C;
static const uintptr_t kSkyLoadStringRva = 0x02CF4A94;
static const uintptr_t kSkyGameSingletonRva   = 0x055CFB50;
static const uintptr_t kSkyGameLuaStateOffset = 0x7CF8;
// Lua 魔改 5.2 常量（源码的值）
static const size_t    kSkyTValueSize        = 16;
static const int32_t   kSkyExtraStackSlots   = 5;
static const uint8_t   kSkyThreadType        = 8;
static const uintptr_t kSkyGSVersionOff      = 248;   // 0xF8
static const uintptr_t kSkyGSThreadOff       = 240;   // 0xF0

// 光遇源码 LuaStateProbe：stackSize 在 +0x40（旧 H5GG 探针错用 +0x50）
typedef struct _H5GGSkyStateProbe {
    uintptr_t next;         // +0x00
    uint8_t  type;          // +0x08  LUA_TTHREAD = 8
    uint8_t  marked;        // +0x09
    uint8_t  status;        // +0x0A
    uint8_t  _pad[5];       // +0x0B..0x0F
    uintptr_t top;          // +0x10
    uintptr_t global;       // +0x18
    uintptr_t callInfo;     // +0x20
    uintptr_t oldPC;        // +0x28
    uintptr_t stackLast;    // +0x30
    uintptr_t stack;        // +0x38
    int32_t  stackSize;     // +0x40  ← 源码权威位置
} H5GGSkyStateProbe;

// 只读内存辅助（等价于源码 ReadValue/ReadMemory）
static BOOL H5GGSkyRead(uint64_t addr, void* dst, size_t len)
{
    if (!addr || !dst || !len) return NO;
    vm_size_t copied = 0;
    kern_return_t kr = vm_read_overwrite(mach_task_self(),
        (vm_address_t)addr, (vm_size_t)len, (vm_address_t)dst, &copied);
    return kr == KERN_SUCCESS && copied == len;
}
#define H5GGSkyReadVal(addr, varptr) H5GGSkyRead((uint64_t)(addr), (void*)(varptr), sizeof(*(varptr)))

// 源码 RegionHasProtection：判断地址所在 region 是否具备指定保护
static BOOL H5GGSkyHasProtection(uint64_t addr, vm_prot_t prot)
{
    if (!addr) return NO;
    vm_address_t region = (vm_address_t)addr;
    vm_size_t regionSize = 0;
    vm_region_basic_info_data_64_t info;
    memset(&info, 0, sizeof(info));
    mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
    mach_port_t object = MACH_PORT_NULL;
    kern_return_t kr = vm_region_64(mach_task_self(), &region, &regionSize,
        VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &count, &object);
    if (object != MACH_PORT_NULL) mach_port_deallocate(mach_task_self(), object);
    return kr == KERN_SUCCESS && region <= addr && addr < region + regionSize &&
           (info.protection & prot) == prot;
}

// 源码 SkyExecutableHeader：找主可执行文件（MH_EXECUTE）的 header
static uint64_t H5GGSkyExecutableHeader(void)
{
    NSString* expectedPath = NSBundle.mainBundle.executablePath;
    NSString* expectedName = expectedPath.lastPathComponent;
    uint64_t firstExec = 0;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const struct mach_header* h = _dyld_get_image_header(i);
        if (!h || h->filetype != MH_EXECUTE) continue;
        if (!firstExec) firstExec = (uint64_t)h;
        const char* name = _dyld_get_image_name(i);
        if (!name) continue;
        NSString* path = [NSString stringWithUTF8String:name];
        if ((expectedPath.length && [path isEqualToString:expectedPath]) ||
            (expectedName.length && [path.lastPathComponent isEqualToString:expectedName]))
            return (uint64_t)h;
    }
    return firstExec;
}

// 源码 ValidateLuaMainState：逐项照搬的 9 项校验，返回 0 表示通过，非 0 为失败阶段码。
static uint32_t H5GGSkyValidateState(uint64_t candidate, uint64_t expectedVersionAddress)
{
    H5GGSkyStateProbe st;
    memset(&st, 0, sizeof(st));
    if ((candidate & (alignof(uintptr_t) - 1)) != 0 ||
        !H5GGSkyRead(candidate, &st, sizeof(st))) return 1;
    if (st.type != kSkyThreadType) return 2;
    if (st.stackSize < 20 || st.stackSize > 1024 * 1024) return 3;
    if (!st.global || !st.stack || !st.top || !st.stackLast || !st.callInfo ||
        st.stack > st.top ||
        st.top > st.stackLast + kSkyExtraStackSlots * kSkyTValueSize ||
        st.stackLast < st.stack) return 4;
    uint64_t expectedStackLast = st.stack +
        (uint64_t)(st.stackSize - kSkyExtraStackSlots) * kSkyTValueSize;
    if (st.stackLast != expectedStackLast) return 5;
    if (!H5GGSkyHasProtection(st.global, VM_PROT_READ) ||
        !H5GGSkyHasProtection(st.stack, VM_PROT_READ | VM_PROT_WRITE) ||
        !H5GGSkyHasProtection(st.callInfo, VM_PROT_READ)) return 6;
    uint64_t mainThread = 0, versionAddress = 0;
    double version = 0.0;
    if (!H5GGSkyReadVal(st.global + kSkyGSThreadOff, &mainThread) ||
        !H5GGSkyReadVal(st.global + kSkyGSVersionOff, &versionAddress) ||
        !H5GGSkyReadVal(versionAddress, &version)) return 7;
    if (mainThread != candidate) return 8;
    if (versionAddress != expectedVersionAddress || version != 502.0) return 9;
    return 0;
}

// 源码 FindLuaMainState 第一步：game 单例直链。
// 返回 state（校验通过）或 0；校验码写入 outValidation 供诊断。
static uint64_t H5GGSkyFindStateDirect(uint64_t header, uint32_t* outValidation)
{
    if (outValidation) *outValidation = 0;
    uint64_t versionAddr = header + kSky168VersionRva;
    uint64_t gameSlot = header + kSkyGameSingletonRva;
    uint64_t gameObject = 0, candidate = 0;
    H5GGSkyReadVal(gameSlot, &gameObject);
    if (gameObject) H5GGSkyReadVal(gameObject + kSkyGameLuaStateOffset, &candidate);
    if (!gameObject || !candidate) return 0;
    uint32_t v = H5GGSkyValidateState(candidate, versionAddr);
    if (outValidation) *outValidation = v;
    return (v == 0) ? candidate : 0;
}

// Sky 在 global_State 里追加的两个字段（0.16.2 注入源码 kLuaGlobal* 常量，0.16.8 沿用）
#define H5GG_GS_MAINTHREAD_OFF  240ULL   // global_State + 0xF0 -> mainthread
#define H5GG_GS_VERSION_OFF     248ULL   // global_State + 0xF8 -> const lua_Number* (502.0)
// [v15.4] 光遇 0.16.8 精确 profile。
// 全部地址由反汇编 Sky-iOS-Gold(0.16.8, 2026-11-24) 逐条确认：
//   gettop     ldr x8,[x0,#0x10]/ldr x9,[x0,#0x20]/ldr x9,[x9]/sub/sub/lsr  → 栈顶计数
//   settop     tbnz w1,#31 负索引分支 + str x8,[x0,#0x10]                     → 栈顶设置
//   getglobal  ldr x8,[x0,#0x18]/ldr x0,[x8,#0x38]/mov w1,#2                 → registry[2]
//   type       ldr x8,[x0,#0x20] + 0xFFF0B9D8(LUA_REGISTRYINDEX) 分支         → 类型
//   tolstring  同上 + 转换分支                                                → 转字符串
//   loadstring strlen → luaL_loadbufferx(getS)                                → 编译
//   pcallk     0xFFF0B9D8 errfunc 分支 + ci->u.c.k/ctx + luaD_pcall          → 执行
//   callk      ci->u.c.k = k; ci->u.c.ctx = ctx; luaD_call                    → 调用
static NSDictionary* H5GGProfileSky168(void)
{
    return @{
        @"gettop"     : @(0x2CEF53C),
        @"settop"     : @(0x2CEF564),
        @"getglobal"  : @(0x2CF1140),
        @"type"       : @(0x2CEFB90),
        @"tolstring"  : @(0x2CF06C0),
        @"loadstring" : @(0x2CF4A94),
        @"pcallk"     : @(0x2CF217C),
        @"callk"      : @(0x2CF20DC),
        @"versionRVA" : @(kSky168VersionRva),
        @"imageIndex" : @(-1),           // -1 = 主可执行文件
        @"baseOffset" : @(0),
        @"note"       : @"Sky iOS 0.16.8 (main binary 2026-11-24, all RVAs verified by disassembly)"
    };
}

static NSDictionary* H5GGProfileSky79(void)
{
    return @{
        @"gettop"     : @(0x2CEF53C),
        @"settop"     : @(0x2CEF564),
        @"getglobal"  : @(0x2CF1140),
        @"type"       : @(0x2CEFB90),
        @"tolstring"  : @(0x2CF06C0),
        @"loadstring" : @(0x2CF4A94),
        // [v15.4] 修正：旧值 0x1DA59D4 反汇编为一条 ret 桩（函数尾部），
        // 调用即栈错乱崩溃；0x2CF217C 才是真正的 lua_pcallk。
        // 旧表把 0x2CF217C 错标成 tonumber，导致执行必崩。
        @"pcallk"     : @(0x2CF217C),
        @"callk"      : @(0x2CF20DC),
        @"versionRVA" : @(kSky168VersionRva),
        @"imageIndex" : @(0),
        @"baseOffset" : @(0),
        @"note"       : @"Sky iOS legacy profile (gettop..loadstring verified); pcallk fixed in v15.4"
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

// 0.16.2 的额外结构常量（用于精确验证与直链查找）—— 已在文件上方统一定义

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
    NSString* _pickLog;        // [v15.6] 每个候选 state 的执行自检结果，供 UI 直接显示
    NSString* _autoStage;      // [v15.8] autoConnect 当前阶段，供 UI 显示「卡在哪一步」
    BOOL _inProcess;           // [v15.9] 是否注入模式（_port == mach_task_self）
}
- (BOOL)resolveFunctions;
- (uint64_t)imageHeaderForIndex:(int)index;
@end

@interface H5GGLuaBridge (PrivateLayoutProbe)
- (BOOL)probeStateLayout:(void*)L;
- (CFRunLoopRef)gameRunLoopForBridge;
- (NSString*)probeStateResult:(uint64_t)address;
@end

// [v15.9] 前向声明（detectLuaVersion/dlsym 在其定义之前调用）
static BOOL H5GGPointerBelongsToSelf(uint64_t addr);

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
    _autoStage = @"idle";
}

#pragma mark - 一键自动连接（v15.8）

// [v15.8] 自动识别目标进程的 Lua 版本。
// 判据优先级：
//   1) 已解析出的 pcall/pcallk 形态（symtab/dlsym 成功时最可靠）：只有 4 参 lua_pcall = 5.1，
//      有 lua_pcallk = 5.2/5.3；本桥接的 ABI（TValue 16B、LUA_REGISTRYINDEX=0xFFF0B9D8）为 5.2。
//   2) profile 携带 versionRVA → 光遇 → 5.2。
//   3) 函数序言签名命中（signature 来源）→ 5.2。
// 只有明确证据才返回具体版本，否则 "auto"，交给后续特征扫描兜底。
- (NSString*)detectLuaVersion
{
    // [v15.9 关键修复] 判据优先级重排。旧版第一条「_pcall && !_pcallk → 5.1」是
    // 崩溃的元凶：H5GG 自身内嵌了 Lua 5.1 引擎（lua-src/*.c + gglua.mm），
    // dlsym(RTLD_DEFAULT,"lua_pcall") 常常命中 H5GG 自己的 5.1 pcall（无 pcallk），
    // 于是把游戏误判成 5.1 → autoConnect 覆盖成 5.1 → scanForLuaStates 的
    // 「仅 5.2/auto 走直链」门槛被跳过 → 退回 1.5GB 盲扫 → 抓到 H5GG 自身的
    // 5.1 state → 用错 ABI 调用 → EXC_BAD_ACCESS 崩溃。这就是「初始化卡住就崩」。
    //
    // 新判据：① 先用游戏主二进制的 502.0 版本锚点（光遇 5.2 铁证，且不依赖符号）；
    //         ② 已有 profile 的 versionRVA；③ 特征扫描命中；④ 最后才看 pcall 形态，
    //         且必须确认 pcall 指针不属于 H5GG 自身。
    uint64_t hdr = [self imageHeaderForIndex:-1];

    // ① 版本锚点（最可靠，纯读内存，不受符号污染影响）
    if (hdr) {
        uint64_t anchors[] = { kSky168VersionRva, kSky162VersionRva };
        for (size_t i = 0; i < 2; i++) {
            uint64_t p = hdr + anchors[i];
            if (H5GGIsReadableRange(p, 8)) {
                double v = 0;
                if (H5GGReadMem(_port, p, &v, 8) && v >= 501.0 && v <= 503.0)
                    return @"5.2";   // 光遇魔改 Lua 5.2 锚点 502.0
            }
        }
    }
    // ② profile 版本锚点 / ③ 特征扫描命中
    if (_offsets[@"versionRVA"] || [_symbolSource isEqualToString:@"signature"])
        return @"5.2";
    // ④ pcallk 命中（5.2/5.3 共有）→ 按本工程 5.2 ABI
    if (_pcallk) return @"5.2";
    // ⑤ 只有 4 参 pcall 且确认不是 H5GG 自身符号，才判 5.1
    if (_pcall && !_pcallk && !H5GGPointerBelongsToSelf((uint64_t)(uintptr_t)_pcall))
        return @"5.1";
    // 已有明确版本设定则保留
    if (_luaVersion == 51 || _luaVersion == 52 || _luaVersion == 53)
        return [self luaVersion];
    return @"auto";
}

// [v15.8] 一键自动连接：复刻成品 Sky Lua Console dylib constructor 的自举行为。
// 串行完成：版本识别 → 函数解析 → State 定位 → 绑定 → 验证 → helper。
// 每一步都写 _autoStage 与 _lastError，任一硬失败即返回 NO，绝不把野指针交给 Lua。
- (BOOL)autoConnect
{
    // [v15.9] 显式记录运行模式。成品 dylib 是「注入游戏进程」(in-process)，
    // 而 GG Workbench 独立 App 选进程是跨进程(_port != mach_task_self())，
    // 后者无法真正调用宿主 Lua 函数，只能只读定位。把这一点 early 说清楚，
    // 避免后续 verify 阶段在跨进程下静默失败、界面却显示「ready」误导用户。
    // [v15.10] 双保险：即便上游尚未归一化，MACH_PORT_NULL 也代表当前进程。
    BOOL inProcess = (_port == mach_task_self() || _port == MACH_PORT_NULL);
    if (inProcess && _port == MACH_PORT_NULL) { _port = mach_task_self(); if (!_pid) _pid = getpid(); }
    _inProcess = inProcess;

    _autoStage = @"detect";
    // [v15.9 关键修复] 绝不无条件用 detect 结果覆盖用户已选版本。旧版只要 detect
    // 返回非 auto 就 setLuaVersion，而 detect 被自身 5.1 符号误导时会返回 5.1，
    // 把用户选的 5.2 覆盖掉 → 直链门槛跳过 → 盲扫 → 崩溃。新规则：
    //   · 用户已明确选过（_luaVersion 为 51/52/53）→ 尊重，不覆盖；
    //   · 仅当处于 auto（0）时才采纳检测，检测仍拿不准则按光遇主流 5.2 处理。
    if (_luaVersion == 0) {
        NSString* detected = [self detectLuaVersion];
        [self setLuaVersion:[detected isEqualToString:@"auto"] ? @"5.2" : detected];
    }

    _autoStage = @"resolve";
    // [v16.0] 纯 RVA 直链解析（光遇 PrepareLuaBridge），不再 dlsym/symtab/特征扫描。
    BOOL resolved = [self resolveFunctions];
    if (!resolved) {
        _autoStage = @"resolve-failed";
        _lastError = _lastError.length ? _lastError : @"函数解析失败";
        return NO;
    }

    // [v16.0] 宿主 Lua 只能在同一地址空间（注入游戏进程）执行。跨进程附加模式短路，
    // 不做任何全内存扫描（旧版 1.5GB 盲扫正是「初始化卡住就崩」的主因）。
    if (!inProcess) {
        _autoStage = @"cross-process-unsupported";
        _lastError = @"宿主 Lua 桥接需要注入到游戏进程内运行。当前为跨进程附加模式，直链只能看到 H5GG 自身；请用越狱 deb 把 H5GG.dylib 注入 com.netease.sky 后从游戏内悬浮球使用。";
        return NO;
    }

    _autoStage = @"locate";
    // [v16.0] game 单例直链 + 9 项完整校验（照搬光遇 FindLuaMainState 第一步）。
    // 直链拿不到（游戏还没进场景）才回退到 502.0 版本指针定向扫描，不再无脑扫 1.5GB。
    uint64_t header = H5GGSkyExecutableHeader();
    if (!header) header = [self imageHeaderForIndex:-1];
    uint32_t validation = 0;
    uint64_t direct = header ? H5GGSkyFindStateDirect(header, &validation) : 0;
    gH5GGDirectDiag = direct ? [NSString stringWithFormat:@"0x%llX", direct]
                             : [NSString stringWithFormat:@"miss(code=%u)", validation];

    uint64_t chosen = direct;
    if (!chosen) {
        // 回退：用 scanForLuaStates 里的 502.0 版本指针定向扫描（有界、只读）。
        int n = [self scanForLuaStates:8];
        if (n > 0 && _candidates.count) chosen = [_candidates.firstObject unsignedLongLongValue];
    }
    if (!chosen) {
        _autoStage = @"locate-failed";
        _lastError = [NSString stringWithFormat:
            @"未定位到 lua_State（game 单例直链校验码 %u，版本锚点回退未命中）。"
            "请确认已注入 com.netease.sky 并进入过游戏场景。", validation];
        return NO;
    }
    _luaState = chosen;
    [_candidates removeAllObjects];
    [_candidates addObject:@(chosen)];

    _autoStage = @"verify";
    // 用光遇权威 9 项校验再确认一次；直链来源已校验过，回退来源这里复核。
    uint64_t versionAddr = header + kSky168VersionRva;
    uint32_t vfinal = H5GGSkyValidateState(chosen, versionAddr);
    if (vfinal != 0) {
        _autoStage = @"verify-failed";
        _lastError = [NSString stringWithFormat:@"lua_State 校验失败（阶段 %u）", vfinal];
        _luaState = 0;
        return NO;
    }

    _autoStage = @"helpers";
    NSString* helperErr = [self installHelpers];
    if (helperErr.length) {
        NSLog(@"[H5GG][SkyDirect] helper install warning: %@", helperErr);
    }

    _autoStage = @"ready";
    _lastError = @"";
    NSLog(@"[H5GG][SkyDirect] ready state=%p", (void*)(uintptr_t)_luaState);
    return YES;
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
    // [v15.10 关键修复] 注入模式下 h5ggEngine 传入 targetport=MACH_PORT_NULL、
    // targetpid=0（见 h5gg.h init 的 g_standalone_runmode 分支）。若原样保存：
    //   · autoConnect 的 inProcess 判定 (port == mach_task_self) 为 NO → 跨进程短路，
    //   · executeCode / status / detectLuaVersion 也全部走跨进程分支，
    // 结果就是「自动连接 100% 失败，用户被迫手动点初始化/扫描/设置」。
    // 把「未指定目标」归一化为当前进程，一处修复全链路生效。
    if (port == MACH_PORT_NULL) { port = mach_task_self(); pid = getpid(); }
    _port = port;
    _pid = pid;
}

- (BOOL)useProfile:(NSString*)name
{
    NSDictionary* p = nil;
    if ([name isEqualToString:@"sky-0.16.8"] || [name isEqualToString:@"sky168"] ||
        [name isEqualToString:@"sky-16.8"] || [name isEqualToString:@"sky-0.16"]) {
        // [v15.4] sky-0.16 现指向 0.16.8（最新实测主二进制），0.16.2 需显式指定
        p = H5GGProfileSky168();
    } else if ([name isEqualToString:@"sky-0.16.2"] || [name isEqualToString:@"sky162"] ||
               [name isEqualToString:@"sky-16.2"]) {
        p = H5GGProfileSky162();
    } else if ([name isEqualToString:@"sky-7.9"] || [name isEqualToString:@"sky"]) {
        p = H5GGProfileSky79();
    } else if ([name isEqualToString:@"generic"]) {
        p = @{ @"imageIndex":@(0), @"baseOffset":@(0) }; // 仅 dlsym 发现
    }
    if (!p) { _lastError = [NSString stringWithFormat:@"未知 profile: %@", name]; return NO; }
    [_offsets removeAllObjects];
    [_offsets addEntriesFromDictionary:p];
    _profile = name;
    if ([p[@"versionRVA"] unsignedLongLongValue]) _luaVersion = 52;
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
static BOOL H5GGPointerBelongsToSelf(uint64_t addr);   // [v15.9] 排除自身内嵌 Lua 符号
// [v15.5] 特征表定义在文件后部（需完整数组定义），这里只声明入口：
// 特征唯一命中即采用；命中不到再逐字节复核 profile 地址，且**只作废失败的那一个**。
static uint32_t H5GGRefineLuaFunctions(uint64_t mainHdr, uint64_t* io[5]);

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
    // [v15.9 关键修复] dlsym 命中 H5GG 自身内嵌 Lua 5.1 时必须丢弃，否则
    // 「函数解析」看似成功（能力 3/3），实际指向自身引擎，进一步优化执行必崩。
#define TRY_DLSYM(field, name) do { \
    if (!(field)) { void* p = dlsym(RTLD_DEFAULT, name); \
        if (p && !H5GGPointerBelongsToSelf((uint64_t)(uintptr_t)p)) { (field) = (__typeof__(field))p; found++; } } \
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

// [v15.9 关键修复] 判断一个函数指针是否属于 H5GG 自身（含内嵌的 Lua 5.1 引擎）。
// H5GG 把 lua-src/*.c 编译进自己的 dylib，dlsym(RTLD_DEFAULT,"lua_pcall") 在注入
// 环境里极易命中自身而非游戏，导致：版本误判 5.1、函数指向自身引擎、在计算出的
// 假 state 上执行 → 崩溃。用 dladdr 拿到符号所属 image，凡是路径含 H5GG/h5gg
// 或属于主可执行里非游戏的，都视为「自身污染」，一律拒绝采用。
static BOOL H5GGPointerBelongsToSelf(uint64_t addr)
{
    if (!addr) return NO;
    Dl_info info;
    memset(&info, 0, sizeof(info));
    if (dladdr((void*)(uintptr_t)addr, &info) != 0 && info.dli_fname) {
        const char* p = info.dli_fname;
        // 自身 dylib / App：H5GG.dylib、h5ggapp、libH5GGApp 等
        if (strstr(p, "H5GG") || strstr(p, "h5gg")) return YES;
    }
    return NO;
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
    // [v16.0 核心重写] 照搬光遇源码 PrepareLuaBridge：函数指针 = header + 固定 RVA。
    // 这是唯一被实机验证的路径。v9~v15 的 dlsym(命中自身 5.1)/symtab/特征扫描/
    // 「连坐清零」全部作废——它们正是「初始化卡住就崩 / 执行即崩」的根因。
    uint64_t header = H5GGSkyExecutableHeader();
    if (!header) header = [self imageHeaderForIndex:-1];
    if (!header) {
        _symbolSource = @"no-header";
        _lastError = @"未找到主可执行文件 header，无法直链 Lua 函数";
        return NO;
    }
    uintptr_t base = (uintptr_t)header;
    _gettop     = (H5GG_lua_gettop_t)(uintptr_t)(base + kSkyGetTopRva);
    _settop     = (H5GG_lua_settop_t)(uintptr_t)(base + kSkySetTopRva);
    _luaType    = (H5GG_lua_type_t)(uintptr_t)(base + kSkyTypeRva);
    _tolstring  = (H5GG_lua_tolstring_t)(uintptr_t)(base + kSkyToLStringRva);
    _getglobal  = (H5GG_lua_getglobal_t)(uintptr_t)(base + kSkyGetGlobalRva);
    _loadstring = (H5GG_lua_loadstring_t)(uintptr_t)(base + kSkyLoadStringRva);
    _pcallk     = (H5GG_lua_pcallk_t)(uintptr_t)(base + kSkyPCallKRva);
    // 光遇是魔改 Lua 5.2，固定走 pcallk；没有 5.1 分支，绝不再读 dlsym 的 pcall。
    _pcall = NULL;
    _tonumber = NULL; _pushnumber = NULL; _pushstring = NULL;
    _pushnil = NULL; _gettable = NULL; _pop = NULL;

    _symbolSource = @"direct-rva";
    _profile = @"sky-0.16.8-direct";
    _luaVersion = 52;
    [_offsets removeAllObjects];
    [_offsets addEntriesFromDictionary:H5GGProfileSky168()];

    BOOL canRun = _gettop && _settop && _tolstring && _loadstring && _pcallk;
    BOOL canDeep = canRun && _getglobal && _luaType;
    if (!canRun) {
        _lastError = @"光遇直链函数计算失败（header 无效）";
        return NO;
    }
    _lastError = @"";
    NSLog(@"[H5GG][SkyDirect] no-hook bridge base=%p gettop=%p pcallk=%p gameSingletonRva=0x%llx luaField=0x%llx deep=%d",
          (void*)header, (void*)_gettop, (void*)_pcallk,
          (unsigned long long)kSkyGameSingletonRva,
          (unsigned long long)kSkyGameLuaStateOffset, canDeep);
    return YES;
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

// [v15.3] 光遇完整验证（复刻 ValidateLuaMainState 返回 0 的判定）
// 校验：结构布局 + stackLast 精确等式 + 三段内存保护 + mainThread==candidate
//       + versionAddress==header+VersionRva + version==502.0
// [v15.4] 版本锚点参数化：0.16.2 传 kSky162VersionRva，0.16.8 传 kSky168VersionRva。
// 版本锚点不匹配时不再直接否决——0.16.8 的 502.0 仅被 luaL_checkversion_ 引用，
// global+0xF8 可能指向内部副本；此时 mainthread 自引用 + 结构完整已足够强。
static BOOL H5GGValidateSkyState(uint64_t candidate, uint64_t header, uint64_t versionRva)
{
    (void)header; (void)versionRva;
    // [v15.5] 结构判据（tt + ci->func + registry Table）已足够强，且与版本无关。
    // 版本锚点（502.0）只作线索：它可能被编译器放在别处、global_State 里存的只是
    // 内部副本，把它当硬条件会误杀真状态（v15.3/v15.4 的「精确校验失败」即由此而来）。
    return H5GGLooksLikeLuaState(candidate, mach_task_self());
}

// 兼容旧名（0.16.2 路径）
static BOOL H5GGValidateSky162State(uint64_t candidate, uint64_t header)
{
    return H5GGValidateSkyState(candidate, header, kSky162VersionRva);
}

// [v15.7 源码同步] 通过 game 单例直链查找 lua_State（光遇 FindLuaMainState 第一步）
// header + SingletonRva -> gameObject -> gameObject + LuaStateOffset -> lua_State
//
// 关键修复：v15.7 commit message 声称「恢复 game 单例直链 / 取消 versionRVA 门槛」，
// 但那次提交只替换了 build/ 下的二进制产物，没有同步本源码——源码里仍留着
// `== kSky162VersionRva` 门槛，导致从源码重编译后 0.16.8 又退回 1.5GB 盲扫。
// 0.16.8 主二进制反汇编实证：game 单例(0x55CFB50) 与 lua 字段偏移(0x7CF8)
// 与 0.16.2 完全相同，只有 Lua 函数族与版本锚点漂移。因此这里把偏移常量通用化，
// 直链不再依赖具体版本 RVA，0.16.2 / 0.16.8 / auto 都能走同一条直链。
static uint64_t H5GGFindSkyStateDirect(uint64_t header)
{
    uint64_t slot = header + kSky162SingletonRva;   // 0.16.2/0.16.8 相同
    if (!H5GGIsReadableRange(slot, 8)) return 0;
    uint64_t gameObject = 0, candidate = 0;
    if (!H5GGReadMem(mach_task_self(), slot, &gameObject, 8) || !gameObject) return 0;
    if (!H5GGReadMem(mach_task_self(), gameObject + kSky162LuaStateOffset, &candidate, 8)) return 0;
    if (H5GGValidateSkyState(candidate, header, kSky168VersionRva)) return candidate;
    return 0;
}
// 兼容旧调用点
static uint64_t H5GGFindSky162StateDirect(uint64_t header)
{
    return H5GGFindSkyStateDirect(header);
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
// [v15.4] Sky 魔改 Lua 5.2 的 lua_State 精确布局。
// 反汇编 0.16.8 主二进制（Sky-iOS-Gold, 2026-11-24）实证：
//   lua_gettop 0x2CEF53C : ldr x8,[x0,#0x10] / ldr x9,[x0,#0x20] / ldr x9,[x9]
//   lua_getglobal 0x2CF1140 : ldr x8,[x0,#0x18] / ldr x0,[x8,#0x38]
//   lua_pcallk 0x2CF217C : ldr x9,[x19,#0x38]（stack） / ldr/str [x19,#0x78]（errorJmp）
// 与上游 5.2.4 相比：删除了 lu_byte status 字段，其后所有成员整体前移 8 字节。
typedef struct _H5GGLuaStateProbe {
    uint64_t next;          // +0x00
    uint8_t  tt;            // +0x08  LUA_TTHREAD = 8
    uint8_t  marked;        // +0x09
    uint8_t  _pad0[6];      // +0x0A..0x0F
    uint64_t top;           // +0x10  StkId top
    uint64_t global;        // +0x18  global_State *l_G
    uint64_t callInfo;      // +0x20  CallInfo *ci
    uint64_t savedpc;       // +0x28
    uint64_t stackLast;     // +0x30  StkId stack_last
    uint64_t stack;         // +0x38  StkId stack
    uint64_t endCi;         // +0x40
    uint64_t baseCi;        // +0x48
    int32_t  stackSize;     // +0x50  int stacksize（不是 +0x40！）
    int32_t  sizeCi;        // +0x54
    uint16_t nCcalls;       // +0x58
    uint16_t baseCcalls;    // +0x5A
    uint8_t  hookmask;      // +0x5C
    uint8_t  allowhook;     // +0x5D
    uint8_t  _pad1[2];      // +0x5E..0x5F
    int32_t  basehookcount; // +0x60
    int32_t  hookcount;     // +0x64
    uint64_t lGtValue;      // +0x68  TValue l_gt
    uint32_t lGtTt;         // +0x70
    uint32_t _pad2;         // +0x74
    uint64_t errorJmp;      // +0x78  struct lua_longjmp *
    uint64_t errfunc;       // +0x80  ptrdiff_t
} H5GGLuaStateProbe;

// Sky 在 global_State 里追加的两个字段已在文件上方定义（H5GG_GS_*）

// [v15.5] global_State 身份判据：registry 槽位必须指向一个 Table（GCObject.tt == 5）。
// 这是**版本无关**的强指纹——不依赖 stacksize 之类的易变字段，也不需要 RVA。
// 0.16.8 实证：lua_getglobal = ldr x8,[x0,#0x18] / ldr x0,[x8,#0x38] / mov w1,#2 / luaH_getint
// 即 g->l_registry 在 +0x38；其它版本容忍 0x20~0x48 的常见位置。
static BOOL H5GGGlobalLooksLikeLua(uint64_t g, mach_port_t port)
{
    static const uint64_t kRegOffs[] = { 0x38, 0x40, 0x30, 0x28, 0x20, 0x48 };
    for (size_t i = 0; i < sizeof(kRegOffs) / sizeof(kRegOffs[0]); i++) {
        uint64_t reg = 0;
        if (!H5GGReadMem(port, g + kRegOffs[i], &reg, 8)) continue;
        if (!reg || (reg & 7) || reg < 0x100000000ULL) continue;
        uint8_t tt = 0;
        if (H5GGReadMem(port, reg + 8, &tt, 1) && tt == H5GG_LUA_TTABLE) return YES;
    }
    return NO;
}

// [v15.5] lua_State 判定重写：只用「反汇编实证过」的字段 + 结构不变式。
// v15.4 用的是 H5GGLuaStateProbe 里臆测的 stackSize@+0x50 —— 而 0.16.8 的
// lua_State 与上游 5.2 布局一致（gettop: top@+0x10、ci@+0x20；getglobal: l_G@+0x18），
// +0x50 实际是 twups 指针，把指针低 32 位当 stacksize 读必然越界 ⇒ 扫描 0 命中。
// 现在三条硬判据即可锁定：tt==8、ci->func 落在栈内且 8 字节对齐、global->registry 是 Table。
static BOOL H5GGLooksLikeLuaState(uint64_t addr, mach_port_t port)
{
    if ((addr & 7) || addr < 0x100000000ULL) return NO;
    uint64_t hdr[5] = {0};   // +0 next / +8 tt|marked / +0x10 top / +0x18 l_G / +0x20 ci
    if (!H5GGReadMem(port, addr, hdr, sizeof(hdr))) return NO;
    if ((hdr[1] & 0xFF) != H5GG_LUA_TTHREAD) return NO;    // CommonHeader.tt
    uint64_t top = hdr[2], g = hdr[3], ci = hdr[4];
    if (!top || !g || !ci) return NO;
    if ((top | g | ci) & 7) return NO;

    uint64_t func = 0;
    if (!H5GGReadMem(port, ci, &func, 8) || !func) return NO;
    if (func & 7) return NO;
    if (func > top) return NO;                              // ci->func 必须在栈内
    if (((top - func) & 0xF) != 0) return NO;               // TValue 16 字节
    if (top - func > (16ULL << 20)) return NO;              // 栈深度上限，排除畸形值

    if (!H5GGGlobalLooksLikeLua(g, port)) return NO;
    return YES;
}

// [v15.6] 主状态反推：lua_State ↔ global_State 是互指的
//   L->l_G (+0x18) = g
//   g->mainthread (+0xF0，0.16.8 lua_pushthread 反汇编实测) = 主 lua_State
//   主 lua_State 的 l_G 必须指回同一个 g
// 这条「三元自洽」几乎不可能被内存里的巧合满足，比单看 tt/registry 强得多；
// 更重要的是它能把任意协程/临时状态直接归一化到主状态 —— 旧版「绑定首个候选」
// 常常绑到协程或假阳性，是「函数解析成功但功能全不可用」的主要来源。
static uint64_t H5GGMainThreadOfState(uint64_t L, mach_port_t port)
{
    if (!L || (L & 7) || L < 0x100000000ULL) return 0;
    uint64_t g = 0;
    if (!H5GGReadMem(port, L + 0x18, &g, 8)) return 0;
    if (!g || (g & 7) || g < 0x100000000ULL) return 0;
    uint64_t mt = 0;
    if (!H5GGReadMem(port, g + 0xF0, &mt, 8)) return 0;
    if (!mt || (mt & 7) || mt < 0x100000000ULL) return 0;
    uint64_t g2 = 0;
    if (!H5GGReadMem(port, mt + 0x18, &g2, 8)) return 0;
    if (g2 != g) return 0;                 // 必须回指同一个 global_State
    uint8_t tt = 0;
    if (!H5GGReadMem(port, mt + 8, &tt, 1) || tt != H5GG_LUA_TTHREAD) return 0;
    return mt;
}

// ===========================================================================
// [v15.4] 运行期 Lua 函数定位：机器码特征（不依赖任何硬编码 RVA）
//
// 为什么需要这一层：RVA 是「某个版本二进制里的坐标」。游戏每次更新，前面任何
// 一处代码变动都会让后面所有函数整体平移；固定坐标必然失效，而失效后仍然拿去
// 调用就是 EXC_BAD_ACCESS。所以正确做法是——用函数自身的机器码特征去认它。
//
// 下列特征全部取自 0.16.8 主二进制（Sky-iOS-Gold 2026-11-24）实测，
// 并在整个 __text（60MB / 约 1500 万条指令）中验证过唯一性：
//   gettop     28B @ 入口       唯一
//   settop     24B @ 入口+0x0C  唯一
//   pcallk     32B @ 入口       唯一
//   tolstring  24B @ 入口+0x10  唯一
// 全部不含 bl（相对分支偏移会随布局变化），因此可跨小版本复用。
// ===========================================================================
typedef struct _H5GGFuncSig {
    const char* name;
    const uint8_t* bytes;
    uint32_t len;
    // [v15.5 关键修复] 函数入口 → 特征起点 的**正偏移**（特征在函数体内第几个字节）。
    // v15.4 这里叫 entryDelta 且写成 -4 / -16，但同一个值被两处方向相反的代码复用：
    //   校验：at = entry + delta      → 应该是 entry + off
    //   扫描：entry = hit + delta     → 应该是 hit   - off
    // 两个用法天生符号相反，不可能同时正确。实测 0.16.8：
    //   settop   特征在入口 +0x04（入口是 tbnz w1,#31 分支）
    //   tolstring 特征在入口 +0x10（入口是 stp/mov 序言）
    // 于是这两个函数永远比对失败，进而触发「连坐清零」，把 loadstring/getglobal/type
    // 一起废掉 —— 用户截图「函数 2/12 · 核心 2/7」就是这条链路。
    // 现在拆成单向的 sigOffset（>=0），校验与扫描各自换算，方向不会再错。
    int32_t sigOffset;
} H5GGFuncSig;

// lua_gettop：计数 = (L->top - L->ci->func - 1) / sizeof(TValue)
static const uint8_t kH5GGSigGetTop[] = {
    0xFD,0x7B,0xBF,0xA9, 0xFD,0x03,0x00,0x91,
    0x08,0x08,0x40,0xF9, 0x09,0x10,0x40,0xF9, 0x29,0x01,0x40,0xF9,
    0x08,0x01,0x09,0xCB, 0x08,0x41,0x00,0xD1
};
// lua_settop：负索引分支 + L->top = L->ci->func + idx + 1
static const uint8_t kH5GGSigSetTop[] = {
    0xFD,0x7B,0xBF,0xA9, 0xFD,0x03,0x00,0x91,
    0x08,0x10,0x40,0xF9, 0x09,0x01,0x40,0xF9,
    0x28,0x51,0x21,0x8B, 0x08,0x41,0x00,0x91
};
// lua_pcallk：40 字节栈帧 + errfunc==0 分支（cbz w3）
static const uint8_t kH5GGSigPcallk[] = {
    0xFF,0x03,0x01,0xD1, 0xF6,0x57,0x01,0xA9,
    0xF4,0x4F,0x02,0xA9, 0xFD,0x7B,0x03,0xA9,
    0xFD,0xC3,0x00,0x91, 0xF4,0x03,0x02,0xAA,
    0xF3,0x03,0x00,0xAA, 0x83,0x01,0x00,0x34
};
// lua_tolstring：保存 L/idx/len，然后 index2addr + cmp w1,#1
static const uint8_t kH5GGSigTolstr[] = {
    0xF3,0x03,0x02,0xAA, 0xF5,0x03,0x01,0xAA, 0xF4,0x03,0x00,0xAA,
    0x09,0x10,0x40,0xF9, 0x3F,0x04,0x00,0x71, 0x2B,0x01,0x00,0x54
};
// luaL_loadstring：mov x19,x1 / mov x20,x0 / mov x0,x1（随后 bl strlen）
// 该序列在 0.16.8 中有 3 处命中，靠「函数体内存在指向自身的 adr（静态 reader getS）」
// 唯一确定真正的 luaL_loadstring（其余两处无此特征）。
static const uint8_t kH5GGSigLoadStr[] = {
    0xFF,0xC3,0x00,0xD1, 0xF4,0x4F,0x01,0xA9, 0xFD,0x7B,0x02,0xA9,
    0xFD,0x83,0x00,0x91, 0xF3,0x03,0x01,0xAA, 0xF4,0x03,0x00,0xAA,
    0xE0,0x03,0x01,0xAA
};

static const H5GGFuncSig kH5GGLuaSigs[] = {
    // sigOffset = 特征首字节相对函数入口的偏移（实测 0.16.8，见上方逐函数反汇编）
    { "gettop",    kH5GGSigGetTop,    sizeof(kH5GGSigGetTop),     0 },
    { "settop",    kH5GGSigSetTop,    sizeof(kH5GGSigSetTop),     4 },
    { "pcallk",    kH5GGSigPcallk,    sizeof(kH5GGSigPcallk),     0 },
    { "tolstring", kH5GGSigTolstr,    sizeof(kH5GGSigTolstr),    16 },
    { "loadstring",kH5GGSigLoadStr,   sizeof(kH5GGSigLoadStr),    0 },
};
static const size_t kH5GGLuaSigCount = sizeof(kH5GGLuaSigs) / sizeof(kH5GGLuaSigs[0]);
// loadstring 在表中的下标（需要额外的「函数内 adr 自引用」判据）
#define H5GG_SIG_IDX_LOADSTRING 4

// 校验「某个地址处确实是该函数」（用于否决 stale profile）
static BOOL H5GGAddrMatchesSig(uint64_t entry, const H5GGFuncSig* s)
{
    if (!entry || !s) return NO;
    uint64_t at = entry + (uint64_t)s->sigOffset;   // 单向：入口 → 特征
    if (!H5GGIsExecutablePointer(at)) return NO;
    if (!H5GGIsExecutablePointer(at + s->len - 1)) return NO;
    return memcmp((const void*)(uintptr_t)at, s->bytes, s->len) == 0;
}

// 取指定 image 的 __TEXT,__text 运行时区间
static BOOL H5GGTextSectionRange(uint64_t header, uint64_t* outStart, uint64_t* outSize)
{
    if (!outStart || !outSize) return NO;
    *outStart = 0; *outSize = 0;
    const struct mach_header_64* hdr = (const struct mach_header_64*)(uintptr_t)header;
    if (!hdr || hdr->magic != MH_MAGIC_64) return NO;
    const uint8_t* p = (const uint8_t*)hdr + sizeof(struct mach_header_64);
    const uint8_t* end = p + hdr->sizeofcmds;
    for (uint32_t c = 0; c < hdr->ncmds && p + 8 <= end; c++) {
        uint32_t cmd = *(const uint32_t*)p;
        uint32_t cmdsize = *(const uint32_t*)(p + 4);
        if (cmdsize < 8 || p + cmdsize > end) break;
        if (cmd == LC_SEGMENT_64) {
            const struct segment_command_64* seg = (const struct segment_command_64*)p;
            if (strcmp(seg->segname, "__TEXT") == 0) {
                const struct section_64* sect =
                    (const struct section_64*)(p + sizeof(struct segment_command_64));
                for (uint32_t i = 0; i < seg->nsects; i++, sect++) {
                    if (strcmp(sect->sectname, "__text") == 0) {
                        // 运行时地址 = 加载基址 + (section 相对 vmaddr 的偏移)
                        *outStart = header + (sect->addr - seg->vmaddr);
                        *outSize = sect->size;
                        return YES;
                    }
                }
            }
        }
        p += cmdsize;
    }
    return NO;
}

// loadstring 专用判据：真正的 luaL_loadstring 会 adr 引用自身内部的静态 reader(getS)。
// 其余同形代码（如 luaL_loadfilex 变体）没有这一自引用，据此唯一区分。
static BOOL H5GGHasInternalAdr(uint64_t entry, uint64_t textStart, uint64_t textSize)
{
    if (!entry || entry + 0x40 > textStart + textSize) return NO;
    const uint8_t* base = (const uint8_t*)(uintptr_t)entry;
    for (uint64_t k = 0; k < 0x40; k += 4) {
        uint32_t w = *(const uint32_t*)(base + k);
        if ((w & 0x9F000000) != 0x10000000) continue;   // ADR（非 ADRP）
        int64_t immlo = (w >> 29) & 3;
        int64_t immhi = (w >> 5) & 0x7FFFF;
        int64_t imm = (immhi << 2) | immlo;
        if (imm & (1 << 20)) imm -= (1 << 21);
        int64_t tgt = (int64_t)(entry + k) + imm;
        int64_t delta = tgt - (int64_t)entry;
        if (delta > -0x100 && delta < 0x40) return YES;
    }
    return NO;
}

// loadstring 的复合判据：入口特征 + 函数体内 adr 自引用（静态 reader getS）
static BOOL H5GGLoadstringMatches(uint64_t entry, uint64_t textStart, uint64_t textSize)
{
    if (!H5GGAddrMatchesSig(entry, &kH5GGLuaSigs[H5GG_SIG_IDX_LOADSTRING])) return NO;
    return H5GGHasInternalAdr(entry, textStart, textSize);
}

// 一次遍历同时匹配全部特征；返回每个特征的命中次数与首个命中地址
static void H5GGScanLuaSignatures(uint64_t textStart, uint64_t textSize,
                                  uint64_t* outAddrs, int* outCounts)
{
    for (size_t i = 0; i < kH5GGLuaSigCount; i++) { outAddrs[i] = 0; outCounts[i] = 0; }
    if (!textStart || textSize < 64) return;
    const uint8_t* base = (const uint8_t*)(uintptr_t)textStart;
    for (uint64_t off = 0; off + 40 <= textSize; off += 4) {
        uint8_t b = base[off];
        // 快速分派：五条特征首字节分别是 FD / FD / FF / F3 / FF
        if (b != 0xFD && b != 0xFF && b != 0xF3) continue;
        for (size_t i = 0; i < kH5GGLuaSigCount; i++) {
            const H5GGFuncSig* s = &kH5GGLuaSigs[i];
            if (s->bytes[0] != b) continue;
            if (off + s->len > textSize) continue;
            if (memcmp(base + off, s->bytes, s->len) == 0) {
                if (i == H5GG_SIG_IDX_LOADSTRING &&
                    !H5GGHasInternalAdr(textStart + off, textStart, textSize)) continue;
                if (outCounts[i] == 0) outAddrs[i] = textStart + off;
                outCounts[i]++;
                if (outCounts[i] > 8) break;   // 过多命中视为不可信，提前退出该特征
            }
        }
    }
}

// [v15.5] 本地预筛：只看已经读进 buffer 的头 0x28 字节，不做任何系统调用。
// 目的：把「tt==8 且三个指针像样」的位置挑出来，剩下极少数才去做完整校验，
// 扫描吞吐因此从「每 16 字节一次 mach_vm_read」变成「每 1MB 一次」。
static BOOL H5GGStateHeaderLooksSane(const uint8_t* p, uint64_t cand)
{
    if (!p || !cand) return NO;
    uint64_t top = 0, g = 0, ci = 0;
    memcpy(&top, p + 0x10, 8);
    memcpy(&g,   p + 0x18, 8);
    memcpy(&ci,  p + 0x20, 8);
    const uint64_t lo = 0x100000000ULL, hi = 0x00007FFFFFFFFFFFULL;
    if (top < lo || g < lo || ci < lo) return NO;
    if (top > hi || g > hi || ci > hi) return NO;
    if ((top | g | ci) & 7) return NO;
    return YES;
}

// [v15.6] 链路诊断：记录「主二进制 / __text 范围 / 每条特征命中数 / 最终掩码」。
// 目的是终结「只看到 2/12，不知道卡在哪」的反复试错 —— 用户截图即可定位。
static NSString* gH5GGDiag = nil;
// [v15.7] game 单例直链结果诊断（供 UI / autoConnect 报表）
static NSString* gH5GGDirectDiag = nil;

// [v15.5] 函数定位统一入口：特征优先，profile 兜底复核。
// 返回位掩码：bit0 gettop / bit1 settop / bit2 pcallk / bit3 tolstring / bit4 loadstring
static uint32_t H5GGRefineLuaFunctions(uint64_t mainHdr, uint64_t* io[5])
{
    if (!io) return 0;
    uint64_t ts = 0, tsz = 0;
    BOOL haveText = mainHdr && H5GGTextSectionRange(mainHdr, &ts, &tsz);
    uint64_t addrs[8] = {0};
    int counts[8] = {0};

    if (haveText) {
        H5GGScanLuaSignatures(ts, tsz, addrs, counts);
        // 1) 唯一命中 ⇒ 直接采用，覆盖 profile 里的 RVA
        for (size_t i = 0; i < kH5GGLuaSigCount && i < 5; i++) {
            if (counts[i] != 1 || !addrs[i]) continue;
            uint64_t entry = addrs[i] - (uint64_t)kH5GGLuaSigs[i].sigOffset;
            if (!H5GGIsExecutablePointer(entry)) continue;
            if (H5GGPointerBelongsToSelf(entry)) continue;   // [v15.9] 拒绝自身内嵌引擎特征
            *io[i] = entry;
        }
    }

    // 2) 逐字节复核：profile 给的地址必须真的是这个函数；不符只清它自己。
    //    v15.4 在这里连坐清空了 loadstring/getglobal/type，是「全不可用」的直接原因。
    for (size_t i = 0; i < 4; i++) {
        if (*io[i] && !H5GGAddrMatchesSig(*io[i], &kH5GGLuaSigs[i])) *io[i] = 0;
    }
    if (*io[4] && haveText && !H5GGLoadstringMatches(*io[4], ts, tsz)) *io[4] = 0;

    uint32_t m = 0;
    for (size_t i = 0; i < 5; i++) if (*io[i]) m |= (1u << i);

    gH5GGDiag = [NSString stringWithFormat:@"hdr=0x%llX text=%lluKB/@0x%llX hits=%d,%d,%d,%d,%d mask=0x%X",
                 mainHdr, haveText ? (unsigned long long)(tsz / 1024) : 0ULL,
                 haveText ? ts : 0ULL,
                 haveText ? counts[0] : -1, haveText ? counts[1] : -1,
                 haveText ? counts[2] : -1, haveText ? counts[3] : -1,
                 haveText ? counts[4] : -1, m];
    return m;
}

- (int)scanForLuaStates:(int)maxStates
{
    [_candidates removeAllObjects];
    if (maxStates <= 0) maxStates = 16;
    if (maxStates > 4096) maxStates = 4096;

    // [v16.0] 第一步：game 单例直链（光遇源码 FindLuaMainState 第一步）。快且绝不误判。
    uint64_t header = H5GGSkyExecutableHeader();
    if (!header) header = [self imageHeaderForIndex:-1];
    uint32_t validation = 0;
    uint64_t direct = header ? H5GGSkyFindStateDirect(header, &validation) : 0;
    gH5GGDirectDiag = direct ? [NSString stringWithFormat:@"0x%llX", direct]
                             : [NSString stringWithFormat:@"miss(code=%u)", validation];
    if (direct) {
        [_candidates addObject:@(direct)];
        _luaState = direct;
        _lastError = @"";
        return 1;
    }

    // [v16.0] 第二步回退：502.0 版本指针定向扫描（照搬光遇 FindLuaMainState 回退）。
    // 只扫「可读+可写且常驻」区域，用 memchr 按版本地址首字节定位，命中后反推 global
    // 再用 9 项校验确认。只读、有界，绝不无脑扫 1.5GB 再把假候选交给 Lua。
    if (!header) {
        _lastError = @"未找到主可执行文件 header";
        return 0;
    }
    uint64_t expectedVersionAddr = header + kSky168VersionRva;
    uint8_t firstByte = (uint8_t)(expectedVersionAddr & 0xFF);
    const size_t kChunk = 1 << 20;
    NSMutableData* chunkData = [NSMutableData dataWithLength:kChunk];
    uint8_t* buf = (uint8_t*)chunkData.mutableBytes;
    mach_vm_address_t address = 0;
    uint64_t totalRead = 0;
    uint32_t versionHits = 0;

    // 顺序枚举可读写的常驻区域，用 memchr 找版本指针，找到 global 后立即 9 项校验。
    // 区域总数有上限（4096），全部只读，不会再无脑扫 1.5GB。
    uint32_t regionGuard = 0;
    while (_candidates.count < (NSUInteger)maxStates && regionGuard++ < 4096) {
        vm_region_basic_info_data_64_t info;
        memset(&info, 0, sizeof(info));
        mach_msg_type_number_t cnt = VM_REGION_BASIC_INFO_COUNT_64;
        mach_port_t object = MACH_PORT_NULL;
        mach_vm_size_t size = 0;
        kern_return_t kr = mach_vm_region(mach_task_self(), &address, &size,
            VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &cnt, &object);
        if (object != MACH_PORT_NULL) mach_port_deallocate(mach_task_self(), object);
        if (kr != KERN_SUCCESS || size == 0) break;
        BOOL writable = (info.protection & VM_PROT_READ) && (info.protection & VM_PROT_WRITE);
        if (writable && size <= (2ULL << 30)) {
            for (mach_vm_address_t off = 0; off < size; ) {
                size_t want = (size_t)MIN((uint64_t)kChunk, size - off);
                vm_size_t copied = 0;
                kern_return_t rk = vm_read_overwrite(mach_task_self(), address + off,
                    (vm_size_t)want, (vm_address_t)buf, &copied);
                if (rk == KERN_SUCCESS && copied >= sizeof(uintptr_t)) {
                    totalRead += copied;
                    uint8_t* cursor = buf;
                    uint8_t* end = buf + copied - sizeof(uintptr_t);
                    while (cursor <= end) {
                        uint8_t* hit = (uint8_t*)memchr(cursor, firstByte, (size_t)(end - cursor + 1));
                        if (!hit) break;
                        if (((uintptr_t)hit & (alignof(uintptr_t) - 1)) == 0) {
                            uint64_t value = 0;
                            memcpy(&value, hit, sizeof(value));
                            if (value == expectedVersionAddr &&
                                (uint64_t)(address + off + (uintptr_t)(hit - buf)) >= kSkyGSVersionOff) {
                                versionHits++;
                                uint64_t global = (uint64_t)(address + off + (uintptr_t)(hit - buf)) - kSkyGSVersionOff;
                                uint64_t mainThread = 0;
                                if (H5GGSkyReadVal(global + kSkyGSThreadOff, &mainThread) &&
                                    H5GGSkyValidateState(mainThread, expectedVersionAddr) == 0) {
                                    NSNumber* v = @(mainThread);
                                    if (![_candidates containsObject:v]) [_candidates addObject:v];
                                }
                            }
                        }
                        cursor = hit + 1;
                    }
                }
                off += want;
            }
        }
        if (size == 0) break;
        address += size;
    }

    if (!_candidates.count) {
        _lastError = [NSString stringWithFormat:
            @"未定位到 lua_State（game 单例直链校验码 %u；502.0 版本指针扫描 %.0f MB / %u 命中未通过校验）。"
            "请确认已注入 com.netease.sky 并进入过游戏场景。",
            validation, totalRead / 1048576.0, versionHits];
        return 0;
    }
    _luaState = [_candidates.firstObject unsignedLongLongValue];
    _lastError = @"";
    return (int)_candidates.count;
}

// [v15.6] 在候选 state 上真实执行 `return type(game)`，返回结果字符串。
// nil = 该状态不可执行；"table" = 确认为游戏主状态；其它 = 可执行但不是游戏状态。
- (NSString*)probeStateResult:(uint64_t)address
{
    if (!address) return nil;
    if (!_gettop || !_settop || !_tolstring || !_loadstring || (!_pcallk && !_pcall)) return nil;
    if (_port != mach_task_self()) return nil;
    // 结构先行：明显不是 lua_State 的地址绝不去执行，避免在假状态上写内存崩溃
    if (!H5GGLooksLikeLuaState(address, _port)) return nil;

    void* L = (void*)(uintptr_t)address;
    __block NSString* out = nil;
    dispatch_block_t work = ^{
        @synchronized (self) {
            @try {
                int oldTop = _gettop(L);
                if (oldTop < 0 || oldTop > 1000000) return;   // 畸形栈深度，直接放弃
                int st = _loadstring(L, "local ok,t=pcall(type,game); if ok then return t end; return 'ERR:'..tostring(t)");
                if (st != 0) { _settop(L, oldTop); return; }  // 编译失败 = 不是可用状态
                st = (_luaVersion == 51 && _pcall) ? _pcall(L, 0, 1, 0)
                                                   : (_pcallk ? _pcallk(L, 0, 1, 0, NULL, NULL)
                                                              : _pcall(L, 0, 1, 0));
                if (st == 0) {
                    size_t len = 0;
                    const char* s = _tolstring(L, -1, &len);
                    if (s && len && len < 128)
                        out = [[NSString alloc] initWithBytes:s length:len encoding:NSUTF8StringEncoding];
                }
                _settop(L, oldTop);       // 无论成败都还原栈，绝不污染宿主
            }
            @catch (NSException* ex) { out = nil; }
        }
    };
    CFRunLoopRef grl = [self gameRunLoopForBridge];
    if (grl) {
        if (!H5GGRunOnGameSync(grl, work, 3.0)) return nil;
    } else if ([NSThread isMainThread]) {
        work();
    } else if (!H5GGRunOnMainSync(work, 3.0)) {
        return nil;
    }
    return out;
}

- (BOOL)setLuaState:(uint64_t)address
{
    if (address == 0) { _luaState = 0; return YES; }
    if (!H5GGLooksLikeLuaState(address, _port)) {
        _lastError = [NSString stringWithFormat:@"地址 0x%llX 不符合 lua_State 结构特征", address];
        return NO;
    }
    // [v15.6] 手动填的若是一个协程，自动折算到主状态：协程与主状态共享 global_State，
    // 但只有主状态能安全承载「从外部注入的整段脚本」。
    uint64_t mt = H5GGMainThreadOfState(address, _port);
    _luaState = mt ? mt : address;
    _lastError = @"";
    return YES;
}

- (BOOL)validateCurrentState
{
    if (!_luaState) { _lastError = @"未设置 lua_State"; return NO; }
    // [v15.4] 核心函数是 gettop/settop/tolstring；getglobal/type 仅在深度校验时需要
    if (!_gettop || !_settop || !_tolstring) {
        _lastError = @"Lua 核心函数未就绪（需 gettop/settop/tolstring）"; return NO;
    }
    // 注入模式（同地址空间）才可直接调用；跨进程拒绝执行
    if (_port != mach_task_self()) {
        _lastError = @"跨进程模式不支持直接执行宿主 Lua 函数（请注入到目标进程）";
        return NO;
    }
    // [v15.3] 结构校验（读内存）任意线程可做，不依赖具体执行线程。
    // [v15.4] 用 profile 的 versionRVA 精确判断代次，避免 "0.16.8" 被子串 "0.16" 误判。
    void* L = (void*)(uintptr_t)_luaState;
    NSNumber* verRva = _offsets[@"versionRVA"];
    if (_luaVersion == 52 && verRva && [verRva isKindOfClass:NSNumber.class] &&
        [verRva unsignedLongLongValue] != 0) {
        uint64_t header = [self imageHeaderForIndex:-1];
        if (!H5GGValidateSkyState(_luaState, header, [verRva unsignedLongLongValue])) {
            _lastError = @"lua_State 未通过精确校验（版本锚点 / 主线程自引用不符）";
            return NO;
        }
    } else if (![self probeStateLayout:L]) {
        return NO;
    }

    // [v15.6] 用「真实执行一次」来验证，取代原来的 getglobal 探测。
    // 原因：特征扫描模式下 getglobal/type 常常不存在，旧代码只能「跳过验证并放行」，
    // 于是界面显示验证通过、实际执行却全失败。probeStateResult 只用核心 5 函数，
    // 成功返回 table 就说明「这个 state 真的能跑我们的脚本，而且能看到游戏全局」。
    NSString* ty = [self probeStateResult:_luaState];
    if (!ty.length) {
        _lastError = @"该 state 无法执行 Lua（loadstring/pcall 失败，可能不是可用的主状态）";
        return NO;
    }
    if (![ty isEqualToString:@"table"]) {
        _lastError = [NSString stringWithFormat:
            @"state 可执行，但 type(game) = %@（可能不是游戏主状态，或尚未进入场景）", ty];
        return NO;
    }
    _lastError = @"";
    return YES;
}

// [v15.5] 结构校验与扫描器共用同一套判据（tt + ci->func + registry Table），
// 不再读 stackSize。旧实现把 +0x50 当 stacksize —— 那是 twups 指针，真机上
// 必然越界，既让扫描 0 命中，也让用户手填的正确地址被拒。
- (BOOL)probeStateLayout:(void*)L
{
    if (_luaVersion != 52) return YES;
    if (!H5GGLooksLikeLuaState((uint64_t)L, mach_task_self())) {
        _lastError = @"lua_State 结构校验失败（tt≠8 / ci->func 越界 / registry 不是 table）";
        return NO;
    }
    return YES;
}

// [v15.4] 懒加载游戏 runloop。任何 Sky profile（带 versionRVA）在注入模式下都需要：
// 宿主 lua_State 属于游戏的 "MainThread"，在 UI 线程调用会抢栈崩溃。
- (CFRunLoopRef)gameRunLoopForBridge
{
    if (_gameLoopResolved) return _gameRunLoop;
    _gameLoopResolved = YES;
    // [v15.5] 只要确认是 Lua 5.2 就直接找游戏主线程：不再要求 profile 带 versionRVA。
    // 特征扫描路径可能完全没有 RVA，但它照样是宿主 Lua，照样不能在 UI 线程乱调。
    if (_port == mach_task_self() && _luaVersion == 52) {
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
    // [v15.6] 真实「能力」而非「指针个数」。
    // 旧版把 12 个函数指针全绿当成可用前提，但特征扫描天生只恢复 5 个，
    // 于是界面长期显示 5/12、8/12，用户以为坏了 —— 实际早就能跑。
    BOOL canExec  = _gettop && _settop && _tolstring && _loadstring && (_pcallk || _pcall);
    BOOL canRead  = canExec || (_getglobal && _luaType);
    BOOL canCall  = canExec;
    int caps = 0;
    if (canExec) caps++; if (canRead) caps++; if (canCall) caps++;
    d[@"canExecute"] = @(canExec);
    d[@"canReadGlobal"] = @(canRead);
    d[@"canCallFunction"] = @(canCall);
    d[@"capabilities"] = [NSString stringWithFormat:@"%d/3", caps];
    d[@"bootstrap"] = @(!(_getglobal && _luaType && _pushnumber) && canExec);
    if (_pickLog.length) d[@"pickLog"] = _pickLog;
    d[@"diag"] = gH5GGDiag ?: @"";
    d[@"direct"] = gH5GGDirectDiag ?: @"-";
    d[@"autoStage"] = _autoStage ?: @"idle";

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
    // [v15.6] 核心只算「执行一段脚本真正必需」的 5 个：gettop/settop/tolstring/
    // loadstring/pcall。getglobal/type/push* 已可由这 5 个自举出来，不再计入核心，
    // 否则特征扫描路径永远显示「核心 6/7」，把可用状态误报成故障。
    int core = 0;
    if (_gettop) core++; if (_settop) core++; if (_tolstring) core++;
    if (_loadstring) core++; if (_pcallk || _pcall) core++;
    d[@"coreResolved"] = @(core);
    d[@"coreTotal"] = @(5);
    // [v15.5] 逐函数地址：出问题时一眼能看出「哪个函数是 0 / 哪个地址跑偏」，
    // 不必再靠截图猜。只暴露地址，不涉及任何用户数据。
    NSMutableDictionary* fm = [NSMutableDictionary dictionary];
    if (_gettop)     fm[@"gettop"]     = [NSString stringWithFormat:@"0x%llX", (unsigned long long)(uintptr_t)_gettop];
    if (_settop)     fm[@"settop"]     = [NSString stringWithFormat:@"0x%llX", (unsigned long long)(uintptr_t)_settop];
    if (_getglobal)  fm[@"getglobal"]  = [NSString stringWithFormat:@"0x%llX", (unsigned long long)(uintptr_t)_getglobal];
    if (_luaType)    fm[@"type"]       = [NSString stringWithFormat:@"0x%llX", (unsigned long long)(uintptr_t)_luaType];
    if (_tolstring)  fm[@"tolstring"]  = [NSString stringWithFormat:@"0x%llX", (unsigned long long)(uintptr_t)_tolstring];
    if (_tonumber)   fm[@"tonumber"]   = [NSString stringWithFormat:@"0x%llX", (unsigned long long)(uintptr_t)_tonumber];
    if (_loadstring) fm[@"loadstring"] = [NSString stringWithFormat:@"0x%llX", (unsigned long long)(uintptr_t)_loadstring];
    if (_pcallk)     fm[@"pcallk"]     = [NSString stringWithFormat:@"0x%llX", (unsigned long long)(uintptr_t)_pcallk];
    if (_pcall)      fm[@"pcall"]      = [NSString stringWithFormat:@"0x%llX", (unsigned long long)(uintptr_t)_pcall];
    d[@"functions"] = fm;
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
    if (!_luaState) return @"未设置 lua_State（请先等待自动连接完成）";
    if (!_gettop || !_settop || !_loadstring || !_pcallk || !_tolstring) {
        return @"Lua 直链函数未就绪（等待自动连接完成）";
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
                // 光遇是魔改 Lua 5.2，统一走 6 参 lua_pcallk（与源码 ExecuteLuaProgram 一致）。
                st = _pcallk(L, 0, H5GG_LUA_MULTRET, 0, NULL, NULL);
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
    if (!_luaState) return [NSNull null];
    if (_port != mach_task_self()) return [NSNull null];

    // [v15.6] 能力降级：getglobal/type/tonumber 只在 dlsym/symtab/profile 齐全时才有，
    // 特征扫描路径通常只恢复 5 个核心函数。旧实现在这里直接 return NSNull ——
    // 这就是「函数 5/12、界面全灰、读什么都是 null」的直接原因。
    // 现在只要 gettop/settop/tolstring/loadstring/pcallk 在，就走 Lua 自举取值。
    BOOL native = (_getglobal && _luaType && _gettop && _settop);
    if (!native && !(_gettop && _settop && _tolstring && _loadstring && (_pcallk || _pcall)))
        return [NSNull null];

    NSString* expr = H5GGSafeExpr(safeName, nil);
    if (!expr) return [NSNull null];

    CFRunLoopRef grl = [self gameRunLoopForBridge];
    __block id result = [NSNull null];
    dispatch_block_t work = ^{
        void* L = (void*)(uintptr_t)_luaState;
        __block int top = 0;
        @synchronized (self) {
        @try {
            top = _gettop(L);
            if (native) {
                _getglobal(L, expr.UTF8String);
                int ty = _luaType(L, -1);
                if (ty == H5GG_LUA_TNUMBER && _tonumber) {
                    result = @(_tonumber(L, -1));
                } else if (ty == H5GG_LUA_TSTRING && _tolstring) {
                    size_t len = 0; const char* s = _tolstring(L, -1, &len);
                    result = s ? [[NSString alloc] initWithBytes:s length:len encoding:NSUTF8StringEncoding] : @"";
                } else if (ty == H5GG_LUA_TBOOLEAN) {
                    result = @(NO);
                } else if (ty == H5GG_LUA_TTABLE) {
                    result = @"table";
                }
            } else {
                // 自举：把值 tostring 回来，容器类型只回报类型名（与原生路径语义一致）
                NSString* code = [NSString stringWithFormat:
                    @"local _v=%@; local _t=type(_v); "
                     "if _t=='table' or _t=='function' or _t=='userdata' or _t=='thread' then return _t end; "
                     "return tostring(_v)", expr];
                int st = _loadstring(L, code.UTF8String);
                if (st == 0) {
                    st = (_luaVersion == 51 && _pcall) ? _pcall(L, 0, 1, 0)
                                                       : (_pcallk ? _pcallk(L, 0, 1, 0, NULL, NULL)
                                                                  : _pcall(L, 0, 1, 0));
                }
                if (st == 0) {
                    size_t len = 0; const char* s = _tolstring(L, -1, &len);
                    if (s && len) {
                        NSString* sv = [[NSString alloc] initWithBytes:s length:len encoding:NSUTF8StringEncoding];
                        if ([sv isEqualToString:@"nil"]) result = [NSNull null];
                        else if ([sv isEqualToString:@"table"] || [sv isEqualToString:@"function"] ||
                                 [sv isEqualToString:@"userdata"] || [sv isEqualToString:@"thread"])
                            result = sv;
                        else result = sv ?: [NSNull null];
                    }
                }
            }
        }
        @catch (NSException* ex) {
            result = [NSNull null]; // 读取失败返回 null，绝不让异常冒泡中断脚本
        }
        @finally {
            if (top > 0 && _settop) _settop(L, top);
        }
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
    if (!_luaState) return @"Lua 桥接器未就绪（先初始化并绑定 State）";
    if (_port != mach_task_self()) return @"跨进程模式不支持直接执行宿主 Lua 函数";

    // [v15.6] 与 getGlobal 同样的能力降级：没有 getglobal/push* 时用 Lua 自举调用，
    // 不再直接报「未就绪」。特征扫描路径只需 5 个核心函数即可完成全部调用能力。
    BOOL native = (_getglobal && _gettop && _settop && _tolstring && (_pcallk || _pcall));
    BOOL bootstrap = (_gettop && _settop && _tolstring && _loadstring && (_pcallk || _pcall));
    if (!native && !bootstrap) return @"Lua 函数指针未就绪（缺少 loadstring/pcall 等核心函数）";

    NSString* expr = H5GGSafeExpr(safeName, nil);
    if (!expr) return @"函数名含非法字符（只允许字母数字 _ . : [ ] ( ) @）";

    // 参数必须是数组，且数量受限（防止畸形输入压爆宿主 Lua 栈）
    NSArray* safeArgs = [args isKindOfClass:NSArray.class] ? args : @[];
    if (safeArgs.count > 64) return @"参数过多（最多 64 个）";

    NSMutableString* argStr = [NSMutableString string];
    for (id a in safeArgs) {
        if (argStr.length) [argStr appendString:@","];
        if ([a isKindOfClass:NSNumber.class]) {
            const char* t = [(NSNumber*)a objCType];
            if (t && (strcmp(t, @encode(BOOL)) == 0 || strcmp(t, "c") == 0)) {
                [argStr appendString:([(NSNumber*)a boolValue] ? @"true" : @"false")];
            } else {
                double dv = [(NSNumber*)a doubleValue];
                if (!isfinite(dv)) [argStr appendString:@"0"];   // nan/inf 不是合法 Lua 数字
                else [argStr appendFormat:@"%.17g", dv];
            }
        } else if ([a isKindOfClass:NSString.class]) {
            [argStr appendString:[self luaQuote:(NSString*)a]];
        } else {
            [argStr appendString:@"nil"];                        // NSNull / 其他 → nil
        }
    }

    CFRunLoopRef grl = [self gameRunLoopForBridge];
    __block NSString* error = @"";
    dispatch_block_t work = ^{
        void* L = (void*)(uintptr_t)_luaState;
        __block int oldTop = 0;
        @synchronized (self) {
        @try {
            oldTop = _gettop(L);
            if (native) {
                _getglobal(L, expr.UTF8String);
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
            } else {
                // 自举：把「取函数 + 传参 + pcall + 取返回值」全部交给 Lua 自己做，
                // 既不依赖 getglobal/push*，也不会因为 ABI 参数错位而崩到宿主。
                NSString* code = [NSString stringWithFormat:
                    @"local _f=%@; if type(_f)~='function' then return 'ERR:全局函数不存在或不是函数' end; "
                     "local _ok,_r=pcall(_f%@%@); "
                     "if not _ok then return 'ERR:'..tostring(_r) end; "
                     "return tostring(_r)",
                    expr, safeArgs.count ? @"," : @"", argStr];
                int st = _loadstring(L, code.UTF8String);
                if (st != 0) {
                    error = H5GGSafeLuaError(L, _tolstring, _luaType, @"调用脚本编译失败");
                } else {
                    st = (_luaVersion == 51 && _pcall) ? _pcall(L, 0, 1, 0)
                                                       : (_pcallk ? _pcallk(L, 0, 1, 0, NULL, NULL)
                                                                  : _pcall(L, 0, 1, 0));
                    if (st != 0) {
                        error = H5GGSafeLuaError(L, _tolstring, _luaType, @"调用失败");
                    } else {
                        size_t len = 0; const char* s = _tolstring(L, -1, &len);
                        NSString* rv = (s && len)
                            ? [[NSString alloc] initWithBytes:s length:len encoding:NSUTF8StringEncoding] : @"";
                        if ([rv hasPrefix:@"ERR:"]) error = [rv substringFromIndex:4];
                    }
                }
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
