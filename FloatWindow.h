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

    // ============================================================================
    // [0.0.1 最终修复] 确定性几何穿透 —— 不依赖任何易变状态开关
    //
    // 根因：floatWindow 是【全屏】UIWindow，它的 rootViewController.view 也是全屏
    // 透明容器。之前依赖 gH5GGWKActive/gH5GGWKPassthrough 状态做判断，一旦状态
    // 不对（例如点悬浮球把状态切成"网页交互"），全屏 rootVC.view 就会吞掉整屏触摸，
    // 导致宿主游戏点击/滑动全部失效，只能隐藏悬浮界面才能操作。
    //
    // 方案：悬浮窗本身默认就支持穿透，且是固有行为：
    //   1) 只有落在【悬浮球】矩形内 —— 命中（点击=显示/隐藏，长按=切回OC，拖拽）
    //   2) 只有落在【原生面板 gNativePanel】矩形内 —— 命中（原生UI/网页可交互）
    //   3) 其余所有区域（面板外的整个屏幕） —— 一律穿透到宿主游戏，可点击可滑动
    //
    // 这样：点悬浮球恢复为显示/隐藏；面板内网页/原生UI照常操作；面板外宿主随便操作。
    // ============================================================================

    // 1) 悬浮球：window 的直接子视图里，凡不是 rootVC.view 的可见子视图都参与命中
    //    （悬浮球 floatBtn 直接挂在 floatWindow 上；alert 等临时视图也可能在此）
    int count = (int)self.subviews.count;
    for (int i = count - 1; i >= 0; i--) {
        UIView* childV = self.subviews[i];
        if (childV == self.rootViewController.view) continue;  // 全屏容器放到最后按矩形判定
        if (childV.hidden || childV.alpha <= 0.01 || !childV.userInteractionEnabled) continue;
        CGPoint childP = [self convertPoint:point toView:childV];
        if ([childV hitTest:childP withEvent:event]) return YES;
    }

    // 2) 原生面板：只在其矩形范围内命中。gNativePanel 在 rootVC.view 坐标系内，
    //    而 rootVC.view 与 window 重合（全屏），convertRect 到 window 即屏幕矩形。
    UIView* panel = gNativePanel;
    if (panel && !panel.hidden && panel.alpha > 0.01 && panel.superview) {
        CGRect panelRect = [panel.superview convertRect:panel.frame toView:self];
        if (CGRectContainsPoint(panelRect, point)) return YES;
    }

    // 3) 面板外 + 悬浮球外 —— 穿透宿主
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

