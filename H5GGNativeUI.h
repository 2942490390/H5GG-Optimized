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
    UILabel* ver = H5GGLbl([NSString stringWithFormat:@"v%@  ·  优化引擎 / ggLua / 宿主桥接", @H5GG_VERSION_STR],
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
@interface H5GGScriptVC : H5GGPageVC <UITextViewDelegate>
@property (nonatomic, strong) UISegmentedControl* modeTab;   // [v17.4] 仅两个：JS脚本 / H5页面
@property (nonatomic, strong) UITextView* codeView;           // [v17.4] 代码编辑区（JS 或 HTML），与控制台同字号
@property (nonatomic, strong) UIButton* openBtn;              // 右侧「打开」按钮（运行代码）
@property (nonatomic, strong) UIButton* loadFileBtn;          // [v17.4] 加载本地 html/js 文件
@property (nonatomic, strong) UITextField* urlField;          // [v17.5] 在线链接 http(s) 输入框
@property (nonatomic, strong) UIButton* runUrlBtn;            // [v17.5] 「运行链接」按钮
@end
@implementation H5GGScriptVC

// [v17.4] 脚本页重做：
//  · 只保留两个 tab：JS脚本 / H5页面
//  · 代码编辑区（UITextView）与控制台代码区同字号、铺满剩余空间
//  · 恢复「加载本地文件」功能：调用 h5gg.pickScriptFile 选 .js/.html，
//    readTextFile 读出内容填入代码区，再按后缀自动切到对应 tab。
//  · 不写死任何链接/代码，用户内容持久化到 NSUserDefaults。
static NSString* const kH5GGJSCodeKey    = @"h5gg.script.jsCode";
static NSString* const kH5GGHtmlCodeKey  = @"h5gg.script.htmlCode";
static NSString* const kH5GGUrlKey       = @"h5gg.script.url";   // [v17.5] 在线链接持久化

- (NSInteger)currentMode { return self.modeTab ? self.modeTab.selectedSegmentIndex : 0; }

- (void)buildContent {
    // 液态玻璃 tab（与控制台同款胶囊样式）—— 仅 JS脚本 / H5页面
    self.modeTab = [[UISegmentedControl alloc] initWithItems:@[@"JS脚本", @"H5页面"]];
    self.modeTab.selectedSegmentIndex = 0;
    if (@available(iOS 13.0, *)) {
        self.modeTab.selectedSegmentTintColor = [H5GGTheme accent];
        [self.modeTab setTitleTextAttributes:@{NSForegroundColorAttributeName:[UIColor whiteColor],
                                               NSFontAttributeName:[H5GGTheme font:10 bold:YES]}
                                    forState:UIControlStateSelected];
        [self.modeTab setTitleTextAttributes:@{NSForegroundColorAttributeName:[H5GGTheme text2],
                                               NSFontAttributeName:[H5GGTheme font:10 bold:NO]}
                                    forState:UIControlStateNormal];
    }
    [self.modeTab addTarget:self action:@selector(modeChanged:) forControlEvents:UIControlEventValueChanged];
    [self.scroll addSubview:self.modeTab];

    // 右侧「打开」按钮（运行代码）
    self.openBtn = H5GGBtn(@"打开", [H5GGTheme accent], 26);
    [self.openBtn addTarget:self action:@selector(runAction:) forControlEvents:UIControlEventTouchUpInside];
    [self.scroll addSubview:self.openBtn];

    // [v17.4] 加载本地文件按钮（tab 行，打开按钮左边）
    self.loadFileBtn = H5GGBtn(@"加载本地文件", [H5GGTheme card2], 26);
    [self.loadFileBtn addTarget:self action:@selector(loadLocalFile:) forControlEvents:UIControlEventTouchUpInside];
    [self.scroll addSubview:self.loadFileBtn];

    // [v17.5] 恢复「在线链接」：URL 输入框 + 「运行链接」按钮（第二行）
    //  用户明确要求保留直接运行 http(s) 链接的能力，不写死任何地址。
    self.urlField = H5GGFld(@"输入在线链接 http(s)://...", 26);
    self.urlField.keyboardType = UIKeyboardTypeURL;
    self.urlField.autocapitalizationType = UITextAutocapitalizationTypeNone;
    self.urlField.autocorrectionType = UITextAutocorrectionTypeNo;
    [self.scroll addSubview:self.urlField];

    self.runUrlBtn = H5GGBtn(@"运行链接", [H5GGTheme card2], 26);
    [self.runUrlBtn addTarget:self action:@selector(runUrlAction:) forControlEvents:UIControlEventTouchUpInside];
    [self.scroll addSubview:self.runUrlBtn];
    NSUserDefaults* ud0 = [NSUserDefaults standardUserDefaults];
    self.urlField.text = [ud0 stringForKey:kH5GGUrlKey] ?: @"";

    // [v17.4] 代码编辑区：与控制台代码区完全一致的字号/内边距/配色
    self.codeView = [[UITextView alloc] init];
    self.codeView.backgroundColor = [H5GGTheme card];
    self.codeView.textColor = [H5GGTheme text];
    self.codeView.font = [H5GGTheme mono:11 bold:NO];   // 与 LuaConsole.codeView 一致
    self.codeView.layer.cornerRadius = 8;
    self.codeView.textContainerInset = UIEdgeInsetsMake(6, 6, 6, 6);
    self.codeView.autocapitalizationType = UITextAutocapitalizationTypeNone;
    self.codeView.autocorrectionType = UITextAutocorrectionTypeNo;
    self.codeView.spellCheckingType = UITextSpellCheckingTypeNo;
    self.codeView.delegate = self;
    [self.scroll addSubview:self.codeView];

    // 恢复上次输入（按当前 tab）—— 不写死任何默认值
    NSUserDefaults* ud = [NSUserDefaults standardUserDefaults];
    self.codeView.text = [self currentMode] == 0
        ? ([ud stringForKey:kH5GGJSCodeKey] ?: @"")
        : ([ud stringForKey:kH5GGHtmlCodeKey] ?: @"");
}

- (void)modeChanged:(UISegmentedControl*)seg {
    // 切换前保存当前 tab 的代码，切换后载入目标 tab 的代码
    NSUserDefaults* ud = [NSUserDefaults standardUserDefaults];
    if ([self currentMode] == [seg selectedSegmentIndex]) return;
    if ([self currentMode] == 0) [ud setObject:self.codeView.text ?: @"" forKey:kH5GGJSCodeKey];
    else [ud setObject:self.codeView.text ?: @"" forKey:kH5GGHtmlCodeKey];
    self.codeView.text = [seg selectedSegmentIndex] == 0
        ? ([ud stringForKey:kH5GGJSCodeKey] ?: @"")
        : ([ud stringForKey:kH5GGHtmlCodeKey] ?: @"");
}

// [v17.4] 恢复本地文件加载：系统文件选择器选 .js / .html，读出内容填进代码区
- (void)loadLocalFile:(UIButton*)b {
    if (!h5gg) { [H5GGNativeToast show:@"引擎未就绪"]; return; }
    [self.view endEditing:YES];
    NSArray* types = @[@"public.source-code", @"public.html", @"public.plain-text", @"public.data"];
    __weak H5GGScriptVC* weakSelf = self;
    // h5gg.pickScriptFile 用 JSValue 回调；这里通过 TopShow 原生文件选择器直接取路径，
    // 避免依赖 WebThread 的 JSContext。回调在主线程，安全更新 UI。
    [TopShow filePicker:types callback:^(NSString* path) {
        H5GGScriptVC* self = weakSelf;
        if (!self || !path.length) return;
        NSString* txt = [h5gg readTextFile:path] ?: @"";
        if (!txt.length) { [H5GGNativeToast show:@"文件为空或读取失败"]; return; }
        BOOL isHTML = [path.lowercaseString hasSuffix:@".html"] || [path.lowercaseString hasSuffix:@".htm"];
        H5GGOnMain(^{
            NSUserDefaults* ud = [NSUserDefaults standardUserDefaults];
            NSInteger target = isHTML ? 1 : 0;
            // 保存当前 tab，再切到文件对应的 tab 并填入内容
            if ([self currentMode] == 0) [ud setObject:self.codeView.text ?: @"" forKey:kH5GGJSCodeKey];
            else [ud setObject:self.codeView.text ?: @"" forKey:kH5GGHtmlCodeKey];
            [self.modeTab setSelectedSegmentIndex:target];
            self.codeView.text = txt;
            [ud setObject:txt forKey:(target == 0 ? kH5GGJSCodeKey : kH5GGHtmlCodeKey)];
            [self.view setNeedsLayout];
            [H5GGNativeToast show:(isHTML ? @"已载入 HTML，点「打开」运行" : @"已载入 JS，点「打开」运行")];
        });
    }];
}

- (void)runAction:(UIButton*)b {
    if (!h5gg) { [H5GGNativeToast show:@"引擎未就绪"]; return; }
    [self.view endEditing:YES];
    NSUserDefaults* ud = [NSUserDefaults standardUserDefaults];
    NSString* code = [self.codeView.text stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (!code.length) { [H5GGNativeToast show:@"请先输入代码或加载本地文件"]; return; }
    if ([self currentMode] == 0) {           // JS脚本
        [ud setObject:self.codeView.text forKey:kH5GGJSCodeKey];
        [h5gg openJS:code title:@"JS脚本"];
        [H5GGNativeToast show:@"已运行 JS（长按悬浮球切回）"];
    } else {                                  // H5页面
        [ud setObject:self.codeView.text forKey:kH5GGHtmlCodeKey];
        [h5gg openHTML:code title:@"H5页面"];
        [H5GGNativeToast show:@"已打开 H5 页面（长按悬浮球切回）"];
    }
}

// [v17.5] 运行在线链接（http/https/file），与 tab 选择无关，始终走 WKWebView 运行器
- (void)runUrlAction:(UIButton*)b {
    if (!h5gg) { [H5GGNativeToast show:@"引擎未就绪"]; return; }
    [self.view endEditing:YES];
    NSString* u = [self.urlField.text stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    if (!u.length) { [H5GGNativeToast show:@"请先输入在线链接"]; return; }
    if (![u hasPrefix:@"http://"] && ![u hasPrefix:@"https://"] && ![u hasPrefix:@"file://"])
        u = [@"https://" stringByAppendingString:u];
    [[NSUserDefaults standardUserDefaults] setObject:self.urlField.text forKey:kH5GGUrlKey];
    [h5gg openURL:u title:u];
    [H5GGNativeToast show:@"已打开在线链接（长按悬浮球切回）"];
}

- (BOOL)textView:(UITextView*)tv shouldChangeTextInRange:(NSRange)range replacementText:(NSString*)text {
    return YES;   // 保留换行
}

- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width, h = self.view.bounds.size.height;
    CGFloat reserve = H5GGTabReserve(self.view.bounds.size);
    CGFloat pad = 8, gap = 6;
    CGFloat top = 6, tabH = 28;

    // 第 1 行：tab（左） + 加载本地文件 + 打开（右，同一行）
    CGFloat openW = 56, loadW = 78;
    CGFloat tabW = MAX(120, w - 2*pad - openW - loadW - 2*gap);
    self.modeTab.frame = CGRectMake(pad, top, tabW, tabH);
    self.openBtn.frame = CGRectMake(w - pad - openW, top, openW, tabH);
    self.loadFileBtn.frame = CGRectMake(w - pad - openW - gap - loadW, top, loadW, tabH);

    // [v17.5] 第 2 行：在线链接输入框（左） + 运行链接按钮（右）
    CGFloat urlBtnW = 72, urlY = top + tabH + gap;
    self.urlField.frame = CGRectMake(pad, urlY, w - 2*pad - urlBtnW - gap, tabH);
    self.runUrlBtn.frame = CGRectMake(w - pad - urlBtnW, urlY, urlBtnW, tabH);

    // 代码编辑区：铺满剩余空间（与控制台代码区同字号）
    CGFloat bodyTop = urlY + tabH + gap;
    CGFloat bodyH = MAX(80, h - bodyTop - reserve - 6);
    self.codeView.frame = CGRectMake(pad, bodyTop, w - 2*pad, bodyH);
    self.scroll.contentSize = CGSizeMake(w, bodyTop + bodyH + 8);
}
@end

// ===========================================================================
// 4.5 事件模板选择器（v17：1337 事件，中英文实时搜索，数据来自 SkyEvents.json）
// ===========================================================================
@interface H5GGEventPickerView : UIView <UITableViewDataSource, UITableViewDelegate, UITextFieldDelegate>
@property (nonatomic, strong) NSArray<H5GGEventEntry*>* allItems;
@property (nonatomic, strong) NSArray<H5GGEventEntry*>* items;
@property (nonatomic, strong) UITableView* table;
@property (nonatomic, strong) UITextField* searchField;
@property (nonatomic, strong) UIView* card;
@property (nonatomic, copy) void (^onPick)(H5GGEventEntry*);
@end

@implementation H5GGEventPickerView

- (instancetype)initWithEvents:(NSArray<H5GGEventEntry*>*)events onPick:(void(^)(H5GGEventEntry*))pick {
    if (self = [super initWithFrame:CGRectZero]) {
        self.allItems = events ?: @[];
        self.items = self.allItems;
        self.onPick = pick;
        self.backgroundColor = [UIColor clearColor];

        UIView* dim = [[UIView alloc] init];
        dim.backgroundColor = [[UIColor blackColor] colorWithAlphaComponent:0.5];
        UITapGestureRecognizer* tap = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(dismiss)];
        [dim addGestureRecognizer:tap];
        [self addSubview:dim];
        self.tag = 1901;  // dim

        UIView* card = [[UIView alloc] init];
        card.backgroundColor = [H5GGTheme card];
        card.layer.cornerRadius = 14;
        card.layer.masksToBounds = YES;
        card.layer.borderWidth = 0.6;
        card.layer.borderColor = [[H5GGTheme accent] colorWithAlphaComponent:0.35].CGColor;
        [self addSubview:card];
        self.card = card;

        UILabel* title = H5GGLbl(@"事件模板 · 支持中文功能 / 英文名称搜索", 12, YES, [H5GGTheme accent]);
        title.tag = 1910;
        [card addSubview:title];

        UITextField* sf = H5GGFld(@"搜索：如「充能」或 AvatarChargeEnergy", 30);
        sf.returnKeyType = UIReturnKeyDone;
        [sf addTarget:self action:@selector(searchChanged:) forControlEvents:UIControlEventEditingChanged];
        [card addSubview:sf];
        self.searchField = sf;

        UITableView* tv = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStylePlain];
        tv.dataSource = self;
        tv.delegate = self;
        tv.backgroundColor = [UIColor clearColor];
        tv.separatorStyle = UITableViewCellSeparatorStyleSingleLine;
        tv.separatorColor = [H5GGTheme separator];
        tv.rowHeight = 46;
        tv.tableFooterView = [UIView new];
        if (@available(iOS 11.0, *)) tv.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
        [card addSubview:tv];
        self.table = tv;

        UIButton* cancel = H5GGBtn(@"取消", [H5GGTheme card2], 32);
        [cancel addTarget:self action:@selector(dismiss) forControlEvents:UIControlEventTouchUpInside];
        [card addSubview:cancel];
    }
    return self;
}

