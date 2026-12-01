//
//  h5gg.h
//  h5gg
//
//  Created by admin on 11/3/2022.
//

/** 强烈提醒: 请不要修改此JS接口, 以保持js脚本的兼容性 */
/** Strong reminder: Please do not modify this JS interface to maintain the compatibility of js scripts */

#ifndef h5gg_h
#define h5gg_h

extern FloatMenu* floatH5;

//导入JavaScriptCore框架头文件
#include <libgen.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/mount.h>
#import <JavaScriptCore/JavaScriptCore.h>
//导入JJ内存搜索引擎头文件(专为H5GG定制)
#include "MemScan.h"
#include "TopShow.h"
#include "crossproc.h"
#include "gglua.h"
#include "LuaBridge.h"
#include "version"

@protocol h5ggJSExport <JSExport>

-(BOOL)require:(double)minver;

-(void)setFloatTolerance:(NSString*)value;

JSExportAs(searchNumber, -(void)searchNumber:(NSString*)value param2:(NSString*)type param3:(NSString*)memoryFrom param4:(NSString*)memoryTo);

JSExportAs(searchNearby, -(void)searchNearby:(NSString*)value param2:(NSString*)type param3:(NSString*)range);

// 字符串搜索：type 支持 "UTF8"/"UTF16"；可选大小写敏感
JSExportAs(searchString, -(void)searchString:(NSString*)value param2:(NSString*)encoding param3:(BOOL)caseSensitive param4:(NSString*)memoryFrom param5:(NSString*)memoryTo);

// 联合（分组）搜索：value 形如 "100;200;300" 或 "1.5~2.5;9"（同一类型连续排列）
JSExportAs(searchGroup, -(void)searchGroup:(NSString*)values param2:(NSString*)type param3:(NSString*)memoryFrom param4:(NSString*)memoryTo);

// 全局搜索范围（设置页持久化，搜索页留空时自动使用）
-(void)setSearchRangeFrom:(NSString*)from to:(NSString*)to;
-(NSDictionary*)getSearchRange;
-(NSDictionary*)getSearchConfig;

JSExportAs(getValue, -(NSString*)getValue:(NSString*)address param2:(NSString*)type);
JSExportAs(setValue, -(BOOL)setValue:(NSString*)address param2:(NSString*)value param3:(NSString*)type);

// 批量读写（gg.getValues / gg.setValues 的 JS 对应接口，显著减少桥接开销）
JSExportAs(getValues, -(NSArray*)getValues:(NSArray*)items);
JSExportAs(setValues, -(int)setValues:(NSArray*)items);

JSExportAs(editAll, -(int)editAll:(NSString*)value param3:(NSString*)type);

JSExportAs(getResults, -(NSArray*)getResults:(int)maxCount param1:(int)skipCount);

-(long)getResultsCount;
-(void)clearResults;

// GameGuardian Lua API 的 JS 别名
-(long)getResultCount;
-(int)setRanges:(int)mask;
-(int)getRanges;

// hookLua：把 JS 回调挂到 Lua 全局函数（与 gg.hookLua 等价）
JSExportAs(hookLua, -(BOOL)hookLua:(NSString*)functionName callback:(JSValue*)callback);
JSExportAs(unhookLua, -(BOOL)unhookLua:(NSString*)functionName);

// 执行 Lua 脚本
JSExportAs(doLuaString, -(BOOL)doLuaString:(NSString*)code);
JSExportAs(doLuaFile, -(BOOL)doLuaFile:(NSString*)path);
-(NSString*)luaLastError;

-(NSArray*)getLocalScripts;
JSExportAs(pickScriptFile, -(void)pickScriptFile:(JSValue*)callback withTypes:(JSValue*)types);

-(NSArray*)getRangesList:(JSValue*)filter;

-(JSValue*)getProcList:(JSValue*)filter;
-(BOOL)setTargetProc:(pid_t)pid;

JSExportAs(loadPlugin, -(NSObject*)loadPlugin:(NSString*)className path:(NSString*)dylib);

JSExportAs(makeTweak, -(NSString*)makeTweak:(NSString*)icon with:(NSString*)html);

// ============================================================
// 宿主 Lua 桥接器 (Host Lua Bridge) —— 复刻 Sky Lua Console dylib 的
// 「定位宿主进程 lua_State + 解析 Lua C API + 直接在游戏 Lua 环境执行脚本」机制。
// 与内嵌的 gg.* 引擎（doLuaString 等）是两套独立的执行器。
// ============================================================
JSExportAs(luaBridgeInit, -(BOOL)luaBridgeInit:(NSString*)profile);
JSExportAs(luaBridgeSetVersion, -(BOOL)luaBridgeSetVersion:(NSString*)ver);
// [v11] 原版 HTML/JS/URL 运行能力（供脚本页与外部 HTML 调用）
JSExportAs(openHTML, -(void)openHTML:(NSString*)html title:(NSString*)title);
JSExportAs(openURL, -(void)openURL:(NSString*)url title:(NSString*)title);
JSExportAs(openJS, -(void)openJS:(NSString*)code title:(NSString*)title);
// [v15.3] 纯 HTML 全屏窗口下无原生返回按钮，页面可调用 h5gg.closeRunner() 自行退出
// 无参方法直接用选择器名暴露（JSExport 自动映射为 JS 的 closeRunner()）
-(void)closeRunner;
-(int)luaBridgeSymtab;
JSExportAs(luaBridgeScan, -(int)luaBridgeScan:(int)maxStates);
JSExportAs(luaBridgeSetState, -(BOOL)luaBridgeSetState:(NSString*)address);
JSExportAs(luaBridgeExec, -(NSString*)luaBridgeExec:(NSString*)code);
JSExportAs(luaBridgeExecAsync, -(void)luaBridgeExecAsync:(NSString*)code callback:(JSValue*)callback);
JSExportAs(luaBridgeCall, -(NSString*)luaBridgeCall:(NSString*)name args:(NSArray*)args);
JSExportAs(luaBridgeGetGlobal, -(id)luaBridgeGetGlobal:(NSString*)name);
-(BOOL)luaBridgeValidate;
-(NSDictionary*)luaBridgeStatus;
-(NSString*)luaBridgeInstallHelpers;
JSExportAs(luaBridgeStartEvent, -(NSString*)luaBridgeStartEvent:(NSString*)name);
-(int)luaBridgeDlsym;
JSExportAs(luaBridgeSetOffsets, -(BOOL)luaBridgeSetOffsets:(NSDictionary*)offsets);
// [v15.8] 一键自动连接 / 自动识别版本：复刻成品 dylib constructor 自动自举
-(BOOL)luaBridgeAutoConnect;
-(NSString*)luaBridgeDetectVersion;
// [v15.10] 全自动自举器：后台启动、内部重试、幂等。注入游戏后调用一次即可，
// 全程无需用户点击；已就绪或正在运行时重复调用不会重复连接。
-(void)luaBridgeEnsureAutoConnected;

// ============================================================
// 窗口布局 API：可调节大小 / 全屏 / 缩放百分比 / 横屏自适应
// ============================================================
JSExportAs(setWindowScale, -(void)setWindowScale:(int)percent);
JSExportAs(setWindowFullscreen, -(void)setWindowFullscreen:(BOOL)fullscreen);
JSExportAs(setWindowSize, -(void)setWindowSize:(int)w height:(int)h);
-(NSDictionary*)getWindowRect;
-(void)resetWindow;

// ============================================================
// 原生 Lua 调试控制台（dylib 内输入框 + 执行 + 输出）
// ============================================================
-(void)showLuaConsole;
-(void)hideLuaConsole;
JSExportAs(luaConsoleExec, -(NSString*)luaConsoleExec:(NSString*)code);

// ============================================================
// 页面 JS 弹窗转发（window.alert/confirm/prompt 统一走原生弹窗，
// 彻底避免 UIWebView 系统弹窗在 WebThread 上改 UI 导致崩溃/点不动）
// ============================================================
-(void)nativeAlert:(NSString*)message;
-(BOOL)nativeConfirm:(NSString*)message;
JSExportAs(nativePrompt, -(NSString*)nativePrompt:(NSString*)message def:(NSString*)def);
// [v15.2] 异步原生输入，避免 WebThread 同步等待主线程导致在线地址弹窗死锁
JSExportAs(promptAsync, -(void)promptAsync:(NSString*)message def:(NSString*)def callback:(JSValue*)callback);

// ============================================================
// v10 新增：内存查看 / 模块解析 / 指针链反向搜索 / 脚本文件读写
// ============================================================
-(NSString*)readStringAt:(NSString*)address maxLen:(int)maxLen;
-(NSString*)hexDump:(NSString*)address length:(int)len;
-(NSArray*)readRows:(NSArray*)addresses type:(NSString*)type;
-(NSDictionary*)moduleForAddress:(NSString*)address;
-(NSArray*)getModuleList;

// 指针链扫描带 block 参数，不放进 JSExport 协议（避免 JS 桥接尝试转换 block）
-(void)cancelPointerScan;

// 脚本文件（供内置 IDE 页面读写 Documents 下的 .lua/.js/.txt）
-(NSArray*)listScriptFiles;
// 内嵌 Lua 的 print 输出（HTML 控制台轮询消费）
-(NSArray*)pollLuaOutput;
-(NSString*)readTextFile:(NSString*)path;
JSExportAs(writeTextFile, -(BOOL)writeTextFile:(NSString*)path content:(NSString*)text);

@end

// H5GGNativeToast 定义在 H5GGUIBase.h（本文件之后 include），
// 这里用一个极小的转发类解耦头文件顺序，避免"unknown receiver"。
@interface H5GGToastProxy : NSObject
+ (void)show:(NSString*)text;
@end

