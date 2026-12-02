// H5GGEventCatalog.h — 光遇事件目录（JSON 数据驱动，v17）
//
// [v17 重构] 事件数据不再写死在代码里，改为运行时加载独立资源文件 SkyEvents.json：
//   ① 主路径：/usr/lib/H5GG/SkyEvents.json（deb 安装，随包更新）
//   ② 覆盖路径：~/Documents/H5GG/SkyEvents.json（用户可自行替换/增补，无需重编译）
//   ③ 兜底：编译期内嵌的常用事件（文件都丢失时仍可用）
// 每条含：英文名 n + 中文功能名 c + 参数 p + 现成模板代码 t。
// 搜索：英文名与中文功能名双通道，输入中文/英文都能命中。
//
// [关键修复] 旧 H5GGEventTemplate 用 Objective-C 语法 @"..." 生成 Lua，
// 导致执行时报 `unexpected symbol near '@'` —— 这是模板一点就报错的直接原因。
// 新实现直接采用 JSON 里预生成的标准 Lua 模板（普通双引号）。
#ifndef H5GGEventCatalog_h
#define H5GGEventCatalog_h

#import <Foundation/Foundation.h>

// [v17.1] 嵌入 dylib 的 1337 事件 JSON（由 Tweak.mm 的 INCTXT(H5GG_SKYEVENTS,...) 生成）。
// 用 weak 引用 + 存在性检查，避免任何翻译单元未嵌入时链接/运行崩溃。
extern "C" const char gH5GG_SKYEVENTSData[] __attribute__((weak));
extern "C" const unsigned int gH5GG_SKYEVENTSSize __attribute__((weak));

@interface H5GGEventParam : NSObject
@property (nonatomic, copy) NSString* name;
@property (nonatomic, copy) NSString* type;
@property (nonatomic, copy) NSString* defValue;
@end
@implementation H5GGEventParam
@end

@interface H5GGEventEntry : NSObject
@property (nonatomic, copy) NSString* name;          // 英文事件名
@property (nonatomic, copy) NSString* cnName;        // 中文功能名
@property (nonatomic, strong) NSArray<H5GGEventParam*>* params;
@property (nonatomic, copy) NSString* templateCode;  // 标准 Lua 模板
@end
@implementation H5GGEventEntry
@end

#pragma mark - 事件仓库（单例 + JSON 加载 + 搜索）
@interface H5GGEventStore : NSObject
@property (nonatomic, strong, readonly) NSArray<H5GGEventEntry*>* allEvents;
+ (instancetype)shared;
- (void)reload;                                        // 重新从磁盘加载（更新 JSON 后可调用）
- (NSArray<H5GGEventEntry*>*)search:(NSString*)keyword; // 中英文搜索
@end

@implementation H5GGEventStore
{
    NSArray<H5GGEventEntry*>* _allEvents;
}

+ (instancetype)shared {
    static H5GGEventStore* s = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ s = [[H5GGEventStore alloc] init]; });
    return s;
}

- (instancetype)init {
    if (self = [super init]) {
        [self loadInternal];
    }
    return self;
}

- (NSArray<H5GGEventEntry*>*)allEvents { return _allEvents ?: @[]; }

// [v17.1 崩溃修复] 旧实现用 @[...] 数组字面量，其中
// [[NSBundle mainBundle] pathForResource:...] 在 LiveContainer/越狱注入环境返回 nil，
// 数组字面量插入 nil 直接抛 NSException（`attempt to insert nil object from objects[3]`）。
// 改为逐个 append 且判空，任何返回 nil 的路径都被安全跳过。
- (NSString*)findJSONPath {
    NSMutableArray* candidates = [NSMutableArray array];
    NSString* home = NSHomeDirectory();
    if (home.length) {
        NSString* p = [home stringByAppendingPathComponent:@"Documents/H5GG/SkyEvents.json"];
        if (p.length) [candidates addObject:p];
    }
    [candidates addObject:@"/usr/lib/H5GG/SkyEvents.json"];
    [candidates addObject:@"/Library/H5GG/SkyEvents.json"];
    NSString* bundled = [[NSBundle mainBundle] pathForResource:@"SkyEvents" ofType:@"json"];
    if (bundled.length) [candidates addObject:bundled];   // nil 安全：不加入数组
    for (NSString* p in candidates) {
        if (p.length && [[NSFileManager defaultManager] fileExistsAtPath:p]) return p;
    }
    return nil;  // 无外部文件 → loadInternal 会退回嵌入数据
}

// [v17.2 关键修复] 从嵌入 dylib 的 JSON 取数据（LiveContainer 沙盒下外部路径全失效时的最终兜底）
//
// 根因回顾：v17.1 的截断逻辑是 `c == '0'`，把字符 '0'(0x30) 当成截断符。
// 但 INCTXT(incbin) 的哨兵是真正的 NUL 字节 0x00（见 incbin.h: INCBIN_BYTE "0\n"，
// 汇编 .byte 0 写入的是数值 0，不是 ASCII '0'）。真实尾部字节序列是 `}]}\0\1...`。
// 于是尾部 NUL 没被剥掉 → NSJSONSerialization 报 "Extra data" → root=nil → 退回
// 12 个无参数兜底事件 —— 这正是用户看到的"事件模板都没有参数了"。
//
// 正确做法：找 JSON 对象的真正结束符 '}'（本文件是 { "events": [...] }，结尾 '}'），
// 只保留到最后一个 '}'，其后的 NUL / 换行 / 其它符号字节一律丢弃。
- (NSData*)embeddedEventsData {
    if (!gH5GG_SKYEVENTSData || !gH5GG_SKYEVENTSSize) return nil;
    NSUInteger size = (NSUInteger)gH5GG_SKYEVENTSSize;
    if (!size) return nil;
    // 从尾部往前找第一个 '}'（JSON 顶层对象结束符）。INC 哨兵是 0x00/换行，都在 '}' 之后。
    NSUInteger end = 0;
    NSUInteger i = size;
    while (i > 0) {
        i--;
        char c = gH5GG_SKYEVENTSData[i];
        if (c == '}') { end = i + 1; break; }   // 含 '}' 本身
    }
    if (!end) return nil;
    return [NSData dataWithBytes:gH5GG_SKYEVENTSData length:end];
}

