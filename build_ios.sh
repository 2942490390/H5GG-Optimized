#!/bin/bash
# H5GG 优化版 —— 纯 clang 交叉构建脚本（无需 Theos）
# 用法: IOS_SDK=/path/to/iPhoneOS13.7.sdk ./build_ios.sh
set -e

ROOT="$(cd "$(dirname "$0")" && pwd)"
SDK="${IOS_SDK:-/opt/ios-sdks/iPhoneOS13.7.sdk}"
LIBCXX="${LIBCXX_INCLUDE:-/tmp/libcxx-git/include}"
TARGET="arm64-apple-ios13.7"
MINVER="11.0"
BUILD="$ROOT/build/objects"
OUT="$ROOT/build/H5GG.dylib"
DEBDIR="$ROOT/build/deb"

if [ ! -d "$SDK" ]; then echo "找不到 iOS SDK: $SDK" >&2; exit 1; fi
CXXINC=""
if [ -f "$LIBCXX/algorithm" ]; then CXXINC="-nostdinc++ -isystem $LIBCXX"; fi
mkdir -p "$BUILD" "$DEBDIR/DEBIAN" "$DEBDIR/usr/lib"

BASE="clang -target $TARGET -isysroot $SDK -mios-version-min=$MINVER -fvisibility=hidden -O2 -w -Wno-everything $CXXINC"
OBJC="$BASE -std=c++11 -fobjc-arc -fobjc-runtime=ios-$MINVER"

