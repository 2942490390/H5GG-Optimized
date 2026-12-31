//
//  H5GGRunner.h
//  H5GG v12 — 原版 HTML / JS 运行时
//
//  v11 的两个致命问题（已在 v12 修复）：
//   1) JS 里调用 h5gg.openHTML() 时，代码运行在 WebKit 的 WebThread 上。
//      v11 直接在该线程 alloc UIView / addSubview / 创建 UIWebView，
//      UIKit 断言 "These UI changes are not supported off the main thread"
//      并抛异常 → 整个 App 崩溃（崩溃栈顶部就是 -[H5GGRunner ensureContainer]）。
//      v12 所有 UIKit / UIWebView 访问都在主线程，公开入口统一 marshal。
//   2) close 里 stopLoading 之后仍可能收到回调，且 ctx[@"window"][@"h5gg"] = nil
//      在 h5gg 为 nil 时会写入非法值。v12 用一个 _closing 闸门 + 判空 +
//      先摘视图后断桥的顺序，彻底断开 JS 堆与 OC 的强引用，避免泄漏与野回调。
//
//  内存泄漏规避：
//    · JSContext 是 JS 堆的根，页面里的 window.h5gg 强引用 OC 引擎对象；
//      关闭时先置 nil 断开桥接，再 loadHTMLString 空白页，最后释放 ctx。
//    · UIWebView.delegate 是 assign，但 NSTimer / 通知中心会持有 self：
//      关闭时 invalidate / removeObserver。
//    · 容器复用：反复 alloc UIWebView 会累积 WebThread 与进程缓存，
//      因此 run 系列只重建内容，不重建容器。
//

#ifndef H5GGRunner_h
#define H5GGRunner_h

#import <UIKit/UIKit.h>
#import <JavaScriptCore/JavaScriptCore.h>

// h5ggEngine 由 h5gg.h 定义；本文件必须在 h5gg.h 之后 include
extern h5ggEngine* h5gg;

@class H5GGRunner;

@protocol H5GGRunnerDelegate <NSObject>
@optional
- (void)runnerDidOpenPage:(NSString*)title;
- (void)runnerDidClose;
@end

@interface H5GGRunner : NSObject <UIWebViewDelegate>

@property (nonatomic, strong) UIView* container;      // 全屏覆盖层（含返回胶囊）
@property (nonatomic, strong) UIWebView* webView;
@property (nonatomic, strong) JSContext* ctx;
@property (nonatomic, copy) NSString* pageTitle;
@property (nonatomic, assign, readonly, getter=isActive) BOOL active;
@property (nonatomic, copy) NSString* pendingJS;      // 等 didFinishLoad 再执行
@property (nonatomic, weak) id<H5GGRunnerDelegate> delegate;

+ (instancetype)shared;

// 三种运行方式（任意线程安全，内部切主线程）
- (void)runHTML:(NSString*)html title:(NSString*)title;
- (void)runJavaScript:(NSString*)code title:(NSString*)title;
- (void)runURL:(NSString*)url title:(NSString*)title;

// 在已打开的页面里继续执行 JS（仅主线程；非主线程返回空串，避免死锁）
- (NSString*)evalJS:(NSString*)code;

- (void)close;

@end

@implementation H5GGRunner
{
    UILabel* _titleLabel;
    BOOL _didInject;
    BOOL _closing;
    NSTimer* _injectTimer;
}

+ (instancetype)shared
{
    static H5GGRunner* s = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ s = [[H5GGRunner alloc] init]; });
    return s;
}

- (instancetype)init
{
    if (self = [super init]) {
        [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(onCloseNotify:)
                                                     name:@"H5GGRunnerShouldClose" object:nil];
    }
    return self;
}

- (void)onCloseNotify:(NSNotification*)n
{
    // 通知可能来自任意线程（长按手势在主线程，但保持防御）
    if ([NSThread isMainThread]) [self performClose];
    else dispatch_async(dispatch_get_main_queue(), ^{ [self performClose]; });
}

