//
//  LuaConsole.h
//  H5GG 优化版 —— dylib 内原生 Lua 调试控制台（v10 重做）
//
//  v9 的问题：H5GGConsoleVC 用 initWithFrame:CGRectZero 创建，
//  构造函数里按 self.frame.size.width 计算子视图坐标 → 全是负宽度/零高度，
//  页面只剩一块黑底（截图里的"控制台显示异常"）。
//
//  v10：所有子视图改为 layoutSubviews 里按实际 bounds 排布，
//  既可嵌入 Tab（embedded=YES，隐藏关闭/全屏），也可浮窗显示。
//

#ifndef H5GG_LuaConsole_h
#define H5GG_LuaConsole_h

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

extern h5ggEngine* h5gg;

void H5GGShowLuaConsole(void);
void H5GGHideLuaConsole(void);
NSString* H5GGLuaConsoleExec(NSString* code);

@interface H5GGLuaConsoleView : UIView <UITextViewDelegate>
@property (nonatomic, strong) UITextView* codeView;
@property (nonatomic, strong) UITextView* outputView;
@property (nonatomic, strong) UISegmentedControl* modeSwitch;
@property (nonatomic, strong) UIButton* runBtn;
@property (nonatomic, strong) UIButton* clearBtn;
@property (nonatomic, strong) UIButton* closeBtn;
@property (nonatomic, strong) UIButton* fullBtn;
@property (nonatomic, strong) UILabel* titleLabel;
@property (nonatomic, strong) NSMutableArray<NSString*>* history;
@property (nonatomic, assign) NSInteger historyIndex;
@property (nonatomic, assign) BOOL hostMode;
@property (nonatomic, assign) BOOL embedded;
@end

static H5GGLuaConsoleView* gLuaConsole = nil;
static UIWindow* gLuaConsoleWindow = nil;

@implementation H5GGLuaConsoleView

