//
//  H5GGAlert.h
//  H5GG Optimized —— 主线程安全 / 非阻塞 / 自绘原生弹窗
//
//  解决的问题（与崩溃日志 "These UI changes are not supported off the main thread" 同源）：
//   1) 旧 FloatMenu.alert: 在 WebThread(WebCore 线程) 上直接调用 JS alert / UIAlertController，
//      UIKit 文本排版在后台线程执行 → 崩溃；
//   2) 旧实现把弹窗 present 在 App 自己的 window(level 0)，而悬浮面板 windowLevel=Alert-1，
//      面板正好盖在弹窗上方，FloatWindow.pointInside 命中面板 → 吞掉触摸 → "确定"点不动；
//   3) 旧 ModalShow 在主线程用 runMode:currentMode 泵 runloop，
//      触摸跟踪期间 currentMode=UITrackingRunLoopMode，弹窗转场永远不完成 → 卡死。
//
//  本实现：
//   - 所有 UI 构建/布局/动画强制在主线程；
//   - 弹窗直接挂在悬浮 window 最上层（与面板同一 window，层级最高），绝不会被面板遮挡；
//   - alert 完全非阻塞（异步），confirm/prompt 仅在非主线程时用信号量等待（不泵 runloop）；
//   - 自绘卡片 + 玻璃模糊，样式与整体 UI 统一。
//

#ifndef H5GG_Alert_h
#define H5GG_Alert_h

#import <UIKit/UIKit.h>
#import <Foundation/Foundation.h>

// 由 Tweak.mm 提供
extern UIWindow* floatWindow;
extern UIView* gNativePanel;

@class H5GGAlertView;

typedef void (^H5GGAlertVoidBlock)(void);
typedef void (^H5GGAlertBoolBlock)(BOOL ok);
typedef void (^H5GGAlertStringBlock)(NSString* _Nullable text);

// ===========================================================================
// 主线程派发：已在主线程则同步执行，否则异步切主线程
// ===========================================================================
static inline void H5GGOnMain(dispatch_block_t block)
{
    if (!block) return;
    if ([NSThread isMainThread]) block();
    else dispatch_async(dispatch_get_main_queue(), block);
}

// 取承载弹窗的 window：优先悬浮窗（层级高、永远在最上），否则 keyWindow
static inline UIWindow* H5GGAlertHostWindow(void)
{
    if (floatWindow && !floatWindow.hidden) return floatWindow;
    Class fwClass = NSClassFromString(@"FloatWindow");
    if (fwClass) {
        for (UIWindow* w in UIApplication.sharedApplication.windows) {
            if ([w isKindOfClass:fwClass] && !w.hidden) return w;
        }
    }
    if (@available(iOS 13.0, *)) {
        for (UIScene* sc in UIApplication.sharedApplication.connectedScenes) {
            if (![sc isKindOfClass:[UIWindowScene class]]) continue;
            for (UIWindow* w in ((UIWindowScene*)sc).windows) {
                if (w.isKeyWindow) return w;
            }
        }
    }
    return UIApplication.sharedApplication.keyWindow ?: UIApplication.sharedApplication.windows.firstObject;
}

// ===========================================================================
// 弹窗视图
// ===========================================================================
@interface H5GGAlertView : UIView
@property (nonatomic, strong) UIView* card;
@property (nonatomic, strong) UIVisualEffectView* glass;
@property (nonatomic, strong) UILabel* titleLabel;
@property (nonatomic, strong) UILabel* messageLabel;
@property (nonatomic, strong) UITextField* inputField;
@property (nonatomic, strong) NSMutableArray<UIButton*>* buttons;
@property (nonatomic, copy) H5GGAlertBoolBlock boolHandler;
@property (nonatomic, copy) H5GGAlertStringBlock textHandler;
@property (nonatomic, assign) BOOL hasInput;
@property (nonatomic, assign) BOOL dismissOnBackground;
@end

@implementation H5GGAlertView

