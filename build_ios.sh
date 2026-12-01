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
mkdir -p "$BUILD" "$DEBDIR/DEBIAN" "$DEBDIR/usr/lib"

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
cp "$OUT" "$DEBDIR/usr/lib/H5GG.dylib"
cat > "$DEBDIR/DEBIAN/control" <<EOF
Package: com.test.h5gg.optimized
Name: H5GG Optimized (gglua + host Lua bridge)
Version: 15.10.0-studio
Architecture: iphoneos-arm
Depends: mobilesubstrate
Maintainer: H5GG-Optimized
Description: H5GG v15.10 Studio - TRUE auto-connect, zero manual steps. FIX: in-process injection passed targetport=MACH_PORT_NULL/targetpid=0 to the bridge, so autoConnect mistook the game process for cross-process and short-circuited, while the bridge page guard (if targetpid==0 then return) skipped auto-connect entirely - users were forced to tap Init/Scan/Set manually. Now targetport/pid are normalized to mach_task_self()/getpid(), a background auto-bootstrap starts the moment the floating window is created (version detect -> function resolve -> game-singleton direct chain -> verify -> helpers), with timed retries until ready, idempotent across tabs. No clicking required. v15.9 CRASH FIX: detectLuaVersion no longer misidentifies the game as Lua 5.1 when dlsym hits H5GG's own embedded Lua 5.1 engine (version anchor 502.0 now takes priority); all lua_* function pointers belonging to H5GG itself are filtered out; autoConnect no longer overwrites a user-selected 5.2 with a mistaken 5.1; verify only reports success when truly validated. v15.8: one-tap auto-connect. v15.7: game-singleton direct chain restored. v15: lua bridge auto-recovery for stripped games via disassembly signature verification; VansonMod-style native iOS system colors; Liquid Glass lag fixed; memory browser unbounded; console error fixed; float ball rewritten. v14: nearby search chaining fix, script editor, JSContext guards. v13: gglua/GameGuardian parity and TrollStore tipa kept.
Section: Tweaks
EOF
chmod 0755 "$DEBDIR/usr/lib/H5GG.dylib"
dpkg-deb -b -Zgzip "$DEBDIR" "$ROOT/build/com.test.h5gg.optimized_15.10.0-studio_iphoneos-arm.deb"

file "$OUT"
echo "构建完成:"
echo "  dylib: $OUT"
echo "  deb:   $ROOT/build/com.test.h5gg.optimized_15.10.0-studio_iphoneos-arm.deb"
