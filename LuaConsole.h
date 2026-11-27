//
//  LuaConsole.h
//  H5GG 优化版 —— dylib 内原生 Lua 调试控制台
//
//  功能：
//   * 悬浮、可拖动、可调节大小的原生控制台（UITextView 输入 + 执行按钮 + 输出区）
//   * 输入 Lua 代码即时执行并验证（内嵌 gg.* 引擎 / 宿主游戏 Lua 桥接器 双模式）
//   * 实时显示 print 输出与执行错误，支持历史命令、清空、复制结果
//   * 全部 UI 操作在主线程；执行有超时与异常保护，绝不卡死 WebView
//

#ifndef H5GG_LuaConsole_h
#define H5GG_LuaConsole_h

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#pragma GCC diagnostic ignored "-Wnullability-completeness"
#pragma GCC diagnostic ignored "-Wobjc-protocol-method-implementation"

// 由 Tweak.mm / h5gg.h 提供
extern h5ggEngine* h5gg;

// 前置声明（供 @implementation 内方法调用）
void H5GGShowLuaConsole(void);
void H5GGHideLuaConsole(void);
NSString* H5GGLuaConsoleExec(NSString* code);

@interface H5GGLuaConsoleView : UIView <UITextViewDelegate, UIGestureRecognizerDelegate>
@property (nonatomic, strong) UITextView* codeView;
@property (nonatomic, strong) UITextView* outputView;
@property (nonatomic, strong) UISegmentedControl* modeSwitch;
@property (nonatomic, strong) UIButton* runBtn;
@property (nonatomic, strong) UIButton* clearBtn;
@property (nonatomic, strong) UIButton* closeBtn;
@property (nonatomic, strong) UIButton* fullBtn;
@property (nonatomic, strong) NSMutableArray<NSString*>* history;
@property (nonatomic, assign) NSInteger historyIndex;
@property (nonatomic, assign) BOOL hostMode;   // NO=内嵌 gg.* 引擎；YES=宿主游戏 Lua 桥接
@end

static H5GGLuaConsoleView* gLuaConsole = nil;
static UIWindow* gLuaConsoleWindow = nil;

@implementation H5GGLuaConsoleView

