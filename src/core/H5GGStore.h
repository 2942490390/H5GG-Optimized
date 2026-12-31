//
//  H5GGStore.h  —— 收藏地址（地址簿）
//
//  设计：
//   * 单例，进程内共享；搜索结果 / 内存查看 / 收藏页 三处共用同一份数据；
//   * 保存 地址 + 类型 + 别名 + 备注 + 收藏时间；
//   * 支持按 别名 / 地址 / 当前数值 过滤（数值过滤由页面刷新时批量读取后匹配）；
//   * 持久化到 NSUserDefaults（key: h5gg.favorites.v2），跟随 App 沙盒，重启不丢。
//

#ifndef H5GG_Store_h
#define H5GG_Store_h

#import <Foundation/Foundation.h>

@interface H5GGFavoriteItem : NSObject
@property (nonatomic, copy) NSString* address;   // 0x...
@property (nonatomic, copy) NSString* type;      // I32 / F32 / STR ...
@property (nonatomic, copy) NSString* alias;     // 别名
@property (nonatomic, copy) NSString* note;      // 备注
@property (nonatomic, assign) double createdAt;
@property (nonatomic, copy) NSString* lastValue; // 最近一次读到/写入的值（仅内存缓存）
- (NSDictionary*)dictionary;
+ (instancetype)fromDictionary:(NSDictionary*)d;
@end

@implementation H5GGFavoriteItem
- (NSDictionary*)dictionary
{
    return @{ @"address": self.address ?: @"",
              @"type": self.type ?: @"I32",
              @"alias": self.alias ?: @"",
              @"note": self.note ?: @"",
              @"createdAt": @(self.createdAt),
              @"lastValue": self.lastValue ?: @"" };
}
+ (instancetype)fromDictionary:(NSDictionary*)d
{
    if (![d isKindOfClass:NSDictionary.class]) return nil;
    H5GGFavoriteItem* it = [[H5GGFavoriteItem alloc] init];
    it.address = [d[@"address"] description] ?: @"";
    it.type = [d[@"type"] description] ?: @"I32";
    it.alias = [d[@"alias"] description] ?: @"";
    it.note = [d[@"note"] description] ?: @"";
    it.createdAt = [d[@"createdAt"] doubleValue];
    it.lastValue = [d[@"lastValue"] description] ?: @"";
    if (!it.address.length) return nil;
    return it;
}
@end

@interface H5GGAddressBook : NSObject
@property (nonatomic, strong) NSMutableArray<H5GGFavoriteItem*>* items;
+ (instancetype)shared;
- (void)load;
- (void)save;
- (BOOL)containsAddress:(NSString*)address;
- (H5GGFavoriteItem*)itemForAddress:(NSString*)address;
- (BOOL)addAddress:(NSString*)address type:(NSString*)type alias:(NSString*)alias;
- (BOOL)removeAddress:(NSString*)address;
- (BOOL)renameAddress:(NSString*)address alias:(NSString*)alias;
- (BOOL)updateValue:(NSString*)value forAddress:(NSString*)address;
- (NSArray<H5GGFavoriteItem*>*)filteredBy:(NSString*)query;
- (NSUInteger)count;
@end

@implementation H5GGAddressBook

+ (instancetype)shared
{
    static H5GGAddressBook* inst = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        inst = [[H5GGAddressBook alloc] init];
        [inst load];
    });
    return inst;
}

- (instancetype)init
{
    if (self = [super init]) { _items = [NSMutableArray array]; }
    return self;
}

static NSString* H5GGNormalizeAddress(NSString* a)
{
    if (![a isKindOfClass:NSString.class] || !a.length) return @"";
    NSString* s = [a stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    BOOL hex = [s hasPrefix:@"0x"] || [s hasPrefix:@"0X"];
    if (!hex && [s rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"abcdefABCDEF"]].location != NSNotFound)
        hex = YES;
    unsigned long long v = strtoull(s.UTF8String, NULL, hex ? 16 : 10);
    if (!v) return @"";
    return [NSString stringWithFormat:@"0x%llX", v];
}

- (void)load
{
    [self.items removeAllObjects];
    NSArray* arr = [[NSUserDefaults standardUserDefaults] arrayForKey:@"h5gg.favorites.v2"];
    for (NSDictionary* d in arr) {
        H5GGFavoriteItem* it = [H5GGFavoriteItem fromDictionary:d];
        if (it) [self.items addObject:it];
    }
}

- (void)save
{
    NSMutableArray* arr = [NSMutableArray arrayWithCapacity:self.items.count];
    for (H5GGFavoriteItem* it in self.items) [arr addObject:[it dictionary]];
    NSUserDefaults* def = [NSUserDefaults standardUserDefaults];
    [def setObject:arr forKey:@"h5gg.favorites.v2"];
    [def synchronize];
}

- (NSUInteger)count { return self.items.count; }

- (H5GGFavoriteItem*)itemForAddress:(NSString*)address
{
    NSString* a = H5GGNormalizeAddress(address);
    if (!a.length) return nil;
    for (H5GGFavoriteItem* it in self.items)
        if ([it.address caseInsensitiveCompare:a] == NSOrderedSame) return it;
    return nil;
}

- (BOOL)containsAddress:(NSString*)address { return [self itemForAddress:address] != nil; }

- (BOOL)addAddress:(NSString*)address type:(NSString*)type alias:(NSString*)alias
{
    NSString* a = H5GGNormalizeAddress(address);
    if (!a.length) return NO;
    H5GGFavoriteItem* old = [self itemForAddress:a];
    if (old) {
        if (alias.length) old.alias = alias;
        if (type.length) old.type = type;
        [self save];
        return YES;
    }
    H5GGFavoriteItem* it = [[H5GGFavoriteItem alloc] init];
    it.address = a;
    it.type = type.length ? type : @"I32";
    it.alias = alias ?: @"";
    it.createdAt = [[NSDate date] timeIntervalSince1970];
    [self.items insertObject:it atIndex:0];
    [self save];
    return YES;
}

- (BOOL)removeAddress:(NSString*)address
{
    H5GGFavoriteItem* it = [self itemForAddress:address];
    if (!it) return NO;
    [self.items removeObject:it];
    [self save];
    return YES;
}

- (BOOL)renameAddress:(NSString*)address alias:(NSString*)alias
{
    H5GGFavoriteItem* it = [self itemForAddress:address];
    if (!it) return NO;
    it.alias = alias ?: @"";
    [self save];
    return YES;
}

- (BOOL)updateValue:(NSString*)value forAddress:(NSString*)address
{
    H5GGFavoriteItem* it = [self itemForAddress:address];
    if (!it) return NO;
    it.lastValue = value ?: @"";
    return YES;
}

- (NSArray<H5GGFavoriteItem*>*)filteredBy:(NSString*)query
{
    NSString* q = [query stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    if (!q.length) return [self.items copy];
    NSString* lower = q.lowercaseString;
    NSMutableArray* out = [NSMutableArray array];
    for (H5GGFavoriteItem* it in self.items) {
        BOOL hit = NO;
        if (it.alias.length && [it.alias.lowercaseString containsString:lower]) hit = YES;
        if (!hit && it.note.length && [it.note.lowercaseString containsString:lower]) hit = YES;
        if (!hit && [it.address.lowercaseString containsString:lower]) hit = YES;
        if (!hit && it.lastValue.length && [it.lastValue.lowercaseString containsString:lower]) hit = YES;
        if (!hit && it.type.length && [it.type.lowercaseString isEqualToString:lower]) hit = YES;
        if (hit) [out addObject:it];
    }
    return out;
}

@end

#endif /* H5GG_Store_h */
