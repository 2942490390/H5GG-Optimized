#!/bin/bash
# H5GG 优化版 —— 纯 clang 交叉构建脚本（无需 Theos）
# 用法: IOS_SDK=/path/to/iPhoneOS13.7.sdk ./build_ios.sh
set -e

ROOT="$(cd "$(dirname "$0")" && pwd)"
SDK="${IOS_SDK:-/opt/ios-sdks/iPhoneOS13.7.sdk}"
LIBCXX="${LIBCXX_INCLUDE:-/tmp/libcxx18}"
TARGET="arm64-apple-ios13.7"
MINVER="11.0"
BUILD="$ROOT/build/objects"
OUT="$ROOT/build/H5GG.dylib"
DEBDIR="$ROOT/build/deb"

if [ ! -d "$SDK" ]; then echo "找不到 iOS SDK: $SDK" >&2; exit 1; fi
CXXINC=""
if [ -f "$LIBCXX/algorithm" ]; then CXXINC="-nostdinc++ -isystem $LIBCXX"; fi
mkdir -p "$BUILD" "$DEBDIR/DEBIAN" "$DEBDIR/usr/lib" "$DEBDIR/usr/lib/H5GG"

BASE="clang -target $TARGET -isysroot $SDK -mios-version-min=$MINVER -fvisibility=hidden -O2 -w -Wno-everything -D_LIBCPP_PSTL_CPU_BACKEND_SERIAL $CXXINC"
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
    -framework Foundation -framework UIKit -framework JavaScriptCore -framework WebKit \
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
cp "$OUT" "$DEBDIR/usr/lib/H5GG.dylib"
# [v17] 事件模板数据（独立资源，方便日后更新维护，不写死在代码里）
cp "$ROOT/resources/SkyEvents.json" "$DEBDIR/usr/lib/H5GG/SkyEvents.json"
cat > "$DEBDIR/DEBIAN/control" <<EOF
Package: com.test.h5gg.optimized
Name: H5GG Optimized (gglua + host Lua bridge)
Version: 17.2.0-studio
Architecture: iphoneos-arm
Depends: mobilesubstrate
Maintainer: H5GG-Optimized
Description: H5GG v17.2 Studio - FIXES: (1) event templates lost all parameters - embedded JSON truncation checked char '0'(0x30) but incbin appends NUL byte 0x00, so NSJSONSerialization rejected trailing data and fell back to 12 parameterless events; now trims to last real '}' so all 1337 events with full params load. (2) h5gg object completely unusable in WKWebView - shim used JS short names but OC looked up NSSelectorFromString(api) while real selectors carry colon params / JSExportAs aliases; now a real JSContext injects h5ggEngine so JSExport handles alias/param/return conversion exactly like UIWebView. (3) white background on H5 pages - forced theme-colored CSS via documentStart user script. (4) removed in-page back button - returning now exclusively via long-press floating ball. v17.1: event-template tap crash + HTML runtime crash fixes. v17 Studio UI & UX overhaul. Bridge page: State field next to 5.3 chip, right work panel only on Home, compact header, helper removed, set-State auto-executes, bottom code area removed. Event templates: 1337 events searchable by Chinese/English, picker jumps to console and fills template. Console: taller code box, Clear-Input and Format. Script page: JS-Script/H5-Home buttons, HTML/JS/URL render in WKWebView inside floating panel (host game & ball visible, long-press ball to return). v16: exact Sky 0.16.8 no-hook direct chain. v15: auto-bootstrap & crash fixes.
Section: Tweaks
EOF
chmod 0755 "$DEBDIR/usr/lib/H5GG.dylib"
dpkg-deb -b -Zgzip "$DEBDIR" "$ROOT/build/com.test.h5gg.optimized_17.2.0-studio_iphoneos-arm.deb"

file "$OUT"
echo "构建完成:"
echo "  dylib: $OUT"
echo "  deb:   $ROOT/build/com.test.h5gg.optimized_17.2.0-studio_iphoneos-arm.deb"