- (void)searchChanged:(UITextField*)tf {
    self.items = [[H5GGEventStore shared] search:tf.text ?: @""];
    [self.table reloadData];
}

- (NSInteger)tableView:(UITableView*)tv numberOfRowsInSection:(NSInteger)s { return self.items.count; }

- (UITableViewCell*)tableView:(UITableView*)tv cellForRowAtIndexPath:(NSIndexPath*)ip {
    static NSString* cid = @"EventCell";
    UITableViewCell* c = [tv dequeueReusableCellWithIdentifier:cid];
    if (!c) {
        c = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleSubtitle reuseIdentifier:cid];
        c.textLabel.font = [H5GGTheme font:12.5 bold:YES];
        c.textLabel.textColor = [H5GGTheme text];
        c.detailTextLabel.font = [H5GGTheme mono:9.5 bold:NO];
        c.detailTextLabel.textColor = [H5GGTheme text2];
        c.backgroundColor = [UIColor clearColor];
        c.contentView.backgroundColor = [UIColor clearColor];
    }
    H5GGEventEntry* e = self.items[ip.row];
    c.textLabel.text = e.cnName.length ? e.cnName : e.name;
    NSString* sub = [e.name isEqualToString:e.cnName] ? @"" : e.name;
    c.detailTextLabel.text = [NSString stringWithFormat:@"%@ · %lu 参数", sub, (unsigned long)e.params.count];
    return c;
}

