//
//  H5GGUIBase.h  —— v10 UI 基础层
//
//  这一层只做"视觉与基础控件"，不含业务页面：
//   * H5GGTheme        深/浅/跟随系统 三套配色
//   * H5GGGlassView    真·液态玻璃（模糊 + 色调 + 镜面高光 + 内描边 + 外阴影）
//   * H5GGAuroraView   极光背景（玻璃要有东西可折射，否则就是一块灰板）
//   * H5GGBtn/Lbl/Fld  统一 26~30pt 紧凑控件
//   * H5GGToast        轻提示
//   * H5GGActionSheet  长按菜单（自绘，不会被悬浮面板遮挡）
//
//  ⚠️ 为什么上一版"液态玻璃效果没有了"：
//    1) 面板底色是不透明深色，页面背景也是不透明卡片色，玻璃后面只有纯色 →
//       模糊纯色 = 纯色，视觉上完全看不出玻璃；
//    2) 用的是 systemThinMaterialDark（不透明度很高），深色底上更像一块灰板；
//    3) Tab 与内容之间没有色彩差，缺少折射/高光对比。
//  本版：极光渐变背景 + 页面半透明卡片 + ultraThin 模糊 + 彩色 tint + 镜面高光 +
//  内描边，四者叠加才叫"液态玻璃"。
//

#ifndef H5GG_UIBase_h
#define H5GG_UIBase_h

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <QuartzCore/QuartzCore.h>

#pragma GCC diagnostic ignored "-Wnullability-completeness"
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#pragma GCC diagnostic ignored "-Wobjc-protocol-method-implementation"

// ===========================================================================
// 1. 主题 —— [v16.0] 纯 iOS 原生系统深浅色
//
// 用户要求：浅色/深色全部换成 iOS 原生系统主题，调用系统原生 API 实现。
// 做法：所有颜色一律返回 UIKit 的「系统语义动态色」（systemGroupedBackground /
// secondarySystemLabel / systemBlue / label …）。这些 color 由系统在深浅模式间
// 自动解析，traitCollection 变化时 UIKit 自动触发重绘——没有手动三态切换、
// 没有手写 RGB fallback、不需要重建界面。
// 保留 style/setStyle/loadSavedStyle/isDark 接口只为兼容旧调用点，语义统一为
// 「跟随系统」，不再有独立的 Dark/Light 值。
// ===========================================================================
typedef NS_ENUM(NSInteger, H5GGThemeStyle) {
    H5GGThemeStyleDark = 0,     // deprecated：等同跟随系统
    H5GGThemeStyleLight = 1,    // deprecated：等同跟随系统
    H5GGThemeStyleSystem = 2,   // 唯一有效语义
};

@interface H5GGTheme : NSObject
+ (H5GGThemeStyle)style;
+ (void)setStyle:(H5GGThemeStyle)style;   // no-op：系统原生主题，保留兼容
+ (void)loadSavedStyle;                    // no-op
+ (BOOL)isDark;                            // 读取系统当前深浅模式
+ (UIColor*)bg;
+ (UIColor*)panelFill;
+ (UIColor*)card;
+ (UIColor*)card2;
+ (UIColor*)row;
+ (UIColor*)accent;
+ (UIColor*)accent2;
+ (UIColor*)danger;
+ (UIColor*)ok;
+ (UIColor*)warn;
+ (UIColor*)text;
+ (UIColor*)text2;
+ (UIColor*)separator;
+ (UIFont*)font:(CGFloat)size bold:(BOOL)bold;
+ (UIFont*)mono:(CGFloat)size bold:(BOOL)bold;
@end

@implementation H5GGTheme
+ (H5GGThemeStyle)style { return H5GGThemeStyleSystem; }
+ (void)setStyle:(H5GGThemeStyle)style {
    // 原生系统主题：忽略手动设置。保留空实现以兼容设置页旧调用。
    (void)style;
}
+ (void)loadSavedStyle { /* 无需恢复：主题永远跟随系统 */ }
+ (BOOL)isDark {
    if (@available(iOS 13.0, *)) {
        // 用主 window 的 trait 反映真实系统外观；自定义 window 缺省时回退到主屏幕。
        UIUserInterfaceStyle (^styleOf)(UITraitCollection*) = ^UIUserInterfaceStyle(UITraitCollection* tc){
            return tc.userInterfaceStyle;
        };
        UITraitCollection* tc = nil;
        for (UIWindow* w in UIApplication.sharedApplication.windows) {
            if (w.isKeyWindow && w.traitCollection) { tc = w.traitCollection; break; }
        }
        if (!tc) tc = UIApplication.sharedApplication.keyWindow.traitCollection;
        if (!tc) tc = UIScreen.mainScreen.traitCollection;
        return styleOf(tc) == UIUserInterfaceStyleDark;
    }
    return NO;  // iOS 12 及以前系统只有浅色
}

// [v17] 以 iOS 原生系统语义色为基底，叠加一层极淡的蓝灰色调，避免纯黑/纯白的生硬感。
// 仍由 colorWithDynamicProvider 交给系统按深浅模式自动解析（符合"原生 API 实现主题"）。

// 混合两个 UIColor（在 RGB 空间），用于给系统色叠淡色调
static UIColor* H5GGMix(UIColor* a, UIColor* b, CGFloat ratio)
{
    CGFloat ar=0,ag=0,ab=0,aa=0, br=0,bg=0,bb=0,ba=0;
    if (![a getRed:&ar green:&ag blue:&ab alpha:&aa]) return a;
    if (![b getRed:&br green:&bg blue:&bb alpha:&ba]) return a;
    return [UIColor colorWithRed:ar+(br-ar)*ratio green:ag+(bg-ag)*ratio blue:ab+(bb-ab)*ratio alpha:aa];
}

