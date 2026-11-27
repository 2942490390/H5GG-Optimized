//
//  H5GGNativeUI.h  —— v9 紧凑自适应工作台
//
//  设计要点（针对上一版实测问题的重构）：
//   1) 按钮尺寸 26~30pt、间距 5~7pt，信息密度大幅提升；
//   2) 竖屏：底部「浮动胶囊」液态玻璃 Tab；横屏：左侧「竖向玻璃导轨」，
//      彻底解决横屏底部占高、遮挡内容的问题；
//   3) 液态玻璃 = 真实 UIVisualEffectView 模糊 + 顶部高光渐变 + 高光描边 +
//      外阴影 + 选中胶囊；iOS 26+ 运行时启用 UIGlassEffect；
//   4) 页面内容延伸到 Tab 之下，模糊才有内容可折射（旧版背景不透明导致"假玻璃"）；
//   5) 搜索页补齐 I8/U8/I16/U16/I32/U32/I64/U64/F32/F64/STR 全类型，
//      支持 新搜索 / 改善搜索 / 邻近搜索 / 联合搜索 / 清空 / 写入；
//   6) 搜索上下限、浮点误差集中到设置页（持久化），搜索页留空即用全局值；
//   7) 所有弹窗走 H5GGAlert（主线程安全、非阻塞），杜绝后台线程改 UI 崩溃。
//

#ifndef H5GG_NativeUI_h
#define H5GG_NativeUI_h

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <objc/runtime.h>
#import <QuartzCore/QuartzCore.h>

#pragma GCC diagnostic ignored "-Wnullability-completeness"
#pragma GCC diagnostic ignored "-Wobjc-protocol-method-implementation"
#pragma GCC diagnostic ignored "-Wundeclared-selector"
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#pragma GCC diagnostic ignored "-Wunsupported-availability-guard"

extern h5ggEngine* h5gg;
extern UIWindow* floatWindow;
extern FloatMenu* floatH5;
extern GVData* PGVSharedData;
extern UIView* gNativePanel;
void showFloatWindow(bool show);

@class H5GGTabBarController;

// 根控制器对外能力（供各页调用，避免前向声明导致的"receiver type forward declaration"）
@protocol H5GGTabSwitching <NSObject>
- (void)switchToTab:(NSNumber*)idx;
- (void)refreshAll;
@end

@interface H5GGNativeToast : UIView
+ (void)show:(NSString*)text;
@end

// ===========================================================================
// 1. 主题
// ===========================================================================
typedef NS_ENUM(NSInteger, H5GGThemeStyle) {
    H5GGThemeStyleDark = 0,
    H5GGThemeStyleLight = 1,
    H5GGThemeStyleSystem = 2,
};

@interface H5GGTheme : NSObject
+ (H5GGThemeStyle)style;
+ (void)setStyle:(H5GGThemeStyle)style;
+ (BOOL)isDark;
+ (UIColor*)bg;
+ (UIColor*)card;
+ (UIColor*)card2;
+ (UIColor*)accent;
+ (UIColor*)accent2;
+ (UIColor*)danger;
+ (UIColor*)ok;
+ (UIColor*)text;
+ (UIColor*)text2;
+ (UIColor*)separator;
+ (UIFont*)font:(CGFloat)size bold:(BOOL)bold;
@end

static H5GGThemeStyle gH5GGThemeStyle = H5GGThemeStyleDark;

@implementation H5GGTheme
+ (H5GGThemeStyle)style { return gH5GGThemeStyle; }
+ (void)setStyle:(H5GGThemeStyle)style { gH5GGThemeStyle = style; }
+ (BOOL)isDark {
    if (gH5GGThemeStyle == H5GGThemeStyleSystem) {
        if (@available(iOS 13.0, *))
            return UITraitCollection.currentTraitCollection.userInterfaceStyle == UIUserInterfaceStyleDark;
        return YES;
    }
    return gH5GGThemeStyle == H5GGThemeStyleDark;
}
+ (UIColor*)bg      { return [self isDark] ? [UIColor colorWithRed:0.055 green:0.065 blue:0.095 alpha:0.90]
                                            : [UIColor colorWithWhite:0.96 alpha:0.92]; }
+ (UIColor*)card    { return [self isDark] ? [UIColor colorWithRed:0.115 green:0.130 blue:0.175 alpha:0.92]
                                            : [UIColor colorWithWhite:1.0 alpha:0.92]; }
+ (UIColor*)card2   { return [self isDark] ? [UIColor colorWithRed:0.165 green:0.185 blue:0.240 alpha:0.92]
                                            : [UIColor colorWithWhite:0.92 alpha:0.95]; }
+ (UIColor*)accent  { return [UIColor colorWithRed:0.48 green:0.36 blue:0.96 alpha:1.0]; }
+ (UIColor*)accent2 { return [UIColor colorWithRed:0.13 green:0.83 blue:0.93 alpha:1.0]; }
+ (UIColor*)danger  { return [UIColor colorWithRed:1.0 green:0.32 blue:0.36 alpha:1.0]; }
+ (UIColor*)ok      { return [UIColor colorWithRed:0.20 green:0.83 blue:0.44 alpha:1.0]; }
+ (UIColor*)text    { return [self isDark] ? [UIColor colorWithWhite:0.95 alpha:1.0]
                                            : [UIColor colorWithWhite:0.10 alpha:1.0]; }
+ (UIColor*)text2   { return [self isDark] ? [UIColor colorWithWhite:0.60 alpha:1.0]
                                            : [UIColor colorWithWhite:0.40 alpha:1.0]; }
+ (UIColor*)separator { return [self isDark] ? [UIColor colorWithWhite:1.0 alpha:0.08]
                                             : [UIColor colorWithWhite:0.0 alpha:0.08]; }
+ (UIFont*)font:(CGFloat)size bold:(BOOL)bold {
    return bold ? [UIFont boldSystemFontOfSize:size] : [UIFont systemFontOfSize:size];
}
@end

// ===========================================================================
// 2. 液态玻璃工厂
// ===========================================================================
static UIVisualEffect* H5GGMakeGlassEffect(BOOL interactive)
{
    UIVisualEffect* effect = nil;
    Class glassClass = NSClassFromString(@"UIGlassEffect");     // iOS 26+
    if (glassClass) {
        @try {
            id g = [[glassClass alloc] init];
            SEL setInter = NSSelectorFromString(@"setInteractive:");
            if (interactive && [g respondsToSelector:setInter]) {
                NSMethodSignature* sig = [glassClass instanceMethodSignatureForSelector:setInter];
                if (sig) {
                    NSInvocation* inv = [NSInvocation invocationWithMethodSignature:sig];
                    [inv setTarget:g]; [inv setSelector:setInter];
                    BOOL yes = YES; [inv setArgument:&yes atIndex:2]; [inv invoke];
                }
            }
            SEL setTint = NSSelectorFromString(@"setTintColor:");
            if ([g respondsToSelector:setTint]) {
                NSMethodSignature* sig = [glassClass instanceMethodSignatureForSelector:setTint];
                if (sig) {
                    UIColor* tint = [[H5GGTheme accent] colorWithAlphaComponent:0.16];
                    NSInvocation* inv = [NSInvocation invocationWithMethodSignature:sig];
                    [inv setTarget:g]; [inv setSelector:setTint];
                    [inv setArgument:&tint atIndex:2]; [inv invoke];
                }
            }
            effect = (UIVisualEffect*)g;
        } @catch (NSException* e) { effect = nil; }
    }
    if (!effect) {
        if (@available(iOS 13.0, *))
            effect = [UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemThinMaterialDark];
        else
            effect = [UIBlurEffect effectWithStyle:UIBlurEffectStyleDark];
    }
    return effect;
}

// 玻璃容器：返回带阴影的外壳，contentView 上叠高光
static UIView* H5GGMakeGlassContainer(BOOL interactive, CGFloat corner, UIVisualEffectView** outGlass)
{
    UIView* shell = [[UIView alloc] init];
    shell.backgroundColor = [UIColor clearColor];
    shell.layer.shadowColor = [UIColor blackColor].CGColor;
    shell.layer.shadowOpacity = 0.38;
    shell.layer.shadowRadius = 16;
    shell.layer.shadowOffset = CGSizeMake(0, 6);

    UIVisualEffectView* glass = [[UIVisualEffectView alloc] initWithEffect:H5GGMakeGlassEffect(interactive)];
    glass.frame = shell.bounds;
    glass.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    glass.layer.cornerRadius = corner;
    glass.layer.masksToBounds = YES;
    glass.layer.borderWidth = 0.7;
    glass.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.20].CGColor;
    [shell addSubview:glass];

    // 顶部镜面高光（液态玻璃关键）
    CAGradientLayer* hl = [CAGradientLayer layer];
    hl.colors = @[(id)[UIColor colorWithWhite:1.0 alpha:0.30].CGColor,
                  (id)[UIColor colorWithWhite:1.0 alpha:0.06].CGColor,
                  (id)[UIColor colorWithWhite:1.0 alpha:0.00].CGColor];
    hl.locations = @[@0.0, @0.45, @1.0];
    hl.startPoint = CGPointMake(0.5, 0);
    hl.endPoint = CGPointMake(0.5, 1);
    hl.name = @"h5ggGlassHL";
    [glass.contentView.layer addSublayer:hl];

    if (outGlass) *outGlass = glass;
    return shell;
}

