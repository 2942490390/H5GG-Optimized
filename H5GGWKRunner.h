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
#import <JavaScriptCore/JavaScriptCore.h>

extern h5ggEngine* h5gg;
extern UIView* gNativePanel;
@class FloatMenu;
extern FloatMenu* floatH5;   // [v17.5] 旧 UIWebView，运行时隐藏，杜绝"第二层网页"叠加
#ifdef __cplusplus
extern "C" const char gH5GG_WKSHIMData[];   // INCTXT: resources/h5gg-wk-shim.js
#else
extern const char gH5GG_WKSHIMData[];
#endif

@class H5GGWKRunner;

@interface H5GGWKRunner : NSObject <WKNavigationDelegate, WKUIDelegate, WKScriptMessageHandler>

@property (nonatomic, strong) WKWebView* webView;
@property (nonatomic, strong) UIView* container;
@property (nonatomic, strong) NSArray<UIView*>* hiddenPanelSubviews;  // [v17.4] 运行时隐藏的 OC 子视图（关闭时恢复）
// [v17.5] panel 自身原始样式备份 —— 运行 HTML 时连同背景/边框一起去掉，只留纯网页一层
@property (nonatomic, strong) UIColor* savedPanelBg;
@property (nonatomic, strong) UIColor* savedPanelBorderColor;
@property (nonatomic, assign) CGFloat savedPanelBorderWidth;
@property (nonatomic, assign) BOOL savedPanelStyle;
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
- (NSString*)hexFromColor:(UIColor*)color;
- (JSContext*)engineContext;
- (id)invokeH5gg:(NSString*)api args:(NSArray*)args ok:(BOOL*)ok;
- (NSString*)jsValueLiteral:(id)val;
- (NSString*)jsonString:(id)obj;
@end

