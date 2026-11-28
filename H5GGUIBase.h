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
// 1. 主题
// ===========================================================================
typedef NS_ENUM(NSInteger, H5GGThemeStyle) {
    H5GGThemeStyleDark = 0,
    H5GGThemeStyleLight = 1,
    H5GGThemeStyleSystem = 2,
};

static H5GGThemeStyle gH5GGThemeStyle = H5GGThemeStyleDark;

@interface H5GGTheme : NSObject
+ (H5GGThemeStyle)style;
+ (void)setStyle:(H5GGThemeStyle)style;
+ (BOOL)isDark;
+ (UIColor*)bg;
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
// 注意：bg 用于"面板兜底底色"，实际显示由 H5GGAuroraView 提供
+ (UIColor*)bg      { return [self isDark] ? [UIColor colorWithRed:0.043 green:0.051 blue:0.078 alpha:1.0]
                                            : [UIColor colorWithRed:0.93 green:0.94 blue:0.97 alpha:1.0]; }
+ (UIColor*)card    { return [self isDark] ? [UIColor colorWithRed:0.070 green:0.080 blue:0.115 alpha:0.80]
                                            : [UIColor colorWithWhite:1.0 alpha:0.86]; }
+ (UIColor*)card2   { return [self isDark] ? [UIColor colorWithRed:0.120 green:0.138 blue:0.192 alpha:0.88]
                                            : [UIColor colorWithWhite:0.94 alpha:0.94]; }
+ (UIColor*)row     { return [self isDark] ? [UIColor colorWithWhite:1.0 alpha:0.035]
                                            : [UIColor colorWithWhite:0.0 alpha:0.030]; }
+ (UIColor*)accent  { return [UIColor colorWithRed:0.49 green:0.36 blue:0.98 alpha:1.0]; }
+ (UIColor*)accent2 { return [UIColor colorWithRed:0.16 green:0.86 blue:0.96 alpha:1.0]; }
+ (UIColor*)danger  { return [UIColor colorWithRed:1.00 green:0.32 blue:0.38 alpha:1.0]; }
+ (UIColor*)ok      { return [UIColor colorWithRed:0.20 green:0.84 blue:0.46 alpha:1.0]; }
+ (UIColor*)warn    { return [UIColor colorWithRed:1.00 green:0.72 blue:0.25 alpha:1.0]; }
+ (UIColor*)text    { return [self isDark] ? [UIColor colorWithWhite:0.99 alpha:1.0]
                                            : [UIColor colorWithWhite:0.08 alpha:1.0]; }
+ (UIColor*)text2   { return [self isDark] ? [UIColor colorWithWhite:0.80 alpha:1.0]
                                            : [UIColor colorWithWhite:0.35 alpha:1.0]; }
+ (UIColor*)separator { return [self isDark] ? [UIColor colorWithWhite:1.0 alpha:0.07]
                                             : [UIColor colorWithWhite:0.0 alpha:0.07]; }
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
static UIVisualEffect* H5GGMakeGlassEffect(BOOL interactive)
{
    // iOS 26+ 原生 Liquid Glass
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
            return (UIVisualEffect*)g;
        } @catch (NSException* e) { }
    }
    // 旧系统：ultraThin 才是"透"的材质；thin/material 在深色底上几乎等于纯色板
    if (@available(iOS 13.0, *))
        return [UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemUltraThinMaterialDark];
    return [UIBlurEffect effectWithStyle:UIBlurEffectStyleDark];
}

// 玻璃：模糊 + 彩色 tint + 顶部镜面高光 + 细描边 + 柔和外阴影
@interface H5GGGlassView : UIView
@property (nonatomic, strong) UIVisualEffectView* effectView;
@property (nonatomic, strong) CAGradientLayer* tintLayer;
@property (nonatomic, strong) CAGradientLayer* specularLayer;
@property (nonatomic, strong) CAGradientLayer* rimLayer;
@property (nonatomic, assign) CGFloat cornerRadius;
@property (nonatomic, assign) BOOL showShadow;
@end

@implementation H5GGGlassView