- (BOOL)isActive { return self.container.superview != nil; }

#pragma mark - 打开（全部主线程）

- (void)runHTML:(NSString*)html title:(NSString*)title
{
    NSString* h = [html isKindOfClass:NSString.class] ? [html copy] : @"";
    NSString* t = [title isKindOfClass:NSString.class] ? [title copy] : @"HTML";
    if ([NSThread isMainThread]) [self _runHTML:h title:t];
    else dispatch_async(dispatch_get_main_queue(), ^{ [self _runHTML:h title:t]; });
}

- (void)runURL:(NSString*)url title:(NSString*)title
{
    NSString* u = [url isKindOfClass:NSString.class] ? [url copy] : @"";
    NSString* t = [title isKindOfClass:NSString.class] ? [title copy] : u;
    if ([NSThread isMainThread]) [self _runURL:u title:t];
    else dispatch_async(dispatch_get_main_queue(), ^{ [self _runURL:u title:t]; });
}

- (void)runJavaScript:(NSString*)code title:(NSString*)title
{
    NSString* c = [code isKindOfClass:NSString.class] ? [code copy] : @"";
    NSString* t = [title isKindOfClass:NSString.class] ? [title copy] : @"JavaScript";
    if ([NSThread isMainThread]) [self _runJavaScript:c title:t];
    else dispatch_async(dispatch_get_main_queue(), ^{ [self _runJavaScript:c title:t]; });
}

- (void)ensureContainer
{
    // 只在主线程调用
    if (![NSThread isMainThread]) return;
    if (self.container && self.container.superview) return;

    UIWindow* host = H5GGAlertHostWindow();
    if (!host) return;

    if (!self.container) {
        // [v0.0.1] 还原原版 H5GG：HTML 只在一个可拖动的 WebView 浮窗里运行，
        // 不做全屏覆盖层、不设任何遮挡底色；WebView 透明背景，四周能看到游戏画面。
        self.container = [[UIView alloc] initWithFrame:CGRectZero];
        self.container.backgroundColor = [UIColor clearColor];
        self.container.clipsToBounds = YES;
        self.container.layer.cornerRadius = 14;

        // 原版悬浮窗可拖动
        UIPanGestureRecognizer* pan = [[UIPanGestureRecognizer alloc]
                                       initWithTarget:self action:@selector(handlePan:)];
        pan.cancelsTouchesInView = NO;
        [self.container addGestureRecognizer:pan];

        // 不可见的返回兜底手势：长按 2.5s 回主界面（不占屏、不遮挡内容）
        UILongPressGestureRecognizer* lp = [[UILongPressGestureRecognizer alloc]
                                            initWithTarget:self action:@selector(pageLongPress:)];
        lp.minimumPressDuration = 2.5;
        lp.cancelsTouchesInView = NO;
        [self.container addGestureRecognizer:lp];
    }

    // 浮窗尺寸与主面板一致；由 H5GGWindowManager 统一管理（可被 setWindowScale 等调整）
    self.container.frame = [H5GGWindowManager computeRectForSize:host.bounds.size];
    gRunnerContainer = self.container;

    if (!self.webView) {
        self.webView = [[UIWebView alloc] initWithFrame:self.container.bounds];
        self.webView.delegate = self;
        // 透明 WebView：页面自身背景之外不产生任何底色遮挡
        self.webView.backgroundColor = [UIColor clearColor];
        self.webView.opaque = NO;
        self.webView.scrollView.backgroundColor = [UIColor clearColor];
        self.webView.scrollView.bounces = NO;
    }
    self.webView.frame = self.container.bounds;
    self.webView.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    if (self.webView.superview != self.container)
        [self.container insertSubview:self.webView atIndex:0];

    [host addSubview:self.container];
    [host bringSubviewToFront:self.container];

    // 运行期间只显示 WebView 浮窗，隐藏主面板；悬浮球保持可见并置顶
    if (gNativePanel) gNativePanel.hidden = YES;
    UIView* ball = [host viewWithTag:0x48554747];
    if (ball) [host bringSubviewToFront:ball];
}