// ===========================================================================
// 3. 紧凑控件
// ===========================================================================
static UIColor* H5GGAdaptiveText(UIColor* bg)
{
    CGFloat r=0,g=0,b=0,a=0;
    if ([bg getRed:&r green:&g blue:&b alpha:&a]) {
        CGFloat lum = 0.299*r + 0.587*g + 0.114*b;
        return lum > 0.62 ? [UIColor colorWithWhite:0.10 alpha:1.0] : [UIColor whiteColor];
    }
    return [UIColor whiteColor];
}

static UIButton* H5GGBtn(NSString* title, UIColor* bg, CGFloat h)
{
    UIButton* b = [UIButton buttonWithType:UIButtonTypeCustom];
    [b setTitle:title forState:UIControlStateNormal];
    b.titleLabel.font = [H5GGTheme font:12 bold:YES];
    b.titleLabel.adjustsFontSizeToFitWidth = YES;
    b.titleLabel.minimumScaleFactor = 0.7;
    b.backgroundColor = bg ?: [H5GGTheme card2];
    [b setTitleColor:H5GGAdaptiveText(b.backgroundColor) forState:UIControlStateNormal];
    b.layer.cornerRadius = MIN(9.0, h * 0.30);
    b.layer.masksToBounds = YES;
    b.layer.borderWidth = 0.5;
    b.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.07].CGColor;
    return b;
}

static UILabel* H5GGLbl(NSString* text, CGFloat size, BOOL bold, UIColor* color)
{
    UILabel* l = [[UILabel alloc] init];
    l.text = text;
    l.font = [H5GGTheme font:size bold:bold];
    l.textColor = color ?: [H5GGTheme text];
    l.numberOfLines = 0;
    return l;
}

static UITextField* H5GGFld(NSString* placeholder, CGFloat h)
{
    UITextField* f = [[UITextField alloc] init];
    f.placeholder = placeholder;
    f.borderStyle = UITextBorderStyleNone;
    f.backgroundColor = [H5GGTheme card2];
    f.textColor = [H5GGTheme text];
    f.font = [H5GGTheme font:12 bold:NO];
    f.layer.cornerRadius = MIN(8.0, h * 0.28);
    f.layer.masksToBounds = YES;
    f.layer.borderWidth = 0.5;
    f.layer.borderColor = [H5GGTheme separator].CGColor;
    f.leftView = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 8, 1)];
    f.leftViewMode = UITextFieldViewModeAlways;
    f.rightView = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 8, 1)];
    f.rightViewMode = UITextFieldViewModeAlways;
    f.autocapitalizationType = UITextAutocapitalizationTypeNone;
    f.autocorrectionType = UITextAutocorrectionTypeNo;
    f.spellCheckingType = UITextSpellCheckingTypeNo;
    f.clearButtonMode = UITextFieldViewModeWhileEditing;
    // placeholder 颜色
    f.attributedPlaceholder = [[NSAttributedString alloc] initWithString:(placeholder ?: @"")
        attributes:@{ NSForegroundColorAttributeName: [[H5GGTheme text2] colorWithAlphaComponent:0.75],
                      NSFontAttributeName: [H5GGTheme font:12 bold:NO] }];
    return f;
}

// ===========================================================================
// 4. 液态玻璃 TabBar（竖屏底部胶囊 / 横屏左侧导轨）
// ===========================================================================
@interface H5GGGlassTabBar : UIView
@property (nonatomic, assign) NSInteger selectedIndex;
@property (nonatomic, assign) BOOL vertical;
@property (nonatomic, copy) void (^onSelect)(NSInteger idx);
@property (nonatomic, strong) NSArray<NSString*>* titles;
@property (nonatomic, strong) NSArray<NSString*>* icons;
@property (nonatomic, strong) NSMutableArray<UIView*>* items;
@property (nonatomic, strong) UIView* pill;
@property (nonatomic, strong) UIVisualEffectView* glass;
@property (nonatomic, strong) UIView* glassShell;
@end

@implementation H5GGGlassTabBar

- (instancetype)initWithTitles:(NSArray*)titles icons:(NSArray*)icons
{
    if (self = [super initWithFrame:CGRectZero]) {
        self.titles = titles; self.icons = icons;
        self.backgroundColor = [UIColor clearColor];

        UIVisualEffectView* gv = nil;
        UIView* shell = H5GGMakeGlassContainer(YES, 24, &gv);
        [self addSubview:shell];
        self.glass = gv;
        _glassShell = shell;

        // 选中胶囊（在内容之下）
        self.pill = [[UIView alloc] init];
        self.pill.backgroundColor = [[H5GGTheme accent] colorWithAlphaComponent:0.26];
        self.pill.layer.cornerRadius = 14;
        self.pill.layer.borderWidth = 0.6;
        self.pill.layer.borderColor = [[H5GGTheme accent2] colorWithAlphaComponent:0.55].CGColor;
        [gv.contentView addSubview:self.pill];

        self.items = [NSMutableArray array];
        for (NSInteger i = 0; i < titles.count; i++) {
            UIView* item = [[UIView alloc] init];
            item.tag = i;
            UITapGestureRecognizer* tap = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(itemTapped:)];
            [item addGestureRecognizer:tap];

            UIImageView* iv = [[UIImageView alloc] init];
            iv.tag = 10; iv.contentMode = UIViewContentModeScaleAspectFit;
            NSString* iconName = icons[i];
            UIImage* img = nil;
            if (@available(iOS 13.0, *)) img = [UIImage systemImageNamed:iconName];
            if (img) iv.image = [img imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate];
            [item addSubview:iv];

            UILabel* lab = [[UILabel alloc] init];
            lab.tag = 11; lab.text = titles[i];
            lab.font = [H5GGTheme font:9 bold:NO];
            lab.textColor = [H5GGTheme text2];
            lab.textAlignment = NSTextAlignmentCenter;
            [item addSubview:lab];

            [gv.contentView addSubview:item];
            [self.items addObject:item];
        }
        _selectedIndex = -1;
        self.selectedIndex = 0;
    }
    return self;
}

- (void)itemTapped:(UITapGestureRecognizer*)tap
{
    NSInteger idx = tap.view.tag;
    if (idx == _selectedIndex) return;
    self.selectedIndex = idx;
}

- (void)setSelectedIndex:(NSInteger)selectedIndex
{
    if (selectedIndex < 0 || selectedIndex >= (NSInteger)self.items.count) return;
    BOOL changed = (_selectedIndex != selectedIndex);
    _selectedIndex = selectedIndex;
    [self updateStyles];
    [self setNeedsLayout];
    if (changed && self.onSelect) self.onSelect(selectedIndex);
}

- (void)updateStyles
{
    for (NSInteger i = 0; i < (NSInteger)self.items.count; i++) {
        UIView* item = self.items[i];
        UIImageView* iv = (UIImageView*)[item viewWithTag:10];
        UILabel* lab = (UILabel*)[item viewWithTag:11];
        BOOL sel = (i == self.selectedIndex);
        iv.tintColor = sel ? [H5GGTheme accent2] : [H5GGTheme text2];
        lab.textColor = sel ? [H5GGTheme accent2] : [H5GGTheme text2];
        lab.font = [H5GGTheme font:9 bold:sel];
    }
}

