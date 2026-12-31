//
//  H5GGNativeUI.h  —— v10 原生工作台
//
//  相比 v9 的变化：
//   1) 新增「内存」Tab（类型 × 步进 × 分页 × Hex），新增「收藏地址」子页（搜索页内切换）；
//   2) 搜索结果支持 勾选 / 全选 / 反选 / 批量写入 / 批量收藏；
//   3) 所有地址行（搜索 / 收藏 / 内存）长按 → 转到内存 / 收藏 / 指针链 / 写入 / 复制；
//   4) 新增指针链反向搜索面板（深度 1~4、偏移 0x100~0x4000、逐层进度、基址+模块偏移）；
//   5) 液态玻璃重做：极光背景 + ultraThin 模糊 + 彩色 tint + 镜面高光 + 内描边；
//   6) 桥接页每个按钮都有结果反馈与日志，不再"点了没反应"；
//   7) 控制台修复：自定义布局（旧版用 CGRectZero 初始化，子视图全是负尺寸 → 白屏）；
//   8) 紧凑尺寸：按钮 24~30pt，横屏左导轨，竖屏底部胶囊，内容延伸到 Tab 之下。
//

#ifndef H5GG_NativeUI_h
#define H5GG_NativeUI_h

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <objc/runtime.h>
#import <QuartzCore/QuartzCore.h>
#include "H5GGEventCatalog.h"   // [v14] 光遇事件目录（lua事件详细.md）

extern h5ggEngine* h5gg;
extern UIWindow* floatWindow;
extern FloatMenu* floatH5;
extern GVData* PGVSharedData;
extern UIView* gNativePanel;
extern void H5GGApplyThemeToWeb(void);
void showFloatWindow(bool show);

@class H5GGTabBarController;

@protocol H5GGTabSwitching <NSObject>
- (void)switchToTab:(NSNumber*)idx;
- (void)refreshAll;
@end

// ===========================================================================
// 1. 液态玻璃 TabBar（竖屏底部胶囊 / 横屏左侧导轨）
// ===========================================================================
@interface H5GGGlassTabBar : UIView
@property (nonatomic, assign) NSInteger selectedIndex;
@property (nonatomic, assign) BOOL vertical;
@property (nonatomic, copy) void (^onSelect)(NSInteger idx);
@property (nonatomic, strong) NSArray<NSString*>* titles;
@property (nonatomic, strong) NSArray<NSString*>* icons;
@property (nonatomic, strong) NSMutableArray<UIView*>* items;
@property (nonatomic, strong) UIView* pill;
@property (nonatomic, strong) H5GGGlassView* glass;
@end

@implementation H5GGGlassTabBar

- (instancetype)initWithTitles:(NSArray*)titles icons:(NSArray*)icons
{
    if (self = [super initWithFrame:CGRectZero]) {
        self.titles = titles; self.icons = icons;
        self.backgroundColor = [UIColor clearColor];

        H5GGGlassView* glass = [[H5GGGlassView alloc] initWithFrame:self.bounds];
        glass.cornerRadius = 24;
        // [v13] 底部 Tab 用原生液态玻璃：
        //   iOS 26 直接拿 UIGlassEffect（可交互，随手指/内容折射），
        //   iOS 13~25 退到 systemUltraThinMaterial + 镜面高光 + 内描边。
        //   填充层放透到 0.42，否则 90% 的实色底会把玻璃效果完全盖掉。
        glass.fillAlpha = 0.42;
        [self addSubview:glass];
        self.glass = glass;

        self.pill = [[UIView alloc] init];
        self.pill.backgroundColor = [[H5GGTheme accent] colorWithAlphaComponent:0.30];
        self.pill.layer.cornerRadius = 13;
        self.pill.layer.borderWidth = 0.7;
        self.pill.layer.borderColor = [[H5GGTheme accent2] colorWithAlphaComponent:0.55].CGColor;
        self.pill.layer.shadowColor = [H5GGTheme accent].CGColor;
        self.pill.layer.shadowOpacity = 0.55;
        self.pill.layer.shadowRadius = 8;
        self.pill.layer.shadowOffset = CGSizeZero;
        [glass.effectView.contentView addSubview:self.pill];

        self.items = [NSMutableArray array];
        for (NSInteger i = 0; i < (NSInteger)titles.count; i++) {
            UIView* item = [[UIView alloc] init];
            item.tag = i;
            UITapGestureRecognizer* tap = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(itemTapped:)];
            [item addGestureRecognizer:tap];

            UIImageView* iv = [[UIImageView alloc] init];
            iv.tag = 10;
            iv.contentMode = UIViewContentModeScaleAspectFit;
            if (@available(iOS 13.0, *)) {
                UIImage* img = [UIImage systemImageNamed:icons[i]];
                iv.image = [img imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate];
            }
            [item addSubview:iv];

            UILabel* lab = [[UILabel alloc] init];
            lab.tag = 11; lab.text = titles[i];
            lab.font = [H5GGTheme font:8.5 bold:NO];
            lab.textColor = [H5GGTheme text2];
            lab.textAlignment = NSTextAlignmentCenter;
            lab.adjustsFontSizeToFitWidth = YES;
            lab.minimumScaleFactor = 0.7;
            [item addSubview:lab];

            [glass.effectView.contentView addSubview:item];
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
    NSInteger old = _selectedIndex;
    _selectedIndex = selectedIndex;
    [self updateStyles];
    if (changed) {
        // [v15.2] 选中指示胶囊滑动动画（液态玻璃随动观感），不再瞬间跳位
        CGRect target = [self pillFrameForIndex:selectedIndex];
        if (old >= 0) {
            [UIView animateWithDuration:0.32 delay:0
                usingSpringWithDamping:0.72 initialSpringVelocity:0.6
                options:UIViewAnimationOptionCurveEaseInOut | UIViewAnimationOptionBeginFromCurrentState
                animations:^{ self.pill.frame = target; } completion:nil];
        } else {
            self.pill.frame = target;
        }
    } else {
        [self setNeedsLayout];
    }
    if (changed && self.onSelect) self.onSelect(selectedIndex);
}

// [v15.2] 计算某个 index 的胶囊目标位置（layout 与滑动动画共用）
- (CGRect)pillFrameForIndex:(NSInteger)idx
{
    CGFloat w = self.bounds.size.width, h = self.bounds.size.height;
    NSInteger n = self.items.count;
    if (!n) return CGRectZero;
    if (!self.vertical) {
        CGFloat iw = w / n;
        CGFloat pw = MAX(34.0, iw - 12);
        return CGRectMake(idx * iw + (iw - pw) / 2, 3, pw, h - 6);
    } else {
        CGFloat ih = MIN(46.0, (h - 6) / (CGFloat)n);
        CGFloat top = (h - ih * n) / 2.0;
        return CGRectMake(3, top + idx * ih + 2, w - 6, ih - 4);
    }
}

- (void)updateStyles
{
    for (NSInteger i = 0; i < (NSInteger)self.items.count; i++) {
        UIView* item = self.items[i];
        UIImageView* iv = (UIImageView*)[item viewWithTag:10];
        UILabel* lab = (UILabel*)[item viewWithTag:11];
        BOOL sel = (i == self.selectedIndex);
        iv.tintColor = sel ? [H5GGTheme accent2] : [[H5GGTheme text2] colorWithAlphaComponent:0.9];
        lab.textColor = sel ? [H5GGTheme accent2] : [H5GGTheme text2];
        lab.font = [H5GGTheme font:8.5 bold:sel];
    }
}

- (void)layoutSubviews
{
    [super layoutSubviews];
    CGFloat w = self.bounds.size.width, h = self.bounds.size.height;
    self.glass.frame = self.bounds;

    NSInteger n = self.items.count;
    if (!n) return;

    if (!self.vertical) {
        CGFloat iw = w / n;
        for (NSInteger i = 0; i < n; i++) {
            UIView* item = self.items[i];
            item.frame = CGRectMake(i * iw, 0, iw, h);
            UIImageView* iv = (UIImageView*)[item viewWithTag:10];
            UILabel* lab = (UILabel*)[item viewWithTag:11];
            iv.frame = CGRectMake((iw - 19) / 2, 5, 19, 19);
            lab.frame = CGRectMake(0, h - 15, iw, 12);
        }
        self.pill.frame = [self pillFrameForIndex:self.selectedIndex];
    } else {
        CGFloat ih = MIN(46.0, (h - 6) / (CGFloat)n);
        CGFloat top = (h - ih * n) / 2.0;
        for (NSInteger i = 0; i < n; i++) {
            UIView* item = self.items[i];
            item.frame = CGRectMake(0, top + i * ih, w, ih);
            UIImageView* iv = (UIImageView*)[item viewWithTag:10];
            UILabel* lab = (UILabel*)[item viewWithTag:11];
            iv.frame = CGRectMake((w - 18) / 2, (ih - 29) / 2, 18, 18);
            lab.frame = CGRectMake(0, (ih - 29) / 2 + 18, w, 11);
        }
        self.pill.frame = [self pillFrameForIndex:self.selectedIndex];
    }
    self.pill.layer.cornerRadius = self.pill.bounds.size.height / 2.0;
}

@end

// ===========================================================================
// 2. 主页
// ===========================================================================
@interface H5GGHomeVC : H5GGPageVC
@property (nonatomic, strong) UILabel* status;
@property (nonatomic, strong) NSArray* quick;
@property (nonatomic, strong) UIView* hero;
@end

@implementation H5GGHomeVC
- (void)buildContent {
    self.hero = [[UIView alloc] init];
    self.hero.backgroundColor = [H5GGTheme card];
    self.hero.layer.cornerRadius = 12;
    self.hero.layer.masksToBounds = YES;
    self.hero.layer.borderWidth = 0.6;
    self.hero.layer.borderColor = [[H5GGTheme accent] colorWithAlphaComponent:0.35].CGColor;
    [self.scroll addSubview:self.hero];

    UILabel* title = H5GGLbl(@"H5GG Workbench", 15, YES, [H5GGTheme text]);
    title.tag = 1; [self.hero addSubview:title];
    UILabel* ver = H5GGLbl([NSString stringWithFormat:@"v%@  ·  优化引擎 / 宿主 Lua 桥接", @H5GG_VERSION_STR],
                           9.5, NO, [H5GGTheme text2]);
    ver.tag = 2; [self.hero addSubview:ver];

    self.status = H5GGMonoLbl(@"就绪", 10, NO, [H5GGTheme text]);
    self.status.numberOfLines = 0;
    self.status.tag = 4;
    [self.hero addSubview:self.status];

    NSArray* specs = @[@"内存搜索", @"内存查看", @"收藏地址", @"指针链", @"Lua 控制台", @"脚本 IDE", @"全屏切换", @"重置窗口"];
    NSMutableArray* bs = [NSMutableArray array];
    for (int i = 0; i < (int)specs.count; i++) {
        UIButton* b = H5GGBtn(specs[i], [H5GGTheme card2], 32);
        b.tag = 10 + i;
        [b addTarget:self action:@selector(quickAction:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:b];
        [bs addObject:b];
    }
    self.quick = bs;

    UILabel* tip = H5GGLbl(@"提示：任意地址长按可跳转内存、收藏、反向搜索指针链。", 9, NO, [H5GGTheme text2]);
    tip.tag = 20;
    [self.scroll addSubview:tip];
}

- (void)quickAction:(UIButton*)b {
    NSInteger i = b.tag - 10;
    id<H5GGTabSwitching> root = (id<H5GGTabSwitching>)self.owner;
    switch (i) {
        case 0: [root switchToTab:@1]; break;
        case 1: [root switchToTab:@2]; break;
        case 2: if (gMemNav) [gMemNav openFavoritesTab]; break;
        case 3: {
            // 指针链：拿第一条搜索结果做目标
            NSArray* r = h5gg ? [h5gg getResults:1 param1:0] : @[];
            if (r.count) {
                if (gMemNav) [gMemNav openPointerScan:r[0][@"address"] type:r[0][@"type"]];
            } else {
                [H5GGNativeToast show:@"先搜索出结果，再对某条地址反向搜指针链"];
                [root switchToTab:@1];
            }
            break;
        }
        case 4: [root switchToTab:@5]; break;
        case 5: [root switchToTab:@3]; break;
        case 6: [H5GGWindowManager applyLayoutWithScale:gWindowLayout.scalePercent fullscreen:!gWindowLayout.fullscreen]; break;
        case 7: [H5GGWindowManager reset]; break;
    }
}

- (void)refresh {
    if (!h5gg) { self.status.text = @"引擎未就绪"; return; }
    long cnt = [h5gg getResultsCount];
    NSString* type = h5gg.lastSearchType.length ? h5gg.lastSearchType : @"-";
    NSDictionary* cfg = [h5gg getSearchRange];
    self.status.text = [NSString stringWithFormat:
        @"PID %d   ·   结果 %ld (%@)\n范围 %@ ~ %@   ·   浮点误差 %.4f",
        h5gg.targetpid, cnt, type, cfg[@"from"], cfg[@"to"], h5gg.globalFloatTolerance];
}

- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width, pad = 8, y = 6;
    BOOL land = w > self.view.bounds.size.height;
    CGFloat heroH = land ? 76 : 84;
    self.hero.frame = CGRectMake(pad, y, w - 2*pad, heroH);
    UIView* t1 = [self.hero viewWithTag:1];
    t1.frame = CGRectMake(10, 8, w - 2*pad - 20, 20);
    UIView* t2 = [self.hero viewWithTag:2];
    t2.frame = CGRectMake(10, 28, w - 2*pad - 20, 14);
    self.status.frame = CGRectMake(10, 46, w - 2*pad - 20, heroH - 52);
    y += heroH + 8;

    NSInteger cols = land ? 4 : 3;
    CGFloat gap = 6, bw = (w - 2*pad - gap*(cols-1)) / cols;
    for (int i = 0; i < (int)self.quick.count; i++) {
        NSInteger r = i / cols, c = i % cols;
        UIView* b = self.quick[i];
        b.frame = CGRectMake(pad + c*(bw+gap), y + r*(32+gap), bw, 32);
    }
    y += ((self.quick.count + cols - 1)/cols) * (32+gap) + 4;
    UIView* tip = [self.scroll viewWithTag:20];
    tip.frame = CGRectMake(pad + 2, y, w - 2*pad - 4, 13);
    self.scroll.contentSize = CGSizeMake(w, y + 70);
}
@end

// ===========================================================================
// 3. 搜索（结果 / 收藏 双页）
// ===========================================================================
@interface H5GGSearchVC : H5GGPageVC <UITextFieldDelegate, UITableViewDataSource, UITableViewDelegate>
@property (nonatomic, strong) UITextField* valueField;
@property (nonatomic, strong) UITextField* editField;
@property (nonatomic, strong) UIScrollView* typeScroll;
@property (nonatomic, strong) NSMutableArray<H5GGChip*>* typeChips;
@property (nonatomic, strong) UILabel* countLabel;
@property (nonatomic, strong) UITableView* resultTable;
@property (nonatomic, strong) NSArray* results;
@property (nonatomic, strong) NSArray* procs;
@property (nonatomic, strong) UITableView* procTable;
@property (nonatomic, assign) BOOL showingProcs;
@property (nonatomic, copy) NSString* currentType;
@property (nonatomic, strong) NSArray* actions;
@property (nonatomic, strong) UISegmentedControl* segment;
@property (nonatomic, strong) NSMutableSet* selected;
@property (nonatomic, strong) H5GGFavoritesVC* favVC;
@property (nonatomic, strong) UIView* resultsBox;
@property (nonatomic, strong) NSArray* toolButtons;
@property (nonatomic, assign) BOOL showFav;
@property (nonatomic, assign) BOOL busy;          // [v11] 搜索进行中：禁用入口，防止连点并发
- (void)segmentChanged;
- (void)runSearchTask:(NSString*)hint block:(void (^)(void))block;
@end

// [v11] 搜索串行队列：全内存扫描从主线程移到这里，
// 否则 iOS watchdog 会因为主线程长时间无响应直接杀掉进程（表现为"搜索卡死/闪退"）。
static dispatch_queue_t H5GGSearchQueue(void)
{
    static dispatch_queue_t q;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        q = dispatch_queue_create("com.h5gg.search", DISPATCH_QUEUE_SERIAL);
        dispatch_set_target_queue(q, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0));
    });
    return q;
}

