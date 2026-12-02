//
//  FloatButton.h
//  menutweak
//
//  Created by admin on 3/3/2022.
//

#ifndef FloatButton_h
#define FloatButton_h


#import <UIKit/UIKit.h>

// [v15] 长按切回主界面时直接显示悬浮面板（Tweak.mm 中实现，链接期解析）
extern void showFloatWindow(bool show);
 
@interface FloatButton : UIImageView
@property BOOL keepFront;
@property BOOL keepWindow;
@property NSTimer* frontTimer;
@property CGPoint startLocation;
@property CGRect lastSuperviewFrame;              // [v15] 替代 timer block 里的 static 变量
@property void(^actionBlock)(void);
@property BOOL didDrag;                           // [v15] 区分拖拽与点击，避免拖完误触发点击

-(void)setIcon:(UIImage*)image;
-(void)setAction:(void(^)(void))block;
-(void)setLocation:(CGPoint*)point;
 
@end

@implementation FloatButton
 
-(instancetype)init {
    self = [super initWithFrame:CGRectMake(20, 25, 50, 50)];
    if (self) {
        // [v15.2] 固定 tag，便于全屏 HTML Runner 把悬浮球重新置顶（长按切回主界面）
        self.tag = 0x48554747;   // 'HUGG'
        self.userInteractionEnabled = YES;
        self.clipsToBounds = YES;
        self.layer.cornerRadius = self.frame.size.width / 2;
        
        self.alpha = 0.8;
        self.layer.zPosition = MAXFLOAT;
        self.backgroundColor = [UIColor redColor];
        
        self.userInteractionEnabled = YES;
        
        self.keepFront = YES;
        self.keepWindow = NO;
        
        // [v15] 内存泄漏修复：旧版 timer block 直接捕获 self，runloop 强持有 timer →
        // timer 强持有 block → block 强持有 self，悬浮球永远无法释放；且 0.2s 定时器
        // 常驻跑，是页面卡顿的隐性来源。改为 __weak 捕获 + dealloc 主动 invalidate。
        __weak FloatButton* weakSelf = self;
        self.frontTimer = [NSTimer scheduledTimerWithTimeInterval:0.35 repeats:YES block:^(NSTimer*t){
            FloatButton* self = weakSelf;
            if(!self || self.hidden) return;
            if(!self.superview) return;

            if(self.keepFront) [self.superview bringSubviewToFront:self];

            if(!self.keepWindow) {
                UIWindow *window = [UIApplication sharedApplication].keyWindow;
                if(window && self.superview != window) [window addSubview:self];
            }

            CGRect newFrame = self.superview.frame;
            CGRect lastFrame = self.lastSuperviewFrame;
            if(CGRectIsEmpty(lastFrame)) lastFrame = newFrame;
            if(!CGRectEqualToRect(lastFrame, newFrame) && lastFrame.size.width > 0 && lastFrame.size.height > 0) {
                float newX = newFrame.size.width * self.frame.origin.x/lastFrame.size.width;
                float newY = newFrame.size.height * self.frame.origin.y/lastFrame.size.height;
                if(newX<0) newX=0;
                if((newX+self.frame.size.width) > newFrame.size.width)
                    newX = newFrame.size.width - self.frame.size.width;
                if(newY<0) newY=0;
                if((newY+self.frame.size.height) > newFrame.size.height)
                    newY = newFrame.size.height - self.frame.size.height;
                self.frame = CGRectMake(newX, newY, self.frame.size.width, self.frame.size.height);
            }
            self.lastSuperviewFrame = newFrame;
        }];
        
        UITapGestureRecognizer *tap=[[UITapGestureRecognizer alloc]initWithTarget:self action:@selector(tapMe)];
        [self addGestureRecognizer:tap];

        // [v11] 长按悬浮图标：若正在运行 HTML/JS，切回 H5GG 主界面
        UILongPressGestureRecognizer *lp=[[UILongPressGestureRecognizer alloc]initWithTarget:self action:@selector(longPressMe)];
        lp.minimumPressDuration=0.9;
        [self addGestureRecognizer:lp];
    }
    return self;
}
 