@interface h5ggEngine : NSObject <h5ggJSExport>@property JJMemoryEngine* engine;
@property NSString* lastSearchType;
@property BOOL firstSearchDone;
@property pid_t targetpid;
@property task_port_t targetport;
@property (strong) GGLuaEngine* luaEngine;

// 全局搜索配置（设置页写入，搜索页留空时回退使用）
@property (copy) NSString* globalRangeFrom;
@property (copy) NSString* globalRangeTo;
@property (assign) float globalFloatTolerance;

// 指针链扫描代次（用于取消上一次扫描）
@property (assign) int pointerScanGen;
// Lua print 输出缓冲（HTML 控制台轮询）
@property (strong) NSMutableArray* luaOutputBuffer;

// 追加一行 Lua print 输出（供 HTML IDE 轮询）
-(void)appendLuaOutput:(NSString*)line;

// 指针链：异步逐层回溯（原生 UI 调用；progress 在后台线程，调用方自行切主线程）
-(void)startPointerScan:(NSString*)address depth:(int)depth maxOffset:(int)maxOffset
               progress:(void(^)(int level, int found, BOOL finished))progress
             completion:(void(^)(NSArray* chains, NSString* error))completion;
@end

// 快速类型解析：避免原来最多 10 次 isEqualToString: 的开销
// 支持 I8/U8/I16/U16/I32/U32/I64/U64/F32/F64 与 gg 数字类型
static inline int H5GGFastGGType(NSString* type)
{
    if (type.length < 2) return 0;
    unichar c0 = [type characterAtIndex:0];
    unichar c1 = [type characterAtIndex:1];
    if (type.length == 2) {
        if (c1 == '8') return (c0 == 'I') ? JJ_Search_Type_SByte : (c0 == 'U') ? JJ_Search_Type_UByte : 0;
        return 0;
    }
    int bits = (c1 >= '0' && c1 <= '9') ? (c1 - '0') : 0;
    if (c0 == 'I') {
        switch (bits) {
            case 1: return JJ_Search_Type_SShort;
            case 2: return JJ_Search_Type_SShort;
            case 3: return JJ_Search_Type_SInt;
            case 4: return JJ_Search_Type_SInt;
            case 6: return JJ_Search_Type_SLong;
            case 8: return JJ_Search_Type_SLong;
        }
    } else if (c0 == 'U') {
        switch (bits) {
            case 1: return JJ_Search_Type_UShort;
            case 2: return JJ_Search_Type_UShort;
            case 3: return JJ_Search_Type_UInt;
            case 4: return JJ_Search_Type_UInt;
            case 6: return JJ_Search_Type_ULong;
            case 8: return JJ_Search_Type_ULong;
        }
    } else if (c0 == 'F') {
        if (bits == 3) return JJ_Search_Type_Float;
        if (bits == 4 || bits == 6) return JJ_Search_Type_Double;
    }
    return 0;
}

// 指针链扫描取消标志（同一时刻只跑一个扫描任务，简单可靠）
static volatile int gH5GGPtrScanCancel = 0;

@implementation h5ggEngine

-(instancetype)init {
    if (self = [super init]) {
        self.firstSearchDone = FALSE;
        
        if(g_standalone_runmode) {
            self.targetpid=0;
            self.targetport=MACH_PORT_NULL;
        } else {
            self.targetpid = getpid();
            self.targetport = mach_task_self();
        }
        
        self.engine = new JJMemoryEngine(self.targetport);
        self.luaEngine = [[GGLuaEngine alloc] initWithHost:self];

        // 默认全局搜索范围：整个用户态可写区（0x0 ~ 0x200000000）
        // 设置页可改，搜索页留空时自动回退到这里
        self.globalRangeFrom = @"0x0";
        self.globalRangeTo   = @"0x200000000";
        self.globalFloatTolerance = 0.0f;

        NSUserDefaults* def = [NSUserDefaults standardUserDefaults];
        NSString* rf = [def stringForKey:@"h5gg.searchFrom"];
        NSString* rt = [def stringForKey:@"h5gg.searchTo"];
        if (rf.length) self.globalRangeFrom = rf;
        if (rt.length) self.globalRangeTo = rt;
        if ([def objectForKey:@"h5gg.floatTol"]) {
            self.globalFloatTolerance = [def floatForKey:@"h5gg.floatTol"];
            if (self.engine) self.engine->SetFloatTolerance(self.globalFloatTolerance);
        }
    }
    return self;
}

-(BOOL)require:(double)minver {
    if(H5GG_VERSION < minver) {
        JSContext.currentContext.exception = [JSValue valueWithNewErrorFromMessage:Localized(@"当前H5GG版本过低") inContext:[JSContext currentContext]];
        return NO;
    }
    return YES;
}

-(JSValue*)getProcList:(JSValue*)filter {
    
    NSArray* allproc = getRunningProcess();
    if(!allproc)
        return [JSValue valueWithNullInContext:[JSContext currentContext]];
    
    NSMutableArray* newarr = [[NSMutableArray alloc] init];
    
    for(NSDictionary* proc in allproc)
    {
        char path[PATH_MAX]={0};
        
        if(!proc_pidpath([[proc valueForKey:@"pid"] intValue], path, sizeof(path)))
            continue;
        
        if(strstr(path, "/private/var/")!=path && strstr(path, "/var/")!=path)
            continue;

//        if(![[NSString stringWithUTF8String:dirname(path)] hasSuffix:@".app"])
//            continue;
        
        if(strstr(path, "/Application/")==NULL)
            continue;
        
        NSLog(@"allproc=%@, %@, %s", [proc valueForKey:@"pid"], [proc valueForKey:@"name"], path);
        
        if([filter isUndefined] || [[filter toString] isEqualToString:[proc valueForKey:@"name"]])
            [newarr addObject:proc];
    }
    return [JSValue valueWithObject:newarr inContext:[JSContext currentContext]];
}

-(BOOL)setTargetProc:(pid_t)pid {
    
    if(pid==self.targetpid && self.targetport!=MACH_PORT_NULL)
        return YES;
    
    if(self.targetport!=MACH_PORT_NULL && self.targetport!=mach_task_self())
        mach_port_deallocate(mach_task_self(), self.targetport);
    
    self.targetpid = 0;
    self.targetport = MACH_PORT_NULL;
    // 取消仍在跑的指针链扫描，再清空结果
    [self cancelPointerScan];
    [self clearResults];
    
    task_port_t _target_task=0;
    kern_return_t ret = task_for_pid(mach_task_self(), pid, &_target_task);
    NSLog(@"task_for_pid=%d %p %d %s!", pid, ret, _target_task, mach_error_string(ret));
    if(ret==KERN_SUCCESS) {
        self.targetpid = pid;
        self.targetport = _target_task;
        if (self.engine) {
            self.engine->SetTask(_target_task);
            self.engine->SetFloatTolerance(self.globalFloatTolerance);
        }
        return YES;
    }
    
    return NO;
}

-(void)setFloatTolerance:(NSString*)value
{
    char* pvaluerr=NULL;
    float d = strtof([value UTF8String], &pvaluerr);

    if(value.length==0 || (pvaluerr && pvaluerr[0]) || d<0) {
        H5GGAlert(Localized(@"浮点误差格式错误"));
        return;
    }
    if (d > 100000.0f) d = 100000.0f;       // clamp：防止超大容差把整片内存都命中
    self.globalFloatTolerance = d;
    if (self.engine) self.engine->SetFloatTolerance(d);
    NSUserDefaults* def = [NSUserDefaults standardUserDefaults];
    [def setFloat:d forKey:@"h5gg.floatTol"];
    [def synchronize];
}

-(void)clearResults {
    // 关键：不要 delete / new 引擎对象 —— 后台扫描线程可能正持有它，
    // 这是 v11 "搜索时偶发 EXC_BAD_ACCESS / 卡死" 的根因。
    // 引擎内部用递归锁保护结果集，这里只清空数据。
    self.firstSearchDone = FALSE;
    if (self.engine) self.engine->clearResults();
}

-(long)getResultsCount {
    return self.engine->getResultsCount();
}

-(NSArray*)getResults:(int)maxCount param1:(int)skipCount {
    NSMutableArray* resultArr = [[NSMutableArray alloc] init];

    vector<JJResultItem> results;
    try {
        results = self.engine->getResultsVector(maxCount, skipCount);
    } catch(std::bad_alloc) {
        H5GGAlert(Localized(@"错误:内存不足!"));
        return resultArr;
    }

    int8_t defaultType = 0;
    BOOL isStringResult = [self.lastSearchType isEqualToString:@"STR"];
    for (size_t i = 0; i < results.size(); i++) {
        void* address = results[i].address;
        int8_t jjtype = results[i].type;
        if (jjtype == 0) {
            if (!defaultType) defaultType = [self ggtype2jjtype:self.lastSearchType];
            jjtype = defaultType;
        }

        // 字符串结果：直接按 UTF-8 读取（读到 0 或 64 字节为止）
        if (isStringResult || jjtype == 0) {
            char sbuf[256] = {0};
            size_t n = self.engine->JJReadString(sbuf, (uint64_t)address, 64);
            NSString* s = n ? [[NSString alloc] initWithBytes:sbuf length:n encoding:NSUTF8StringEncoding] : nil;
            if (!s) s = n ? [[NSString alloc] initWithBytes:sbuf length:n encoding:NSISOLatin1StringEncoding] : @"";
            [resultArr addObject:@{
                @"address": [NSString stringWithFormat:@"0x%llX", (uint64_t)address],
                @"value": s ?: @"",
                @"type" : @"STR",
            }];
            continue;
        }

        NSString* ggtype = [self jjtype2ggtype:jjtype];
        UInt8 valuebuf[8] = {0};
        self.engine->JJReadMemory(valuebuf, (UInt64)address, jjtype);
        NSString* value = [self formartValue:valuebuf byType:ggtype] ?: @"";

        [resultArr addObject:@{
            @"address": [NSString stringWithFormat:@"0x%llX", (uint64_t)address],
            @"value": value,
            @"type" : ggtype,
        }];
    }

    return resultArr;
}


