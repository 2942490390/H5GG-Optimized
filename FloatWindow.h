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
// [0.0.1 穿透修复] 悬浮球引用，供 FloatWindow 做纯几何命中判定
extern UIView* gH5GGFloatBtnView;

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
    // [0.0.1 真正根因修复] 纯几何命中 —— 绝不遍历/命中任何全屏容器
    //
    // 为什么之前三版都失败：
    //   floatWindow 是全屏 UIWindow，其 rootViewController.view 是全屏透明容器。
    //   iOS 13+ 给 window 设 rootViewController 后，window.subviews 里往往是一个
    //   【全屏 UITransitionView】(rootVC.view 被包在里面)。之前用
    //   `if (childV == rootViewController.view) continue` 想跳过它，但身份比较
    //   永远不成立 → 对全屏 TransitionView 做 hitTest 命中整屏 → 吞掉所有触摸。
    //   这也解释了用户"放大缩小面板都没用"——吞触摸的是全屏容器，与面板尺寸无关。
    //
    // 修复：完全不遍历子视图、不调用任何容器的 hitTest。只做两个矩形判定：
    //   1) 悬浮球矩形内 —— 命中（点击=显示/隐藏，长按=切回OC，拖拽）
    //   2) 原生面板 gNativePanel 矩形内 —— 命中（原生UI/网页可交互）
    //   3) 其余整个屏幕 —— 一律返回 NO 穿透到宿主游戏，点击/滑动完全正常。
    //   穿透是悬浮窗固有几何行为，不依赖任何状态，面板缩放实时生效。
    // ============================================================================
    if (self.hidden || self.alpha <= 0.01 || !self.userInteractionEnabled) return NO;

    // 1) 悬浮球：把它的 bounds 换算到 window 坐标再判定
    UIView* btn = gH5GGFloatBtnView;
    if (btn && !btn.hidden && btn.alpha > 0.01 && btn.superview) {
        CGRect btnRect = [btn convertRect:btn.bounds toView:self];
        if (CGRectContainsPoint(btnRect, point)) return YES;
    }

    // 2) 原生面板：把 panel.frame 换算到 window 坐标再判定（含里面的 WKWebView）
    UIView* panel = gNativePanel;
    if (panel && !panel.hidden && panel.alpha > 0.01 && panel.superview) {
        CGRect panelRect = [panel.superview convertRect:panel.frame toView:self];
        if (CGRectContainsPoint(panelRect, point)) return YES;
    }

    // 3) 系统弹窗：H5GGAlertView 直接挂在本 window 上且可能超出面板矩形
    //    （全屏卡片 + 确认/取消按钮）。只要它正在显示，就放行其触摸，
    //    否则"确定/取消/输入框"会因穿透而点不动。用类名识别，避免头文件耦合。
    Class alertCls = NSClassFromString(@"H5GGAlertView");
    if (alertCls) {
        for (UIView* sub in self.subviews) {
            if ([sub isKindOfClass:alertCls] && !sub.hidden && sub.alpha > 0.01) {
                CGPoint subP = [self convertPoint:point toView:sub];
                if ([sub hitTest:subP withEvent:event]) return YES;
            }
        }
    }

    // 4) 面板外 + 悬浮球外 + 无弹窗 —— 穿透宿主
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