- (instancetype)initWithTitle:(NSString*)title message:(NSString*)message
{
    if (self = [super initWithFrame:CGRectZero]) {
        self.backgroundColor = [UIColor colorWithWhite:0.0 alpha:0.001]; // 必须非 nil 才接收触摸
        self.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;

        // 背景遮罩（半透明，拦截穿透）
        UIView* dim = [[UIView alloc] init];
        dim.backgroundColor = [UIColor colorWithWhite:0.0 alpha:0.42];
        dim.tag = 900;
        dim.userInteractionEnabled = NO;
        [self addSubview:dim];

        // 卡片（玻璃）
        UIVisualEffectView* glass = nil;
        if (@available(iOS 13.0, *)) {
            glass = [[UIVisualEffectView alloc] initWithEffect:
                     [UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemMaterialDark]];
        } else {
            glass = [[UIVisualEffectView alloc] initWithEffect:
                     [UIBlurEffect effectWithStyle:UIBlurEffectStyleDark]];
        }
        glass.layer.cornerRadius = 18;
        glass.layer.masksToBounds = YES;
        glass.layer.borderWidth = 0.6;
        glass.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.18].CGColor;
        glass.tag = 901;
        [self addSubview:glass];
        self.glass = glass;
        self.card = glass.contentView;

        // 顶部高光（液态玻璃质感）
        CAGradientLayer* hl = [CAGradientLayer layer];
        hl.colors = @[(id)[UIColor colorWithWhite:1.0 alpha:0.20].CGColor,
                      (id)[UIColor colorWithWhite:1.0 alpha:0.02].CGColor];
        hl.startPoint = CGPointMake(0.5, 0);
        hl.endPoint = CGPointMake(0.5, 1);
        hl.frame = CGRectMake(0, 0, 320, 1);
        hl.name = @"hl";
        [glass.contentView.layer insertSublayer:hl atIndex:0];

        self.titleLabel = [[UILabel alloc] init];
        self.titleLabel.text = title.length ? title : @"提示";
        self.titleLabel.font = [UIFont boldSystemFontOfSize:16];
        self.titleLabel.textColor = [UIColor whiteColor];
        self.titleLabel.textAlignment = NSTextAlignmentCenter;
        self.titleLabel.numberOfLines = 2;
        [self.card addSubview:self.titleLabel];

        self.messageLabel = [[UILabel alloc] init];
        self.messageLabel.text = message ?: @"";
        self.messageLabel.font = [UIFont systemFontOfSize:13];
        self.messageLabel.textColor = [UIColor colorWithWhite:0.86 alpha:1.0];
        self.messageLabel.textAlignment = NSTextAlignmentCenter;
        self.messageLabel.numberOfLines = 0;
        [self.card addSubview:self.messageLabel];

        self.buttons = [NSMutableArray array];

        UITapGestureRecognizer* tap = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(backgroundTapped:)];
        [self addGestureRecognizer:tap];
    }
    return self;
}

- (void)backgroundTapped:(UITapGestureRecognizer*)g
{
    CGPoint p = [g locationInView:self];
    if (!CGRectContainsPoint(self.glass.frame, p) && self.dismissOnBackground) {
        [self dismissWithResult:NO];
    }
}

// 添加按钮；primary 使用主题紫
- (void)addButton:(NSString*)title primary:(BOOL)primary value:(BOOL)val
{
    UIButton* b = [UIButton buttonWithType:UIButtonTypeCustom];
    [b setTitle:title forState:UIControlStateNormal];
    b.titleLabel.font = [UIFont boldSystemFontOfSize:14];
    b.layer.cornerRadius = 10;
    b.layer.masksToBounds = YES;
    b.tag = val ? 1 : 0;
    if (primary) {
        b.backgroundColor = [UIColor colorWithRed:0.48 green:0.36 blue:0.96 alpha:1.0];
        [b setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
    } else {
        b.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.10];
        [b setTitleColor:[UIColor colorWithWhite:0.92 alpha:1.0] forState:UIControlStateNormal];
    }
    [b addTarget:self action:@selector(buttonTapped:) forControlEvents:UIControlEventTouchUpInside];
    [self.card addSubview:b];
    [self.buttons addObject:b];
}

