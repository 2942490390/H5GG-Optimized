//
//  H5GGWKRunner.h — v17 WKWebView 页面运行器
//
//  为什么从 UIWebView 换成 WKWebView（见交付报告）：
//   UIWebView 的 JS 跑在 WebThread，JS 调 alert/confirm/prompt 或 h5gg API 时
//   会直接在 WebThread 上操作 UIKit → 点不动 / 卡死 / 崩溃。原项目把 h5gg_alert
//   绑到系统原生 UIAlertController，在 WebThread present 又被悬浮 window 遮挡。
//   WKWebView 的 JS 跑在独立 ContentProcess，全部交互经 WKScriptMessageHandler /
//   WKUIDelegate 异步回到主线程，原生再统一用 H5GGAlert 弹窗，彻底消除 WebThread
//   改 UI 导致的"点不动/崩溃"。
//
//  界面策略（关键）：不再全屏覆盖 + 隐藏悬浮球。而是在悬浮面板 gNativePanel 内
//  以子视图显示 WKWebView，占满面板内容区。宿主游戏可见可点、悬浮球始终可见，
//  长按悬浮球即可切回（FloatButton 发 H5GGRunnerShouldClose 通知）。
//
#ifndef H5GGWKRunner_h
#define H5GGWKRunner_h

#import <UIKit/UIKit.h>
#import <WebKit/WebKit.h>

extern h5ggEngine* h5gg;
extern UIView* gNativePanel;
#ifdef __cplusplus
extern "C" const char gH5GG_WKSHIMData[];   // INCTXT: resources/h5gg-wk-shim.js
#else
extern const char gH5GG_WKSHIMData[];
#endif

@class H5GGWKRunner;

@interface H5GGWKRunner : NSObject <WKNavigationDelegate, WKUIDelegate, WKScriptMessageHandler>

@property (nonatomic, strong) WKWebView* webView;
@property (nonatomic, strong) UIView* container;
@property (nonatomic, strong) UIButton* backBtn;
@property (nonatomic, assign, readonly, getter=isActive) BOOL active;
@property (nonatomic, copy) NSString* pendingJS;
@property (nonatomic, assign) BOOL closing;

+ (instancetype)shared;
- (void)runHTML:(NSString*)html title:(NSString*)title;
- (void)runURL:(NSString*)url title:(NSString*)title;
- (void)runJavaScript:(NSString*)code title:(NSString*)title;
- (void)close;
- (NSString*)evalJS:(NSString*)code;
@end

@implementation H5GGWKRunner
{
    BOOL _didInject;
}

+ (instancetype)shared {
    static H5GGWKRunner* s = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ s = [[H5GGWKRunner alloc] init]; });
    return s;
}

- (instancetype)init {
    if (self = [super init]) {
        [[NSNotificationCenter defaultCenter] addObserver:self
            selector:@selector(onShouldClose:) name:@"H5GGRunnerShouldClose" object:nil];
    }
    return self;
}

- (void)onShouldClose:(NSNotification*)n {
    if ([NSThread isMainThread]) [self performClose];
    else dispatch_async(dispatch_get_main_queue(), ^{ [self performClose]; });
}

- (BOOL)isActive { return self.container && self.container.superview; }

#pragma mark - 主线程 marshal
- (void)runHTML:(NSString*)html title:(NSString*)title {
    NSString* h = [html isKindOfClass:NSString.class] ? [html copy] : @"";
    NSString* t = [title isKindOfClass:NSString.class] ? [title copy] : @"HTML";
    H5GGOnMain(^{ [self _run:h type:0 title:t]; });
}
- (void)runURL:(NSString*)url title:(NSString*)title {
    NSString* u = [url isKindOfClass:NSString.class] ? [url copy] : @"";
    NSString* t = [title isKindOfClass:NSString.class] ? [title copy] : u;
    H5GGOnMain(^{ [self _run:u type:1 title:t]; });
}
- (void)runJavaScript:(NSString*)code title:(NSString*)title {
    NSString* c = [code isKindOfClass:NSString.class] ? [code copy] : @"";
    NSString* t = [title isKindOfClass:NSString.class] ? [title copy] : @"JS";
    H5GGOnMain(^{ [self _run:c type:2 title:t]; });
}

