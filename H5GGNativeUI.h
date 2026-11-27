//
//  H5GGNativeUI.h
//  H5GG Optimized —— VansonMod 风格原生 UI（液态玻璃 Tab / 横竖屏自适应）
//
//  设计目标：
//   1) 彻底替换原版 UIWebView 单悬浮窗布局，改为原生 UITabBar 风格多页面工作台；
//   2) 6 个 Tab：主页 / 内存搜索 / Lua 脚本(H5) / 宿主桥接 / Lua 控制台 / 设置；
//   3) Tab 栏使用"液态玻璃"效果：iOS 26+ 运行时 UIGlassEffect，低版本回退系统毛玻璃；
//   4) 全面自适应横竖屏、iPad 分屏 / Stage Manager：面板矩形由 WindowManager 重算，
//      内部控件基于 layoutSubviews 流式重排；
//   5) 所有引擎功能与 h5gg.* / gg.* JS API 完全保留（脚本 Tab 内嵌原 H5 菜单）。
//
//  本文件由 Tweak.mm 在 h5gg.h / LuaConsole.h 之后 #include（同一翻译单元）。
//

#ifndef H5GG_NativeUI_h
#define H5GG_NativeUI_h

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <objc/runtime.h>

#pragma GCC diagnostic ignored "-Wnullability-completeness"
#pragma GCC diagnostic ignored "-Wobjc-protocol-method-implementation"
#pragma GCC diagnostic ignored "-Wundeclared-selector"
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#pragma GCC diagnostic ignored "-Wunsupported-availability-guard"

// 由 Tweak.mm / 其它头文件提供
extern h5ggEngine* h5gg;
extern UIWindow* floatWindow;
extern FloatMenu* floatH5;
extern GVData* PGVSharedData;
extern UIView* gNativePanel;          // 悬浮面板容器（WindowManager 的操作目标）
void showFloatWindow(bool show);      // Tweak.mm 中的显示/隐藏入口

@class H5GGTabBarController;

// 轻量 Toast 接口前置声明（实现在本文件后部）
@interface H5GGNativeToast : UIView
+ (void)show:(NSString*)text;
@end

// ===========================================================================
// 1. 主题 —— VansonMod 风格深色 / 浅色 / 系统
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
+ (UIColor*)bg;          // 面板背景
+ (UIColor*)card;        // 卡片
+ (UIColor*)card2;       // 次级卡片
+ (UIColor*)accent;      // 主色（紫蓝）
+ (UIColor*)accent2;     // 辅色（青）
+ (UIColor*)danger;      // 红
+ (UIColor*)ok;          // 绿
+ (UIColor*)text;        // 主文字
+ (UIColor*)text2;       // 次文字
+ (UIColor*)separator;
+ (UIFont*)font:(CGFloat)size bold:(BOOL)bold;
+ (void)applyToLabel:(UILabel*)label;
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
+ (UIColor*)bg       { return [self isDark] ? [UIColor colorWithRed:0.06 green:0.07 blue:0.10 alpha:0.92]
                                            : [UIColor colorWithWhite:0.97 alpha:0.94]; }
+ (UIColor*)card     { return [self isDark] ? [UIColor colorWithRed:0.12 green:0.14 blue:0.19 alpha:0.92]
                                            : [UIColor colorWithWhite:1.0 alpha:0.9]; }
+ (UIColor*)card2    { return [self isDark] ? [UIColor colorWithRed:0.16 green:0.18 blue:0.24 alpha:0.92]
                                            : [UIColor colorWithWhite:0.94 alpha:0.9]; }
+ (UIColor*)accent   { return [UIColor colorWithRed:0.48 green:0.36 blue:0.96 alpha:1.0]; } // #7A5CF5
+ (UIColor*)accent2  { return [UIColor colorWithRed:0.13 green:0.83 blue:0.93 alpha:1.0]; } // #21D4ED
+ (UIColor*)danger   { return [UIColor colorWithRed:1.0 green:0.32 blue:0.36 alpha:1.0]; }
+ (UIColor*)ok       { return [UIColor colorWithRed:0.20 green:0.83 blue:0.44 alpha:1.0]; }
+ (UIColor*)text     { return [self isDark] ? [UIColor colorWithWhite:0.94 alpha:1.0]
                                            : [UIColor colorWithWhite:0.12 alpha:1.0]; }
+ (UIColor*)text2    { return [self isDark] ? [UIColor colorWithWhite:0.58 alpha:1.0]
                                            : [UIColor colorWithWhite:0.42 alpha:1.0]; }
+ (UIColor*)separator{ return [self isDark] ? [UIColor colorWithWhite:1.0 alpha:0.08]
                                            : [UIColor colorWithWhite:0.0 alpha:0.08]; }
+ (UIFont*)font:(CGFloat)size bold:(BOOL)bold {
    return bold ? [UIFont boldSystemFontOfSize:size] : [UIFont systemFontOfSize:size];
}
+ (void)applyToLabel:(UILabel*)label { label.textColor = [self text]; }
@end

// ===========================================================================
// 2. 液态玻璃效果工厂
//    iOS 26+ : UIGlassEffect（运行时查找，避免 13.7 SDK 无符号）
//    低版本  : UIBlurEffect system material / extraLight
// ===========================================================================
static UIVisualEffect* H5GGMakeGlassEffect(BOOL interactive)
{
    UIVisualEffect* effect = nil;
    Class glassClass = NSClassFromString(@"UIGlassEffect");   // iOS 26+
    if (glassClass) {
        @try {
            id g = [[glassClass alloc] init];
            SEL setInter = NSSelectorFromString(@"setInteractive:");
            if (interactive && [g respondsToSelector:setInter]) {
                NSInvocation* inv = [NSInvocation invocationWithMethodSignature:
                                     [glassClass instanceMethodSignatureForSelector:setInter]];
                [inv setTarget:g]; [inv setSelector:setInter];
                BOOL yes = YES; [inv setArgument:&yes atIndex:2]; [inv invoke];
            }
            // 轻微着色，贴近紫色主题
            SEL setTint = NSSelectorFromString(@"setTintColor:");
            if ([g respondsToSelector:setTint]) {
                UIColor* tint = [[H5GGTheme accent] colorWithAlphaComponent:0.18];
                NSInvocation* inv = [NSInvocation invocationWithMethodSignature:
                                     [glassClass instanceMethodSignatureForSelector:setTint]];
                [inv setTarget:g]; [inv setSelector:setTint];
                [inv setArgument:&tint atIndex:2]; [inv invoke];
            }
            effect = (UIVisualEffect*)g;
        } @catch (NSException* e) {
            NSLog(@"[H5GG] UIGlassEffect failed: %@", e.reason);
            effect = nil;
        }
    }
    if (!effect) {
        if (@available(iOS 13.0, *))
            effect = [UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemUltraThinMaterial];
        else
            effect = [UIBlurEffect effectWithStyle:UIBlurEffectStyleExtraLight];
    }
    return effect;
}

