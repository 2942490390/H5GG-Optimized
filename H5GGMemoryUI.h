//
//  H5GGMemoryUI.h  —— v10 内存工具模块
//
//  包含 4 块能力（全部围绕"地址"）：
//   1) H5GGAddrCell        统一地址行（勾选框 / 地址 / 数值 / 收藏星标）
//   2) H5GGMemoryVC        内存查看：类型 × 步进 × 分页，±偏移高亮，Hex 视图
//   3) H5GGFavoritesVC     收藏地址：别名、按数值/别名/地址过滤、实时数值
//   4) H5GGPointerPanel    指针链反向搜索：深度/偏移可调，逐层进度，基址+模块偏移
//
//  长按任意地址行 → 统一动作面板（见 H5GGAddressActions）：
//    转到内存地址 / 收藏(取消收藏) / 反向搜索指针链 / 复制地址 / 写入数值
//

#ifndef H5GG_MemoryUI_h
#define H5GG_MemoryUI_h

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

extern h5ggEngine* h5gg;

// 由根控制器实现：跨页面跳转
@protocol H5GGMemoryNavigator <NSObject>
- (void)jumpToMemoryAddress:(NSString*)address type:(NSString*)type;
- (void)openPointerScan:(NSString*)address type:(NSString*)type;
- (void)openFavoritesTab;
@end

static __weak id<H5GGMemoryNavigator> gMemNav = nil;