-(int)ggtype2jjtype:(NSString*)type
{
    return H5GGFastGGType(type);
}

-(NSString*)jjtype2ggtype:(int)jjtype
{
    switch(jjtype) {
        case JJ_Search_Type_SByte:
            return @"I8";
        case JJ_Search_Type_UByte:
            return @"U8";
        case JJ_Search_Type_SShort:
            return @"I16";
        case JJ_Search_Type_UShort:
            return @"U16";
        case JJ_Search_Type_SInt:
            return @"I32";
        case JJ_Search_Type_UInt:
            return @"U32";
        case JJ_Search_Type_SLong:
            return @"I64";
        case JJ_Search_Type_ULong:
            return @"U64";
        case JJ_Search_Type_Float:
            return @"F32";
        case JJ_Search_Type_Double:
            return @"F64";
    }
    
    return @"";
}

-(NSString*)formartValue:(void*)value byType:(NSString*)type
{
    if([type isEqualToString:@"I8"])
        return [NSString stringWithFormat:@"%d", (int)*(int8_t*)value];
    else if([type isEqualToString:@"U8"])
       return [NSString stringWithFormat:@"%u", (unsigned int)*(UInt8*)value];
    else if([type isEqualToString:@"I16"])
        return [NSString stringWithFormat:@"%d", (int)*(int16_t*)value];
    else if([type isEqualToString:@"U16"])
        return [NSString stringWithFormat:@"%u", (unsigned int)*(UInt16*)value];
    else if([type isEqualToString:@"I32"])
       return [NSString stringWithFormat:@"%d", *(int32_t*)value];
    else if([type isEqualToString:@"U32"])
       return [NSString stringWithFormat:@"%u", *(UInt32*)value];
    else if([type isEqualToString:@"I64"])
        return [NSString stringWithFormat:@"%lld", *(int64_t*)value];
    else if([type isEqualToString:@"U64"])
        return [NSString stringWithFormat:@"%llu", *(UInt64*)value];
    
    else if([type isEqualToString:@"F32"]) {
        NSString* fmt = *(uint32_t*)value&&fabs(*(float*)value) < 1.0 ? @"%g" : @"%f";
       return [NSString stringWithFormat:fmt, *(float*)value];
    } else if([type isEqualToString:@"F64"]) {
        NSString* fmt = *(uint64_t*)value&&fabs(*(double*)value) < 1.0 ? @"%g" : @"%f";
        return [NSString stringWithFormat:fmt, *(double*)value];
    } else {
        H5GGAlert(Localized(@"不支持的数值类型"));
        return nil;
    }
}

-(int)parseValue:(void*)valuebuf from:(NSString*)value byType:(NSString*)type
{
    char* pvaluerr=NULL;
    int JJType = 0;
    
    if([type isEqualToString:@"I8"]) {
       *(int8_t*)valuebuf = (int8_t)strtol([value UTF8String], &pvaluerr, 10);
        JJType = JJ_Search_Type_SByte;
    } else if([type isEqualToString:@"U8"]) {
       *(UInt8*)valuebuf = (UInt8)strtoul([value UTF8String], &pvaluerr, 10);
        JJType = JJ_Search_Type_UByte;
    } else if([type isEqualToString:@"I16"]) {
       *(int16_t*)valuebuf = (int16_t)strtol([value UTF8String], &pvaluerr, 10);
        JJType = JJ_Search_Type_SShort;
    } else if([type isEqualToString:@"U16"]) {
       *(UInt16*)valuebuf = (UInt16)strtoul([value UTF8String], &pvaluerr, 10);
        JJType = JJ_Search_Type_UShort;
    } else if([type isEqualToString:@"I32"]) {
       *(int32_t*)valuebuf = (int32_t)strtol([value UTF8String], &pvaluerr, 10);
        JJType = JJ_Search_Type_SInt;
    } else if([type isEqualToString:@"U32"]) {
       *(UInt32*)valuebuf = (UInt32)strtoul([value UTF8String], &pvaluerr, 10);
        JJType = JJ_Search_Type_UInt;
    } else if([type isEqualToString:@"I64"]) {
       *(int64_t*)valuebuf = strtol([value UTF8String], &pvaluerr, 10);
        JJType = JJ_Search_Type_SLong;
    } else if([type isEqualToString:@"U64"]) {
       *(UInt64*)valuebuf = strtoul([value UTF8String], &pvaluerr, 10);
        JJType = JJ_Search_Type_ULong;
    } else if([type isEqualToString:@"F32"]) {
       *(float*)valuebuf = strtof([value UTF8String], &pvaluerr);
        JJType = JJ_Search_Type_Float;
    } else if([type isEqualToString:@"F64"]) {
       *(double*)valuebuf = strtod([value UTF8String], &pvaluerr);
        JJType = JJ_Search_Type_Double;
    } else {
        H5GGAlert(Localized(@"不支持的数值类型"));
        return 0;
    }
    
    if(pvaluerr && pvaluerr[0]) {
        H5GGAlert(Localized(@"数值格式错误或与类型不匹配"));
        return 0;
    }
    
    return JJType;
}

-(int)parseSearchValue:(void*)valuebuf from:(NSString*)value byType:(NSString*)type
{
    NSString *pattern = @"^([^~～]+)[~～]([^~～]+)$";
    NSRegularExpression *regex = [[NSRegularExpression alloc] initWithPattern:pattern options:0 error:nil];
    NSTextCheckingResult *result = [regex firstMatchInString:value options:0 range:NSMakeRange(0, value.length)];
    NSLog(@"firstMatchInString rangeCount=%d %@", [result numberOfRanges], result);
    
    if([result numberOfRanges] != 3) {
        int jjtype = [self parseValue:valuebuf from:value byType:type];
        if(!jjtype) return 0;
        int len = JJ_Search_Type_Len[jjtype];
        void* valuebuf2 = (void*)((uint64_t)valuebuf + len);
        memcpy(valuebuf2, valuebuf, len);
        return jjtype;
    }
    
    
    NSString* value1 = [value substringWithRange:[result rangeAtIndex:1]];
    NSString* value2 = [value substringWithRange:[result rangeAtIndex:2]];
    
    NSLog(@"value1=%@ value2=%@", value1, value2);
    
    int jjtype = [self ggtype2jjtype:type];
    if(!jjtype) return 0;
    
    int len = JJ_Search_Type_Len[jjtype];
    
    if(![self parseValue:valuebuf from:value1 byType:type])
        return 0;
    
    void* valuebuf2 = (void*)((uint64_t)valuebuf + len);
    
    if(![self parseValue:valuebuf2 from:value2 byType:type])
        return 0;
    
    return jjtype;
}

// ===== 页面 JS 弹窗 -> 原生弹窗 =====
-(void)nativeAlert:(NSString*)message
{
    H5GGAlert(message.length ? message : @"");
}

-(BOOL)nativeConfirm:(NSString*)message
{
    return [H5GGAlert confirmSync:(message.length ? message : @"") title:@"确认"];
}

-(NSString*)nativePrompt:(NSString*)message def:(NSString*)def
{
    return [H5GGAlert promptSync:(message.length ? message : @"") title:@"输入" defaultText:(def ?: @"")];
}

// [v15.2] 异步原生输入：解决在线地址/HTML 源码弹窗卡死崩溃。
// 根因：JS 在 WebThread 调用同步 prompt → promptSync 用信号量等主线程弹窗，
// 而主线程可能正 stringByEvaluatingJavaScriptFromString 等 WebThread → 互相等待死锁。
// 这里改成回调式：弹窗在主线程异步显示，结果通过 JSValue 回调，不阻塞 WebThread。
-(void)promptAsync:(NSString*)message def:(NSString*)def callback:(JSValue*)callback
{
    NSString* msg = [message isKindOfClass:NSString.class] ? message : @"";
    NSString* d = [def isKindOfClass:NSString.class] ? def : @"";
    JSValue* cb = callback;
    // [v15.2] 在入口捕获 JS 调用线程（WebThread），回调时必须切回该线程写 JSContext
    NSThread* jsThread = [NSThread currentThread];
    [H5GGAlert prompt:msg title:@"输入" defaultText:d completion:^(NSString* text) {
        if (!cb || cb.isUndefined) return;
        NSDictionary* info = @{@"cb":cb, @"arg":(text ?: @"")};
        if ([NSThread isMainThread]) {
            [self performSelector:@selector(h5ggCallJSValue:) onThread:jsThread withObject:info waitUntilDone:NO];
        } else {
            [self h5ggCallJSValue:info];
        }
    }];
}

-(void)h5ggCallJSValue:(NSDictionary*)info
{
    JSValue* cb = info[@"cb"];
    id arg = info[@"arg"];
    if (cb && !cb.isUndefined) @try { [cb callWithArguments:@[arg ?: @""]]; } @catch (NSException* e) { }
}

