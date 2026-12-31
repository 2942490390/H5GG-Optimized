//
//  WindowManager.h
//  H5GG 优化版 —— 可调节窗口 / 全屏 / 缩放百分比 / 横屏自适应
//
//  设计目标：
//   1) 替换原版硬编码 370x370（HTML 里 300x300），提供基于屏幕百分比的尺寸系统；
//   2) 全屏 / 缩放百分比 / 任意尺寸 / 复位，全部为 JS 可调用 API；
//   3) 横竖屏切换后自动重算窗口矩形，避免横屏被遮挡、无法操作；
//   4) 所有 UI 操作严格在主线程执行（修复原版跨线程改 frame 的卡死隐患）。
//

#ifndef H5GG_WindowManager_h
#define H5GG_WindowManager_h

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <objc/runtime.h>

#pragma GCC diagnostic ignored "-Wobjc-protocol-method-implementation"
#pragma GCC diagnostic ignored "-Wnullability-completeness"

// 由 Tweak.mm 提供
extern FloatMenu* floatH5;
extern UIWindow* floatWindow;
extern GVData* PGVSharedData;
extern UIView* gNativePanel;     // 新版原生 UI 的悬浮面板容器
extern UIView* gRunnerContainer; // 运行 HTML 时的 WebView 浮窗（激活时作为布局目标）

// 布局目标视图：运行 HTML 时作用于 Runner 浮窗，其次原生面板，回退旧版 WebView
static inline UIView* H5GGWinTargetView(void) {
    if (gRunnerContainer) return gRunnerContainer;
    return (UIView*)(gNativePanel ? (UIView*)gNativePanel : (UIView*)floatH5);
}

// ---------------------------------------------------------------------------
// 窗口布局状态：保存到共享内存，保证跨模块可见、可读
// ---------------------------------------------------------------------------
typedef struct {
    BOOL   initialized;       // 是否已由布局系统初始化
    CGFloat scalePercent;     // 缩放百分比 (20~100)，100 = 铺满可用区
    BOOL   fullscreen;        // 是否全屏
    CGRect userRect;          // 用户自定义矩形（setWindowRect 设定；fullscreen/scale 不覆盖它）
    BOOL   hasUserRect;       // userRect 是否有效
    BOOL   followOrientation; // 旋转后是否自动重算（默认 YES）
    CGRect lastAppliedRect;   // 最近一次生效的矩形（供查询/还原）
} H5GGWindowLayout;

// v10：默认 94%（工作台信息密度高，60% 在手机上只有 220pt 宽，7 个 Tab 会挤成一团）
static H5GGWindowLayout gWindowLayout = {NO, 94, NO, {0,0,0,0}, NO, YES, {0,0,0,0}};

// clamp 工具
static inline CGFloat H5GGClamp(CGFloat v, CGFloat lo, CGFloat hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

@interface H5GGWindowManager : NSObject

// [v0.0.1] 注册横竖屏/屏幕尺寸实时变化监听（只一次）；变化时自动重算窗口矩形并刷新页面
+ (void)installOrientationObserver;

// 当前屏幕可用区域（考虑状态栏安全区；横屏时以 bounds 为准）
+ (CGRect)screenBounds;

// 依据当前布局状态计算目标矩形（纯计算，不改 UI）
+ (CGRect)computeRectForSize:(CGSize)size;

// 应用布局：参数 scalePercent/fullscreen 变化时调用，内部切主线程
+ (void)applyLayoutWithScale:(CGFloat)scalePercent fullscreen:(BOOL)fullscreen;

// 旋转/尺寸变化后重算（由 FloatController.onResizeCallback 调用）
+ (void)relayoutForScreenSize:(CGSize)size;

// 设置为任意矩形（-1/-1 表示保持当前 origin）
+ (void)setRectX:(CGFloat)x y:(CGFloat)y w:(CGFloat)w h:(CGFloat)h;

// 重置为默认（屏幕 94%，居中）
+ (void)reset;

// 当前矩形字典，供 JS 查询
+ (NSDictionary*)currentRectInfo;

@end

@implementation H5GGWindowManager

// [v0.0.1] 实时横竖屏/分屏/系统外观变化监听。
// 旧版只依赖 FloatController.viewWillTransitionToSize，自定义 UIWindow 旋转时经常不触发，
// 导致横竖屏状态与实际屏幕不一致。这里直接监听 UIApplication 状态栏方向 + UIDevice 旋转 +
// iOS13 的 traitCollection 变化，保证实时同步布局与主题。
+ (void)installOrientationObserver
{
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSNotificationCenter* nc = [NSNotificationCenter defaultCenter];
        void (^onChange)(NSNotification*) = ^(NSNotification* note) {
            dispatch_async(dispatch_get_main_queue(), ^{
                CGSize sz = [UIScreen mainScreen].bounds.size;
                [self relayoutForScreenSize:sz];
                // 通知 TabBar 控制器刷新当前朝向与页面布局
                [nc postNotificationName:@"H5GGOrientationChanged" object:nil];
            });
        };
        [nc addObserverForName:UIApplicationDidChangeStatusBarOrientationNotification
                        object:nil queue:[NSOperationQueue mainQueue] usingBlock:onChange];
        [nc addObserverForName:UIDeviceOrientationDidChangeNotification
                        object:nil queue:[NSOperationQueue mainQueue] usingBlock:onChange];
        [[UIDevice currentDevice] beginGeneratingDeviceOrientationNotifications];
        if (@available(iOS 13.0, *)) {
            [nc addObserverForName:UIScreenDidConnectNotification
                            object:nil queue:[NSOperationQueue mainQueue] usingBlock:onChange];
        }
    });
}