// ---------------------------------------------------------------------------
// 工具
// ---------------------------------------------------------------------------
static inline uint64_t H5GGParseAddr(NSString* s)
{
    if (![s isKindOfClass:NSString.class]) return 0;
    NSString* t = [s stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    if (!t.length) return 0;
    BOOL hex = [t hasPrefix:@"0x"] || [t hasPrefix:@"0X"];
    if (!hex) {
        NSCharacterSet* abc = [NSCharacterSet characterSetWithCharactersInString:@"abcdefABCDEF"];
        if ([t rangeOfCharacterFromSet:abc].location != NSNotFound) hex = YES;
    }
    return strtoull(t.UTF8String, NULL, hex ? 16 : 10);
}

static inline NSString* H5GGAddrStr(uint64_t v)
{
    return [NSString stringWithFormat:@"0x%llX", v];
}

static inline NSString* H5GGShortAddr(uint64_t v)
{
    return [NSString stringWithFormat:@"0x%llX", v];
}

// 常用类型列表（与引擎 H5GGFastGGType 对齐）
static NSArray* H5GGAllTypes(void)
{
    return @[@"I8", @"I16", @"I32", @"I64", @"F32", @"STR",
             @"U8", @"U16", @"U32", @"U64", @"F64", @"HEX"];
}

static NSString* H5GGTypeDisplay(NSString* t)
{
    if ([t isEqualToString:@"HEX"]) return @"HEX";
    return t.lowercaseString;
}

// 模块表缓存：内存查看每行都解析 dyld 会卡顿，故加 2 秒 TTL 缓存（旧版体验问题之一）
static NSArray* H5GGCachedModules(void)
{
    static NSArray* cache = nil;
    static NSTimeInterval stamp = 0;
    NSTimeInterval now = [NSDate date].timeIntervalSince1970;
    if (!cache || now - stamp > 2.0) {
        cache = (h5gg ? [h5gg getModuleList] : @[]) ?: @[];
        stamp = now;
    }
    return cache;
}

static void H5GGInvalidateModules(void)
{
    // 由 H5GGCachedModules 的 2 秒 TTL 自动失效；切进程时调用本函数无副作用
}

static NSDictionary* H5GGModuleForAddr(uint64_t addr)
{
    for (NSDictionary* m in H5GGCachedModules()) {
        uint64_t s = H5GGParseAddr([m[@"start"] description]);
        uint64_t e = H5GGParseAddr([m[@"end"] description]);
        if (addr >= s && addr < e) {
            NSString* full = [m[@"name"] description] ?: @"?";
            return @{ @"name": full.lastPathComponent ?: full,
                      @"offset": [NSString stringWithFormat:@"0x%llX", addr - s] };
        }
    }
    return nil;
}

static void H5GGShowHexDump(NSString* title, NSString* text);

// ---------------------------------------------------------------------------
// 1. 地址行
// ---------------------------------------------------------------------------
@interface H5GGAddrCell : UITableViewCell
@property (nonatomic, strong) UIButton* check;
@property (nonatomic, strong) UILabel* title;
@property (nonatomic, strong) UILabel* sub;
@property (nonatomic, strong) UILabel* value;
@property (nonatomic, strong) UIButton* star;
@property (nonatomic, assign) BOOL twoLineSub;   // 内存页：副标题两行显示多类型数值
@property (nonatomic, copy) void (^onCheck)(void);
@property (nonatomic, copy) void (^onStar)(void);
- (void)setChecked:(BOOL)c;
- (void)setStarred:(BOOL)s;
- (void)setHighlightRow:(BOOL)h;
@end

@implementation H5GGAddrCell

- (instancetype)initWithStyle:(UITableViewCellStyle)style reuseIdentifier:(NSString*)reuseIdentifier
{
    if (self = [super initWithStyle:style reuseIdentifier:reuseIdentifier]) {
        self.backgroundColor = [UIColor clearColor];
        self.contentView.backgroundColor = [UIColor clearColor];
        self.selectionStyle = UITableViewCellSelectionStyleNone;

        _check = [UIButton buttonWithType:UIButtonTypeCustom];
        _check.layer.cornerRadius = 6;
        _check.layer.borderWidth = 1.0;
        _check.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.22].CGColor;
        _check.titleLabel.font = [H5GGTheme font:10 bold:YES];
        [_check setTitle:@"✓" forState:UIControlStateNormal];
        [_check setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
        [_check addTarget:self action:@selector(checkTap) forControlEvents:UIControlEventTouchUpInside];
        [self.contentView addSubview:_check];

        _title = H5GGMonoLbl(@"", 10.5, YES, [H5GGTheme text]);
        _title.lineBreakMode = NSLineBreakByTruncatingMiddle;
        [self.contentView addSubview:_title];

        _sub = H5GGLbl(@"", 8.5, NO, [H5GGTheme text2]);
        _sub.lineBreakMode = NSLineBreakByTruncatingTail;
        [self.contentView addSubview:_sub];

        _value = H5GGMonoLbl(@"", 10.5, YES, [H5GGTheme accent2]);
        _value.textAlignment = NSTextAlignmentRight;
        _value.adjustsFontSizeToFitWidth = YES;
        _value.minimumScaleFactor = 0.6;
        [self.contentView addSubview:_value];

        _star = [UIButton buttonWithType:UIButtonTypeCustom];
        [_star addTarget:self action:@selector(starTap) forControlEvents:UIControlEventTouchUpInside];
        [self.contentView addSubview:_star];

        _sub.numberOfLines = 1;
        _check.hidden = YES;   // 默认不显示勾选框（搜索结果页开启）
    }
    return self;
}

- (void)checkTap { if (self.onCheck) self.onCheck(); }
- (void)starTap { if (self.onStar) self.onStar(); }

- (void)setChecked:(BOOL)c
{
    self.check.selected = c;
    self.check.backgroundColor = c ? [H5GGTheme accent] : [UIColor colorWithWhite:1.0 alpha:0.04];
    self.check.layer.borderColor = (c ? [H5GGTheme accent2] : [UIColor colorWithWhite:1.0 alpha:0.22]).CGColor;
    [self.check setTitle:(c ? @"✓" : @"") forState:UIControlStateNormal];
}

- (void)setStarred:(BOOL)s
{
    self.star.selected = s;
    UIImage* img = nil;
    if (@available(iOS 13.0, *))
        img = [UIImage systemImageNamed:(s ? @"star.fill" : @"star")];
    if (img) {
        [self.star setImage:[img imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate] forState:UIControlStateNormal];
        [self.star setTitle:nil forState:UIControlStateNormal];
    } else {
        [self.star setTitle:(s ? @"★" : @"☆") forState:UIControlStateNormal];
        [self.star setTitleColor:(s ? [H5GGTheme warn] : [H5GGTheme text2]) forState:UIControlStateNormal];
        self.star.titleLabel.font = [H5GGTheme font:13 bold:NO];
    }
    self.star.tintColor = s ? [H5GGTheme warn] : [[H5GGTheme text2] colorWithAlphaComponent:0.7];
}

- (void)setHighlightRow:(BOOL)h
{
    self.contentView.backgroundColor = h ? [[H5GGTheme warn] colorWithAlphaComponent:0.16] : [UIColor clearColor];
    self.contentView.layer.cornerRadius = 8;
    self.title.textColor = h ? [H5GGTheme warn] : [H5GGTheme text];
}

- (void)setTwoLineSub:(BOOL)twoLineSub
{
    _twoLineSub = twoLineSub;
    self.sub.numberOfLines = twoLineSub ? 2 : 1;
    self.sub.font = [H5GGTheme mono:(twoLineSub ? 9.0 : 9.5) bold:NO];
    [self setNeedsLayout];
}

- (void)layoutSubviews
{
    [super layoutSubviews];
    CGFloat w = self.contentView.bounds.size.width, h = self.contentView.bounds.size.height;
    CGFloat x = 4;
    if (!self.check.hidden) {
        self.check.frame = CGRectMake(5, (h - 22) / 2, 22, 22);
        x = 34;
    }
    CGFloat starW = 26;
    self.star.frame = CGRectMake(w - starW - 2, (h - 26) / 2, starW, 26);
    CGFloat valueW = MIN(112, w * 0.34);
    if (self.twoLineSub) {
        // 内存页布局：第一行 地址 + 主类型数值；第二行整宽显示多类型读数
        self.title.frame = CGRectMake(x, 2, w - x - starW - valueW - 10, 13);
        self.value.frame = CGRectMake(w - starW - valueW - 4, 2, valueW, 13);
        self.sub.frame = CGRectMake(x, 15, w - x - starW - 4, 22);
    } else {
        self.value.frame = CGRectMake(w - starW - valueW - 6, 4, valueW, 14);
        self.title.frame = CGRectMake(x, 3, w - x - starW - valueW - 12, 14);
        self.sub.frame = CGRectMake(x, 18, w - x - starW - 10, 12);
    }
}

@end

// ---------------------------------------------------------------------------
// 2. 长按动作面板（三处地址列表共用）
// ---------------------------------------------------------------------------
static void H5GGAddressActions(NSString* address, NSString* type, NSString* alias)
{
    if (!address.length) return;
    H5GGAddressBook* book = [H5GGAddressBook shared];
    BOOL fav = [book containsAddress:address];
    NSString* t = type.length ? type : @"I32";

    NSMutableArray* items = [NSMutableArray array];
    [items addObject:[H5GGActionItem title:@"转到内存地址"
                                  subtitle:@"在内存查看中定位并查看上下文"
                                      icon:@"scope"
                                   handler:^{
        if (gMemNav) [gMemNav jumpToMemoryAddress:address type:t];
    }]];
    [items addObject:[H5GGActionItem title:(fav ? @"取消收藏" : @"收藏地址")
                                  subtitle:(fav ? @"从收藏列表移除" : @"加入收藏，可起别名、按数值过滤")
                                      icon:(fav ? @"star.slash" : @"star.fill")
                                   handler:^{
        if (fav) {
            [book removeAddress:address];
            [H5GGNativeToast show:@"已取消收藏"];
            [[NSNotificationCenter defaultCenter] postNotificationName:@"H5GGFavoritesChanged" object:nil];
        } else {
            [H5GGAlert prompt:@"给这个地址起个别名（可留空）" title:@"收藏地址" defaultText:alias ?: @""
                  completion:^(NSString* text) {
                if (text == nil) return;
                [book addAddress:address type:t alias:text];
                [H5GGNativeToast show:@"已收藏"];
                [[NSNotificationCenter defaultCenter] postNotificationName:@"H5GGFavoritesChanged" object:nil];
            }];
        }
    }]];
    [items addObject:[H5GGActionItem title:@"反向搜索指针链"
                                  subtitle:@"回溯谁指向这个地址，找到静态基址"
                                      icon:@"point.topleft.down.to.point.bottomright.curvepath"
                                   handler:^{
        if (gMemNav) [gMemNav openPointerScan:address type:t];
    }]];
    [items addObject:[H5GGActionItem title:@"写入新数值"
                                  subtitle:[NSString stringWithFormat:@"按 %@ 类型写入", t]
                                      icon:@"square.and.pencil"
                                   handler:^{
        [H5GGAlert prompt:[NSString stringWithFormat:@"%@\n类型 %@", address, t] title:@"写入数值" defaultText:@""
              completion:^(NSString* text) {
            if (!text.length) return;
            BOOL ok = [h5gg setValue:address param2:text param3:t];
            [H5GGNativeToast show:ok ? @"写入成功" : @"写入失败（地址失效或类型不匹配）"];
        }];
    }]];
    [items addObject:[H5GGActionItem title:@"复制地址"
                                  subtitle:address
                                      icon:@"doc.on.doc"
                                   handler:^{
        UIPasteboard.generalPasteboard.string = address;
        [H5GGNativeToast show:@"地址已复制"];
    }]];
    if (fav) {
        [items addObject:[H5GGActionItem title:@"修改别名"
                                      subtitle:alias.length ? alias : @"未命名"
                                          icon:@"tag"
                                       handler:^{
            [H5GGAlert prompt:@"新的别名" title:@"修改别名" defaultText:alias ?: @""
                  completion:^(NSString* text) {
                if (text == nil) return;
                [book renameAddress:address alias:text];
                [[NSNotificationCenter defaultCenter] postNotificationName:@"H5GGFavoritesChanged" object:nil];
            }];
        }]];
        [items addObject:[H5GGActionItem title:@"删除收藏" subtitle:@"从收藏列表移除" icon:@"trash" destructive:YES
                                       handler:^{
            [book removeAddress:address];
            [[NSNotificationCenter defaultCenter] postNotificationName:@"H5GGFavoritesChanged" object:nil];
        }]];
    }

    [H5GGActionSheet showTitle:[NSString stringWithFormat:@"%@", address] items:items];
}

// ---------------------------------------------------------------------------
// 3. 内存查看
// ---------------------------------------------------------------------------
@interface H5GGMemoryVC : H5GGPageVC <UITableViewDataSource, UITableViewDelegate, UITextFieldDelegate>
@property (nonatomic, strong) UITextField* addrField;
@property (nonatomic, strong) UITableView* table;
@property (nonatomic, strong) NSMutableArray<H5GGChip*>* typeChips;
@property (nonatomic, strong) NSMutableArray<H5GGChip*>* stepChips;
@property (nonatomic, strong) UILabel* infoLabel;
@property (nonatomic, copy) NSString* type;                       // 主类型（决定步进/对齐）
@property (nonatomic, assign) uint64_t base;
@property (nonatomic, assign) int step;
@property (nonatomic, strong) NSMutableArray<NSString*>* selectedTypes;  // [v12] 多选类型（含主类型）
@property (nonatomic, strong) NSDictionary* valuesByType;         // type -> rowCount 行数值
@property (nonatomic, strong) NSArray* primaryValues;
@property (nonatomic, strong) NSTimer* liveTimer;
// [v15] 不再只显示基准地址附近几十行；可见行数可分页扩展，查看范围无限制。
@property (nonatomic, assign) NSInteger rowCount;
@property (nonatomic, assign) NSInteger beforeRows;                // 基准地址之前显示的行数
@end

@implementation H5GGMemoryVC

- (void)buildContent
{
    self.scroll.hidden = YES;
    self.type = @"I32";
    self.step = 4;
    self.base = 0;
    // [v15] 默认 512 行（基准前后各 256），可分页继续扩展；彻底去掉"仅几十个地址"限制
    self.rowCount = 512;
    self.beforeRows = 256;
    self.typeChips = [NSMutableArray array];
    self.stepChips = [NSMutableArray array];
    // [v14] 默认只显示 I32。用户点选其它类型时叠加显示，取消 I32 后不再强制保留，
    // 彻底去掉"选了别的类型还必须看 I32"的行为。
    self.selectedTypes = [NSMutableArray arrayWithObject:@"I32"];
    self.valuesByType = @{};

    self.addrField = H5GGFld(@"跳转到地址，如 0x1023BFFC", 30);
    self.addrField.delegate = self;
    self.addrField.returnKeyType = UIReturnKeyGo;
    self.addrField.tag = 1;
    [self.view addSubview:self.addrField];

    UIButton* go = H5GGBtn(@"跳转", [H5GGTheme accent], 30);
    go.tag = 2;
    [go addTarget:self action:@selector(doJump) forControlEvents:UIControlEventTouchUpInside];
    [self.view addSubview:go];

    UIButton* refresh = H5GGBtn(@"↻", [H5GGTheme card2], 30);
    refresh.tag = 3;
    refresh.titleLabel.font = [H5GGTheme font:15 bold:YES];
    [refresh addTarget:self action:@selector(refresh) forControlEvents:UIControlEventTouchUpInside];
    [self.view addSubview:refresh];

    UIButton* hex = H5GGBtn(@"Hex", [H5GGTheme card2], 30);
    hex.tag = 4;
    [hex addTarget:self action:@selector(showHex) forControlEvents:UIControlEventTouchUpInside];
    [self.view addSubview:hex];

    // 类型 chips：点 = 勾选/取消叠加；长按 = 设为主类型
    NSArray* types = H5GGAllTypes();
    for (NSInteger i = 0; i < (NSInteger)types.count; i++) {
        H5GGChip* c = H5GGMakeChip(types[i], 24);
        c.tag = 100 + i;
        [c addTarget:self action:@selector(typeTap:) forControlEvents:UIControlEventTouchUpInside];
        UILongPressGestureRecognizer* lp = [[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(typeLongPress:)];
        lp.minimumPressDuration = 0.45;
        [c addGestureRecognizer:lp];
        [self.view addSubview:c];
        [self.typeChips addObject:c];
    }

    NSArray* steps = @[@"±1", @"±2", @"±4", @"±8"];
    for (NSInteger i = 0; i < (NSInteger)steps.count; i++) {
        H5GGChip* c = H5GGMakeChip(steps[i], 24);
        c.tag = 200 + i;
        [c addTarget:self action:@selector(stepTap:) forControlEvents:UIControlEventTouchUpInside];
        [self.view addSubview:c];
        [self.stepChips addObject:c];
    }

    self.infoLabel = H5GGMonoLbl(@"", 9, NO, [H5GGTheme text2]);
    self.infoLabel.numberOfLines = 2;
    self.infoLabel.adjustsFontSizeToFitWidth = YES;
    self.infoLabel.minimumScaleFactor = 0.7;
    self.infoLabel.tag = 5;
    [self.view addSubview:self.infoLabel];

    self.table = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStylePlain];
    self.table.dataSource = self;
    self.table.delegate = self;
    self.table.backgroundColor = [UIColor clearColor];
    self.table.separatorStyle = UITableViewCellSeparatorStyleNone;
    self.table.rowHeight = 42;                 // [v14] 紧凑：多类型读数两行
    self.table.keyboardDismissMode = UIScrollViewKeyboardDismissModeOnDrag;
    self.table.showsVerticalScrollIndicator = NO;
    [self.view addSubview:self.table];

    UILongPressGestureRecognizer* lp = [[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(longPress:)];
    lp.minimumPressDuration = 0.42;
    [self.table addGestureRecognizer:lp];

    [self syncChips];

    // [v15] 实时刷新：停在内存页时每秒重读当前行（默认 512，滚动可增至数千），
    // 拖动/惯性滚动时暂停避免打断手势。readRows 是单次批量调用，开销可控。
    __weak H5GGMemoryVC* ws = self;
    self.liveTimer = [NSTimer timerWithTimeInterval:1.0 repeats:YES block:^(NSTimer* t) {
        H5GGMemoryVC* ss = ws;
        if (!ss || !ss.view.window || ss.view.hidden) return;
        if (ss.table.isDragging || ss.table.isDecelerating) return;
        [ss reloadValues];
        [ss.table reloadData];
    }];
    [[NSRunLoop mainRunLoop] addTimer:self.liveTimer forMode:NSRunLoopCommonModes];
}

- (void)viewDidLoad
{
    [super viewDidLoad];
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(onFavChanged) name:@"H5GGFavoritesChanged" object:nil];
}

- (void)dealloc
{
    [self.liveTimer invalidate];
    [[NSNotificationCenter defaultCenter] removeObserver:self];
}

- (void)onFavChanged { [self.table reloadData]; }

#pragma mark - 类型多选

- (void)syncChips
{
    NSArray* types = H5GGAllTypes();
    for (NSInteger i = 0; i < (NSInteger)self.typeChips.count; i++) {
        NSString* t = types[i];
        H5GGChip* c = self.typeChips[i];
        BOOL on = [self.selectedTypes containsObject:t];
        c.on = on;
        if (on && [t isEqualToString:self.type]) {
            // 主类型：加一圈青色描边，和"仅叠加"的类型区分开
            c.layer.borderWidth = 2.0;
            c.layer.borderColor = [H5GGTheme accent2].CGColor;
        }
    }
    NSArray* steps = @[@1, @2, @4, @8];
    for (NSInteger i = 0; i < (NSInteger)self.stepChips.count; i++)
        self.stepChips[i].on = ([steps[i] intValue] == self.step);
}

- (void)typeTap:(H5GGChip*)c
{
    NSArray* types = H5GGAllTypes();
    NSInteger i = c.tag - 100;
    if (i < 0 || i >= (NSInteger)types.count) return;
    NSString* t = types[i];

    if ([t isEqualToString:@"HEX"]) {
        [H5GGNativeToast show:@"HEX 请用右上角「Hex」按钮查看"];
        return;
    }
    if ([self.selectedTypes containsObject:t]) {
        // [v14] 主类型也可取消：只要还剩至少一种类型即可。
        if (self.selectedTypes.count <= 1) { [H5GGNativeToast show:@"至少保留一种类型"]; return; }
        [self.selectedTypes removeObject:t];
        // 取消的是主类型 -> 把剩下的第一种提升为主类型（步进随之更新）
        if ([t isEqualToString:self.type]) {
            NSString* nxt = self.selectedTypes.firstObject;
            self.type = nxt ?: @"I32";
            [self applyStepForType:self.type];
        }
    } else {
        if (self.selectedTypes.count >= 4) { [H5GGNativeToast show:@"最多同时显示 4 种类型"]; return; }
        [self.selectedTypes addObject:t];
    }
    [self syncChips];
    [self refresh];
}

// [v14] 按类型选择对齐步进：整数按字节宽，浮点按 4/8
- (void)applyStepForType:(NSString*)t
{
    if ([t hasPrefix:@"I8"] || [t hasPrefix:@"U8"]) self.step = 1;
    else if ([t hasPrefix:@"I16"] || [t hasPrefix:@"U16"]) self.step = 2;
    else if ([t hasPrefix:@"I64"] || [t hasPrefix:@"U64"] || [t hasPrefix:@"F64"]) self.step = 8;
    else self.step = 4;
}

// 长按 = 设为主类型（步进/对齐按它计算）
- (void)typeLongPress:(UILongPressGestureRecognizer*)g
{
    if (g.state != UIGestureRecognizerStateBegan) return;
    NSArray* types = H5GGAllTypes();
    NSInteger i = g.view.tag - 100;
    if (i < 0 || i >= (NSInteger)types.count) return;
    NSString* t = types[i];
    if ([t isEqualToString:@"HEX"]) return;

    [self.selectedTypes removeObject:t];
    [self.selectedTypes insertObject:t atIndex:0];
    self.type = t;
    [self applyStepForType:t];
    [self syncChips];
    [self refresh];
    [H5GGNativeToast show:[NSString stringWithFormat:@"主类型 → %@，步进 %d", H5GGTypeDisplay(t), self.step]];
}

- (void)stepTap:(H5GGChip*)c
{
    NSArray* steps = @[@1, @2, @4, @8];
    NSInteger i = c.tag - 200;
    if (i < 0 || i >= (NSInteger)steps.count) return;
    self.step = [steps[i] intValue];
    [self syncChips];
    [self refresh];
}

#pragma mark - 地址

- (void)doJump
{
    uint64_t a = H5GGParseAddr(self.addrField.text);
    if (!a) { [H5GGNativeToast show:@"地址格式错误"]; return; }
    self.base = a;
    [self.addrField resignFirstResponder];
    [self refresh];
    [self scrollToBaseAnimated:YES];   // [v15.2] 跳转后滚动到基准高亮行
}

// [v15.2] 跳转/跨页跳转后，把基准行滚到可视中部并闪烁高亮，避免"跳了却看不到"
- (void)scrollToBaseAnimated:(BOOL)animated
{
    NSInteger row = self.beforeRows;
    if (row >= self.rowCount) row = self.rowCount / 2;
    NSIndexPath* ip = [NSIndexPath indexPathForRow:row inSection:0];
    [self.table scrollToRowAtIndexPath:ip atScrollPosition:UITableViewScrollPositionMiddle animated:animated];
    __weak H5GGMemoryVC* ws = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.35 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        H5GGMemoryVC* ss = ws; if (!ss) return;
        [UIView animateWithDuration:0.25 animations:^{
            ss.table.alpha = 0.55;
        } completion:^(BOOL f){
            [UIView animateWithDuration:0.25 animations:^{ ss.table.alpha = 1.0; }];
        }];
    });
}

