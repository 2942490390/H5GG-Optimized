//
//  H5GGRunner.h
//  H5GG v11 — 原版 HTML / JS 运行时
//
//  背景：v10 把内置菜单换成了 H5GG Studio，导致「浏览文件 / 运行 HTML / 运行 JS /
//  运行在线链接」这套原版能力丢失。这里用一个独立的 WebView 运行器补回来：
//
//    · 运行 HTML：内置 UIWebView + JSContext 注入 `h5gg`，与原版 index.html 完全兼容
//    · 运行 JS  ：在空白页里执行任意脚本，可直接调用 h5gg.*
//    · 运行 URL ：加载在线页面（同一套注入）
//    · 运行后整窗替换：容器铺满整个悬浮面板（含 Tab 栏区域），只留一个返回胶囊
//    · 返回入口：① 左上角「返回」胶囊 ② 长按悬浮图标（FloatButton）
//
//  内存泄漏与规避（这是上一版最容易踩的坑）：
//    1) JSContext 是 JS 堆的根：页面里的 `window.h5gg` 会强引用 OC 引擎对象，
//       页面里的闭包/定时器也挂在 ctx 上。只 removeFromSuperview 不会释放 JS 堆。
//       → close 时先 `ctx[@"h5gg"] = nil` 断开桥接，再 loadHTMLString:@"" 清页面，
//         最后置空 ctx。
//    2) UIWebView 的 delegate 是 assign（不持有），但定时器/NSTimer、通知中心
//       会持有 self。→ 关闭时 invalidate 所有 timer、removeObserver。
//    3) `webView.delegate = nil` 必须在 stopLoading 之后，否则回调仍会进来。
//    4) 运行器是单例复用：反复创建 UIWebView 会累积 WebThread 与进程内缓存，
//       复用同一个实例避免内存曲线随打开次数上涨。
//

#ifndef H5GGRunner_h
#define H5GGRunner_h

#import <UIKit/UIKit.h>
#import <JavaScriptCore/JavaScriptCore.h>

// h5ggEngine 由 h5gg.h 定义；本文件必须在 h5gg.h 之后 include
extern h5ggEngine* h5gg;

@class H5GGRunner;

@interface H5GGRunner : NSObject <UIWebViewDelegate>

@property (nonatomic, strong) UIView* container;      // 全屏覆盖层（含返回胶囊）
@property (nonatomic, strong) UIWebView* webView;
@property (nonatomic, strong) JSContext* ctx;
@property (nonatomic, copy) NSString* pageTitle;
@property (nonatomic, assign) BOOL active;
@property (nonatomic, copy) NSString* pendingJS;   // 等 didFinishLoad 再执行，避免页面没就绪

+ (instancetype)shared;

// 三种运行方式
- (void)runHTML:(NSString*)html title:(NSString*)title;
- (void)runJavaScript:(NSString*)code title:(NSString*)title;
- (void)runURL:(NSString*)url title:(NSString*)title;

// 在已打开的页面里继续执行 JS（返回结果字符串）
- (NSString*)evalJS:(NSString*)code;

- (void)close;

@end