#pragma mark - 容器（在悬浮面板内，不全屏、不隐藏悬浮球）
- (void)ensureContainer {
    if (![NSThread isMainThread]) return;
    UIView* host = gNativePanel;
    if (!host) return;   // 原生面板尚未创建，静默失败（不会崩）
    if (self.container && self.container.superview == host) return;

    if (!self.container) {
        self.container = [[UIView alloc] initWithFrame:host.bounds];
        self.container.backgroundColor = [H5GGTheme bg];
        self.container.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        self.container.clipsToBounds = YES;

        // 顶部返回条（长按悬浮球也可切回）
        UIButton* back = H5GGBtn(@"‹ 返回 H5GG", [H5GGTheme card2], 24);
        [back addTarget:self action:@selector(close) forControlEvents:UIControlEventTouchUpInside];
        self.backBtn = back;
        [self.container addSubview:back];
    }
    self.container.frame = host.bounds;
    [host addSubview:self.container];

    if (!self.webView) {
        WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
        cfg.allowsInlineMediaPlayback = YES;
        if (@available(iOS 10.0, *)) cfg.mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;
        // 注入 shim（documentStart）
        WKUserContentController* ucc = [[WKUserContentController alloc] init];
        [ucc addScriptMessageHandler:self name:@"h5ggBridge"];
        const char* shim = gH5GG_WKSHIMData ? gH5GG_WKSHIMData : "";
        NSString* shimSrc = [NSString stringWithUTF8String:shim] ?: @"";
        WKUserScript* us = [[WKUserScript alloc] initWithSource:shimSrc
            injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:NO];
        [ucc addUserScript:us];
        cfg.userContentController = ucc;

        self.webView = [[WKWebView alloc] initWithFrame:CGRectZero configuration:cfg];
        self.webView.navigationDelegate = self;
        self.webView.UIDelegate = self;
        self.webView.backgroundColor = [H5GGTheme bg];
        self.webView.opaque = YES;
        self.webView.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        if (@available(iOS 11.0, *)) self.webView.scrollView.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
    }
    [self.container insertSubview:self.webView atIndex:0];
    self.webView.frame = self.container.bounds;
    self.backBtn.frame = CGRectMake(6, 4, 110, 24);
    // 不隐藏悬浮球、不新增全屏 window —— 宿主游戏始终可见可点
}

- (NSString*)jsShellForCode:(NSString*)code {
    NSString* safe = code ?: @"";
    NSString* shell = [NSString stringWithFormat:
        @"<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<style>html,body{margin:0;background:transparent;color:%@;font:12px ui-monospace,Menlo,monospace}"
        "#o{padding:8px;white-space:pre-wrap}</style></head><body><div id='o'></div>"
        "<script>var O=document.getElementById('o');function w(s){var d=document.createElement('div');d.textContent=s;O.appendChild(d);}"
        "console.log=function(){w('› '+[].slice.call(arguments).join(' '))};console.error=function(){w('✗ '+[].slice.call(arguments).join(' '))};"
        "window.onerror=function(m){w('✗ '+m)};try{eval(%@)}catch(e){console.error(e.message)}</script></body></html>",
        [H5GGTheme isDark] ? @"#e6ebf7" : @"#1c2230", [self jsLiteral:safe]];
    return shell;   // 用 html 字符串承载，下面 _run 走 type=0
}