- (void)addInputWithDefault:(NSString*)def placeholder:(NSString*)ph
{
    self.hasInput = YES;
    UITextField* f = [[UITextField alloc] init];
    f.text = def;
    f.placeholder = ph;
    f.borderStyle = UITextBorderStyleNone;
    f.backgroundColor = [UIColor colorWithWhite:1.0 alpha:0.10];
    f.textColor = [UIColor whiteColor];
    f.font = [UIFont systemFontOfSize:14];
    f.layer.cornerRadius = 9;
    f.layer.masksToBounds = YES;
    f.autocapitalizationType = UITextAutocapitalizationTypeNone;
    f.autocorrectionType = UITextAutocorrectionTypeNo;
    f.leftView = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 10, 1)];
    f.leftViewMode = UITextFieldViewModeAlways;
    [self.card addSubview:f];
    self.inputField = f;
}

- (void)buttonTapped:(UIButton*)b
{
    if (self.hasInput) {
        BOOL ok = (b.tag == 1);
        H5GGAlertStringBlock h = self.textHandler;
        self.textHandler = nil;
        [self remove];
        if (h) h(ok ? (self.inputField.text ?: @"") : nil);
    } else {
        [self dismissWithResult:(b.tag == 1)];
    }
}

- (void)dismissWithResult:(BOOL)val
{
    H5GGAlertBoolBlock h = self.boolHandler;
    self.boolHandler = nil;
    [self remove];
    if (h) h(val);
}

- (void)remove
{
    [UIView animateWithDuration:0.16 animations:^{
        self.alpha = 0;
        self.glass.transform = CGAffineTransformMakeScale(0.96, 0.96);
    } completion:^(BOOL f){ [self removeFromSuperview]; }];
}

// 由宿主在 layout 时调用
- (void)layoutInBounds:(CGRect)bounds
{
    self.frame = bounds;
    UIView* dim = [self viewWithTag:900];
    dim.frame = self.bounds;

    CGFloat maxW = MIN(bounds.size.width - 48, 340);
    CGFloat innerW = maxW - 44;

    CGFloat y = 22;
    CGSize ts = [self.titleLabel sizeThatFits:CGSizeMake(innerW, CGFLOAT_MAX)];
    self.titleLabel.frame = CGRectMake(22, y, innerW, ts.height);
    y += ts.height + 8;

    CGSize ms = [self.messageLabel sizeThatFits:CGSizeMake(innerW, CGFLOAT_MAX)];
    self.messageLabel.frame = CGRectMake(22, y, innerW, ms.height);
    y += ms.height + (ms.height > 0 ? 14 : 4);

    if (self.hasInput) {
        self.inputField.frame = CGRectMake(22, y, innerW, 38);
        y += 38 + 14;
    }

    // 按钮：1 个→整行；2 个→左右并排；>2→两列网格
    NSUInteger n = self.buttons.count;
    CGFloat gap = 10;
    if (n == 1) {
        self.buttons[0].frame = CGRectMake(22, y, innerW, 40);
        y += 40;
    } else if (n == 2) {
        CGFloat bw = (innerW - gap) / 2;
        self.buttons[0].frame = CGRectMake(22, y, bw, 40);
        self.buttons[1].frame = CGRectMake(22 + bw + gap, y, bw, 40);
        y += 40;
    } else {
        CGFloat bw = (innerW - gap) / 2;
        for (NSUInteger i = 0; i < n; i++) {
            CGFloat cx = 22 + (i % 2) * (bw + gap);
            CGFloat cy = y + (i / 2) * (40 + gap);
            self.buttons[i].frame = CGRectMake(cx, cy, bw, 40);
        }
        y += ((n + 1) / 2) * (40 + gap) - gap;
    }
    y += 20;

    CGFloat cardH = y;
    if (cardH > bounds.size.height - 40) cardH = bounds.size.height - 40;
    CGFloat cardW = maxW;
    self.glass.frame = CGRectMake((bounds.size.width - cardW) / 2,
                                  (bounds.size.height - cardH) / 2,
                                  cardW, cardH);
    for (CALayer* l in self.glass.contentView.layer.sublayers) {
        if ([l.name isEqualToString:@"hl"]) { l.frame = CGRectMake(0, 0, cardW, 1); break; }
    }
}