static UIVisualEffectView* H5GGMakeGlassView(BOOL interactive)
{
    UIVisualEffectView* v = [[UIVisualEffectView alloc] initWithEffect:H5GGMakeGlassEffect(interactive)];
    v.layer.cornerRadius = 16;
    v.layer.masksToBounds = YES;
    v.layer.borderWidth = 0.5;
    v.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.16].CGColor;
    return v;
}

// ===========================================================================
// 3. 通用控件工厂
// ===========================================================================
static UIButton* H5GGButton(NSString* title, UIColor* bg)
{
    UIButton* b = [UIButton buttonWithType:UIButtonTypeCustom];
    [b setTitle:title forState:UIControlStateNormal];
    [b setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
    b.titleLabel.font = [H5GGTheme font:13 bold:YES];
    b.backgroundColor = bg ?: [H5GGTheme accent];
    b.layer.cornerRadius = 10;
    b.layer.masksToBounds = YES;
    return b;
}

static UILabel* H5GGLabel(NSString* text, CGFloat size, BOOL bold)
{
    UILabel* l = [[UILabel alloc] init];
    l.text = text;
    l.font = [H5GGTheme font:size bold:bold];
    l.textColor = [H5GGTheme text];
    l.numberOfLines = 0;
    return l;
}

static UITextField* H5GGField(NSString* placeholder)
{
    UITextField* f = [[UITextField alloc] init];
    f.placeholder = placeholder;
    f.borderStyle = UITextBorderStyleRoundedRect;
    f.backgroundColor = [H5GGTheme card2];
    f.textColor = [H5GGTheme text];
    f.font = [H5GGTheme font:13 bold:NO];
    f.autocapitalizationType = UITextAutocapitalizationTypeNone;
    f.autocorrectionType = UITextAutocorrectionTypeNo;
    f.spellCheckingType = UITextSpellCheckingTypeNo;
    f.clearButtonMode = UITextFieldViewModeWhileEditing;
    return f;
}

// ===========================================================================
// 4. 液态玻璃 TabBar
// ===========================================================================
@interface H5GGGlassTabBar : UIView
@property (nonatomic, assign) NSInteger selectedIndex;
@property (nonatomic, copy) void (^onSelect)(NSInteger idx);
@property (nonatomic, strong) NSArray<NSString*>* titles;
@property (nonatomic, strong) NSArray<NSString*>* icons;
@property (nonatomic, strong) NSMutableArray<UIView*>* items;
@property (nonatomic, strong) UIView* indicator;
@property (nonatomic, strong) UIVisualEffectView* glass;
@end

@implementation H5GGGlassTabBar

- (instancetype)initWithTitles:(NSArray*)titles icons:(NSArray*)icons
{
    if (self = [super initWithFrame:CGRectZero]) {
        self.titles = titles; self.icons = icons;
        self.glass = H5GGMakeGlassView(YES);
        [self addSubview:self.glass];
        self.items = [NSMutableArray array];
        for (NSInteger i = 0; i < titles.count; i++) {
            UIView* item = [[UIView alloc] init];
            item.tag = i;
            item.userInteractionEnabled = YES;
            UITapGestureRecognizer* tap = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(itemTapped:)];
            [item addGestureRecognizer:tap];
            UIImageView* iv = [[UIImageView alloc] init];
            iv.tag = 10; iv.contentMode = UIViewContentModeScaleAspectFit;
            iv.tintColor = [H5GGTheme text2];
            NSString* iconName = icons[i];
            UIImage* img = nil;
            if (@available(iOS 13.0, *)) img = [UIImage systemImageNamed:iconName];
            if (img) iv.image = [img imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate];
            else { iv.image = nil; }
            [item addSubview:iv];
            UILabel* lab = [[UILabel alloc] init];
            lab.tag = 11; lab.text = titles[i];
            lab.font = [H5GGTheme font:10 bold:NO];
            lab.textColor = [H5GGTheme text2];
            lab.textAlignment = NSTextAlignmentCenter;
            [item addSubview:lab];
            [self.glass.contentView addSubview:item];
            [self.items addObject:item];
        }
        self.indicator = [[UIView alloc] init];
        self.indicator.backgroundColor = [H5GGTheme accent];
        self.indicator.layer.cornerRadius = 2;
        [self.glass.contentView addSubview:self.indicator];
        _selectedIndex = -1;
        [self setSelectedIndex:0];
    }
    return self;
}

- (void)itemTapped:(UITapGestureRecognizer*)tap
{
    [self setSelectedIndex:tap.view.tag];
}

- (void)setSelectedIndex:(NSInteger)selectedIndex
{
    if (_selectedIndex == selectedIndex) return;
    _selectedIndex = selectedIndex;
    [self updateStyles];
    if (self.onSelect) self.onSelect(selectedIndex);
}

- (void)updateStyles
{
    for (NSInteger i = 0; i < self.items.count; i++) {
        UIView* item = self.items[i];
        UIImageView* iv = [item viewWithTag:10];
        UILabel* lab = [item viewWithTag:11];
        BOOL sel = (i == self.selectedIndex);
        iv.tintColor = sel ? [H5GGTheme accent2] : [H5GGTheme text2];
        lab.textColor = sel ? [H5GGTheme accent2] : [H5GGTheme text2];
        lab.font = [H5GGTheme font:sel?10:10 bold:sel];
    }
}