- (BOOL)textFieldShouldReturn:(UITextField*)tf { [self doJump]; return YES; }

- (uint64_t)addressAtRow:(NSInteger)row
{
    // [v15] 基准位于第 beforeRows 行，向前向后都可查看，范围随 rowCount 增长
    int64_t start = (int64_t)self.base - (int64_t)self.beforeRows * (int64_t)self.step;
    int64_t a = start + (int64_t)row * (int64_t)self.step;
    if (a < 0) a = 0;
    return (uint64_t)a;
}

- (NSInteger)tableView:(UITableView*)tv numberOfRowsInSection:(NSInteger)s { return self.rowCount; }

// [v15] 滚动到底部自动加载更多地址（每次 +512 行），查看范围无上限
- (void)tableView:(UITableView*)tv willDisplayCell:(UITableViewCell*)cell forRowAtIndexPath:(NSIndexPath*)ip
{
    if (ip.row == self.rowCount - 1 && self.rowCount < 20000) {
        self.rowCount += 512;
        [self reloadValues];
        [tv reloadData];
    }
}

- (UITableViewCell*)tableView:(UITableView*)tv cellForRowAtIndexPath:(NSIndexPath*)ip
{
    static NSString* cid = @"mem";
    H5GGAddrCell* cell = [tv dequeueReusableCellWithIdentifier:cid];
    if (!cell) cell = [[H5GGAddrCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:cid];
    cell.check.hidden = YES;
    cell.twoLineSub = YES;

    uint64_t addr = [self addressAtRow:ip.row];
    int64_t delta = (int64_t)addr - (int64_t)self.base;
    BOOL isBase = (delta == 0);

    NSString* primary = (ip.row < (NSInteger)self.primaryValues.count) ? self.primaryValues[ip.row] : @"";
    cell.value.font = [H5GGTheme mono:([self.type isEqualToString:@"STR"] ? 9.5 : 10.5) bold:YES];
    cell.value.text = primary.length ? primary : @"--";
    cell.title.text = [NSString stringWithFormat:@"%@%@", H5GGShortAddr(addr),
                       isBase ? @"  ◀ 基准" : @""];

    NSDictionary* mod = H5GGModuleForAddr(addr);
    NSString* offs = delta == 0 ? @"±0" : [NSString stringWithFormat:@"%@%lld", delta > 0 ? @"+" : @"", (long long)delta];
    NSMutableString* line1 = [NSMutableString stringWithString:offs];
    if (mod) [line1 appendFormat:@"  ·  %@+%@", mod[@"name"], mod[@"offset"]];

    // 多类型读数：同一地址的每一种已选类型各占一段
    NSMutableString* line2 = [NSMutableString string];
    for (NSString* t in self.selectedTypes) {
        NSArray* vals = self.valuesByType[t];
        NSString* v = (ip.row < (NSInteger)vals.count) ? vals[ip.row] : @"";
        if (line2.length) [line2 appendString:@"   "];
        [line2 appendFormat:@"%@ %@", H5GGTypeDisplay(t), v.length ? v : @"-"];
    }

    cell.sub.text = line2.length ? [NSString stringWithFormat:@"%@\n%@", line1, line2] : line1;
    [cell setHighlightRow:isBase];
    [cell setStarred:[[H5GGAddressBook shared] containsAddress:H5GGAddrStr(addr)]];

    __weak H5GGMemoryVC* ws = self;
    cell.onStar = ^{
        H5GGMemoryVC* ss = ws; if (!ss) return;
        NSString* a = H5GGAddrStr(addr);
        H5GGAddressBook* book = [H5GGAddressBook shared];
        if ([book containsAddress:a]) {
            [book removeAddress:a];
            [H5GGNativeToast show:@"已取消收藏"];
        } else {
            [book addAddress:a type:ss.type alias:@""];
            [H5GGNativeToast show:@"已收藏"];
        }
        [ss.table reloadData];
        [[NSNotificationCenter defaultCenter] postNotificationName:@"H5GGFavoritesChanged" object:nil];
    };
    cell.onCheck = nil;
    return cell;
}

// [v15] 点击地址 = 弹出"修改该地址数值"（支持所有类型），而不再是跳转到该地址。
// 选类型 → 输入数值 → 写入。类型列表覆盖引擎支持的全部类型。
- (void)tableView:(UITableView*)tv didSelectRowAtIndexPath:(NSIndexPath*)ip
{
    [tv deselectRowAtIndexPath:ip animated:NO];
    uint64_t a = [self addressAtRow:ip.row];
    NSString* addr = H5GGAddrStr(a);

    NSMutableArray* items = [NSMutableArray array];
    for (NSString* t in H5GGAllTypes()) {
        NSArray* vals = self.valuesByType[t];
        NSString* cur = (vals.count > (NSUInteger)ip.row) ? vals[ip.row] : @"";
        NSString* sub = cur.length ? [NSString stringWithFormat:@"当前 %@", cur] : @"点击按此类型写入";
        [items addObject:[H5GGActionItem title:t subtitle:sub icon:@"square.and.pencil" handler:^{
            [H5GGAlert prompt:[NSString stringWithFormat:@"%@\n按 %@ 写入新数值", addr, t]
                        title:[NSString stringWithFormat:@"修改 %@", t]
                  defaultText:cur completion:^(NSString* text) {
                if (!text || !text.length) return;
                BOOL ok = [h5gg setValue:addr param2:text param3:t];
                [H5GGNativeToast show:ok ? @"写入成功" : @"写入失败（地址失效或类型不匹配）"];
                if (ok) [self refresh];
            }];
        }]];
    }
    [H5GGActionSheet showTitle:[NSString stringWithFormat:@"修改数值 · %@", addr] items:items];
}

- (void)longPress:(UILongPressGestureRecognizer*)g
{
    if (g.state != UIGestureRecognizerStateBegan) return;
    CGPoint p = [g locationInView:self.table];
    NSIndexPath* ip = [self.table indexPathForRowAtPoint:p];
    if (!ip) return;
    uint64_t a = [self addressAtRow:ip.row];
    H5GGAddressActions(H5GGAddrStr(a), self.type, nil);
}

- (void)showHex
{
    NSString* dump = [h5gg hexDump:H5GGAddrStr(self.base) length:256];
    H5GGShowHexDump([NSString stringWithFormat:@"Hex · %@", H5GGAddrStr(self.base)], dump);
}

- (void)jumpToAddress:(NSString*)address type:(NSString*)type
{
    uint64_t a = H5GGParseAddr(address);
    if (!a) return;
    self.base = a;
    self.addrField.text = H5GGAddrStr(a);
    if (type.length) {
        NSString* t = [type isEqualToString:@"STR"] ? @"STR" : type;
        [self.selectedTypes removeObject:t];
        [self.selectedTypes insertObject:t atIndex:0];
        self.type = t;
    }
    [self syncChips];
    [self refresh];
    [self scrollToBaseAnimated:YES];   // [v15.2] 跨页跳转后同样滚动到高亮行
}

- (void)reloadValues
{
    if (!h5gg) return;
    // [v15] 按当前可见行数读取，不再写死 22；分批上限由 rowCount 控制（默认 512）
    NSInteger n = self.rowCount;
    NSMutableArray* addrs = [NSMutableArray arrayWithCapacity:n];
    for (NSInteger i = 0; i < n; i++) [addrs addObject:H5GGAddrStr([self addressAtRow:i])];

    NSMutableDictionary* vals = [NSMutableDictionary dictionary];
    for (NSString* t in self.selectedTypes) {
        vals[t] = [h5gg readRows:addrs type:t] ?: @[];
    }
    // [v14] 只读用户勾选的类型，不再偷偷补回主类型 I32。
    self.valuesByType = vals;
    self.primaryValues = vals[self.type] ?: @[];
}

- (void)refresh
{
    if (!self.base && h5gg) {
        NSArray* mods = [h5gg getModuleList];
        if (mods.count) self.base = H5GGParseAddr(mods[0][@"start"]);
        if (!self.base) self.base = 0x100000000ULL;
        self.addrField.text = H5GGAddrStr(self.base);
    }
    [self reloadValues];

    uint64_t base = self.base;
    NSDictionary* mod = H5GGModuleForAddr(base);
    NSMutableArray* names = [NSMutableArray array];
    for (NSString* t in self.selectedTypes) [names addObject:H5GGTypeDisplay(t)];
    self.infoLabel.text = [NSString stringWithFormat:@"%@%@  ·  步进 %d  ·  实时\n%@",
                           H5GGAddrStr(base),
                           mod ? [NSString stringWithFormat:@"  %@+%@", mod[@"name"], mod[@"offset"]] : @"",
                           self.step,
                           [names componentsJoinedByString:@" / "]];
    [self.table reloadData];
}

- (void)layoutContent
{
    CGFloat w = self.view.bounds.size.width, h = self.view.bounds.size.height, pad = 6;
    CGFloat y = 4;
    CGFloat goW = 46, refW = 34, hexW = 42;
    self.addrField.frame = CGRectMake(pad, y, w - 2 * pad - goW - refW - hexW - 12, 30);
    UIView* go = [self.view viewWithTag:2];
    go.frame = CGRectMake(w - pad - goW - refW - hexW - 6, y, goW, 30);
    UIView* ref = [self.view viewWithTag:3];
    ref.frame = CGRectMake(w - pad - refW - hexW - 2, y, refW, 30);
    UIView* hx = [self.view viewWithTag:4];
    hx.frame = CGRectMake(w - pad - hexW, y, hexW, 30);
    y += 34;

    // 类型 6 列 × 2 行
    CGFloat gap = 4;
    CGFloat cw = (w - 2 * pad - gap * 5) / 6.0;
    for (NSInteger i = 0; i < (NSInteger)self.typeChips.count; i++) {
        NSInteger r = i / 6, c = i % 6;
        self.typeChips[i].frame = CGRectMake(pad + c * (cw + gap), y + r * 28, cw, 24);
    }
    y += 56;

    // 步进 4 个
    CGFloat sw = (w - 2 * pad - gap * 3) / 4.0;
    for (NSInteger i = 0; i < (NSInteger)self.stepChips.count; i++) {
        self.stepChips[i].frame = CGRectMake(pad + i * (sw + gap), y, sw, 24);
    }
    y += 27;

    self.infoLabel.frame = CGRectMake(pad + 2, y, w - 2 * pad - 4, 26);
    y += 28;

    CGFloat reserve = H5GGTabReserve(self.view.bounds.size);
    self.table.frame = CGRectMake(pad, y, w - 2 * pad, MAX(60, h - y - reserve));
}

@end

// ---------------------------------------------------------------------------
// 4. Hex 视图
// ---------------------------------------------------------------------------
@interface H5GGHexView : UIView
@property (nonatomic, strong) UIView* card;
@property (nonatomic, strong) UITextView* textView;
@property (nonatomic, strong) UILabel* titleLabel;
- (instancetype)initWithTitle:(NSString*)title text:(NSString*)text;
- (void)show;
@end

@implementation H5GGHexView

- (instancetype)initWithTitle:(NSString*)title text:(NSString*)text
{
    if (self = [super initWithFrame:CGRectZero]) {
        self.backgroundColor = [UIColor colorWithWhite:0.0 alpha:0.001];
        UIView* dim = [[UIView alloc] init];
        dim.backgroundColor = [UIColor colorWithWhite:0 alpha:0.5];
        dim.tag = 900;
        [self addSubview:dim];
        UITapGestureRecognizer* tap = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(close)];
        [self addGestureRecognizer:tap];

        UIView* card = [[UIView alloc] init];
        card.backgroundColor = [H5GGTheme card2];
        card.layer.cornerRadius = 14;
        card.layer.masksToBounds = YES;
        card.layer.borderWidth = 0.8;
        card.layer.borderColor = [UIColor colorWithWhite:1 alpha:0.18].CGColor;
        card.tag = 901;
        [self addSubview:card];
        self.card = card;

        self.titleLabel = H5GGMonoLbl(title, 11.5, YES, [H5GGTheme accent2]);
        self.titleLabel.tag = 902;
        [card addSubview:self.titleLabel];

        UIButton* close = H5GGBtn(@"关闭", [H5GGTheme card], 26);
        close.tag = 903;
        [close addTarget:self action:@selector(close) forControlEvents:UIControlEventTouchUpInside];
        [card addSubview:close];

        self.textView = [[UITextView alloc] init];
        self.textView.backgroundColor = [UIColor colorWithWhite:0 alpha:0.35];
        self.textView.textColor = [H5GGTheme text];
        self.textView.font = [H5GGTheme mono:10 bold:NO];
        self.textView.editable = NO;
        self.textView.text = text.length ? text : @"读取失败";
        self.textView.layer.cornerRadius = 8;
        self.textView.textContainerInset = UIEdgeInsetsMake(8, 8, 8, 8);
        self.textView.tag = 904;
        [card addSubview:self.textView];
    }
    return self;
}