@end

// ===========================================================================
// 对外 API
// ===========================================================================
@interface H5GGAlert : NSObject
+ (void)alert:(NSString*)message;
+ (void)alert:(NSString*)message title:(NSString*)title;
+ (void)confirm:(NSString*)message title:(NSString*)title completion:(H5GGAlertBoolBlock)completion;
+ (void)prompt:(NSString*)message title:(NSString*)title defaultText:(NSString*)def completion:(H5GGAlertStringBlock)completion;
+ (BOOL)confirmSync:(NSString*)message title:(NSString*)title;   // 仅非主线程可安全调用
+ (NSString*)promptSync:(NSString*)message title:(NSString*)title defaultText:(NSString*)def;
@end

@implementation H5GGAlert

// 在当前 window 上弹出自绘卡片（主线程）
+ (H5GGAlertView*)presentView:(H5GGAlertView*)view
{
    UIWindow* win = H5GGAlertHostWindow();
    if (!win) return view;
    view.alpha = 0;
    [win addSubview:view];
    [win bringSubviewToFront:view];
    [view layoutInBounds:win.bounds];
    view.glass.transform = CGAffineTransformMakeScale(0.94, 0.94);
    [UIView animateWithDuration:0.18 animations:^{
        view.alpha = 1;
        view.glass.transform = CGAffineTransformIdentity;
    }];
    return view;
}

+ (void)alert:(NSString*)message { [self alert:message title:@"提示"]; }

+ (void)alert:(NSString*)message title:(NSString*)title
{
    H5GGOnMain(^{
        H5GGAlertView* v = [[H5GGAlertView alloc] initWithTitle:title message:message ?: @""];
        v.dismissOnBackground = YES;
        [v addButton:@"确定" primary:YES value:NO];
        [self presentView:v];
    });
}

+ (void)confirm:(NSString*)message title:(NSString*)title completion:(H5GGAlertBoolBlock)completion
{
    H5GGOnMain(^{
        H5GGAlertView* v = [[H5GGAlertView alloc] initWithTitle:title message:message ?: @""];
        v.boolHandler = ^(BOOL ok) { if (completion) completion(ok); };
        [v addButton:@"取消" primary:NO value:NO];
        [v addButton:@"确定" primary:YES value:YES];
        [self presentView:v];
    });
}

+ (void)prompt:(NSString*)message title:(NSString*)title defaultText:(NSString*)def completion:(H5GGAlertStringBlock)completion
{
    H5GGOnMain(^{
        H5GGAlertView* v = [[H5GGAlertView alloc] initWithTitle:title message:message ?: @""];
        [v addInputWithDefault:def placeholder:@"请输入"];
        v.textHandler = ^(NSString* t) { if (completion) completion(t); };
        [v addButton:@"取消" primary:NO value:NO];
        [v addButton:@"确定" primary:YES value:YES];
        [self presentView:v];
    });
}

// 同步版：调用方通常在 WebThread，可以安全等待主线程
+ (BOOL)confirmSync:(NSString*)message title:(NSString*)title
{
    if ([NSThread isMainThread]) {
        // 主线程不能阻塞（否则必卡死）：仅异步展示，返回默认 NO
        [self confirm:message title:title completion:nil];
        return NO;
    }
    __block BOOL result = NO;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    [self confirm:message title:title completion:^(BOOL ok) {
        result = ok;
        dispatch_semaphore_signal(sem);
    }];
    dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
    return result;
}

+ (NSString*)promptSync:(NSString*)message title:(NSString*)title defaultText:(NSString*)def
{
    if ([NSThread isMainThread]) {
        [self prompt:message title:title defaultText:def completion:nil];
        return def ?: @"";
    }
    __block NSString* result = nil;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    [self prompt:message title:title defaultText:def completion:^(NSString* t) {
        result = t;
        dispatch_semaphore_signal(sem);
    }];
    dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
    return result ?: @"";
}

@end

// 便捷宏：任意线程安全的原生提示（替代旧 FloatMenu alert，避免后台线程改 UI）
#define H5GGAlert(msg) [H5GGAlert alert:(msg)]

#endif /* H5GG_Alert_h */