- (void)layoutSubviews
{
    [super layoutSubviews];
    self.glass.frame = self.bounds;
    NSInteger n = self.items.count; if (!n) return;
    CGFloat w = self.bounds.size.width / n;
    CGFloat h = self.bounds.size.height;
    for (NSInteger i = 0; i < n; i++) {
        UIView* item = self.items[i];
        item.frame = CGRectMake(i*w, 0, w, h);
        UIView* iv = [item viewWithTag:10];
        UIView* lab = [item viewWithTag:11];
        CGFloat iconH = 22;
        iv.frame = CGRectMake((w-24)/2, 6, 24, iconH);
        lab.frame = CGRectMake(2, h-20, w-4, 15);
    }
    CGFloat indW = 26;
    self.indicator.frame = CGRectMake(self.selectedIndex*w + (w-indW)/2, h-3, indW, 3);
}

@end

// ===========================================================================
// 5. 页面基类 —— 基于 frame 的流式布局，随面板尺寸变化自动重排
// ===========================================================================
@interface H5GGPageVC : UIViewController
@property (nonatomic, strong) UIScrollView* scroll;
@property (nonatomic, weak) id owner;   // H5GGTabBarController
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
// 6. 主页 Tab
// ===========================================================================
@interface H5GGHomeVC : H5GGPageVC
@property (nonatomic, strong) UILabel* procLabel;
@property (nonatomic, strong) UILabel* pidLabel;
@property (nonatomic, strong) UILabel* resultLabel;
@property (nonatomic, strong) UILabel* statusLabel;
@property (nonatomic, strong) NSArray* quickButtons;
@end

@implementation H5GGHomeVC

- (void)buildContent {
    UILabel* title = H5GGLabel(@"H5GG · Mod Workbench", 19, YES);
    title.textColor = [H5GGTheme accent2];
    title.tag = 1; [self.scroll addSubview:title];

    self.statusLabel = H5GGLabel(@"引擎就绪", 12, NO);
    self.statusLabel.textColor = [H5GGTheme ok];
    self.statusLabel.tag = 2; [self.scroll addSubview:self.statusLabel];

    UIView* card = [[UIView alloc] init];
    card.backgroundColor = [H5GGTheme card];
    card.layer.cornerRadius = 14; card.tag = 3;
    [self.scroll addSubview:card];

    self.procLabel = H5GGLabel(@"目标进程: 未选择", 14, YES); self.procLabel.tag = 31; [card addSubview:self.procLabel];
    self.pidLabel  = H5GGLabel(@"PID: -", 13, NO);            self.pidLabel.tag = 32;  [card addSubview:self.pidLabel];
    self.resultLabel = H5GGLabel(@"搜索结果: 0", 13, NO);     self.resultLabel.tag = 33; [card addSubview:self.resultLabel];

    NSArray* specs = @[
        @{@"t":@"选择进程", @"i":@"app.badge"},
        @{@"t":@"内存搜索", @"i":@"magnifyingglass"},
        @{@"t":@"Lua 脚本", @"i":@"chevron.left.forwardslash.chevron.right"},
        @{@"t":@"宿主桥接", @"i":@"link.circle.fill"},
        @{@"t":@"调试控制台", @"i":@"terminal.fill"},
        @{@"t":@"窗口设置", @"i":@"gearshape.fill"},
    ];
    NSMutableArray* btns = [NSMutableArray array];
    for (int i = 0; i < specs.count; i++) {
        UIButton* b = H5GGButton(specs[i][@"t"], [H5GGTheme card2]);
        [b setTitleColor:[H5GGTheme text] forState:UIControlStateNormal];
        b.tag = 100+i;
        [b addTarget:self action:@selector(quick:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:b];
        [btns addObject:b];
    }
    self.quickButtons = btns;

    UILabel* foot = H5GGLabel(@"H5GG Optimized · Vanson UI · arm64", 11, NO);
    foot.textColor = [H5GGTheme text2]; foot.tag = 4;
    [self.scroll addSubview:foot];
}

- (void)quick:(UIButton*)b {
    NSInteger idx = b.tag - 100;
    if (self.owner && [self.owner respondsToSelector:@selector(switchToTab:)])
        [self.owner performSelector:@selector(switchToTab:) withObject:@(idx==0?1:idx)];
}

- (void)refresh {
    NSString* pname = @"未选择";
    NSString* pid = @"-";
    if (h5gg && h5gg.targetpid) {
        pid = [NSString stringWithFormat:@"%d", h5gg.targetpid];
        pname = [NSString stringWithFormat:@"进程 %d", h5gg.targetpid];
    }
    self.procLabel.text = [NSString stringWithFormat:@"目标进程: %@", pname];
    self.pidLabel.text = [NSString stringWithFormat:@"PID: %@", pid];
    long cnt = h5gg ? [h5gg getResultsCount] : 0;
    self.resultLabel.text = [NSString stringWithFormat:@"搜索结果: %ld", cnt];
    self.statusLabel.text = h5gg ? @"● 引擎就绪" : @"● 引擎未初始化";
    self.statusLabel.textColor = h5gg ? [H5GGTheme ok] : [H5GGTheme danger];
}

- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width;
    CGFloat pad = 12;
    CGFloat y = 10;
    UIView* title = [self.scroll viewWithTag:1]; title.frame = CGRectMake(pad, y, w-2*pad, 26); y += 30;
    self.statusLabel.frame = CGRectMake(pad, y, w-2*pad, 18); y += 22;

    UIView* card = [self.scroll viewWithTag:3];
    card.frame = CGRectMake(pad, y, w-2*pad, 92);
    self.procLabel.frame = CGRectMake(12, 12, card.bounds.size.width-24, 22);
    self.pidLabel.frame  = CGRectMake(12, 40, card.bounds.size.width-24, 20);
    self.resultLabel.frame = CGRectMake(12, 64, card.bounds.size.width-24, 20);
    y += 92 + 12;

    NSInteger cols = (w > 420) ? 3 : 2;
    CGFloat gap = 8;
    CGFloat bw = (w - 2*pad - gap*(cols-1)) / cols;
    CGFloat bh = 46;
    for (NSInteger i = 0; i < self.quickButtons.count; i++) {
        NSInteger r = i / cols, c = i % cols;
        UIButton* b = self.quickButtons[i];
        b.frame = CGRectMake(pad + c*(bw+gap), y + r*(bh+gap), bw, bh);
    }
    y += ((self.quickButtons.count + cols - 1)/cols) * (bh+gap) + 6;

    UIView* foot = [self.scroll viewWithTag:4]; foot.frame = CGRectMake(pad, y, w-2*pad, 20); y += 24;
    self.scroll.contentSize = CGSizeMake(w, y);
}

@end