+ (UIColor*)bg {
    if (@available(iOS 13.0,*)) {
        return [UIColor colorWithDynamicProvider:^UIColor*(UITraitCollection* tc){
            UIColor* base = [[UIColor systemGroupedBackgroundColor] resolvedColorWithTraitCollection:tc];
            BOOL dark = tc.userInterfaceStyle == UIUserInterfaceStyleDark;
            // 深色：偏蓝灰 #151922；浅色：偏冷白 #F2F4F8
            UIColor* tint = dark ? [UIColor colorWithRed:0.082 green:0.098 blue:0.133 alpha:1]
                                 : [UIColor colorWithRed:0.949 green:0.957 blue:0.973 alpha:1];
            return H5GGMix(base, tint, 0.55);
        }];
    }
    return [UIColor groupTableViewBackgroundColor];
}
+ (UIColor*)panelFill {
    if (@available(iOS 13.0,*)) {
        return [UIColor colorWithDynamicProvider:^UIColor*(UITraitCollection* tc){
            UIColor* base = [[UIColor secondarySystemGroupedBackgroundColor] resolvedColorWithTraitCollection:tc];
            BOOL dark = tc.userInterfaceStyle == UIUserInterfaceStyleDark;
            UIColor* tint = dark ? [UIColor colorWithRed:0.105 green:0.125 blue:0.165 alpha:1]
                                 : [UIColor colorWithRed:0.988 green:0.992 blue:1.0 alpha:1];
            return [H5GGMix(base, tint, 0.5) colorWithAlphaComponent:0.96];
        }];
    }
    return [UIColor whiteColor];
}
+ (UIColor*)card {
    if (@available(iOS 13.0,*)) {
        return [UIColor colorWithDynamicProvider:^UIColor*(UITraitCollection* tc){
            UIColor* base = [[UIColor secondarySystemGroupedBackgroundColor] resolvedColorWithTraitCollection:tc];
            BOOL dark = tc.userInterfaceStyle == UIUserInterfaceStyleDark;
            UIColor* tint = dark ? [UIColor colorWithRed:0.13 green:0.15 blue:0.19 alpha:1]
                                 : [UIColor colorWithRed:1.0 green:1.0 blue:1.0 alpha:1];
            return H5GGMix(base, tint, 0.5);
        }];
    }
    return [UIColor whiteColor];
}
+ (UIColor*)card2 {
    if (@available(iOS 13.0,*)) {
        return [UIColor colorWithDynamicProvider:^UIColor*(UITraitCollection* tc){
            UIColor* base = [[UIColor systemFillColor] resolvedColorWithTraitCollection:tc];
            BOOL dark = tc.userInterfaceStyle == UIUserInterfaceStyleDark;
            UIColor* tint = dark ? [UIColor colorWithRed:0.20 green:0.23 blue:0.29 alpha:1]
                                 : [UIColor colorWithRed:0.91 green:0.93 blue:0.96 alpha:1];
            return H5GGMix(base, tint, 0.55);
        }];
    }
    return [UIColor colorWithWhite:0.90 alpha:1.0];
}
+ (UIColor*)row {
    if (@available(iOS 13.0,*)) {
        return [[UIColor systemFillColor] colorWithAlphaComponent:0.5];
    }
    return [UIColor colorWithWhite:0.0 alpha:0.05];
}
+ (UIColor*)accent            { if (@available(iOS 13.0,*)) return [UIColor systemBlueColor]; return [UIColor colorWithRed:0.00 green:0.48 blue:1.0 alpha:1.0]; }
+ (UIColor*)accent2           { if (@available(iOS 13.0,*)) return [UIColor systemIndigoColor]; return [UIColor colorWithRed:0.35 green:0.35 blue:0.85 alpha:1.0]; }
+ (UIColor*)danger            { if (@available(iOS 13.0,*)) return [UIColor systemRedColor]; return [UIColor colorWithRed:0.90 green:0.20 blue:0.20 alpha:1.0]; }
+ (UIColor*)ok                { if (@available(iOS 13.0,*)) return [UIColor systemGreenColor]; return [UIColor colorWithRed:0.20 green:0.80 blue:0.30 alpha:1.0]; }
+ (UIColor*)warn              { if (@available(iOS 13.0,*)) return [UIColor systemOrangeColor]; return [UIColor colorWithRed:0.95 green:0.60 blue:0.10 alpha:1.0]; }
+ (UIColor*)text              { if (@available(iOS 13.0,*)) return [UIColor labelColor]; return [UIColor blackColor]; }
+ (UIColor*)text2             { if (@available(iOS 13.0,*)) return [UIColor secondaryLabelColor]; return [UIColor colorWithWhite:0.35 alpha:1.0]; }
+ (UIColor*)separator         { if (@available(iOS 13.0,*)) return [[UIColor separatorColor] colorWithAlphaComponent:0.6]; return [UIColor colorWithWhite:0.0 alpha:0.12]; }
+ (UIFont*)font:(CGFloat)size bold:(BOOL)bold {
    return bold ? [UIFont boldSystemFontOfSize:size] : [UIFont systemFontOfSize:size];
}
+ (UIFont*)mono:(CGFloat)size bold:(BOOL)bold {
    UIFont* f = [UIFont fontWithName:(bold ? @"Menlo-Bold" : @"Menlo") size:size];
    return f ?: [self font:size bold:bold];
}
@end

// ===========================================================================
// 2. 液态玻璃
// ===========================================================================
// [v15] 卡顿修复：UIVisualEffect 是 immutable、可被多个 UIVisualEffectView 共享的。
// 旧版每次建玻璃都新建 UIGlassEffect + NSInvocation(setInteractive) + 反复解析类，
// 在内存页实时刷新（每 0.5s reload 一批玻璃 cell）时造成明显掉帧甚至页面卡死。
// 这里按 (材质类型 × 深浅 × interactive) 做进程级缓存，全程只创建一次。
static UIVisualEffect* H5GGMakeGlassEffect(BOOL interactive)
{
    static NSMutableDictionary* cache = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ cache = [NSMutableDictionary dictionary]; });

    BOOL dark = [H5GGTheme isDark];
    NSString* key = [NSString stringWithFormat:@"g%d_i%d_d%d",
                     (int)(NSClassFromString(@"UIGlassEffect") != nil), interactive ? 1 : 0, dark ? 1 : 0];
    UIVisualEffect* cached = cache[key];
    if (cached) return cached;

    UIVisualEffect* result = nil;
    // iOS 26+ 原生 Liquid Glass —— 只创建一次并缓存
    Class glassClass = NSClassFromString(@"UIGlassEffect");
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
            result = (UIVisualEffect*)g;
        } @catch (NSException* e) { }
    }
    if (!result) {
        // [v16.0] 用「不分深浅」的 systemThinMaterial：iOS 原生自动跟随系统深浅模式，
        // 无需再按 dark 造两份材质、也无需主题切换时重建界面。
        if (@available(iOS 13.0, *)) {
            result = [UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemThinMaterial];
        } else {
            result = [UIBlurEffect effectWithStyle:dark ? UIBlurEffectStyleDark : UIBlurEffectStyleLight];
        }
    }
    if (result) cache[key] = result;
    return result;
}