echo "==> 清理旧目标文件"
rm -f "$BUILD"/*.o "$OUT"

echo "==> 编译源文件"
OBJ_LIST=""
compile() {
    local src="$1"; shift
    local obj="$BUILD/$(echo "$src" | tr '/' '_' | sed 's/\.[^.]*$//').o"
    echo "  CC $src"
    if ! "$@" -c "$ROOT/$src" -o "$obj"; then
        echo "编译失败: $src" >&2
        exit 1
    fi
    OBJ_LIST="$OBJ_LIST $obj"
}

# Objective-C++ / C++ 源文件
# 注意: gglua.mm 已通过 #include 合并进 Tweak.mm（头文件中含 @implementation），不可单独编译
# LuaBridge.mm: 宿主 Lua 桥接器（复刻 Sky Lua Console dylib 执行器原理），独立编译单元
for src in Tweak.mm LuaBridge.mm ldid-master/ldid.cpp; do
    compile "$src" $OBJC
done

# C 源文件（Lua 引擎 + lookup2）
for src in ldid-master/lookup2.c $(cd "$ROOT" && ls lua-src/*.c | grep -vE "lua-src/(lua|luac)\.c$"); do
    compile "$src" $BASE
done

echo "==> 链接 dylib"
$BASE -dynamiclib -fuse-ld=/usr/bin/ld64.lld-18 \
    -Wl,-platform_version,ios,$MINVER,13.7 \
    -Wl,-install_name,/usr/lib/H5GG.dylib \
    -framework Foundation -framework UIKit -framework JavaScriptCore \
    -framework CoreFoundation -framework SystemConfiguration \
    -framework CoreGraphics -framework QuartzCore -framework Security \
    -framework MobileCoreServices -lobjc -lc++ -lz \
    $OBJ_LIST -o "$OUT"

echo "==> 签名 (ldid)"
# 优先用系统 ldid；否则编译仓库自带的 ldid 作为主机工具
if command -v ldid >/dev/null 2>&1; then
    ldid -S "$OUT"
else
    printf 'int ldid_main(int, char**);\nint main(int argc, char** argv){ return ldid_main(argc, argv); }\n' > /tmp/ldidmain.cpp
    gcc -O2 -w -c "$ROOT/ldid-master/lookup2.c" -o /tmp/h5gg-lookup2.o \
        && g++ -O2 -w -DLDID_NOSMIME -DLDID_NOPLIST "$ROOT/ldid-master/ldid.cpp" /tmp/h5gg-lookup2.o /tmp/ldidmain.cpp -lcrypto -o /tmp/h5gg-ldid \
        && /tmp/h5gg-ldid -S "$OUT" \
        || echo "警告: ldid 签名失败，请在越狱设备上手动执行 ldid -S"
fi

echo "==> 打包 deb"
# [v16.1] 关键修复：deb 必须同时携带 dylib + 注入 plist，并一起放进
# /Library/MobileSubstrate/DynamicLibraries/，Substrate 才会按 Filter 把 dylib
# 注入目标 App。v15.x~v16.0 的 deb 只把 dylib 放到 /usr/lib/ 且没有 plist，
# 导致 Substrate 根本不注入任何进程 —— 表现为「卸载重装后游戏里完全没反应」。
MS="$DEBDIR/Library/MobileSubstrate/DynamicLibraries"
mkdir -p "$MS"
cp "$OUT" "$MS/H5GG.dylib"
cp "$OUT" "$DEBDIR/usr/lib/H5GG.dylib"   # 保留旧路径兼容
cat > "$MS/H5GG.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>Filter</key>
    <dict>
        <key>Bundles</key>
        <array>
            <string>com.netease.sky</string>
            <string>com.tgc.sky</string>
            <string>com.tgc.sky.ios</string>
            <string>com.test.h5gg</string>
        </array>
    </dict>
</dict>
</plist>
PLIST
cat > "$DEBDIR/DEBIAN/control" <<EOF
Package: com.test.h5gg.optimized
Name: H5GG Optimized (gglua + host Lua bridge)
Version: 16.1.0-studio
Architecture: iphoneos-arm
Depends: mobilesubstrate
Maintainer: H5GG-Optimized
Description: H5GG v15.4 Studio - iOS mod engine. v15.4 fixes: bridge candidate sheet now scrollable with readable rows (16 lua_State candidates no longer overlap/clip); theme deep/light/system detection fixed (use main-screen trait, persist choice) and liquid-glass tab pill slides with spring animation; nearby-search sheet remembers only last nearby input (not the exact-search value) and is empty on first use; memory jump scrolls to highlighted base row with animation; script run page adds native file picker for device .js/.html; online-URL/HTML input switched to async native prompt (fix WebThread deadlock freeze/crash); HTML runs as full-window swap and the float ball is re-brought to front so long-press returns to main UI. v15: lua bridge auto-recovery for stripped games (disassembly signature validation of sky profile offsets against Sky-iOS-Gold arm64 - gettop/settop/type verified) fixes bridge init failure on 光遇; VansonMod-style native iOS system colors (systemBlue/orange/green + dynamic labels); fixed Liquid Glass lag (cached UIVisualEffect, removed animated aurora blobs, thin material); fixed page freeze; memory browser range unbounded (512 rows + infinite paging, no 22-row cap); tap address opens edit-value dialog for all types (no longer jumps to address); console error fixed (host-mode detection no longer relies on global gLuaConsole); float ball rewritten (weak-captured timer, no retain cycle/leak, long-press returns to main UI and fully closes HTML runner); v14: nearby search cross-type chaining fix, script editor input restored, JSContext main-thread guards, multi-type live values, compact UI, Sky event templates; v13 gglua/GameGuardian parity and TrollStore tipa kept.
Section: Tweaks
EOF
chmod 0755 "$DEBDIR/usr/lib/H5GG.dylib" "$MS/H5GG.dylib"
chmod 0644 "$MS/H5GG.plist"
dpkg-deb -b -Zgzip "$DEBDIR" "$ROOT/build/com.test.h5gg.optimized_16.1.0-studio_iphoneos-arm.deb"

file "$OUT"
echo "构建完成:"
echo "  dylib: $OUT"
echo "  deb:   $ROOT/build/com.test.h5gg.optimized_16.1.0-studio_iphoneos-arm.deb"