- (void)show
{
    H5GGOnMain(^{
        UIWindow* host = H5GGAlertHostWindow();
        if (!host) return;
        [host addSubview:self];
        [host bringSubviewToFront:self];
        self.frame = host.bounds;
        [self layoutInBounds:host.bounds];
    });
}

- (void)layoutInBounds:(CGRect)b
{
    self.frame = b;
    [self viewWithTag:900].frame = self.bounds;
    BOOL land = b.size.width > b.size.height;
    CGFloat w = land ? b.size.width * 0.7 : b.size.width - 20;
    CGFloat h = land ? b.size.height - 24 : b.size.height * 0.62;
    self.card.frame = CGRectMake((b.size.width - w) / 2, (b.size.height - h) / 2, w, h);
    self.titleLabel.frame = CGRectMake(12, 10, w - 90, 18);
    UIView* close = [self.card viewWithTag:903];
    close.frame = CGRectMake(w - 66, 7, 56, 25);
    self.textView.frame = CGRectMake(8, 36, w - 16, h - 44);
}

- (void)close
{
    [UIView animateWithDuration:0.15 animations:^{ self.alpha = 0; }
                     completion:^(BOOL f){ [self removeFromSuperview]; }];
}

@end

static void H5GGShowHexDump(NSString* title, NSString* text)
{
    H5GGHexView* v = [[H5GGHexView alloc] initWithTitle:title text:text];
    [v show];
}