// 解析全局范围（设置页配置），失败返回默认全区间
-(AddrRange)resolvedRange:(NSString*)from to:(NSString*)to
{
    NSString* f = from.length ? from : self.globalRangeFrom;
    NSString* t = to.length   ? to   : self.globalRangeTo;
    if (!f.length) f = @"0x0";
    if (!t.length) t = @"0x200000000";
    if (![f hasPrefix:@"0x"] && ![f hasPrefix:@"0X"]) f = [@"0x" stringByAppendingString:f];
    if (![t hasPrefix:@"0x"] && ![t hasPrefix:@"0X"]) t = [@"0x" stringByAppendingString:t];
    AddrRange r = { strtoull([f UTF8String], NULL, 16), strtoull([t UTF8String], NULL, 16) };
    if (r.end <= r.start) { r.start = 0x0; r.end = 0x200000000ULL; }
    return r;
}

-(void)searchNumber:(NSString*)value param2:(NSString*)type param3:(NSString*)memoryFrom param4:(NSString*)memoryTo
{
    // 空值 / 空类型才算参数错误；范围可留空（自动使用设置页的全局范围）
    if (!value.length || !type.length) {
        H5GGAlert(Localized(@"数值搜索:请输入数值与类型"));
        return;
    }

    UInt8 valuebuf[8*2];

    int jjtype = [self parseSearchValue:valuebuf from:value byType:type];
    if(!jjtype) return;

    AddrRange range = [self resolvedRange:memoryFrom to:memoryTo];

    // 改善搜索：已有结果时只做筛选，不再要求输入范围
    if(self.firstSearchDone && self.engine->getResultsCount()==0) {
        H5GGAlert(Localized(@"改善搜索失败: 当前列表为空, 请先执行一次完整搜索或清除结果"));
        return;
    }

    try {
        self.engine->JJScanMemory(range, valuebuf, jjtype);
    } catch(std::bad_alloc) {
        H5GGAlert(Localized(@"错误:内存不足!"));
    } catch(...) {
        H5GGAlert(Localized(@"错误:搜索过程异常"));
    }

    self.firstSearchDone = TRUE;
    self.lastSearchType = type;
}

// ===== 字符串搜索 =====
-(void)searchString:(NSString*)value param2:(NSString*)encoding param3:(BOOL)caseSensitive param4:(NSString*)memoryFrom param5:(NSString*)memoryTo
{
    if (!value.length) {
        H5GGAlert(Localized(@"字符串搜索:请输入要搜索的文本"));
        return;
    }
    BOOL utf16 = (encoding.length && [encoding.uppercaseString containsString:@"16"]);
    NSData* data = nil;
    if (utf16) {
        data = [value dataUsingEncoding:NSUTF16LittleEndianStringEncoding];
    } else {
        data = [value dataUsingEncoding:NSUTF8StringEncoding];
    }
    if (!data.length) {
        H5GGAlert(Localized(@"字符串搜索:文本编码失败"));
        return;
    }
    AddrRange range = [self resolvedRange:memoryFrom to:memoryTo];

    // 与上次搜索类型不同（或上次是数值搜索）时，字符串搜索按"新搜索"处理
    if (self.firstSearchDone && ![self.lastSearchType isEqualToString:@"STR"]) {
        [self clearResults];
        self.firstSearchDone = FALSE;
    }

    try {
        self.engine->JJScanString(range, data.bytes, data.length, caseSensitive ? true : false);
    } catch(std::bad_alloc) {
        H5GGAlert(Localized(@"错误:内存不足!"));
    } catch(...) {
        H5GGAlert(Localized(@"错误:搜索过程异常"));
    }

    self.firstSearchDone = TRUE;
    self.lastSearchType = @"STR";
}