// 玻璃：模糊 + 彩色 tint + 顶部镜面高光 + 细描边 + 柔和外阴影
@interface H5GGGlassView : UIView
@property (nonatomic, strong) UIVisualEffectView* effectView;
@property (nonatomic, strong) CALayer* fillLayer;
@property (nonatomic, strong) CAGradientLayer* tintLayer;
@property (nonatomic, strong) CAGradientLayer* specularLayer;
@property (nonatomic, strong) CAGradientLayer* rimLayer;
@property (nonatomic, assign) CGFloat cornerRadius;
@property (nonatomic, assign) BOOL showShadow;
// 0 = 用主题默认（不透明底，保证对比度）；
// >0 = 指定填充透明度，Tab 栏这种"要看得见玻璃"的地方用它把底放透。
@property (nonatomic, assign) CGFloat fillAlpha;
@end

@implementation H5GGGlassView

- (instancetype)initWithFrame:(CGRect)frame
{
    if (self = [super initWithFrame:frame]) {
        self.backgroundColor = [UIColor clearColor];
        self.opaque = NO;
        _cornerRadius = 18;
        _showShadow = YES;
        _fillAlpha = 0;

        _effectView = [[UIVisualEffectView alloc] initWithEffect:H5GGMakeGlassEffect(YES)];
        _effectView.userInteractionEnabled = YES;
        _effectView.clipsToBounds = YES;
        [self addSubview:_effectView];

        // 实体填充：文字背景的对比度保障（必须压在 tint / 高光之下）
        _fillLayer = [CALayer layer];
        _fillLayer.name = @"h5ggFill";
        [_effectView.contentView.layer addSublayer:_fillLayer];

        // 彩色 tint：让玻璃带一点品牌色，深色底上不会变"灰板"
        _tintLayer = [CAGradientLayer layer];
        _tintLayer.name = @"h5ggTint";
        _tintLayer.startPoint = CGPointMake(0, 0);
        _tintLayer.endPoint = CGPointMake(1, 1);
        [_effectView.contentView.layer addSublayer:_tintLayer];

        // 顶部镜面高光（液态玻璃的关键特征：上亮下暗的窄带）
        // 放在 contentView 内、业务子视图之前，避免盖住图标文字
        _specularLayer = [CAGradientLayer layer];
        _specularLayer.name = @"h5ggSpecular";
        _specularLayer.startPoint = CGPointMake(0, 0);
        _specularLayer.endPoint = CGPointMake(0, 1);
        _specularLayer.colors = @[(id)[UIColor colorWithWhite:1.0 alpha:0.18].CGColor,
                                  (id)[UIColor colorWithWhite:1.0 alpha:0.06].CGColor,
                                  (id)[UIColor colorWithWhite:1.0 alpha:0.00].CGColor];
        _specularLayer.locations = @[@0.0, @0.55, @1.0];
        [_effectView.contentView.layer addSublayer:_specularLayer];

        // 1px 内描边，营造玻璃厚度
        _rimLayer = [CAGradientLayer layer];
        _rimLayer.name = @"h5ggRim";
        _rimLayer.startPoint = CGPointMake(0, 0);
        _rimLayer.endPoint = CGPointMake(0, 1);
        _rimLayer.colors = @[(id)[UIColor colorWithWhite:1.0 alpha:0.42].CGColor,
                             (id)[UIColor colorWithWhite:1.0 alpha:0.08].CGColor,
                             (id)[UIColor colorWithWhite:1.0 alpha:0.16].CGColor];
        _rimLayer.locations = @[@0.0, @0.5, @1.0];
        _rimLayer.cornerRadius = _cornerRadius;
        _rimLayer.masksToBounds = YES;
        _rimLayer.borderWidth = 0.8;
        _rimLayer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.22].CGColor;
        [_effectView.contentView.layer addSublayer:_rimLayer];

        self.layer.shadowColor = [UIColor blackColor].CGColor;
        self.layer.shadowOpacity = 0.42;
        self.layer.shadowRadius = 14;
        self.layer.shadowOffset = CGSizeMake(0, 7);
    }
    return self;
}

- (void)setCornerRadius:(CGFloat)cornerRadius
{
    _cornerRadius = cornerRadius;
    [self setNeedsLayout];
}

- (void)setShowShadow:(BOOL)showShadow
{
    _showShadow = showShadow;
    self.layer.shadowOpacity = showShadow ? 0.42 : 0.0;
}

- (void)layoutSubviews
{
    [super layoutSubviews];
    CGRect b = self.bounds;
    _effectView.frame = b;
    _effectView.layer.cornerRadius = _cornerRadius;
    _effectView.layer.masksToBounds = YES;

    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _fillLayer.frame = b;
    _tintLayer.frame = b;
    _specularLayer.frame = CGRectMake(0, 0, b.size.width, MIN(b.size.height, 56));
    _rimLayer.frame = b;
    _rimLayer.cornerRadius = _cornerRadius;
    self.layer.shadowPath = [UIBezierPath bezierPathWithRoundedRect:b cornerRadius:_cornerRadius].CGPath;
    [CATransaction commit];

    // 每次布局按主题刷新（深浅色切换后即时生效）
    // v12：fill 是实色底（保证文字对比度），tint 只保留一点品牌色，
    // 高光收窄到顶部 1px 的镜面带 —— 玻璃感来自模糊边缘 + 高光 + 描边，而不是"透"。
    BOOL dark = [H5GGTheme isDark];
    UIColor* fill = [H5GGTheme panelFill];
    if (_fillAlpha > 0.001) fill = [fill colorWithAlphaComponent:_fillAlpha];
    _fillLayer.backgroundColor = fill.CGColor;
    _tintLayer.colors = dark
        ? @[(id)[[H5GGTheme accent] colorWithAlphaComponent:0.16].CGColor,
            (id)[UIColor colorWithWhite:1.0 alpha:0.030].CGColor,
            (id)[UIColor colorWithWhite:0.0 alpha:0.10].CGColor]
        : @[(id)[[H5GGTheme accent] colorWithAlphaComponent:0.07].CGColor,
            (id)[UIColor colorWithWhite:1.0 alpha:0.10].CGColor,
            (id)[UIColor colorWithWhite:1.0 alpha:0.02].CGColor];
    _tintLayer.locations = @[@0.0, @0.55, @1.0];
    _specularLayer.hidden = NO;
    _rimLayer.borderColor = (dark ? [UIColor colorWithWhite:1.0 alpha:0.20]
                                  : [UIColor colorWithWhite:1.0 alpha:0.75]).CGColor;
}

@end

// ===========================================================================
// 3. 极光背景（玻璃的"可折射内容"）
// ===========================================================================
@interface H5GGAuroraView : UIView
@property (nonatomic, strong) CAGradientLayer* base;
@property (nonatomic, strong) NSMutableArray<CAGradientLayer*>* blobs;
@end

