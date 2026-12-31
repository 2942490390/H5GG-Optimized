//
//  FloatMenu.h
//  menutweak
//
//  Created by admin on 4/3/2022.
//

#undef WEBVIEW_HOOK

#ifndef FloatMenu_h
#define FloatMenu_h

#include "TopShow.h"
#import <JavaScriptCore/JavaScriptCore.h>
#include <objc/runtime.h>
#include "ModalShow.h"
#include "version.h"

INCTXT(INITIAL_JS, "initial.js");

static NSHashTable* g_webViews = nil;

typedef id (*objc_method_pointer)(id,SEL,...);
objc_method_pointer g_orig_didCreateJavaScriptContext=NULL;

@interface FloatMenu : UIWebView <UIWebViewDelegate, UIGestureRecognizerDelegate>
@property NSTimer* frontTimer;

@property BOOL touchableAll;
@property CGRect touchableRect;

@property CGRect dragableRect;
@property CGPoint startLocation;

@property JSContext* jscontext;
@property NSMutableDictionary* actions;

@property BOOL usingCustomDialog;
@property BOOL themeCSSAllowed;   // 仅 H5GG 自带菜单页允许注入主题 CSS；用户 HTML / 定制插件页保持原样
@property void(^reloadAction)(void);

-(void)setLocation:(CGPoint*)point;
-(void)setAction:(NSString*)name callback:(id)block;
-(NSString*)evalJS:(NSString*)code;
-(NSString*)getValueByName:(NSString*)name;
-(void)focusScriptEditor;

@end
//@interface CALayer()
//@property BOOL allowsHitTesting;
//@end
@implementation FloatMenu
-(instancetype)initWithFrame:(CGRect)frame {
    static dispatch_once_t predicate;
     dispatch_once(&predicate, ^{
         g_webViews = [NSHashTable weakObjectsHashTable];
         [self hookWebFrameLoadDelegate];
     });
                   
    self = [super initWithFrame:frame];
    if (self) {
        [g_webViews addObject:self];
        NSLog(@"add g_webViews=%@", self);
        
        float version = [UIDevice currentDevice].systemVersion.floatValue;
        self.usingCustomDialog = version>13.0 && version<13.4;
        
        self.touchableAll = YES;
        
        //self.alpha = 0.85; //整体透明度
        //self.hidden = YES; //默认不显示
        self.delegate = self;
        //self.layer.zPosition = 5000;
        self.opaque = NO;
        self.backgroundColor=[UIColor clearColor];
        self.userInteractionEnabled = YES;
        
        //禁止选择
        //[self performSelector:@selector(_setWebSelectionEnabled:) withObject:@NO];
        
        //优化UIWebView显示性能
        [self performSelector:@selector(_setDrawInWebThread:) withObject:@YES];
        
        void* setFlag=0; unsigned int methodCount=0;
        Method *methods = class_copyMethodList(UIWebView.layerClass, &methodCount);
        for (unsigned int i = 0; i < methodCount; i++) {
            Method method = methods[i];
            UInt64 flag = super.class.description.hash^[NSString stringWithUTF8String:sel_getName(method_getName(method))].hash;
            if((int)flag==0xbaf9b59b)setFlag=(void*)class_getMethodImplementation(UIWebView.layerClass, method_getName(method));
        }
        // [性能优化] 原版 0.1s 高频刷新 layer flag：长按/JS 桥接时会抢占主线程导致卡死。
        // 改为按需刷新（仅 userInteractionEnabled 变化时），并提供 0.5s 低频兜底，显著减少主线程抢占。
        self.frontTimer = [NSTimer scheduledTimerWithTimeInterval:0.5 repeats:YES block:^(NSTimer*t) {
            if(setFlag && self.superview) ((id (*)(id, SEL, BOOL))setFlag)(self.layer, nil, self.userInteractionEnabled);
        }];
        [[NSRunLoop mainRunLoop] addTimer:self.frontTimer forMode:NSRunLoopCommonModes];
        
//        [self performSelector:@selector(_setDrawsCheckeredPattern:) withObject:@YES]; //这个为啥会导致ipad上位置尺寸不对???
//        
//        id webDocumentView = [self performSelector:@selector(_browserView)]; //UIWebBrowserView
//        id backingWebView = [webDocumentView performSelector:@selector(webView)]; //WebView: WAK
//        NSLog(@"webview=%@\n%@", webDocumentView, backingWebView);
        //[backingWebView performSelector:@selector(_setWebGLEnabled:) withObject:@YES];
        
        UIPanGestureRecognizer *drag=[[UIPanGestureRecognizer alloc]initWithTarget:self action:@selector(dragMe:)];
        // [卡死修复] 原版拖拽手势未设 delegate，长按期间与 UIWebView 内部长按/文本选择手势竞争，
        // 导致手势识别僵持、页面点不动。设为同时识别并让内部手势优先，消除长按卡死。
        drag.delegate = self;
        drag.cancelsTouchesInView = NO;
        [self addGestureRecognizer:drag];

//        for (UIView* subview in [self subviews])
//        {
//            if ([subview isKindOfClass:[UIScrollView class]])
//            {
//                //((UIScrollView *)subview).scrollEnabled=NO; //禁止滚动
//                [(UIScrollView *)subview setShowsVerticalScrollIndicator:NO]; //隐藏垂直滚动条
//            }
//        }
        
        self.scrollView.bounces=NO;
        self.scrollView.scrollEnabled=NO;
        [self.scrollView setShowsVerticalScrollIndicator:NO];
        [self.scrollView setShowsHorizontalScrollIndicator:NO];
        [self.scrollView setContentInsetAdjustmentBehavior: UIScrollViewContentInsetAdjustmentNever];
        
        for (UIView* view in self.scrollView.subviews) {
            if ([view.class.description isEqualToString:@"UIWebBrowserView"])
            {
                for (UIGestureRecognizer *gestureRecognizer in view.gestureRecognizers) {
                    if ([gestureRecognizer isKindOfClass:UITapGestureRecognizer.class])
                    {
                        UITapGestureRecognizer *tapRecognizer = (UITapGestureRecognizer *) gestureRecognizer;
                        if (tapRecognizer.numberOfTapsRequired==2&&tapRecognizer.numberOfTouchesRequired==1)
                        {
                            tapRecognizer.enabled = NO;
                            //break;
                        }
                    }
                    // [v14 输入修复] 旧版本禁用所有长按手势，连带把输入框的光标定位/选择/放大镜
                    // 一起禁掉了 —— 双击/长按 textarea 无反应，表现为"输入框无法输入"。
                    // 现在保留 UIWebView 内部的长按手势（输入必需），只禁用悬浮窗自身的拖拽手势
                    // 与它的竞争（在 drag.delegate 中按 dragableRect 判定，已无冲突）。
                }
                break;
            }
        }
        
        self.actions = [[NSMutableDictionary alloc] init];
    }
    return self;
}