// ===== 联合（分组）搜索：连续多个值一次性匹配 =====
-(void)searchGroup:(NSString*)values param2:(NSString*)type param3:(NSString*)memoryFrom param4:(NSString*)memoryTo
{
    if (!values.length || !type.length) {
        H5GGAlert(Localized(@"联合搜索:参数有误"));
        return;
    }
    int jjtype = [self ggtype2jjtype:type];
    if (!jjtype) {
        H5GGAlert(Localized(@"联合搜索:不支持的数值类型"));
        return;
    }
    int len = JJ_Search_Type_Len[jjtype];

    NSArray* parts = [values componentsSeparatedByString:@";"];
    NSMutableArray* cleaned = [NSMutableArray array];
    for (NSString* s in parts) {
        NSString* t = [s stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
        if (t.length) [cleaned addObject:t];
    }
    if (cleaned.count == 0) {
        H5GGAlert(Localized(@"联合搜索:请用分号分隔多个数值"));
        return;
    }
    if (cleaned.count > 32) {
        H5GGAlert(Localized(@"联合搜索:一次最多 32 个数值"));
        return;
    }

    UInt8 pattern[32 * 8];
    memset(pattern, 0, sizeof(pattern));

    for (NSUInteger i = 0; i < cleaned.count; i++) {
        NSString* one = cleaned[i];
        UInt8 tmp[16] = {0};
        // 支持区间 1.0~2.0（仅联合模式下把区间两端当作一个字节宽度不可靠，
        // 这里对浮点取中值，对整数取起始值，避免用户误用）
        if ([one containsString:@"~"]) {
            NSArray* ab = [one componentsSeparatedByString:@"~"];
            one = ab.count ? ab[0] : one;
        }
        if (![self parseValue:tmp from:one byType:type]) {
            H5GGAlert(([NSString stringWithFormat:Localized(@"联合搜索:第 %lu 个数值格式错误"), (unsigned long)(i+1)]));
            return;
        }
        memcpy(pattern + (size_t)i * len, tmp, (size_t)len);
    }

    AddrRange range = [self resolvedRange:memoryFrom to:memoryTo];

    // 联合搜索语义为"新搜索"：先清空旧结果集
    if (self.firstSearchDone) {
        [self clearResults];
        self.firstSearchDone = FALSE;
    }

    try {
        self.engine->JJScanGroup(range, pattern, jjtype, (int)cleaned.count);
    } catch(std::bad_alloc) {
        H5GGAlert(Localized(@"错误:内存不足!"));
    } catch(...) {
        H5GGAlert(Localized(@"错误:搜索过程异常"));
    }

    self.firstSearchDone = TRUE;
    self.lastSearchType = type;
}

// ===== 全局搜索范围 / 浮点误差 =====
-(void)setSearchRangeFrom:(NSString*)from to:(NSString*)to
{
    NSString* f = from.length ? from : @"0x0";
    NSString* t = to.length ? to : @"0x200000000";
    if (![f hasPrefix:@"0x"] && ![f hasPrefix:@"0X"]) f = [@"0x" stringByAppendingString:f];
    if (![t hasPrefix:@"0x"] && ![t hasPrefix:@"0X"]) t = [@"0x" stringByAppendingString:t];
    uint64_t s = strtoull([f UTF8String], NULL, 16);
    uint64_t e = strtoull([t UTF8String], NULL, 16);
    if (e <= s) {
        H5GGAlert(Localized(@"搜索上限必须大于下限"));
        return;
    }
    self.globalRangeFrom = f;
    self.globalRangeTo = t;
    NSUserDefaults* def = [NSUserDefaults standardUserDefaults];
    [def setObject:f forKey:@"h5gg.searchFrom"];
    [def setObject:t forKey:@"h5gg.searchTo"];
    [def synchronize];
}

-(NSDictionary*)getSearchRange
{
    return @{ @"from": self.globalRangeFrom ?: @"0x0",
              @"to":   self.globalRangeTo   ?: @"0x200000000" };
}

-(NSDictionary*)getSearchConfig
{
    return @{ @"from": self.globalRangeFrom ?: @"0x0",
              @"to":   self.globalRangeTo   ?: @"0x200000000",
              @"floatTolerance": @(self.globalFloatTolerance),
              @"types": @[@"I8",@"U8",@"I16",@"U16",@"I32",@"U32",@"I64",@"U64",@"F32",@"F64",@"STR"] };
}

-(void)searchNearby:(NSString*)value param2:(NSString*)type param3:(NSString*)range
{
    if(!([value length] && [type length] && [range length])) {
        H5GGAlert(Localized(@"邻近搜索:参数有误"));
        return;
    }
    
    if(![range hasPrefix:@"0x"]) {
        H5GGAlert(Localized(@"邻近范围需以0x开头十六进制数"));
        return;
    }
    
    UInt8 valuebuf[8*2];
    
    int jjtype = [self parseSearchValue:valuebuf from:value byType:type];
    if(!jjtype) return;
    
    char* pvaluerr=NULL;
    size_t searchRange = strtoul([range UTF8String], &pvaluerr, 16);
    
    if((pvaluerr && pvaluerr[0]) || !searchRange) {
        H5GGAlert(Localized(@"邻近范围格式错误"));
        return;
    }
    
    if(searchRange<2 || searchRange>4096) {
        H5GGAlert(Localized(@"邻近范围只能在2~4096之间"));
        return;
    }
    
    if(self.engine->getResultsCount()==0) {
        H5GGAlert(Localized(@"当前列表为空：请先搜索，或点「清空」重新开始"));
        return;
    }
    
    int found = -1;
    try {
        found = self.engine->JJNearBySearch(searchRange, valuebuf, jjtype);
    } catch(std::bad_alloc) {
        H5GGAlert(Localized(@"错误:内存不足!"));
        return;
    } catch(...) {
        H5GGAlert(Localized(@"邻近搜索:扫描异常"));
        return;
    }

    if (found > 0) {
        // 命中集合已经是"本次类型"的地址，列表按该类型显示
        self.lastSearchType = type;
        [H5GGToastProxy show:[NSString stringWithFormat:@"邻近搜索命中 %d 条", found]];
    } else if (found == 0) {
        // 0 命中时引擎已回滚到原结果集，用户可以换类型 / 加大范围再试
        H5GGAlert(Localized(@"附近没有该数值。已保留原结果，可换类型或加大范围再试。"));
    } else {
        // -1：没有可收窄的结果集 / 类型非法（防御分支，正常流程到不了这里）
        H5GGAlert(Localized(@"当前列表为空：请先搜索，或点「清空」重新开始"));
    }
}

-(NSString*)getValue:(NSString*)address param2:(NSString*)type
{
    // 热路径（锁值脚本高频调用）：移除 NSLog，使用快速类型解析
    int jjtype = [self ggtype2jjtype:type];
    if(!jjtype) {
        //H5GGAlert(@"读取失败:类型格式错误!");
        return @"";
    }
    
    char* pvaluerr=NULL;
    UInt64 addr = strtoul([address UTF8String], &pvaluerr, [address hasPrefix:@"0x"] ? 16 : 10);
    
    if((pvaluerr && pvaluerr[0]) || !addr) {
        H5GGAlert(Localized(@"读取失败:地址格式有误!"));
        return @"";
    }
    
    UInt8 valuebuf[8];
    if(!self.engine->JJReadMemory(valuebuf, addr, jjtype)) {
        //H5GGAlert(@"读取失败:可能地址已失效");
        return @"";
    }
    
    return [self formartValue:valuebuf byType:type];
}

-(BOOL)setValue:(NSString*)address param2:(NSString*)value param3:(NSString*)type
{
    UInt8 valuebuf[8];
    
    int jjtype = [self parseValue:valuebuf from:value byType:type];
    if(!jjtype) {
        //H5GGAlert(@"修改失败:类型格式错误!");
        return FALSE;
    }
    
    char* pvaluerr=NULL;
    UInt64 addr = strtoul([address UTF8String], &pvaluerr, [address hasPrefix:@"0x"] ? 16 : 10);
    
    if((pvaluerr && pvaluerr[0]) || !addr) {
        H5GGAlert(Localized(@"修改失败:地址格式有误!"));
        return FALSE;
    }
    
    return self.engine->JJWriteMemory((void*)addr, valuebuf, jjtype);
}

// ---------------------------------------------------------------------------
// 批量读写：一次遍历完成，避免逐条 JS↔Native 桥接开销
// items 元素格式: {address:'0x...', type:'I32', value:'123'(可选)}
// ---------------------------------------------------------------------------
-(NSArray*)getValues:(NSArray*)items
{
    NSMutableArray* out = [NSMutableArray arrayWithCapacity:items.count];
    for (NSDictionary* item in items) {
        if (![item isKindOfClass:NSDictionary.class]) { [out addObject:@{}]; continue; }
        NSString* address = item[@"address"] ?: @"";
        NSString* type = item[@"type"] ?: self.lastSearchType;
        int jjtype = [self ggtype2jjtype:type];
        if (!jjtype) { [out addObject:@{}]; continue; }

        char* err = NULL;
        UInt64 addr = strtoull(address.UTF8String, &err,
                               [address hasPrefix:@"0x"] ? 16 : 10);
        if ((err && err[0]) || !addr) { [out addObject:@{}]; continue; }

        UInt8 buf[8] = {0};
        if (!self.engine->JJReadMemory(buf, addr, jjtype)) { [out addObject:@{}]; continue; }

        NSMutableDictionary* d = [item mutableCopy];
        d[@"value"] = [self formartValue:buf byType:type] ?: @"";
        [out addObject:d];
    }
    return out;
}

-(int)setValues:(NSArray*)items
{
    int ok = 0;
    for (NSDictionary* item in items) {
        if (![item isKindOfClass:NSDictionary.class]) continue;
        NSString* address = item[@"address"] ?: @"";
        NSString* value = [item[@"value"] description] ?: @"";
        NSString* type = item[@"type"] ?: self.lastSearchType;
        UInt8 buf[8] = {0};
        int jjtype = [self parseValue:buf from:value byType:type];
        if (!jjtype) continue;
        char* err = NULL;
        UInt64 addr = strtoull(address.UTF8String, &err, [address hasPrefix:@"0x"] ? 16 : 10);
        if ((err && err[0]) || !addr) continue;
        if (self.engine->JJWriteMemory((void*)addr, buf, jjtype)) ok++;
    }
    return ok;
}

-(long)getResultCount { return (long)self.engine->getResultsCount(); }
-(int)setRanges:(int)mask { self.engine->SetRanges((uint64_t)mask); return mask; }
-(int)getRanges { return (int)self.engine->GetRanges(); }

// ---------------------------------------------------------------------------
// hookLua: JS 回调挂到 Lua 全局函数
// ---------------------------------------------------------------------------
-(BOOL)hookLua:(NSString*)functionName callback:(JSValue*)callback
{
    if (!self.luaEngine || !callback) return NO;
    int ref = [self.luaEngine registerJSCallback:callback];
    if (ref < 0) return NO;
    return [self.luaEngine hookGlobal:functionName replacement:ref callbackId:ref];
}

-(BOOL)unhookLua:(NSString*)functionName
{
    return [self.luaEngine unhookGlobal:functionName];
}

-(BOOL)doLuaString:(NSString*)code { return [self.luaEngine doString:code]; }
-(BOOL)doLuaFile:(NSString*)path { return [self.luaEngine doFile:path]; }
-(NSString*)luaLastError { return [self.luaEngine lastError]; }

-(int)editAll:(NSString*)value param3:(NSString*)type
{
    UInt8 valuebuf[8];

    int jjtype = [self parseValue:valuebuf from:value byType:type];
    if(!jjtype) {
        //H5GGAlert(@"修改全部: 类型格式错误!");
        return 0;
    }
    
    if(self.engine->getResultsCount()==0) {
        H5GGAlert(Localized(@"修改全部: 结果列表为空!"));
        return 0;
    }
    
    return self.engine->JJWriteAll(valuebuf, jjtype);
}

-(NSArray*)getRangesList:(JSValue*)filter
{
    if(self.targetpid!=getpid())
        return getRangesList2(self.targetpid, self.targetport, [filter isUndefined] ? nil:[filter toString]);
    
    NSMutableArray* results = [[NSMutableArray alloc] init];
        
    for(int i=0; i< _dyld_image_count(); i++) {

        const char* name = _dyld_get_image_name(i);
        void* baseaddr = (void*)_dyld_get_image_header(i);
        void* slide = (void*)_dyld_get_image_vmaddr_slide(i); //no use
        
        NSLog(@"getRangesList[%d] %p %p %s", i, baseaddr, slide, name);
        
        if([filter isUndefined]
            || (i==0 && [[filter toString] isEqual:@"0"])
            || [[filter toString] isEqual:[NSString stringWithUTF8String:basename((char*)name) ]]
        ){
            
            uint64_t size = getMachoVMSize(self.targetpid, self.targetport, (uint64_t)baseaddr);
            uint64_t end = size ? ((uint64_t)baseaddr+size) : 0;
            
            [results addObject:@{
                @"name" : [NSString stringWithUTF8String:name],
                @"start" : [NSString stringWithFormat:@"0x%llX", baseaddr],
                @"end" : [NSString stringWithFormat:@"0x%llX", end],
                //@"type" : @"rwxp",
            }];
            
            if(i==0 && [[filter toString] isEqual:@"0"]) break;
        }
    }
    
    return results;
}

-(NSArray*)getLocalScripts
{
    NSMutableArray* results = [[NSMutableArray alloc] init];
    
    NSString *docDir = [NSString stringWithFormat:@"%@/Documents", NSHomeDirectory()];

    NSArray* files = [[NSFileManager defaultManager] contentsOfDirectoryAtPath:docDir error:nil];

    for(NSString* file in files) {
        if([[file lowercaseString] hasSuffix:@".js"] || [[file lowercaseString] hasSuffix:@".html"])
            [results addObject:@{
                @"name": file,
                @"path": [NSString pathWithComponents:@[docDir, file]],
            }];
    }

    NSLog(@"scripts in Documents=%@ %@", docDir, files);
    
    NSString* appDir = [[NSBundle mainBundle] bundlePath];
     files = [[NSFileManager defaultManager] contentsOfDirectoryAtPath:appDir error:nil];
    
    for(NSString* file in files) {
        if([[file lowercaseString] hasSuffix:@".js"] || [[file lowercaseString] hasSuffix:@".html"])
            [results addObject:@{
                @"name": file,
                @"path": [NSString pathWithComponents:@[appDir, file]],
            }];
    }
    
    NSLog(@"scripts in .app =%@ %@", appDir, files);
    
    return results;
}

-(void)threadcall:(void(^)())block {
    NSLog(@"threadcall=%p", block);
    block();
}

-(void)pickScriptFile:(JSValue*)callback withTypes:(JSValue*)types {
    NSLog(@"pickScriptFile=%@ %@", types, callback);
    
    NSArray* _types = types.isUndefined ? @[@"public.executable", @"public.html"] : types.toArray;
    
    NSThread *webThread = [NSThread currentThread];
    
    [TopShow filePicker:_types callback:^(NSString* path) {
        
        [self performSelector:@selector(threadcall:) onThread:webThread withObject:^{
            
            [callback callWithArguments:@[path]];
            
        } waitUntilDone:NO];
        
    }];
}

#define CS_VALID                    0x00000001  /* dynamically valid */
#define CS_HARD                     0x00000100  /* don't load invalid pages */
#define CS_KILL                     0x00000200  /* kill process if it becomes invalid */

#define CS_OPS_STATUS           0       /* csops  operations *//* return status */
extern "C" int csops(pid_t pid, unsigned int  ops, void * useraddr, size_t usersize);

NSString* makeDYLIB(NSString* iconfile, NSString* htmlfile);

-(NSString*)makeTweak:(NSString*)icon with:(NSString*)html
{    
    NSString* result = makeDYLIB(icon, html);
    
    uint32_t g_csops_flags = 0;
    csops(getpid(), 0, &g_csops_flags, 0);
    NSLog(@"csops=%x", g_csops_flags);
    uint32_t normalstate = CS_VALID|CS_HARD|CS_KILL;
    if((g_csops_flags&normalstate) == normalstate)
    {
        result = [result stringByAppendingString:Localized(@"\n\n你的设备未越狱, 你也可以将:\n悬浮按钮图标文件 H5Icon.png\n悬浮菜单H5文件  H5Menu.html\n打包进ipa中的.app目录中即可自动加载!")];
    }
    
    return result;
}

-(NSObject*)loadPlugin:(NSString*)className path:(NSString*)dylib
{
    if(![dylib hasPrefix:@"/"])
        dylib = [NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:dylib];
    
    if(access(dylib.UTF8String, F_OK) != 0) {
        NSLog(@"loadPlugin cannot find file!");
        return nil;
    }
        
    chmod(dylib.UTF8String, 0755);
    
    if(!dlopen(dylib.UTF8String, RTLD_NOW)) {
        NSLog(@"loadPlugin dlerror:%s", dlerror());
        return nil;
    }
    
    static NSMutableDictionary* cache = [[NSMutableDictionary alloc] init];
    
    NSObject* pluginObject = [cache objectForKey:className];
    if(pluginObject) return pluginObject;
    
    Class pluginClass = NSClassFromString(className);
    if(!pluginClass) {
        NSLog(@"loadPlugin cannot find NSClass!");
        return nil;
    }
    
    pluginObject = [pluginClass new];
    
    [cache setObject:pluginObject forKey:className];
    
    return pluginObject;
}

// ============================================================
// 宿主 Lua 桥接器实现（复刻 Sky Lua Console dylib 执行器原理）
// ============================================================
-(H5GGLuaBridge*)hostLuaBridge
{
    H5GGLuaBridge* b = [H5GGLuaBridge sharedBridge];
    [b setTargetPort:self.targetport pid:self.targetpid];
    return b;
}

-(BOOL)luaBridgeInit:(NSString*)profile
{
    H5GGLuaBridge* b = [self hostLuaBridge];
    if (profile.length == 0) profile = @"auto";
    if ([profile isEqualToString:@"auto"]) {
        // v15：符号发现（dlsym + LC_SYMTAB）之后，若游戏 Lua 被 strip（光遇等），
        // resolveFunctions 会做「验证性 profile 回退」：逐个 image 用 sky-7.9 相对偏移
        // 定位候选 gettop，并用反汇编函数序言签名校验，命中才套用全套偏移。
        // 这不同于 v11 的「盲目套偏移」（那会跳到随机函数导致初始化崩溃）：
        // 这里必须先通过机器码签名，校验不过宁可如实返回 NO。
        return [b useProfile:@"generic"];
    }
    return [b useProfile:profile];
}

-(BOOL)luaBridgeSetVersion:(NSString*)ver
{
    H5GGLuaBridge* b = [self hostLuaBridge];
    [b setLuaVersion:ver];
    NSDictionary* st = [b status];
    return [[st objectForKey:@"functionsReady"] boolValue];
}

// 用 NSClassFromString 解耦：h5gg.h 在 H5GGRunner.h 之前被 include，
// 直接引用其 C 入口会因声明顺序失败。
static id H5GGRunnerShared(void)
{
    Class c = NSClassFromString(@"H5GGRunner");
    if (!c) return nil;
    if (![c respondsToSelector:@selector(shared)]) return nil;
    return [c performSelector:@selector(shared)];
}

// [v17] WKWebView 运行器优先（跨进程渲染，不会在 WebThread 改 UI → 根治点不动/崩溃）
static id H5GGWKRunnerShared(void)
{
    Class c = NSClassFromString(@"H5GGWKRunner");
    if (!c) return nil;
    if (![c respondsToSelector:@selector(shared)]) return nil;
    return [c performSelector:@selector(shared)];
}
-(void)openHTML:(NSString*)html title:(NSString*)title {
    id wk = H5GGWKRunnerShared();
    if (wk && [wk respondsToSelector:@selector(runHTML:title:)]) {
        [wk performSelector:@selector(runHTML:title:) withObject:(html ?: @"") withObject:(title ?: @"HTML")];
        return;
    }
    id r = H5GGRunnerShared();
    if (r && [r respondsToSelector:@selector(runHTML:title:)])
        [r performSelector:@selector(runHTML:title:) withObject:(html ?: @"") withObject:(title ?: @"HTML")];
}
-(void)openURL:(NSString*)url title:(NSString*)title {
    id wk = H5GGWKRunnerShared();
    if (wk && [wk respondsToSelector:@selector(runURL:title:)]) {
        [wk performSelector:@selector(runURL:title:) withObject:(url ?: @"") withObject:(title ?: url ?: @"")];
        return;
    }
    id r = H5GGRunnerShared();
    if (r && [r respondsToSelector:@selector(runURL:title:)])
        [r performSelector:@selector(runURL:title:) withObject:(url ?: @"") withObject:(title ?: url ?: @"")];
}
-(void)openJS:(NSString*)code title:(NSString*)title {
    id wk = H5GGWKRunnerShared();
    if (wk && [wk respondsToSelector:@selector(runJavaScript:title:)]) {
        [wk performSelector:@selector(runJavaScript:title:) withObject:(code ?: @"") withObject:(title ?: @"JS")];
        return;
    }
    id r = H5GGRunnerShared();
    if (r && [r respondsToSelector:@selector(runJavaScript:title:)])
        [r performSelector:@selector(runJavaScript:title:) withObject:(code ?: @"") withObject:(title ?: @"JS")];
}
-(void)closeRunner {
    id wk = H5GGWKRunnerShared();
    if (wk && [wk respondsToSelector:@selector(close)]) [wk performSelector:@selector(close)];
    id r = H5GGRunnerShared();
    if (r && [r respondsToSelector:@selector(close)]) [r performSelector:@selector(close)];
}

-(int)luaBridgeSymtab
{
    return [[self hostLuaBridge] discoverFunctionsViaSymtab];
}

-(int)luaBridgeDlsym
{
    return [[self hostLuaBridge] discoverFunctionsViaDlsym];
}

-(BOOL)luaBridgeSetOffsets:(NSDictionary*)offsets
{
    return [[self hostLuaBridge] setOffsets:offsets];
}

-(int)luaBridgeScan:(int)maxStates
{
    return [[self hostLuaBridge] scanForLuaStates:maxStates];
}

-(BOOL)luaBridgeSetState:(NSString*)address
{
    // 防御：JS 可能传入 undefined/null/数字/对象。nil 时 [nil UTF8String] 会返回
    // NULL，strtoull(NULL) 直接崩溃；这里统一走安全解析，非法输入返回 NO。
    if (![address isKindOfClass:NSString.class]) return NO;
    const char* s = [(NSString*)address UTF8String];
    if (!s || !*s) return NO;
    char* end = NULL;
    int base = (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) ? 16 : 10;
    errno = 0;
    unsigned long long v = strtoull(s, &end, base);
    if (errno == ERANGE || (end && *end) || v == 0) return NO;
    return [[self hostLuaBridge] setLuaState:(uint64_t)v];
}

-(BOOL)luaBridgeValidate
{
    return [[self hostLuaBridge] validateCurrentState];
}

-(NSString*)luaBridgeExec:(NSString*)code
{
    // 返回错误字符串（空串 = 执行成功），与 dylib 的 ExecuteLuaProgram 语义一致
    return [[self hostLuaBridge] executeCode:code] ?: @"";
}

-(void)luaBridgeExecAsync:(NSString*)code callback:(JSValue*)callback
{
    [[self hostLuaBridge] executeCodeAsync:code completion:^(NSString* error) {
        if (callback && !callback.isUndefined && !callback.isNull) {
            // JSContext 可能已释放、回调可能被 GC，调用异常不应冒泡到主线程 RunLoop
            @try {
                [callback callWithArguments:@[ error ?: @"" ]];
            }
            @catch (NSException* ex) {
                NSLog(@"[H5GG] luaBridgeExecAsync callback error: %@", ex.reason ?: @"unknown");
            }
        }
    }];
}

-(NSString*)luaBridgeCall:(NSString*)name args:(NSArray*)args
{
    return [[self hostLuaBridge] callFunction:name args:args ?: @[]] ?: @"";
}

-(id)luaBridgeGetGlobal:(NSString*)name
{
    return [[self hostLuaBridge] getGlobal:name];
}

-(NSDictionary*)luaBridgeStatus
{
    return [[self hostLuaBridge] status];
}

-(NSString*)luaBridgeInstallHelpers
{
    return [[self hostLuaBridge] installHelpers] ?: @"";
}

-(NSString*)luaBridgeStartEvent:(NSString*)name
{
    return [[self hostLuaBridge] startEvent:name] ?: @"";
}

// [v15.8] 一键自动连接 / 自动版本识别
-(BOOL)luaBridgeAutoConnect
{
    return [[self hostLuaBridge] autoConnect];
}
-(NSString*)luaBridgeDetectVersion
{
    return [[self hostLuaBridge] detectLuaVersion] ?: @"auto";
}

// [v15.10] 全自动自举器：注入游戏进程后调用一次，后台自动完成
// 「版本识别 → 函数解析 → 定位并绑定 lua_State → 验证 → 装 helper」，
// 成功前按节奏重试（覆盖"游戏刚启动、Lua 环境尚未建立"的情况），全程无需用户操作。
// 幂等：内部用静态标志去重，跨 Tab / 多次调用都不会重复跑。
-(void)luaBridgeEnsureAutoConnected
{
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            const int kMaxTry = 12;          // 最多 12 次 × 1.5s ≈ 18s，覆盖进场景时间
            for (int i = 0; i < kMaxTry; i++) {
                NSDictionary* st = [self luaBridgeStatus] ?: @{};
                if ([st[@"canExecute"] boolValue] && [st[@"state"] length]
                    && ![st[@"state"] isEqualToString:@"0x0"]) {
                    NSLog(@"[H5GG][AutoBridge] 已就绪，跳过（第 %d 次检查）", i);
                    return;                  // 已 ready
                }
                NSString* stage = st[@"autoStage"] ?: @"";
                // 跨进程附加模式无法执行宿主 Lua：短路，不再无意义重试
                if ([stage isEqualToString:@"cross-process-unsupported"]) {
                    NSLog(@"[H5GG][AutoBridge] 跨进程附加模式，无法自动连接宿主 Lua");
                    return;
                }
                BOOL ok = [self luaBridgeAutoConnect];
                NSLog(@"[H5GG][AutoBridge] 自动连接第 %d/%d 次 → %@（阶段 %@）",
                      i + 1, kMaxTry, ok ? @"成功" : @"待重试",
                      [[self luaBridgeStatus] objectForKey:@"autoStage"] ?: @"?");
                if (ok) return;              // 成功即退出
                [NSThread sleepForTimeInterval:1.5];
            }
            NSLog(@"[H5GG][AutoBridge] 达到重试上限，停止自动连接（可进场景后手动点初始化）");
        });
    });
}