@implementation H5GGRunner
{
    UILabel* _titleLabel;
    BOOL _didInject;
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

- (void)onCloseNotify:(NSNotification*)n { [self close]; }

#pragma mark - 打开

- (void)ensureContainer
{
    if (self.container && self.container.superview) return;

    UIWindow* host = H5GGAlertHostWindow();
    if (!host) return;

    self.container = [[UIView alloc] initWithFrame:host.bounds];
    self.container.backgroundColor = [UIColor colorWithWhite:0.02 alpha:1.0];
    self.container.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;

    if (!self.webView) {
        self.webView = [[UIWebView alloc] initWithFrame:CGRectZero];
        self.webView.delegate = self;
        self.webView.backgroundColor = [UIColor colorWithWhite:0.02 alpha:1.0];
        self.webView.opaque = NO;
        self.webView.scrollView.backgroundColor = [UIColor colorWithWhite:0.02 alpha:1.0];
        for (UIView* v in self.webView.scrollView.subviews)
            if ([v isKindOfClass:NSClassFromString(@"UIWebBrowserView")]) v.backgroundColor = [UIColor clearColor];
    }
    self.webView.frame = self.container.bounds;
    self.webView.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    [self.container addSubview:self.webView];

    // 返回胶囊：始终浮在最上层，避免被网页内容盖住
    UIButton* back = [UIButton buttonWithType:UIButtonTypeCustom];
    back.frame = CGRectMake(10, 10, 96, 30);
    back.autoresizingMask = UIViewAutoresizingFlexibleRightMargin | UIViewAutoresizingFlexibleBottomMargin;
    back.backgroundColor = [UIColor colorWithWhite:0.0 alpha:0.62];
    [back setTitle:@"← H5GG" forState:UIControlStateNormal];
    [back setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
    back.titleLabel.font = [UIFont boldSystemFontOfSize:11.5];
    back.layer.cornerRadius = 15;
    back.layer.borderWidth = 0.7;
    back.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.28].CGColor;
    back.tag = 9001;
    [back addTarget:self action:@selector(close) forControlEvents:UIControlEventTouchUpInside];
    [self.container addSubview:back];

    _titleLabel = [[UILabel alloc] initWithFrame:CGRectMake(114, 10, host.bounds.size.width - 130, 30)];
    _titleLabel.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleBottomMargin;
    _titleLabel.font = [UIFont systemFontOfSize:10];
    _titleLabel.textColor = [UIColor colorWithWhite:0.82 alpha:1.0];
    _titleLabel.textAlignment = NSTextAlignmentRight;
    _titleLabel.tag = 9002;
    [self.container addSubview:_titleLabel];

    // 长按整页 1.5s 也可返回（防止网页吞掉触摸时出不来）
    UILongPressGestureRecognizer* lp = [[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(pageLongPress:)];
    lp.minimumPressDuration = 2.5;   // 太短会误伤网页里的长按选择
    lp.cancelsTouchesInView = NO;
    [self.container addGestureRecognizer:lp];

    [host addSubview:self.container];
    [host bringSubviewToFront:self.container];
    self.active = YES;
}

- (void)pageLongPress:(UILongPressGestureRecognizer*)g
{
    if (g.state == UIGestureRecognizerStateBegan) [self close];
}

- (void)runHTML:(NSString*)html title:(NSString*)title
{
    if (self.active) [self close];
    [self ensureContainer];
    _didInject = NO;
    self.pageTitle = title ?: @"HTML";
    _titleLabel.text = self.pageTitle;
    NSString* safe = [html isKindOfClass:NSString.class] ? html : @"";
    // 注意：不清 pendingJS —— runJavaScript 在调用本方法前已设置好
    [self.webView loadHTMLString:safe baseURL:[NSURL fileURLWithPath:NSHomeDirectory()]];
}

- (void)runURL:(NSString*)url title:(NSString*)title
{
    if (self.active) [self close];
    [self ensureContainer];
    _didInject = NO;
    self.pageTitle = title ?: url;
    _titleLabel.text = self.pageTitle;
    NSURL* u = [NSURL URLWithString:url ?: @""];
    if (!u) { [H5GGNativeToast show:@"地址无效"]; [self close]; return; }
    [self.webView loadRequest:[NSURLRequest requestWithURL:u]];
}

- (void)runJavaScript:(NSString*)code title:(NSString*)title
{
    NSString* safe = [code isKindOfClass:NSString.class] ? code : @"";
    // 用一个空白页承载，方便把 console 输出回显
    NSString* shell =
    @"<!DOCTYPE html><html><head><meta charset='utf-8'>"
     "<meta name='viewport' content='width=device-width,initial-scale=1'>"
     "<style>body{margin:0;background:#0b0d14;color:#dfe5f2;font:12px/1.5 ui-monospace,Menlo,monospace}"
     "#o{padding:10px;white-space:pre-wrap;word-break:break-word}"
     ".t{color:#22d3ee}.e{color:#ff5c72}.r{color:#8b94a9}</style></head>"
     "<body><div id='o'></div>"
     "<script>"
     "var O=document.getElementById('o');"
     "function w(c,s){var d=document.createElement('div');d.className=c;d.textContent=s;O.appendChild(d);}"
     "console.log=function(){var a=[].slice.call(arguments).join(' ');w('','› '+a);};"
     "console.error=function(){var a=[].slice.call(arguments).join(' ');w('e','✗ '+a);};"
     "window.onerror=function(m,u,l){w('e','✗ '+m+' @'+l);};"
     "</script></body></html>";
    self.pendingJS = safe;
    [self runHTML:shell title:title ?: @"JavaScript"];
    __weak H5GGRunner* ws = self;
    // didFinishLoad 是主路径；这里的延时只作兜底（极少数页面不触发 finish）
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.8 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (ws.pendingJS.length) {
            NSString* js = ws.pendingJS;
            ws.pendingJS = nil;
            [ws executeUserCode:js];
        }
    });
}