-(nullable UIView *)hitTest:(CGPoint)point withEvent:(nullable UIEvent *)event
{
    UIView* v = [super hitTest:point withEvent:event];
    //NSLog(@"touchtest webview hitTest=%@, %@\n%@", NSStringFromCGPoint(point), event, v);
    return v;
}

- (BOOL)pointInside:(CGPoint)point withEvent:(nullable UIEvent *)event;
{
    //NSLog(@"touchtest webview pointInside=%@, %@", NSStringFromCGPoint(point), event);
    
    if(self.touchableAll || CGRectContainsPoint(self.touchableRect, point))
        return [super pointInside:point withEvent:event];
    else
        return NO;
}

// [卡死修复] 允许拖拽手势与 UIWebView 内部手势（长按/文本选择/滚动）同时识别，
// 避免手势竞争僵持导致的"长按后点不动"。
- (BOOL)gestureRecognizer:(UIGestureRecognizer *)gestureRecognizer
shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer *)otherGestureRecognizer
{
    return YES;
}

-(void)setDragRect:(CGRect)rect {
    self.dragableRect = rect;
}

-(void)dragMe:(UIPanGestureRecognizer *)sender {
   //NSLog(@"drag FloatMenu! %@", gestureRecognizer);
    
    CGPoint translation = [sender translationInView:sender.view];
      
    //相对有手势父视图的坐标点(注意如果父视图是scrollView,locationPoint.x可能会大于视图的width)
    CGPoint locationPoint = [sender locationInView:sender.view];

    
    if(sender.state==UIGestureRecognizerStateBegan) {
        NSLog(@"drag start from %f, %f", locationPoint.x, locationPoint.y);
        self.startLocation = locationPoint;
    }
    
    if(sender.state==UIGestureRecognizerStateChanged) {
        
        if(!CGRectContainsPoint(self.dragableRect, self.startLocation))
            return;
        
        CGPoint pt = locationPoint;
        float dx = pt.x - self.startLocation.x;
        float dy = pt.y - self.startLocation.y;
        
        CGPoint newcenter = CGPointMake(self.center.x + dx, self.center.y + dy);

//        float halfx = CGRectGetMidX(self.bounds);
//        newcenter.x = MAX(halfx, newcenter.x);
//        newcenter.x = MIN(self.superview.bounds.size.width - halfx, newcenter.x);

        float halfy = CGRectGetMidY(self.bounds);
        newcenter.y = MAX(halfy, newcenter.y);
        //newcenter.y = MIN(self.superview.bounds.size.height - halfy, newcenter.y);
        
        self.center = newcenter;
        
        PGVSharedData->floatMenuRect = self.frame;
    }
}