// ---------------------------------------------------------------------------
// 5. 收藏地址
// ---------------------------------------------------------------------------
@interface H5GGFavoritesVC : H5GGPageVC <UITableViewDataSource, UITableViewDelegate, UITextFieldDelegate>
@property (nonatomic, strong) UITextField* filterField;
@property (nonatomic, strong) UITableView* table;
@property (nonatomic, strong) UILabel* countLabel;
@property (nonatomic, strong) NSArray<H5GGFavoriteItem*>* list;
@property (nonatomic, strong) NSMutableDictionary<NSString*, NSString*>* valueCache;
@property (nonatomic, assign) BOOL loadingValues;
@end

@implementation H5GGFavoritesVC

- (void)buildContent
{
    self.scroll.hidden = YES;
    self.list = @[];
    self.valueCache = [NSMutableDictionary dictionary];

    self.filterField = H5GGFld(@"按别名 / 地址 / 数值过滤", 28);
    self.filterField.delegate = self;
    self.filterField.returnKeyType = UIReturnKeyDone;
    self.filterField.tag = 1;
    [self.filterField addTarget:self action:@selector(filterChanged) forControlEvents:UIControlEventEditingChanged];
    [self.view addSubview:self.filterField];

    UIButton* ref = H5GGBtn(@"刷新数值", [H5GGTheme accent], 28);
    ref.tag = 2;
    [ref addTarget:self action:@selector(refreshValues) forControlEvents:UIControlEventTouchUpInside];
    [self.view addSubview:ref];

    self.countLabel = H5GGLbl(@"", 9.5, NO, [H5GGTheme text2]);
    self.countLabel.tag = 3;
    [self.view addSubview:self.countLabel];

    self.table = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStylePlain];
    self.table.dataSource = self;
    self.table.delegate = self;
    self.table.backgroundColor = [UIColor clearColor];
    self.table.separatorStyle = UITableViewCellSeparatorStyleNone;
    self.table.rowHeight = 38;
    self.table.showsVerticalScrollIndicator = NO;
    self.table.keyboardDismissMode = UIScrollViewKeyboardDismissModeOnDrag;
    [self.view addSubview:self.table];

    UILongPressGestureRecognizer* lp = [[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(longPress:)];
    lp.minimumPressDuration = 0.42;
    [self.table addGestureRecognizer:lp];

    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(refresh) name:@"H5GGFavoritesChanged" object:nil];
}