- (void)layoutSubviews
{
    [super layoutSubviews];
    CGFloat w = self.bounds.size.width, h = self.bounds.size.height;
    _glassShell.frame = self.bounds;
    self.glass.frame = _glassShell.bounds;

    NSInteger n = self.items.count;
    if (!n) return;

    CALayer* hl = nil;
    for (CALayer* l in self.glass.contentView.layer.sublayers) {
        if ([l.name isEqualToString:@"h5ggGlassHL"]) { hl = l; break; }
    }
    if (hl) hl.frame = CGRectMake(0, 0, w, h);

    if (!self.vertical) {
        // 竖屏：底部横向胶囊
        CGFloat iw = w / n;
        CGFloat ih = h;
        for (NSInteger i = 0; i < n; i++) {
            UIView* item = self.items[i];
            item.frame = CGRectMake(i * iw, 0, iw, ih);
            UIImageView* iv = (UIImageView*)[item viewWithTag:10];
            UILabel* lab = (UILabel*)[item viewWithTag:11];
            iv.frame = CGRectMake((iw - 21) / 2, 6, 21, 20);
            lab.frame = CGRectMake(1, ih - 16, iw - 2, 13);
        }
        CGFloat pw = MAX(40.0, iw - 14);
        self.pill.frame = CGRectMake(self.selectedIndex * iw + (iw - pw) / 2, 4, pw, h - 8);
    } else {
        // 横屏：左侧竖向导轨
        CGFloat ih = MIN(48.0, (h - 8) / (CGFloat)n);
        CGFloat top = (h - ih * n) / 2.0;
        for (NSInteger i = 0; i < n; i++) {
            UIView* item = self.items[i];
            item.frame = CGRectMake(0, top + i * ih, w, ih);
            UIImageView* iv = (UIImageView*)[item viewWithTag:10];
            UILabel* lab = (UILabel*)[item viewWithTag:11];
            iv.frame = CGRectMake((w - 20) / 2, (ih - 30) / 2, 20, 20);
            lab.frame = CGRectMake(1, (ih - 30) / 2 + 20, w - 2, 11);
        }
        self.pill.frame = CGRectMake(4, top + self.selectedIndex * ih + 2, w - 8, ih - 4);
    }
    self.pill.layer.cornerRadius = self.pill.bounds.size.height / 2.0;
    // 让阴影贴合玻璃外形（否则无背景色时阴影不渲染）
    _glassShell.layer.shadowPath = [UIBezierPath bezierPathWithRoundedRect:_glassShell.bounds
                                                                  cornerRadius:24].CGPath;
}

@end

// ===========================================================================
// 5. 页面基类
// ===========================================================================
@interface H5GGPageVC : UIViewController
@property (nonatomic, strong) UIScrollView* scroll;
@property (nonatomic, weak) id owner;
- (void)buildContent;
- (void)layoutContent;
- (void)refresh;
@end

@implementation H5GGPageVC
- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = [UIColor clearColor];
    self.scroll = [[UIScrollView alloc] initWithFrame:CGRectZero];
    self.scroll.backgroundColor = [UIColor clearColor];
    self.scroll.alwaysBounceVertical = YES;
    self.scroll.showsVerticalScrollIndicator = NO;
    if (@available(iOS 11.0, *)) self.scroll.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
    [self.view addSubview:self.scroll];
    [self buildContent];
}
- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    self.scroll.frame = self.view.bounds;
    [self layoutContent];
}
- (void)buildContent {}
- (void)layoutContent {}
- (void)refresh {}
@end

// ===========================================================================
// 6. 主页
// ===========================================================================
@interface H5GGHomeVC : H5GGPageVC
@property (nonatomic, strong) UILabel* status;
@property (nonatomic, strong) NSArray* quick;
@end

@implementation H5GGHomeVC
- (void)buildContent {
    UILabel* title = H5GGLbl(@"H5GG Workbench", 15, YES, [H5GGTheme accent2]);
    title.tag = 1; [self.scroll addSubview:title];
    UILabel* ver = H5GGLbl([NSString stringWithFormat:@"v%@ · 优化引擎 / ggLua / 宿主桥接", @H5GG_VERSION], 10, NO, [H5GGTheme text2]);
    ver.tag = 2; [self.scroll addSubview:ver];

    UIView* card = [[UIView alloc] init];
    card.backgroundColor = [H5GGTheme card];
    card.layer.cornerRadius = 10; card.layer.masksToBounds = YES;
    card.tag = 3; [self.scroll addSubview:card];

    self.status = H5GGLbl(@"就绪", 11, NO, [H5GGTheme text]);
    self.status.numberOfLines = 0;
    self.status.tag = 4;
    [card addSubview:self.status];

    NSArray* specs = @[@"内存搜索", @"Lua 控制台", @"宿主桥接", @"全屏切换", @"重置窗口", @"悬浮球"];
    NSMutableArray* bs = [NSMutableArray array];
    for (int i = 0; i < (int)specs.count; i++) {
        UIButton* b = H5GGBtn(specs[i], i < 3 ? [H5GGTheme card2] : [H5GGTheme card2], 30);
        b.tag = 10 + i;
        [b addTarget:self action:@selector(quickAction:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:b];
        [bs addObject:b];
    }
    self.quick = bs;
}

- (void)quickAction:(UIButton*)b {
    NSInteger i = b.tag - 10;
    id<H5GGTabSwitching> root = (id<H5GGTabSwitching>)self.owner;
    switch (i) {
        case 0: [root switchToTab:@1]; break;
        case 1: [root switchToTab:@4]; break;
        case 2: [root switchToTab:@3]; break;
        case 3: [H5GGWindowManager applyLayoutWithScale:gWindowLayout.scalePercent fullscreen:!gWindowLayout.fullscreen]; break;
        case 4: [H5GGWindowManager reset]; break;
        case 5: showFloatWindow(YES); break;
    }
}

- (void)refresh {
    if (!h5gg) { self.status.text = @"引擎未就绪"; return; }
    long cnt = [h5gg getResultsCount];
    NSString* type = h5gg.lastSearchType.length ? h5gg.lastSearchType : @"-";
    NSString* range = [NSString stringWithFormat:@"%@ ~ %@", h5gg.globalRangeFrom ?: @"0x0", h5gg.globalRangeTo ?: @"0x200000000"];
    self.status.text = [NSString stringWithFormat:
        @"目标 PID: %d\n结果数量: %ld (类型 %@)\n全局范围: %@\n浮点误差: %.4f",
        h5gg.targetpid, cnt, type, range, h5gg.globalFloatTolerance];
}

- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width, pad = 10, y = 6;
    UIView* t1 = [self.scroll viewWithTag:1]; t1.frame = CGRectMake(pad, y, w - 2*pad, 20); y += 22;
    UIView* t2 = [self.scroll viewWithTag:2]; t2.frame = CGRectMake(pad, y, w - 2*pad, 14); y += 20;

    UIView* card = [self.scroll viewWithTag:3];
    CGFloat cardH = 74;
    card.frame = CGRectMake(pad, y, w - 2*pad, cardH); y += cardH + 8;
    self.status.frame = CGRectMake(9, 8, w - 2*pad - 18, cardH - 16);

    NSInteger cols = (w > 420) ? 3 : 3;
    CGFloat gap = 6, bw = (w - 2*pad - gap*(cols-1)) / cols;
    for (int i = 0; i < (int)self.quick.count; i++) {
        NSInteger r = i / cols, c = i % cols;
        UIView* b = self.quick[i];
        b.frame = CGRectMake(pad + c*(bw+gap), y + r*(30+gap), bw, 30);
    }
    y += ((self.quick.count + cols - 1)/cols) * (30+gap) + 6;
    self.scroll.contentSize = CGSizeMake(w, y + 60);
}
@end

// ===========================================================================
// 7. 内存搜索（紧凑 + 全类型 + 5 种搜索）
// ===========================================================================
@interface H5GGSearchVC : H5GGPageVC <UITextFieldDelegate, UITableViewDataSource, UITableViewDelegate>
@property (nonatomic, strong) UITextField* valueField;
@property (nonatomic, strong) UITextField* editField;
@property (nonatomic, strong) UIScrollView* typeScroll;
@property (nonatomic, strong) NSMutableArray<UIButton*>* typeChips;
@property (nonatomic, strong) UILabel* countLabel;
@property (nonatomic, strong) UILabel* rangeLabel;
@property (nonatomic, strong) UITableView* resultTable;
@property (nonatomic, strong) NSArray* results;
@property (nonatomic, strong) NSArray* procs;
@property (nonatomic, strong) UITableView* procTable;
@property (nonatomic, assign) BOOL showingProcs;
@property (nonatomic, copy) NSString* currentType;
@property (nonatomic, strong) NSArray* actions;
@end

@implementation H5GGSearchVC

- (NSArray*)allTypes { return @[@"I8",@"U8",@"I16",@"U16",@"I32",@"U32",@"I64",@"U64",@"F32",@"F64",@"STR"]; }