- (void)tableView:(UITableView*)tv didSelectRowAtIndexPath:(NSIndexPath*)ip {
    H5GGEventEntry* e = self.items[ip.row];
    void (^cb)(H5GGEventEntry*) = self.onPick;
    [self dismiss];
    if (cb) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.1 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{ cb(e); });
}

- (void)dismiss {
    [self endEditing:YES];
    [UIView animateWithDuration:0.15 animations:^{ self.alpha = 0; } completion:^(BOOL f){ [self removeFromSuperview]; }];
}

- (void)layoutInBounds:(CGRect)bounds {
    self.frame = bounds;
    [self viewWithTag:1901].frame = bounds;
    CGFloat w = MIN(bounds.size.width - 20, 440);
    CGFloat h = bounds.size.height * 0.78;
    CGFloat x = (bounds.size.width - w) / 2;
    CGFloat y = (bounds.size.height - h) / 2;
    self.card.frame = CGRectMake(x, y, w, h);
    CGFloat pad = 12;
    [[self.card viewWithTag:1910] setFrame:CGRectMake(pad, 8, w - 2*pad, 20)];
    self.searchField.frame = CGRectMake(pad, 32, w - 2*pad, 30);
    // 底部取消按钮
    UIButton* cancel = nil;
    for (UIView* v in self.card.subviews) if ([v isKindOfClass:UIButton.class]) { cancel = (id)v; break; }
    cancel.frame = CGRectMake(pad, h - 42, w - 2*pad, 32);
    self.table.frame = CGRectMake(pad, 68, w - 2*pad, h - 68 - 48);
}