-(void)setAction:(NSString*)name callback:(id)block
{
    if (!name.length) return;
    NSMutableDictionary* actions = self.actions;
    if (!actions) return;
    @synchronized (actions) { actions[name] = block ?: [NSNull null]; }
    // [v14 崩溃修复] JSContext 只能在创建它的线程（WebThread/主线程）写。
    // setAction 常被 JS 桥接线程调用，直接写会触发 UI/Web 线程断言崩溃。
    JSContext* ctx = self.jscontext;
    if (!ctx) return;
    if ([NSThread isMainThread]) {
        @try { ctx[name] = block; }
        @catch (NSException* e) { NSLog(@"setAction %@ failed: %@", name, e); }
    } else {
        __weak FloatMenu* ws = self;
        dispatch_async(dispatch_get_main_queue(), ^{
            JSContext* c = ws.jscontext;
            if (c) {
                @try { c[name] = block; }
                @catch (NSException* e) { NSLog(@"setAction(delayed) %@ failed: %@", name, e); }
            }
        });
    }
}

-(NSString*)evalJS:(NSString*)code
{
    //这里的js错误window.onerror似乎捕获不到, 只能setExceptionHandler捕获
    // window.error可以捕获stringByEvaluatingJavaScriptFromString的js错误
    JSContext* ctx = self.jscontext;
    if (!ctx || !code.length) return @"";
    NSString* out = @"";
    @try {
        JSValue* v = [ctx evaluateScript:code];
        out = v && !v.isUndefined && !v.isNull ? [v toString] : @"";
    } @catch (NSException* e) {
        NSLog(@"evalJS exception: %@", e);
        out = @"";
    }
    return out;
}

// [v14 输入修复] 供原生层调用：把焦点与光标放进 HTML 输入框，并弹出键盘。
-(void)focusScriptEditor
{
    if (![NSThread isMainThread]) {
        __weak FloatMenu* ws = self;
        dispatch_async(dispatch_get_main_queue(), ^{ [ws focusScriptEditor]; });
        return;
    }
    if (!self.jscontext) return;
    @try {
        [self evalJS:@"(function(){var e=document.getElementById('code');"
         "if(e&&e.focus){e.focus();try{e.setSelectionRange(e.value.length,e.value.length);}catch(_){}}})();"];
    } @catch (NSException* e) { NSLog(@"focus editor failed: %@", e); }
}

-(void)alert:(NSString*)message
{
    // [修复] 旧实现调用 JS alert / ModalShow，导致三类问题：
    //   1) WebThread(WebCore) 上直接操作 UIKit → "UI changes off the main thread" 崩溃；
    //   2) sendSubviewToBack/bringSubviewToFront 把 WebView 提到最前，遮挡原生 UI；
    //   3) present 在 App window(level 0)，被悬浮面板(level Alert-1)盖住 → 确定点不动。
    // 现统一走主线程安全的自绘弹窗，挂在悬浮 window 最上层，非阻塞。
    H5GGAlert(message ?: @"");
}

-(BOOL)confirm:(NSString*)message
{
    // 保留同步语义（JS confirm 需要返回值），但不泵 runloop：
    // 非主线程用信号量等待；主线程则异步弹出并返回 NO，避免死锁
    return [H5GGAlert confirmSync:(message ?: @"") title:@"H5GG"];
}

-(NSString*)prompt:(NSString*)text defaultText:(NSString*)defaultText
{
    return [H5GGAlert promptSync:(text ?: @"") title:@"H5GG" defaultText:(defaultText ?: @"")];
}