- (void)buildContent {
    self.currentType = @"I32";
    self.typeChips = [NSMutableArray array];
    self.results = @[];
    self.procs = @[];

    UIButton* pick = H5GGBtn(@"选择目标进程 ▸", [H5GGTheme accent], 28);
    pick.tag = 2;
    [pick addTarget:self action:@selector(pickProc) forControlEvents:UIControlEventTouchUpInside];
    [self.scroll addSubview:pick];

    // 类型胶囊（横向滚动）
    self.typeScroll = [[UIScrollView alloc] init];
    self.typeScroll.showsHorizontalScrollIndicator = NO;
    self.typeScroll.tag = 3;
    [self.scroll addSubview:self.typeScroll];
    NSArray* types = [self allTypes];
    CGFloat x = 0;
    for (NSInteger i = 0; i < (NSInteger)types.count; i++) {
        NSString* t = types[i];
        CGFloat bw = [t isEqualToString:@"STR"] ? 42 : 36;
        UIButton* chip = H5GGBtn(t, [H5GGTheme card2], 26);
        chip.titleLabel.font = [H5GGTheme font:10 bold:YES];
        chip.tag = 100 + i;
        chip.frame = CGRectMake(x, 0, bw, 26);
        [chip addTarget:self action:@selector(typeTapped:) forControlEvents:UIControlEventTouchUpInside];
        [self.typeScroll addSubview:chip];
        [self.typeChips addObject:chip];
        x += bw + 5;
    }
    self.typeScroll.contentSize = CGSizeMake(x, 26);

    self.valueField = H5GGFld(@"数值 / 字符串", 30);
    self.valueField.tag = 4;
    self.valueField.returnKeyType = UIReturnKeySearch;
    self.valueField.delegate = self;
    [self.scroll addSubview:self.valueField];

    UIButton* go = H5GGBtn(@"搜索", [H5GGTheme accent], 30);
    go.tag = 10;
    [go addTarget:self action:@selector(action:) forControlEvents:UIControlEventTouchUpInside];
    [self.scroll addSubview:go];

    NSArray* specs = @[@"改善", @"邻近", @"联合", @"清空"];
    NSMutableArray* acts = [NSMutableArray array];
    for (NSInteger i = 0; i < (NSInteger)specs.count; i++) {
        UIButton* b = H5GGBtn(specs[i], [H5GGTheme card2], 27);
        b.tag = 11 + i;
        [b addTarget:self action:@selector(action:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:b];
        [acts addObject:b];
    }
    self.actions = acts;

    self.countLabel = H5GGLbl(@"结果: 0", 10, NO, [H5GGTheme text2]);
    self.countLabel.tag = 20;
    [self.scroll addSubview:self.countLabel];

    self.rangeLabel = H5GGLbl(@"", 9, NO, [H5GGTheme text2]);
    self.rangeLabel.tag = 21;
    self.rangeLabel.textAlignment = NSTextAlignmentRight;
    [self.scroll addSubview:self.rangeLabel];

    self.resultTable = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStylePlain];
    self.resultTable.dataSource = self; self.resultTable.delegate = self;
    self.resultTable.backgroundColor = [H5GGTheme card];
    self.resultTable.separatorColor = [H5GGTheme separator];
    self.resultTable.separatorInset = UIEdgeInsetsMake(0, 8, 0, 8);
    self.resultTable.layer.cornerRadius = 9;
    self.resultTable.layer.masksToBounds = YES;
    self.resultTable.rowHeight = 30;
    self.resultTable.tag = 30;
    self.resultTable.keyboardDismissMode = UIScrollViewKeyboardDismissModeOnDrag;
    [self.scroll addSubview:self.resultTable];

    self.editField = H5GGFld(@"写入的新值", 28);
    self.editField.tag = 40;
    [self.scroll addSubview:self.editField];

    UIButton* write = H5GGBtn(@"写入选中", [H5GGTheme ok], 28);
    write.tag = 15;
    [write addTarget:self action:@selector(writeValue) forControlEvents:UIControlEventTouchUpInside];
    [self.scroll addSubview:write];

    self.procTable = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStylePlain];
    self.procTable.dataSource = self; self.procTable.delegate = self;
    self.procTable.backgroundColor = [H5GGTheme card];
    self.procTable.layer.cornerRadius = 10;
    self.procTable.rowHeight = 34;
    self.procTable.hidden = YES;
    self.procTable.tag = 50;
    [self.view addSubview:self.procTable];

    [self typeTapped:self.typeChips[4]];   // 默认 I32
}

- (void)typeTapped:(UIButton*)chip {
    NSInteger i = chip.tag - 100;
    NSArray* types = [self allTypes];
    if (i < 0 || i >= (NSInteger)types.count) return;
    self.currentType = types[i];
    for (NSInteger k = 0; k < (NSInteger)self.typeChips.count; k++) {
        UIButton* c = self.typeChips[k];
        BOOL sel = (k == i);
        c.backgroundColor = sel ? [H5GGTheme accent] : [H5GGTheme card2];
        [c setTitleColor:sel ? [UIColor whiteColor] : [H5GGTheme text] forState:UIControlStateNormal];
        c.layer.borderColor = sel ? [H5GGTheme accent2].CGColor : [UIColor colorWithWhite:1 alpha:0.07].CGColor;
    }
    self.valueField.placeholder = [self.currentType isEqualToString:@"STR"] ? @"要搜索的字符串" : @"数值，如 100 或 1.5~2.5";
}

- (void)pickProc {
    if (!self.showingProcs) {
        self.procs = getRunningProcess() ?: @[];
        self.showingProcs = YES;
    } else {
        self.showingProcs = NO;
    }
    self.procTable.hidden = !self.showingProcs;
    if (self.showingProcs) [self.procTable reloadData];
    [self.view setNeedsLayout];
}

- (void)action:(UIButton*)b {
    if (!h5gg) { [H5GGNativeToast show:@"引擎未就绪"]; return; }
    NSInteger idx = b.tag - 10;
    switch (idx) {
        case 0: { // 新搜索：先清空再搜
            NSString* v = self.valueField.text ?: @"";
            if (!v.length) { [H5GGNativeToast show:@"请输入数值或字符串"]; return; }
            [h5gg clearResults];
            [self performSearchWithValue:v];
            break;
        }
        case 1: { // 改善搜索（沿用当前结果集）
            NSString* v = self.valueField.text ?: @"";
            if (!v.length) { [H5GGNativeToast show:@"请输入要筛选的数值"]; return; }
            if ([h5gg getResultsCount] == 0) { [H5GGNativeToast show:@"结果为空，请先搜索"]; return; }
            BOOL lastStr = [h5gg.lastSearchType isEqualToString:@"STR"];
            BOOL curStr = [self.currentType isEqualToString:@"STR"];
            if (lastStr != curStr) { [H5GGNativeToast show:@"与上次搜索类型不同，请用「搜索」重新开始"]; return; }
            [self performSearchWithValue:v];
            break;
        }
        case 2: { // 邻近搜索
            if ([h5gg getResultsCount] == 0) { [H5GGNativeToast show:@"请先搜索出结果"]; return; }
            __weak H5GGSearchVC* ws = self;
            [H5GGAlert prompt:@"邻近范围（十六进制 0x2~0x1000）" title:@"邻近搜索"
                  defaultText:@"0x1000" completion:^(NSString* t) {
                if (!t.length) return;
                dispatch_async(dispatch_get_main_queue(), ^{
                    [h5gg searchNearby:(ws.valueField.text ?: @"") param2:ws.currentType param3:t];
                    [ws refresh];
                });
            }];
            break;
        }
        case 3: { // 联合搜索
            __weak H5GGSearchVC* ws = self;
            NSString* hint = [self.currentType isEqualToString:@"STR"] ? @"联合搜索暂不支持字符串" : @"多个数值用分号分隔，如 100;200;300";
            if ([self.currentType isEqualToString:@"STR"]) { [H5GGNativeToast show:hint]; return; }
            [H5GGAlert prompt:hint title:[NSString stringWithFormat:@"联合搜索 (%@)", self.currentType]
                  defaultText:@"100;200;300" completion:^(NSString* t) {
                if (!t.length) return;
                dispatch_async(dispatch_get_main_queue(), ^{
                    if (h5gg) [h5gg searchGroup:t param2:ws.currentType param3:@"" param4:@""];
                    [ws refresh];
                });
            }];
            break;
        }
        case 4: [h5gg clearResults]; [self refresh]; break;
        case 5: [self writeValue]; break;
    }
}

- (void)performSearchWithValue:(NSString*)v {
    if ([self.currentType isEqualToString:@"STR"]) {
        [h5gg searchString:v param2:@"UTF8" param3:NO param4:@"" param5:@""];
    } else {
        [h5gg searchNumber:v param2:self.currentType param3:@"" param4:@""];
    }
    [self refresh];
}

- (BOOL)textFieldShouldReturn:(UITextField*)tf { [self action:(UIButton*)[self.scroll viewWithTag:10]]; return YES; }

- (void)writeValue {
    if (!h5gg) return;
    NSIndexPath* ip = [self.resultTable indexPathForSelectedRow];
    if (!ip || ip.row >= (NSInteger)self.results.count) { [H5GGNativeToast show:@"请先点选一条结果"]; return; }
    NSDictionary* item = self.results[ip.row];
    NSString* type = item[@"type"] ?: self.currentType;
    if ([type isEqualToString:@"STR"]) { [H5GGNativeToast show:@"字符串结果暂不支持写入"]; return; }
    BOOL ok = [h5gg setValue:item[@"address"] param2:(self.editField.text ?: @"") param3:type];
    [H5GGNativeToast show:ok ? @"写入成功" : @"写入失败"];
    [self refresh];
}