+ (void)showEvents:(NSArray<H5GGEventEntry*>*)events onPick:(void(^)(H5GGEventEntry*))pick {
    H5GGOnMain(^{
        UIWindow* host = H5GGAlertHostWindow();
        if (!host) return;
        H5GGEventPickerView* v = [[H5GGEventPickerView alloc] initWithEvents:events onPick:pick];
        [host addSubview:v];
        [host bringSubviewToFront:v];
        [v layoutInBounds:host.bounds];
        [v.searchField becomeFirstResponder];
    });
}
@end

// ===========================================================================
// 5. 宿主 Lua 桥接（带日志与结果反馈）
// ===========================================================================
@interface H5GGBridgeVC : H5GGPageVC
@property (nonatomic, strong) UITextView* logView;
@property (nonatomic, strong) UITextField* stateField;
@property (nonatomic, strong) UILabel* statusLabel;
@property (nonatomic, strong) NSArray* actionButtons;
@property (nonatomic, strong) NSMutableArray* verChips;   // [v11] Lua 版本选择
@property (nonatomic, copy) NSString* luaVer;
@property (nonatomic, assign) BOOL autoTried;             // [v15.8] 自动连接只尝试一次的标志
@property (nonatomic, assign) BOOL autoRunning;           // [v15.8] 防止自动连接重入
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

    // [v17] 精简按钮：去掉「安装Helper」（自动连接已内置安装），保留核心操作
    // 顺序：初始化 / 解析符号 / 扫描状态 / 设置State / 验证 / 执行 / 事件模板
    NSArray* specs = @[@"初始化",@"解析符号",@"扫描状态",@"设置State",@"验证",@"执行",@"事件模板"];
    NSMutableArray* bs = [NSMutableArray array];
    for (NSInteger i = 0; i < (NSInteger)specs.count; i++) {
        BOOL isEvent = (i == 6);
        UIButton* b = H5GGBtn(specs[i], isEvent ? [H5GGTheme accent2] : [H5GGTheme card2], 26);
        b.tag = 20 + i;
        [b addTarget:self action:@selector(action:) forControlEvents:UIControlEventTouchUpInside];
        [self.scroll addSubview:b];
        [bs addObject:b];
    }
    self.actionButtons = bs;

    // [v17] State 输入框移到版本芯片行（5.3 按钮右边），缩短，不再独占中间大块空间
    self.stateField = H5GGFld(@"State 0x…", 22);
    self.stateField.tag = 30;
    self.stateField.font = [H5GGTheme mono:10 bold:NO];
    self.stateField.keyboardType = UIKeyboardTypeASCIICapable;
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

    // [v17] 已移除桥接页底部代码区：写 Lua 请到「控制台」页（代码框更大、支持格式化/清空）
    // [v15.8] 自动加载：进入桥接页后自动完成「识别版本→解析函数→定位并绑定
    // lua_State→验证→装 helper」，无需再手动逐步点击。下方按钮保留为手动兜底。
    [self log:@"自动连接 Lua 环境中…（无需手动初始化/设置）"];
}

