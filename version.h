#ifndef H5GG_VERSION_H
#define H5GG_VERSION_H

// 内部 API 兼容标记（仅供脚本 require(x) 比较，勿与对外版本号混淆）
// 对外发布的包 / tag / release / 界面显示统一为 0.0.1（见 H5GG_VERSION_STR）。
#define H5GG_VERSION 17.5
// 对外版本号：gg.VERSION / 界面显示 / 包名 / deb 版本统一引用，避免各处手写不一致
#define H5GG_VERSION_STR "0.0.1"

#endif