- (void)refresh {
    if (!h5gg) { self.results = @[]; }
    else {
        long cnt = [h5gg getResultsCount];
        self.results = [h5gg getResults:(int)MIN(cnt, 500) param1:0] ?: @[];
        self.countLabel.text = [NSString stringWithFormat:@"结果: %ld%s", cnt, cnt > 500 ? " (显示前500)" : ""];
    }
    NSDictionary* cfg = h5gg ? [h5gg getSearchRange] : @{@"from":@"0x0", @"to":@"0x200000000"};
    self.rangeLabel.text = [NSString stringWithFormat:@"范围 %@-%@", cfg[@"from"] ?: @"0x0", cfg[@"to"] ?: @"0x200000000"];
    [self.resultTable reloadData];
}

#pragma mark - table
- (NSInteger)tableView:(UITableView*)tv numberOfRowsInSection:(NSInteger)s {
    return tv == self.procTable ? (NSInteger)self.procs.count : (NSInteger)self.results.count;
}
- (UITableViewCell*)tableView:(UITableView*)tv cellForRowAtIndexPath:(NSIndexPath*)ip {
    static NSString* cid = @"c";
    UITableViewCell* cell = [tv dequeueReusableCellWithIdentifier:cid];
    if (!cell) {
        cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleSubtitle reuseIdentifier:cid];
        cell.textLabel.font = [UIFont fontWithName:@"Menlo" size:10] ?: [H5GGTheme font:10 bold:NO];
        cell.detailTextLabel.font = [H5GGTheme font:9 bold:NO];
        cell.backgroundColor = [H5GGTheme card];
        cell.selectedBackgroundView = [[UIView alloc] init];
        cell.selectedBackgroundView.backgroundColor = [[H5GGTheme accent] colorWithAlphaComponent:0.25];
    }
    cell.textLabel.textColor = [H5GGTheme text];
    cell.detailTextLabel.textColor = [H5GGTheme text2];
    if (tv == self.procTable) {
        NSDictionary* p = self.procs[ip.row];
        cell.textLabel.text = p[@"name"] ?: @"?";
        cell.detailTextLabel.text = [NSString stringWithFormat:@"PID %@", p[@"pid"] ?: @"-"];
    } else {
        NSDictionary* r = self.results[ip.row];
        cell.textLabel.text = [NSString stringWithFormat:@"%@  %@", r[@"address"] ?: @"?", r[@"value"] ?: @"?"];
        cell.detailTextLabel.text = r[@"type"] ?: @"";
    }
    return cell;
}
- (void)tableView:(UITableView*)tv didSelectRowAtIndexPath:(NSIndexPath*)ip {
    if (tv == self.procTable) {
        if (h5gg) [h5gg setTargetProc:[self.procs[ip.row][@"pid"] intValue]];
        self.showingProcs = NO;
        self.procTable.hidden = YES;
        [H5GGNativeToast show:[NSString stringWithFormat:@"已选择 PID %@", self.procs[ip.row][@"pid"] ?: @"?"]];
        [self refresh];
    } else {
        NSDictionary* r = self.results[ip.row];
        if (![r[@"type"] isEqualToString:@"STR"]) self.editField.text = r[@"value"];
    }
}

- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width, h = self.view.bounds.size.height;
    CGFloat pad = 8;
    BOOL land = w > h;

    // 横屏：左侧控制列 + 右侧结果；竖屏：上下堆叠
    CGFloat colW = land ? MIN(300.0, w * 0.46) : (w - 2*pad);
    CGFloat cy = 6;

    UIView* pick = [self.scroll viewWithTag:2];
    pick.frame = CGRectMake(pad, cy, colW, 28); cy += 33;

    self.typeScroll.frame = CGRectMake(pad, cy, colW, 26); cy += 31;
    // 类型滚动内容宽度
    CGFloat tx = 0;
    for (UIButton* c in self.typeChips) { c.frame = CGRectMake(tx, 0, c.bounds.size.width, 26); tx += c.bounds.size.width + 5; }
    self.typeScroll.contentSize = CGSizeMake(tx, 26);

    CGFloat goW = 58;
    self.valueField.frame = CGRectMake(pad, cy, colW - goW - 6, 30);
    UIView* go = [self.scroll viewWithTag:10];
    go.frame = CGRectMake(pad + colW - goW, cy, goW, 30);
    cy += 35;

    CGFloat gap = 6;
    CGFloat bw = (colW - gap * 3) / 4.0;
    for (NSInteger i = 0; i < (NSInteger)self.actions.count; i++) {
        UIView* b = self.actions[i];
        b.frame = CGRectMake(pad + i*(bw+gap), cy, bw, 27);
    }
    cy += 32;

    self.countLabel.frame = CGRectMake(pad, cy, colW * 0.45, 14);
    self.rangeLabel.frame = CGRectMake(pad + colW * 0.45, cy, colW * 0.55, 14);
    cy += 17;

    if (land) {
        // 右侧结果区
        CGFloat rx = pad + colW + 8;
        CGFloat rw = w - rx - pad;
        CGFloat ry = 6;
        CGFloat tableH = h - ry - 44;
        self.resultTable.frame = CGRectMake(rx, ry, rw, tableH);
        self.editField.frame = CGRectMake(rx, ry + tableH + 6, rw - 80, 28);
        UIView* wr = [self.scroll viewWithTag:15];
        wr.frame = CGRectMake(rx + rw - 74, ry + tableH + 6, 74, 28);
        self.scroll.contentSize = CGSizeMake(w, h);
    } else {
        CGFloat tableH = MAX(120.0, h - cy - 46);
        self.resultTable.frame = CGRectMake(pad, cy, w - 2*pad, tableH);
        cy += tableH + 6;
        self.editField.frame = CGRectMake(pad, cy, w - 2*pad - 78, 28);
        UIView* wr = [self.scroll viewWithTag:15];
        wr.frame = CGRectMake(w - pad - 72, cy, 72, 28);
        self.scroll.contentSize = CGSizeMake(w, cy + 34);
    }

    self.procTable.frame = CGRectMake(pad, 40, w - 2*pad, MIN(self.procs.count * 34.0 + 8, h - 90));
}

@end

// ===========================================================================
// 8. Lua 脚本（内嵌原 H5 页面，h5gg.* / gg.* 全兼容）
// ===========================================================================
@interface H5GGScriptVC : H5GGPageVC
@end
@implementation H5GGScriptVC
- (void)buildContent {
    if (floatH5) {
        floatH5.frame = CGRectZero;
        floatH5.backgroundColor = [H5GGTheme bg];
        [self.view addSubview:floatH5];
    }
}
- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width, h = self.view.bounds.size.height;
    if (floatH5) floatH5.frame = CGRectMake(2, 2, w - 4, h - 4);
}
@end

// ===========================================================================
// 9. 宿主 Lua 桥接
// ===========================================================================
@interface H5GGBridgeVC : H5GGPageVC
@property (nonatomic, strong) UITextView* codeView;
@property (nonatomic, strong) UITextField* stateField;
@property (nonatomic, strong) UILabel* statusLabel;
@property (nonatomic, strong) NSArray* actionButtons;
@end
@implementation H5GGBridgeVC