@implementation H5GGWKRunner
{
    BOOL _didInject;
    // [v17.2] 宿主进程内的真实 JSContext：把 h5ggEngine 注入进去，借助 JSExport
    // 协议自动完成「JS 短名 → OC 带参 selector / 参数类型转换 / 返回值转换」，
    // 这样 shim 里 h5gg.xxx() 与 UIWebView 原版行为一致，彻底修复"h5gg 全部失效"。
    JSContext* _engineCtx;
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

// [0.0.1 修复] 长按悬浮球 = 纯"界面切换"，绝不销毁 WebView/h5gg 环境。
// 旧实现直接调 performClose：它 removeScriptMessageHandlerForName + 清 delegate +
// loadHTML 空白页，而 ensureContainer 只在首次(!self.webView)时 add handler/shim，
// 于是"切回 OC 再运行 HTML"时 h5ggBridge 消息处理器和 UIDelegate 永久缺失 →
// h5gg 对象环境丢失（同步桥 prompt / 异步桥 postMessage 全废）。
// 现在长按只隐藏 container、保留 webView/_engineCtx/userContentController/代理，
// 再次运行时直接复用，h5gg 环境完整保留。
- (void)onShouldClose:(NSNotification*)n {
    if ([NSThread isMainThread]) [self switchBackToNative];
    else dispatch_async(dispatch_get_main_queue(), ^{ [self switchBackToNative]; });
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

#pragma mark - 容器（悬浮窗本身变成网页：铺满 panel、隐藏所有 OC UI）
// [v17.4 核心重写] 用户反复强调：运行 HTML 后「悬浮窗自动切换为 WebView 界面，
// 不要黑边、不要任何 OC 的 UI 界面；此时已经是 webview 界面；靠长按悬浮球切回」。
// 做法：
//  1) 把 gNativePanel 里所有 OC 子视图（极光/顶栏/tabBar/各页面）暂时隐藏，
//     让悬浮窗里只剩 webView —— 视觉上悬浮窗本身就是网页，没有任何 H5GG 控件。
//  2) 不再加深色 container 底、不再注入强制深色 CSS —— 那正是"浅紫主页四周黑边"的元凶。
//     网页长什么样就是什么样（含它自己的渐变背景），OC 不涂任何底色。
//  3) webView 铺满整个 panel（含圆角），opaque=NO，边界就是悬浮窗边界，无黑边。
//  4) 长按悬浮球 → close → 恢复被隐藏的 OC 子视图。
- (void)ensureContainer {
    if (![NSThread isMainThread]) return;
    UIView* host = gNativePanel;
    if (!host) return;   // 原生面板尚未创建，静默失败（不会崩）
    if (self.container && self.container.superview == host) return;

    // [v17.4] 隐藏 panel 里除 container 外的所有 OC 子视图，只留网页
    if (!self.hiddenPanelSubviews) {
        NSMutableArray* hidden = [NSMutableArray array];
        for (UIView* v in host.subviews) {
            if (v == self.container) continue;
            if (!v.hidden) { v.hidden = YES; [hidden addObject:v]; }
        }
        self.hiddenPanelSubviews = hidden;
    }

    // [v17.5 关键修复] 用户反复反馈「运行 HTML 后仍有两个层次：一层网页、一层原生 OC」。
    // 真凶：上面只隐藏了 panel 的**子视图**，却漏了 **panel 自身** 的背景色（浅色 #F2F4F8
    // 白 / 深色暗）和 0.8pt 白色边框。webView 透明后，这些空白区域透出的就是 panel 底色，
    // 视觉上就是「网页外面套了一层白色/黑色圆角框」= 第二层原生界面。
    // 修复：备份后把 panel 自身背景/边框清成透明。圆角 cornerRadius/masksToBounds 保留
    //       —— 那是悬浮窗本身的形状，不是多余的 UI 层。
    if (!self.savedPanelStyle) {
        self.savedPanelBg = host.backgroundColor;
        self.savedPanelBorderWidth = host.layer.borderWidth;
        if (host.layer.borderColor) self.savedPanelBorderColor = [UIColor colorWithCGColor:host.layer.borderColor];
        self.savedPanelStyle = YES;
    }
    host.backgroundColor = [UIColor clearColor];
    host.layer.borderWidth = 0;
    // [v17.5] 旧 UIWebView（floatH5）若仍挂载，运行时一并隐藏，避免与 WKWebView 叠成两层
    if (floatH5 && !floatH5.hidden) { floatH5.hidden = YES; }

    if (!self.container) {
        self.container = [[UIView alloc] initWithFrame:host.bounds];
        // [v17.4] 透明底：不涂深色、不涂白色，网页自身背景即为悬浮窗背景
        self.container.backgroundColor = [UIColor clearColor];
        self.container.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        self.container.clipsToBounds = YES;
    }
    self.container.frame = host.bounds;
    [host addSubview:self.container];

    if (!self.webView) {
        WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
        cfg.allowsInlineMediaPlayback = YES;
        if (@available(iOS 10.0, *)) cfg.mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;
        // 注入 shim（documentStart）—— 只注入 API 兼容层，不注入任何背景色 CSS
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
        // [v17.4] 透明底：网页自己绘制背景，OC 不再强行涂色（消除黑边/白边）
        self.webView.backgroundColor = [UIColor clearColor];
        self.webView.opaque = NO;
        self.webView.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        // [v17.5] WKWebView 的 scrollView 自带一层背景（浅色下是白色），必须一并清掉，
        // 否则网页 transparent 区域仍会透出白色 —— 这是「白边」的另一处来源。
        self.webView.scrollView.backgroundColor = [UIColor clearColor];
        self.webView.scrollView.opaque = NO;
        if (@available(iOS 11.0, *)) self.webView.scrollView.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
    }
    [self.container insertSubview:self.webView atIndex:0];
    self.webView.frame = self.container.bounds;
}

// [v17.2] UIColor → #RRGGBB（注入 CSS 用）
- (NSString*)hexFromColor:(UIColor*)color {
    if (!color) return nil;
    CGFloat r=0,g=0,b=0,a=0;
    if (![color getRed:&r green:&g blue:&b alpha:&a]) return nil;
    return [NSString stringWithFormat:@"#%02X%02X%02X",
            (unsigned)(r*255), (unsigned)(g*255), (unsigned)(b*255)];
}

- (NSString*)jsShellForCode:(NSString*)code {
    NSString* safe = code ?: @"";
    NSString* shell = [NSString stringWithFormat:
        @"<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<style>html,body{margin:0;background:#12161f;color:#E6EBF7;font:12px ui-monospace,Menlo,monospace}"
        "#o{padding:8px;white-space:pre-wrap}</style></head><body><div id='o'></div>"
        "<script>var O=document.getElementById('o');function w(s){var d=document.createElement('div');d.textContent=s;O.appendChild(d);}"
        "console.log=function(){w('› '+[].slice.call(arguments).join(' '))};console.error=function(){w('✗ '+[].slice.call(arguments).join(' '))};"
        "window.onerror=function(m){w('✗ '+m)};try{eval(%@)}catch(e){console.error(e.message)}</script></body></html>",
        [self jsLiteral:safe]];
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
    // [0.0.1] 标记网页运行态：FloatWindow 据此决定是否让触摸穿透宿主。
    // 每次新运行都复位为「穿透模式」，保证宿主游戏立即可操作（不遮挡）。
    gH5GGWKActive = YES;
    gH5GGWKPassthrough = YES;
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
    } else if ([api isEqualToString:@"pickScriptFile"]) {
        // [v17.2] 异步选文件：转给 engineCtx 里的真实 h5gg.pickScriptFile(callback, types)，
        // 回调经 __h5gg_emitFn → 页面 fnTable → 用户的 fn。
        NSDictionary* fn = args.count > 0 ? args[0] : nil;
        NSArray* types = args.count > 1 ? args[1] : @[];
        id fid = [fn isKindOfClass:NSDictionary.class] ? fn[@"__fn"] : nil;
        if (fid) {
            NSString* js = [NSString stringWithFormat:
                @"h5gg.pickScriptFile(function(p){__h5gg_emitFn(%@,p)},%@)",
                [self jsValueLiteral:fid], [self jsValueLiteral:types]];
            JSContext* ctx = [self engineContext];
            @try { [ctx evaluateScript:js]; } @catch (NSException* e) { ok = NO; }
            if (ctx.exception) { ctx.exception = nil; ok = NO; }
        }
        result = @"";
    } else {
        // 通用：把 api/args 转发给 engineCtx 里的真实 h5ggEngine（JSExport 自动映射）
        id r = [self invokeH5gg:api args:args ok:&ok];
        result = [self jsonString:r ?: @""];   // 统一 JSON 化，避免非字符串对象被当 NSString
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

// [v17.2] data 传进来已经是 JSON 文本（jsonString: 产出），直接作为 JS 参数嵌入。
- (void)respondToPage:(id)cbid ok:(BOOL)ok data:(NSString*)data {
    NSString* payload = data.length ? data : @"\"\"";
    NSString* js = [NSString stringWithFormat:@"window.__h5gg_resp(%@,%@,%@)",
        cbid, ok ? @"true" : @"false", payload];
    H5GGOnMain(^{ [self.webView evaluateJavaScript:js completionHandler:nil]; });
}

// [v17.2 核心修复] h5ggEngine 的真实方法大多带冒号参数或经 JSExportAs 起了别名
// （如 searchNumber:param2:param3:param4:），旧实现 NSSelectorFromString(@"searchNumber")
// 根本查不到 → 全部返回 error → "h5gg 对象全废"。
// 新方案：宿主进程内维护一个真实 JSContext，把 h5ggEngine 注入为 window.h5gg/gg。
// JSExport 协议自动完成别名映射、参数类型转换、返回值转换，与 UIWebView 原版一致。
- (JSContext*)engineContext {
    if (_engineCtx) return _engineCtx;
    _engineCtx = [[JSContext alloc] init];
    __weak H5GGWKRunner* weakSelf = self;
    _engineCtx.exceptionHandler = ^(JSContext* c, JSValue* ex) {
        NSLog(@"[H5GG engineCtx] JS exception: %@", ex.toString);
    };
    if (h5gg) {
        _engineCtx[@"h5gg"] = h5gg;
        _engineCtx[@"gg"] = h5gg;
    }
    // 回调类 API 在 engineCtx 内用一个 JS 函数落地，把结果经本 runner 回传页面。
    // pickScriptFile / hookLua / luaBridgeExecAsync 的 callback 参数由调用处包装。
    _engineCtx[@"__h5gg_emitFn"] = ^(double fid, id arg) {
        H5GGWKRunner* strongSelf = weakSelf;
        if (!strongSelf) return;
        NSString* js = [NSString stringWithFormat:@"window.__h5gg_fnresp(%lld,%@)",
            (long long)fid, [strongSelf jsLiteral:arg ?: @""]];
        H5GGOnMain(^{ [strongSelf.webView evaluateJavaScript:js completionHandler:nil]; });
    };
    return _engineCtx;
}

// 把 OC 返回值（数组/字典/字符串/数字）转成 JS 字面量源码，供 evaluateJavaScript 拼接。
- (NSString*)jsValueLiteral:(id)val {
    if (!val) return @"null";
    if ([val isKindOfClass:NSString.class]) return [self jsLiteral:val];
    if ([val isKindOfClass:NSNumber.class]) return [val description];
    if ([val isKindOfClass:NSArray.class] || [val isKindOfClass:NSDictionary.class]) {
        NSError* e = nil;
        NSData* d = [NSJSONSerialization dataWithJSONObject:val options:0 error:&e];
        if (d) return [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding] ?: @"null";
    }
    return [self jsLiteral:[val description] ?: @""];
}

// 在真实 JSContext 里调用 h5ggEngine 的方法并取回返回值。
// api 是 JSExport 暴露给 JS 的方法名（如 searchNumber / getValue / getResultsCount）。
// args 是 JSON 解码出的 Foundation 对象（NSString/NSNumber/NSArray/NSDictionary）。
- (id)invokeH5gg:(NSString*)api args:(NSArray*)args ok:(BOOL*)ok {
    *ok = YES;
    if (!h5gg) { *ok = NO; return nil; }
    JSContext* ctx = [self engineContext];
    if (!ctx) { *ok = NO; return nil; }
    // 确保引擎始终注入（h5gg 可能在 runner 创建后才就绪）
    ctx[@"h5gg"] = h5gg; ctx[@"gg"] = h5gg;

    // 把回调占位对象 {__fn: id} 转成 engineCtx 内可调用的 JS 函数：
    // function(x){ __h5gg_emitFn(id, x) }
    NSMutableArray* jsArgs = [NSMutableArray array];
    for (id a in (args ?: @[])) {
        if ([a isKindOfClass:NSDictionary.class] && [a objectForKey:@"__fn"]) {
            id fid = [a objectForKey:@"__fn"];
            NSString* fn = [NSString stringWithFormat:
                @"(function(x){try{__h5gg_emitFn(%@,x)}catch(e){}})",
                [self jsValueLiteral:fid]];
            [jsArgs addObject:fn];
        } else {
            [jsArgs addObject:[self jsValueLiteral:a]];
        }
    }
    NSString* argStr = [jsArgs componentsJoinedByString:@","];
    NSString* expr = [NSString stringWithFormat:@"h5gg.%@(%@)", api ?: @"", argStr];

    JSValue* ret = nil;
    @try {
        ret = [ctx evaluateScript:expr];
    } @catch (NSException* e) {
        *ok = NO; return nil;
    }
    if (ctx.exception) { ctx.exception = nil; *ok = NO; return nil; }
    if (!ret || ret.isUndefined || ret.isNull) return @"";
    // JSValue → Foundation（JSExport 已把 OC 返回值转成合适的 JS 类型，这里再转回）
    id obj = [ret toObject];
    return obj ?: @"";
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
        // [v17.2] 全部统一走 engineCtx 里的真实 h5ggEngine：
        // closeRunner/openURL/openHTML/openJS 在 h5ggEngine 里的实现本身就会调本 runner，
        // 行为与 UIWebView 原版一致，无需在此特殊分支（特殊分支反而会造成逻辑不一致）。
        id result = [self invokeH5gg:api args:args ok:&ok];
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
    // [v17.4] 不再注入任何背景色 CSS。用户要求悬浮窗就是网页本身，
    // 浅紫渐变等网页自带背景必须原样显示；OC 强行涂色正是"黑边"根源。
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

// [0.0.1 核心] 恢复 OC 界面（面板子视图 + panel 自身样式）。长按切换与关闭共用。
- (void)restoreNativePanel {
    // [v17.4] 恢复运行时隐藏的 OC 子视图（顶栏/tabBar/页面/极光）
    for (UIView* v in self.hiddenPanelSubviews) v.hidden = NO;
    self.hiddenPanelSubviews = nil;
    // [v17.5] 恢复 panel 自身背景/边框（运行 HTML 时被清成透明）
    UIView* host = gNativePanel;
    if (host && self.savedPanelStyle) {
        host.backgroundColor = self.savedPanelBg;
        host.layer.borderWidth = self.savedPanelBorderWidth;
        host.layer.borderColor = self.savedPanelBorderColor ? self.savedPanelBorderColor.CGColor : nil;
        self.savedPanelBg = nil;
        self.savedPanelBorderColor = nil;
        self.savedPanelStyle = NO;
    }
}

// [0.0.1 修复] 长按悬浮球 = 纯界面切换：隐藏网页容器、恢复 OC 界面，
// 但【完整保留】webView / _engineCtx / h5ggBridge 消息处理器 / 全部代理 / 已加载页面。
// 这样再次运行 HTML 时 ensureContainer 直接复用，h5gg 对象环境不丢失。
- (void)switchBackToNative {
    if (![NSThread isMainThread] || self.closing) return;
    self.closing = YES;
    // 仅把容器从视图层级摘下 —— webView 及其 JS 环境仍然存活（strong 引用）
    [self.container removeFromSuperview];
    [self restoreNativePanel];
    // [0.0.1] 退出网页运行态：恢复宿主触摸（FloatWindow 不再做网页穿透判断）
    gH5GGWKActive = NO;
    gH5GGWKPassthrough = YES;
    // 注意：不清 delegate、不 removeScriptMessageHandler、不 loadHTML 空白页
    self.closing = NO;
}

// 真正的关闭（仅网页内 h5gg.close() 主动调用）：清空页面内容释放内存，
// 但【保留】消息处理器 / 代理 / engineCtx —— 这些是 h5gg 环境的根基，任何关闭路径都不能移除。
- (void)performClose {
    if (![NSThread isMainThread] || self.closing) return;
    self.closing = YES;
    [self.webView stopLoading];
    // [0.0.1 修复] 移除以下三行：removeScriptMessageHandler / UIDelegate=nil / navigationDelegate=nil
    // 它们会导致再次运行时 h5gg 对象环境永久丢失。
    [self.webView loadHTMLString:@"<html><body></body></html>" baseURL:nil];
    [self.container removeFromSuperview];
    [self restoreNativePanel];
    // [0.0.1] 退出网页运行态
    gH5GGWKActive = NO;
    gH5GGWKPassthrough = YES;
    // 不恢复/隐藏悬浮球 —— 本来就一直可见
    self.closing = NO;
}

- (void)dealloc { [[NSNotificationCenter defaultCenter] removeObserver:self]; }

@end

#endif /* H5GGWKRunner_h */