- (void)dealloc { [[NSNotificationCenter defaultCenter] removeObserver:self]; }

- (void)filterChanged { [self refresh]; }
- (BOOL)textFieldShouldReturn:(UITextField*)tf { [tf resignFirstResponder]; return YES; }

- (void)refreshValues
{
    if (self.loadingValues) return;
    self.loadingValues = YES;
    [self.valueCache removeAllObjects];
    // 按类型分组批量读取，最多 11 次桥接
    NSMutableDictionary* groups = [NSMutableDictionary dictionary];
    for (H5GGFavoriteItem* it in [H5GGAddressBook shared].items) {
        NSMutableArray* arr = groups[it.type ?: @"I32"];
        if (!arr) { arr = [NSMutableArray array]; groups[it.type ?: @"I32"] = arr; }
        [arr addObject:it.address];
    }
    for (NSString* type in groups) {
        NSArray* addrs = groups[type];
        NSArray* vals = [h5gg readRows:addrs type:type] ?: @[];
        for (NSInteger i = 0; i < (NSInteger)addrs.count && i < (NSInteger)vals.count; i++) {
            self.valueCache[[addrs[i] uppercaseString]] = vals[i];
        }
    }
    self.loadingValues = NO;
    [self applyFilter];
}

- (void)applyFilter
{
    for (H5GGFavoriteItem* it in [H5GGAddressBook shared].items) {
        NSString* v = self.valueCache[[it.address uppercaseString]];
        if (v) it.lastValue = v;
    }
    self.list = [[H5GGAddressBook shared] filteredBy:self.filterField.text ?: @""];
    self.countLabel.text = [NSString stringWithFormat:@"共 %lu 条 · 长按可跳转 / 改名 / 指针链",
                            (unsigned long)self.list.count];
    [self.table reloadData];
}

- (void)refresh
{
    [self applyFilter];
    if (!self.valueCache.count && [H5GGAddressBook shared].items.count > 0 && !self.loadingValues)
        [self refreshValues];
}

- (NSInteger)tableView:(UITableView*)tv numberOfRowsInSection:(NSInteger)s { return (NSInteger)self.list.count; }