- (void)buildContent {
    self.statusLabel = H5GGLbl(@"状态: 未初始化", 10, NO, [H5GGTheme text2]);
    self.statusLabel.tag = 1;
    [self.scroll addSubview:self.statusLabel];

    NSArray* specs = @[@"初始化",@"解析符号",@"扫描状态",@"设置State",@"验证",@"安装Helper",@"执行",@"事件模板"];
    NSMutableArray* bs = [NSMutableArray array];
    for (NSInteger i = 0; i < (NSInteger)specs.count; i++) {
        UIButton* b = H5GGBtn(specs[i], i == 6 ? [H5GGTheme accent] : [H5GGTheme card2], 27);
        b.tag = 20 + i;
        [b addTarget:self action:@selector(action:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:b];
        [bs addObject:b];
    }
    self.actionButtons = bs;

    self.stateField = H5GGFld(@"lua_State 地址，如 0x16bcd1234", 28);
    self.stateField.tag = 30;
    [self.scroll addSubview:self.stateField];

    self.codeView = [[UITextView alloc] init];
    self.codeView.backgroundColor = [H5GGTheme card];
    self.codeView.textColor = [H5GGTheme text];
    self.codeView.font = [UIFont fontWithName:@"Menlo" size:11] ?: [H5GGTheme font:11 bold:NO];
    self.codeView.text = @"local e = game:eventBarn():AddEventByMetaName(\"AvatarChargeEnergy\")\ne:addAmount(1.0); e:duration(1.0); e:chargeBreath(true); e:Start(0)";
    self.codeView.autocapitalizationType = UITextAutocapitalizationTypeNone;
    self.codeView.autocorrectionType = UITextAutocorrectionTypeNo;
    self.codeView.layer.cornerRadius = 9;
    self.codeView.layer.masksToBounds = YES;
    self.codeView.textContainerInset = UIEdgeInsetsMake(6, 6, 6, 6);
    self.codeView.tag = 40;
    [self.scroll addSubview:self.codeView];
}

- (void)action:(UIButton*)b {
    if (!h5gg) return;
    switch (b.tag - 20) {
        case 0: [h5gg luaBridgeInit:@"sky"]; break;
        case 1: [h5gg luaBridgeDlsym]; break;
        case 2: [h5gg luaBridgeScan:16]; break;
        case 3: { NSString* s = self.stateField.text; if (s.length) [h5gg luaBridgeSetState:s]; break; }
        case 4: [h5gg luaBridgeValidate]; break;
        case 5: [h5gg luaBridgeInstallHelpers]; break;
        case 6: {
            NSString* code = self.codeView.text ?: @"";
            NSString* r = [h5gg luaBridgeExec:code];
            [H5GGNativeToast show:(r.length ? r : @"已执行")];
            break;
        }
        case 7:
            self.codeView.text = @"local e = game:eventBarn():AddEventByMetaName(\"AvatarChargeEnergy\")\ne:addAmount(1.0); e:duration(1.0); e:chargeBreath(true); e:Start(0)";
            break;
    }
    [self refresh];
}

- (void)refresh {
    if (!h5gg) return;
    NSDictionary* st = [h5gg luaBridgeStatus];
    self.statusLabel.text = [NSString stringWithFormat:@"状态: %@", st.count ? [st description] : @"未初始化"];
}

- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width, h = self.view.bounds.size.height, pad = 8;
    CGFloat y = 4;
    UIButton* first = self.actionButtons.firstObject;
    CGFloat gap = 5;
    NSInteger cols = 4;
    CGFloat bw = (w - 2*pad - gap*(cols-1)) / cols;
    for (NSInteger i = 0; i < (NSInteger)self.actionButtons.count; i++) {
        UIButton* b = self.actionButtons[i];
        NSInteger r = i / cols, c = i % cols;
        b.frame = CGRectMake(pad + c*(bw+gap), y + r*(27+gap), bw, 27);
        (void)first;
    }
    y += 2 * (27 + gap) + 2;

    self.statusLabel.frame = CGRectMake(pad, y, w - 2*pad, 14); y += 16;
    self.stateField.frame = CGRectMake(pad, y, w - 2*pad, 28); y += 33;
    CGFloat codeH = MAX(90.0, h - y - 10);
    self.codeView.frame = CGRectMake(pad, y, w - 2*pad, codeH);
    self.scroll.contentSize = CGSizeMake(w, h);
}

@end

// ===========================================================================
// 10. Lua 控制台（内嵌）
// ===========================================================================
@interface H5GGConsoleVC : H5GGPageVC
@property (nonatomic, strong) H5GGLuaConsoleView* console;
@end
@implementation H5GGConsoleVC
- (void)buildContent {
    self.console = [[H5GGLuaConsoleView alloc] initWithFrame:CGRectZero];
    [self.view addSubview:self.console];
}
- (void)layoutContent {
    self.console.frame = CGRectMake(2, 2, self.view.bounds.size.width - 4, self.view.bounds.size.height - 4);
}
@end

// ===========================================================================
// 11. 设置（搜索范围 / 浮点误差 / 窗口 / 主题）
// ===========================================================================
@interface H5GGSettingsVC : H5GGPageVC
@property (nonatomic, strong) UITextField* fromField;
@property (nonatomic, strong) UITextField* toField;
@property (nonatomic, strong) UITextField* tolField;
@property (nonatomic, strong) UIButton* saveRangeBtn;
@property (nonatomic, strong) UISegmentedControl* themeSel;
@property (nonatomic, strong) UISlider* scaleSlider;
@property (nonatomic, strong) UILabel* scaleLabel;
@property (nonatomic, strong) UISwitch* fullSwitch;
@property (nonatomic, strong) UISwitch* followSwitch;
@property (nonatomic, strong) NSArray* actionBtns;
@end

@implementation H5GGSettingsVC