+ (CGRect)screenBounds
{
    CGRect b = CGRectZero;
    if (floatWindow && floatWindow.windowScene) {
        b = floatWindow.bounds;
    }
    if (CGRectIsEmpty(b)) {
        b = [UIScreen mainScreen].bounds;
    }
    if (CGRectIsEmpty(b)) b = CGRectMake(0, 0, 375, 667);
    return b;
}

+ (CGRect)computeRectForSize:(CGSize)size
{
    CGRect screen = [self screenBounds];
    // 可用区：顶部留 20pt 安全区（避免遮挡状态栏/灵动岛），四周留 4pt
    const CGFloat topInset = 20.0;
    const CGFloat pad = 4.0;
    CGRect avail = CGRectMake(screen.origin.x + pad,
                              screen.origin.y + topInset,
                              screen.size.width  - pad * 2,
                              screen.size.height - topInset - pad);

    if (gWindowLayout.fullscreen) {
        return avail;
    }

    CGFloat w, h;
    if (gWindowLayout.hasUserRect) {
        w = gWindowLayout.userRect.size.width;
        h = gWindowLayout.userRect.size.height;
    } else {
        // 百分比模式：按可用区的百分比
        CGFloat pct = H5GGClamp(gWindowLayout.scalePercent, 20.0, 100.0) / 100.0;
        w = avail.size.width  * pct;
        h = avail.size.height * pct;
    }
    // 最小尺寸保护（保证按钮/输入框可操作）
    w = H5GGClamp(w, 160.0, avail.size.width);
    h = H5GGClamp(h, 120.0, avail.size.height);

    // origin：用户矩形优先且合法，否则居中
    CGFloat ox, oy;
    if (gWindowLayout.hasUserRect && gWindowLayout.userRect.origin.x >= 0 && gWindowLayout.userRect.origin.y >= 0) {
        ox = gWindowLayout.userRect.origin.x;
        oy = gWindowLayout.userRect.origin.y;
    } else {
        ox = avail.origin.x + (avail.size.width  - w) / 2.0;
        oy = avail.origin.y + (avail.size.height - h) / 2.0;
    }
    // 限制在可用区内，保证任何缩放/旋转下拖拽把手都在屏幕内、不会点不到
    ox = H5GGClamp(ox, avail.origin.x, CGRectGetMaxX(avail) - w);
    oy = H5GGClamp(oy, avail.origin.y, CGRectGetMaxY(avail) - h);

    return CGRectMake(ox, oy, w, h);
}

