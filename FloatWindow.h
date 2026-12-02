//
//  FloatWindow.h
//  h5gg
//
//  Created by admin on 24/4/2022.
//

#ifndef FloatWindow_h
#define FloatWindow_h

// 新版原生 UI 面板是否已安装：安装后不再隐藏 rootVC.view（其内容即为我们自己的 UI）
extern UIView* gNativePanel;

// [0.0.1 触摸穿透] WebView 运行状态与穿透开关（定义在 Tweak.mm）。
//   gH5GGWKActive      : WKWebView 网页是否正在悬浮面板中显示
//   gH5GGWKPassthrough : YES=网页区触摸穿透到宿主游戏（悬浮球仍可点）；NO=网页可交互
//   H5GGToggleWKPassthrough : 单击悬浮球（网页模式下）切换穿透/交互并弹提示
extern BOOL gH5GGWKActive;
extern BOOL gH5GGWKPassthrough;
extern void H5GGToggleWKPassthrough(void);

@interface AppWinController : UIViewController
@property UIViewController* bindVC;
@end

@implementation AppWinController

-(instancetype)initWithBind:(UIViewController*)vc {
    self = [super init];
    if(self) {
        self.bindVC = vc;
    }
    return self;
}

- (id)forwardingTargetForSelector:(SEL)aSelector {
    NSLog(@"FloatWindow %@ %@", NSStringFromSelector(_cmd) ,NSStringFromSelector(aSelector));
    return self.bindVC;
}

- (BOOL)shouldAutorotate {
    if(!PGVSharedData->followCurrentOrientation)
        return self.bindVC.shouldAutorotate;
    return YES;
}

- (UIInterfaceOrientationMask)supportedInterfaceOrientations {
    if(!PGVSharedData->followCurrentOrientation)
        return self.bindVC.supportedInterfaceOrientations;
    return (UIInterfaceOrientationMask)(1<<PGVSharedData->curOrientation);
}

-(UIInterfaceOrientation)preferredInterfaceOrientationForPresentation
{
    if(!PGVSharedData->followCurrentOrientation)
        return self.bindVC.preferredInterfaceOrientationForPresentation;
    return (UIInterfaceOrientation)PGVSharedData->curOrientation;
}

@end

@interface FloatController : UIViewController
//@property UIWindow* followWindow;
@property UIInterfaceOrientationMask followOrientationMask;
@property void (^onResizeCallback)(CGSize size);
@end

@implementation FloatController

-(instancetype)init {
    self = [super init];
    if(self) {
        //self.followWindow = UIApplication.sharedApplication.keyWindow;
        self.followOrientationMask = UIApplication.sharedApplication.keyWindow.rootViewController.supportedInterfaceOrientations;
    }
    return self;
}

//如果不定义旋转相关委托函数, 并且屏幕锁定开关没有打开, 则UIAlertController会跟随陀螺仪旋转, 并且界面全部卡死
//主要是supportedInterfaceOrientations返回的支持方向集合, 如果原window不支持竖屏, 新window旋转为横屏, 则原window会卡死
//当前keyWindow是不受控制的, 即使没有makeKeyAndVisible, 也可能会成为keyWindow, 可能是windows发生变化时, 系统自动设置了

- (BOOL)shouldAutorotate { //ipad这没调用?
    BOOL should;
    if(PGVSharedData->enable && PGVSharedData->viewHosted && PGVSharedData->followCurrentOrientation)
        should = YES;
    else
        should = YES; //self.followWindow.rootViewController.shouldAutorotate;

    dumpKeyWindow("FloatWindow shouldAutorotate");

    return should;
}

- (UIInterfaceOrientationMask)supportedInterfaceOrientations
{
    UIInterfaceOrientationMask mask;
    if(PGVSharedData->enable && PGVSharedData->viewHosted && PGVSharedData->followCurrentOrientation)
        mask = (UIInterfaceOrientationMask)(1<<PGVSharedData->curOrientation);
    else {
        uint64_t mask2 = 1<<UIApplication.sharedApplication.statusBarOrientation;
        mask = self.followOrientationMask | mask2;
    }
    
    dumpKeyWindow("FloatWindow supportedOrientations");

    return mask;
}

-(UIInterfaceOrientation)preferredInterfaceOrientationForPresentation
{
    UIInterfaceOrientation prefedrred;
    if(PGVSharedData->enable && PGVSharedData->viewHosted && PGVSharedData->followCurrentOrientation)
        prefedrred = (UIInterfaceOrientation)PGVSharedData->curOrientation;
    else
        prefedrred = UIApplication.sharedApplication.statusBarOrientation; //self.followWindow.rootViewController.preferredInterfaceOrientationForPresentation;

    dumpKeyWindow("FloatWindow preferredOrientation");

    return prefedrred;
}