// 窗口布局 API
-(void)setWindowScale:(int)percent
{
    [H5GGWindowManager applyLayoutWithScale:percent fullscreen:NO];
}
-(void)setWindowFullscreen:(BOOL)fullscreen
{
    [H5GGWindowManager applyLayoutWithScale:gWindowLayout.scalePercent fullscreen:fullscreen];
}
-(void)setWindowSize:(int)w height:(int)h
{
    [H5GGWindowManager setRectX:-1 y:-1 w:w h:h];
}
-(NSDictionary*)getWindowRect
{
    return [H5GGWindowManager currentRectInfo];
}
-(void)resetWindow
{
    [H5GGWindowManager reset];
}

// 原生 Lua 调试控制台
-(void)showLuaConsole
{
    extern void H5GGShowLuaConsole(void);
    H5GGShowLuaConsole();
}
-(void)hideLuaConsole
{
    extern void H5GGHideLuaConsole(void);
    H5GGHideLuaConsole();
}
-(NSString*)luaConsoleExec:(NSString*)code
{
    extern NSString* H5GGLuaConsoleExec(NSString* code);
    return H5GGLuaConsoleExec(code) ?: @"";
}

// ===========================================================================
// v10：内存查看 / 模块解析 / 指针链 / 脚本文件
// ===========================================================================
-(NSString*)readStringAt:(NSString*)address maxLen:(int)maxLen
{
    if (!self.engine || !address.length) return @"";
    char* err = NULL;
    UInt64 addr = strtoull(address.UTF8String, &err, [address hasPrefix:@"0x"] ? 16 : 10);
    if ((err && err[0]) || !addr) return @"";
    if (maxLen <= 0 || maxLen > 512) maxLen = 64;
    char buf[520] = {0};
    size_t n = self.engine->JJReadString(buf, addr, (size_t)maxLen);
    if (!n) return @"";
    NSString* s = [[NSString alloc] initWithBytes:buf length:n encoding:NSUTF8StringEncoding];
    if (!s) s = [[NSString alloc] initWithBytes:buf length:n encoding:NSISOLatin1StringEncoding];
    return s ?: @"";
}