// ===========================================================================
// 7. 内存搜索 Tab
// ===========================================================================
@interface H5GGSearchVC : H5GGPageVC <UITextFieldDelegate, UITableViewDataSource, UITableViewDelegate>
@property (nonatomic, strong) UITextField* valueField;
@property (nonatomic, strong) UITextField* typeField;
@property (nonatomic, strong) UITextField* rangeField;
@property (nonatomic, strong) NSArray* typeOptions;
@property (nonatomic, strong) UISegmentedControl* typeSelect;
@property (nonatomic, strong) UILabel* countLabel;
@property (nonatomic, strong) UITableView* resultTable;
@property (nonatomic, strong) NSArray* results;
@property (nonatomic, strong) UITextField* editField;
@property (nonatomic, strong) NSArray* procs;
@property (nonatomic, strong) UITableView* procTable;
@property (nonatomic, assign) BOOL showingProcs;
@end

@implementation H5GGSearchVC

- (void)buildContent {
    CGFloat pad = 12;
    UILabel* h = H5GGLabel(@"内存搜索", 16, YES); h.tag = 1; [self.scroll addSubview:h];

    UIButton* pickProc = H5GGButton(@"选择目标进程 ▸", [H5GGTheme accent]);
    [pickProc addTarget:self action:@selector(pickProc) forControlEvents:UIControlEventTouchUpInside];
    pickProc.tag = 2; [self.scroll addSubview:pickProc];

    self.valueField = H5GGField(@"数值，如 100 或 1.5"); [self.scroll addSubview:self.valueField];
    self.rangeField = H5GGField(@"范围(可选) 如 0x1000-0x2000"); [self.scroll addSubview:self.rangeField];

    self.typeSelect = [[UISegmentedControl alloc] initWithItems:@[@"I32",@"F32",@"I64",@"F64",@"U32"]];
    self.typeSelect.selectedSegmentIndex = 0;
    self.typeSelect.tintColor = [H5GGTheme accent];
    [self.scroll addSubview:self.typeSelect];

    NSArray* specs = @[@"搜索", @"邻近", @"全部改", @"清空"];
    for (int i = 0; i < specs.count; i++) {
        UIButton* b = H5GGButton(specs[i], i==0?[H5GGTheme accent]:[H5GGTheme card2]);
        [b setTitleColor:i==0?[UIColor whiteColor]:[H5GGTheme text] forState:UIControlStateNormal];
        b.tag = 10+i;
        [b addTarget:self action:@selector(action:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:b];
    }

    self.countLabel = H5GGLabel(@"结果: 0", 12, NO);
    self.countLabel.textColor = [H5GGTheme text2];
    [self.scroll addSubview:self.countLabel];

    self.resultTable = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStylePlain];
    self.resultTable.dataSource = self; self.resultTable.delegate = self;
    self.resultTable.backgroundColor = [H5GGTheme card];
    self.resultTable.separatorColor = [H5GGTheme separator];
    self.resultTable.layer.cornerRadius = 10;
    self.resultTable.tag = 30;
    [self.scroll addSubview:self.resultTable];

    self.editField = H5GGField(@"新值(点结果行后写入)"); [self.scroll addSubview:self.editField];
    UIButton* write = H5GGButton(@"写入选中", [H5GGTheme ok]);
    [write addTarget:self action:@selector(writeValue) forControlEvents:UIControlEventTouchUpInside];
    write.tag = 40; [self.scroll addSubview:write];

    self.procTable = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStylePlain];
    self.procTable.dataSource = self; self.procTable.delegate = self;
    self.procTable.backgroundColor = [H5GGTheme card];
    self.procTable.layer.cornerRadius = 10;
    self.procTable.hidden = YES;
    self.procTable.tag = 50;
    [self.view addSubview:self.procTable];  // 浮在页面上
}

- (NSString*)currentType {
    NSArray* types = @[@"I32",@"F32",@"I64",@"F64",@"U32"];
    NSInteger i = self.typeSelect.selectedSegmentIndex;
    return (i>=0 && i<types.count) ? types[i] : @"I32";
}

- (void)action:(UIButton*)b {
    if (!h5gg) return;
    switch (b.tag - 10) {
        case 0: { // 搜索
            NSString* v = self.valueField.text ?: @"";
            NSString* r = self.rangeField.text ?: @"0";
            NSArray* comps = [r componentsSeparatedByString:@"-"];
            NSString* from = comps.count>0 ? comps[0] : @"0";
            NSString* to = comps.count>1 ? comps[1] : @"0";
            [h5gg searchNumber:v param2:[self currentType] param3:from param4:to];
            break;
        }
        case 1: { // 邻近
            [h5gg searchNearby:self.valueField.text ?: @"" param2:[self currentType] param3:@"0x1000"];
            break;
        }
        case 2: { // 全部改
            [h5gg editAll:self.editField.text ?: @"" param3:[self currentType]];
            break;
        }
        case 3: [h5gg clearResults]; break;
    }
    [self refresh];
}

- (void)writeValue {
    if (!h5gg) return;
    NSIndexPath* ip = [self.resultTable indexPathForSelectedRow];
    if (!ip || ip.row >= self.results.count) return;
    NSDictionary* item = self.results[ip.row];
    [h5gg setValue:item[@"address"] param2:self.editField.text ?: @"" param3:item[@"type"] ?: [self currentType]];
    [self refresh];
}

- (void)pickProc {
    self.procs = getRunningProcess() ?: @[];
    self.showingProcs = !self.showingProcs;
    self.procTable.hidden = !self.showingProcs;
    if (self.showingProcs) [self.procTable reloadData];
}

- (void)refresh {
    if (!h5gg) { self.results = @[]; }
    else {
        long cnt = [h5gg getResultsCount];
        self.results = [h5gg getResults:(int)MIN(cnt, 300) param1:0] ?: @[];
    }
    self.countLabel.text = [NSString stringWithFormat:@"结果: %lu", (unsigned long)self.results.count];
    [self.resultTable reloadData];
}