// 拖动 WebView 浮窗（结束/取消时把新位置同步回布局管理器）
- (void)handlePan:(UIPanGestureRecognizer*)g
{
    UIView* v = self.container;
    if (!v || !v.superview) return;
    CGPoint t = [g translationInView:v.superview];
    CGRect f = v.frame;
    f.origin.x += t.x;
    f.origin.y += t.y;
    v.frame = f;
    [g setTranslation:CGPointZero inView:v.superview];
    if (g.state == UIGestureRecognizerStateEnded ||
        g.state == UIGestureRecognizerStateCancelled ||
        g.state == UIGestureRecognizerStateFailed) {
        [H5GGWindowManager setRectX:f.origin.x y:f.origin.y w:f.size.width h:f.size.height];
    }
}

- (void)pageLongPress:(UILongPressGestureRecognizer*)g
{
    if (g.state == UIGestureRecognizerStateBegan) [self close];
}

- (void)_runHTML:(NSString*)html title:(NSString*)title
{
    if (![NSThread isMainThread]) return;
    [self ensureContainer];
    if (!self.webView) return;
    _closing = NO;
    _didInject = NO;
    self.pageTitle = title ?: @"HTML";
    [self.webView loadHTMLString:(html ?: @"") baseURL:[NSURL fileURLWithPath:NSHomeDirectory()]];
    [self.delegate runnerDidOpenPage:self.pageTitle];
}

- (void)_runURL:(NSString*)url title:(NSString*)title
{
    if (![NSThread isMainThread]) return;
    NSURL* u = [NSURL URLWithString:url ?: @""];
    if (!u || !u.scheme.length) {
        [H5GGNativeToast show:@"地址无效"];
        return;
    }
    [self ensureContainer];
    if (!self.webView) return;
    _closing = NO;
    _didInject = NO;
    self.pageTitle = title.length ? title : url;
    [self.webView loadRequest:[NSURLRequest requestWithURL:u]];
    [self.delegate runnerDidOpenPage:self.pageTitle];
}

- (void)_runJavaScript:(NSString*)code title:(NSString*)title
{
    if (![NSThread isMainThread]) return;
    NSString* safe = [code isKindOfClass:NSString.class] ? code : @"";
    // 空白页承载脚本执行，console 输出回显到页面
    NSString* shell =
    @"<!DOCTYPE html><html><head><meta charset='utf-8'>"
     "<meta name='viewport' content='width=device-width,initial-scale=1'>"
     "<style>html,body{margin:0;height:100%;background:#0b0d14;color:#e6ebf7;"
     "font:12px/1.55 ui-monospace,Menlo,monospace}"
     "#o{padding:10px;white-space:pre-wrap;word-break:break-word}"
     ".e{color:#ff7b8c}.k{color:#7fe3ff}.r{color:#9aa6bd}</style></head>"
     "<body><div id='o'></div>"
     "<script>"
     "var O=document.getElementById('o');"
     "function w(c,s){var d=document.createElement('div');if(c)d.className=c;d.textContent=s;O.appendChild(d);}"
     "console.log=function(){var a=[].slice.call(arguments).join(' ');w('','› '+a);};"
     "console.info=console.log;"
     "console.error=function(){var a=[].slice.call(arguments).join(' ');w('e','✗ '+a);};"
     "console.warn=console.error;"
     "window.onerror=function(m,u,l){w('e','✗ '+m+' @'+l);};"
     "</script></body></html>";
    self.pendingJS = safe;
    [self _runHTML:shell title:(title.length ? title : @"JavaScript")];
    __weak H5GGRunner* ws = self;
    // didFinishLoad 是主路径；这里的延时只作兜底（极少数页面不触发 finish）
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.0 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        H5GGRunner* ss = ws;
        if (!ss || !ss.pendingJS.length) return;
        NSString* js = ss.pendingJS;
        ss.pendingJS = nil;
        [ss executeUserCode:js];
    });
}

