ARCHS = arm64

TARGET = iphone:13.7:11.4

THEOS_DEVICE_IP = iphoneX.local

THEOS_PLATFORM_DEB_COMPRESSION_TYPE = gzip

DEBUG=0
STRIP=1
FINALPACKAGE=1

include $(THEOS)/makefiles/common.mk


TWEAK_NAME = H5GG

# gglua.mm 已由 Tweak.mm 末尾 #include（避免头文件中 @implementation 重复定义）
# 新增 Lua 5.3.6 引擎源码
H5GG_FILES = Tweak.mm \
             lua-src/lapi.c lua-src/lauxlib.c lua-src/lbaselib.c lua-src/lbitlib.c \
             lua-src/lcode.c lua-src/lcorolib.c lua-src/lctype.c lua-src/ldblib.c \
             lua-src/ldebug.c lua-src/ldo.c lua-src/ldump.c lua-src/lfunc.c \
             lua-src/lgc.c lua-src/linit.c lua-src/liolib.c lua-src/llex.c \
             lua-src/lmathlib.c lua-src/lmem.c lua-src/loadlib.c lua-src/lobject.c \
             lua-src/lopcodes.c lua-src/loslib.c lua-src/lparser.c lua-src/lstate.c \
             lua-src/lstring.c lua-src/lstrlib.c lua-src/ltable.c lua-src/ltablib.c \
             lua-src/ltm.c lua-src/lundump.c lua-src/lvm.c lua-src/lzio.c \
             ldid-master/ldid.cpp ldid-master/lookup2.c

H5GG_CFLAGS = -fobjc-arc -fvisibility=hidden
H5GG_CCFLAGS = -fobjc-arc -fvisibility=hidden -std=c++11 -O2
H5GG_LOGOS_DEFAULT_GENERATOR = internal

include $(THEOS_MAKE_PATH)/tweak.mk

clean::
	rm -rf ./packages/*