// [v15.10] 真正的全自动：连接由引擎层的后台自举器完成（注入后即启动、内部重试、幂等），
// 本方法只负责「触发一次自举（已启动则直接返回）+ 把状态显示出来」，不自己跑重试循环。
// 这样无论用户停在哪个 Tab，Lua 环境都在后台自动就绪，无需切页、无需点任何按钮。
- (void)autoConnectIfNeeded {
    if (!h5gg) return;                       // 引擎尚未创建，等下次 refresh
    if (!self.autoTried) {
        self.autoTried = YES;                // 只负责发起一次，真正去重在引擎层
        [h5gg luaBridgeEnsureAutoConnected];
    }
    NSDictionary* st = [h5gg luaBridgeStatus] ?: @{};
    NSString* state = st[@"state"];
    if (state && ![state isEqualToString:@"0x0"]) self.stateField.text = state;
    NSString* stage = st[@"autoStage"] ?: @"?";
    NSString* caps = st[@"capabilities"] ?: @"0/3";
    if ([st[@"autoStage"] isEqualToString:@"ready"] && [st[@"canExecute"] boolValue] && !self.autoRunning) {
        self.autoRunning = YES;              // ready 日志只打一次
        [self log:[NSString stringWithFormat:@"✓ 自动连接完成（阶段 %@，能力 %@）", stage, caps]];
    } else if ([stage isEqualToString:@"cross-process-unsupported"] && !self.autoRunning) {
        self.autoRunning = YES;
        [self log:@"✗ 当前为跨进程附加模式，无法执行宿主 Lua。请用越狱 deb 将 H5GG.dylib 注入 com.netease.sky，再从游戏内悬浮球使用。"];
    } else if (![stage isEqualToString:@"ready"] && !self.autoRunning) {
        [self log:[NSString stringWithFormat:@"自动连接中…（阶段 %@）", stage]];
    }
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
        case 0: {
            // [v15.10] 「初始化」= 手动触发后台自举器（平时注入后已自动跑，这里是重试入口）。
            // 幂等：引擎层会去重，用户重复点不会叠加任务。
            [h5gg luaBridgeSetVersion:self.luaVer];
            self.autoTried = YES;
            self.autoRunning = NO;              // 允许 ready 日志重新打印
            [H5GGNativeToast show:@"正在自动连接 Lua 环境…"];
            [h5gg luaBridgeEnsureAutoConnected];
            // 稍后拉取一次最新状态展示（自举在后台跑，不阻塞 UI）
            __weak H5GGBridgeVC* ws0 = self;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.6 * NSEC_PER_SEC)),
                           dispatch_get_main_queue(), ^{
                H5GGBridgeVC* ss = ws0; if (!ss) return;
                NSDictionary* s2 = [h5gg luaBridgeStatus] ?: @{};
                NSString* stage = s2[@"autoStage"] ?: @"?";
                NSString* caps = s2[@"capabilities"] ?: @"0/3";
                BOOL ok = [s2[@"canExecute"] boolValue] && [stage isEqualToString:@"ready"];
                NSString* m = ok
                    ? [NSString stringWithFormat:@"✓ 自动连接完成（阶段 %@，能力 %@）", stage, caps]
                    : [NSString stringWithFormat:@"自动连接进行中（阶段 %@）…", stage];
                [ss log:m];
                [H5GGNativeToast show:m];
                NSString* state = s2[@"state"];
                if (state && ![state isEqualToString:@"0x0"]) ss.stateField.text = state;
                [ss refresh];
            });
            return;   // 异步处理，跳过下方同步的 log/toast
        }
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
            // [v17] 设置 State 后自动验证 + 自动执行探针，无需再点「执行」
            NSString* s = self.stateField.text;
            if (!s.length) { msg = @"请填写 lua_State 地址"; break; }
            ok = [h5gg luaBridgeSetState:s];
            if (!ok) { msg = @"设置失败：地址无效"; break; }
            BOOL verified = [h5gg luaBridgeValidate];
            [self log:[NSString stringWithFormat:@"已设置 State %@ · 自动验证 %@", s, verified ? @"✓" : @"⚠"]];
            // 自动执行一段只读探针，确认 Lua 通道真的可用（不改动游戏状态）
            NSString* probe = @"return type(game)";
            NSString* r = [h5gg luaBridgeExec:probe];
            if (r.length == 0) {
                msg = [NSString stringWithFormat:@"已设置并自动执行成功（%@）", s];
            } else {
                msg = [NSString stringWithFormat:@"已设置 %@ · 自动执行：%@", s, r];
            }
            break;
        }
        case 4: {
            ok = [h5gg luaBridgeValidate];
            msg = ok ? @"状态验证通过，可以执行 Lua" : @"验证失败：先完成 初始化/扫描/设置State";
            break;
        }
        case 5: {
            // [v17] 「执行」改为跳转到控制台页（代码框更大、支持格式化/清空）
            msg = @"已跳转到控制台，请在宿主 Lua 模式编辑并执行代码";
            ok = YES;
            if (self.owner && [self.owner respondsToSelector:@selector(switchToTab:)])
                [self.owner performSelector:@selector(switchToTab:) withObject:@5];
            break;
        }
        case 6: {
            // [v17] 事件模板：1337 条（来自 SkyEvents.json），带中英文搜索的选择器
            __weak H5GGBridgeVC* ws = self;
            NSArray* events = [H5GGEventStore shared].allEvents;
            [H5GGEventPickerView showEvents:events onPick:^(H5GGEventEntry* entry) {
                H5GGBridgeVC* ss = ws; if (!ss) return;
                NSString* code = H5GGEventTemplate(entry);
                // 跳到控制台页 → 切到宿主 Lua → 填入模板代码
                if (ss.owner && [ss.owner respondsToSelector:@selector(switchToTab:)]) {
                    [ss.owner performSelector:@selector(switchToTab:) withObject:@5];
                }
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.15 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                    // 运行时取控制台页，避免依赖后定义的类类型（前向声明）
                    id tc = ss.owner;
                    NSArray* pages = [tc respondsToSelector:@selector(pages)] ? [tc valueForKey:@"pages"] : nil;
                    if (pages.count > 5) {
                        id cv = pages[5];
                        id console = [cv respondsToSelector:@selector(console)] ? [cv valueForKey:@"console"] : nil;
                        if (console) {
                            [console setValue:@YES forKey:@"hostMode"];
                            id seg = [console valueForKey:@"modeSwitch"];
                            if ([seg respondsToSelector:@selector(setSelectedSegmentIndex:)]) [seg setSelectedSegmentIndex:1];
                            id codeView = [console valueForKey:@"codeView"];
                            if ([codeView respondsToSelector:@selector(setText:)]) [codeView performSelector:@selector(setText:) withObject:code];
                            if ([console respondsToSelector:@selector(appendLine:isError:)]) {
                                // appendLine:isError: 需要两个参数，用 NSInvocation 太重，走 performSelector 单参封装
                                [console performSelector:@selector(logLine:) withObject:[NSString stringWithFormat:@"已载入事件模板：%@（%@）", entry.cnName, entry.name]];
                            }
                        }
                    }
                });
                [ss log:[NSString stringWithFormat:@"已载入事件模板: %@", entry.name]];
            }];
            ok = YES;
            msg = [NSString stringWithFormat:@"共 %lu 个事件模板", (unsigned long)events.count];
            break;
        }
    }
    [self log:[NSString stringWithFormat:@"%@ %@", ok ? @"✓" : @"✗", msg]];
    [H5GGNativeToast show:msg];
    [self refresh];
}

- (void)refresh {
    // [v15.8] 进入/刷新桥接页时自动发起一次连接（内部去重），无需手动初始化
    [self autoConnectIfNeeded];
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
    NSString* stage = st[@"autoStage"] ?: @"-";
    NSString* line0 = [NSString stringWithFormat:@"自动连接: %@ · 直链 %@", stage, st[@"direct"] ?: @"-"];
    NSMutableArray* lines = [NSMutableArray arrayWithObjects:line0, line1, line2, nil];
    if (line3.length) [lines addObject:line3];
    if (err.length) [lines addObject:[NSString stringWithFormat:@"⚠ %@", err]];
    NSString* plog = st[@"pickLog"];
    if ([plog isKindOfClass:NSString.class] && plog.length)
        [lines addObject:[NSString stringWithFormat:@"state 自检: %@", plog]];
    self.statusLabel.text = [lines componentsJoinedByString:@"\n"];
}

