#!/bin/bash
# H5GG TrollStore 版打包（.tipa）
#
# 为什么要单独打包：
#   appstand/packages/TrollStore_H5GG.tipa 是上游 7.9 的成品，里面是旧的 H5GG.dylib，
#   装上去等于用回 v7.9 —— v10~v13 的所有修复都不会生效。
#   这个脚本用当前 build/H5GG.dylib 重新组装 app 并重新签名。
#
# 用法： ./build_trollstore.sh           （先跑 ./build_ios.sh）
# 产物： build/TrollStore_H5GG_<版本>.tipa
set -e

ROOT="$(cd "$(dirname "$0")" && pwd)"
VER="${H5GG_VERSION:-0.0.1}"
APP_SRC="$ROOT/packaging/appstand/H5GGApp_layout/Applications/h5ggapp.app"
STAGE="$ROOT/build/trollstore"
PAYLOAD="$STAGE/Payload"
APP="$PAYLOAD/h5ggapp.app"
TIPAQ="$ROOT/build/TrollStore_H5GG_${VER}.tipa"
LDID="${LDID:-$(command -v ldid || echo /tmp/h5gg-ldid)}"

if [ ! -f "$ROOT/build/H5GG.dylib" ]; then
    echo "缺少 build/H5GG.dylib，请先执行 ./build_ios.sh" >&2
    exit 1
fi
if [ ! -x "$APP_SRC/h5ggapp" ]; then
    echo "找不到宿主 app：$APP_SRC" >&2
    exit 1
fi
if [ ! -x "$LDID" ] && ! command -v "$LDID" >/dev/null 2>&1; then
    echo "找不到 ldid（ldid -S 是必须的，否则 TrollStore 拒绝安装）" >&2
    exit 1
fi

echo "==> 组装 Payload"
rm -rf "$STAGE"
mkdir -p "$APP"
cp -R "$APP_SRC/." "$APP/"
cp "$ROOT/build/H5GG.dylib" "$APP/H5GG.dylib"
chmod 0755 "$APP/h5ggapp" "$APP/H5GG.dylib"

echo "==> 更新 Info.plist 版本"
python3 - "$APP/Info.plist" "$VER" <<'PY'
import plistlib, sys
path, ver = sys.argv[1], sys.argv[2]
with open(path, 'rb') as f:
    d = plistlib.load(f)
d['CFBundleShortVersionString'] = ver
d['CFBundleVersion'] = str(int(ver.split('.')[0]) * 10000 + int(ver.split('.')[1]) * 100)
d['MinimumOSVersion'] = d.get('MinimumOSVersion', '12.0')
with open(path, 'wb') as f:
    plistlib.dump(d, f)
print('   ', d['CFBundleIdentifier'], d['CFBundleShortVersionString'], d['CFBundleVersion'])
PY

echo "==> 签名"
"$LDID" -S"$ROOT/packaging/app.entitlements" "$APP/h5ggapp"
"$LDID" -S "$APP/H5GG.dylib"

# tipa 就是"带 Payload/ 的 zip"；先删旧的再压，避免 zip 追加进旧条目
rm -f "$TIPAQ"
( cd "$STAGE" && zip -qry "$TIPAQ" Payload )

echo "==> 校验"
unzip -l "$TIPAQ" | tail -3
echo "TrollStore 包: $TIPAQ"
echo "  内含 H5GG.dylib: $(md5sum "$APP/H5GG.dylib" | cut -d' ' -f1)"