// [v17.1 崩溃修复] 参数改为 id：调用方可能传入 NSInvocation 返回的任意对象，
// 旧实现按 NSString 处理（length/characterAtIndex:）会对非字符串对象崩溃。
- (NSString*)jsLiteral:(id)val {
    NSString* s = nil;
    if ([val isKindOfClass:NSString.class]) s = (NSString*)val;
    else @try { s = [val description]; } @catch (NSException* ex) { s = nil; }
    if (!s) s = @"";
    NSMutableString* m = [NSMutableString stringWithString:@"\""];
    for (NSUInteger i = 0; i < s.length; i++) {
        unichar c = [s characterAtIndex:i];
        if (c == '"' || c == '\\') [m appendFormat:@"\\%C", c];
        else if (c == '\n') [m appendString:@"\\n"];
        else if (c == '\r') [m appendString:@"\\r"];
        else [m appendFormat:@"%C", c];
    }
    [m appendString:@"\""];
    return m;
}

- (void)_run:(NSString*)payload type:(int)type title:(NSString*)title {
    if (![NSThread isMainThread]) return;
    [self ensureContainer];
    if (!self.webView) return;
    self.closing = NO;
    _didInject = NO;
    if (type == 1) {
        NSURL* u = [NSURL URLWithString:payload];
        if (!u || !u.scheme.length) { H5GGAlert(@"地址无效"); [self close]; return; }
        [self.webView loadRequest:[NSURLRequest requestWithURL:u]];
    } else if (type == 2) {
        NSString* html = [self jsShellForCode:payload];
        [self.webView loadHTMLString:html baseURL:[NSURL fileURLWithPath:NSHomeDirectory()]];
    } else {
        [self.webView loadHTMLString:payload baseURL:[NSURL fileURLWithPath:NSHomeDirectory()]];
    }
}

#pragma mark - WKScriptMessageHandler（异步 API）
- (void)userContentController:(WKUserContentController*)ucc didReceiveScriptMessage:(WKScriptMessage*)message {
    if (![message.name isEqualToString:@"h5ggBridge"]) return;
    NSDictionary* body = [message.body isKindOfClass:NSDictionary.class] ? message.body : @{};
    NSString* api = body[@"api"] ?: @"";
    NSArray* args = [body[@"args"] isKindOfClass:NSArray.class] ? body[@"args"] : @[];
    id cbid = body[@"cbid"];
    NSString* result = nil;
    BOOL ok = YES;

    if ([api isEqualToString:@"promptAsync"]) {
        // 异步输入：主线程弹 H5GGAlert，回调写入页面函数表
        NSString* msg = args.count > 0 ? args[0] : @"输入";
        NSString* def = args.count > 1 ? args[1] : @"";
        NSDictionary* fn = args.count > 2 ? args[2] : nil;
        H5GGOnMain(^{
            [H5GGAlert prompt:msg title:@"输入" defaultText:def completion:^(NSString* text) {
                [self callPageFunction:fn withArg:text ?: @""];
            }];
        });
        return;
    } else if ([api isEqualToString:@"setButtonAction"] || [api isEqualToString:@"setLayoutAction"]) {
        result = @"";
    } else if ([api isEqualToString:@"closeRunner"]) {
        H5GGOnMain(^{ [self close]; });
        result = @"";
    } else {
        // 通用：把 api/args 转发给 h5gg 的同步方法（尽力而为）
        result = [self invokeH5gg:api args:args ok:&ok] ?: @"";
    }
    if (cbid) [self respondToPage:cbid ok:ok data:result];
}

- (void)callPageFunction:(NSDictionary*)fn withArg:(NSString*)arg {
    if (![fn isKindOfClass:NSDictionary.class]) return;
    id fid = fn[@"__fn"];
    if (!fid) return;
    NSString* js = [NSString stringWithFormat:@"window.__h5gg_fnresp(%@,%@)", fid, [self jsLiteral:arg]];
    H5GGOnMain(^{ [self.webView evaluateJavaScript:js completionHandler:nil]; });
}

