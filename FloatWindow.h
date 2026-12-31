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
    int count = (int)self.subviews.count;
    for (int i = count - 1; i >= 0;i-- ) {
        UIView *childV = self.subviews[i];
        // 把当前坐标系上的点转换成子控件坐标系上的点.
        CGPoint childP = [self convertPoint:point toView:childV];
        UIView *fitView = [childV hitTest:childP withEvent:event];
        if(fitView) {
            //NSLog(@"FloatWindow pointInside=%@", fitView);
            return YES;
        }
    }
    return NO;
}

// [v0.0.1] 递归查找当前第一响应者视图（用于隐藏窗口前收起键盘）
static UIView* H5GGFindFirstResponderView(UIView* v)
{
    if (!v) return nil;
    if (v.isFirstResponder) return v;
    for (UIView* sub in v.subviews) {
        UIView* r = H5GGFindFirstResponderView(sub);
        if (r) return r;
    }
    return nil;
}

-(void)setHidden:(BOOL)hidden
{
    NSLog(@"FloatWindow setHidden=%d", hidden);

    if (hidden) {
        // [v0.0.1] iOS 17 崩溃修复：WebView 输入框聚焦（键盘弹出）时隐藏本 window，
        // UIKit 拆除 text input 上下文会向 WebKit 的 UIThreadSafeNode 发送
        // _isWritingToolsActive（iOS 17.1 未实现该 selector）→
        // 「-[UIThreadSafeNode _isWritingToolsActive]: unrecognized selector sent to instance」
        // 崩溃（栈：FloatWindow setHidden: → showFloatWindowContinue → Gestures）。
        // 隐藏前先结束编辑、收起键盘，断开 text input 上下文。
        UIView* fr = H5GGFindFirstResponderView(self);
        if (fr) [fr resignFirstResponder];
        [self endEditing:YES];
        [[UIApplication sharedApplication] sendAction:@selector(resignFirstResponder)
                                                   to:nil from:nil forEvent:nil];
    }

    if(hidden==NO)
    {
//        UIWindow* keyWindow = UIApplication.sharedApplication.keyWindow;
//        NSLog(@"FloatWindow follow=%@", keyWindow);
//        ((FloatController*)self.rootViewController).followWindow = keyWindow;
        
        ((FloatController*)self.rootViewController).followOrientationMask = UIApplication.sharedApplication.keyWindow.rootViewController.supportedInterfaceOrientations;
        
        dumpKeyWindow("FloatWindow show");
    }
    
    // 兜底：即使仍有个别系统版本在拆除输入上下文时抛异常，也不让进程崩溃
    @try {
        [super setHidden:hidden];
    } @catch (NSException* e) {
        NSLog(@"FloatWindow setHidden exception (ignored): %@", e);
    }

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