- (void)buildContent {
    CGFloat pad = 8;

    UILabel* h1 = H5GGLbl(@"搜索范围", 12, YES, [H5GGTheme accent2]);
    h1.tag = 1; [self.scroll addSubview:h1];

    self.fromField = H5GGFld(@"下限 0x0", 28); self.fromField.tag = 2; [self.scroll addSubview:self.fromField];
    self.toField = H5GGFld(@"上限 0x200000000", 28); self.toField.tag = 3; [self.scroll addSubview:self.toField];
    self.saveRangeBtn = H5GGBtn(@"保存范围", [H5GGTheme accent], 28);
    self.saveRangeBtn.tag = 4;
    [self.saveRangeBtn addTarget:self action:@selector(saveRange) forControlEvents:UIControlEventTouchUpInside];
    [self.scroll addSubview:self.saveRangeBtn];

    UILabel* h2 = H5GGLbl(@"浮点误差", 12, YES, [H5GGTheme accent2]);
    h2.tag = 5; [self.scroll addSubview:h2];
    self.tolField = H5GGFld(@"如 0.01", 28); self.tolField.tag = 6; [self.scroll addSubview:self.tolField];
    UIButton* applyTol = H5GGBtn(@"应用", [H5GGTheme card2], 28);
    applyTol.tag = 7;
    [applyTol addTarget:self action:@selector(applyTolerance) forControlEvents:UIControlEventTouchUpInside];
    [self.scroll addSubview:applyTol];

    UILabel* h3 = H5GGLbl(@"窗口与外观", 12, YES, [H5GGTheme accent2]);
    h3.tag = 8; [self.scroll addSubview:h3];

    self.scaleLabel = H5GGLbl(@"60%", 10, NO, [H5GGTheme accent2]);
    self.scaleLabel.tag = 9; self.scaleLabel.textAlignment = NSTextAlignmentRight;
    [self.scroll addSubview:self.scaleLabel];

    self.scaleSlider = [[UISlider alloc] init];
    self.scaleSlider.minimumValue = 20; self.scaleSlider.maximumValue = 100;
    self.scaleSlider.value = gWindowLayout.scalePercent;
    self.scaleSlider.tintColor = [H5GGTheme accent];
    self.scaleSlider.tag = 10;
    [self.scaleSlider addTarget:self action:@selector(scaleChanged) forControlEvents:UIControlEventValueChanged];
    [self.scroll addSubview:self.scaleSlider];

    self.fullSwitch = [[UISwitch alloc] init];
    self.fullSwitch.on = gWindowLayout.fullscreen;
    self.fullSwitch.onTintColor = [H5GGTheme accent];
    self.fullSwitch.transform = CGAffineTransformMakeScale(0.78, 0.78);
    self.fullSwitch.tag = 11;
    [self.fullSwitch addTarget:self action:@selector(fullChanged) forControlEvents:UIControlEventValueChanged];
    [self.scroll addSubview:self.fullSwitch];

    UILabel* fullLab = H5GGLbl(@"全屏模式", 11, NO, [H5GGTheme text]);
    fullLab.tag = 12; [self.scroll addSubview:fullLab];

    self.followSwitch = [[UISwitch alloc] init];
    self.followSwitch.on = gWindowLayout.followOrientation;
    self.followSwitch.onTintColor = [H5GGTheme accent];
    self.followSwitch.transform = CGAffineTransformMakeScale(0.78, 0.78);
    self.followSwitch.tag = 13;
    [self.followSwitch addTarget:self action:@selector(followChanged) forControlEvents:UIControlEventValueChanged];
    [self.scroll addSubview:self.followSwitch];

    UILabel* followLab = H5GGLbl(@"跟随横竖屏", 11, NO, [H5GGTheme text]);
    followLab.tag = 14; [self.scroll addSubview:followLab];

    self.themeSel = [[UISegmentedControl alloc] initWithItems:@[@"深色", @"浅色", @"系统"]];
    self.themeSel.selectedSegmentIndex = [H5GGTheme style];
    self.themeSel.tintColor = [H5GGTheme accent];
    self.themeSel.tag = 15;
    [self.themeSel addTarget:self action:@selector(themeChanged) forControlEvents:UIControlEventValueChanged];
    [self.scroll addSubview:self.themeSel];

    NSArray* specs = @[@"复位窗口", @"显示悬浮球", @"隐藏面板", @"关于"];
    NSMutableArray* acts = [NSMutableArray array];
    for (NSInteger i = 0; i < (NSInteger)specs.count; i++) {
        UIButton* b = H5GGBtn(specs[i], [H5GGTheme card2], 28);
        b.tag = 60 + i;
        [b addTarget:self action:@selector(action:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:b];
        [acts addObject:b];
    }
    self.actionBtns = acts;

    [self refresh];
}

- (void)refresh {
    NSDictionary* cfg = h5gg ? [h5gg getSearchRange] : @{@"from":@"0x0", @"to":@"0x200000000"};
    self.fromField.text = cfg[@"from"];
    self.toField.text = cfg[@"to"];
    self.tolField.text = h5gg ? [NSString stringWithFormat:@"%.4f", h5gg.globalFloatTolerance] : @"0";
    self.scaleLabel.text = [NSString stringWithFormat:@"%d%%", (int)self.scaleSlider.value];
    self.fullSwitch.on = gWindowLayout.fullscreen;
    self.followSwitch.on = gWindowLayout.followOrientation;
}

- (void)saveRange {
    if (!h5gg) return;
    [h5gg setSearchRangeFrom:self.fromField.text to:self.toField.text];
    [H5GGNativeToast show:@"搜索范围已保存"];
    [self refresh];
}

- (void)applyTolerance {
    if (!h5gg) return;
    [h5gg setFloatTolerance:self.tolField.text ?: @"0"];
    [H5GGNativeToast show:@"浮点误差已应用"];
    [self refresh];
}

- (void)themeChanged {
    [H5GGTheme setStyle:(H5GGThemeStyle)self.themeSel.selectedSegmentIndex];
    if (self.owner && [self.owner respondsToSelector:@selector(refreshAll)])
        [self.owner performSelector:@selector(refreshAll)];
}
- (void)scaleChanged {
    self.scaleLabel.text = [NSString stringWithFormat:@"%d%%", (int)self.scaleSlider.value];
    [H5GGWindowManager applyLayoutWithScale:self.scaleSlider.value fullscreen:self.fullSwitch.on];
}
- (void)fullChanged {
    [H5GGWindowManager applyLayoutWithScale:self.scaleSlider.value fullscreen:self.fullSwitch.on];
}
- (void)followChanged { gWindowLayout.followOrientation = self.followSwitch.on; }

- (void)action:(UIButton*)b {
    switch (b.tag - 60) {
        case 0: [H5GGWindowManager reset]; self.scaleSlider.value = 60; self.scaleLabel.text = @"60%"; self.fullSwitch.on = NO; break;
        case 1: showFloatWindow(YES); break;
        case 2: showFloatWindow(NO); break;
        case 3: [H5GGNativeToast show:[NSString stringWithFormat:@"H5GG Optimized v%@\n优化内存引擎 · ggLua · 宿主桥接 · 液态玻璃 UI", @H5GG_VERSION]]; break;
    }
}

- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width, pad = 8;
    BOOL land = w > self.view.bounds.size.height;
    CGFloat colW = land ? (w - 3*pad) / 2.0 : (w - 2*pad);
    CGFloat y = 4;

    UIView* h1 = [self.scroll viewWithTag:1]; h1.frame = CGRectMake(pad, y, colW, 16); y += 19;
    CGFloat half = (colW - 6) / 2.0;
    self.fromField.frame = CGRectMake(pad, y, half, 28);
    self.toField.frame = CGRectMake(pad + half + 6, y, half, 28);
    self.saveRangeBtn.frame = CGRectMake(pad, y + 33, colW, 28);
    CGFloat leftBottom = y + 33 + 28;

    // 右列（横屏）/ 续行（竖屏）
    CGFloat y2 = (land ? 4 : leftBottom + 12);
    CGFloat x2 = land ? (pad * 2 + colW) : pad;

    UIView* h2 = [self.scroll viewWithTag:5]; h2.frame = CGRectMake(x2, y2, colW, 16); y2 += 19;
    self.tolField.frame = CGRectMake(x2, y2, colW - 58, 28);
    UIView* applyTol = [self.scroll viewWithTag:7];
    applyTol.frame = CGRectMake(x2 + colW - 52, y2, 52, 28);
    y2 += 36;

    UIView* h3 = [self.scroll viewWithTag:8]; h3.frame = CGRectMake(x2, y2, colW, 16); y2 += 19;

    self.scaleLabel.frame = CGRectMake(x2 + colW - 46, y2, 46, 14);
    self.scaleSlider.frame = CGRectMake(x2, y2 + 2, colW - 52, 24); y2 += 30;

    UIView* fullLab = [self.scroll viewWithTag:12];
    fullLab.frame = CGRectMake(x2, y2, colW - 60, 24);
    self.fullSwitch.center = CGPointMake(x2 + colW - 24, y2 + 12); y2 += 30;

    UIView* followLab = [self.scroll viewWithTag:14];
    followLab.frame = CGRectMake(x2, y2, colW - 60, 24);
    self.followSwitch.center = CGPointMake(x2 + colW - 24, y2 + 12); y2 += 30;

    self.themeSel.frame = CGRectMake(x2, y2, colW, 28); y2 += 34;

    // 操作按钮：横屏放右列底部，竖屏接在下面
    CGFloat by = land ? MAX(y2, y + 33 + 28 + 12) : y2;
    CGFloat bx = land ? x2 : pad;
    CGFloat gap = 6, bw = (colW - gap) / 2.0;
    for (NSInteger i = 0; i < (NSInteger)self.actionBtns.count; i++) {
        UIView* b = self.actionBtns[i];
        NSInteger r = i / 2, c = i % 2;
        b.frame = CGRectMake(bx + c*(bw+gap), by + r*(28+gap), bw, 28);
    }

    CGFloat contentH = MAX(leftBottom, by + 2*(28+gap)) + 60;
    self.scroll.contentSize = CGSizeMake(w, contentH);
}
@end

// ===========================================================================
// 12. Toast
// ===========================================================================
@implementation H5GGNativeToast
+ (void)show:(NSString*)text {
    H5GGOnMain(^{
        UIWindow* host = H5GGAlertHostWindow();
        if (!host) return;
        // 复用同一个 toast，避免叠加
        for (UIView* v in host.subviews) {
            if ([v isKindOfClass:[H5GGNativeToast class]]) [v removeFromSuperview];
        }
        H5GGNativeToast* toast = [[H5GGNativeToast alloc] init];
        toast.backgroundColor = [[H5GGTheme card] colorWithAlphaComponent:0.96];
        toast.layer.cornerRadius = 11;
        toast.layer.borderWidth = 0.6;
        toast.layer.borderColor = [[H5GGTheme accent2] colorWithAlphaComponent:0.5].CGColor;
        toast.userInteractionEnabled = NO;
        UILabel* l = H5GGLbl(text, 11, NO, [H5GGTheme text]);
        l.textAlignment = NSTextAlignmentCenter;
        l.tag = 1;
        [toast addSubview:l];
        CGFloat maxW = host.bounds.size.width - 50;
        CGSize sz = [l sizeThatFits:CGSizeMake(maxW - 20, CGFLOAT_MAX)];
        CGFloat tw = MIN(maxW, sz.width + 20), th = sz.height + 16;
        [host addSubview:toast];
        toast.frame = CGRectMake((host.bounds.size.width - tw)/2,
                                 host.bounds.size.height - th - 70, tw, th);
        l.frame = CGRectMake(10, 8, tw - 20, th - 16);
        toast.alpha = 0;
        toast.transform = CGAffineTransformMakeScale(0.94, 0.94);
        [UIView animateWithDuration:0.16 animations:^{
            toast.alpha = 1; toast.transform = CGAffineTransformIdentity;
        } completion:^(BOOL f) {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.6 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                [UIView animateWithDuration:0.22 animations:^{ toast.alpha = 0; }
                                 completion:^(BOOL f2){ [toast removeFromSuperview]; }];
            });
        }];
    });
}
@end

// ===========================================================================
// 13. 根控制器（自适应：竖屏底部胶囊 / 横屏左侧导轨）
// ===========================================================================
@interface H5GGTabBarController : FloatController
@property (nonatomic, strong) H5GGGlassTabBar* tabBar;
@property (nonatomic, strong) UIView* header;
@property (nonatomic, strong) UIVisualEffectView* headerGlass;
@property (nonatomic, strong) UIView* headerShell;
@property (nonatomic, strong) NSArray<H5GGPageVC*>* pages;
@property (nonatomic, assign) NSInteger currentTab;
@property (nonatomic, assign) BOOL switching;
@property (nonatomic, strong) UIView* panel;
- (void)switchToTab:(NSNumber*)idx;
- (void)refreshAll;
@end

@implementation H5GGTabBarController