@implementation H5GGAuroraView

- (instancetype)initWithFrame:(CGRect)frame
{
    if (self = [super initWithFrame:frame]) {
        self.backgroundColor = [H5GGTheme bg];
        self.userInteractionEnabled = NO;
        _base = [CAGradientLayer layer];
        _base.startPoint = CGPointMake(0.1, 0);
        _base.endPoint = CGPointMake(0.9, 1);
        [self.layer addSublayer:_base];

        // [v15] 卡顿修复：旧版 4 个全屏 radial gradient + 实时刷新时反复重设 colors，
        // 是内存页滚动/刷新掉帧的主因之一。v15 对齐 iOS 原生风格，仅保留 1 个极淡
        // 线性渐变作为玻璃折射底色，静态、不动画、不随刷新重建。
        _blobs = [NSMutableArray array];
        CAGradientLayer* wash = [CAGradientLayer layer];
        wash.startPoint = CGPointMake(0, 0);
        wash.endPoint = CGPointMake(1, 1);
        [self.layer addSublayer:wash];
        [_blobs addObject:wash];
    }
    return self;
}

- (void)layoutSubviews
{
    [super layoutSubviews];
    CGRect b = self.bounds;
    BOOL dark = [H5GGTheme isDark];

    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _base.frame = b;
    UIColor* sysBg = [H5GGTheme bg];
    UIColor* sysCard = [H5GGTheme card];
    _base.colors = @[(id)sysBg.CGColor, (id)sysCard.CGColor, (id)sysBg.CGColor];

    // [v15] 单个静态淡渐变，无动画、无大半径径向层。
    if (_blobs.count) {
        CAGradientLayer* wash = _blobs[0];
        wash.frame = b;
        UIColor* tint = [[H5GGTheme accent] colorWithAlphaComponent:dark ? 0.10 : 0.05];
        wash.colors = @[(id)tint.CGColor, (id)[UIColor clearColor].CGColor];
    }
    [CATransaction commit];
}

@end

// ===========================================================================
// 4. 紧凑控件
// ===========================================================================
// 竖屏底部浮动 Tab 的预留高度（页面自己排版时用）
static inline CGFloat H5GGTabReserve(CGSize s) { return s.width > s.height ? 6.0 : 54.0; }

// WCAG 相对亮度 / 对比度：按"与面板底色合成后的实际颜色"选黑或白前景，
// 而不是靠 RGB 平均值猜。v11 的 0.299R+0.587G+0.114B 是感知亮度，
// 对紫/青这类高饱和色误判严重（白字放上去刚好糊成一片）。
static inline CGFloat H5GGChannelLum(CGFloat c)
{
    return (c <= 0.03928) ? c / 12.92 : powf((c + 0.055) / 1.055, 2.4f);
}

static inline CGFloat H5GGRelLum(UIColor* c)
{
    CGFloat r = 0, g = 0, b = 0, a = 0;
    if (![c getRed:&r green:&g blue:&b alpha:&a]) return 0.0;
    return 0.2126 * H5GGChannelLum(r) + 0.7152 * H5GGChannelLum(g) + 0.0722 * H5GGChannelLum(b);
}

static UIColor* H5GGAdaptiveText(UIColor* bg)
{
    if (!bg) return [H5GGTheme text];
    UIColor* base = [H5GGTheme panelFill];
    CGFloat br = 0, bgc = 0, bb = 0, ba = 0, fr = 0, fg = 0, fb = 0, fa = 0;
    if (![bg getRed:&br green:&bgc blue:&bb alpha:&ba]) return [H5GGTheme text];
    if (![base getRed:&fr green:&fg blue:&fb alpha:&fa]) return [H5GGTheme text];
    // 半透明色先与面板底色合成，得到真实观感
    CGFloat a = ba + fa * (1 - ba);
    if (a <= 0.001) return [H5GGTheme text];
    CGFloat r = (br * ba + fr * fa * (1 - ba)) / a;
    CGFloat g = (bgc * ba + fg * fa * (1 - ba)) / a;
    CGFloat b = (bb * ba + fb * fa * (1 - ba)) / a;
    CGFloat L = 0.2126 * H5GGChannelLum(r) + 0.7152 * H5GGChannelLum(g) + 0.0722 * H5GGChannelLum(b);

    CGFloat whiteRatio = 1.05 / (L + 0.05);
    CGFloat blackRatio = (L + 0.05) / 0.05;
    if (whiteRatio >= blackRatio) return [UIColor whiteColor];
    return [UIColor colorWithWhite:0.055 alpha:1.0];
}

static UIButton* H5GGBtn(NSString* title, UIColor* bg, CGFloat h)
{
    UIButton* b = [UIButton buttonWithType:UIButtonTypeCustom];
    [b setTitle:title forState:UIControlStateNormal];
    b.titleLabel.font = [H5GGTheme font:10.5 bold:YES];   // [v14] 紧凑
    b.titleLabel.adjustsFontSizeToFitWidth = YES;
    b.titleLabel.minimumScaleFactor = 0.62;
    b.titleLabel.numberOfLines = 1;
    b.backgroundColor = bg ?: [H5GGTheme card2];
    // 前景色按实际底色对比度自动取黑/白（浅色主题的 card2 上不会再出现白字）
    [b setTitleColor:H5GGAdaptiveText(b.backgroundColor) forState:UIControlStateNormal];
    b.layer.cornerRadius = MIN(9.0, h * 0.32);
    b.layer.masksToBounds = YES;
    b.layer.borderWidth = 0.5;
    b.layer.borderColor = [H5GGTheme separator].CGColor;
    // 轻微上高光，按钮也有玻璃质感
    CAGradientLayer* hl = [CAGradientLayer layer];
    hl.name = @"h5ggBtnHL";
    hl.colors = @[(id)[UIColor colorWithWhite:1.0 alpha:0.10].CGColor,
                  (id)[UIColor colorWithWhite:1.0 alpha:0.0].CGColor];
    hl.frame = CGRectMake(0, 0, 200, h * 0.55);
    [b.layer insertSublayer:hl atIndex:0];
    b.clipsToBounds = YES;
    return b;
}

static void H5GGBtnHighlight(UIButton* b)
{
    b.alpha = 0.55;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.12 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        b.alpha = 1.0;
    });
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

static UILabel* H5GGMonoLbl(NSString* text, CGFloat size, BOOL bold, UIColor* color)
{
    UILabel* l = H5GGLbl(text, size, bold, color);
    l.font = [H5GGTheme mono:size bold:bold];
    return l;
}