- (void)respondToPage:(id)cbid ok:(BOOL)ok data:(NSString*)data {
    NSString* js = [NSString stringWithFormat:@"window.__h5gg_resp(%@,%@,%@)",
        cbid, ok ? @"true" : @"false", [self jsLiteral:data ?: @""]];
    H5GGOnMain(^{ [self.webView evaluateJavaScript:js completionHandler:nil]; });
}

// 用 NSInvocation 调 h5gg 的同名同步方法（参数均为 id/NSString，返回 id）
- (id)invokeH5gg:(NSString*)api args:(NSArray*)args ok:(BOOL*)ok {
    *ok = YES;
    if (!h5gg) { *ok = NO; return nil; }
    SEL sel = NSSelectorFromString(api);
    if (![h5gg respondsToSelector:sel]) { *ok = NO; return nil; }
    NSMethodSignature* sig = [h5gg methodSignatureForSelector:sel];
    if (!sig) { *ok = NO; return nil; }
    NSInvocation* inv = [NSInvocation invocationWithMethodSignature:sig];
    [inv setSelector:sel];
    [inv setTarget:h5gg];
    NSUInteger n = sig.numberOfArguments - 2;
    for (NSUInteger i = 0; i < args.count && i < n; i++) {
        id a = args[i];
        if (![a isKindOfClass:NSObject.class]) a = [a description] ?: @"";
        [inv setArgument:&a atIndex:(NSInteger)(i + 2)];
    }
    @try { [inv invoke]; } @catch (NSException* e) { *ok = NO; return nil; }
    const char* ret = sig.methodReturnType;
    if (ret[0] == 'v') return @"";
    if (ret[0] == '@') {
        __unsafe_unretained id r = nil; [inv getReturnValue:&r]; return r;
    }
    if (ret[0] == 'B' || ret[0] == 'c') { BOOL b = NO; [inv getReturnValue:&b]; return b ? @YES : @NO; }
    if (ret[0] == 'i' || ret[0] == 'l' || ret[0] == 'q' || ret[0] == 'I' || ret[0] == 'L' || ret[0] == 'Q') {
        long long v = 0; [inv getReturnValue:&v]; return @(v);
    }
    if (ret[0] == 'd' || ret[0] == 'f') { double v = 0; [inv getReturnValue:&v]; return @(v); }
    return @"";
}

