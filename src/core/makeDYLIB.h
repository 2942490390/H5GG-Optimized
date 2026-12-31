//
//  makeDYLIB.h
//  h5gg
//
//  Created by admin on 24/4/2022.
//

#ifndef makeDYLIB_h
#define makeDYLIB_h

#include "incbin.h"
#include <sys/stat.h>
#include <libgen.h>
#include <string.h>

INCBIN(H5ICON_STUB_FILE, "resources/H5ICON_STUB_FILE");
INCBIN(H5MENU_STUB_FILE, "resources/H5MENU_STUB_FILE");

NSString* makeDYLIB(NSString* iconfile, NSString* htmlurl)
{
    struct dl_info di={0};
    dladdr((void*)makeDYLIB, &di);
    
    NSString* libpath = [NSString stringWithUTF8String:di.dli_fname];
    
    NSMutableData* dylib = [NSMutableData dataWithContentsOfFile:libpath];
    if(!dylib)
        return [NSString stringWithFormat:Localized(@"制作失败\n\n无法读取文件:\n%@"), libpath];
    
    NSData* icon = [NSData dataWithContentsOfFile:iconfile];
    if(!icon)
        return [NSString stringWithFormat:Localized(@"制作失败\n\n无法读取文件:\n%@"), iconfile];
    
    NSData* html = [NSData dataWithContentsOfFile:htmlurl];
    if(!html)
        return [NSString stringWithFormat:Localized(@"制作失败\n\n无法读取文件:\n%@"), htmlurl];
        
    
    if(icon.length>=gH5ICON_STUB_FILESize)
        return Localized(@"制作失败\n\n图标文件超过512KB");
    
    if(html.length>=gH5MENU_STUB_FILESize)
        return Localized(@"制作失败\n\nH5文件超过2MB");
    
    // [v0.0.1] 只接受原版 stubbing dylib：检测 INCBIN 占位标记（不依赖 NSString.hash）
    const char* iconStub = (const char*)gH5ICON_STUB_FILEData;
    const char* htmlStub = (const char*)gH5MENU_STUB_FILEData;
    if(strncmp(iconStub, "H5ICON_STUB_FILE", 16) != 0 ||
       strncmp(htmlStub, "H5MENU_STUB_FILE", 16) != 0)
        return Localized(@"制作失败\n\n当前已经是定制版本, 请使用原版H5GG制作插件");
    
    // [v0.0.1] 用运行时符号地址减去 dylib 加载基址得到 stub 在文件中的精确偏移，
    // 避免 rangeOfData 搜字符串误命中符号表里的 "H5MENU_STUB_FILEData" 等符号名。
    uintptr_t baseAddr = (uintptr_t)di.dli_fbase;
    uintptr_t iconOff = (uintptr_t)gH5ICON_STUB_FILEData - baseAddr;
    uintptr_t htmlOff = (uintptr_t)gH5MENU_STUB_FILEData - baseAddr;
    if(iconOff + gH5ICON_STUB_FILESize > dylib.length ||
       htmlOff + gH5MENU_STUB_FILESize > dylib.length)
        return Localized(@"制作失败\n\n无法定位dylib内置占位区");
    
    // 先校验文件内偏移处确实是原版标记
    const uint8_t* iconBytes = (const uint8_t*)dylib.bytes;
    if(memcmp(iconBytes + iconOff, "H5ICON_STUB_FILE", 16) != 0 ||
       memcmp(iconBytes + htmlOff, "H5MENU_STUB_FILE", 16) != 0)
        return Localized(@"制作失败\n\n当前已经是定制版本, 请使用原版H5GG制作插件");
    
    // 整块占位区先清零，再写入用户数据，确保尾部不残留原标记与其它字节
    memset((uint8_t*)dylib.mutableBytes + iconOff, 0, gH5ICON_STUB_FILESize);
    memset((uint8_t*)dylib.mutableBytes + htmlOff, 0, gH5MENU_STUB_FILESize);
    [dylib replaceBytesInRange:NSMakeRange(iconOff, icon.length) withBytes:icon.bytes];
    [dylib replaceBytesInRange:NSMakeRange(htmlOff, html.length) withBytes:html.bytes];
    
    NSString* savePath = [NSString stringWithFormat:@"%@/Documents/H5GG.dylib", NSHomeDirectory()];
    
    if(access(dirname((char*)savePath.UTF8String), W_OK)!=0 && (g_systemapp_runmode || g_standalone_runmode))
        savePath = @"/var/tmp/H5GG.dylib"; /* var/mobile/Documents 可能为root所有而写入失败 */
    
    NSError* error=nil;
    if(![dylib writeToFile:savePath options:0 error:&error])
        return [NSString stringWithFormat:Localized(@"制作失败\n\n无法写入文件到%@\n\n%@"), savePath, error];
    
    int ldid_main(int argc, char *argv[]);
    const char* ldidargs[] = {"ldid", "-S", savePath.UTF8String};
    ldid_main(sizeof(ldidargs)/sizeof(ldidargs[0]), (char**)ldidargs);
    
    return [NSString stringWithFormat:
            Localized(@"制作成功!\n\n专属H5GG.dylib已生成在当前App的Documents数据目录:\n%@"), savePath];
}


// [v0.0.1] 原版 stub 判定：INCBIN 占位区为 "H5MENU_STUB_FILE"/"H5ICON_STUB_FILE"
// 标记 + 后续全 0；定制版由 makeDYLIB 整块清零后写入用户 HTML/图标，标记必然被破坏。
// 不依赖 NSString.hash —— 那是 iOS 实现细节，跨系统版本不可靠，正是"定制 dylib
// 仍弹出 H5GG 原生搜索工具窗口"的根因。
static inline BOOL H5GGStubIsPristine(const void* data, size_t size, const char* marker)
{
    if (!data) return NO;
    size_t mlen = strlen(marker);
    if (size <= mlen) return NO;
    const uint8_t* p = (const uint8_t*)data;
    if (memcmp(p, marker, mlen) != 0) return NO;
    size_t checkLen = size - mlen;
    if (checkLen > 64) checkLen = 64;
    for (size_t i = 0; i < checkLen; i++) {
        if (p[mlen + i] != 0) return NO;
    }
    return YES;
}

static inline BOOL H5GGIsCustomDylib(void)
{
    if (!H5GGStubIsPristine(gH5MENU_STUB_FILEData, gH5MENU_STUB_FILESize, "H5MENU_STUB_FILE")) return YES;
    if (!H5GGStubIsPristine(gH5ICON_STUB_FILEData, gH5ICON_STUB_FILESize, "H5ICON_STUB_FILE")) return YES;
    return NO;
}

#endif /* makeDYLIB_h */