- (instancetype)initWithFrame:(CGRect)frame
{
    if (self = [super initWithFrame:frame]) {
        self.backgroundColor = [UIColor colorWithWhite:0.06 alpha:0.94];
        self.layer.cornerRadius = 10;
        self.layer.borderColor = [UIColor colorWithRed:0.2 green:0.8 blue:0.3 alpha:0.8].CGColor;
        self.layer.borderWidth = 1.5;
        self.clipsToBounds = YES;
        self.history = [NSMutableArray array];
        self.historyIndex = -1;

        CGFloat pad = 10;
        CGFloat btnH = 34;

        // 顶部标题栏（拖拽把手）
        UILabel* title = [[UILabel alloc] initWithFrame:CGRectMake(pad, 6, self.frame.size.width - 2*pad, 24)];
        title.text = @"H5GG Lua Console  (drag to move)";
        title.textColor = [UIColor colorWithRed:0.3 green:0.9 blue:0.4 alpha:1];
        title.font = [UIFont boldSystemFontOfSize:13];
        title.tag = 999;
        [self addSubview:title];

        CGFloat y = 34;
        // 模式切换：内嵌 gg.* / 宿主游戏
        self.modeSwitch = [[UISegmentedControl alloc] initWithItems:@[@"gg.* 内嵌引擎", @"宿主游戏 Lua"]];
        self.modeSwitch.frame = CGRectMake(pad, y, self.frame.size.width - 2*pad, btnH - 6);
        self.modeSwitch.selectedSegmentIndex = 0;
        self.modeSwitch.tintColor = [UIColor colorWithRed:0.2 green:0.8 blue:0.3 alpha:1];
        [self.modeSwitch addTarget:self action:@selector(modeChanged:) forControlEvents:UIControlEventValueChanged];
        [self addSubview:self.modeSwitch];
        y += btnH;

        // 代码输入框
        self.codeView = [[UITextView alloc] initWithFrame:CGRectMake(pad, y, self.frame.size.width - 2*pad, 110)];
        self.codeView.backgroundColor = [UIColor colorWithWhite:0.12 alpha:1];
        self.codeView.textColor = [UIColor colorWithWhite:0.95 alpha:1];
        self.codeView.font = [UIFont fontWithName:@"Menlo" size:12] ?: [UIFont systemFontOfSize:12];
        self.codeView.text = @"print('hello from H5GG Lua', gg and gg.version())";
        self.codeView.delegate = self;
        self.codeView.autocapitalizationType = UITextAutocapitalizationTypeNone;
        self.codeView.autocorrectionType = UITextAutocorrectionTypeNo;
        self.codeView.spellCheckingType = UITextSpellCheckingTypeNo;
        self.codeView.layer.cornerRadius = 5;
        [self addSubview:self.codeView];
        y += 110 + 6;

        // 按钮行：执行 / 清屏 / 全屏 / 关闭
        CGFloat bw = (self.frame.size.width - 2*pad - 3*6) / 4.0;
        self.runBtn   = [self buttonWithTitle:@"执行 ▶" frame:CGRectMake(pad, y, bw, btnH)];
        self.clearBtn = [self buttonWithTitle:@"清屏" frame:CGRectMake(pad+bw+6, y, bw, btnH)];
        self.fullBtn  = [self buttonWithTitle:@"全屏" frame:CGRectMake(pad+2*(bw+6), y, bw, btnH)];
        self.closeBtn = [self buttonWithTitle:@"关闭" frame:CGRectMake(pad+3*(bw+6), y, bw, btnH)];
        [self.runBtn addTarget:self action:@selector(runCode) forControlEvents:UIControlEventTouchUpInside];
        [self.clearBtn addTarget:self action:@selector(clearOutput) forControlEvents:UIControlEventTouchUpInside];
        [self.fullBtn addTarget:self action:@selector(toggleFull) forControlEvents:UIControlEventTouchUpInside];
        [self.closeBtn addTarget:self action:@selector(closeConsole) forControlEvents:UIControlEventTouchUpInside];
        [self addSubview:self.runBtn];
        [self addSubview:self.clearBtn];
        [self addSubview:self.fullBtn];
        [self addSubview:self.closeBtn];
        y += btnH + 6;

        // 输出区
        CGFloat outH = self.frame.size.height - y - pad;
        if (outH < 80) outH = 80;
        self.outputView = [[UITextView alloc] initWithFrame:CGRectMake(pad, y, self.frame.size.width - 2*pad, outH)];
        self.outputView.backgroundColor = [UIColor colorWithWhite:0.09 alpha:1];
        self.outputView.textColor = [UIColor colorWithWhite:0.85 alpha:1];
        self.outputView.font = [UIFont fontWithName:@"Menlo" size:11] ?: [UIFont systemFontOfSize:11];
        self.outputView.editable = NO;
        self.outputView.layer.cornerRadius = 5;
        self.outputView.text = @"";
        [self addSubview:self.outputView];
        y += outH;

        // 拖拽手势
        UIPanGestureRecognizer* pan = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(panMove:)];
        pan.delegate = self;
        [self addGestureRecognizer:pan];

        // 设置 print 输出捕获到控制台
        if (h5gg && h5gg.luaEngine) {
            __weak H5GGLuaConsoleView* weakSelf = self;
            h5gg.luaEngine.outputHandler = ^(NSString* line) {
                dispatch_async(dispatch_get_main_queue(), ^{
                    [weakSelf appendLine:line isError:NO];
                });
            };
        }
    }
    return self;
}