- (UITableViewCell*)tableView:(UITableView*)tv cellForRowAtIndexPath:(NSIndexPath*)ip
{
    static NSString* cid = @"fav";
    H5GGAddrCell* cell = [tv dequeueReusableCellWithIdentifier:cid];
    if (!cell) cell = [[H5GGAddrCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:cid];
    H5GGFavoriteItem* it = self.list[ip.row];
    cell.check.hidden = YES;
    cell.title.text = it.alias.length ? it.alias : it.address;
    cell.title.textColor = [H5GGTheme text];

    NSDictionary* mod = H5GGModuleForAddr(H5GGParseAddr(it.address));
    NSString* val = self.valueCache[[it.address uppercaseString]] ?: it.lastValue;
    cell.sub.text = [NSString stringWithFormat:@"%@  ·  %@%@", it.address, H5GGTypeDisplay(it.type ?: @"I32"),
                     mod ? [NSString stringWithFormat:@"  ·  %@+%@", mod[@"name"], mod[@"offset"]] : @""];
    cell.value.text = val.length ? val : @"--";
    [cell setStarred:YES];
    cell.onStar = ^{
        [[H5GGAddressBook shared] removeAddress:it.address];
        [H5GGNativeToast show:@"已取消收藏"];
        [[NSNotificationCenter defaultCenter] postNotificationName:@"H5GGFavoritesChanged" object:nil];
    };
    return cell;
}

- (void)tableView:(UITableView*)tv didSelectRowAtIndexPath:(NSIndexPath*)ip
{
    H5GGFavoriteItem* it = self.list[ip.row];
    if (gMemNav) [gMemNav jumpToMemoryAddress:it.address type:it.type];
}

- (void)longPress:(UILongPressGestureRecognizer*)g
{
    if (g.state != UIGestureRecognizerStateBegan) return;
    CGPoint p = [g locationInView:self.table];
    NSIndexPath* ip = [self.table indexPathForRowAtPoint:p];
    if (!ip) return;
    H5GGFavoriteItem* it = self.list[ip.row];
    H5GGAddressActions(it.address, it.type, it.alias);
}

- (void)layoutContent
{
    CGFloat w = self.view.bounds.size.width, h = self.view.bounds.size.height, pad = 6;
    CGFloat y = 4;
    CGFloat bw = 66;
    self.filterField.frame = CGRectMake(pad, y, w - 2 * pad - bw - 6, 28);
    UIView* ref = [self.view viewWithTag:2];
    ref.frame = CGRectMake(w - pad - bw, y, bw, 28);
    y += 32;
    self.countLabel.frame = CGRectMake(pad + 2, y, w - 2 * pad - 4, 12);
    y += 15;
    CGFloat reserve = H5GGTabReserve(self.view.bounds.size);
    self.table.frame = CGRectMake(pad, y, w - 2 * pad, MAX(60, h - y - reserve));
}

@end

// ---------------------------------------------------------------------------
// 6. 指针链反向搜索面板
// ---------------------------------------------------------------------------
@interface H5GGPointerPanel : UIView <UITableViewDataSource, UITableViewDelegate, UITextFieldDelegate>
@property (nonatomic, strong) UILabel* targetLabel;
@property (nonatomic, strong) UITextField* offsetField;
@property (nonatomic, strong) NSMutableArray<H5GGChip*>* depthChips;
@property (nonatomic, strong) NSMutableArray<H5GGChip*>* offsetChips;
@property (nonatomic, strong) UIButton* runBtn;
@property (nonatomic, strong) UIButton* closeBtn;
@property (nonatomic, strong) UILabel* statusLabel;
@property (nonatomic, strong) UIProgressView* progress;
@property (nonatomic, strong) UITableView* table;
@property (nonatomic, strong) NSArray* chains;
@property (nonatomic, copy) NSString* address;
@property (nonatomic, copy) NSString* type;
@property (nonatomic, assign) int depth;
@property (nonatomic, assign) BOOL running;
@property (nonatomic, copy) void (^onClose)(void);
@end

@implementation H5GGPointerPanel

- (instancetype)initWithFrame:(CGRect)frame
{
    if (self = [super initWithFrame:frame]) {
        self.backgroundColor = [UIColor clearColor];
        self.chains = @[];
        self.depth = 2;
        self.depthChips = [NSMutableArray array];
        self.offsetChips = [NSMutableArray array];

        UIView* card = [[UIView alloc] init];
        card.backgroundColor = [[H5GGTheme bg] colorWithAlphaComponent:0.94];
        card.layer.cornerRadius = 12;
        card.layer.masksToBounds = YES;
        card.layer.borderWidth = 0.8;
        card.layer.borderColor = [[H5GGTheme accent] colorWithAlphaComponent:0.45].CGColor;
        card.tag = 1;
        [self addSubview:card];

        self.targetLabel = H5GGMonoLbl(@"目标: -", 11, YES, [H5GGTheme accent2]);
        self.targetLabel.tag = 2;
        [card addSubview:self.targetLabel];

        self.closeBtn = H5GGBtn(@"✕", [H5GGTheme card2], 24);
        self.closeBtn.tag = 3;
        [self.closeBtn addTarget:self action:@selector(close) forControlEvents:UIControlEventTouchUpInside];
        [card addSubview:self.closeBtn];

        NSArray* depths = @[@"1", @"2", @"3", @"4"];
        for (NSInteger i = 0; i < 4; i++) {
            H5GGChip* c = H5GGMakeChip(depths[i], 24);
            c.tag = 300 + i;
            [c addTarget:self action:@selector(depthTap:) forControlEvents:UIControlEventTouchUpInside];
            [card addSubview:c];
            [self.depthChips addObject:c];
        }

        // [v17.5] 用户指定偏移档位：0x400 / 0x1000 / 0x2000 / 0x4000
        NSArray* offs = @[@"0x400", @"0x1000", @"0x2000", @"0x4000"];
        for (NSInteger i = 0; i < (NSInteger)offs.count; i++) {
            H5GGChip* c = H5GGMakeChip(offs[i], 24);
            c.tag = 400 + i;
            [c addTarget:self action:@selector(offsetTap:) forControlEvents:UIControlEventTouchUpInside];
            [card addSubview:c];
            [self.offsetChips addObject:c];
        }

        self.runBtn = H5GGBtn(@"开始扫描", [H5GGTheme accent], 28);
        self.runBtn.tag = 500;
        [self.runBtn addTarget:self action:@selector(run) forControlEvents:UIControlEventTouchUpInside];
        [card addSubview:self.runBtn];

        self.statusLabel = H5GGLbl(@"深度越大越耗时；只在可写内存中回溯指针。", 9.5, NO, [H5GGTheme text2]);
        self.statusLabel.numberOfLines = 2;
        self.statusLabel.tag = 501;
        [card addSubview:self.statusLabel];

        self.progress = [[UIProgressView alloc] initWithProgressViewStyle:UIProgressViewStyleBar];
        self.progress.progressTintColor = [H5GGTheme accent2];
        self.progress.trackTintColor = [UIColor colorWithWhite:1 alpha:0.08];
        self.progress.tag = 502;
        [card addSubview:self.progress];

        self.table = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStylePlain];
        self.table.dataSource = self;
        self.table.delegate = self;
        self.table.backgroundColor = [UIColor clearColor];
        self.table.separatorStyle = UITableViewCellSeparatorStyleNone;
        self.table.rowHeight = 42;
        self.table.showsVerticalScrollIndicator = NO;
        self.table.tag = 503;
        [card addSubview:self.table];

        UILongPressGestureRecognizer* lp = [[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(chainLongPress:)];
        lp.minimumPressDuration = 0.42;
        [self.table addGestureRecognizer:lp];

        [self syncChips];
    }
    return self;
}

- (void)syncChips
{
    for (NSInteger i = 0; i < (NSInteger)self.depthChips.count; i++)
        self.depthChips[i].on = ([self.depthChips[i].titleLabel.text intValue] == self.depth);
    NSString* def = @"0x400";
    for (H5GGChip* c in self.offsetChips)
        c.on = [c.titleLabel.text isEqualToString:def];
}

- (void)depthTap:(H5GGChip*)c
{
    self.depth = [c.titleLabel.text intValue];
    [self syncChips];
}

- (void)offsetTap:(H5GGChip*)c
{
    NSString* off = c.titleLabel.text;
    for (H5GGChip* x in self.offsetChips) x.on = (x == c);
    (void)off;
}

- (NSString*)selectedOffset
{
    for (H5GGChip* c in self.offsetChips) if (c.on) return c.titleLabel.text;
    return @"0x400";
}

- (void)configureForAddress:(NSString*)address type:(NSString*)type
{
    self.address = address;
    self.type = type ?: @"I32";
    self.targetLabel.text = [NSString stringWithFormat:@"目标 %@  ·  %@", address, self.type];
    self.chains = @[];
    self.statusLabel.text = @"点击「开始扫描」回溯静态基址";
    self.progress.progress = 0;
    [self.table reloadData];
}

- (void)close
{
    if (self.running) [h5gg cancelPointerScan];
    if (self.onClose) self.onClose();
    [self removeFromSuperview];
}

- (void)run
{
    if (self.running) {
        [h5gg cancelPointerScan];
        self.running = NO;
        [self.runBtn setTitle:@"开始扫描" forState:UIControlStateNormal];
        self.statusLabel.text = @"已取消";
        return;
    }
    if (!self.address.length) { [H5GGNativeToast show:@"请先从列表选择一个地址"]; return; }

    int off = (int)H5GGParseAddr([self selectedOffset]);
    self.running = YES;
    [self.runBtn setTitle:@"停止" forState:UIControlStateNormal];
    self.statusLabel.text = @"正在扫描第 1 层…";
    self.progress.progress = 0.05;
    self.chains = @[];
    [self.table reloadData];

    __weak H5GGPointerPanel* ws = self;
    [h5gg startPointerScan:self.address depth:self.depth maxOffset:off
                  progress:^(int level, int found, BOOL finished) {
        dispatch_async(dispatch_get_main_queue(), ^{
            H5GGPointerPanel* ss = ws; if (!ss) return;
            if (!finished) {
                ss.statusLabel.text = [NSString stringWithFormat:@"第 %d 层：%d 个候选指针，继续向上…", level, found];
                ss.progress.progress = MIN(0.9, 0.1 * level + 0.15);
            }
        });
    } completion:^(NSArray* chains, NSString* error) {
        H5GGPointerPanel* ss = ws; if (!ss) return;
        ss.running = NO;
        [ss.runBtn setTitle:@"重新扫描" forState:UIControlStateNormal];
        ss.progress.progress = 1.0;
        ss.chains = chains ?: @[];
        [ss.table reloadData];
        // [0.0.1] 明确区分：扫描深度=用户选的上限；链长=该链实际回溯到的指针层数。
        // 链长受"最外层指针须落在模块静态区"约束，故常小于扫描深度。
        ss.statusLabel.text = error.length ? error
            : [NSString stringWithFormat:@"扫描 %d 层 · 找到 %lu 条静态链（链长≤扫描层，点击查看 / 长按复制）",
               ss.depth, (unsigned long)ss.chains.count];
    }];
}

- (NSInteger)tableView:(UITableView*)tv numberOfRowsInSection:(NSInteger)s { return (NSInteger)self.chains.count; }

- (UITableViewCell*)tableView:(UITableView*)tv cellForRowAtIndexPath:(NSIndexPath*)ip
{
    static NSString* cid = @"chain";
    UITableViewCell* cell = [tv dequeueReusableCellWithIdentifier:cid];
    if (!cell) {
        cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleSubtitle reuseIdentifier:cid];
        cell.backgroundColor = [UIColor clearColor];
        // [0.0.1] 深色模式对比度修复：row 是半透明 systemFill，叠加后 detail(secondaryLabel)
        // 在深色下与底色接近、看不清。改用不透明 card 做行底，labelColor 做文字 —— 系统
        // 深浅色自动解析：深色=白字/深灰底，浅色=黑字/白底，对比度始终最高。
        cell.contentView.backgroundColor = [H5GGTheme card];
        cell.contentView.layer.cornerRadius = 8;
        cell.textLabel.font = [H5GGTheme mono:10.5 bold:YES];
        cell.detailTextLabel.font = [H5GGTheme mono:9.5 bold:NO];
        cell.textLabel.textColor = [H5GGTheme text];
        cell.detailTextLabel.textColor = [H5GGTheme text];   // 不再用 text2（深色下偏灰难辨）
        cell.detailTextLabel.numberOfLines = 2;
        cell.selectionStyle = UITableViewCellSelectionStyleNone;
    }
    NSDictionary* c = self.chains[ip.row];
    // [v12] 三段式：动态识别出的模块名 + 模块基址 + 偏移（指针槽相对模块基址）
    UInt64 baseAddr = [c[@"base"] unsignedLongLongValue];
    NSString* modName = [c[@"module"] description] ?: @"?";
    modName = modName.lastPathComponent ?: modName;
    NSString* modBase = [c[@"moduleBase"] description] ?: @"0x0";
    NSString* modOff  = [c[@"moduleOffset"] description] ?: @"0x0";
    cell.textLabel.text = [NSString stringWithFormat:@"%@   基址 %@", modName, modBase];
    // [0.0.1] 「深度」是这条链实际回溯到的指针层数（hops 数），受"最外层须落在模块静态区"
    // 约束；顶部选的 N 是扫描层数上限，两者不是一回事。改称「链长 N 层」消除歧义。
    cell.detailTextLabel.text = [NSString stringWithFormat:@"+%@   链长 %@ 层   槽位 0x%llX\n%@",
                                 modOff, c[@"depth"] ?: @0, baseAddr, c[@"text"] ?: @""];
    return cell;
}