#pragma mark - WKUIDelegate：alert/confirm/prompt 主线程安全（根治"点不动"）
- (void)webView:(WKWebView*)webView runJavaScriptAlertPanelWithMessage:(NSString*)message
    initiatedByFrame:(WKFrameInfo*)frame completionHandler:(void (^)(void))completionHandler {
    H5GGOnMain(^{ H5GGAlert(message ?: @""); if (completionHandler) completionHandler(); });
}
- (void)webView:(WKWebView*)webView runJavaScriptConfirmPanelWithMessage:(NSString*)message
    initiatedByFrame:(WKFrameInfo*)frame completionHandler:(void (^)(BOOL))completionHandler {
    H5GGOnMain(^{
        [H5GGAlert confirm:message ?: @"" title:@"确认" completion:^(BOOL ok){ if (completionHandler) completionHandler(ok); }];
    });
}
- (void)webView:(WKWebView*)webView runJavaScriptTextInputPanelWithPrompt:(NSString*)prompt
    defaultText:(NSString*)defaultText initiatedByFrame:(WKFrameInfo*)frame
    completionHandler:(void (^)(NSString*))completionHandler {
    // 同步桥：__h5gg_sync__ 前缀的 prompt 走 h5gg 引擎调用，不弹 UI
    NSString* prefix = @"__h5gg_sync__";
    if ([prompt hasPrefix:prefix]) {
        NSString* payload = [prompt substringFromIndex:prefix.length];
        NSDictionary* req = nil;
        @try { req = [NSJSONSerialization JSONObjectWithData:[payload dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil]; } @catch (NSException* e) {}
        NSString* api = req[@"api"] ?: @"";
        NSArray* args = [req[@"args"] isKindOfClass:NSArray.class] ? req[@"args"] : @[];
        BOOL ok = YES;
        id result = nil;
        if ([api isEqualToString:@"closeRunner"]) { H5GGOnMain(^{ [self close]; }); result = @""; }
        else if ([api isEqualToString:@"openURL"]) {
            NSString* u = args.count ? args[0] : @"";
            H5GGOnMain(^{ [self runURL:u title:u]; });
            result = @"";
        } else {
            result = [self invokeH5gg:api args:args ok:&ok];
        }
        NSString* dataStr = [self jsonString:result ?: @""];
        NSDictionary* resp = @{ @"ok": @(ok), @"data": dataStr };
        NSString* json = [self jsonString:resp];
        if (completionHandler) completionHandler(json);
        return;
    }
    // 普通 prompt：主线程弹 H5GGAlert
    H5GGOnMain(^{
        [H5GGAlert prompt:prompt title:@"输入" defaultText:defaultText completion:^(NSString* text){
            if (completionHandler) completionHandler(text ?: @"");
        }];
    });
}

// [v17.1 崩溃修复] 旧实现直接把任意 id 丢给 dataWithJSONObject:，
// 而 NSInvocation 转发 h5gg 方法时返回值可能是自定义对象/非 Foundation 顶层类型，
// NSJSONSerialization 会直接抛 `Invalid top-level type in JSON write` 异常。
// 修复：先用 isValidJSONObject 判定，非法/异常一律退化为字符串字面量。
- (NSString*)jsonString:(id)obj {
    if (!obj) return @"null";
    // 只接受 JSON 合法顶层类型（NSString/NSNumber/NSArray/NSDictionary/NSNull）
    if ([obj isKindOfClass:NSString.class] ||
        [obj isKindOfClass:NSNumber.class] ||
        [obj isKindOfClass:NSArray.class] ||
        [obj isKindOfClass:NSDictionary.class] ||
        [obj isKindOfClass:NSNull.class]) {
        NSError* e = nil;
        NSData* d = nil;
        @try {
            d = [NSJSONSerialization dataWithJSONObject:obj options:0 error:&e];
        } @catch (NSException* ex) {
            d = nil;
        }
        if (d) {
            NSString* s = [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding];
            if (s) return s;
        }
    }
    // 非 JSON 类型 / 序列化失败：安全退化为字符串字面量
    NSString* desc = nil;
    @try { desc = [obj description]; } @catch (NSException* ex) { desc = nil; }
    return [self jsLiteral:desc ?: @""];
}

#pragma mark - WKNavigationDelegate
- (void)webView:(WKWebView*)webView didFinishNavigation:(WKNavigation*)navigation {
    // shim 在 documentStart 已注入，这里只做兜底桥接检查
}

#pragma mark - 执行 / 关闭
- (NSString*)evalJS:(NSString*)code {
    if (![NSThread isMainThread] || !self.webView || self.closing) return @"";
    __block NSString* out = @"";
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    [self.webView evaluateJavaScript:code completionHandler:^(id r, NSError* e){
        out = r ? [r description] : @""; dispatch_semaphore_signal(sem);
    }];
    dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.0 * NSEC_PER_SEC)));
    return out;
}

- (void)close { H5GGOnMain(^{ [self performClose]; }); }

- (void)performClose {
    if (![NSThread isMainThread] || self.closing) return;
    self.closing = YES;
    [self.webView stopLoading];
    self.webView.UIDelegate = nil;
    self.webView.navigationDelegate = nil;
    [self.webView.configuration.userContentController removeScriptMessageHandlerForName:@"h5ggBridge"];
    [self.webView loadHTMLString:@"<html><body></body></html>" baseURL:nil];
    [self.container removeFromSuperview];
    // 不恢复/隐藏悬浮球 —— 本来就一直可见
    self.closing = NO;
}

- (void)dealloc { [[NSNotificationCenter defaultCenter] removeObserver:self]; }

@end

#endif /* H5GGWKRunner_h */