- (void)reload {
    [self loadInternal];
}

- (void)loadInternal {
    NSMutableArray* result = [NSMutableArray array];
    // [v17.1] 优先外部文件（用户可覆盖更新），读不到再用嵌入数据（LiveContainer 兜底）。
    NSString* path = [self findJSONPath];
    NSError* err = nil;
    NSData* data = path ? [NSData dataWithContentsOfFile:path] : nil;
    NSDictionary* root = nil;
    if (data) {
        @try {
            id obj = [NSJSONSerialization JSONObjectWithData:data options:0 error:&err];
            if ([obj isKindOfClass:NSDictionary.class]) root = obj;
        } @catch (NSException* e) { root = nil; }
    }
    if (!root) {
        NSData* embedded = [self embeddedEventsData];
        if (embedded) {
            @try {
                id obj = [NSJSONSerialization JSONObjectWithData:embedded options:0 error:nil];
                if ([obj isKindOfClass:NSDictionary.class]) root = obj;
            } @catch (NSException* e) { root = nil; }
        }
    }
    NSArray* arr = [root isKindOfClass:NSDictionary.class] ? root[@"events"] : nil;
    if ([arr isKindOfClass:NSArray.class] && arr.count) {
        for (NSDictionary* d in arr) {
            if (![d isKindOfClass:NSDictionary.class]) continue;
            NSString* n = d[@"n"];
            if (!n.length) continue;
            H5GGEventEntry* e = [H5GGEventEntry new];
            e.name = n;
            e.cnName = (NSString*)(d[@"c"] ?: n);
            e.templateCode = (NSString*)(d[@"t"] ?: @"");
            NSMutableArray* ps = [NSMutableArray array];
            for (NSArray* pa in (NSArray*)(d[@"p"] ?: @[])) {
                if (![pa isKindOfClass:NSArray.class] || pa.count < 2) continue;
                H5GGEventParam* p = [H5GGEventParam new];
                p.name = pa[0];
                p.type = pa[1];
                p.defValue = pa.count > 2 ? pa[2] : @"";
                [ps addObject:p];
            }
            e.params = ps;
            [result addObject:e];
        }
    }
    if (!result.count) {
        // 兜底：常用事件（JSON 文件丢失时仍可基本使用）
        [self loadFallbackInto:result];
    }
    _allEvents = [result copy];
}

// 中英文搜索：英文名 / 中文功能名 / 模板内容 任一命中
- (NSArray<H5GGEventEntry*>*)search:(NSString*)keyword {
    NSArray* src = self.allEvents;
    NSString* k = [keyword stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (!k.length) return src;
    NSString* lower = [k lowercaseString];
    NSMutableArray* out = [NSMutableArray array];
    for (H5GGEventEntry* e in src) {
        BOOL hit = [[e.name lowercaseString] rangeOfString:lower].location != NSNotFound
                || ([e.cnName rangeOfString:k].location != NSNotFound)
                || ([[e.templateCode lowercaseString] rangeOfString:lower].location != NSNotFound);
        if (hit) [out addObject:e];
    }
    return out;
}

- (void)loadFallbackInto:(NSMutableArray*)out {
    NSArray* base = @[@"AvatarChargeEnergy",@"SetAvatarMinYSpeed",@"AvatarSetStance",
                      @"AvatarPlayEmote",@"SpawnMotes",@"TriggerLevelLink",@"ChangeLevelToHome",
                      @"SocialGift",@"SocialChat",@"SetFlame",@"PlayMusic",@"SetWind"];
    for (NSString* n in base) {
        H5GGEventEntry* e = [H5GGEventEntry new];
        e.name = n; e.cnName = n; e.params = @[];
        e.templateCode = [NSString stringWithFormat:@"local e = game:eventBarn():AddEventByMetaName(\"%@\")\ne:Start(0)", n];
        [out addObject:e];
    }
}
@end

#pragma mark - 兼容旧调用
static inline NSArray<H5GGEventEntry*>* H5GGCommonEvents(void) {
    return [H5GGEventStore shared].allEvents;
}

// 生成标准 Lua 模板（修复旧版 @"..." 的致命错误）
static inline NSString* H5GGEventTemplate(H5GGEventEntry* entry) {
    if (!entry) return @"";
    if (entry.templateCode.length) return entry.templateCode;
    // 兜底动态生成（标准 Lua 双引号，绝不是 @""）
    NSMutableString* s = [NSMutableString stringWithFormat:@"local e = game:eventBarn():AddEventByMetaName(\"%@\")\n", entry.name];
    for (H5GGEventParam* p in entry.params) {
        NSString* v = p.defValue.length ? p.defValue : @"";
        if ([p.type hasPrefix:@"bool"]) v = v.length ? v : @"false";
        else if ([p.type hasPrefix:@"float"] || [p.type hasPrefix:@"double"] || [p.type hasPrefix:@"int"]) v = v.length ? v : @"0";
        if (v.length) [s appendFormat:@"e:%@(%@)\n", p.name, v];
    }
    [s appendString:@"e:Start(0)"];
    return s;
}

#endif /* H5GGEventCatalog_h */