@implementation H5GGSearchVC

- (NSArray*)allTypes { return @[@"I8",@"U8",@"I16",@"U16",@"I32",@"U32",@"I64",@"U64",@"F32",@"F64",@"STR"]; }

- (void)buildContent {
    self.currentType = @"I32";
    self.typeChips = [NSMutableArray array];
    self.results = @[];
    self.procs = @[];
    self.selected = [NSMutableSet set];

    UIButton* pick = H5GGBtn(@"选择目标进程 ▸", [H5GGTheme accent], 26);
    pick.tag = 2;
    [pick addTarget:self action:@selector(pickProc) forControlEvents:UIControlEventTouchUpInside];
    [self.scroll addSubview:pick];

    self.typeScroll = [[UIScrollView alloc] init];
    self.typeScroll.showsHorizontalScrollIndicator = NO;
    self.typeScroll.tag = 3;
    [self.scroll addSubview:self.typeScroll];
    NSArray* types = [self allTypes];
    CGFloat x = 0;
    for (NSInteger i = 0; i < (NSInteger)types.count; i++) {
        NSString* t = types[i];
        CGFloat bw = [t isEqualToString:@"STR"] ? 40 : 34;
        H5GGChip* chip = H5GGMakeChip(t, 24);
        chip.titleLabel.font = [H5GGTheme font:10 bold:YES];
        chip.tag = 100 + i;
        chip.frame = CGRectMake(x, 0, bw, 24);
        [chip addTarget:self action:@selector(typeTapped:) forControlEvents:UIControlEventTouchUpInside];
        [self.typeScroll addSubview:chip];
        [self.typeChips addObject:chip];
        x += bw + 4;
    }
    self.typeScroll.contentSize = CGSizeMake(x, 24);

    self.valueField = H5GGFld(@"数值 / 范围 1.0~2.0 / 字符串", 30);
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
        UIButton* b = H5GGBtn(specs[i], [H5GGTheme card2], 26);
        b.tag = 11 + i;
        [b addTarget:self action:@selector(action:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:b];
        [acts addObject:b];
    }
    self.actions = acts;

    self.segment = [[UISegmentedControl alloc] initWithItems:@[@"结果", @"收藏"]];
    self.segment.selectedSegmentIndex = 0;
    self.segment.tintColor = [H5GGTheme accent];
    if (@available(iOS 13.0, *)) {
        self.segment.selectedSegmentTintColor = [H5GGTheme accent];
        [self.segment setTitleTextAttributes:@{NSForegroundColorAttributeName:[UIColor whiteColor],
                                               NSFontAttributeName:[H5GGTheme font:10 bold:YES]}
                                    forState:UIControlStateSelected];
        [self.segment setTitleTextAttributes:@{NSForegroundColorAttributeName:[H5GGTheme text2],
                                               NSFontAttributeName:[H5GGTheme font:10 bold:NO]}
                                    forState:UIControlStateNormal];
    }
    self.segment.tag = 20;
    [self.segment addTarget:self action:@selector(segmentChanged) forControlEvents:UIControlEventValueChanged];
    [self.scroll addSubview:self.segment];

    self.countLabel = H5GGLbl(@"结果: 0", 9.5, NO, [H5GGTheme text2]);
    self.countLabel.tag = 21;
    [self.scroll addSubview:self.countLabel];

    // 结果工具行
    NSArray* tools = @[@"全选", @"反选", @"收藏", @"清选"];
    NSMutableArray* tbs = [NSMutableArray array];
    for (NSInteger i = 0; i < (NSInteger)tools.count; i++) {
        UIButton* b = H5GGBtn(tools[i], [H5GGTheme card2], 24);
        b.tag = 200 + i;
        [b addTarget:self action:@selector(toolAction:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:b];
        [tbs addObject:b];
    }
    self.toolButtons = tbs;

    self.resultsBox = [[UIView alloc] init];
    [self.scroll addSubview:self.resultsBox];

    self.resultTable = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStylePlain];
    self.resultTable.dataSource = self; self.resultTable.delegate = self;
    self.resultTable.backgroundColor = [UIColor clearColor];
    self.resultTable.separatorStyle = UITableViewCellSeparatorStyleNone;
    self.resultTable.rowHeight = 36;   // [v14] 紧凑
    self.resultTable.tag = 30;
    self.resultTable.keyboardDismissMode = UIScrollViewKeyboardDismissModeOnDrag;
    self.resultTable.showsVerticalScrollIndicator = NO;
    [self.resultsBox addSubview:self.resultTable];

    UILongPressGestureRecognizer* lp = [[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(longPress:)];
    lp.minimumPressDuration = 0.42;
    [self.resultTable addGestureRecognizer:lp];

    self.editField = H5GGFld(@"写入的新值（支持批量）", 28);
    self.editField.tag = 40;
    [self.scroll addSubview:self.editField];

    UIButton* write = H5GGBtn(@"写入选中", [H5GGTheme ok], 28);
    write.tag = 15;
    [write addTarget:self action:@selector(writeValue) forControlEvents:UIControlEventTouchUpInside];
    [self.scroll addSubview:write];

    self.procTable = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStylePlain];
    self.procTable.dataSource = self; self.procTable.delegate = self;
    self.procTable.backgroundColor = [H5GGTheme card2];
    self.procTable.layer.cornerRadius = 10;
    self.procTable.rowHeight = 30;
    self.procTable.hidden = YES;
    self.procTable.tag = 50;
    [self.view addSubview:self.procTable];

    // 收藏子页
    self.favVC = [[H5GGFavoritesVC alloc] init];
    [self addChildViewController:self.favVC];
    self.favVC.view.hidden = YES;
    [self.view addSubview:self.favVC.view];

    [self typeTapped:self.typeChips[4]];
}