- (void)executeUserCode:(NSString*)code
{
    if (!code.length) return;
    NSString* escaped = [self jsStringLiteral:code];
    NSString* wrap = [NSString stringWithFormat:
        @"try{ var __r = (function(){ %@ \n})(); "
         "if (__r !== undefined) console.log('⇒ ' + String(__r)); }"
         "catch(e){ console.error(e && e.message ? e.message : String(e)); }", code];
    // 先尝试直接执行（用户代码本身可能就是完整语句块）
    NSString* out = [self.webView stringByEvaluatingJavaScriptFromString:wrap];
    if (!out.length && escaped.length) {
        // 兜底：把代码作为字符串 eval，兼容只写了表达式的情况
        [self.webView stringByEvaluatingJavaScriptFromString:
            [NSString stringWithFormat:@"try{eval(%@)}catch(e){console.error(String(e))}", escaped]];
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
        __weak H5GGRunner* ws = self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.2 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            [ws injectBridge];
        });
    }
}

- (void)injectBridge
{
    if (!self.webView) return;
    JSContext* ctx = nil;
    @try {
        ctx = [self.webView valueForKeyPath:@"documentView.webView.mainFrame.javaScriptContext"];
    } @catch (NSException* e) { ctx = nil; }
    if (!ctx) return;

    self.ctx = ctx;
    ctx.exceptionHandler = ^(JSContext* c, JSValue* ex) {
        NSLog(@"[H5GG Runner] JS exception: %@", ex);
    };

    if (h5gg) {
        ctx[@"h5gg"] = h5gg;              // JSExport 自动桥接，等价原版注入
        ctx[@"__h5gg_version"] = @"11.0";
    }
    // 同时挂到 window 上：部分原版模板直接访问 window.h5gg
    ctx[@"window"][@"h5gg"] = h5gg;
}

- (NSString*)evalJS:(NSString*)code
{
    if (!self.webView || !code.length) return @"";
    return [self.webView stringByEvaluatingJavaScriptFromString:code] ?: @"";
}

#pragma mark - 关闭（重点：断开 JS 堆与 OC 的所有强引用）

- (void)close
{
    if (!self.container && !self.webView) { self.active = NO; return; }

    [self.webView stopLoading];
    self.webView.delegate = nil;

    // 1) 断开 JS → OC 的桥接引用（否则 JSContext 会一直持有 h5gg 与页面闭包）
    @try {
        if (self.ctx) {
            self.ctx[@"h5gg"] = nil;
            self.ctx[@"window"][@"h5gg"] = nil;
            self.ctx.exceptionHandler = nil;
        }
    } @catch (NSException* e) { }

    // 2) 清空页面，让 WebKit 释放 DOM / JS 堆
    [self.webView loadHTMLString:@"<!DOCTYPE html><html><body></body></html>" baseURL:nil];
    self.ctx = nil;
    _didInject = NO;

    // 3) 移除视图
    [self.container removeFromSuperview];
    self.container = nil;
    [self.webView removeFromSuperview];
    self.webView = nil;
    _titleLabel = nil;

    self.active = NO;
    self.pageTitle = nil;
}

- (void)dealloc
{
    [[NSNotificationCenter defaultCenter] removeObserver:self];
}

@end

// ---- C 入口：供 h5gg.h 里的 JSExport 调用（避免头文件循环依赖）----
static inline void H5GGRunHTML(NSString* html, NSString* title) {
    [[H5GGRunner shared] runHTML:html title:title];
}
static inline void H5GGRunURL(NSString* url, NSString* title) {
    [[H5GGRunner shared] runURL:url title:title];
}
static inline void H5GGRunJS(NSString* code, NSString* title) {
    [[H5GGRunner shared] runJavaScript:code title:title];
}

#endif /* H5GGRunner_h */