+ (void)applyLayoutWithScale:(CGFloat)scalePercent fullscreen:(BOOL)fullscreen
{
    void (^work)(void) = ^{
        gWindowLayout.scalePercent = H5GGClamp(scalePercent, 20.0, 100.0);
        gWindowLayout.fullscreen = fullscreen;
        UIView* win = H5GGWinTargetView();
        if (fullscreen) {
            // 记录进入全屏前的矩形，退出全屏时恢复
            if (win && !CGRectIsEmpty(win.frame)) {
                gWindowLayout.userRect = win.frame;
                gWindowLayout.hasUserRect = YES;
            }
        } else {
            // 取消全屏 / 缩放百分比调整：清除用户矩形，回到百分比布局
            gWindowLayout.hasUserRect = NO;
        }
        CGRect target = [self computeRectForSize:CGSizeZero];
        if (win) {
            win.frame = target;
            gWindowLayout.lastAppliedRect = target;
            if (PGVSharedData) PGVSharedData->floatMenuRect = target;
            [win setNeedsLayout];
        }
    };
    if ([NSThread isMainThread]) work();
    else dispatch_async(dispatch_get_main_queue(), work);
}

+ (void)relayoutForScreenSize:(CGSize)size
{
    if (!gWindowLayout.followOrientation) return;
    void (^work)(void) = ^{
        CGRect target = [self computeRectForSize:size];
        UIView* win = H5GGWinTargetView();
        if (win && !CGRectEqualToRect(target, win.frame)) {
            win.frame = target;
            gWindowLayout.lastAppliedRect = target;
            if (PGVSharedData) PGVSharedData->floatMenuRect = target;
            [win setNeedsLayout];
            NSLog(@"[H5GG] relayout for screen=%@ => %@",
                  NSStringFromCGSize(size), NSStringFromCGRect(target));
        }
    };
    if ([NSThread isMainThread]) work();
    else dispatch_async(dispatch_get_main_queue(), work);
}

+ (void)setRectX:(CGFloat)x y:(CGFloat)y w:(CGFloat)w h:(CGFloat)h
{
    if (!isfinite(x) || !isfinite(y) || !isfinite(w) || !isfinite(h)) return;
    __block CGFloat bw = w, bh = h;
    void (^work)(void) = ^{
        CGRect screen = [self screenBounds];
        UIView* win = H5GGWinTargetView();
        CGFloat tx = (x < 0 && y < 0) ? win.frame.origin.x : x;
        CGFloat ty = (x < 0 && y < 0) ? win.frame.origin.y : y;
        bw = H5GGClamp(bw, 160.0, screen.size.width);
        bh = H5GGClamp(bh, 120.0, screen.size.height);
        gWindowLayout.userRect = CGRectMake(tx, ty, bw, bh);
        gWindowLayout.hasUserRect = YES;
        gWindowLayout.fullscreen = NO;
        CGRect target = [self computeRectForSize:CGSizeZero];
        if (win) {
            win.frame = target;
            gWindowLayout.lastAppliedRect = target;
            if (PGVSharedData) PGVSharedData->floatMenuRect = target;
            [win setNeedsLayout];
        }
    };
    if ([NSThread isMainThread]) work();
    else dispatch_async(dispatch_get_main_queue(), work);
}

+ (void)reset
{
    void (^work)(void) = ^{
        gWindowLayout.scalePercent = 94;
        gWindowLayout.fullscreen = NO;
        gWindowLayout.hasUserRect = NO;
        gWindowLayout.followOrientation = YES;
        CGRect target = [self computeRectForSize:CGSizeZero];
        UIView* win = H5GGWinTargetView();
        if (win) {
            win.frame = target;
            gWindowLayout.lastAppliedRect = target;
            if (PGVSharedData) PGVSharedData->floatMenuRect = target;
            [win setNeedsLayout];
        }
    };
    if ([NSThread isMainThread]) work();
    else dispatch_async(dispatch_get_main_queue(), work);
}

+ (NSDictionary*)currentRectInfo
{
    CGRect r = gWindowLayout.lastAppliedRect;
    UIView* win = H5GGWinTargetView();
    if (CGRectIsEmpty(r) && win) r = win.frame;
    return @{
        @"x": @(r.origin.x), @"y": @(r.origin.y),
        @"width": @(r.size.width), @"height": @(r.size.height),
        @"scale": @(gWindowLayout.scalePercent),
        @"fullscreen": @(gWindowLayout.fullscreen),
        @"screenWidth": @([self screenBounds].size.width),
        @"screenHeight": @([self screenBounds].size.height),
    };
}

@end

#endif /* H5GG_WindowManager_h */