static UITextField* H5GGFld(NSString* placeholder, CGFloat h)
{
    UITextField* f = [[UITextField alloc] init];
    f.placeholder = placeholder;
    f.borderStyle = UITextBorderStyleNone;
    f.backgroundColor = [H5GGTheme card2];
    f.textColor = [H5GGTheme text];
    f.font = [H5GGTheme mono:10.5 bold:NO];   // [v14] 紧凑
    f.layer.cornerRadius = MIN(8.0, h * 0.30);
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
    f.attributedPlaceholder = [[NSAttributedString alloc] initWithString:(placeholder ?: @"")
        attributes:@{ NSForegroundColorAttributeName: [[H5GGTheme text2] colorWithAlphaComponent:0.8],
                      NSFontAttributeName: [H5GGTheme font:11 bold:NO] }];
    return f;
}

// 小胶囊（类型选择等），自带选中态
@interface H5GGChip : UIButton
@property (nonatomic, assign) BOOL on;
@end

@implementation H5GGChip
- (void)setOn:(BOOL)on
{
    _on = on;
    self.backgroundColor = on ? [H5GGTheme accent] : [H5GGTheme card2];
    [self setTitleColor:(on ? [UIColor whiteColor] : H5GGAdaptiveText([H5GGTheme card2]))
               forState:UIControlStateNormal];
    self.layer.borderColor = on ? [[H5GGTheme accent2] colorWithAlphaComponent:0.7].CGColor
                                : [H5GGTheme separator].CGColor;
    self.layer.borderWidth = on ? 1.0 : 0.5;
    self.layer.shadowColor = [H5GGTheme accent].CGColor;
    self.layer.shadowOpacity = on ? 0.45 : 0.0;
    self.layer.shadowRadius = on ? 5 : 0;
    self.layer.shadowOffset = CGSizeZero;
}
@end

static H5GGChip* H5GGMakeChip(NSString* title, CGFloat h)
{
    H5GGChip* c = [H5GGChip buttonWithType:UIButtonTypeCustom];
    [c setTitle:title forState:UIControlStateNormal];
    c.titleLabel.font = [H5GGTheme font:MIN(10.0, h * 0.42) bold:YES];   // [v14] 紧凑
    c.titleLabel.adjustsFontSizeToFitWidth = YES;
    c.titleLabel.minimumScaleFactor = 0.62;
    c.layer.cornerRadius = MIN(8.0, h * 0.30);
    c.layer.masksToBounds = NO;
    c.on = NO;
    return c;
}

// ===========================================================================
// 5. LightToast（轻提示，不阻塞）
// ===========================================================================
@interface H5GGNativeToast : UIView
+ (void)show:(NSString*)text;
@end
@implementation H5GGNativeToast
+ (void)show:(NSString*)text
{
    H5GGOnMain(^{
        UIWindow* host = H5GGAlertHostWindow();
        if (!host) return;
        for (UIView* v in host.subviews) {
            if ([v isKindOfClass:[H5GGNativeToast class]]) [v removeFromSuperview];
        }
        H5GGNativeToast* toast = [[H5GGNativeToast alloc] init];
        toast.backgroundColor = [[H5GGTheme card2] colorWithAlphaComponent:0.97];
        toast.layer.cornerRadius = 12;
        toast.layer.borderWidth = 0.7;
        toast.layer.borderColor = [[H5GGTheme accent2] colorWithAlphaComponent:0.45].CGColor;
        toast.layer.shadowColor = [UIColor blackColor].CGColor;
        toast.layer.shadowOpacity = 0.35;
        toast.layer.shadowRadius = 12;
        toast.layer.shadowOffset = CGSizeMake(0, 5);
        toast.userInteractionEnabled = NO;

        UILabel* l = H5GGLbl(text, 11.5, NO, [H5GGTheme text]);
        l.textAlignment = NSTextAlignmentCenter;
        [toast addSubview:l];

        CGFloat maxW = MIN(host.bounds.size.width - 48, 420);
        CGSize sz = [l sizeThatFits:CGSizeMake(maxW - 22, CGFLOAT_MAX)];
        CGFloat tw = MIN(maxW, sz.width + 22), th = sz.height + 16;
        [host addSubview:toast];
        toast.frame = CGRectMake((host.bounds.size.width - tw) / 2,
                                 host.bounds.size.height - th - 76, tw, th);
        l.frame = CGRectMake(11, 8, tw - 22, th - 16);
        toast.alpha = 0;
        toast.transform = CGAffineTransformMakeScale(0.94, 0.94);
        [UIView animateWithDuration:0.15 animations:^{
            toast.alpha = 1; toast.transform = CGAffineTransformIdentity;
        } completion:^(BOOL f) {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.7 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                [UIView animateWithDuration:0.22 animations:^{ toast.alpha = 0; }
                                 completion:^(BOOL f2){ [toast removeFromSuperview]; }];
            });
        }];
    });
}
@end

// 供 h5gg.h 调用（该文件在本文件之前 include，不能直接引用 H5GGNativeToast）
@implementation H5GGToastProxy
+ (void)show:(NSString*)text { [H5GGNativeToast show:text]; }
@end

// ===========================================================================
// 6. 页面基类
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
// 7. 长按动作面板
// ===========================================================================
@interface H5GGActionItem : NSObject
@property (nonatomic, copy) NSString* title;
@property (nonatomic, copy) NSString* subtitle;
@property (nonatomic, copy) NSString* icon;
@property (nonatomic, assign) BOOL destructive;
@property (nonatomic, copy) void (^handler)(void);
+ (instancetype)title:(NSString*)title subtitle:(NSString*)subtitle icon:(NSString*)icon handler:(void(^)(void))handler;
+ (instancetype)title:(NSString*)title subtitle:(NSString*)subtitle icon:(NSString*)icon destructive:(BOOL)d handler:(void(^)(void))handler;
@end

@implementation H5GGActionItem
+ (instancetype)title:(NSString*)title subtitle:(NSString*)subtitle icon:(NSString*)icon handler:(void(^)(void))handler
{
    return [self title:title subtitle:subtitle icon:icon destructive:NO handler:handler];
}
+ (instancetype)title:(NSString*)title subtitle:(NSString*)subtitle icon:(NSString*)icon destructive:(BOOL)d handler:(void(^)(void))handler
{
    H5GGActionItem* it = [[H5GGActionItem alloc] init];
    it.title = title; it.subtitle = subtitle; it.icon = icon;
    it.destructive = d; it.handler = handler;
    return it;
}
@end