-(NSString*)hexDump:(NSString*)address length:(int)len
{
    if (!self.engine || !address.length) return @"";
    char* err = NULL;
    UInt64 addr = strtoull(address.UTF8String, NULL, [address hasPrefix:@"0x"] ? 16 : 10);
    if ((err && err[0]) || !addr) return @"";
    if (len <= 0 || len > 1024) len = 256;

    NSMutableString* out = [NSMutableString string];
    uint8_t buf[16];
    for (int off = 0; off < len; off += 16) {
        if (!self.engine->JJReadBlock(buf, addr + off, 16)) break;
        [out appendFormat:@"0x%012llX  ", addr + off];
        for (int i = 0; i < 16; i++) {
            if (i == 8) [out appendString:@" "];
            [out appendFormat:@"%02X ", buf[i]];
        }
        [out appendString:@" |"];
        for (int i = 0; i < 16; i++) {
            uint8_t c = buf[i];
            [out appendFormat:@"%c", (c >= 32 && c < 127) ? c : '.'];
        }
        [out appendString:@"|\n"];
    }
    return out;
}

// 内存查看一次读一整屏（20~40 行），避免逐条 JS 桥接
-(NSArray*)readRows:(NSArray*)addresses type:(NSString*)type
{
    NSMutableArray* out = [NSMutableArray arrayWithCapacity:addresses.count];
    if (!self.engine) return out;
    BOOL isStr = [type isEqualToString:@"STR"];
    int jjtype = isStr ? 0 : [self ggtype2jjtype:type];
    if (!isStr && !jjtype) return out;

    for (NSString* a in addresses) {
        if (![a isKindOfClass:NSString.class] || !a.length) { [out addObject:@""]; continue; }
        char* err = NULL;
        UInt64 addr = strtoull(a.UTF8String, &err, [a hasPrefix:@"0x"] ? 16 : 10);
        if ((err && err[0]) || !addr) { [out addObject:@""]; continue; }

        if (isStr) {
            char sbuf[128] = {0};
            size_t n = self.engine->JJReadString(sbuf, addr, 48);
            NSString* s = n ? [[NSString alloc] initWithBytes:sbuf length:n encoding:NSUTF8StringEncoding] : nil;
            if (!s) s = n ? [[NSString alloc] initWithBytes:sbuf length:n encoding:NSISOLatin1StringEncoding] : @"";
            [out addObject:s ?: @""];
        } else {
            UInt8 vb[8] = {0};
            if (!self.engine->JJReadMemory(vb, addr, jjtype)) { [out addObject:@""]; continue; }
            [out addObject:[self formartValue:vb byType:type] ?: @""];
        }
    }
    return out;
}

-(NSArray*)getModuleList
{
    // v12：优先返回真实 Mach-O image（名称/基址/区间都准确），
    // 远端进程（未注入）没有 dyld 信息时才退回 vm region 列表。
    if (self.targetpid == getpid() || self.targetpid == 0) {
        H5GGImageRange imgs[512];
        int n = H5GGCollectImages(imgs, 512);
        if (n > 0) {
            NSMutableArray* out = [NSMutableArray arrayWithCapacity:n];
            for (int i = 0; i < n; i++) {
                [out addObject:@{
                    @"name": [NSString stringWithUTF8String:imgs[i].name] ?: @"?",
                    @"path": [NSString stringWithUTF8String:imgs[i].name] ?: @"?",
                    @"start": [NSString stringWithFormat:@"0x%llX", imgs[i].start],
                    @"end":   [NSString stringWithFormat:@"0x%llX", imgs[i].end],
                    @"base":  [NSString stringWithFormat:@"0x%llX", imgs[i].header],
                }];
            }
            // 按起始地址排序，便于界面稳定显示
            return [out sortedArrayUsingComparator:^NSComparisonResult(NSDictionary* a, NSDictionary* b) {
                unsigned long long sa = strtoull([a[@"start"] UTF8String], NULL, 16);
                unsigned long long sb = strtoull([b[@"start"] UTF8String], NULL, 16);
                return sa < sb ? NSOrderedAscending : (sa > sb ? NSOrderedDescending : NSOrderedSame);
            }];
        }
    }
    if (!self.targetpid) return @[];
    return getRangesList2(self.targetpid, self.targetport, nil) ?: @[];
}

-(NSDictionary*)moduleForAddress:(NSString*)address
{
    if (!address.length) return nil;
    UInt64 addr = strtoull(address.UTF8String, NULL, [address hasPrefix:@"0x"] ? 16 : 10);
    if (!addr) return nil;
    for (NSDictionary* m in [self getModuleList]) {
        UInt64 s = strtoull([m[@"start"] UTF8String], NULL, 16);
        UInt64 e = strtoull([m[@"end"] UTF8String], NULL, 16);
        if (addr >= s && addr < e) {
            NSString* full = [m[@"name"] description] ?: @"?";
            UInt64 base = m[@"base"] ? strtoull([m[@"base"] UTF8String], NULL, 16) : s;
            return @{ @"name": full.lastPathComponent ?: full,
                      @"path": full,
                      @"base": [NSString stringWithFormat:@"0x%llX", base],
                      @"offset": [NSString stringWithFormat:@"0x%llX", addr - base]
                      };
        }
    }
    return nil;
}

-(void)cancelPointerScan { self.pointerScanGen++; gH5GGPtrScanCancel = 1; }

