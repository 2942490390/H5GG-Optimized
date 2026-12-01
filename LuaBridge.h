//
//  LuaBridge.h
//  H5GG 宿主 Lua 桥接器 (Host Lua Bridge)
//
//  原理来源：对 Sky Lua Console dylib 的反汇编分析（详见 LUA_BRIDGE_ANALYSIS.md）
//  与 gglua.mm 的「内嵌 Lua 5.3.6 引擎」不同，本模块复刻的是另一套机制：
//    1) 不自带 Lua VM，而是定位宿主进程内已存在的 lua_State；
//    2) 解析宿主内嵌 Lua 引擎的 C API 函数指针（dlsym 或 profile 偏移）；
//    3) 直接在该 lua_State 上 loadstring + pcall 执行脚本；
//    4) 配套事件 helper 脚本（StartEvent/StopEvent/SetEventColor）。
//
//  注意：直接调用宿主 lua_* 函数要求 H5GG 注入在目标进程内（同地址空间）。
//        跨进程模式下仅支持内存读写探测，函数执行会被拒绝并返回错误。
//

#ifndef LuaBridge_h
#define LuaBridge_h

#import <Foundation/Foundation.h>
#include <mach/mach.h>

@interface H5GGLuaBridge : NSObject

+ (instancetype)sharedBridge;

// --- 目标进程配置 ---
// port 为 MACH_PORT_NULL 或 mach_task_self() 时表示当前进程（注入模式）
- (void)setTargetPort:(mach_port_t)port pid:(pid_t)pid;

// --- 函数解析配置 ---
// 使用内置 profile（"sky-7.9" / "generic"），返回是否加载成功
- (BOOL)useProfile:(NSString*)name;

// [v11] 目标 Lua 版本：@"5.1" / @"5.2" / @"5.3" / @"auto"
//  5.1 的 lua_pcall 只接受 4 个参数、没有 lua_pcallk；
//  5.2/5.3 使用 lua_pcallk。版本选错会导致 pcall 调用约定不匹配。
- (void)setLuaVersion:(NSString*)ver;
- (NSString*)luaVersion;

// [v11] 通过 Mach-O 符号表（LC_SYMTAB / nlist）解析 lua_* 函数。
//  dlsym 只能拿到导出符号；很多游戏（含光遇）的 Lua 是静态链入且未导出，
//  但只要二进制没被完全 strip，nlist 里仍有本地符号，这条路能直接拿到地址。
- (int)discoverFunctionsViaSymtab;
// 自定义偏移字典，键: gettop/settop/getglobal/tolstring/type/loadstring/pcallk/tonumber/
//   pushnumber/pushstring/gettable/pop + imageIndex/baseOffset（均为相对 image header 的偏移）
- (BOOL)setOffsets:(NSDictionary*)offsets;
// 从 dyld 已加载 image 中通过 dlsym(RTLD_DEFAULT) 查找导出的 lua_* 符号
- (int)discoverFunctionsViaDlsym;

// --- lua_State 定位 ---
// 扫描目标进程内存，返回找到的候选数量（最多 maxStates 个）
- (int)scanForLuaStates:(int)maxStates;
// 手动指定 lua_State 地址（0 表示清除）
- (BOOL)setLuaState:(uint64_t)address;
// 用 game 全局检测当前 state 是否为游戏主状态
- (BOOL)validateCurrentState;
// 返回状态字典（state 地址、函数指针、是否已就绪、profile、错误）
- (NSDictionary*)status;

// --- 脚本执行 ---
// 在当前 lua_State 上执行代码，返回错误字符串（空串表示成功）
- (NSString*)executeCode:(NSString*)code;
// 异步执行（在目标进程主线程/runloop 上执行；注入模式有效）
- (void)executeCodeAsync:(NSString*)code completion:(void (^)(NSString* error))completion;
// 读取全局变量（返回 NSNumber/NSString/NSNull）
- (id)getGlobal:(NSString*)name;
// 调用全局函数（args 支持 NSNumber/NSString/NSNull），返回执行错误（空串为成功）
- (NSString*)callFunction:(NSString*)name args:(NSArray*)args;

// --- 事件 helper 脚本 ---
// 注入 StartEvent/StopEvent/SetEventColor 等 helper（返回错误，空串为成功）
- (NSString*)installHelpers;
- (NSString*)startEvent:(NSString*)name;
- (NSString*)stopEvent:(NSString*)eventExpr;
- (NSString*)setEventColor:(NSString*)eventExpr red:(double)r green:(double)g blue:(double)b alpha:(double)a;

// --- 一键自动连接（v15.8）---
// 复刻成品 Sky Lua Console dylib 的 constructor 自动自举行为：
// 自动识别 Lua 版本 → 解析函数（dlsym/symtab/profile/特征扫描）→
// 定位并绑定主 lua_State（game 单例直链优先）→ 验证 → 安装 helper。
// 全程在调用方线程串行同步执行；内部每一步都有超时与防御，不会阻塞/崩溃 UI。
// 返回 YES 表示「CanExecute 且已绑定可通过 type(game) 自检的主状态」。
// 失败时 status[@"error"] / status[@"autoStage"] 会说明卡在哪一步。
- (BOOL)autoConnect;
// 自动识别目标进程 Lua 版本（返回 "5.1"/"5.2"/"5.3"，无法判定返回 "auto"）。
// 依据：符号表 pcall/pcallk 形态、profile 版本锚点、函数序言 ABI 特征。
- (NSString*)detectLuaVersion;

// --- 复位 ---
- (void)reset;

@end

#endif /* LuaBridge_h */