@interface H5GGActionSheetView : UIView
@property (nonatomic, strong) UIView* card;
@property (nonatomic, strong) UILabel* titleLabel;
@property (nonatomic, strong) NSArray<H5GGActionItem*>* items;
@property (nonatomic, strong) NSMutableArray<UIView*>* rows;
@property (nonatomic, strong) UIButton* cancelBtn;
@property (nonatomic, assign) BOOL landscapeCard;
@property (nonatomic, strong) UIScrollView* rowScroll;   // [v15.2] 候选多时滚动，不再压缩行高
@end

@implementation H5GGActionSheetView

- (instancetype)initWithTitle:(NSString*)title items:(NSArray<H5GGActionItem*>*)items
{
    if (self = [super initWithFrame:CGRectZero]) {
        self.backgroundColor = [UIColor colorWithWhite:0.0 alpha:0.001];
        _items = items;
        _rows = [NSMutableArray array];

        UIView* dim = [[UIView alloc] init];
        dim.backgroundColor = [UIColor colorWithWhite:0.0 alpha:0.45];
        dim.tag = 900;
        [self addSubview:dim];
        UITapGestureRecognizer* tap = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(bgTap)];
        [dim addGestureRecognizer:tap];

        UIVisualEffectView* glass = [[UIVisualEffectView alloc] initWithEffect:
            (H5GGMakeGlassEffect(NO))];
        glass.layer.cornerRadius = 18;
        glass.layer.masksToBounds = YES;
        glass.layer.borderWidth = 0.8;
        glass.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.20].CGColor;
        glass.tag = 901;
        [self addSubview:glass];
        _card = glass.contentView;

        CAGradientLayer* tint = [CAGradientLayer layer];
        tint.name = @"sheetTint";
        tint.colors = @[(id)[[H5GGTheme accent] colorWithAlphaComponent:0.20].CGColor,
                        (id)[[H5GGTheme accent2] colorWithAlphaComponent:0.06].CGColor,
                        (id)[UIColor colorWithWhite:1.0 alpha:0.02].CGColor];
        tint.startPoint = CGPointMake(0, 0); tint.endPoint = CGPointMake(1, 1);
        [glass.contentView.layer insertSublayer:tint atIndex:0];

        _titleLabel = H5GGLbl(title.length ? title : @"操作", 12.5, YES, [H5GGTheme text2]);
        _titleLabel.tag = 902;
        [glass.contentView addSubview:_titleLabel];

        // [v15.2] 行放进独立滚动视图：候选数量多（如 16 个 lua_State）时可上下滑动，
        // 不再把行高压到 30 导致文字重叠、底部截断看不到。
        _rowScroll = [[UIScrollView alloc] initWithFrame:CGRectZero];
        _rowScroll.backgroundColor = [UIColor clearColor];
        _rowScroll.showsVerticalScrollIndicator = YES;
        _rowScroll.alwaysBounceVertical = YES;
        if (@available(iOS 11.0, *)) _rowScroll.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
        [glass.contentView addSubview:_rowScroll];

        for (NSInteger i = 0; i < (NSInteger)items.count; i++) {
            H5GGActionItem* it = items[i];
            UIView* row = [[UIView alloc] init];
            row.tag = 910 + i;
            row.backgroundColor = [H5GGTheme row];
            row.layer.cornerRadius = 10;
            row.layer.masksToBounds = YES;

            UIImageView* iv = [[UIImageView alloc] init];
            iv.tag = 1;
            iv.contentMode = UIViewContentModeScaleAspectFit;
            if (@available(iOS 13.0, *)) {
                UIImage* img = [UIImage systemImageNamed:it.icon ?: @"circle"];
                iv.image = [img imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate];
            }
            iv.tintColor = it.destructive ? [H5GGTheme danger] : [H5GGTheme accent2];
            [row addSubview:iv];

            UILabel* t = H5GGLbl(it.title, 12.5, YES, it.destructive ? [H5GGTheme danger] : [H5GGTheme text]);
            t.tag = 2;
            [row addSubview:t];

            UILabel* s = H5GGLbl(it.subtitle ?: @"", 9.5, NO, [H5GGTheme text2]);
            s.tag = 3;
            s.numberOfLines = 1;
            [row addSubview:s];

            UIButton* hit = [UIButton buttonWithType:UIButtonTypeCustom];
            hit.tag = i;
            [hit addTarget:self action:@selector(rowTap:) forControlEvents:UIControlEventTouchUpInside];
            [row addSubview:hit];
            [_rowScroll addSubview:row];   // [v15.2] 放进滚动视图
            [_rows addObject:row];
        }

        _cancelBtn = H5GGBtn(@"取消", [H5GGTheme card2], 34);
        [_cancelBtn addTarget:self action:@selector(bgTap) forControlEvents:UIControlEventTouchUpInside];
        [glass.contentView addSubview:_cancelBtn];

    }
    return self;
}

- (void)bgTap { [self dismiss]; }

- (void)rowTap:(UIButton*)b
{
    NSInteger i = b.tag;
    if (i < 0 || i >= (NSInteger)self.items.count) return;
    H5GGActionItem* it = self.items[i];
    void (^h)(void) = it.handler;
    [self dismiss];
    if (h) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.12 * NSEC_PER_SEC)), dispatch_get_main_queue(), h);
}

- (void)dismiss
{
    [UIView animateWithDuration:0.15 animations:^{
        self.alpha = 0;
        self.card.transform = CGAffineTransformMakeTranslation(0, 30);
    } completion:^(BOOL f){ [self removeFromSuperview]; }];
}