#pragma mark - table
- (NSInteger)tableView:(UITableView*)tv numberOfRowsInSection:(NSInteger)s {
    return tv==self.procTable ? self.procs.count : self.results.count;
}
- (UITableViewCell*)tableView:(UITableView*)tv cellForRowAtIndexPath:(NSIndexPath*)ip {
    static NSString* cid = @"cell";
    UITableViewCell* cell = [tv dequeueReusableCellWithIdentifier:cid];
    if (!cell) cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleSubtitle reuseIdentifier:cid];
    cell.textLabel.textColor = [H5GGTheme text];
    cell.detailTextLabel.textColor = [H5GGTheme text2];
    cell.backgroundColor = [H5GGTheme card];
    if (tv==self.procTable) {
        NSDictionary* p = self.procs[ip.row];
        cell.textLabel.text = p[@"name"] ?: @"?";
        cell.detailTextLabel.text = [NSString stringWithFormat:@"PID %@", p[@"pid"] ?: @"-"];
    } else {
        NSDictionary* r = self.results[ip.row];
        cell.textLabel.text = [NSString stringWithFormat:@"%@  =  %@", r[@"address"] ?: @"?", r[@"value"] ?: @"?"];
        cell.detailTextLabel.text = r[@"type"] ?: @"";
    }
    return cell;
}
- (void)tableView:(UITableView*)tv didSelectRowAtIndexPath:(NSIndexPath*)ip {
    if (tv==self.procTable) {
        if (h5gg) [h5gg setTargetProc:[self.procs[ip.row][@"pid"] intValue]];
        [self pickProc];
    } else {
        NSDictionary* r = self.results[ip.row];
        self.editField.text = r[@"value"];
    }
}

- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width, h = self.view.bounds.size.height;
    CGFloat pad = 12, y = 8;
    UIView* hd = [self.scroll viewWithTag:1]; hd.frame = CGRectMake(pad,y,w-2*pad,24); y+=28;
    UIView* pick = [self.scroll viewWithTag:2]; pick.frame = CGRectMake(pad,y,w-2*pad,38); y+=44;
    self.valueField.frame = CGRectMake(pad,y,w-2*pad,34); y+=40;
    self.rangeField.frame = CGRectMake(pad,y,w-2*pad,34); y+=40;
    self.typeSelect.frame = CGRectMake(pad,y,w-2*pad,30); y+=38;
    CGFloat bw = (w-2*pad-3*6)/4;
    for (int i=0;i<4;i++) { UIView* b=[self.scroll viewWithTag:10+i]; b.frame=CGRectMake(pad+i*(bw+6),y,bw,34); }
    y+=42;
    self.countLabel.frame = CGRectMake(pad,y,w-2*pad,18); y+=22;
    CGFloat tableH = MAX(90, h - y - 96);
    self.resultTable.frame = CGRectMake(pad,y,w-2*pad,tableH); y+=tableH+6;
    self.editField.frame = CGRectMake(pad,y,w-2*pad,32); y+=38;
    UIView* wr = [self.scroll viewWithTag:40]; wr.frame = CGRectMake(pad,y,w-2*pad,34); y+=40;
    self.scroll.contentSize = CGSizeMake(w, y);
    self.procTable.frame = CGRectMake(pad, 60, w-2*pad, MIN(self.procs.count*52+20, h-120));
}

@end

// ===========================================================================
// 8. Lua 脚本 Tab —— 内嵌原 H5 菜单（全部 h5gg.* JS API 兼容）
// ===========================================================================
@interface H5GGScriptVC : H5GGPageVC
@property (nonatomic, strong) UILabel* tip;
@end
@implementation H5GGScriptVC
- (void)buildContent {
    self.tip = H5GGLabel(@"H5 脚本工作台（完整 h5gg.* / gg.* API）", 13, YES);
    self.tip.textColor = [H5GGTheme accent2];
    [self.view addSubview:self.tip];
    if (floatH5) {
        floatH5.frame = CGRectZero;
        floatH5.backgroundColor = [H5GGTheme bg];
        [self.view addSubview:floatH5];
    }
}
- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width, h = self.view.bounds.size.height;
    self.tip.frame = CGRectMake(12, 6, w-24, 20);
    if (floatH5) floatH5.frame = CGRectMake(6, 30, w-12, h-36);
}
@end

// ===========================================================================
// 9. 宿主桥接 Tab
// ===========================================================================
@interface H5GGBridgeVC : H5GGPageVC
@property (nonatomic, strong) UITextView* codeView;
@property (nonatomic, strong) UITextField* stateField;
@property (nonatomic, strong) UILabel* statusLabel;
@property (nonatomic, strong) NSArray* actionButtons;
@end
@implementation H5GGBridgeVC

