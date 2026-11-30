// GUI からエンジン（C700Kernel）のプロパティを読み書きするためのインターフェース。
// 旧 GUI の EfxAccess と同じく、UI スレッドからカーネルを直接呼ぶ。C700Plugin が実装する。
// カーネル側の変化は、GUI の部品が描画のたびに値を読み直して検出する（C700Controls.h の PropertyBound）。
#pragma once

#include <string>

class C700UIHost
{
public:
  virtual ~C700UIHost() {}

  // 数値のプロパティ（kAudioUnitCustomProperty_*）。double 型のもの（Rate など）もそのまま扱う
  virtual double GetPropertyValue(int propId) = 0;
  virtual void SetPropertyValue(int propId, double value) = 0;

  // 文字列のプロパティ（ProgramName など）
  virtual std::string GetPropertyString(int propId) = 0;
  virtual void SetPropertyString(int propId, const char* str) = 0;

  // 編集中のプログラムの BRR のサンプル数（音色が無ければ 0）
  virtual int GetBRRSampleCount() = 0;
};