- (instancetype)initWithFrame:(CGRect)frame
{
    if (self = [super initWithFrame:frame]) {
        self.backgroundColor = [UIColor clearColor];
        self.opaque = NO;
        _cornerRadius = 18;
        _showShadow = YES;

        _effectView = [[UIVisualEffectView alloc] initWithEffect:H5GGMakeGlassEffect(YES)];
        _effectView.userInteractionEnabled = YES;
        _effectView.clipsToBounds = YES;
        [self addSubview:_effectView];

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
        _specularLayer.colors = @[(id)[UIColor colorWithWhite:1.0 alpha:0.34].CGColor,
                                  (id)[UIColor colorWithWhite:1.0 alpha:0.10].CGColor,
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
    _tintLayer.frame = b;
    _specularLayer.frame = CGRectMake(0, 0, b.size.width, MIN(b.size.height, 56));
    _rimLayer.frame = b;
    _rimLayer.cornerRadius = _cornerRadius;
    self.layer.shadowPath = [UIBezierPath bezierPathWithRoundedRect:b cornerRadius:_cornerRadius].CGPath;
    [CATransaction commit];

    // 每次布局按主题刷新 tint 颜色（深浅色切换后即时生效）
    // [v11] 深色模式必须叠加「压暗层」：ultraThin 材质几乎全透，
    // 亮色游戏画面（如光遇白天场景）透上来后白字对比度不足，肉眼就是"文字看不清"。
    // accent 提供品牌色，黑色 0.44/0.30 负责把背景压下去，同时保留玻璃的透光感。
    BOOL dark = [H5GGTheme isDark];
    _tintLayer.colors = dark
        ? @[(id)[[H5GGTheme accent] colorWithAlphaComponent:0.20].CGColor,
            (id)[UIColor colorWithWhite:0.01 alpha:0.44].CGColor,
            (id)[UIColor colorWithWhite:0.0 alpha:0.30].CGColor]
        : @[(id)[[H5GGTheme accent] colorWithAlphaComponent:0.10].CGColor,
            (id)[UIColor colorWithWhite:1.0 alpha:0.55].CGColor,
            (id)[UIColor colorWithWhite:1.0 alpha:0.42].CGColor];
    _tintLayer.locations = @[@0.0, @0.55, @1.0];
    _specularLayer.hidden = !dark;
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

        _blobs = [NSMutableArray array];
        NSArray* colors = @[[H5GGTheme accent], [H5GGTheme accent2],
                            [UIColor colorWithRed:0.95 green:0.30 blue:0.62 alpha:1.0],
                            [UIColor colorWithRed:0.20 green:0.45 blue:1.00 alpha:1.0]];
        for (NSInteger i = 0; i < 4; i++) {
            CAGradientLayer* g = [CAGradientLayer layer];
            g.type = kCAGradientLayerRadial;
            UIColor* c = colors[i % colors.count];
            g.colors = @[(id)[c colorWithAlphaComponent:0.34].CGColor,
                         (id)[c colorWithAlphaComponent:0.16].CGColor,
                         (id)[c colorWithAlphaComponent:0.0].CGColor];
            g.locations = @[@0.0, @0.45, @1.0];
            g.startPoint = CGPointMake(0.5, 0.5);
            g.endPoint = CGPointMake(1.0, 1.0);
            [self.layer addSublayer:g];
            [_blobs addObject:g];
        }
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
    _base.colors = dark
        ? @[(id)[UIColor colorWithRed:0.055 green:0.063 blue:0.098 alpha:1].CGColor,
            (id)[UIColor colorWithRed:0.090 green:0.075 blue:0.152 alpha:1].CGColor,
            (id)[UIColor colorWithRed:0.043 green:0.060 blue:0.098 alpha:1].CGColor]
        : @[(id)[UIColor colorWithRed:0.96 green:0.96 blue:0.99 alpha:1].CGColor,
            (id)[UIColor colorWithRed:0.90 green:0.91 blue:0.98 alpha:1].CGColor,
            (id)[UIColor colorWithRed:0.95 green:0.96 blue:0.99 alpha:1].CGColor];

    CGFloat w = b.size.width, h = b.size.height;
    CGFloat r = MAX(w, h) * 0.62;
    NSArray* frames = @[
        [NSValue valueWithCGRect:CGRectMake(-r * 0.30, h - r * 0.85, r, r)],          // 左下：主色紫
        [NSValue valueWithCGRect:CGRectMake(w - r * 0.62, h - r * 0.55, r, r)],        // 右下：青
        [NSValue valueWithCGRect:CGRectMake(w * 0.30, -r * 0.55, r * 0.85, r * 0.85)], // 顶部：粉
        [NSValue valueWithCGRect:CGRectMake(-r * 0.55, -r * 0.35, r * 0.75, r * 0.75)],// 左上：蓝
    ];
    for (NSInteger i = 0; i < _blobs.count; i++) {
        _blobs[i].frame = [frames[i] CGRectValue];
        _blobs[i].hidden = !dark;   // 浅色主题下极光过重会显脏
    }
    [CATransaction commit];
}

@end

// ===========================================================================
// 4. 紧凑控件
// ===========================================================================
// 竖屏底部浮动 Tab 的预留高度（页面自己排版时用）
static inline CGFloat H5GGTabReserve(CGSize s) { return s.width > s.height ? 6.0 : 54.0; }

static UIColor* H5GGAdaptiveText(UIColor* bg)
{
    CGFloat r = 0, g = 0, b = 0, a = 0;
    if ([bg getRed:&r green:&g blue:&b alpha:&a]) {
        CGFloat lum = 0.299 * r + 0.587 * g + 0.114 * b;
        return lum > 0.62 ? [UIColor colorWithWhite:0.10 alpha:1.0] : [UIColor whiteColor];
    }
    return [UIColor whiteColor];
}

static UIButton* H5GGBtn(NSString* title, UIColor* bg, CGFloat h)
{
    UIButton* b = [UIButton buttonWithType:UIButtonTypeCustom];
    [b setTitle:title forState:UIControlStateNormal];
    b.titleLabel.font = [H5GGTheme font:11.5 bold:YES];
    b.titleLabel.adjustsFontSizeToFitWidth = YES;
    b.titleLabel.minimumScaleFactor = 0.62;
    b.titleLabel.numberOfLines = 1;
    b.backgroundColor = bg ?: [H5GGTheme card2];
    [b setTitleColor:H5GGAdaptiveText(b.backgroundColor) forState:UIControlStateNormal];
    b.layer.cornerRadius = MIN(9.0, h * 0.32);
    b.layer.masksToBounds = YES;
    b.layer.borderWidth = 0.5;
    b.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.10].CGColor;
    // 轻微上高光，按钮也有玻璃质感
    CAGradientLayer* hl = [CAGradientLayer layer];
    hl.name = @"h5ggBtnHL";
    hl.colors = @[(id)[UIColor colorWithWhite:1.0 alpha:0.14].CGColor,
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
    f.font = [H5GGTheme mono:11.5 bold:NO];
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
    [self setTitleColor:(on ? [UIColor whiteColor] : [H5GGTheme text]) forState:UIControlStateNormal];
    self.layer.borderColor = on ? [[H5GGTheme accent2] colorWithAlphaComponent:0.7].CGColor
                                : [UIColor colorWithWhite:1.0 alpha:0.08].CGColor;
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
    c.titleLabel.font = [H5GGTheme font:MIN(11.0, h * 0.42) bold:YES];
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
            [glass.contentView addSubview:row];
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
    CGFloat gap = 5, pad = 10;
    // 条目多时压缩行高，保证整个面板不超出屏幕（横屏尤其容易超出）
    CGFloat avail = bounds.size.height - 24 - 46 - pad * 2 - gap * (self.items.count - 1);
    CGFloat rowH = MAX(30.0, MIN(42.0, avail / MAX(1.0, (CGFloat)self.items.count)));
    CGFloat h = 24 + rowH * self.items.count + gap * (self.items.count - 1) + 46 + pad * 2;
    CGFloat x = (bounds.size.width - w) / 2;
    CGFloat y = land ? (bounds.size.height - h) / 2 : bounds.size.height - h - 10;

    UIVisualEffectView* glass = (UIVisualEffectView*)[self viewWithTag:901];
    glass.frame = CGRectMake(x, y, w, h);
    CALayer* tint = nil;
    for (CALayer* l in glass.contentView.layer.sublayers)
        if ([l.name isEqualToString:@"sheetTint"]) { tint = l; break; }
    if (tint) tint.frame = CGRectMake(0, 0, w, h);

    self.titleLabel.frame = CGRectMake(pad + 4, pad + 2, w - 2 * pad - 8, 16);
    CGFloat cy = pad + 22;
    for (NSInteger i = 0; i < (NSInteger)self.rows.count; i++) {
        UIView* row = self.rows[i];
        row.frame = CGRectMake(pad, cy, w - 2 * pad, rowH);
        UIImageView* iv = (UIImageView*)[row viewWithTag:1];
        iv.frame = CGRectMake(8, (rowH - 17) / 2, 17, 17);
        UILabel* t = (UILabel*)[row viewWithTag:2];
        UILabel* s = (UILabel*)[row viewWithTag:3];
        t.frame = CGRectMake(34, 5, w - 2 * pad - 42, 18);
        s.frame = CGRectMake(34, rowH - 19, w - 2 * pad - 42, 13);
        UIButton* hit = nil;
        for (UIView* v in row.subviews) if ([v isKindOfClass:UIButton.class]) { hit = (UIButton*)v; break; }
        hit.frame = row.bounds;
        cy += rowH + gap;
    }
    self.cancelBtn.frame = CGRectMake(pad, cy + 1, w - 2 * pad, 34);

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
    H5GGOnMain(^{
        UIWindow* host = H5GGAlertHostWindow();
        if (!host) return;
        H5GGNearbySheet* sheet = [[H5GGNearbySheet alloc] initWithFrame:host.bounds];
        sheet.onConfirm = completion;
        sheet.selType = type.length ? type : @"I32";
        sheet.valueField.text = value ?: @"";
        sheet.rangeField.text = range.length ? range : @"0x100";
        [host addSubview:sheet];
        [host bringSubviewToFront:sheet];
        [sheet refreshChips];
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