- (void)buildContent {
    CGFloat pad = 12;
    UILabel* h = H5GGLabel(@"宿主 Lua 桥接", 16, YES); h.tag=1; [self.scroll addSubview:h];
    self.statusLabel = H5GGLabel(@"状态: 未初始化", 12, NO);
    self.statusLabel.textColor = [H5GGTheme text2]; [self.scroll addSubview:self.statusLabel];

    NSArray* specs = @[@"初始化",@"解析符号",@"扫描状态",@"设置State",@"验证",@"安装Helper",@"执行",@"事件模板"];
    NSMutableArray* bs = [NSMutableArray array];
    for (int i=0;i<specs.count;i++) {
        UIButton* b = H5GGButton(specs[i], i==6?[H5GGTheme accent]:[H5GGTheme card2]);
        [b setTitleColor:i==6?[UIColor whiteColor]:[H5GGTheme text] forState:UIControlStateNormal];
        b.tag = 20+i;
        [b addTarget:self action:@selector(action:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:b]; [bs addObject:b];
    }
    self.actionButtons = bs;

    self.stateField = H5GGField(@"lua_State 地址，如 0x16bcd1234");
    [self.scroll addSubview:self.stateField];

    self.codeView = [[UITextView alloc] init];
    self.codeView.backgroundColor = [H5GGTheme card2];
    self.codeView.textColor = [H5GGTheme text];
    self.codeView.font = [UIFont fontWithName:@"Menlo" size:12] ?: [UIFont systemFontOfSize:12];
    self.codeView.text = @"local e = game:eventBarn():AddEventByMetaName(\"AvatarChargeEnergy\")\ne:addAmount(1.0); e:duration(1.0); e:chargeBreath(true); e:Start(0)";
    self.codeView.autocapitalizationType = UITextAutocapitalizationTypeNone;
    self.codeView.autocorrectionType = UITextAutocorrectionTypeNo;
    self.codeView.layer.cornerRadius = 10;
    [self.scroll addSubview:self.codeView];
}

- (void)action:(UIButton*)b {
    if (!h5gg) return;
    switch (b.tag-20) {
        case 0: [h5gg luaBridgeInit:@"sky"]; break;
        case 1: [h5gg luaBridgeDlsym]; break;
        case 2: [h5gg luaBridgeScan:16]; break;
        case 3: { NSString* s = self.stateField.text; if (s.length) [h5gg luaBridgeSetState:s]; break; }
        case 4: [h5gg luaBridgeValidate]; break;
        case 5: [h5gg luaBridgeInstallHelpers]; break;
        case 6: {
            NSString* r = [h5gg luaBridgeExec:self.codeView.text ?: @""];
            [H5GGNativeToast show:(r.length?r:@"执行成功")];
            break;
        }
        case 7:
            self.codeView.text = @"local e = game:eventBarn():AddEventByMetaName(\"AvatarChargeEnergy\")\ne:addAmount(1.0); e:duration(1.0); e:chargeBreath(true); e:Start(0)";
            break;
    }
    [self refresh];
}

- (void)refresh {
    NSDictionary* st = h5gg ? [h5gg luaBridgeStatus] : nil;
    if (st) {
        self.statusLabel.text = [NSString stringWithFormat:@"状态: %@", [st description]];
    } else self.statusLabel.text = @"状态: 未初始化";
}

- (void)layoutContent {
    CGFloat w=self.view.bounds.size.width, h=self.view.bounds.size.height, pad=12, y=8;
    UIView* hd=[self.scroll viewWithTag:1]; hd.frame=CGRectMake(pad,y,w-2*pad,24); y+=28;
    self.statusLabel.frame=CGRectMake(pad,y,w-2*pad,34); y+=40;
    NSInteger cols=4; CGFloat gap=6, bw=(w-2*pad-gap*(cols-1))/cols;
    for (int i=0;i<self.actionButtons.count;i++){ NSInteger r=i/cols,c=i%cols; UIButton* b=self.actionButtons[i]; b.frame=CGRectMake(pad+c*(bw+gap),y+r*(34+gap),bw,34); }
    y+=((self.actionButtons.count+cols-1)/cols)*(34+gap)+4;
    self.stateField.frame=CGRectMake(pad,y,w-2*pad,32); y+=38;
    self.codeView.frame=CGRectMake(pad,y,w-2*pad,MAX(120,h-y-20)); y+=MAX(120,h-y-20)+8;
    self.scroll.contentSize=CGSizeMake(w,y);
}

@end

// ===========================================================================
// 10. 控制台 Tab —— 内嵌原生 Lua 控制台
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
    self.console.frame = CGRectMake(4, 4, self.view.bounds.size.width-8, self.view.bounds.size.height-8);
}
@end

// ===========================================================================
// 11. 设置 Tab
// ===========================================================================
@interface H5GGSettingsVC : H5GGPageVC
@property (nonatomic, strong) UISegmentedControl* themeSel;
@property (nonatomic, strong) UISlider* scaleSlider;
@property (nonatomic, strong) UILabel* scaleLabel;
@property (nonatomic, strong) UISwitch* fullSwitch;
@property (nonatomic, strong) UISwitch* followSwitch;
@end
@implementation H5GGSettingsVC