- (void)typeTapped:(H5GGChip*)chip {
    NSInteger i = chip.tag - 100;
    NSArray* types = [self allTypes];
    if (i < 0 || i >= (NSInteger)types.count) return;
    self.currentType = types[i];
    for (NSInteger k = 0; k < (NSInteger)self.typeChips.count; k++)
        self.typeChips[k].on = (k == i);
    self.valueField.placeholder = [self.currentType isEqualToString:@"STR"] ? @"要搜索的字符串"
        : @"数值，如 100 或 1.5~2.5";
}

- (void)segmentChanged {
    self.showFav = (self.segment.selectedSegmentIndex == 1);
    self.resultsBox.hidden = self.showFav;
    self.favVC.view.hidden = !self.showFav;
    self.editField.hidden = self.showFav;
    UIView* wr = [self.scroll viewWithTag:15];
    wr.hidden = self.showFav;
    for (UIView* b in self.toolButtons) b.hidden = self.showFav;
    self.countLabel.hidden = self.showFav;
    if (self.showFav) [self.favVC refresh];
    [self.view setNeedsLayout];
}

- (void)pickProc {
    self.procs = getRunningProcess() ?: @[];
    self.showingProcs = !self.showingProcs;
    self.procTable.hidden = !self.showingProcs;
    if (self.showingProcs) [self.procTable reloadData];
    [self.view setNeedsLayout];
}

- (void)setSearching:(BOOL)searching {
    self.busy = searching;
    for (NSInteger i = 10; i <= 15; i++) {
        UIView* v = [self.scroll viewWithTag:i];
        if (!v) continue;
        v.userInteractionEnabled = !searching;
        v.alpha = searching ? 0.45 : 1.0;
    }
    for (UIView* v in self.toolButtons) {
        v.userInteractionEnabled = !searching;
        v.alpha = searching ? 0.45 : 1.0;
    }
}

// 统一的后台搜索入口：主线程只负责发指令与刷新，扫描本身在串行队列里跑。
- (void)runSearchTask:(NSString*)hint block:(void (^)(void))block {
    if (self.busy) { [H5GGNativeToast show:@"正在搜索，请稍候…"]; return; }
    [self setSearching:YES];
    [H5GGNativeToast show:hint];
    __weak H5GGSearchVC* weakSelf = self;
    dispatch_async(H5GGSearchQueue(), ^{
        @autoreleasepool { if (block) block(); }
        dispatch_async(dispatch_get_main_queue(), ^{
            H5GGSearchVC* ss = weakSelf;
            if (!ss) return;
            [ss setSearching:NO];
            // 结果集整体变了（收窄/清空/邻近搜索命中集），旧的勾选已失效
            [ss.selected removeAllObjects];
            [ss refresh];
        });
    });
}

- (void)action:(UIButton*)b {
    if (!h5gg) { [H5GGNativeToast show:@"引擎未就绪"]; return; }
    NSInteger idx = b.tag - 10;
    switch (idx) {
        case 0: {
            NSString* v = self.valueField.text ?: @"";
            if (!v.length) { [H5GGNativeToast show:@"请输入数值或字符串"]; return; }
            NSString* type = self.currentType;
            [self.selected removeAllObjects];
            __weak H5GGSearchVC* ws = self;
            [self runSearchTask:[NSString stringWithFormat:@"搜索 %@ …", v] block:^{
                H5GGSearchVC* ss = ws; if (!ss) return;
                [h5gg clearResults];
                if ([type isEqualToString:@"STR"])
                    [h5gg searchString:v param2:@"UTF8" param3:NO param4:@"" param5:@""];
                else
                    [h5gg searchNumber:v param2:type param3:@"" param4:@""];
            }];
            break;
        }
        case 1: {
            NSString* v = self.valueField.text ?: @"";
            if (!v.length) { [H5GGNativeToast show:@"请输入要筛选的数值"]; return; }
            if ([h5gg getResultsCount] == 0) { [H5GGNativeToast show:@"结果为空，请先搜索"]; return; }
            BOOL lastStr = [h5gg.lastSearchType isEqualToString:@"STR"];
            BOOL curStr = [self.currentType isEqualToString:@"STR"];
            if (lastStr != curStr) { [H5GGNativeToast show:@"与上次搜索类型不同，请用「搜索」重新开始"]; return; }
            NSString* type = self.currentType;
            __weak H5GGSearchVC* ws = self;
            [self runSearchTask:[NSString stringWithFormat:@"改善 %@ …", v] block:^{
                H5GGSearchVC* ss = ws; if (!ss) return;
                if ([type isEqualToString:@"STR"])
                    [h5gg searchString:v param2:@"UTF8" param3:NO param4:@"" param5:@""];
                else
                    [h5gg searchNumber:v param2:type param3:@"" param4:@""];
            }];
            break;
        }
        case 2: {
            if ([h5gg getResultsCount] == 0) { [H5GGNativeToast show:@"请先搜索出结果"]; return; }
            [self showNearbySheet];
            break;
        }
        case 3: {
            if ([self.currentType isEqualToString:@"STR"]) { [H5GGNativeToast show:@"联合搜索暂不支持字符串"]; return; }
            NSString* type = self.currentType;
            __weak H5GGSearchVC* ws = self;
            [H5GGAlert prompt:@"多个数值用分号分隔（连续存放）"
                         title:[NSString stringWithFormat:@"联合搜索 (%@)", type]
                  defaultText:@"100;200;300"
                   completion:^(NSString* t) {
                if (!t.length) return;
                H5GGSearchVC* ss = ws; if (!ss) return;
                [ss runSearchTask:@"联合搜索…" block:^{
                    if (h5gg) [h5gg searchGroup:t param2:type param3:@"" param4:@""];
                }];
            }];
            break;
        }
        case 4: [h5gg clearResults]; [self.selected removeAllObjects]; [self refresh]; break;
        case 5: [self writeValue]; break;
    }
}

// [v11] 邻近搜索：数值 / 类型 / 范围 三段式，不再隐式沿用主输入框
- (void)showNearbySheet {
    __weak H5GGSearchVC* ws = self;
    // [v15.2] 临近搜索的数值必须独立于精确搜索框：首开为空，之后记住上次临近输入。
    // 旧版传 self.valueField.text（精确搜索值）导致弹窗永远显示精确值，无法体现"上次临近值"。
    [H5GGNearbySheet showWithValue:nil
                              type:self.currentType
                             range:nil
                        completion:^(NSString* value, NSString* type, NSString* range) {
        H5GGSearchVC* ss = ws; if (!ss) return;
        [ss runSearchTask:[NSString stringWithFormat:@"邻近 %@ (%@)…", value, type] block:^{
            if (h5gg) [h5gg searchNearby:value param2:type param3:range];
        }];
    }];
}

- (void)performSearchWithValue:(NSString*)v {
    if ([self.currentType isEqualToString:@"STR"]) {
        [h5gg searchString:v param2:@"UTF8" param3:NO param4:@"" param5:@""];
    } else {
        [h5gg searchNumber:v param2:self.currentType param3:@"" param4:@""];
    }
    [self.selected removeAllObjects];
    [self refresh];
}

- (BOOL)textFieldShouldReturn:(UITextField*)tf { [self action:(UIButton*)[self.scroll viewWithTag:10]]; return YES; }

// 批量写入：优先写勾选，未勾选则全部（带确认）
- (void)writeValue {
    if (!h5gg) return;
    NSString* val = self.editField.text ?: @"";
    if (!val.length) { [H5GGNativeToast show:@"请先输入要写入的新值"]; return; }
    if (!self.results.count) { [H5GGNativeToast show:@"结果列表为空"]; return; }

    if (self.selected.count == 0) {
        [H5GGAlert confirm:[NSString stringWithFormat:@"未勾选任何地址，将写入全部 %lu 条结果，继续？", (unsigned long)self.results.count]
                      title:@"写入全部" completion:^(BOOL ok) {
            if (ok) [self doWrite:self.results value:val];
        }];
        return;
    }
    NSMutableArray* items = [NSMutableArray array];
    for (NSDictionary* r in self.results)
        if ([self.selected containsObject:r[@"address"]]) [items addObject:r];
    [self doWrite:items value:val];
}

- (void)doWrite:(NSArray*)items value:(NSString*)val {
    NSMutableArray* payload = [NSMutableArray array];
    for (NSDictionary* r in items) {
        NSString* type = r[@"type"] ?: self.currentType;
        if ([type isEqualToString:@"STR"]) continue;
        [payload addObject:@{ @"address": r[@"address"], @"type": type, @"value": val }];
    }
    if (!payload.count) { [H5GGNativeToast show:@"字符串结果不支持写入"]; return; }
    int ok = [h5gg setValues:payload];
    [H5GGNativeToast show:[NSString stringWithFormat:@"已写入 %d / %lu 条", ok, (unsigned long)payload.count]];
    [self refresh];
}

- (void)toolAction:(UIButton*)b {
    NSInteger i = b.tag - 200;
    switch (i) {
        case 0:
            for (NSDictionary* r in self.results) [self.selected addObject:r[@"address"]];
            [self.resultTable reloadData];
            [H5GGNativeToast show:[NSString stringWithFormat:@"已全选 %lu 条", (unsigned long)self.selected.count]];
            break;
        case 1:
            for (NSDictionary* r in self.results) {
                NSString* a = r[@"address"];
                if ([self.selected containsObject:a]) [self.selected removeObject:a];
                else [self.selected addObject:a];
            }
            [self.resultTable reloadData];
            break;
        case 2: {
            NSArray* targets = nil;
            if (self.selected.count) {
                NSMutableArray* arr = [NSMutableArray array];
                for (NSDictionary* r in self.results)
                    if ([self.selected containsObject:r[@"address"]]) [arr addObject:r];
                targets = arr;
            } else {
                targets = self.results;
            }
            if (!targets.count) { [H5GGNativeToast show:@"没有可收藏的地址"]; return; }
            for (NSDictionary* r in targets)
                [[H5GGAddressBook shared] addAddress:r[@"address"] type:r[@"type"] alias:@""];
            [[NSNotificationCenter defaultCenter] postNotificationName:@"H5GGFavoritesChanged" object:nil];
            [H5GGNativeToast show:[NSString stringWithFormat:@"已收藏 %lu 条", (unsigned long)targets.count]];
            break;
        }
        case 3: [self.selected removeAllObjects]; [self.resultTable reloadData]; break;
    }
}