- (void)layoutContent {
    CGFloat w = self.view.bounds.size.width, h = self.view.bounds.size.height, pad = 6;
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

    // [v17] 版本芯片 + State 输入框同一行；State 放在 4 个芯片右侧，自适应剩余宽度
    CGFloat chipEnd = pad + self.verChips.count * 48;
    for (NSInteger i = 0; i < (NSInteger)self.verChips.count; i++)
        [(UIView*)self.verChips[i] setFrame:CGRectMake(pad + i*48, y, 44, 22)];
    CGFloat stateX = chipEnd + 2;
    CGFloat stateW = MAX(90, w - pad - stateX);
    self.stateField.frame = CGRectMake(stateX, y, stateW, 22);
    y += 28;

    self.statusLabel.frame = CGRectMake(pad, y, w - 2*pad, 44); y += 48;

    // [v17] 日志区占满剩余空间（底部代码区已移除）
    CGFloat usableH = h - H5GGTabReserve(self.view.bounds.size);
    self.logView.frame = CGRectMake(pad, y, w - 2*pad, MAX(80, usableH - y - 4));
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

    // [v16.0] 深浅色改用 iOS 原生系统主题：不再手动选深色/浅色，完全跟随系统。
    self.themeSel = [[UISegmentedControl alloc] initWithItems:@[@"跟随系统（iOS 原生深浅色）"]];
    self.themeSel.selectedSegmentIndex = 0;
    self.themeSel.enabled = NO;                 // 只读说明，不再可切换
    self.themeSel.tintColor = [H5GGTheme accent];
    self.themeSel.tag = 15;
    if (@available(iOS 13.0, *)) self.themeSel.selectedSegmentTintColor = [H5GGTheme accent];
    [self.scroll addSubview:self.themeSel];

    self.favLabel = H5GGLbl(@"", 9.5, NO, [H5GGTheme text2]);
    self.favLabel.tag = 16;
    [self.scroll addSubview:self.favLabel];

    NSArray* specs = @[@"复位窗口", @"显示悬浮球", @"隐藏面板", @"关于"];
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
    // [v16.0] no-op：深浅色已交给 iOS 原生系统动态色，系统变化由 UIKit 自动重绘，
    // 不再需要手动 setStyle 或重建界面。
}
- (void)scaleChanged {
    self.scaleLabel.text = [NSString stringWithFormat:@"%d%%", (int)self.scaleSlider.value];
    [H5GGWindowManager applyLayoutWithScale:self.scaleSlider.value fullscreen:self.fullSwitch.on];
}
- (void)fullChanged { [H5GGWindowManager applyLayoutWithScale:self.scaleSlider.value fullscreen:self.fullSwitch.on]; }
- (void)followChanged { gWindowLayout.followOrientation = self.followSwitch.on; }