- (void)buildContent {
    CGFloat pad=12;
    UILabel* h=H5GGLabel(@"设置",16,YES); h.tag=1; [self.scroll addSubview:h];

    UILabel* t1=H5GGLabel(@"外观主题",13,YES); t1.tag=2; [self.scroll addSubview:t1];
    self.themeSel=[[UISegmentedControl alloc] initWithItems:@[@"深色",@"浅色",@"跟随系统"]];
    self.themeSel.selectedSegmentIndex=[H5GGTheme style];
    self.themeSel.tintColor=[H5GGTheme accent];
    [self.themeSel addTarget:self action:@selector(themeChanged) forControlEvents:UIControlEventValueChanged];
    [self.scroll addSubview:self.themeSel];

    UILabel* t2=H5GGLabel(@"窗口缩放",13,YES); t2.tag=3; [self.scroll addSubview:t2];
    self.scaleLabel=H5GGLabel(@"60%",13,NO); self.scaleLabel.textColor=[H5GGTheme accent2]; [self.scroll addSubview:self.scaleLabel];
    self.scaleSlider=[[UISlider alloc] init];
    self.scaleSlider.minimumValue=20; self.scaleSlider.maximumValue=100;
    self.scaleSlider.value=60; self.scaleSlider.tintColor=[H5GGTheme accent];
    [self.scaleSlider addTarget:self action:@selector(scaleChanged) forControlEvents:UIControlEventValueChanged];
    [self.scroll addSubview:self.scaleSlider];

    UILabel* t3=H5GGLabel(@"全屏模式",13,YES); t3.tag=4; [self.scroll addSubview:t3];
    self.fullSwitch=[[UISwitch alloc] init];
    self.fullSwitch.on=NO; self.fullSwitch.onTintColor=[H5GGTheme accent];
    [self.fullSwitch addTarget:self action:@selector(fullChanged) forControlEvents:UIControlEventValueChanged];
    [self.scroll addSubview:self.fullSwitch];

    UILabel* t4=H5GGLabel(@"跟随横竖屏",13,YES); t4.tag=5; [self.scroll addSubview:t4];
    self.followSwitch=[[UISwitch alloc] init];
    self.followSwitch.on=YES; self.followSwitch.onTintColor=[H5GGTheme accent];
    [self.followSwitch addTarget:self action:@selector(followChanged) forControlEvents:UIControlEventValueChanged];
    [self.scroll addSubview:self.followSwitch];

    NSArray* specs=@[@"复位窗口",@"显示悬浮球",@"隐藏悬浮球",@"关于 H5GG"];
    for(int i=0;i<specs.count;i++){
        UIButton* b=H5GGButton(specs[i],[H5GGTheme card2]);
        [b setTitleColor:[H5GGTheme text] forState:UIControlStateNormal];
        b.tag=60+i; [b addTarget:self action:@selector(action:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:b];
    }
}

- (void)themeChanged {
    [H5GGTheme setStyle:(H5GGThemeStyle)self.themeSel.selectedSegmentIndex];
    if (self.owner && [self.owner respondsToSelector:@selector(refreshAll)])
        [self.owner performSelector:@selector(refreshAll)];
}
- (void)scaleChanged {
    self.scaleLabel.text=[NSString stringWithFormat:@"%d%%",(int)self.scaleSlider.value];
    [H5GGWindowManager applyLayoutWithScale:self.scaleSlider.value fullscreen:self.fullSwitch.on];
}
- (void)fullChanged {
    [H5GGWindowManager applyLayoutWithScale:self.scaleSlider.value fullscreen:self.fullSwitch.on];
}
- (void)followChanged { gWindowLayout.followOrientation = self.followSwitch.on; }

- (void)action:(UIButton*)b {
    switch(b.tag-60){
        case 0: [H5GGWindowManager reset]; self.scaleSlider.value=60; self.scaleLabel.text=@"60%"; self.fullSwitch.on=NO; break;
        case 1: showFloatWindow(YES); break;
        case 2: showFloatWindow(NO); break;
        case 3: [H5GGNativeToast show:@"H5GG Optimized · Vanson UI\n版本 8.0.0 · GPL-3.0\n仅供安全研究与逆向学习"]; break;
    }
}

- (void)layoutContent {
    CGFloat w=self.view.bounds.size.width, pad=12, y=8;
    UIView* hd=[self.scroll viewWithTag:1]; hd.frame=CGRectMake(pad,y,w-2*pad,24); y+=30;
    UIView* t1=[self.scroll viewWithTag:2]; t1.frame=CGRectMake(pad,y,w-2*pad,20); y+=24;
    self.themeSel.frame=CGRectMake(pad,y,w-2*pad,32); y+=40;
    UIView* t2=[self.scroll viewWithTag:3]; t2.frame=CGRectMake(pad,y,w-2*pad,20); y+=24;
    self.scaleLabel.frame=CGRectMake(w-pad-60,y,60,20);
    self.scaleSlider.frame=CGRectMake(pad,y+22,w-2*pad,24); y+=54;
    UIView* t3=[self.scroll viewWithTag:4]; t3.frame=CGRectMake(pad,y,w-2*pad,20);
    self.fullSwitch.frame=CGRectMake(w-pad-52,y-2,52,30); y+=36;
    UIView* t4=[self.scroll viewWithTag:5]; t4.frame=CGRectMake(pad,y,w-2*pad,20);
    self.followSwitch.frame=CGRectMake(w-pad-52,y-2,52,30); y+=40;
    NSInteger cols=2; CGFloat gap=8,bw=(w-2*pad-gap)/cols;
    for(int i=0;i<4;i++){ NSInteger r=i/cols,c=i%cols; UIView* b=[self.scroll viewWithTag:60+i]; b.frame=CGRectMake(pad+c*(bw+gap),y+r*(38+gap),bw,38); }
    y+=2*(38+gap)+8;
    self.scroll.contentSize=CGSizeMake(w,y);
}

@end

// ===========================================================================
// 12. 轻量 Toast（在悬浮 window 上层显示短提示）
// ===========================================================================
@implementation H5GGNativeToast
+ (void)show:(NSString*)text {
    dispatch_async(dispatch_get_main_queue(), ^{
        UIView* host = gNativePanel ?: floatWindow;
        if (!host) return;
        H5GGNativeToast* toast = [[H5GGNativeToast alloc] init];
        toast.backgroundColor = [[H5GGTheme card] colorWithAlphaComponent:0.96];
        toast.layer.cornerRadius = 12;
        toast.layer.borderWidth = 0.5;
        toast.layer.borderColor = [H5GGTheme accent2].CGColor;
        UILabel* l = H5GGLabel(text, 13, NO);
        l.textAlignment = NSTextAlignmentCenter;
        l.numberOfLines = 0;
        [toast addSubview:l];
        CGFloat maxW = host.bounds.size.width - 40;
        CGSize sz = [l sizeThatFits:CGSizeMake(maxW-24, CGFLOAT_MAX)];
        CGFloat tw = MIN(maxW, sz.width+24), th = sz.height+20;
        [host addSubview:toast];
        toast.frame = CGRectMake((host.bounds.size.width-tw)/2, host.bounds.size.height-th-40, tw, th);
        l.frame = CGRectMake(12, 10, tw-24, th-20);
        toast.alpha = 0;
        [UIView animateWithDuration:0.2 animations:^{ toast.alpha=1; }
                         completion:^(BOOL f){
                             dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.8*NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                                 [UIView animateWithDuration:0.3 animations:^{ toast.alpha=0; } completion:^(BOOL f2){ [toast removeFromSuperview]; }];
                             });
                         }];
    });
}
@end

// ===========================================================================
// 13. 根控制器 —— 顶部拖拽栏 + 内容区 + 液态玻璃 TabBar
// ===========================================================================
@interface H5GGTabBarController : FloatController
@property (nonatomic, strong) H5GGGlassTabBar* tabBar;
@property (nonatomic, strong) UIView* header;
@property (nonatomic, strong) UIVisualEffectView* headerGlass;
@property (nonatomic, strong) NSArray<H5GGPageVC*>* pages;
@property (nonatomic, assign) NSInteger currentTab;
@property (nonatomic, strong) UIView* panel;
- (void)switchToTab:(NSNumber*)idx;
- (void)refreshAll;
@end

@implementation H5GGTabBarController