- (void)tableView:(UITableView*)tv didSelectRowAtIndexPath:(NSIndexPath*)ip
{
    NSDictionary* c = self.chains[ip.row];
    NSString* base = [NSString stringWithFormat:@"0x%llX", [c[@"base"] unsignedLongLongValue]];
    [H5GGAlert confirm:[NSString stringWithFormat:@"%@\n\n跳转到基址 %@ ？", c[@"text"], base]
                  title:@"指针链" completion:^(BOOL ok) {
        if (!ok) return;
        if (gMemNav) [gMemNav jumpToMemoryAddress:base type:@"U64"];
        [self close];
    }];
}

- (void)chainLongPress:(UILongPressGestureRecognizer*)g
{
    if (g.state != UIGestureRecognizerStateBegan) return;
    CGPoint p = [g locationInView:self.table];
    NSIndexPath* ip = [self.table indexPathForRowAtPoint:p];
    if (!ip || ip.row >= (NSInteger)self.chains.count) return;
    NSDictionary* c = self.chains[ip.row];

    // [0.0.1] 纯地址链格式（用户明确要求：不要中文、不要 @ 地址、不要"基址"字样）：
    //   模块名 + 基址偏移 + 每层偏移（用 + 连接）
    //   例：Sky-iOS-Gold+0x48CB7F0+0x20+0x80
    //   - 层数取 MIN(用户选择的扫描深度, 该链实际层数)，层级随选择变化。
    //   - hops[i] 即显示时的「(i+1)层指针」，按 i 正序拼接其 offset。
    NSString* modName = ([c[@"module"] description] ?: @"?").lastPathComponent ?: @"?";
    NSString* modOff  = [c[@"moduleOffset"] description] ?: @"0x0";  // 形如 0x48CB7F0

    NSMutableString* text = [NSMutableString stringWithFormat:@"%@+%@", modName, modOff];
    NSArray* hops = [c[@"hops"] isKindOfClass:NSArray.class] ? c[@"hops"] : @[];
    NSInteger level = MIN((NSInteger)self.depth, (NSInteger)hops.count);
    if (level < 1) level = (NSInteger)hops.count;
    for (NSInteger i = 0; i < level; i++) {       // 1层→2层→3层→4层
        long long off = [hops[i][@"offset"] longLongValue];
        [text appendFormat:@"+0x%llX", (unsigned long long)(off < 0 ? 0 : off)];
    }

    UIPasteboard.generalPasteboard.string = text;
    [H5GGNativeToast show:@"指针链已复制"];
}

- (void)layoutInBounds:(CGRect)b
{
    self.frame = b;
    UIView* card = [self viewWithTag:1];
    card.frame = CGRectMake(6, 6, b.size.width - 12, b.size.height - 12);
    CGFloat w = card.bounds.size.width;

    self.targetLabel.frame = CGRectMake(10, 8, w - 50, 16);
    self.closeBtn.frame = CGRectMake(w - 34, 6, 26, 24);

    CGFloat gap = 4, cw = 34;
    for (NSInteger i = 0; i < 4; i++) {
        self.depthChips[i].frame = CGRectMake(10 + i * (cw + gap), 30, cw, 24);
    }
    CGFloat ox = 10 + 4 * (cw + gap) + 6;
    CGFloat ow = (w - ox - 10 - gap * 3) / 4.0;
    for (NSInteger i = 0; i < 4; i++) {
        self.offsetChips[i].frame = CGRectMake(ox + i * (ow + gap), 30, ow, 24);
    }

    self.runBtn.frame = CGRectMake(10, 60, 92, 28);
    self.statusLabel.frame = CGRectMake(108, 58, w - 118, 32);
    self.progress.frame = CGRectMake(10, 92, w - 20, 3);
    self.table.frame = CGRectMake(6, 100, w - 12, MAX(60, b.size.height - 112 - 12));
}

@end

#endif /* H5GG_MemoryUI_h */