- (void)refresh {
    // 扫描进行中不要读结果集：读到的可能是半成品，还会和后台线程抢锁
    if (self.busy) return;
    if (!h5gg) { self.results = @[]; }
    else {
        long cnt = [h5gg getResultsCount];
        // 最多显示 1000 条，兼顾内存与滚动性能
        self.results = [h5gg getResults:(int)MIN(cnt, 1000) param1:0] ?: @[];
        self.countLabel.text = [NSString stringWithFormat:@"结果 %ld%@ · 已选 %lu",
                                cnt, cnt > 1000 ? @" (显示前1000)" : @"", (unsigned long)self.selected.count];
    }
    [self.resultTable reloadData];
}

#pragma mark - table
- (NSInteger)tableView:(UITableView*)tv numberOfRowsInSection:(NSInteger)s {
    return tv == self.procTable ? (NSInteger)self.procs.count : (NSInteger)self.results.count;
}

- (UITableViewCell*)tableView:(UITableView*)tv cellForRowAtIndexPath:(NSIndexPath*)ip {
    if (tv == self.procTable) {
        static NSString* pidc = @"proc";
        UITableViewCell* cell = [tv dequeueReusableCellWithIdentifier:pidc];
        if (!cell) {
            cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleSubtitle reuseIdentifier:pidc];
            cell.textLabel.font = [H5GGTheme font:11 bold:YES];
            cell.textLabel.textColor = [H5GGTheme text];
            cell.detailTextLabel.font = [H5GGTheme font:8.5 bold:NO];
            cell.detailTextLabel.textColor = [H5GGTheme text2];
            cell.backgroundColor = [H5GGTheme card2];
        }
        NSDictionary* p = self.procs[ip.row];
        cell.textLabel.text = p[@"name"] ?: @"?";
        cell.detailTextLabel.text = [NSString stringWithFormat:@"PID %@", p[@"pid"] ?: @"-"];
        return cell;
    }

    static NSString* cid = @"res";
    H5GGAddrCell* cell = [tv dequeueReusableCellWithIdentifier:cid];
    if (!cell) cell = [[H5GGAddrCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:cid];
    cell.check.hidden = NO;
    NSDictionary* r = self.results[ip.row];
    NSString* addr = r[@"address"] ?: @"?";
    NSString* type = r[@"type"] ?: self.currentType;

    cell.title.text = addr;
    NSDictionary* mod = H5GGModuleForAddr(H5GGParseAddr(addr));
    cell.sub.text = [NSString stringWithFormat:@"%@%@", H5GGTypeDisplay(type),
                     mod ? [NSString stringWithFormat:@"  ·  %@+%@", mod[@"name"], mod[@"offset"]] : @""];
    cell.value.text = r[@"value"] ?: @"";
    [cell setChecked:[self.selected containsObject:addr]];
    [cell setStarred:[[H5GGAddressBook shared] containsAddress:addr]];
    [cell setHighlightRow:NO];

    __weak H5GGSearchVC* ws = self;
    cell.onCheck = ^{
        H5GGSearchVC* ss = ws; if (!ss) return;
        if ([ss.selected containsObject:addr]) [ss.selected removeObject:addr];
        else [ss.selected addObject:addr];
        [ss.resultTable reloadData];
        ss.countLabel.text = [NSString stringWithFormat:@"结果 %ld · 已选 %lu",
                              (long)ss.results.count, (unsigned long)ss.selected.count];
    };
    cell.onStar = ^{
        H5GGAddressBook* book = [H5GGAddressBook shared];
        if ([book containsAddress:addr]) {
            [book removeAddress:addr];
            [H5GGNativeToast show:@"已取消收藏"];
        } else {
            [book addAddress:addr type:type alias:@""];
            [H5GGNativeToast show:@"已收藏（长按可改别名）"];
        }
        [[NSNotificationCenter defaultCenter] postNotificationName:@"H5GGFavoritesChanged" object:nil];
        [tv reloadData];
    };
    return cell;
}

- (void)tableView:(UITableView*)tv didSelectRowAtIndexPath:(NSIndexPath*)ip {
    if (tv == self.procTable) {
        if (h5gg) [h5gg setTargetProc:[self.procs[ip.row][@"pid"] intValue]];
        self.showingProcs = NO;
        self.procTable.hidden = YES;
        [H5GGNativeToast show:[NSString stringWithFormat:@"已选择 PID %@", self.procs[ip.row][@"pid"] ?: @"?"]];
        [self refresh];
        return;
    }
    NSDictionary* r = self.results[ip.row];
    NSString* addr = r[@"address"];
    if ([self.selected containsObject:addr]) [self.selected removeObject:addr];
    else [self.selected addObject:addr];
    [tv reloadData];
    self.countLabel.text = [NSString stringWithFormat:@"结果 %ld · 已选 %lu",
                            (long)self.results.count, (unsigned long)self.selected.count];
}

- (void)longPress:(UILongPressGestureRecognizer*)g {
    if (g.state != UIGestureRecognizerStateBegan) return;
    CGPoint p = [g locationInView:self.resultTable];
    NSIndexPath* ip = [self.resultTable indexPathForRowAtPoint:p];
    if (!ip || ip.row >= (NSInteger)self.results.count) return;
    NSDictionary* r = self.results[ip.row];
    H5GGAddressActions(r[@"address"], r[@"type"] ?: self.currentType, nil);
}

- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width, h = self.view.bounds.size.height;
    CGFloat pad = 6;
    BOOL land = w > h;
    CGFloat usableH = h - H5GGTabReserve(self.view.bounds.size);

    CGFloat cy = 4;
    UIView* pick = [self.scroll viewWithTag:2];
    pick.frame = CGRectMake(pad, cy, w - 2*pad, 26); cy += 30;

    self.typeScroll.frame = CGRectMake(pad, cy, w - 2*pad, 24);
    CGFloat tx = 0;
    for (H5GGChip* c in self.typeChips) { c.frame = CGRectMake(tx, 0, c.bounds.size.width, 24); tx += c.bounds.size.width + 4; }
    self.typeScroll.contentSize = CGSizeMake(tx, 24);
    cy += 28;

    CGFloat goW = 54;
    self.valueField.frame = CGRectMake(pad, cy, w - 2*pad - goW - 5, 30);
    UIView* go = [self.scroll viewWithTag:10];
    go.frame = CGRectMake(w - pad - goW, cy, goW, 30);
    cy += 34;

    CGFloat gap = 5;
    CGFloat bw = (w - 2*pad - gap*3) / 4.0;
    for (NSInteger i = 0; i < (NSInteger)self.actions.count; i++)
        ((UIView*)self.actions[i]).frame = CGRectMake(pad + i*(bw+gap), cy, bw, 26);
    cy += 30;

    // 分段 + 计数
    CGFloat segW = MIN(120, (w - 2*pad) * 0.36);
    self.segment.frame = CGRectMake(pad, cy, segW, 24);
    self.countLabel.frame = CGRectMake(pad + segW + 6, cy + 6, w - 2*pad - segW - 8, 13);
    cy += 28;

    // 工具行
    CGFloat tw = (w - 2*pad - gap*3) / 4.0;
    for (NSInteger i = 0; i < (NSInteger)self.toolButtons.count; i++)
        ((UIView*)self.toolButtons[i]).frame = CGRectMake(pad + i*(tw+gap), cy, tw, 24);
    cy += 27;

    CGFloat bottomH = 34;
    CGFloat listH = MAX(90, usableH - cy - bottomH - 4);
    self.resultsBox.frame = CGRectMake(pad, cy, w - 2*pad, listH);
    self.resultTable.frame = self.resultsBox.bounds;
    self.favVC.view.frame = [self.view convertRect:self.resultsBox.frame fromView:self.scroll];

    cy += listH + 5;
    CGFloat writeW = 66;
    self.editField.frame = CGRectMake(pad, cy, w - 2*pad - writeW - 5, 28);
    UIView* wr = [self.scroll viewWithTag:15];
    wr.frame = CGRectMake(w - pad - writeW, cy, writeW, 28);

    self.scroll.contentSize = CGSizeMake(w, usableH);
    self.procTable.frame = CGRectMake(pad, 32, w - 2*pad, MIN(self.procs.count * 34.0 + 8, h - 70));
}

@end

// ===========================================================================
// 4. 脚本 IDE（内嵌自研 H5 页面）
// ===========================================================================
@interface H5GGScriptVC : H5GGPageVC
@end
@implementation H5GGScriptVC
- (void)buildContent {
    if (floatH5) {
        floatH5.frame = CGRectZero;
        floatH5.backgroundColor = [UIColor clearColor];
        floatH5.opaque = NO;
        [self.view addSubview:floatH5];
    }
}
- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width, h = self.view.bounds.size.height;
    // [v12] 高度要扣掉 Tab 预留，否则 HTML 页最后一行（控制台底部）被 Tab 栏压住，
    // 看起来就是"UI 层布局错误遮挡"。
    CGFloat reserve = H5GGTabReserve(self.view.bounds.size);
    if (floatH5) floatH5.frame = CGRectMake(0, 0, w, MAX(80, h - reserve));
}
@end

// ===========================================================================
// 5. 宿主 Lua 桥接（带日志与结果反馈）
// ===========================================================================
@interface H5GGBridgeVC : H5GGPageVC
@property (nonatomic, strong) UITextView* codeView;
@property (nonatomic, strong) UITextView* logView;
@property (nonatomic, strong) UITextField* stateField;
@property (nonatomic, strong) UILabel* statusLabel;
@property (nonatomic, strong) NSArray* actionButtons;
@property (nonatomic, strong) NSMutableArray* verChips;   // [v11] Lua 版本选择
@property (nonatomic, copy) NSString* luaVer;
@end

@implementation H5GGBridgeVC