- (void)executeUserCode:(NSString*)code
{
    if (![NSThread isMainThread] || !code.length || !self.webView) return;
    // 先按完整语句块执行；失败再按表达式 eval 兜底
    NSString* wrap = [NSString stringWithFormat:
        @"try{ var __r = (function(){\n%@\n})(); "
         "if (__r !== undefined) console.log('⇒ ' + String(__r)); }"
         "catch(e){ console.error(e && e.message ? e.message : String(e)); }", code];
    NSString* out = [self.webView stringByEvaluatingJavaScriptFromString:wrap];
    if (!out.length) {
        [self.webView stringByEvaluatingJavaScriptFromString:
            [NSString stringWithFormat:@"try{console.log('⇒ '+String(eval(%@)))}catch(e){console.error(String(e))}",
                                       [self jsStringLiteral:code]]];
    }
}

- (NSString*)jsStringLiteral:(NSString*)s
{
    NSMutableString* m = [NSMutableString stringWithString:@"\""];
    for (NSUInteger i = 0; i < s.length; i++) {
        unichar c = [s characterAtIndex:i];
        if (c == '"' || c == '\\') [m appendFormat:@"\\%C", c];
        else if (c == '\n') [m appendString:@"\\n"];
        else if (c == '\r') [m appendString:@"\\r"];
        else if (c == '\t') [m appendString:@"\\t"];
        else [m appendFormat:@"%C", c];
    }
    [m appendString:@"\""];
    return m;
}

#pragma mark - 注入

- (void)webViewDidFinishLoad:(UIWebView*)webView
{
    if (![NSThread isMainThread] || _closing || webView != self.webView) return;
    [self injectBridge];
    if (self.pendingJS.length) {
        NSString* js = self.pendingJS;
        self.pendingJS = nil;
        __weak H5GGRunner* ws = self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.05 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            [ws executeUserCode:js];
        });
    }
    if (!_didInject) {
        _didInject = YES;
        // 页面自带脚本执行完后再注入一次，覆盖 window.onload 里重新赋值的情况
        [_injectTimer invalidate];
        __weak H5GGRunner* ws = self;
        _injectTimer = [NSTimer scheduledTimerWithTimeInterval:0.25 repeats:NO block:^(NSTimer* t) {
            [ws injectBridge];
        }];
    }
}

- (void)injectBridge
{
    if (![NSThread isMainThread] || !self.webView || _closing) return;
    JSContext* ctx = nil;
    @try {
        ctx = [self.webView valueForKeyPath:@"documentView.webView.mainFrame.javaScriptContext"];
    } @catch (NSException* e) { ctx = nil; }
    if (![ctx isKindOfClass:JSContext.class]) return;

    self.ctx = ctx;
    ctx.exceptionHandler = ^(JSContext* c, JSValue* ex) {
        NSLog(@"[H5GG Runner] JS exception: %@", ex);
    };

    // 关键：h5gg 为 nil 时不要写键，JSContext 对 nil 赋值会抛异常
    if (h5gg) {
        ctx[@"h5gg"] = h5gg;
        ctx[@"window"][@"h5gg"] = h5gg;
        // [v15.3] 纯 HTML 窗口：给页面一个不改原生 UI 也能退出的全局函数
        ctx[@"__h5gg_close"] = ^(void){ [h5gg closeRunner]; };
    }
    ctx[@"__h5gg_version"] = @H5GG_VERSION_STR;
    ctx[@"h5gg_internel_version"] = @H5GG_VERSION;
    ctx[@"h5gg_version_string"] = @H5GG_VERSION_STR;

    // [v0.0.1] Wrap the native h5gg object with the JS API framework.
    NSString* apiJS = [NSString stringWithUTF8String:gH5GG_API_JSData];
    if (apiJS.length) {
        @try { [self evalJS:apiJS]; }
        @catch (NSException* e) { NSLog(@"h5gg-api runner inject failed: %@", e); }
    }
}