-(void)touchesBegan:(NSSet*)touches withEvent:(UIEvent*)event {
    CGPoint pt = [[touches anyObject] locationInView:self];
    self.startLocation = pt;
    self.didDrag = NO;
    [[self superview] bringSubviewToFront:self];
}
 
-(void)touchesMoved:(NSSet*)touches withEvent:(UIEvent*)event {
    CGPoint pt = [[touches anyObject] locationInView:self];
    float dx = pt.x - self.startLocation.x;
    float dy = pt.y - self.startLocation.y;
    if (fabs(dx) > 4 || fabs(dy) > 4) self.didDrag = YES;
    CGPoint newcenter = CGPointMake(self.center.x + dx, self.center.y + dy);
    //
    float halfx = CGRectGetMidX(self.bounds);
    newcenter.x = MAX(halfx, newcenter.x);
    newcenter.x = MIN(self.superview.bounds.size.width - halfx, newcenter.x);
    //
    float halfy = CGRectGetMidY(self.bounds);
    newcenter.y = MAX(halfy, newcenter.y);
    newcenter.y = MIN(self.superview.bounds.size.height - halfy, newcenter.y);
    //
    self.center = newcenter;
}
 
-(void)touchesEnded:(NSSet *)touches withEvent:(UIEvent *)event {
//    CGPoint point = self.center;
//    if (point.x>[self superview].width/2.0) {
//        [UIView animateWithDuration:0.2 animations:^{
//            self.x = [self superview].width-self.width;
//        }];
//    }else{
//        [UIView animateWithDuration:0.2 animations:^{
//            self.x = 0;
//        }];
//    }
}
 
-(void)touchesCancelled:(NSSet *)touches withEvent:(UIEvent *)event {
}
 
// [v15] 长按悬浮球 = 从 HTML/JS 全屏页切回 H5GG 主程序界面。
// 先关闭 H5GGRunner（内部释放 UIWebView/JSContext/timer → 避免内存泄漏），
// 全部在主线程执行，避免 UIKit 线程断言。
-(void)longPressMe {
    UILongPressGestureRecognizer* lp = nil;
    for (UIGestureRecognizer* g in self.gestureRecognizers) {
        if ([g isKindOfClass:UILongPressGestureRecognizer.class]) { lp = (id)g; break; }
    }
    if (lp && lp.state != UIGestureRecognizerStateBegan) return;  // 只在 began 执行一次

    dispatch_async(dispatch_get_main_queue(), ^{
        // 1) 关闭全屏 HTML/JS 运行器（内部释放 UIWebView/JSContext/timer → 避免泄漏）
        [[NSNotificationCenter defaultCenter] postNotificationName:@"H5GGRunnerShouldClose" object:nil];
        // 2) 明确显示主程序悬浮面板（不 toggle，避免 HTML 页切回时反而把面板隐藏）
        showFloatWindow(true);
        if (@available(iOS 10.0, *)) {
            UIImpactFeedbackGenerator* fg = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleMedium];
            [fg impactOccurred];
        }
    });
}

-(void)tapMe {
    if (self.didDrag) { self.didDrag = NO; return; }  // [v15] 拖拽结束不误判为点击
    NSLog(@"click FloatButton!");
    // [0.0.1] 网页模式下，单击悬浮球 = 切换「触摸穿透 / 网页交互」；
    // 这样既能默认穿透操作宿主游戏，又能在需要时切回网页点击。
    // 非网页模式保持原行为（显示/隐藏面板）。
    if (gH5GGWKActive) { H5GGToggleWKPassthrough(); return; }
    if(self.actionBlock){ _actionBlock(); }
}

// [v15] 断开 runloop → timer → block → self 强引用链，杜绝内存泄漏
-(void)dealloc {
    if (_frontTimer) { [_frontTimer invalidate]; _frontTimer = nil; }
}
 

-(void)setAction:(void (^)(void))block {
    self.actionBlock = block;
}

-(void)setIcon:(UIImage *)image {
    self.image = image;
    self.backgroundColor = [UIColor clearColor];
}
 
@end

#endif /* FloatButton_h */