- (void)buildContent {
    self.statusLabel = H5GGLbl(@"状态: 未初始化", 10.0, NO, [H5GGTheme text2]);
    self.statusLabel.numberOfLines = 3;   // [v11] 进度/状态/错误 三条
    self.statusLabel.tag = 1;
    [self.scroll addSubview:self.statusLabel];

    // [v11] Lua 版本选择：光遇用 5.2；5.1 没有 pcallk，调用约定不同，必须让用户能指定
    self.luaVer = @"5.2";
    self.verChips = [NSMutableArray array];
    NSArray* vers = @[@"自动", @"5.1", @"5.2", @"5.3"];
    CGFloat vx = 0;
    for (NSInteger i = 0; i < (NSInteger)vers.count; i++) {
        H5GGChip* c = H5GGMakeChip(vers[i], 22);
        c.titleLabel.font = [H5GGTheme font:10 bold:YES];
        c.tag = 400 + i;
        c.frame = CGRectMake(vx, 0, 44, 22);
        c.on = [vers[i] isEqualToString:self.luaVer];
        [c addTarget:self action:@selector(verTapped:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:c];
        [self.verChips addObject:c];
        vx += 48;
    }

    NSArray* specs = @[@"初始化",@"解析符号",@"扫描状态",@"设置State",@"验证",@"安装Helper",@"执行",@"事件模板"];
    NSMutableArray* bs = [NSMutableArray array];
    for (NSInteger i = 0; i < (NSInteger)specs.count; i++) {
        UIButton* b = H5GGBtn(specs[i], i == 6 ? [H5GGTheme accent] : [H5GGTheme card2], 26);
        b.tag = 20 + i;
        [b addTarget:self action:@selector(action:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:b];
        [bs addObject:b];
    }
    self.actionButtons = bs;

    self.stateField = H5GGFld(@"lua_State 地址，如 0x16bcd1234", 28);
    self.stateField.tag = 30;
    [self.scroll addSubview:self.stateField];

    self.logView = [[UITextView alloc] init];
    self.logView.backgroundColor = [H5GGTheme card];
    self.logView.textColor = [H5GGTheme text2];
    self.logView.font = [H5GGTheme mono:9.5 bold:NO];
    self.logView.editable = NO;
    self.logView.layer.cornerRadius = 8;
    self.logView.textContainerInset = UIEdgeInsetsMake(6, 6, 6, 6);
    self.logView.tag = 31;
    [self.scroll addSubview:self.logView];

    self.codeView = [[UITextView alloc] init];
    self.codeView.backgroundColor = [H5GGTheme card];
    self.codeView.textColor = [H5GGTheme text];
    self.codeView.font = [H5GGTheme mono:10.5 bold:NO];
    self.codeView.text = @"local e = game:eventBarn():AddEventByMetaName(\"AvatarChargeEnergy\")\ne:addAmount(1.0); e:duration(1.0); e:chargeBreath(true); e:Start(0)";
    self.codeView.autocapitalizationType = UITextAutocapitalizationTypeNone;
    self.codeView.autocorrectionType = UITextAutocorrectionTypeNo;
    self.codeView.spellCheckingType = UITextSpellCheckingTypeNo;
    self.codeView.layer.cornerRadius = 8;
    self.codeView.textContainerInset = UIEdgeInsetsMake(6, 6, 6, 6);
    self.codeView.tag = 40;
    [self.scroll addSubview:self.codeView];

    [self log:@"步骤：初始化 → 扫描 → 验证 已改为全自动，等待自动桥接…"];
    // [v16.3] 全自动桥接：仿参考源码 autoboot，进入本页即自动 init→scan→bind，
    // 无需手动点按钮。桥接内部已用 type(game)==table 选真主状态并排首位。
    [self autoBootstrapBridge];
}

// [v16.3] 后台自动完成 Lua 桥接全流程；失败静默，只执行一次。
- (void)autoBootstrapBridge {
    if (!h5gg) return;
    static BOOL booted = NO;
    if (booted) return;
    booted = YES;
    __weak H5GGBridgeVC* ws = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.4 * NSEC_PER_SEC)),
                   dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        [h5gg luaBridgeSetVersion:@"5.2"];
        BOOL ok = [h5gg luaBridgeInit:@"auto"];
        if (!ok) {
            dispatch_async(dispatch_get_main_queue(), ^{ [ws log:@"自动桥接：函数解析失败"]; });
            return;
        }
        NSDictionary* st0 = [h5gg luaBridgeStatus];
        if ([st0[@"state"] isEqualToString:@"0x0"] || [st0[@"candidates"] integerValue] == 0) {
            [h5gg luaBridgeScan:16];
        }
        NSDictionary* st = [h5gg luaBridgeStatus];
        NSString* state = st[@"state"] ?: @"0x0";
        if (![state isEqualToString:@"0x0"]) [h5gg luaBridgeSetState:state];
        dispatch_async(dispatch_get_main_queue(), ^{
            H5GGBridgeVC* ss = ws; if (!ss) return;
            [ss log:[NSString stringWithFormat:@"✓ 自动桥接完成：能力 %@ · 来源 %@ · state %@",
                     st[@"capabilities"] ?: @"0/3", st[@"symbolSource"] ?: @"?", state]];
            ss.stateField.text = state;
            [ss refresh];
        });
    });
}

- (void)verTapped:(H5GGChip*)c {
    NSArray* vers = @[@"自动", @"5.1", @"5.2", @"5.3"];
    NSInteger i = c.tag - 400;
    if (i < 0 || i >= (NSInteger)vers.count) return;
    self.luaVer = vers[i];
    for (NSUInteger k = 0; k < self.verChips.count; k++)
        [(H5GGChip*)self.verChips[k] setOn:(k == (NSUInteger)i)];
    if (h5gg) [h5gg luaBridgeSetVersion:self.luaVer];
    [self log:[NSString stringWithFormat:@"Lua 版本 → %@", self.luaVer]];
}

- (void)log:(NSString*)line
{
    if (!line.length) return;
    NSString* old = self.logView.text ?: @"";
    NSString* ts = [NSDateFormatter localizedStringFromDate:[NSDate date] dateStyle:NSDateFormatterNoStyle timeStyle:NSDateFormatterMediumStyle];
    NSString* add = [NSString stringWithFormat:@"[%@] %@\n", ts, line];
    self.logView.text = [old stringByAppendingString:add];
    if (self.logView.text.length > 4000)
        self.logView.text = [self.logView.text substringFromIndex:self.logView.text.length - 3000];
    [self.logView scrollRangeToVisible:NSMakeRange(self.logView.text.length - 1, 1)];
}

- (void)action:(UIButton*)b {
    if (!h5gg) { [H5GGNativeToast show:@"引擎未就绪"]; [self log:@"✗ 引擎未就绪"]; return; }
    NSInteger i = b.tag - 20;
    BOOL ok = NO;
    NSString* msg = @"";
    switch (i) {
        case 0:
            if (!h5gg.targetpid) { msg = @"请先到「搜索」页选择目标进程"; break; }
            [h5gg luaBridgeSetVersion:self.luaVer];
            ok = [h5gg luaBridgeInit:@"auto"];
            if (ok) {
                NSDictionary* st = [h5gg luaBridgeStatus];
                // [v15.6] 用能力口径汇报，不再用容易误读的「N/12 个函数」
                msg = [NSString stringWithFormat:@"就绪：能力 %@（来源 %@）",
                       st[@"capabilities"] ?: @"0/3", st[@"symbolSource"] ?: @"?"];
                // [v15.5] 函数就绪但还没绑定 lua_State 时自动扫一次：旧版要求用户
                // 依次点「初始化 → 扫描 → 设置State → 验证」，任一步漏掉就「全不可用」。
                if ([st[@"state"] isEqualToString:@"0x0"]) {
                    [self log:@"函数已就绪，自动扫描 lua_State…"];
                    __weak H5GGBridgeVC* ws0 = self;
                    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                        int sn = [h5gg luaBridgeScan:8];
                        NSDictionary* s2 = [h5gg luaBridgeStatus];
                        dispatch_async(dispatch_get_main_queue(), ^{
                            H5GGBridgeVC* ss = ws0; if (!ss) return;
                            NSArray* list = s2[@"candidateList"] ?: @[];
                            if (list.count) {
                                ss.stateField.text = list.firstObject;
                                BOOL ok2 = [h5gg luaBridgeSetState:list.firstObject];
                                [ss log:[NSString stringWithFormat:@"自动绑定 lua_State %@ %@",
                                         list.firstObject, ok2 ? @"✓" : @"✗"]];
                            } else {
                                NSString* se = [s2[@"error"] description] ?: @"";
                                [ss log:[NSString stringWithFormat:@"自动扫描未找到 lua_State（%d）%@",
                                         sn, se.length ? [NSString stringWithFormat:@" · %@", se] : @""]];
                            }
                            [ss refresh];
                        });
                    });
                }
            } else {
                NSDictionary* st = [h5gg luaBridgeStatus];
                NSString* e = [st[@"error"] description] ?: @"";
                msg = e.length ? [NSString stringWithFormat:@"初始化失败：%@", e]
                               : @"初始化失败：该游戏 Lua 符号被 strip";
            }
            break;
        case 1: {
            // 先查 Mach-O 符号表（未 strip 时一次拿全），再用 dlsym 兜底
            int n1 = [h5gg luaBridgeSymtab];
            int n2 = [h5gg luaBridgeDlsym];
            int total = n1 + n2;
            ok = total > 0;
            NSDictionary* st = [h5gg luaBridgeStatus];
            if (ok) {
                msg = [NSString stringWithFormat:@"解析到 %d 个函数（符号表 %d / dlsym %d，来源 %@）",
                       total, n1, n2, st[@"symbolSource"] ?: @"?"];
            } else {
                // [v15] symtab/dlsym 都没命中，通常意味着 Lua 被 strip 静态链入。
                // 点「初始化」会走函数序言签名校验的偏移回退（对光遇有效）；
                // 若仍失败，可在下方填入该游戏版本的自定义偏移。
                msg = @"未找到 lua_* 符号：该二进制已 strip。请点「初始化」自动校验回退，或在下方填自定义偏移";
            }
            break;
        }
        case 2: {
            // 全内存扫描约 0.5~1s，放到后台，避免主线程卡住被判 watchdog
            [self log:@"扫描中…"];
            [H5GGNativeToast show:@"正在扫描 lua_State…"];
            __weak H5GGBridgeVC* ws = self;
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                int n = [h5gg luaBridgeScan:16];
                NSDictionary* st = [h5gg luaBridgeStatus];
                dispatch_async(dispatch_get_main_queue(), ^{
                    H5GGBridgeVC* ss = ws; if (!ss) return;
                    NSArray* list = st[@"candidateList"] ?: @[];
                    NSString* m = [NSString stringWithFormat:@"扫描到 %d 个 lua_State", n];
                    NSString* e = [st[@"error"] description] ?: @"";
                    [ss log:[NSString stringWithFormat:@"%@ %@%@", n > 0 ? @"✓" : @"✗", m,
                             e.length ? [NSString stringWithFormat:@" · %@", e] : @""]];
                    if (list.count) {
                        // [v15.1] 自动采用首个候选，并把全部地址列出来供切换 ——
                        // 旧版只报数量不给地址，用户根本无法填「设置State」。
                        NSString* first = list.firstObject;
                        ss.stateField.text = first;
                        BOOL okSet = [h5gg luaBridgeSetState:first];
                        [ss log:[NSString stringWithFormat:@"已选用首个候选 %@ %@", first, okSet ? @"✓" : @"✗"]];
                        for (NSInteger i = 0; i < (NSInteger)list.count; i++) {
                            [ss log:[NSString stringWithFormat:@"  候选%ld: %@", (long)(i + 1), list[i]]];
                        }
                        if (list.count > 1) {
                            NSMutableArray* items = [NSMutableArray array];
                            for (NSInteger i = 0; i < (NSInteger)list.count; i++) {
                                NSString* addr = list[i];
                                NSString* sub = (i == 0) ? @"首个候选（已自动选用）" : @"点按切换为此状态";
                                [items addObject:[H5GGActionItem title:addr subtitle:sub icon:@"bolt.fill" handler:^{
                                    H5GGBridgeVC* s2 = ws; if (!s2) return;
                                    s2.stateField.text = addr;
                                    BOOL ok2 = [h5gg luaBridgeSetState:addr];
                                    [s2 log:[NSString stringWithFormat:@"%@ 切换到 %@ · 请点「验证」确认", ok2 ? @"✓" : @"✗", addr]];
                                    [H5GGNativeToast show:ok2 ? @"已切换 lua_State" : @"该地址未通过结构校验"];
                                    [s2 refresh];
                                }]];
                            }
                            [H5GGActionSheet showTitle:@"选择 lua_State" items:items];
                        }
                    }
                    [H5GGNativeToast show:n > 0 ? m : @"未发现 lua_State"];
                    [ss refresh];
                });
            });
            return;
        }
        case 3: {
            NSString* s = self.stateField.text;
            if (!s.length) { msg = @"请填写 lua_State 地址"; break; }
            ok = [h5gg luaBridgeSetState:s];
            msg = ok ? [NSString stringWithFormat:@"已设置 lua_State %@", s] : @"设置失败：地址无效";
            break;
        }
        case 4: {
            ok = [h5gg luaBridgeValidate];
            msg = ok ? @"状态验证通过，可以执行 Lua" : @"验证失败：先完成 初始化/扫描/设置State";
            break;
        }
        case 5: {
            NSString* r = [h5gg luaBridgeInstallHelpers];
            ok = YES;
            msg = r.length ? r : @"Helper 已安装";
            break;
        }
        case 6: {
            NSString* code = self.codeView.text ?: @"";
            if (!code.length) { msg = @"代码为空"; break; }
            NSString* r = [h5gg luaBridgeExec:code];
            ok = (r.length == 0);
            msg = ok ? @"执行成功" : [NSString stringWithFormat:@"执行失败: %@", r];
            break;
        }
        case 7: {
            // [v14] 事件模板：从 lua事件详细.md (1337 事件) 抽取的常用事件里选择，生成可编辑模板
            __weak H5GGBridgeVC* ws = self;
            NSMutableArray* items = [NSMutableArray array];
            for (H5GGEventEntry* entry in H5GGCommonEvents()) {
                H5GGEventEntry* captured = entry;
                NSString* sub = [NSString stringWithFormat:@"%lu 个参数", (unsigned long)entry.params.count];
                [items addObject:[H5GGActionItem title:entry.name subtitle:sub icon:@"bolt.fill" handler:^{
                    H5GGBridgeVC* ss = ws; if (!ss) return;
                    ss.codeView.text = H5GGEventTemplate(captured);
                    [ss log:[NSString stringWithFormat:@"已载入事件模板: %@", captured.name]];
                }]];
            }
            [H5GGActionSheet showTitle:@"选择光遇事件模板" items:items];
            ok = YES; msg = [NSString stringWithFormat:@"共 %lu 个常用事件", (unsigned long)items.count];
            break;
        }
    }
    [self log:[NSString stringWithFormat:@"%@ %@", ok ? @"✓" : @"✗", msg]];
    [H5GGNativeToast show:msg];
    [self refresh];
}