- (void)layoutInBounds:(CGRect)bounds
{
    self.frame = bounds;
    [self viewWithTag:900].frame = self.bounds;

    BOOL land = bounds.size.width > bounds.size.height * 1.05;
    CGFloat w = land ? MIN(bounds.size.width * 0.62, 520) : bounds.size.width - 16;
    CGFloat gap = 6, pad = 10;
    // [v15.2] 固定舒适行高，卡片总高设上限，超出部分在 rowScroll 内滚动。
    // 旧版把 rowH 压到 30 并试图塞进一屏 → 文字重叠 + 底部截断 + 无法滚动。
    CGFloat rowH = 44;
    CGFloat titleH = 24, cancelH = 40;
    CGFloat maxCardH = bounds.size.height - (land ? 40 : 90);
    CGFloat contentH = self.items.count * rowH + gap * MAX(0, (NSInteger)self.items.count - 1);
    CGFloat listH = MIN(contentH, MAX(rowH, maxCardH - titleH - cancelH - pad * 2 - 16));
    CGFloat h = titleH + listH + cancelH + pad * 2;

    CGFloat x = (bounds.size.width - w) / 2;
    CGFloat y = land ? (bounds.size.height - h) / 2 : bounds.size.height - h - 10;

    UIVisualEffectView* glass = (UIVisualEffectView*)[self viewWithTag:901];
    glass.frame = CGRectMake(x, y, w, h);
    CALayer* tint = nil;
    for (CALayer* l in glass.contentView.layer.sublayers)
        if ([l.name isEqualToString:@"sheetTint"]) { tint = l; break; }
    if (tint) tint.frame = CGRectMake(0, 0, w, h);

    self.titleLabel.frame = CGRectMake(pad + 4, pad + 2, w - 2 * pad - 8, titleH - 4);
    CGFloat listTop = titleH + pad;
    self.rowScroll.frame = CGRectMake(pad, listTop, w - 2 * pad, listH);
    self.rowScroll.contentSize = CGSizeMake(w - 2 * pad, contentH);
    for (NSInteger i = 0; i < (NSInteger)self.rows.count; i++) {
        UIView* row = self.rows[i];
        CGFloat cy = i * (rowH + gap);
        row.frame = CGRectMake(0, cy, w - 2 * pad, rowH);
        UIImageView* iv = (UIImageView*)[row viewWithTag:1];
        iv.frame = CGRectMake(8, (rowH - 18) / 2, 18, 18);
        UILabel* t = (UILabel*)[row viewWithTag:2];
        UILabel* s = (UILabel*)[row viewWithTag:3];
        t.frame = CGRectMake(34, 5, w - 2 * pad - 42, 19);
        s.frame = CGRectMake(34, rowH - 17, w - 2 * pad - 42, 13);
        UIButton* hit = nil;
        for (UIView* v in row.subviews) if ([v isKindOfClass:UIButton.class]) { hit = (UIButton*)v; break; }
        hit.frame = row.bounds;
    }
    self.cancelBtn.frame = CGRectMake(pad, listTop + listH + pad, w - 2 * pad, cancelH - 8);

    self.alpha = 0;
    self.card.transform = CGAffineTransformMakeTranslation(0, 26);
    [UIView animateWithDuration:0.18 animations:^{
        self.alpha = 1; self.card.transform = CGAffineTransformIdentity;
    }];
}

@end

@interface H5GGActionSheet : NSObject
+ (void)showTitle:(NSString*)title items:(NSArray<H5GGActionItem*>*)items;
@end

@implementation H5GGActionSheet
+ (void)showTitle:(NSString*)title items:(NSArray<H5GGActionItem*>*)items
{
    if (!items.count) return;
    H5GGOnMain(^{
        UIWindow* host = H5GGAlertHostWindow();
        if (!host) return;
        H5GGActionSheetView* v = [[H5GGActionSheetView alloc] initWithTitle:title items:items];
        [host addSubview:v];
        [host bringSubviewToFront:v];
        [v layoutInBounds:host.bounds];
    });
}
@end

#pragma mark - 邻近搜索面板（数值 + 类型 + 范围）

// [v11] 旧实现只弹一个"范围"输入框，数值和类型隐式取自主搜索框，
// 用户无法为邻近搜索单独指定目标值 —— 这里改为三段式自绘面板。
@interface H5GGNearbySheet : UIView <UITextFieldDelegate>
@property (nonatomic, strong) H5GGGlassView* card;
@property (nonatomic, strong) UITextField* valueField;
@property (nonatomic, strong) UITextField* rangeField;
@property (nonatomic, strong) NSMutableArray<H5GGChip*>* chips;
@property (nonatomic, strong) NSArray* types;
@property (nonatomic, copy) NSString* selType;
@property (nonatomic, copy) void (^onConfirm)(NSString* value, NSString* type, NSString* range);
+ (void)showWithValue:(NSString*)value
                 type:(NSString*)type
                range:(NSString*)range
           completion:(void (^)(NSString*, NSString*, NSString*))completion;
@end

@implementation H5GGNearbySheet

+ (void)showWithValue:(NSString*)value type:(NSString*)type range:(NSString*)range
           completion:(void (^)(NSString*, NSString*, NSString*))completion
{
    // 记住上次输入：邻近搜索经常要"换个类型/换个范围再试一次"，
    // 每次都退回默认值会让人以为按钮失灵。
    static NSString* lastValue = nil;
    static NSString* lastType = nil;
    static NSString* lastRange = nil;

    H5GGOnMain(^{
        UIWindow* host = H5GGAlertHostWindow();
        if (!host) return;
        H5GGNearbySheet* sheet = [[H5GGNearbySheet alloc] initWithFrame:host.bounds];
        sheet.onConfirm = completion;
        NSString* t = type.length ? type : (lastType.length ? lastType : @"I32");
        NSString* r = range.length ? range : (lastRange.length ? lastRange : @"0x100");
        NSString* v = value.length ? value : (lastValue ?: @"");
        sheet.selType = t;
        sheet.valueField.text = v;
        sheet.rangeField.text = r;
        [host addSubview:sheet];
        [host bringSubviewToFront:sheet];
        [sheet refreshChips];

        // 记录（供下一次打开回填）
        void (^orig)(NSString*, NSString*, NSString*) = completion;
        sheet.onConfirm = ^(NSString* vv, NSString* tt, NSString* rr) {
            lastValue = [vv copy]; lastType = [tt copy]; lastRange = [rr copy];
            if (orig) orig(vv, tt, rr);
        };
    });
}

