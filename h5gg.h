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

@end

@interface h5ggEngine : NSObject <h5ggJSExport>
@property JJMemoryEngine* engine;
@property NSString* lastSearchType;
@property BOOL firstSearchDone;
@property pid_t targetpid;
@property task_port_t targetport;
@property (strong) GGLuaEngine* luaEngine;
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
    [self clearResults];
    
    task_port_t _target_task=0;
    kern_return_t ret = task_for_pid(mach_task_self(), pid, &_target_task);
    NSLog(@"task_for_pid=%d %p %d %s!", pid, ret, _target_task, mach_error_string(ret));
    if(ret==KERN_SUCCESS) {
        self.targetpid = pid;
        self.targetport = _target_task;
        return YES;
    }
    
    return NO;
}

-(void)setFloatTolerance:(NSString*)value
{
    char* pvaluerr=NULL;
    float d = strtof([value UTF8String], &pvaluerr);
    
    if(value.length==0 || (pvaluerr && pvaluerr[0]) || d<0) {
        [(id)floatH5 alert:Localized(@"浮点误差格式错误")];
        return;
    }
    NSLog(@"SetFloatTolerance=%f", d);
    self.engine->SetFloatTolerance(d);
}

-(void)clearResults {
    self.firstSearchDone = FALSE;
    if(self.engine) delete self.engine;
    self.engine = new JJMemoryEngine(self.targetport);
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
        [(id)floatH5 alert:Localized(@"错误:内存不足!")];
        return resultArr;
    }

    int8_t defaultType = 0;
    for (size_t i = 0; i < results.size(); i++) {
        void* address = results[i].address;
        int8_t jjtype = results[i].type;
        if (jjtype == 0) {
            if (!defaultType) defaultType = [self ggtype2jjtype:self.lastSearchType];
            jjtype = defaultType;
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
        [(id)floatH5 alert:Localized(@"不支持的数值类型")];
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
        [(id)floatH5 alert:Localized(@"不支持的数值类型")];
        return 0;
    }
    
    if(pvaluerr && pvaluerr[0]) {
        [(id)floatH5 alert:Localized(@"数值格式错误或与类型不匹配")];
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

-(void)searchNumber:(NSString*)value param2:(NSString*)type param3:(NSString*)memoryFrom param4:(NSString*)memoryTo
{
    NSLog(@"searchNumber=%@:%@ [%@:%@]", type, value, memoryFrom, memoryTo);
    
    if(!([value length] && [type length] && [memoryFrom length] && [memoryTo length])) {
        [(id)floatH5 alert:Localized(@"数值搜索:参数有误")];
        return;
    }
    
    UInt8 valuebuf[8*2];
    
    int jjtype = [self parseSearchValue:valuebuf from:value byType:type];
    if(!jjtype) {
        //[(id)floatH5 alert:@"数值搜索:类型格式错误!"];
        return;
    }
    
    if(![memoryFrom hasPrefix:@"0x"] || ![memoryTo hasPrefix:@"0x"]) {
        [(id)floatH5 alert:Localized(@"搜索范围需以0x开头十六进制数")];
        return;
    }
    
    char* pvaluerr=NULL;
    AddrRange range = {
        strtoul([memoryFrom UTF8String], &pvaluerr, 16),
        strtoul([memoryTo UTF8String], &pvaluerr, 16)
    };
    
    if((pvaluerr && pvaluerr[0]) || !range.end) {
        [(id)floatH5 alert:Localized(@"内存搜索范围格式错误")];
        return;
    }
    
    if(self.firstSearchDone && self.engine->getResultsCount()==0) {
        [(id)floatH5 alert:Localized(@"改善搜索失败: 当前列表为空, 请清除后再重新开始搜索")];
        return;
    }
    
    NSLog(@"searchNumber=%d [%p:%p] %p-%s", jjtype, range.start, range.end, pvaluerr, pvaluerr);
    
    try {
        
        self.engine->JJScanMemory(range, valuebuf, jjtype);
        
    } catch(std::bad_alloc) {
        [(id)floatH5 alert:Localized(@"错误:内存不足!")];
    }
    
    self.firstSearchDone = TRUE;
    self.lastSearchType = type;
}

-(void)searchNearby:(NSString*)value param2:(NSString*)type param3:(NSString*)range
{
    NSLog(@"searchNearby=%@:%@ [%@]", type, value, range);
    
    if(!([value length] && [type length] && [range length])) {
        [(id)floatH5 alert:Localized(@"邻近搜索:参数有误")];
        return;
    }
    
    if(![range hasPrefix:@"0x"]) {
        [(id)floatH5 alert:Localized(@"邻近范围需以0x开头十六进制数")];
        return;
    }
    
    UInt8 valuebuf[8*2];
    
    int jjtype = [self parseSearchValue:valuebuf from:value byType:type];
    if(!jjtype) {
        //[(id)floatH5 alert:@"邻近搜索:类型格式错误!"];
        return;
    }
    
    char* pvaluerr=NULL;
    size_t searchRange = strtoul([range UTF8String], &pvaluerr, 16);
    
    if((pvaluerr && pvaluerr[0]) || !searchRange) {
        [(id)floatH5 alert:Localized(@"邻近范围格式错误")];
        return;
    }
    
    if(searchRange<2 || searchRange>4096) {
        [(id)floatH5 alert:Localized(@"邻近范围只能在2~4096之间")];
        return;
    }
    
    if(self.engine->getResultsCount()==0) {
        [(id)floatH5 alert:Localized(@"邻近搜索错误: 当前列表为空, 请清除后再重新开始搜索")];
        return;
    }
    
    try {
        
        self.engine->JJNearBySearch(searchRange, valuebuf, jjtype);
        
    } catch(std::bad_alloc) {
        [(id)floatH5 alert:Localized(@"错误:内存不足!")];
    }

    self.lastSearchType = type;
}

-(NSString*)getValue:(NSString*)address param2:(NSString*)type
{
    // 热路径（锁值脚本高频调用）：移除 NSLog，使用快速类型解析
    int jjtype = [self ggtype2jjtype:type];
    if(!jjtype) {
        //[(id)floatH5 alert:@"读取失败:类型格式错误!"];
        return @"";
    }
    
    char* pvaluerr=NULL;
    UInt64 addr = strtoul([address UTF8String], &pvaluerr, [address hasPrefix:@"0x"] ? 16 : 10);
    
    if((pvaluerr && pvaluerr[0]) || !addr) {
        [(id)floatH5 alert:Localized(@"读取失败:地址格式有误!")];
        return @"";
    }
    
    UInt8 valuebuf[8];
    if(!self.engine->JJReadMemory(valuebuf, addr, jjtype)) {
        //[(id)floatH5 alert:@"读取失败:可能地址已失效"];
        return @"";
    }
    
    return [self formartValue:valuebuf byType:type];
}

-(BOOL)setValue:(NSString*)address param2:(NSString*)value param3:(NSString*)type
{
    UInt8 valuebuf[8];
    
    int jjtype = [self parseValue:valuebuf from:value byType:type];
    if(!jjtype) {
        //[(id)floatH5 alert:@"修改失败:类型格式错误!"];
        return FALSE;
    }
    
    char* pvaluerr=NULL;
    UInt64 addr = strtoul([address UTF8String], &pvaluerr, [address hasPrefix:@"0x"] ? 16 : 10);
    
    if((pvaluerr && pvaluerr[0]) || !addr) {
        [(id)floatH5 alert:Localized(@"修改失败:地址格式有误!")];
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
        //[(id)floatH5 alert:@"修改全部: 类型格式错误!"];
        return 0;
    }
    
    if(self.engine->getResultsCount()==0) {
        [(id)floatH5 alert:Localized(@"修改全部: 结果列表为空!")];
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
    if (profile.length == 0) profile = @"sky-7.9";
    return [b useProfile:profile];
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

@end

#endif /* h5gg_h */