- (BOOL)shouldAutorotate { return YES; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations {
    if (PGVSharedData && PGVSharedData->followCurrentOrientation)
        return (UIInterfaceOrientationMask)(1<<PGVSharedData->curOrientation);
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

    // 面板容器：由 WindowManager 控制 frame（可拖拽/缩放/全屏）
    UIView* panel = [[UIView alloc] initWithFrame:CGRectZero];
    panel.backgroundColor = [H5GGTheme bg];
    panel.layer.cornerRadius = 16;
    panel.layer.masksToBounds = YES;
    panel.layer.borderWidth = 0.5;
    panel.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.14].CGColor;
    [self.view addSubview:panel];
    self.panel = panel;
    gNativePanel = panel;

    // 顶部拖拽栏
    UIView* header = [[UIView alloc] init];
    header.backgroundColor = [UIColor clearColor];
    [panel addSubview:header];
    self.header = header;
    UIVisualEffectView* hg = H5GGMakeGlassView(NO);
    [header addSubview:hg];
    self.headerGlass = hg;

    UILabel* title = H5GGLabel(@"H5GG Workbench", 14, YES);
    title.textColor = [H5GGTheme accent2];
    title.tag = 1; [hg.contentView addSubview:title];

    NSArray* ctlSpecs = @[@"─", @"▢", @"✕"];
    for (int i=0;i<3;i++) {
        UIButton* b = H5GGButton(ctlSpecs[i], [UIColor clearColor]);
        [b setTitleColor:[H5GGTheme text] forState:UIControlStateNormal];
        b.titleLabel.font = [H5GGTheme font:16 bold:YES];
        b.tag = 300+i;
        [b addTarget:self action:@selector(headerAction:) forControlEvents:UIControlEventTouchUpInside];
        [hg.contentView addSubview:b];
    }

    UIPanGestureRecognizer* pan = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(panPanel:)];
    [header addGestureRecognizer:pan];

    // 内容分页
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

    // 液态玻璃 TabBar
    self.tabBar = [[H5GGGlassTabBar alloc] initWithTitles:@[@"主页",@"搜索",@"脚本",@"桥接",@"控制台",@"设置"]
                                                   icons:@[@"house.fill",@"magnifyingglass",@"chevron.left.forwardslash.chevron.right",@"link.circle.fill",@"terminal.fill",@"gearshape.fill"]];
    __weak H5GGTabBarController* weakSelf = self;
    self.tabBar.onSelect = ^(NSInteger idx){ [weakSelf showTab:idx]; };
    [panel addSubview:self.tabBar];

    [self showTab:0];
}

- (void)headerAction:(UIButton*)b {
    switch (b.tag-300) {
        case 0: // 最小化：隐藏面板但保留悬浮球
            showFloatWindow(NO);
            break;
        case 1: // 全屏切换
            [H5GGWindowManager applyLayoutWithScale:gWindowLayout.scalePercent fullscreen:!gWindowLayout.fullscreen];
            break;
        case 2: // 关闭面板
            showFloatWindow(NO);
            break;
    }
}

- (void)panPanel:(UIPanGestureRecognizer*)pan {
    CGPoint t = [pan translationInView:self.view];
    CGPoint c = self.panel.center;
    c.x += t.x; c.y += t.y;
    CGFloat halfW = self.panel.bounds.size.width/2;
    CGFloat halfH = self.panel.bounds.size.height/2;
    c.x = MAX(halfW, MIN(self.view.bounds.size.width-halfW, c.x));
    c.y = MAX(halfH+10, MIN(self.view.bounds.size.height-halfH, c.y));
    self.panel.center = c;
    if (PGVSharedData) PGVSharedData->floatMenuRect = self.panel.frame;
    gWindowLayout.userRect = self.panel.frame;
    gWindowLayout.hasUserRect = YES;
    [pan setTranslation:CGPointZero inView:self.view];
}

- (void)switchToTab:(NSNumber*)idx { [self showTab:idx.integerValue]; }

- (void)showTab:(NSInteger)idx {
    if (idx<0 || idx>=self.pages.count) idx=0;
    self.currentTab = idx;
    self.tabBar.selectedIndex = idx;
    for (NSInteger i=0;i<self.pages.count;i++) {
        self.pages[i].view.hidden = (i!=idx);
        if (i==idx) [self.pages[i] refresh];
    }
}

- (void)refreshAll {
    for (H5GGPageVC* p in self.pages) [p refresh];
    // 主题变化：重建玻璃效果与配色
    for (UIView* sub in self.view.subviews) { }
    if (self.panel) self.panel.backgroundColor = [H5GGTheme bg];
    [self.tabBar updateStyles];
    [self.view setNeedsLayout];
}

- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    CGRect vb = self.view.bounds;
    // panel frame 由 WindowManager 管理，这里只保证初始一次
    if (CGRectIsEmpty(self.panel.frame)) {
        self.panel.frame = [H5GGWindowManager computeRectForSize:vb.size];
        gWindowLayout.lastAppliedRect = self.panel.frame;
        if (PGVSharedData) PGVSharedData->floatMenuRect = self.panel.frame;
    }
    CGFloat pw = self.panel.bounds.size.width, ph = self.panel.bounds.size.height;
    CGFloat tabH = 58;
    self.header.frame = CGRectMake(0, 0, pw, 40);
    self.headerGlass.frame = self.header.bounds;
    UIView* title = [self.headerGlass.contentView viewWithTag:1];
    title.frame = CGRectMake(14, 8, pw-120, 24);
    for (int i=0;i<3;i++) {
        UIView* b = [self.headerGlass.contentView viewWithTag:300+i];
        b.frame = CGRectMake(pw-30-(2-i)*30, 6, 26, 26);
    }
    self.tabBar.frame = CGRectMake(0, ph-tabH, pw, tabH);
    for (H5GGPageVC* p in self.pages)
        p.view.frame = CGRectMake(0, 40, pw, ph-40-tabH);
}

@end

// ===========================================================================
// 14. 全局入口：在 showFloatWindowContinue 中安装原生 UI
// ===========================================================================
static H5GGTabBarController* gTabController = nil;

static void H5GGInstallNativeUI(UIWindow* win, H5GGTabBarController* rootVC)
{
    gTabController = rootVC;
    win.rootViewController = rootVC;
    // 触发 viewDidLoad，创建面板与各分页（须在访问 panel 之前）
    if (@available(iOS 9.0, *)) [rootVC loadViewIfNeeded];
    else (void)rootVC.view;
    // 面板矩形
    rootVC.panel.frame = [H5GGWindowManager computeRectForSize:win.frame.size];
    gWindowLayout.lastAppliedRect = rootVC.panel.frame;
    gNativePanel = rootVC.panel;
    if (PGVSharedData) PGVSharedData->floatMenuRect = rootVC.panel.frame;
    // 让 H5GGLuaConsoleView 的输出捕获指向内嵌控制台
    H5GGConsoleVC* cv = rootVC.pages[4];
    if (cv.console && h5gg.luaEngine) {
        __weak H5GGLuaConsoleView* wc = cv.console;
        h5gg.luaEngine.outputHandler = ^(NSString* line){
            dispatch_async(dispatch_get_main_queue(), ^{ [wc appendLine:line isError:NO]; });
        };
    }
}

// 供 WindowManager 使用：当前布局目标视图
static inline UIView* H5GGWindowTarget(void) { return gNativePanel ?: (UIView*)floatH5; }

#endif /* H5GG_NativeUI_h */
