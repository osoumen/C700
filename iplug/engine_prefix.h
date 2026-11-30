// iPlug2 版のビルドで、C700 のエンジンのソースすべてに先に読み込ませるヘッダ。
// 旧ビルドではプレフィックスヘッダ（C700_Prefix*.pch）が vstgui.h を読み込み、そこから
// MAC マクロと標準ヘッダ、CoreFoundation が入っていた。GUI なしのビルドではそれをここで補う。
#pragma once

#ifdef __APPLE__
  #ifndef MAC
    #define MAC 1
  #endif
  #include <CoreFoundation/CoreFoundation.h>
  #include <CoreServices/CoreServices.h>   // EndianU32_LtoN などのため
#endif

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

// iPlug2 の VST3 版のビルドでは、VST3 SDK のために RELEASE=1 がコマンドラインで定義される。
// C700DSP.h のエンベロープの列挙子 RELEASE と衝突するので、C700 のソースでは外す。
// （SDK 側では RELEASE はインライン化の指定にしか使われていない）
#ifdef RELEASE
  #undef RELEASE
#endif

#ifndef PATH_LEN_MAX
  #define PATH_LEN_MAX 1024
#endif
