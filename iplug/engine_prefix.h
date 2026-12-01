// iPlug2 版のビルドで、C700 のエンジンのソースすべてに先に読み込ませるヘッダ。
// 旧ビルドではプレフィックスヘッダ（C700_Prefix*.pch）が vstgui.h を読み込み、そこから
// MAC マクロと標準ヘッダ、CoreFoundation（Windows では windows.h）が入っていた。iPlug2 版ではそれをここで補う。
#pragma once

#ifdef __APPLE__
  #ifndef MAC
    #define MAC 1
  #endif
  #include <CoreFoundation/CoreFoundation.h>
  #include <CoreServices/CoreServices.h>   // EndianU32_LtoN などのため
#endif

#ifdef _WIN32
  // 旧 Windows 版のプレフィックスヘッダ（C700_Prefix_VST.pch の Windows 側）は、vstgui.h 経由で windows.h を読み込み、
  // エンディアン変換のマクロを何もしないものとして定義していた（Windows はリトルエンディアン）。
  // NOMINMAX: windows.h の min / max マクロが iPlug2 や標準ライブラリと衝突するので外す（エンジンは使っていない）
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #ifndef _CRT_SECURE_NO_DEPRECATE
    #define _CRT_SECURE_NO_DEPRECATE 1
  #endif
  #include <windows.h>
  #define EndianU16_NtoL(a) (a)
  #define EndianS16_NtoL(a) (a)
  #define EndianU32_NtoL(a) (a)
  #define EndianU16_LtoN(a) (a)
  #define EndianS16_LtoN(a) (a)
  #define EndianU32_LtoN(a) (a)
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