- (BOOL)shouldAutorotate { return YES; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations {
    if (PGVSharedData && PGVSharedData->followCurrentOrientation)
        return (UIInterfaceOrientationMask)(1 << PGVSharedData->curOrientation);
    return UIInterfaceOrientationMaskAll;
}
- (UIInterfaceOrientation)preferredInterfaceOrientationForPresentation {
    if (PGVSharedData && PGVSharedData->followCurrentOrientation)
        return (UIInterfaceOrientation)PGVSharedData->curOrientation;
    return UIInterfaceOrientationPortrait;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = [UIColor clearColor];

    UIView* panel = [[UIView alloc] initWithFrame:CGRectZero];
    panel.backgroundColor = [H5GGTheme bg];
    panel.layer.cornerRadius = 14;
    panel.layer.masksToBounds = YES;
    panel.layer.borderWidth = 0.6;
    panel.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.14].CGColor;
    [self.view addSubview:panel];
    self.panel = panel;
    gNativePanel = panel;

    // 顶栏
    UIView* header = [[UIView alloc] init];
    header.backgroundColor = [UIColor clearColor];
    [panel addSubview:header];
    self.header = header;

    UIVisualEffectView* hg = nil;
    UIView* hshell = H5GGMakeGlassContainer(NO, 10, &hg);
    hshell.layer.shadowOpacity = 0.0;
    [header addSubview:hshell];
    self.headerShell = hshell;
    self.headerGlass = hg;

    UILabel* title = H5GGLbl(@"H5GG Workbench", 12, YES, [H5GGTheme accent2]);
    title.tag = 1; [hg.contentView addSubview:title];

    NSArray* ctlSpecs = @[@"─", @"▢", @"✕"];
    for (int i = 0; i < 3; i++) {
        UIButton* b = H5GGBtn(ctlSpecs[i], [UIColor colorWithWhite:1.0 alpha:0.08], 22);
        [b setTitleColor:[H5GGTheme text] forState:UIControlStateNormal];
        b.titleLabel.font = [H5GGTheme font:13 bold:YES];
        b.tag = 300 + i;
        [b addTarget:self action:@selector(headerAction:) forControlEvents:UIControlEventTouchUpInside];
        [hg.contentView addSubview:b];
    }

    UIPanGestureRecognizer* pan = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(panPanel:)];
    pan.maximumNumberOfTouches = 1;
    [header addGestureRecognizer:pan];

    // 分页
    H5GGHomeVC* home = [[H5GGHomeVC alloc] init];
    H5GGSearchVC* search = [[H5GGSearchVC alloc] init];
    H5GGScriptVC* script = [[H5GGScriptVC alloc] init];
    H5GGBridgeVC* bridge = [[H5GGBridgeVC alloc] init];
    H5GGConsoleVC* console = [[H5GGConsoleVC alloc] init];
    H5GGSettingsVC* settings = [[H5GGSettingsVC alloc] init];
    self.pages = @[home, search, script, bridge, console, settings];
    for (H5GGPageVC* p in self.pages) {
        p.owner = self;
        [self addChildViewController:p];
        [panel addSubview:p.view];
        [p didMoveToParentViewController:self];
    }

    // 玻璃 TabBar
    self.tabBar = [[H5GGGlassTabBar alloc] initWithTitles:@[@"主页",@"搜索",@"脚本",@"桥接",@"控制台",@"设置"]
                                                   icons:@[@"house.fill",@"magnifyingglass",
                                                           @"chevron.left.forwardslash.chevron.right",
                                                           @"link.circle.fill",@"terminal.fill",@"gearshape.fill"]];
    __weak H5GGTabBarController* weakSelf = self;
    self.tabBar.onSelect = ^(NSInteger idx){
        H5GGTabBarController* ss = weakSelf;
        if (!ss || ss.switching) return;
        [ss showTab:idx];
    };
    [panel addSubview:self.tabBar];

    [self showTab:0];
}

- (void)headerAction:(UIButton*)b {
    switch (b.tag - 300) {
        case 0: showFloatWindow(NO); break;
        case 1: [H5GGWindowManager applyLayoutWithScale:gWindowLayout.scalePercent fullscreen:!gWindowLayout.fullscreen]; break;
        case 2: showFloatWindow(NO); break;
    }
}

- (void)panPanel:(UIPanGestureRecognizer*)pan {
    CGPoint t = [pan translationInView:self.view];
    CGPoint c = self.panel.center;
    c.x += t.x; c.y += t.y;
    CGFloat halfW = self.panel.bounds.size.width/2, halfH = self.panel.bounds.size.height/2;
    c.x = MAX(halfW, MIN(self.view.bounds.size.width - halfW, c.x));
    c.y = MAX(halfH, MIN(self.view.bounds.size.height - halfH, c.y));
    self.panel.center = c;
    if (PGVSharedData) PGVSharedData->floatMenuRect = self.panel.frame;
    gWindowLayout.userRect = self.panel.frame;
    gWindowLayout.hasUserRect = YES;
    [pan setTranslation:CGPointZero inView:self.view];
}

- (void)switchToTab:(NSNumber*)idx { [self showTab:idx.integerValue]; }

- (void)showTab:(NSInteger)idx {
    if (idx < 0 || idx >= (NSInteger)self.pages.count) idx = 0;
    self.currentTab = idx;
    if (self.tabBar.selectedIndex != idx) {
        self.switching = YES;
        self.tabBar.selectedIndex = idx;
        self.switching = NO;
    }
    for (NSInteger i = 0; i < (NSInteger)self.pages.count; i++) {
        self.pages[i].view.hidden = (i != idx);
        if (i == idx) [self.pages[i] refresh];
    }
    [self.view setNeedsLayout];
}

- (void)refreshAll {
    for (H5GGPageVC* p in self.pages) [p refresh];
    if (self.panel) self.panel.backgroundColor = [H5GGTheme bg];
    [self.tabBar updateStyles];
    [self.view setNeedsLayout];
}

- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    CGRect vb = self.view.bounds;
    if (CGRectIsEmpty(self.panel.frame)) {
        self.panel.frame = [H5GGWindowManager computeRectForSize:vb.size];
        gWindowLayout.lastAppliedRect = self.panel.frame;
        if (PGVSharedData) PGVSharedData->floatMenuRect = self.panel.frame;
    }

    CGFloat pw = self.panel.bounds.size.width, ph = self.panel.bounds.size.height;
    BOOL land = pw > ph;
    self.tabBar.vertical = land;

    CGFloat headerH = 32;
    self.header.frame = CGRectMake(6, 4, pw - 12, headerH);
    self.headerShell.frame = self.header.bounds;
    self.headerGlass.frame = self.headerShell.bounds;

    UIView* title = [self.headerGlass.contentView viewWithTag:1];
    title.frame = CGRectMake(10, (headerH - 16)/2, pw - 130, 16);
    for (int i = 0; i < 3; i++) {
        UIView* b = [self.headerGlass.contentView viewWithTag:300 + i];
        b.frame = CGRectMake(self.header.bounds.size.width - 28 - (2 - i) * 28, (headerH - 22)/2, 24, 22);
    }

    if (land) {
        CGFloat railW = 56;
        self.tabBar.frame = CGRectMake(5, headerH + 8, railW, ph - headerH - 16);
        for (H5GGPageVC* p in self.pages) {
            p.view.frame = CGRectMake(railW + 8, headerH + 6, pw - railW - 14, ph - headerH - 12);
            p.scroll.contentInset = UIEdgeInsetsMake(2, 0, 8, 0);
        }
    } else {
        CGFloat tabH = 48;
        self.tabBar.frame = CGRectMake(8, ph - tabH - 6, pw - 16, tabH);
        for (H5GGPageVC* p in self.pages) {
            p.view.frame = CGRectMake(0, headerH + 6, pw, ph - headerH - 6);
            // 底部留出浮动胶囊的高度，避免最后一行控件被遮住
            p.scroll.contentInset = UIEdgeInsetsMake(2, 0, tabH + 12, 0);
        }
    }

    CALayer* hl = nil;
    for (CALayer* l in self.headerGlass.contentView.layer.sublayers)
        if ([l.name isEqualToString:@"h5ggGlassHL"]) { hl = l; break; }
    if (hl) hl.frame = CGRectMake(0, 0, self.header.bounds.size.width, headerH);
}

@end

// ===========================================================================
// 14. 安装入口
// ===========================================================================
static H5GGTabBarController* gTabController = nil;

static void H5GGInstallNativeUI(UIWindow* win, H5GGTabBarController* rootVC)
{
    gTabController = rootVC;
    win.rootViewController = rootVC;
    if (@available(iOS 9.0, *)) [rootVC loadViewIfNeeded];

    rootVC.panel.frame = [H5GGWindowManager computeRectForSize:win.frame.size];
    gWindowLayout.lastAppliedRect = rootVC.panel.frame;
    gNativePanel = rootVC.panel;
    if (PGVSharedData) PGVSharedData->floatMenuRect = rootVC.panel.frame;

    // 控制台输出重定向到内嵌控制台（主线程）
    H5GGConsoleVC* cv = (H5GGConsoleVC*)rootVC.pages[4];
    if (cv.console && h5gg.luaEngine) {
        __weak H5GGLuaConsoleView* wc = cv.console;
        h5gg.luaEngine.outputHandler = ^(NSString* line) {
            dispatch_async(dispatch_get_main_queue(), ^{ [wc appendLine:line isError:NO]; });
        };
    }
}

#endif /* H5GG_NativeUI_h */