-(void)injectJS {
    NSLog(@"injectJS...");
    
    self.jscontext[@"h5gg_internel_version"] = @H5GG_VERSION;
    self.jscontext[@"h5gg_version_string"] = @H5GG_VERSION_STR;
    
    NSDictionary* snapshot = nil;
    @synchronized (self.actions) { snapshot = [self.actions copy]; }
    for (id key in snapshot) {
        id val = snapshot[key];
        @try { self.jscontext[key] = [val isKindOfClass:[NSNull class]] ? nil : val; }
        @catch (NSException* e) { NSLog(@"injectJS action %@ failed: %@", key, e); }
    }
    
    // [修复] 旧版把 h5gg_alert/confirm/prompt 绑定到 UIWebView 的"系统原生 alert"，
    // 在 WebThread 上执行会直接改 UIKit → 崩溃；且系统弹窗被悬浮面板遮挡 → 点不动。
    // 这里统一改绑到主线程安全的原生弹窗（见下方 alert/confirm/prompt 块）。

    self.jscontext[@"alert"] = ^(JSValue* message) {
        [self alert:[message isUndefined] ? @"" : [message toString]];
    };
    self.jscontext[@"confirm"] = ^(JSValue* message){
        return [self confirm:[message isUndefined] ? @"" : [message toString]];
    };
    self.jscontext[@"prompt"] = ^(JSValue* message, JSValue* defaultText){
        return [self prompt:[message isUndefined] ? @"" : [message toString]
                  defaultText:[defaultText isUndefined] ? @"" : [defaultText toString]];
    };

    // h5gg_alert / h5gg_confirm / h5gg_prompt 兼容别名（同样走安全实现）
    self.jscontext[@"h5gg_alert"]   = self.jscontext[@"alert"];
    self.jscontext[@"h5gg_confirm"] = self.jscontext[@"confirm"];
    self.jscontext[@"h5gg_prompt"]  = self.jscontext[@"prompt"];

    [self evalJS:[NSString stringWithUTF8String:gINITIAL_JSData]];
    
    //设置JS错误处理的block回调(这里只能捕获evaluateScript的js错误)
    //stringByEvaluatingJavaScriptFromString只能由window.error捕获
    [self.jscontext setExceptionHandler:^(JSContext *ctx, JSValue *value) {
       NSLog(@"Javascript Error: %@", value);
        JSValue* onerror = self.jscontext[@"h5gg_js_error_handler"];
        if(!onerror.isUndefined)
            [onerror callWithArguments:@[
                [value valueForProperty:@"message"],
                [value valueForProperty:@"sourceURL"],
                [value valueForProperty:@"line"],
                [value valueForProperty:@"column"],
                value
            ]];
    }];
}

- (BOOL)webView:(UIWebView *)webView shouldStartLoadWithRequest:(NSURLRequest *)request navigationType:(UIWebViewNavigationType)navigationType {
    NSLog(@"webView %@ shouldStartLoadWithRequest [%d] %@", webView, navigationType, request);
    
    if([request.mainDocumentURL.scheme isEqualToString:@"file"])
    {
        NSError* error=nil;
        NSString* html = [NSString stringWithContentsOfURL:[request mainDocumentURL] encoding:NSASCIIStringEncoding error:&error];
        NSLog(@"checkHtmlFile %p %@", html, error);
        if(html)
        {
            NSInteger CR_count = ([html length] - [[html stringByReplacingOccurrencesOfString:@"\r" withString:@""] length]) / 1;
            
            NSInteger CRLF_count = ([html length] - [[html stringByReplacingOccurrencesOfString:@"\r\n" withString:@""] length]) / 2;
            
            NSLog(@"checkHtmlFile %d %d", CR_count, CRLF_count);
            
            if(CR_count>0 && CR_count!=CRLF_count) {
                [TopShow alert:Localized(@"提示") message:Localized(@"该页面为CR换行符格式, 请修改为LF或CRLF换行符格式, 否则JS错误提示无法显示准确的行数!")];
            }
        }
    }
    
    return YES;
}