- (instancetype)initWithFrame:(CGRect)frame
{
    if (self = [super initWithFrame:frame]) {
        self.backgroundColor = [[H5GGTheme bg] colorWithAlphaComponent:0.96];
        self.layer.cornerRadius = 12;
        self.layer.borderColor = [[H5GGTheme accent2] colorWithAlphaComponent:0.35].CGColor;
        self.layer.borderWidth = 0.8;
        self.clipsToBounds = YES;
        self.history = [NSMutableArray array];
        self.historyIndex = -1;

        self.titleLabel = [[UILabel alloc] init];
        self.titleLabel.text = @"Lua Console";
        self.titleLabel.font = [H5GGTheme font:11.5 bold:YES];
        self.titleLabel.textColor = [H5GGTheme accent2];
        [self addSubview:self.titleLabel];

        self.runBtn = [self smallBtn:@"执行 ▶" bg:[H5GGTheme accent]];
        [self.runBtn addTarget:self action:@selector(runCode) forControlEvents:UIControlEventTouchUpInside];

        self.clearBtn = [self smallBtn:@"清屏" bg:[H5GGTheme card2]];
        [self.clearBtn addTarget:self action:@selector(clearOutput) forControlEvents:UIControlEventTouchUpInside];

        self.fullBtn = [self smallBtn:@"浮窗" bg:[H5GGTheme card2]];
        [self.fullBtn addTarget:self action:@selector(toggleFull) forControlEvents:UIControlEventTouchUpInside];

        self.closeBtn = [self smallBtn:@"✕" bg:[H5GGTheme card2]];
        [self.closeBtn addTarget:self action:@selector(closeConsole) forControlEvents:UIControlEventTouchUpInside];

        self.modeSwitch = [[UISegmentedControl alloc] initWithItems:@[@"gg.* 内嵌", @"宿主 Lua"]];
        self.modeSwitch.selectedSegmentIndex = 0;
        self.modeSwitch.tintColor = [H5GGTheme accent];
        if (@available(iOS 13.0, *)) {
            self.modeSwitch.selectedSegmentTintColor = [H5GGTheme accent];
            [self.modeSwitch setTitleTextAttributes:@{NSForegroundColorAttributeName:[UIColor whiteColor],
                                                      NSFontAttributeName:[H5GGTheme font:9.5 bold:YES]}
                                           forState:UIControlStateSelected];
            [self.modeSwitch setTitleTextAttributes:@{NSForegroundColorAttributeName:[H5GGTheme text2],
                                                      NSFontAttributeName:[H5GGTheme font:9.5 bold:NO]}
                                           forState:UIControlStateNormal];
        }
        [self.modeSwitch addTarget:self action:@selector(modeChanged:) forControlEvents:UIControlEventValueChanged];
        [self addSubview:self.modeSwitch];

        self.codeView = [[UITextView alloc] init];
        self.codeView.backgroundColor = [H5GGTheme card];
        self.codeView.textColor = [H5GGTheme text];
        self.codeView.font = [H5GGTheme mono:11 bold:NO];
        self.codeView.text = @"print('hello from H5GG Lua', gg and gg.version())";
        self.codeView.delegate = self;
        self.codeView.autocapitalizationType = UITextAutocapitalizationTypeNone;
        self.codeView.autocorrectionType = UITextAutocorrectionTypeNo;
        self.codeView.spellCheckingType = UITextSpellCheckingTypeNo;
        self.codeView.layer.cornerRadius = 8;
        self.codeView.textContainerInset = UIEdgeInsetsMake(6, 6, 6, 6);
        [self addSubview:self.codeView];

        self.outputView = [[UITextView alloc] init];
        // v12：输出区用与面板一致的实色底（浅色主题下也是浅底深字），
        // 字号 10 → 11，行距拉开，长输出长时间盯着也不费眼。
        self.outputView.backgroundColor = [H5GGTheme isDark]
            ? [UIColor colorWithRed:0.035 green:0.043 blue:0.063 alpha:1.0]
            : [UIColor colorWithWhite:0.99 alpha:1.0];
        self.outputView.textColor = [H5GGTheme text];
        self.outputView.font = [H5GGTheme mono:11 bold:NO];
        self.outputView.editable = NO;
        self.outputView.layer.cornerRadius = 8;
        self.outputView.textContainerInset = UIEdgeInsetsMake(6, 6, 6, 6);
        self.outputView.text = @"";
        [self addSubview:self.outputView];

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

- (UIButton*)smallBtn:(NSString*)title bg:(UIColor*)bg
{
    UIButton* b = [UIButton buttonWithType:UIButtonTypeCustom];
    [b setTitle:title forState:UIControlStateNormal];
    b.titleLabel.font = [H5GGTheme font:10 bold:YES];
    b.backgroundColor = bg;
    [b setTitleColor:H5GGAdaptiveText(bg) forState:UIControlStateNormal];
    b.layer.cornerRadius = 7;
    b.layer.masksToBounds = YES;
    [self addSubview:b];
    return b;
}

- (void)setEmbedded:(BOOL)embedded
{
    _embedded = embedded;
    self.closeBtn.hidden = embedded;
    self.fullBtn.hidden = embedded;
    self.layer.cornerRadius = embedded ? 10 : 12;
    [self setNeedsLayout];
}

- (void)layoutSubviews
{
    [super layoutSubviews];
    CGFloat w = self.bounds.size.width, h = self.bounds.size.height, pad = 8;
    CGFloat y = 6;

    self.titleLabel.frame = CGRectMake(pad + 2, y + 3, 120, 16);
    CGFloat bw = 46, bh = 24;
    CGFloat bx = w - pad;
    if (!self.embedded) {
        bx -= 26;
        self.closeBtn.frame = CGRectMake(bx, y, 26, bh);
        bx -= (bw + 4);
        self.fullBtn.frame = CGRectMake(bx, y, bw, bh);
        bx -= (bw + 4);
    } else {
        self.closeBtn.frame = CGRectZero;
        self.fullBtn.frame = CGRectZero;
    }
    self.clearBtn.frame = CGRectMake(bx - bw, y, bw, bh);
    bx -= (bw + 4);
    self.runBtn.frame = CGRectMake(bx - bw - 4, y, bw + 4, bh);
    y += bh + 4;

    self.modeSwitch.frame = CGRectMake(pad, y, MIN(220, w - 2*pad), 24);
    y += 28;

    CGFloat rest = MAX(80, h - y - pad);
    CGFloat codeH = MAX(54, rest * 0.36);
    self.codeView.frame = CGRectMake(pad, y, w - 2*pad, codeH);
    y += codeH + 5;
    self.outputView.frame = CGRectMake(pad, y, w - 2*pad, MAX(40, h - y - pad));
}

- (void)appendLine:(NSString*)line isError:(BOOL)isError
{
    NSString* prefix = isError ? @"✗ " : @"› ";
    NSString* text = [NSString stringWithFormat:@"%@%@\n", prefix, line ?: @""];
    NSMutableAttributedString* attr = [[NSMutableAttributedString alloc] initWithAttributedString:self.outputView.attributedText ?: [[NSAttributedString alloc] initWithString:@""]];
    UIColor* c = isError ? [H5GGTheme danger] : [H5GGTheme text2];
    [attr appendAttributedString:[[NSAttributedString alloc] initWithString:text
        attributes:@{NSForegroundColorAttributeName: c, NSFontAttributeName: self.outputView.font}]];
    if (attr.length > 20000) {
        attr = [[NSMutableAttributedString alloc] initWithAttributedString:
                [attr attributedSubstringFromRange:NSMakeRange(attr.length - 12000, 12000)]];
    }
    self.outputView.attributedText = attr;
    if (self.outputView.text.length > 1)
        [self.outputView scrollRangeToVisible:NSMakeRange(self.outputView.text.length - 1, 1)];
}

- (void)modeChanged:(UISegmentedControl*)seg
{
    self.hostMode = (seg.selectedSegmentIndex == 1);
    if (self.hostMode) {
        self.codeView.text = @"local e = game:eventBarn():AddEventByMetaName('AvatarChargeEnergy')\ne:addAmount(1.0); e:duration(1.0); e:chargeBreath(true); e:Start(0)";
        [self appendLine:@"已切换到宿主游戏 Lua（需先完成桥接初始化）" isError:NO];
    } else {
        self.codeView.text = @"print('hello from H5GG Lua', gg and gg.version())";
        [self appendLine:@"已切换到内嵌 gg.* 引擎" isError:NO];
    }
}

- (void)runCode
{
    NSString* code = self.codeView.text ?: @"";
    if (!code.length) { [self appendLine:@"代码为空" isError:YES]; return; }
    if (!h5gg) { [self appendLine:@"引擎未初始化" isError:YES]; return; }
    [self.history addObject:code];
    self.historyIndex = self.history.count - 1;

    if (self.hostMode) {
        // [v15] 修复控制台报错：旧版这里调用 H5GGLuaConsoleExec()，而该函数内部用
        // 全局 gLuaConsole.hostMode 判断模式——嵌入在原生 Tab 里的控制台并不是
        // gLuaConsole，导致模式判断错位、宿主 Lua 代码被送进内嵌 gg 引擎而报错。
        // 直接用当前实例的 hostMode 决定，并直接走桥接执行，彻底消除错判。
        NSString* err = nil;
        @try {
            err = [h5gg luaBridgeExec:code];
        } @catch (NSException* e) {
            err = [NSString stringWithFormat:@"异常: %@", e.reason ?: @"unknown"];
        }
        if (!h5gg.targetpid && !err.length)
            err = @"未选择目标进程，或桥接未初始化（请到「桥接」页点初始化/扫描/设置State）";
        if (err.length) [self appendLine:err isError:YES];
        else [self appendLine:@"宿主 Lua 执行成功" isError:NO];
    } else {
        BOOL ok = NO;
        @try { ok = [h5gg.luaEngine doString:code]; }
        @catch (NSException* e) { [self appendLine:[NSString stringWithFormat:@"异常: %@", e.reason] isError:YES]; return; }
        // [v12] 修复"执行成功却弹出一行红字"：lastError 是上一次失败留下的，
        // 成功时不能再把它当结果打印出来。
        if (ok) {
            [self appendLine:@"执行成功" isError:NO];
        } else {
            NSString* err = [h5gg.luaEngine lastError];
            [self appendLine:(err.length ? err : @"执行失败（无错误信息）") isError:YES];
        }
    }
}

- (void)clearOutput { self.outputView.text = @""; }

- (void)closeConsole
{
    if (self.embedded) return;
    H5GGHideLuaConsole();
}

- (void)toggleFull
{
    if (self.embedded) {
        // 嵌入态：弹出独立浮窗控制台
        H5GGShowLuaConsole();
        return;
    }
    [UIView animateWithDuration:0.2 animations:^{
        CGRect s = gLuaConsoleWindow.bounds;
        self.frame = CGRectMake(8, 30, s.size.width - 16, s.size.height - 40);
    }];
}

- (BOOL)textView:(UITextView*)textView shouldChangeTextInRange:(NSRange)range replacementText:(NSString*)text
{
    // 回车执行 Ctrl/Cmd 由外接键盘触发；这里保留换行，避免无法写多行
    return YES;
}

@end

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
    // [v15] 宿主模式判断不再依赖全局 gLuaConsole（嵌入控制台不是它）。
    // 只要桥接函数已就绪就走宿主 Lua；这由 H5GGLuaBridge 自身状态决定，准确可靠。
    NSDictionary* st = [h5gg luaBridgeStatus];
    if ([[st objectForKey:@"functionsReady"] boolValue])
        return [h5gg luaBridgeExec:code] ?: @"";
    BOOL ok = NO;
    @try { ok = [h5gg.luaEngine doString:code]; }
    @catch (NSException* e) { return [NSString stringWithFormat:@"异常: %@", e.reason ?: @"unknown"]; }
    if (ok) return @"";
    return [h5gg.luaEngine lastError] ?: @"执行失败";
}

#endif /* H5GG_LuaConsole_h */