-(void)startPointerScan:(NSString*)address depth:(int)depth maxOffset:(int)maxOffset
               progress:(void(^)(int, int, BOOL))progress
             completion:(void(^)(NSArray*, NSString*))completion
{
    if (!self.engine || !address.length) {
        if (completion) completion(@[], @"地址为空或引擎未就绪");
        return;
    }
    UInt64 target = strtoull(address.UTF8String, NULL, [address hasPrefix:@"0x"] ? 16 : 10);
    if (!target) { if (completion) completion(@[], @"地址格式错误"); return; }

    if (depth < 1) depth = 1;
    if (depth > 4) depth = 4;
    if (maxOffset < 0x40) maxOffset = 0x40;
    if (maxOffset > 0x4000) maxOffset = 0x4000;

    int gen = ++self.pointerScanGen;
    gH5GGPtrScanCancel = 0;
    pid_t pid = self.targetpid;
    task_port_t port = self.targetport;
    AddrRange range = [self resolvedRange:nil to:nil];

    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            // 模块表：优先 dyld image（名称/基址准确），远端进程退回 region 列表
            NSMutableArray* mods = [NSMutableArray array];
            if (pid == getpid()) {
                H5GGImageRange imgs[512];
                int n = H5GGCollectImages(imgs, 512);
                for (int i = 0; i < n; i++) {
                    [mods addObject:@{ @"name": [NSString stringWithUTF8String:imgs[i].name] ?: @"?",
                                       @"start": @(imgs[i].start),
                                       @"end": @(imgs[i].end),
                                       @"base": @(imgs[i].header) }];
                }
            }
            if (!mods.count) {
                NSArray* modules = getRangesList2(pid, port, nil) ?: @[];
                for (NSDictionary* m in modules) {
                    UInt64 s = strtoull([m[@"start"] UTF8String], NULL, 16);
                    UInt64 e = strtoull([m[@"end"] UTF8String], NULL, 16);
                    if (e > s) [mods addObject:@{@"name": ([m[@"name"] description] ?: @"?").lastPathComponent,
                                                 @"start": @(s), @"end": @(e), @"base": @(s)}];
                }
            }

            JJPointerScanner scanner(port);
            vector<pair<uint64_t,uint64_t> > regions;
            scanner.collectRegions(range, regions, true);

            // 每层节点: where(指针槽地址) / target / offset / parent(上一层的下标)
            NSMutableArray* levels = [NSMutableArray array];
            NSMutableArray* prevNodes = nil;
            NSString* error = nil;

            for (int lv = 1; lv <= depth; lv++) {
                if (gen != self.pointerScanGen) return;   // 已被取消 / 被新任务取代

                vector<uint64_t> targets;
                if (lv == 1) targets.push_back(target);
                else {
                    targets.reserve(prevNodes.count);
                    for (NSDictionary* n in prevNodes) targets.push_back([n[@"where"] unsignedLongLongValue]);
                }
                if (targets.empty()) break;

                vector<JJPointerHit> hits;
                scanner.scan(targets, maxOffset, hits, 6000, regions, &gH5GGPtrScanCancel);
                if (gen != self.pointerScanGen) return;

                NSMutableArray* nodes = [NSMutableArray array];
                std::unordered_set<uint64_t> seenSet;
                seenSet.reserve(hits.size() * 2 + 8);
                for (size_t i = 0; i < hits.size(); i++) {
                    uint64_t where = hits[i].where;
                    // 去重（同一槽位只保留一条）：哈希集合，避免 O(n²)
                    if (!seenSet.insert(where).second) continue;
                    uint64_t tgt = (lv == 1) ? target : [prevNodes[hits[i].targetIndex][@"where"] unsignedLongLongValue];
                    [nodes addObject:@{ @"where": @(where),
                                        @"target": @(tgt),
                                        @"offset": @(hits[i].offset),
                                        @"parent": @(lv == 1 ? -1 : (NSInteger)hits[i].targetIndex) }];
                }
                [levels addObject:nodes];

                if (progress) {
                    int found = (int)nodes.count;
                    dispatch_async(dispatch_get_main_queue(), ^{ if (progress) progress(lv, found, NO); });
                }
                prevNodes = nodes;
                if (!nodes.count) break;
            }

            // 组装链：最外层指针必须落在模块内（静态基址）才有意义
            NSMutableArray* chains = [NSMutableArray array];
            for (NSInteger lv = 0; lv < (NSInteger)levels.count && chains.count < 300; lv++) {
                NSArray* nodes = levels[lv];
                for (NSDictionary* n in nodes) {
                    if (chains.count >= 300) break;
                    UInt64 where = [n[@"where"] unsignedLongLongValue];
                    NSDictionary* mod = nil;
                    for (NSDictionary* m in mods) {
                        UInt64 s = [m[@"start"] unsignedLongLongValue], e = [m[@"end"] unsignedLongLongValue];
                        if (where >= s && where < e) { mod = m; break; }
                    }
                    if (!mod) continue;

                    NSMutableArray* hops = [NSMutableArray array];
                    NSDictionary* cur = n;
                    NSInteger levelIdx = lv;
                    while (cur) {
                        [hops insertObject:@{ @"where": cur[@"where"], @"offset": cur[@"offset"] } atIndex:0];
                        NSInteger p = [cur[@"parent"] integerValue];
                        if (p < 0 || levelIdx <= 0) break;
                        NSArray* up = levels[levelIdx - 1];
                        if (p >= (NSInteger)up.count) break;
                        cur = up[p];
                        levelIdx--;
                    }

                    // [v12] 结果格式：动态模块名 + 模块基址 + 偏移（三段式）
                    //   UnityFramework  基址 0x104ABC000  +0x1F2A4
                    //   链：+0x1F2A4 → 0x104ABD0A0 +0x10 → 0x16F2A3B40
                    NSString* modFull = [mod[@"name"] description] ?: @"?";
                    NSString* modName = modFull.lastPathComponent ?: modFull;
                    UInt64 modStart = [mod[@"start"] unsignedLongLongValue];
                    UInt64 modBase  = mod[@"base"] ? [mod[@"base"] unsignedLongLongValue] : modStart;
                    UInt64 firstWhere = [hops[0][@"where"] unsignedLongLongValue];

                    NSMutableString* text = [NSMutableString string];
                    [text appendFormat:@"+0x%llX", firstWhere - modBase];
                    for (NSInteger i = 1; i < (NSInteger)hops.count; i++) {
                        UInt64 w = [hops[i][@"where"] unsignedLongLongValue];
                        long long off = [hops[i][@"offset"] longLongValue];
                        [text appendFormat:@"  →  0x%llX +0x%llX", w, (unsigned long long)off];
                    }
                    [text appendFormat:@"  →  0x%llX", target];

                    [chains addObject:@{ @"depth": @(hops.count),
                                         @"text": text,
                                         @"base": n[@"where"],
                                         @"module": modName ?: @"?",
                                         @"moduleBase": [NSString stringWithFormat:@"0x%llX", modBase],
                                         @"moduleOffset": [NSString stringWithFormat:@"0x%llX", where - modBase],
                                         @"hops": hops }];
                }
            }

            if (!chains.count && !error) {
                error = [NSString stringWithFormat:@"未找到可用的静态基址链（可尝试增大偏移范围或深度）\n候选层数 %lu", (unsigned long)levels.count];
            }

            dispatch_async(dispatch_get_main_queue(), ^{
                if (gen != self.pointerScanGen) return;
                if (progress) progress(depth, (int)chains.count, YES);
                if (completion) completion(chains, error);
            });
        }
    });
}

-(void)appendLuaOutput:(NSString*)line
{
    if (!line.length) return;
    @synchronized (self) {
        if (!self.luaOutputBuffer) self.luaOutputBuffer = [NSMutableArray array];
        [self.luaOutputBuffer addObject:line];
        while (self.luaOutputBuffer.count > 200)
            [self.luaOutputBuffer removeObjectAtIndex:0];
    }
}

-(NSArray*)pollLuaOutput
{
    @synchronized (self) {
        if (!self.luaOutputBuffer.count) return @[];
        NSArray* out = [self.luaOutputBuffer copy];
        [self.luaOutputBuffer removeAllObjects];
        return out;
    }
}

-(NSArray*)listScriptFiles
{
    NSString* doc = [NSString stringWithFormat:@"%@/Documents", NSHomeDirectory()];
    NSArray* files = [[NSFileManager defaultManager] contentsOfDirectoryAtPath:doc error:nil] ?: @[];
    NSMutableArray* out = [NSMutableArray array];
    for (NSString* f in files) {
        NSString* low = f.lowercaseString;
        if (!([low hasSuffix:@".lua"] || [low hasSuffix:@".js"] || [low hasSuffix:@".txt"] || [low hasSuffix:@".html"])) continue;
        NSString* path = [doc stringByAppendingPathComponent:f];
        NSDictionary* attr = [[NSFileManager defaultManager] attributesOfItemAtPath:path error:nil];
        [out addObject:@{ @"name": f, @"path": path,
                          @"size": @([attr[NSFileSize] longLongValue] ?: 0) }];
    }
    return out;
}

-(NSString*)readTextFile:(NSString*)path
{
    if (![path isKindOfClass:NSString.class] || !path.length) return @"";
    NSString* p = path;
    if (![p isAbsolutePath])
        p = [NSString stringWithFormat:@"%@/Documents/%@", NSHomeDirectory(), path];
    NSString* s = [NSString stringWithContentsOfFile:p encoding:NSUTF8StringEncoding error:nil];
    return s ?: @"";
}

-(BOOL)writeTextFile:(NSString*)path content:(NSString*)text
{
    if (![path isKindOfClass:NSString.class] || !path.length) return NO;
    NSString* p = path;
    if (![p isAbsolutePath])
        p = [NSString stringWithFormat:@"%@/Documents/%@", NSHomeDirectory(), path];
    if ([p.pathExtension.lowercaseString isEqualToString:@"lua"] ||
        [p.pathExtension.lowercaseString isEqualToString:@"js"]) {
        // 只允许写入沙盒内的脚本目录，避免脚本误改系统文件
        if (![p hasPrefix:NSHomeDirectory()]) return NO;
    }
    return [[text ?: @"" dataUsingEncoding:NSUTF8StringEncoding] writeToFile:p atomically:YES];
}

@end

#endif /* h5gg_h */