- (NSString*)evalJS:(NSString*)code
{
    // 只允许主线程调用：主线程在 stringByEvaluatingJavaScriptFromString 里等 WebThread 时，
    // 若 WebThread 反向 dispatch_sync 主线程会立即死锁，因此非主线程直接返回空串。
    if (![NSThread isMainThread]) {
        NSLog(@"[H5GG Runner] evalJS ignored off-main: %@", code);
        return @"";
    }
    if (!self.webView || !code.length || _closing) return @"";
    NSString* r = nil;
    @try {
        r = [self.webView stringByEvaluatingJavaScriptFromString:code];
    } @catch (NSException* e) { r = nil; }
    return r ?: @"";
}

- (void)webView:(UIWebView*)webView didFailLoadWithError:(NSError*)error
{
    if (_closing || webView != self.webView) return;
    // 取消加载会返回 NSURLErrorCancelled，不是真正的失败
    if (error.code == NSURLErrorCancelled) return;
    NSLog(@"[H5GG Runner] load failed: %@", error);
}

#pragma mark - 关闭（重点：断开 JS 堆与 OC 的所有强引用）

- (void)close
{
    if ([NSThread isMainThread]) [self performClose];
    else dispatch_async(dispatch_get_main_queue(), ^{ [self performClose]; });
}

- (void)performClose
{
    if (![NSThread isMainThread]) return;
    if (_closing) return;
    _closing = YES;

    [_injectTimer invalidate];
    _injectTimer = nil;
    self.pendingJS = nil;

    UIWebView* wv = self.webView;
    self.webView = nil;

    // 1) 先摘视图：立刻停止接收触摸与渲染，避免关闭动画期间回调进来
    [self.container removeFromSuperview];

    if (wv) {
        wv.delegate = nil;
        [wv stopLoading];
    }

    // 2) 断开 JS → OC 的桥接引用（否则 JSContext 会一直持有 h5gg 与页面闭包）
    JSContext* ctx = self.ctx;
    self.ctx = nil;
    if (ctx) {
        @try {
            // [v15] 从 HTML 页切回主界面时彻底断开 JS→OC 引用，避免内存泄漏：
            // 注入的 h5gg 全局、window 上的别名、以及 setAction 注入的闭包都要清掉，
            // 否则 UIWebView/JSContext 会通过 block 捕获链一直持有引擎与页面。
            // 先清 window 对象内部的别名，再清顶层全局（含 window 本身）
            JSValue* win = ctx[@"window"];
            if (win) {
                for (NSString* k in @[@"h5gg", @"callH5GG"]) win[k] = nil;
            }
            NSArray* keys = @[@"h5gg", @"callH5GG", @"window", @"__h5gg_openURL",
                              @"__h5gg_close", @"__h5gg_version", @"h5gg_internel_version",
                              @"h5gg_version_string"];
            for (NSString* k in keys) ctx[k] = nil;
            ctx.exceptionHandler = nil;
        } @catch (NSException* e) { }
    }

    // 3) 清空页面，让 WebKit 释放 DOM / JS 堆
    if (wv) {
        @try {
            [wv loadHTMLString:@"<!DOCTYPE html><html><body></body></html>" baseURL:nil];
        } @catch (NSException* e) { }
    }
    [wv removeFromSuperview];

    self.container = nil;
    _titleLabel = nil;
    _didInject = NO;
    _closing = NO;
    self.pageTitle = nil;
    // [v0.0.1] 关闭 WebView 浮窗后恢复主面板显示（悬浮球全程保持可见）
    gRunnerContainer = nil;
    if (gNativePanel) gNativePanel.hidden = NO;
    [self.delegate runnerDidClose];
}

- (void)dealloc
{
    [_injectTimer invalidate];
    [[NSNotificationCenter defaultCenter] removeObserver:self];
}

@end

#endif /* H5GGRunner_h */