- (void)viewWillTransitionToSize:(CGSize)size withTransitionCoordinator:(id <UIViewControllerTransitionCoordinator>)coordinator
{
    [super viewWillTransitionToSize:size withTransitionCoordinator:coordinator];
    NSLog(@"FloatWindow=resize=%f,%f : %@", size.width, size.height, self.view);
    if(self.onResizeCallback) self.onResizeCallback(size);
}

@end



@interface FloatWindow : UIWindow
@end

@implementation FloatWindow
// recursively calls -pointInside:withEvent:. point is in the receiver's coordinate system
-(nullable UIView *)hitTest:(CGPoint)point withEvent:(nullable UIEvent *)event
{
    UIView* v = [super hitTest:point withEvent:event];
    //NSLog(@"touchtest floatwin hitTest=%@, %@\n%@", NSStringFromCGPoint(point), event, v);
    return v;
}
// default returns YES if point is in bounds
- (BOOL)pointInside:(CGPoint)point withEvent:(nullable UIEvent *)event;
{
    //NSLog(@"touchtest floatwin pointInside=%@, %@", NSStringFromCGPoint(point), event);

    // [0.0.1 触摸穿透核心] 网页运行时，若处于「穿透模式」，只让悬浮球命中，
    // 悬浮面板/网页整棵子树对触摸透明 —— 宿主游戏全屏可点击/滑动/操作，彻底解决
    // "遮挡宿主"问题。悬浮球必须保留命中，否则用户无法【单击切回交互模式】或
    // 【长按切回 OC】。交互模式(gH5GGWKPassthrough=NO)走下面原始逻辑。
    BOOL webPassthrough = (gH5GGWKActive && gH5GGWKPassthrough);
    int count = (int)self.subviews.count;
    for (int i = count - 1; i >= 0;i-- ) {
        UIView *childV = self.subviews[i];
        // 穿透模式：跳过全屏 rootVC.view（含面板/网页），只判悬浮球
        if (webPassthrough && childV == self.rootViewController.view) continue;
        // 把当前坐标系上的点转换成子控件坐标系上的点.
        CGPoint childP = [self convertPoint:point toView:childV];

        // [0.0.1 触摸穿透修复] rootVC.view 是全屏透明容器，UIKit 默认在其 bounds 内
        // 任意点都命中它自己，导致本 window 吞掉整块屏幕的触摸 —— 运行网页后宿主
        // 游戏"除 webview 外其他区域点不动"的根因即在于此。
        // 对根容器只判断其【可见子视图】（面板 / WKWebView 容器），容器自身不算命中：
        // 面板内照常交互，面板外的 hitTest 返回 nil，触摸自然穿透到下层宿主 window。
        if (childV == self.rootViewController.view) {
            for (UIView* sub in childV.subviews) {
                if (sub.hidden || sub.alpha <= 0.01 || !sub.userInteractionEnabled) continue;
                CGPoint subP = [childV convertPoint:childP toView:sub];
                UIView* fit = [sub hitTest:subP withEvent:event];
                if (fit) return YES;
            }
            continue;
        }

        UIView *fitView = [childV hitTest:childP withEvent:event];
        if(fitView) {
            //NSLog(@"FloatWindow pointInside=%@", fitView);
            return YES;
        }
    }
    return NO;
}

-(void)setHidden:(BOOL)hidden
{
    NSLog(@"FloatWindow setHidden=%d", hidden);
    
    if(hidden==NO)
    {
//        UIWindow* keyWindow = UIApplication.sharedApplication.keyWindow;
//        NSLog(@"FloatWindow follow=%@", keyWindow);
//        ((FloatController*)self.rootViewController).followWindow = keyWindow;
        
        ((FloatController*)self.rootViewController).followOrientationMask = UIApplication.sharedApplication.keyWindow.rootViewController.supportedInterfaceOrientations;
        
        dumpKeyWindow("FloatWindow show");
    }
    
    [super setHidden:hidden];

    if(hidden==NO)
    {
        // [重构] 新版原生 UI 的 rootVC.view 承载全部界面，绝不能隐藏；
        // 仅当旧版模式（gNativePanel == nil）时才移除系统自动创建的全屏 view。
        if(!gNativePanel) {
            UIView* superview = self.rootViewController.view;
            while(superview && ![superview isKindOfClass:UIWindow.class])
            {
                [superview setHidden:YES];
                superview = superview.superview;
            }
        }
    }
}

@end


#endif /* FloatWindow_h */