- (instancetype)initWithFrame:(CGRect)frame
{
    if (self = [super initWithFrame:frame]) {
        self.types = @[@"I8",@"U8",@"I16",@"U16",@"I32",
                       @"U32",@"I64",@"U64",@"F32",@"F64"];
        self.chips = [NSMutableArray array];
        self.backgroundColor = [UIColor colorWithWhite:0 alpha:0.5];

        // 关键：cancelsTouchesInView = NO，否则卡片内的输入框/chips/按钮点击会被手势吞掉
        UITapGestureRecognizer* tap = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(bgTap:)];
        tap.cancelsTouchesInView = NO;
        [self addGestureRecognizer:tap];

        self.card = [[H5GGGlassView alloc] initWithFrame:CGRectZero];
        self.card.cornerRadius = 18;
        [self addSubview:self.card];

        UILabel* title = H5GGLbl(@"邻近搜索", 14, YES, [H5GGTheme text]);
        title.tag = 1;
        [self.card addSubview:title];

        CGFloat y = 44;
        UILabel* l1 = H5GGLbl(@"目标数值", 10, YES, [H5GGTheme text2]);
        l1.tag = 2;
        [self.card addSubview:l1];

        self.valueField = H5GGFld(@"要匹配的数值，如 100 或 1.5", 32);
        self.valueField.keyboardType = UIKeyboardTypeNumbersAndPunctuation;
        self.valueField.delegate = self;
        self.valueField.tag = 3;
        [self.card addSubview:self.valueField];

        UILabel* l2 = H5GGLbl(@"数值类型", 10, YES, [H5GGTheme text2]);
        l2.tag = 4;
        [self.card addSubview:l2];

        for (NSInteger i = 0; i < (NSInteger)self.types.count; i++) {
            H5GGChip* c = H5GGMakeChip(self.types[i], 26);
            c.titleLabel.font = [H5GGTheme font:10.5 bold:YES];
            c.tag = 300 + i;
            [c addTarget:self action:@selector(chipTapped:) forControlEvents:UIControlEventTouchUpInside];
            [self.card addSubview:c];
            [self.chips addObject:c];
        }

        UILabel* l3 = H5GGLbl(@"邻近范围（十六进制，0x2 ~ 0x1000）", 10, YES, [H5GGTheme text2]);
        l3.tag = 5;
        [self.card addSubview:l3];

        self.rangeField = H5GGFld(@"0x100", 32);
        self.rangeField.keyboardType = UIKeyboardTypeASCIICapable;
        self.rangeField.delegate = self;
        self.rangeField.tag = 6;
        [self.card addSubview:self.rangeField];

        UIButton* cancel = H5GGBtn(@"取消", [H5GGTheme card2], 36);
        cancel.tag = 7;
        [cancel addTarget:self action:@selector(dismiss) forControlEvents:UIControlEventTouchUpInside];
        [self.card addSubview:cancel];

        UIButton* ok = H5GGBtn(@"确定", [H5GGTheme accent], 36);
        ok.tag = 8;
        [ok addTarget:self action:@selector(confirm) forControlEvents:UIControlEventTouchUpInside];
        [self.card addSubview:ok];

        [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(keyboardWillChange:)
                                                     name:UIKeyboardWillChangeFrameNotification object:nil];
    }
    return self;
}

- (void)dealloc { [[NSNotificationCenter defaultCenter] removeObserver:self]; }

- (void)refreshChips
{
    for (NSUInteger i = 0; i < self.chips.count; i++)
        self.chips[i].on = [self.types[i] isEqualToString:self.selType];
}

- (void)chipTapped:(H5GGChip*)c
{
    NSInteger i = c.tag - 300;
    if (i < 0 || i >= (NSInteger)self.types.count) return;
    self.selType = self.types[i];
    [self refreshChips];
}

- (void)keyboardWillChange:(NSNotification*)n
{
    CGRect kb = [n.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue];
    CGRect local = [self.superview convertRect:kb fromView:nil];
    CGFloat overlap = CGRectGetMaxY(self.frame) - CGRectGetMinY(local);
    CGFloat shift = overlap > 0 ? MIN(overlap, 260) : 0;
    [UIView animateWithDuration:0.22 animations:^{
        self.card.transform = CGAffineTransformMakeTranslation(0, -shift);
    }];
}

- (void)layoutSubviews
{
    [super layoutSubviews];
    CGFloat W = self.bounds.size.width, H = self.bounds.size.height;
    CGFloat cw = MIN(360, W - 28);
    CGFloat pad = 14;

    CGFloat y = 44;
    CGFloat fieldH = 32, labelH = 14, gap = 5;
    y += labelH + gap + fieldH + 12;                 // 数值
    y += labelH + gap + 26 + 6 + 26 + 14;            // 类型两行
    y += labelH + gap + fieldH + 14;                 // 范围
    CGFloat ch = y + 36 + 12;                        // 按钮行

    CGFloat cx = (W - cw) / 2;
    CGFloat cy = MAX(16, (H - ch) / 2);
    self.card.frame = CGRectMake(cx, cy, cw, ch);

    CGFloat innerW = cw - pad * 2;
    [[self.card viewWithTag:1] setFrame:CGRectMake(pad, 12, innerW, 20)];

    CGFloat py = 44;
    [[self.card viewWithTag:2] setFrame:CGRectMake(pad, py, innerW, labelH)];
    py += labelH + gap;
    self.valueField.frame = CGRectMake(pad, py, innerW, fieldH);
    py += fieldH + 12;

    [[self.card viewWithTag:4] setFrame:CGRectMake(pad, py, innerW, labelH)];
    py += labelH + gap;
    CGFloat chipW = (innerW - 4 * 4) / 5.0;
    for (NSInteger i = 0; i < (NSInteger)self.chips.count; i++) {
        NSInteger row = i / 5, col = i % 5;
        self.chips[i].frame = CGRectMake(pad + col * (chipW + 4), py + row * 32, chipW, 26);
    }
    py += 26 + 6 + 26 + 14;

    [[self.card viewWithTag:5] setFrame:CGRectMake(pad, py, innerW, labelH)];
    py += labelH + gap;
    self.rangeField.frame = CGRectMake(pad, py, innerW, fieldH);
    py += fieldH + 14;

    CGFloat bw = (innerW - 10) / 2;
    [[self.card viewWithTag:7] setFrame:CGRectMake(pad, py, bw, 36)];
    [[self.card viewWithTag:8] setFrame:CGRectMake(pad + bw + 10, py, bw, 36)];
}

- (void)bgTap:(UITapGestureRecognizer*)g
{
    CGPoint p = [g locationInView:self];
    if (!CGRectContainsPoint(self.card.frame, p)) [self dismiss];
}

- (void)confirm
{
    NSString* v = [self.valueField.text stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    NSString* r = [self.rangeField.text stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    if (!v.length) { [H5GGNativeToast show:@"请输入目标数值"]; return; }
    if (![r.lowercaseString hasPrefix:@"0x"]) { [H5GGNativeToast show:@"范围需以 0x 开头"]; return; }
    void (^cb)(NSString*, NSString*, NSString*) = self.onConfirm;
    NSString* type = [self.selType copy];   // 先取值，dismiss 后 self 可能已释放
    [self dismiss];
    H5GGOnMain(^{ if (cb) cb(v, type, r); });
}

- (void)dismiss
{
    [self endEditing:YES];
    [self removeFromSuperview];
}

- (BOOL)textFieldShouldReturn:(UITextField*)tf { [tf resignFirstResponder]; return YES; }

@end

#endif /* H5GG_UIBase_h */
