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
  // 編集中のプログラムの BRR データ（波形表示用）。音色が無ければ data は nullptr。
  // 音色が変わると data のアドレスが変わる
  virtual void GetBRRData(const unsigned char** data, int* size) = 0;

  // 編集中のプログラムへの読み込みと書き出し、自動計算（C700FileOps）
  virtual bool LoadFileToCurrentProgram(const char* path, bool preemphasis) = 0;
  virtual void LoadKhaos() = 0;
  virtual void UnloadCurrentProgram() = 0;
  virtual bool SaveCurrentProgram(const char* path, bool asXI) = 0;
  virtual std::string DefaultSaveName(const char* ext) = 0;
  virtual void AutoCalcSampleRate() = 0;
  virtual void AutoCalcBaseKey() = 0;

  // spc/smc 書き出し用のプレイヤーコード（旧 GUI の EfxAccess::LoadSongPlayerCode）
  virtual bool LoadSongPlayerCode(const char* path) = 0;
};
