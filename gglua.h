//
//  gglua.h
//  H5GG gglua 兼容层 —— 在 iOS 上提供与 Android GameGuardian gg.* Lua API 一致的接口
//
//  设计目标：
//   1) 内嵌 Lua 5.3.6，完整实现 gg.* 的全部函数/常量；
//   2) gg.hookLua(name, fn) 可 hook 脚本中的全局 Lua 函数；
//   3) h5gg.hookLua(name, jsFn) 把 JS 回调挂到 Lua 全局函数上；
//   4) 复用优化后的 JJMemoryEngine，不重复造轮子。
//

#ifndef gglua_h
#define gglua_h

#import <Foundation/Foundation.h>

@class h5ggEngine;

@interface GGLuaEngine : NSObject

@property (nonatomic, assign) h5ggEngine* host;

- (instancetype)initWithHost:(h5ggEngine*)host;

// 执行 Lua 代码 / 文件
- (BOOL)doString:(NSString*)code;
- (BOOL)doFile:(NSString*)path;

// 取得最后一个错误
- (NSString*)lastError;

// print 输出捕获（nil 时仅 NSLog）；供原生调试控制台实时显示脚本 print 结果
@property (nonatomic, copy) void (^outputHandler)(NSString* line);
- (void)appendOutput:(NSString*)line;

// hook Lua 全局函数（Lua 脚本内 gg.hookLua 使用）
- (BOOL)hookGlobal:(NSString*)name replacement:(int)luaFuncRef callbackId:(int)callbackId;
- (BOOL)unhookGlobal:(NSString*)name;
- (BOOL)hasHook:(NSString*)name;
- (int)originalRefForName:(NSString*)name;

// JS 回调转 Lua 函数：返回 registry ref
- (int)registerJSCallback:(id)jsCallback;

// 关闭引擎（释放 lua_State）
- (void)close;

@end

// ---------------------------------------------------------------------------
// 原生 Lua VM hook（hook 目标进程内嵌的 lua_* C 函数）
// 使用 MobileSubstrate 的 MSHookFunction；弱链接，失败时返回 NO。
// ---------------------------------------------------------------------------
BOOL H5GGHookNativeLuaFunction(void* function, void* replacement, void** original);

#endif /* gglua_h */