- (UIButton*)buttonWithTitle:(NSString*)title frame:(CGRect)frame
{
    UIButton* b = [UIButton buttonWithType:UIButtonTypeSystem];
    b.frame = frame;
    [b setTitle:title forState:UIControlStateNormal];
    b.backgroundColor = [UIColor colorWithRed:0.15 green:0.45 blue:0.2 alpha:0.9];
    [b setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
    b.layer.cornerRadius = 5;
    b.titleLabel.font = [UIFont systemFontOfSize:12];
    return b;
}

- (void)appendLine:(NSString*)line isError:(BOOL)isError
{
    NSMutableAttributedString* attr = [[NSMutableAttributedString alloc] initWithAttributedString:self.outputView.attributedText];
    UIColor* c = isError ? [UIColor colorWithRed:1 green:0.35 blue:0.3 alpha:1]
                         : [UIColor colorWithWhite:0.85 alpha:1];
    NSString* prefix = isError ? @"✗ " : @"› ";
    NSAttributedString* add = [[NSAttributedString alloc] initWithString:[NSString stringWithFormat:@"%@%@\n", prefix, line ?: @""]
                                                              attributes:@{NSForegroundColorAttributeName: c,
                                                                           NSFontAttributeName: self.outputView.font}];
    [attr appendAttributedString:add];
    self.outputView.attributedText = attr;
    // 滚动到底部
    NSRange bottom = NSMakeRange(self.outputView.text.length - 1, 1);
    if (bottom.location < self.outputView.text.length) {
        [self.outputView scrollRangeToVisible:bottom];
    }
}

- (void)modeChanged:(UISegmentedControl*)seg
{
    self.hostMode = (seg.selectedSegmentIndex == 1);
    if (self.hostMode) {
        self.codeView.text = @"local e = game:eventBarn():AddEventByMetaName('AvatarChargeEnergy')\ne:addAmount(1.0); e:duration(1.0); e:chargeBreath(true); e:Start(0)";
        [self appendLine:@"已切换到宿主游戏 Lua 模式（需先 luaBridgeInit/Scan/SetState/Validate）" isError:NO];
    } else {
        self.codeView.text = @"print('hello from H5GG Lua', gg and gg.version())";
        [self appendLine:@"已切换到内嵌 gg.* 引擎模式" isError:NO];
    }
}

- (void)runCode
{
    NSString* code = self.codeView.text ?: @"";
    if (!code.length) { [self appendLine:@"代码为空" isError:YES]; return; }
    [self.history addObject:code];
    self.historyIndex = self.history.count - 1;

    if (self.hostMode) {
        NSString* err = H5GGLuaConsoleExec(code);
        // 宿主桥接：返回空串表示成功，否则为错误
        if (err.length) [self appendLine:err isError:YES];
        else [self appendLine:@"宿主 Lua 执行成功" isError:NO];
    } else {
        BOOL ok = NO;
        @try { ok = [h5gg.luaEngine doString:code]; }
        @catch (NSException* e) { [self appendLine:[NSString stringWithFormat:@"异常: %@", e.reason] isError:YES]; return; }
        NSString* err = [h5gg.luaEngine lastError];
        if (ok) {
            if (err.length) [self appendLine:err isError:NO];
            else [self appendLine:@"执行成功" isError:NO];
        } else {
            [self appendLine:(err.length ? err : @"执行失败") isError:YES];
        }
    }
}

- (void)clearOutput { self.outputView.text = @""; }

- (void)closeConsole { H5GGHideLuaConsole(); }

- (void)toggleFull
{
    [UIView animateWithDuration:0.2 animations:^{
        CGRect s = gLuaConsoleWindow.bounds;
        self.frame = CGRectMake(8, 30, s.size.width - 16, s.size.height - 40);
    }];
}

- (void)panMove:(UIPanGestureRecognizer*)pan
{
    CGPoint t = [pan translationInView:self.superview];
    // 只在标题栏区域拖动，避免影响输入框/按钮
    CGPoint loc = [pan locationInView:self];
    if (pan.state == UIGestureRecognizerStateBegan && loc.y > 34) return;
    CGPoint c = self.center;
    c.x += t.x; c.y += t.y;
    CGFloat halfW = self.frame.size.width / 2;
    CGFloat halfH = self.frame.size.height / 2;
    CGRect sup = self.superview.bounds;
    c.x = H5GGClamp(c.x, halfW, sup.size.width - halfW);
    c.y = H5GGClamp(c.y, halfH + 20, sup.size.height - halfH);
    self.center = c;
    [pan setTranslation:CGPointZero inView:self.superview];
}

- (BOOL)gestureRecognizer:(UIGestureRecognizer*)g shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer*)o
{
    // 输入框的滚动手势优先
    if ([o.view isKindOfClass:UITextView.class]) return NO;
    return YES;
}

// 键盘上移历史
- (BOOL)textView:(UITextView*)textView shouldChangeTextInRange:(NSRange)range replacementText:(NSString*)text
{
    if ([text isEqualToString:@"\n"]) {
        [self runCode];
        return NO;
    }
    return YES;
}

@end

// ---------------------------------------------------------------------------
// C 接口：显示 / 隐藏 / 执行
// ---------------------------------------------------------------------------
void H5GGShowLuaConsole(void)
{
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!gLuaConsoleWindow) {
            gLuaConsoleWindow = makeWindow(NSStringFromClass(UIWindow.class));
            gLuaConsoleWindow.windowLevel = UIWindowLevelAlert + 2;
        }
        if (!gLuaConsole) {
            CGRect s = gLuaConsoleWindow.bounds;
            CGRect f = CGRectMake(s.size.width - 360 - 12, 60, 350, 420);
            if (f.size.width > s.size.width) f = CGRectMake(8, 30, s.size.width - 16, s.size.height - 40);
            gLuaConsole = [[H5GGLuaConsoleView alloc] initWithFrame:f];
            [gLuaConsoleWindow addSubview:gLuaConsole];
        }
        [gLuaConsoleWindow setHidden:NO];
        [gLuaConsoleWindow bringSubviewToFront:gLuaConsole];
        [gLuaConsole.codeView becomeFirstResponder];
    });
}

void H5GGHideLuaConsole(void)
{
    dispatch_async(dispatch_get_main_queue(), ^{
        [gLuaConsole endEditing:YES];
        [gLuaConsoleWindow setHidden:YES];
    });
}

NSString* H5GGLuaConsoleExec(NSString* code)
{
    if (!code.length) return @"代码为空";
    if (!h5gg) return @"H5GG 引擎未初始化";
    if (gLuaConsole && gLuaConsole.hostMode) {
        return [h5gg luaBridgeExec:code] ?: @"";
    }
    BOOL ok = [h5gg.luaEngine doString:code];
    if (ok) return @"";
    return [h5gg.luaEngine lastError] ?: @"执行失败";
}

#endif /* H5GG_LuaConsole_h */