- (void)action:(UIButton*)b {
    switch (b.tag - 60) {
        case 0: [H5GGWindowManager reset]; self.scaleSlider.value = 94; self.scaleLabel.text = @"94%"; self.fullSwitch.on = NO; break;
        case 1: showFloatWindow(YES); break;
        case 2: showFloatWindow(NO); break;
        case 3: [H5GGAlert alert:[NSString stringWithFormat:@"H5GG Optimized v%@\n优化内存引擎 · ggLua · 宿主桥接 · 液态玻璃 UI · 指针链", @H5GG_VERSION_STR] title:@"关于"]; break;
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
    CGFloat clearY = by + 2*(27+gap) + 6;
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
static void H5GGReinstallNativeUI(NSInteger tab);

@interface H5GGTabBarController : FloatController <H5GGTabSwitching, H5GGMemoryNavigator>
@property (nonatomic, strong) H5GGGlassTabBar* tabBar;
@property (nonatomic, strong) UIView* header;
@property (nonatomic, strong) H5GGGlassView* headerGlass;
@property (nonatomic, strong) H5GGAuroraView* aurora;
@property (nonatomic, strong) NSArray<H5GGPageVC*>* pages;
@property (nonatomic, assign) NSInteger currentTab;
@property (nonatomic, assign) BOOL switching;
@property (nonatomic, strong) UIView* panel;
@property (nonatomic, strong) H5GGPointerPanel* pointerPanel;
@property (nonatomic, strong) UILabel* headTitle;
@property (nonatomic, strong) UILabel* headSubtitle;      // [v16] 副标题：版本/通道
@property (nonatomic, strong) UILabel* statusBadge;       // [v16] 右上角状态胶囊（跟随 Lua 桥接状态）
@property (nonatomic, strong) UIView* workPanel;          // [v16] 横屏右侧工作区面板
@property (nonatomic, strong) UILabel* workInfo;          // [v16] 工作区状态文本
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

    // [v16] 顶栏（原生系统色，照 VansonCLI 参考图：头像 + 标题 + 副标题 + 状态徽章 + S/M/L + 关闭）
    UIView* header = [[UIView alloc] init];
    header.backgroundColor = [UIColor clearColor];
    [panel addSubview:header];
    self.header = header;

    self.headerGlass = [[H5GGGlassView alloc] initWithFrame:header.bounds];
    self.headerGlass.cornerRadius = 11;
    self.headerGlass.showShadow = NO;
    [header addSubview:self.headerGlass];
    UIView* hv = self.headerGlass.effectView.contentView;

    // 头像（系统离子图标，tintColor 用系统强调色，自动深浅适配）
    UIImageView* avatar = [[UIImageView alloc] init];
    avatar.tag = 30;
    avatar.contentMode = UIViewContentModeScaleAspectFit;
    if (@available(iOS 13.0, *)) {
        avatar.image = [[UIImage systemImageNamed:@"sparkles"] imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate];
    }
    avatar.tintColor = [H5GGTheme accent];
    avatar.backgroundColor = [[H5GGTheme accent] colorWithAlphaComponent:0.14];
    avatar.layer.cornerRadius = 7;
    avatar.layer.masksToBounds = YES;
    [hv addSubview:avatar];

    // 主标题 + 副标题
    self.headTitle = H5GGLbl(@"H5GG Workbench", 12.5, YES, [H5GGTheme text]);
    self.headTitle.tag = 1;
    [hv addSubview:self.headTitle];

    // [v17.3] 副标题改为中性描述：不写死任何个人/品牌（Goba），也不写死 Sky 版本号。
    // 版本信息用户可在「设置」页查看，标题栏只保留简洁定位。
    NSString* sub = @"H5GG Studio · 内嵌 ggLua / 宿主 Lua 桥接";
    self.headSubtitle = H5GGLbl(sub, 9, NO, [H5GGTheme text2]);
    self.headSubtitle.tag = 2;
    [hv addSubview:self.headSubtitle];

    // 状态徽章（连接中/就绪/失败，由 refresh 更新）
    self.statusBadge = H5GGLbl(@"连接中", 9.5, YES, [H5GGTheme ok]);
    self.statusBadge.tag = 3;
    self.statusBadge.textAlignment = NSTextAlignmentCenter;
    self.statusBadge.backgroundColor = [[H5GGTheme ok] colorWithAlphaComponent:0.16];
    self.statusBadge.layer.cornerRadius = 8;
    self.statusBadge.layer.masksToBounds = YES;
    [hv addSubview:self.statusBadge];

    // [v17.5] 尺寸圆钮 S / M / L（窗口缩放：40% / 70% / 100%）
    //  用户反馈原 12x18 椭圆太小点不到 —— 改为 26x26 正圆、加大字号、加大点击热区。
    NSArray* sizeSpecs = @[@"S", @"M", @"L"];
    for (int i = 0; i < 3; i++) {
        UIButton* b = H5GGBtn(sizeSpecs[i], [H5GGTheme card2], 26);
        [b setTitleColor:[H5GGTheme text] forState:UIControlStateNormal];
        b.titleLabel.font = [H5GGTheme font:12 bold:YES];
        b.layer.cornerRadius = 13;   // 26/2 → 正圆
        b.layer.borderWidth = 0.8;
        b.layer.borderColor = [[H5GGTheme separator] CGColor];
        b.tag = 310 + i;   // 310=S 311=M 312=L
        [b addTarget:self action:@selector(headerAction:) forControlEvents:UIControlEventTouchUpInside];
        [hv addSubview:b];
    }
    // 关闭按钮 X（正圆、红色）
    UIButton* close = H5GGBtn(@"✕", [H5GGTheme card2], 26);
    [close setTitleColor:[H5GGTheme danger] forState:UIControlStateNormal];
    close.titleLabel.font = [H5GGTheme font:14 bold:YES];
    close.layer.cornerRadius = 13;
    close.tag = 302;
    [close addTarget:self action:@selector(headerAction:) forControlEvents:UIControlEventTouchUpInside];
    [hv addSubview:close];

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

    // [v16] 右侧工作区面板（仅横屏显示；照参考图右侧「工作区」：状态 + 模型 + 诊断/清空）
    UIView* work = [[UIView alloc] init];
    work.backgroundColor = [H5GGTheme card];
    work.layer.cornerRadius = 12;
    work.layer.masksToBounds = YES;
    work.layer.borderWidth = 0.6;
    work.layer.borderColor = [[H5GGTheme accent] colorWithAlphaComponent:0.30].CGColor;
    [panel addSubview:work];
    self.workPanel = work;

    UILabel* wh = H5GGLbl(@"工作区", 10.5, YES, [H5GGTheme accent2]);
    wh.tag = 40; [work addSubview:wh];
    self.workInfo = H5GGMonoLbl(@"", 9.5, NO, [H5GGTheme text]);
    self.workInfo.tag = 41;
    self.workInfo.numberOfLines = 0;
    [work addSubview:self.workInfo];
    for (int i = 0; i < 2; i++) {
        UIButton* b = H5GGBtn(i == 0 ? @"诊断" : @"清空",
                              i == 0 ? [H5GGTheme card2] : [H5GGTheme danger], 24);
        b.tag = 320 + i;
        [b addTarget:self action:@selector(workAction:) forControlEvents:UIControlEventTouchUpInside];
        [work addSubview:b];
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
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(onFavChanged) name:@"H5GGFavoritesChanged" object:nil];
}

- (void)dealloc { [[NSNotificationCenter defaultCenter] removeObserver:self]; }
- (void)onFavChanged {
    [(H5GGSettingsVC*)self.pages[6] refresh];
}

- (void)headerAction:(UIButton*)b {
    NSInteger tag = b.tag;
    if (tag == 302) {                    // 关闭
        showFloatWindow(NO);
    } else if (tag == 310) {             // S
        [H5GGWindowManager applyLayoutWithScale:40 fullscreen:NO];
    } else if (tag == 311) {             // M
        [H5GGWindowManager applyLayoutWithScale:70 fullscreen:NO];
    } else if (tag == 312) {             // L
        [H5GGWindowManager applyLayoutWithScale:100 fullscreen:NO];
    }
}

// [v16] 工作区按钮：诊断 / 清空
- (void)workAction:(UIButton*)b {
    if (b.tag == 320) {                  // 诊断 → 跳到桥接页
        [self showTab:4];
    } else if (b.tag == 321) {           // 清空日志
        H5GGConsoleVC* cv = (H5GGConsoleVC*)self.pages[5];
        if ([cv.console respondsToSelector:@selector(clear)]) [cv.console performSelector:@selector(clear)];
        [H5GGNativeToast show:@"已清空控制台"];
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
    self.headSubtitle.textColor = [H5GGTheme text2];
    [self.tabBar updateStyles];

    // [v16] 状态徽章 + 工作区：显示真实 Lua 桥接状态（系统色自动深浅适配）
    NSDictionary* st = (h5gg && [h5gg respondsToSelector:@selector(luaBridgeStatus)])
                       ? [h5gg luaBridgeStatus] : nil;
    NSString* stage = st[@"autoStage"] ?: @"idle";
    BOOL ready = [stage isEqualToString:@"ready"];
    NSString* badgeText = ready ? @"已连接" : ([stage isEqualToString:@"idle"] ? @"待连接" : @"连接中");
    UIColor* badgeColor = ready ? [H5GGTheme ok]
                          : ([stage isEqualToString:@"idle"] ? [H5GGTheme text2] : [H5GGTheme warn]);
    self.statusBadge.text = badgeText;
    self.statusBadge.textColor = badgeColor;
    self.statusBadge.backgroundColor = [badgeColor colorWithAlphaComponent:0.16];

    NSString* state = st[@"state"] ?: @"0x0";
    NSString* ver = st[@"luaVersion"] ?: @"-";
    NSString* caps = st[@"capabilities"] ?: @"-";
    NSString* src = st[@"symbolSource"] ?: @"-";
    self.workInfo.text = [NSString stringWithFormat:
        @"Lua 版本  %@\n函数解析  %@\n能力  %@\nState  %@\n来源  %@\n阶段  %@",
        ver, st[@"coreResolved"] ?: @"-", caps, state, src, stage];

    [self.view setNeedsLayout];
}

// 主题切换：延迟一帧重建整个面板（等当前点击事件退出调用栈再拆自己）
- (void)reloadForTheme {
    NSInteger tab = self.currentTab;
    dispatch_async(dispatch_get_main_queue(), ^{ H5GGReinstallNativeUI(tab); });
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

    // [v17.5] header 加高到 40，容纳 26px 正圆按钮；副标题保留。
    CGFloat headerH = 40;
    self.header.frame = CGRectMake(6, 4, pw - 12, headerH);
    self.headerGlass.frame = self.header.bounds;
    UIView* hv = self.headerGlass.effectView.contentView;
    CGFloat hw = self.header.bounds.size.width;
    UIView* avatar = [hv viewWithTag:30];
    avatar.frame = CGRectMake(6, (headerH - 22)/2, 22, 22);
    avatar.layer.cornerRadius = 8;
    // [v17.5] 右侧 4 个 26px 圆钮 + 间距 5，共 4*26+3*5 = 119
    const CGFloat btnD = 26, btnGap = 5;
    CGFloat btnRight = hw - 6;
    CGFloat statusW = 44;
    CGFloat titleRight = btnRight - (4*btnD + 3*btnGap) - statusW - 6;  // 标题不被圆钮/徽章覆盖
    self.headTitle.frame = CGRectMake(32, 5, MAX(60, titleRight - 32), 16);
    self.headSubtitle.frame = CGRectMake(32, 21, MAX(60, titleRight - 32), 12);
    self.statusBadge.frame = CGRectMake(btnRight - (4*btnD + 3*btnGap) - statusW - 2, (headerH - 15)/2, statusW, 15);
    // S / M / L / X 正圆，右对齐
    NSInteger sizeTags[4] = {310, 311, 312, 302};
    for (int i = 0; i < 4; i++) {
        UIView* b = [hv viewWithTag:sizeTags[i]];
        b.frame = CGRectMake(btnRight - (4-i)*(btnD) - (3-i)*btnGap, (headerH - btnD)/2, btnD, btnD);
        b.layer.cornerRadius = btnD/2;   // 强制正圆
    }

    CGFloat top = headerH + 8;

    if (land) {
        // [v17] 右侧工作区仅在主页显示，其余页面隐藏并让出宽度
        CGFloat railW = 54;
        CGFloat workW = (pw > 560 && self.currentTab == 0) ? MIN(180, pw * 0.28) : 0;
        self.workPanel.hidden = (workW == 0);
        self.tabBar.frame = CGRectMake(4, top, railW, ph - top - 6);
        CGFloat midX = railW + 6;
        CGFloat midW = pw - midX - (workW > 0 ? workW + 6 : 4);
        for (H5GGPageVC* p in self.pages) {
            p.view.frame = CGRectMake(midX, top, midW, ph - top - 4);
            p.view.hidden = (p.view.hidden);   // 保持 showTab 的显隐
            p.scroll.contentInset = UIEdgeInsetsMake(2, 0, 6, 0);
        }
        if (workW > 0) {
            self.workPanel.frame = CGRectMake(pw - workW - 4, top, workW, ph - top - 6);
            UILabel* wh = [self.workPanel viewWithTag:40];
            wh.frame = CGRectMake(9, 8, workW - 18, 16);
            self.workInfo.frame = CGRectMake(9, 28, workW - 18, self.workPanel.bounds.size.height - 80);
            for (int i = 0; i < 2; i++) {
                UIView* b = [self.workPanel viewWithTag:320 + i];
                b.frame = CGRectMake(9 + i * ((workW - 22)/2 + 4), self.workPanel.bounds.size.height - 34,
                                     (workW - 22)/2, 24);
            }
        }
    } else {
        // [v16] 竖屏：tab 顶部横排（header 下方），内容区在 tab 之下——照参考图
        self.workPanel.hidden = YES;
        CGFloat tabH = 42;
        self.tabBar.frame = CGRectMake(6, top, pw - 12, tabH);
        CGFloat contentTop = top + tabH + 4;
        for (H5GGPageVC* p in self.pages) {
            p.view.frame = CGRectMake(0, contentTop, pw, ph - contentTop);
            p.scroll.contentInset = UIEdgeInsetsMake(2, 0, 8, 0);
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
static H5GGTabBarController* gTabController = nil;

static void H5GGInstallNativeUI(UIWindow* win, H5GGTabBarController* rootVC)
{
    // [v15.2] 首次安装时恢复持久化的主题选择（后续重建不再覆盖）
    static dispatch_once_t onceTheme;
    dispatch_once(&onceTheme, ^{ [H5GGTheme loadSavedStyle]; });

    gTabController = rootVC;
    win.rootViewController = rootVC;
    if (@available(iOS 9.0, *)) [rootVC loadViewIfNeeded];

    rootVC.panel.frame = [H5GGWindowManager computeRectForSize:win.frame.size];
    gWindowLayout.lastAppliedRect = rootVC.panel.frame;
    gNativePanel = rootVC.panel;
    if (PGVSharedData) PGVSharedData->floatMenuRect = rootVC.panel.frame;

    // 控制台输出重定向（主线程）+ 缓存在引擎里供 HTML IDE 轮询
    H5GGConsoleVC* cv = (H5GGConsoleVC*)rootVC.pages[5];
    if (cv.console && h5gg.luaEngine) {
        __weak H5GGLuaConsoleView* wc = cv.console;
        h5gg.luaEngine.outputHandler = ^(NSString* line) {
            dispatch_async(dispatch_get_main_queue(), ^{
                [wc appendLine:line isError:NO];
                [h5gg appendLuaOutput:line];
            });
        };
    }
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
}

#endif /* H5GG_NativeUI_h */