- (void)refresh {
    if (!h5gg) return;
    NSDictionary* st = [h5gg luaBridgeStatus];
    if (!st.count) { self.statusLabel.text = @"状态: 未初始化"; return; }
    // [v11] 原来把所有键拼成一行，屏幕上几乎无法阅读；改为三条要点
    NSString* err = [st[@"error"] description] ?: @"";
    // [v15.3] 显示 profile + 核心函数（真正决定能否执行的 7 个）+ 总数
    // [v15.4] 追加来源标识：signature = 偏移失效后按机器码特征自愈成功
    NSString* profile = st[@"profile"] ?: @"none";
    NSString* src = st[@"symbolSource"] ?: @"none";
    NSString* srcTag = @"";
    if ([src isEqualToString:@"signature"])      srcTag = @" · 特征自愈";
    else if ([src isEqualToString:@"mismatch"])  srcTag = @" · ⚠偏移失效";
    // [v15.6] 首行改为「能力」口径：能否执行 / 读全局 / 调用，才是用户真正关心的。
    // 旧版显示「核心 6/7 · 函数 5/12」时，功能其实已经可用，却被误读成故障。
    NSString* caps = st[@"capabilities"] ?: @"0/3";
    NSString* line1 = [NSString stringWithFormat:@"能力 %@（执行%@ 读全局%@ 调用%@） · 函数 %@/%@ · %@ · Lua %@%@",
                       caps,
                       [st[@"canExecute"] boolValue] ? @"✓" : @"✗",
                       [st[@"canReadGlobal"] boolValue] ? @"✓" : @"✗",
                       [st[@"canCallFunction"] boolValue] ? @"✓" : @"✗",
                       st[@"resolved"] ?: @0, st[@"resolvedTotal"] ?: @12,
                       profile, st[@"luaVersion"] ?: @"auto", srcTag];
    NSString* line2 = [NSString stringWithFormat:@"核心 %@/%@ · state %@ · pid %@ · helper %@",
                       st[@"coreResolved"] ?: @0, st[@"coreTotal"] ?: @5,
                       st[@"state"] ?: @"0x0", st[@"pid"] ?: @0,
                       [st[@"helpersInstalled"] boolValue] ? @"已装" : @"未装"];
    NSString* line3 = [st[@"bootstrap"] boolValue] ? @"自举模式：读全局/调用已由核心函数合成" : @"";
    NSMutableArray* lines = [NSMutableArray arrayWithObjects:line1, line2, nil];
    if (line3.length) [lines addObject:line3];
    if (err.length) [lines addObject:[NSString stringWithFormat:@"⚠ %@", err]];
    NSString* plog = st[@"pickLog"];
    if ([plog isKindOfClass:NSString.class] && plog.length)
        [lines addObject:[NSString stringWithFormat:@"state 自检: %@", plog]];
    self.statusLabel.text = [lines componentsJoinedByString:@"\n"];
}

- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width, h = self.view.bounds.size.height, pad = 6;
    BOOL land = w > h;
    CGFloat y = 4;
    CGFloat gap = 5;
    NSInteger cols = 4;
    CGFloat bw = (w - 2*pad - gap*(cols-1)) / cols;
    for (NSInteger i = 0; i < (NSInteger)self.actionButtons.count; i++) {
        UIButton* b = self.actionButtons[i];
        NSInteger r = i / cols, c = i % cols;
        b.frame = CGRectMake(pad + c*(bw+gap), y + r*(26+gap), bw, 26);
    }
    y += 2 * (26 + gap) + 2;

    for (NSInteger i = 0; i < (NSInteger)self.verChips.count; i++)
        [(UIView*)self.verChips[i] setFrame:CGRectMake(pad + i*48, y, 44, 22)];
    y += 26;

    self.statusLabel.frame = CGRectMake(pad, y, w - 2*pad, 44); y += 46;
    self.stateField.frame = CGRectMake(pad, y, w - 2*pad, 26); y += 30;

    CGFloat usableH = h - H5GGTabReserve(self.view.bounds.size);
    CGFloat rest = MAX(120, usableH - y - 4);
    CGFloat logH = land ? rest * 0.45 : rest * 0.34;
    self.logView.frame = CGRectMake(pad, y, w - 2*pad, logH);
    y += logH + 5;
    self.codeView.frame = CGRectMake(pad, y, w - 2*pad, MAX(70, usableH - y - 2));
    self.scroll.contentSize = CGSizeMake(w, usableH);
}

@end

// ===========================================================================
// 6. Lua 控制台
// ===========================================================================
@interface H5GGConsoleVC : H5GGPageVC
@property (nonatomic, strong) H5GGLuaConsoleView* console;
@end
@implementation H5GGConsoleVC
- (void)buildContent {
    self.scroll.hidden = YES;
    self.console = [[H5GGLuaConsoleView alloc] initWithFrame:self.view.bounds];
    self.console.embedded = YES;
    [self.view addSubview:self.console];
}
- (void)layoutContent {
    CGSize s = self.view.bounds.size;
    CGFloat reserve = H5GGTabReserve(s);
    self.console.frame = CGRectMake(4, 4, s.width - 8, s.height - 4 - reserve);
}
@end

// ===========================================================================
// 7. 设置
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
@property (nonatomic, strong) UILabel* favLabel;
@property (nonatomic, strong) NSArray* actionBtns;
@end

@implementation H5GGSettingsVC