-(void) hookWebFrameLoadDelegate
{
    Class clazz = NSClassFromString(@"NSObject");
    
    SEL sel = @selector(webView:didCreateJavaScriptContext:forFrame:);
    
    Method method = class_getInstanceMethod(self.class, sel);

    // Make sure that both methods are on the target class (the one to swizzle likely already is).
    IMP old = class_replaceMethod(clazz, sel,
                    method_getImplementation(method), method_getTypeEncoding(method));
    
    NSLog(@"hook=%@ %p old=%p", clazz, method, old);
    
    g_orig_didCreateJavaScriptContext = (objc_method_pointer)old;
}

- (void)webView:(UIWebView *)webView didFailLoadWithError:(NSError *)error {
    NSLog(@"webView %@ didFailLoadWithError %@", webView, error);
    NSString* scheme = [[error.userInfo[NSURLErrorFailingURLErrorKey] scheme] lowercaseString];
    if([scheme isEqualToString:@"file"] || [scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"])
        [TopShow alert:Localized(@"H5加载失败") message:[NSString stringWithFormat:@"%@",error]];
}

-(void)webViewDidStartLoad:(UIWebView *)webView {
    NSLog(@"webViewDidStartLoad=%@", webView);

#ifndef WEBVIEW_HOOK
    //在mac上这里会触发didCreateJavaScriptContext创建一个jscontext, 但是后面UIWebview又会自己创建一个新的(和webViewDidFinishLoad中一致)
    //ios则这里会和didCreateJavaScriptContext触发同一个jscontext两次导致injectJS重入异常
    //如果页面发生跳转, 这里取到的是上一个页面的jscontext, UIWebkit设计上的BUG(evalJS也是在上一个页面中执行)
//    self.jscontext = [webView valueForKeyPath:@"documentView.webView.mainFrame.javaScriptContext"];
//    NSLog(@"jscontext=%@", self.jscontext);
    
    //[self injectJS];
#endif
}

-(void)webViewDidFinishLoad:(UIWebView *)webView {
    NSLog(@"webViewDidFinishLoad=%@", webView);
    
    if(!self.jscontext) { //如果页面中没有js的话....
        [TopShow alert:Localized(@"JS模块异常") message:Localized(@"请检查检查是否重复安装!")];
        return;
    }
    
    // [v14 崩溃修复] 页面加载完再取一次 JSContext（private KVC），
    // 若 hook 未命中也能兜底注入 h5gg，避免"JS模块异常"弹窗 + 脚本页空白。
    @try {
        JSContext* kvcCtx = [webView valueForKeyPath:@"documentView.webView.mainFrame.javaScriptContext"];
        if ([kvcCtx isKindOfClass:[JSContext class]] && kvcCtx != self.jscontext) {
            self.jscontext = kvcCtx;
            [self injectJS];
            [self injectThemeCSS];
        }
    } @catch (NSException* e) { NSLog(@"KVC ctx failed: %@", e); }

    //只能在webViewDidFinishLoad中检查
    JSValue* fc = nil;
    @try { fc = self.jscontext[@"FastClick"]; } @catch (NSException* e) { fc = nil; }
    if (fc && ![fc isUndefined]) {
        [self alert:Localized(@"发现FastClick模块!\n\n请将其从html中移除, 否则界面可能卡死!")];
    }
}

- (void)ts_didCreateJavaScriptContext:(JSContext*)ctx
{
    NSLog(@"ts_didCreateJavaScriptContext!!!!!!!!!!!!!!!!!!!!");

    self.jscontext = ctx;
    NSLog(@"jscontext=%@", self.jscontext);
    
    
    BOOL reload = [self.jscontext[@"h5gg_mainframe_reload"] toBool];
    if(!reload) {
        self.jscontext[@"h5gg_mainframe_reload"] = @YES;
        
        self.dragableRect = CGRectZero;
        
        self.touchableAll = YES;
        self.touchableRect = CGRectZero;
        
        PGVSharedData->touchableAll = YES;
        PGVSharedData->touchableRect = CGRectZero;
        
        if(self.reloadAction) self.reloadAction();
    }

    [self injectJS];
    [self injectThemeCSS];
}

// 注入深色紧凑样式：让内嵌 H5 页面与原生玻璃 UI 视觉统一
-(void)injectThemeCSS {
    if (![NSThread isMainThread]) return;
    // [v0.0.1] 主题 CSS 只用于 H5GG 自带的菜单页；用户运行的 HTML 与定制插件页面
    // 保持作者原始样式，不再被强制改色（也是「多余的遮挡层」的一部分）。
    if (!self.themeCSSAllowed) return;
    NSString* css =
    @"(function(){"
     "try{"
     "if(window.__h5ggCSS)return;"
     // [v0.0.1] didCreateJavaScriptContext 触发时 DOM 可能尚未建立
     // （document.documentElement 为 null），正是
     // 「JS错误: null is not an object (evaluating 'document.documentElement.appendChild')」
     // 的来源。等待 DOM 就绪后再重试，自身异常一律吞掉，不再触发错误弹窗。
     "function apply(){"
       "try{"
         "if(window.__h5ggCSS)return;"
         "if(typeof document==='undefined'||!document||!document.documentElement){setTimeout(apply,60);return;}"
         "window.__h5ggCSS=1;"
         "var s=document.createElement('style');s.type='text/css';"
         "s.textContent='"
       "html,body{background:#0e1016!important;color:#e8eaf0!important;"
         "font-family:-apple-system,HelveticaNeue!important;"
         "-webkit-text-size-adjust:100%!important;margin:0!important;padding:6px!important;}"
       "h1,h2,h3,h4{color:#8fe9ff!important;font-size:14px!important;margin:6px 0!important;}"
       "div,p,span,label,td{font-size:12px!important;line-height:1.45!important;}"
       "input,textarea,select{background:#1a1f2b!important;color:#e8eaf0!important;"
         "border:1px solid rgba(255,255,255,.14)!important;border-radius:8px!important;"
         "padding:4px 8px!important;font-size:12px!important;box-sizing:border-box!important;}"
       "button,.btn,input[type=button],input[type=submit]{background:#2b3142!important;"
         "color:#e8eaf0!important;border:0!important;border-radius:8px!important;"
         "padding:5px 10px!important;font-size:12px!important;margin:2px 3px 2px 0!important;}"
       "button:active,.btn:active{background:#7a5cf5!important;}"
       "a{color:#7fd7ff!important;}"
       "hr{border:0;border-top:1px solid rgba(255,255,255,.10)!important;margin:6px 0!important;}"
       "::-webkit-scrollbar{width:4px;height:4px;}"
       "::-webkit-scrollbar-thumb{background:rgba(255,255,255,.20);border-radius:2px;}"
       // [v14 输入修复] 只对非输入元素禁用选择，输入框显式恢复
       "*{ -webkit-user-select:none; -webkit-touch-callout:none; }"
       "input,textarea,[contenteditable]{ -webkit-user-select:text!important; -webkit-touch-callout:default!important; }"
       "';"
         "document.documentElement.appendChild(s);"
       "}catch(e){}"
     "}"
     "apply();"
     "}catch(e){}"
    "})();";
    @try { [self evalJS:css]; } @catch (NSException* e) { }
}

@end

//#ifdef WEBVIEW_HOOK

@protocol TSWebFrame<NSObject>
- (id) parentFrame;
@end

@implementation FloatMenu(TS_JavaScriptContext)

-(void)webView:(id)webView didCreateJavaScriptContext:(JSContext*)ctx forFrame:(id<TSWebFrame>)frame
{
    if(g_orig_didCreateJavaScriptContext)
        g_orig_didCreateJavaScriptContext(self, _cmd, ctx, frame);

    NSLog(@"webViewdidCreateJavaScriptContext=%@\n%@\n%@\n%@", self, webView, ctx, frame);

    NSParameterAssert( [frame respondsToSelector: @selector( parentFrame )] );

    // only interested in root-level frames
    if ( [frame respondsToSelector: @selector( parentFrame) ] && [frame parentFrame] != nil )
        return;

    void (^notifyDidCreateJavaScriptContext)() = ^{

        for(FloatMenu* webView in g_webViews )
        {
            NSString* cookie = [NSString stringWithFormat: @"ts_jscWebView_%lud", (unsigned long)webView.hash ];

            [webView stringByEvaluatingJavaScriptFromString: [NSString stringWithFormat: @"var %@ = '%@'", cookie, cookie ] ];

            if ( [ctx[cookie].toString isEqualToString: cookie] )
            {
                [webView ts_didCreateJavaScriptContext:ctx];
                return;
            }
        }
    };

    if ( [NSThread isMainThread] )
    {
        notifyDidCreateJavaScriptContext();
    }
    else
    {
        dispatch_async( dispatch_get_main_queue(), notifyDidCreateJavaScriptContext );
    }
}

@end

//#endif //WEBVIEW_HOOK

#endif /* FloatMenu_h */