- (void)buildContent {
    UILabel* h1 = H5GGLbl(@"搜索范围", 11.5, YES, [H5GGTheme accent2]);
    h1.tag = 1; [self.scroll addSubview:h1];

    self.fromField = H5GGFld(@"下限 0x0", 28); self.fromField.tag = 2; [self.scroll addSubview:self.fromField];
    self.toField = H5GGFld(@"上限 0x200000000", 28); self.toField.tag = 3; [self.scroll addSubview:self.toField];
    self.saveRangeBtn = H5GGBtn(@"保存范围", [H5GGTheme accent], 28);
    self.saveRangeBtn.tag = 4;
    [self.saveRangeBtn addTarget:self action:@selector(saveRange) forControlEvents:UIControlEventTouchUpInside];
    [self.scroll addSubview:self.saveRangeBtn];

    UILabel* h2 = H5GGLbl(@"浮点误差", 11.5, YES, [H5GGTheme accent2]);
    h2.tag = 5; [self.scroll addSubview:h2];
    self.tolField = H5GGFld(@"如 0.01，0 表示精确匹配", 28); self.tolField.tag = 6; [self.scroll addSubview:self.tolField];
    UIButton* applyTol = H5GGBtn(@"应用", [H5GGTheme card2], 28);
    applyTol.tag = 7;
    [applyTol addTarget:self action:@selector(applyTolerance) forControlEvents:UIControlEventTouchUpInside];
    [self.scroll addSubview:applyTol];

    UILabel* h3 = H5GGLbl(@"窗口与外观", 11.5, YES, [H5GGTheme accent2]);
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
    self.fullSwitch.transform = CGAffineTransformMakeScale(0.75, 0.75);
    self.fullSwitch.tag = 11;
    [self.fullSwitch addTarget:self action:@selector(fullChanged) forControlEvents:UIControlEventValueChanged];
    [self.scroll addSubview:self.fullSwitch];

    UILabel* fullLab = H5GGLbl(@"全屏模式", 10.5, NO, [H5GGTheme text]);
    fullLab.tag = 12; [self.scroll addSubview:fullLab];

    self.followSwitch = [[UISwitch alloc] init];
    self.followSwitch.on = gWindowLayout.followOrientation;
    self.followSwitch.onTintColor = [H5GGTheme accent];
    self.followSwitch.transform = CGAffineTransformMakeScale(0.75, 0.75);
    self.followSwitch.tag = 13;
    [self.followSwitch addTarget:self action:@selector(followChanged) forControlEvents:UIControlEventValueChanged];
    [self.scroll addSubview:self.followSwitch];

    UILabel* followLab = H5GGLbl(@"跟随横竖屏", 10.5, NO, [H5GGTheme text]);
    followLab.tag = 14; [self.scroll addSubview:followLab];

    self.themeSel = [[UISegmentedControl alloc] initWithItems:@[@"深色", @"浅色", @"系统"]];
    self.themeSel.selectedSegmentIndex = [H5GGTheme style];
    self.themeSel.tintColor = [H5GGTheme accent];
    self.themeSel.tag = 15;
    if (@available(iOS 13.0, *)) self.themeSel.selectedSegmentTintColor = [H5GGTheme accent];
    [self.themeSel addTarget:self action:@selector(themeChanged) forControlEvents:UIControlEventValueChanged];
    [self.scroll addSubview:self.themeSel];

    self.favLabel = H5GGLbl(@"", 9.5, NO, [H5GGTheme text2]);
    self.favLabel.tag = 16;
    [self.scroll addSubview:self.favLabel];

    NSArray* specs = @[@"复位窗口", @"显示悬浮球", @"隐藏面板", @"制作dylib插件", @"关于"];
    NSMutableArray* acts = [NSMutableArray array];
    for (NSInteger i = 0; i < (NSInteger)specs.count; i++) {
        UIButton* b = H5GGBtn(specs[i], [H5GGTheme card2], 27);
        b.tag = 60 + i;
        [b addTarget:self action:@selector(action:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:b];
        [acts addObject:b];
    }
    self.actionBtns = acts;

    UIButton* clearFav = H5GGBtn(@"清空收藏", [H5GGTheme danger], 27);
    clearFav.tag = 70;
    [clearFav addTarget:self action:@selector(clearFavorites) forControlEvents:UIControlEventTouchUpInside];
    [self.scroll addSubview:clearFav];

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
    self.favLabel.text = [NSString stringWithFormat:@"收藏地址：%lu 条（搜索页「收藏」可分页查看）",
                          (unsigned long)[H5GGAddressBook shared].count];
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

- (void)clearFavorites {
    [H5GGAlert confirm:@"确定清空所有收藏地址？" title:@"清空收藏" completion:^(BOOL ok) {
        if (!ok) return;
        [[H5GGAddressBook shared].items removeAllObjects];
        [[H5GGAddressBook shared] save];
        [[NSNotificationCenter defaultCenter] postNotificationName:@"H5GGFavoritesChanged" object:nil];
        [H5GGNativeToast show:@"已清空收藏"];
        [self refresh];
    }];
}

- (void)themeChanged {
    [H5GGTheme setStyle:(H5GGThemeStyle)self.themeSel.selectedSegmentIndex];
    H5GGApplyThemeToWeb();   // [v0.0.1] 同步脚本页（WebView）主题
    // [v0.0.1] 主题切换交给 reloadForTheme 做平滑淡出/淡入过渡
    if (self.owner && [self.owner respondsToSelector:@selector(reloadForTheme)])
        [self.owner performSelector:@selector(reloadForTheme)];
    else if (self.owner && [self.owner respondsToSelector:@selector(refreshAll)])
        [self.owner performSelector:@selector(refreshAll)];
}
- (void)scaleChanged {
    self.scaleLabel.text = [NSString stringWithFormat:@"%d%%", (int)self.scaleSlider.value];
    [H5GGWindowManager applyLayoutWithScale:self.scaleSlider.value fullscreen:self.fullSwitch.on];
}
- (void)fullChanged { [H5GGWindowManager applyLayoutWithScale:self.scaleSlider.value fullscreen:self.fullSwitch.on]; }
- (void)followChanged { gWindowLayout.followOrientation = self.followSwitch.on; }

// [v0.0.1] 制作专属 dylib 插件：依次选择悬浮图标(≤512KB)和菜单 HTML(≤2MB)，
// 调用原版 makeTweak 把当前 H5GG.dylib 内的 stub 占位替换为自定义内容并重新签名。
- (void)makeDylibPlugin {
    if (!h5gg) { [H5GGNativeToast show:@"引擎未就绪"]; return; }
    [TopShow filePicker:@[@"public.image"] callback:^(NSString* iconPath) {
        if (!iconPath.length) return;
        dispatch_async(dispatch_get_main_queue(), ^{
            [TopShow filePicker:@[@"public.html", @"public.text"] callback:^(NSString* htmlPath) {
                if (!htmlPath.length) return;
                dispatch_async(dispatch_get_main_queue(), ^{
                    NSString* result = [h5gg makeTweak:iconPath with:htmlPath];
                    [H5GGAlert alert:result ?: @"制作失败" title:@"制作 dylib 插件"];
                });
            }];
        });
    }];
}

- (void)action:(UIButton*)b {
    switch (b.tag - 60) {
        case 0: [H5GGWindowManager reset]; self.scaleSlider.value = 94; self.scaleLabel.text = @"94%"; self.fullSwitch.on = NO; break;
        case 1: showFloatWindow(YES); break;
        case 2: showFloatWindow(NO); break;
        case 3: [self makeDylibPlugin]; break;
        case 4: [H5GGAlert alert:[NSString stringWithFormat:@"H5GG v%@\n优化内存引擎 · 宿主 Lua 桥接 · 液态玻璃 UI · 指针链", @H5GG_VERSION_STR] title:@"关于"]; break;
    }
}

- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width, pad = 8;
    BOOL land = w > self.view.bounds.size.height;
    CGFloat colW = land ? (w - 3*pad) / 2.0 : (w - 2*pad);
    CGFloat y = 4;

    UIView* h1 = [self.scroll viewWithTag:1]; h1.frame = CGRectMake(pad, y, colW, 15); y += 18;
    CGFloat half = (colW - 6) / 2.0;
    self.fromField.frame = CGRectMake(pad, y, half, 28);
    self.toField.frame = CGRectMake(pad + half + 6, y, half, 28);
    self.saveRangeBtn.frame = CGRectMake(pad, y + 32, colW, 28);
    CGFloat leftBottom = y + 32 + 28;

    CGFloat y2 = (land ? 4 : leftBottom + 10);
    CGFloat x2 = land ? (pad * 2 + colW) : pad;

    UIView* h2 = [self.scroll viewWithTag:5]; h2.frame = CGRectMake(x2, y2, colW, 15); y2 += 18;
    self.tolField.frame = CGRectMake(x2, y2, colW - 56, 28);
    UIView* applyTol = [self.scroll viewWithTag:7];
    applyTol.frame = CGRectMake(x2 + colW - 50, y2, 50, 28);
    y2 += 34;

    UIView* h3 = [self.scroll viewWithTag:8]; h3.frame = CGRectMake(x2, y2, colW, 15); y2 += 18;

    self.scaleLabel.frame = CGRectMake(x2 + colW - 44, y2, 44, 13);
    self.scaleSlider.frame = CGRectMake(x2, y2 + 1, colW - 50, 24); y2 += 28;

    UIView* fullLab = [self.scroll viewWithTag:12];
    fullLab.frame = CGRectMake(x2, y2, colW - 56, 22);
    self.fullSwitch.center = CGPointMake(x2 + colW - 22, y2 + 11); y2 += 28;

    UIView* followLab = [self.scroll viewWithTag:14];
    followLab.frame = CGRectMake(x2, y2, colW - 56, 22);
    self.followSwitch.center = CGPointMake(x2 + colW - 22, y2 + 11); y2 += 28;

    self.themeSel.frame = CGRectMake(x2, y2, colW, 26); y2 += 30;

    self.favLabel.frame = CGRectMake(x2, y2, colW, 13); y2 += 17;

    CGFloat by = y2 + 2;
    CGFloat bx = x2;
    CGFloat gap = 5, bw = (colW - gap) / 2.0;
    for (NSInteger i = 0; i < (NSInteger)self.actionBtns.count; i++) {
        UIView* b = self.actionBtns[i];
        NSInteger r = i / 2, c = i % 2;
        b.frame = CGRectMake(bx + c*(bw+gap), by + r*(27+gap), bw, 27);
    }
    // [v0.0.1] 按实际按钮行数计算，避免新增「制作dylib插件」后与「清空收藏」重叠/显示不全
    NSInteger rows = (self.actionBtns.count + 1) / 2;
    CGFloat clearY = by + rows*(27+gap) + 6;
    UIView* clearFav = [self.scroll viewWithTag:70];
    clearFav.frame = CGRectMake(bx, clearY, colW, 27);

    CGFloat contentH = MAX(leftBottom, clearY + 27) + 60;
    self.scroll.contentSize = CGSizeMake(w, contentH);
}
@end

// ===========================================================================
// 8. 根控制器
// ===========================================================================
// 主题切换需要重建界面：主题色写死在每个控件的 backgroundColor / textColor 上，
// 只刷 tint 不可能让几十个已有 label 变色。重建是最省事也最可靠的做法。
static H5GGTabBarController* gTabController = nil;
static void H5GGReinstallNativeUI(NSInteger tab);

@interface H5GGTabBarController : FloatController <H5GGTabSwitching, H5GGMemoryNavigator>@property (nonatomic, strong) H5GGGlassTabBar* tabBar;
@property (nonatomic, strong) UIView* header;
@property (nonatomic, strong) H5GGGlassView* headerGlass;
@property (nonatomic, strong) H5GGAuroraView* aurora;
@property (nonatomic, strong) NSArray<H5GGPageVC*>* pages;
@property (nonatomic, assign) NSInteger currentTab;
@property (nonatomic, assign) BOOL switching;
@property (nonatomic, strong) UIView* panel;
@property (nonatomic, strong) H5GGPointerPanel* pointerPanel;
@property (nonatomic, strong) UILabel* headTitle;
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
    gMemNav = self;

    // 面板：圆角 + 阴影（内容由极光层提供）
    UIView* panel = [[UIView alloc] initWithFrame:CGRectZero];
    panel.backgroundColor = [H5GGTheme bg];
    panel.layer.cornerRadius = 14;
    panel.layer.masksToBounds = YES;
    panel.layer.borderWidth = 0.8;
    panel.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.16].CGColor;
    [self.view addSubview:panel];
    self.panel = panel;
    gNativePanel = panel;

    // 极光背景（玻璃的折射内容）
    self.aurora = [[H5GGAuroraView alloc] initWithFrame:panel.bounds];
    self.aurora.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    [panel addSubview:self.aurora];

    // 顶栏（玻璃）
    UIView* header = [[UIView alloc] init];
    header.backgroundColor = [UIColor clearColor];
    [panel addSubview:header];
    self.header = header;

    self.headerGlass = [[H5GGGlassView alloc] initWithFrame:header.bounds];
    self.headerGlass.cornerRadius = 9;
    self.headerGlass.showShadow = NO;
    [header addSubview:self.headerGlass];

    self.headTitle = H5GGLbl(@"H5GG Workbench", 11.5, YES, [H5GGTheme text]);
    self.headTitle.tag = 1;
    [self.headerGlass.effectView.contentView addSubview:self.headTitle];

    NSArray* ctlSpecs = @[@"─", @"▢", @"✕"];
    for (int i = 0; i < 3; i++) {
        UIButton* b = H5GGBtn(ctlSpecs[i], [UIColor colorWithWhite:1.0 alpha:0.10], 20);
        [b setTitleColor:[H5GGTheme text] forState:UIControlStateNormal];
        b.titleLabel.font = [H5GGTheme font:12 bold:YES];
        b.tag = 300 + i;
        [b addTarget:self action:@selector(headerAction:) forControlEvents:UIControlEventTouchUpInside];
        [self.headerGlass.effectView.contentView addSubview:b];
    }

    UIPanGestureRecognizer* pan = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(panPanel:)];
    pan.maximumNumberOfTouches = 1;
    [header addGestureRecognizer:pan];

    // 页面
    H5GGHomeVC* home = [[H5GGHomeVC alloc] init];
    H5GGSearchVC* search = [[H5GGSearchVC alloc] init];
    H5GGMemoryVC* memory = [[H5GGMemoryVC alloc] init];
    H5GGScriptVC* script = [[H5GGScriptVC alloc] init];
    H5GGBridgeVC* bridge = [[H5GGBridgeVC alloc] init];
    H5GGConsoleVC* console = [[H5GGConsoleVC alloc] init];
    H5GGSettingsVC* settings = [[H5GGSettingsVC alloc] init];
    self.pages = @[home, search, memory, script, bridge, console, settings];
    for (H5GGPageVC* p in self.pages) {
        p.owner = self;
        [self addChildViewController:p];
        [panel addSubview:p.view];
        [p didMoveToParentViewController:self];
    }

    // 玻璃 TabBar
    self.tabBar = [[H5GGGlassTabBar alloc] initWithTitles:@[@"主页",@"搜索",@"内存",@"脚本",@"桥接",@"控制台",@"设置"]
                                                   icons:@[@"house.fill",@"magnifyingglass",@"memorychip",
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
    NSNotificationCenter* nc = [NSNotificationCenter defaultCenter];
    [nc addObserver:self selector:@selector(onFavChanged) name:@"H5GGFavoritesChanged" object:nil];
    // [v0.0.1] 横竖屏实时刷新 + 跟随系统深浅色切换带过渡动画
    [nc addObserver:self selector:@selector(onOrientationChanged) name:@"H5GGOrientationChanged" object:nil];
    [nc addObserver:self selector:@selector(onSystemThemeChanged)
               name:UIApplicationDidBecomeActiveNotification object:nil];
    objc_setAssociatedObject(self, "h5ggLastDark", @([H5GGTheme isDark]), OBJC_ASSOCIATION_RETAIN);
}

- (void)traitCollectionDidChange:(UITraitCollection*)previousTraitCollection {
    [super traitCollectionDidChange:previousTraitCollection];
    [self onSystemThemeChanged];
}

- (void)onOrientationChanged {
    [self.view setNeedsLayout];
    [self refreshAll];
}

// 跟随系统主题时，检测深浅色是否真的变化，变化时以淡入淡出过渡重建界面
- (void)onSystemThemeChanged {
    BOOL nowDark = [H5GGTheme isDark];
    NSNumber* last = objc_getAssociatedObject(self, "h5ggLastDark");
    if (last && last.boolValue == nowDark) return;
    objc_setAssociatedObject(self, "h5ggLastDark", @(nowDark), OBJC_ASSOCIATION_RETAIN);
    if ([H5GGTheme style] != H5GGThemeStyleSystem) return;
    [self reloadForTheme];
}

- (void)dealloc { [[NSNotificationCenter defaultCenter] removeObserver:self]; }
- (void)onFavChanged {
    [(H5GGSettingsVC*)self.pages[6] refresh];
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
    self.aurora.backgroundColor = [H5GGTheme bg];
    self.headTitle.textColor = [H5GGTheme text];
    [self.tabBar updateStyles];
    [self.view setNeedsLayout];
}

// [v0.0.1] 主题切换：淡出 → 重建 → 淡入，带过渡动画，不再瞬间生硬闪变
- (void)reloadForTheme {
    NSInteger tab = self.currentTab;
    UIView* oldView = self.view;
    [UIView animateWithDuration:0.16 delay:0 options:UIViewAnimationOptionAllowUserInteraction
                     animations:^{ oldView.alpha = 0.15; }
                     completion:^(BOOL finished) {
        dispatch_async(dispatch_get_main_queue(), ^{
            H5GGReinstallNativeUI(tab);
            UIView* newView = gTabController.view;
            newView.alpha = 0.15;
            [UIView animateWithDuration:0.24 delay:0 options:UIViewAnimationOptionAllowUserInteraction
                             animations:^{ newView.alpha = 1.0; }
                             completion:nil];
        });
    }];
}

#pragma mark - H5GGMemoryNavigator
- (void)jumpToMemoryAddress:(NSString*)address type:(NSString*)type {
    if (!address.length) return;
    [self showTab:2];
    H5GGMemoryVC* mem = (H5GGMemoryVC*)self.pages[2];
    [mem jumpToAddress:address type:type];
}

- (void)openFavoritesTab {
    [self showTab:1];
    H5GGSearchVC* s = (H5GGSearchVC*)self.pages[1];
    s.segment.selectedSegmentIndex = 1;
    [s segmentChanged];
}

- (void)openPointerScan:(NSString*)address type:(NSString*)type {
    if (!address.length) return;
    if (!self.pointerPanel) {
        H5GGPointerPanel* p = [[H5GGPointerPanel alloc] initWithFrame:self.panel.bounds];
        __weak H5GGTabBarController* ws = self;
        p.onClose = ^{ ws.pointerPanel = nil; };
        self.pointerPanel = p;
        [self.panel addSubview:p];
    }
    [self.pointerPanel configureForAddress:address type:type];
    [self.panel bringSubviewToFront:self.pointerPanel];
    [self.pointerPanel layoutInBounds:self.panel.bounds];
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

    CGFloat headerH = 28;
    self.header.frame = CGRectMake(6, 4, pw - 12, headerH);
    self.headerGlass.frame = self.header.bounds;
    self.headTitle.frame = CGRectMake(9, 0, pw - 120, headerH);
    for (int i = 0; i < 3; i++) {
        UIView* b = [self.headerGlass.effectView.contentView viewWithTag:300 + i];
        b.frame = CGRectMake(self.header.bounds.size.width - 26 - (2 - i) * 26, (headerH - 20)/2, 24, 20);
    }

    CGFloat top = headerH + 8;
    if (land) {
        CGFloat railW = 52;
        self.tabBar.frame = CGRectMake(4, top, railW, ph - top - 6);
        for (H5GGPageVC* p in self.pages) {
            p.view.frame = CGRectMake(railW + 4, top, pw - railW - 8, ph - top - 4);
            p.scroll.contentInset = UIEdgeInsetsMake(2, 0, 6, 0);
        }
    } else {
        CGFloat tabH = 46;
        self.tabBar.frame = CGRectMake(7, ph - tabH - 5, pw - 14, tabH);
        for (H5GGPageVC* p in self.pages) {
            p.view.frame = CGRectMake(0, top, pw, ph - top);
            // 内容穿过 Tab 之下，玻璃才有东西可折射
            p.scroll.contentInset = UIEdgeInsetsMake(2, 0, tabH + 10, 0);
        }
    }

    if (self.pointerPanel) {
        [self.panel bringSubviewToFront:self.pointerPanel];
        [self.pointerPanel layoutInBounds:self.panel.bounds];
    }
}

@end

// ===========================================================================
// 9. 安装入口
// ===========================================================================
static void H5GGInstallNativeUI(UIWindow* win, H5GGTabBarController* rootVC)
{
    // [v15.2] 首次安装时恢复持久化的主题选择（后续重建不再覆盖）
    static dispatch_once_t onceTheme;
    dispatch_once(&onceTheme, ^{ [H5GGTheme loadSavedStyle]; });
    // [v0.0.1] 实时横竖屏监听
    [H5GGWindowManager installOrientationObserver];

    gTabController = rootVC;
    win.rootViewController = rootVC;
    if (@available(iOS 9.0, *)) [rootVC loadViewIfNeeded];

    rootVC.panel.frame = [H5GGWindowManager computeRectForSize:win.frame.size];
    gWindowLayout.lastAppliedRect = rootVC.panel.frame;
    gNativePanel = rootVC.panel;
    if (PGVSharedData) PGVSharedData->floatMenuRect = rootVC.panel.frame;

}

// 主题切换重建：保留面板位置/尺寸与当前 Tab
static void H5GGReinstallNativeUI(NSInteger tab)
{
    UIWindow* win = floatWindow;
    if (!win || win.hidden) win = H5GGAlertHostWindow();
    if (!win) return;

    CGRect keep = gNativePanel ? gNativePanel.frame : CGRectZero;

    H5GGTabBarController* vc = [[H5GGTabBarController alloc] init];
    H5GGInstallNativeUI(win, vc);

    if (!CGRectIsEmpty(keep)) {
        vc.panel.frame = keep;
        gWindowLayout.lastAppliedRect = keep;
        if (PGVSharedData) PGVSharedData->floatMenuRect = keep;
        [vc.view setNeedsLayout];
    }
    [vc showTab:tab];
    H5GGApplyThemeToWeb();   // [v0.0.1] 重建后同步脚本页主题
}

#endif /* H5GG_NativeUI_h */
