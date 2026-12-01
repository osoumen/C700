// 編集中のプログラムへの音色の読み込みと書き出し、波形からの自動計算。
// 旧 GUI の C700GUI（loadToCurrentProgram* / saveFromCurrentProgram* / autocalc* / loadToCurrentProgramFromKhaos）と
// 同じ処理。旧 GUI は EfxAccess を通していたが、ここではカーネルを直接呼ぶ（UI スレッドから）。
#pragma once

#include <string>

class C700Kernel;
class C700UIHost;
class RawBRRFile;
class PlistBRRFile;
class AudioFile;
class SPCFile;

class C700FileOps
{
public:
  C700FileOps(C700Kernel* kernel, C700UIHost* host) : mKernel(kernel), mHost(host) {}

  // ファイルを読み込む。BRR（AddmusicM）、plist BRR（AU 版のみ）、AIFF/WAV など、SPC の順に試す。
  // SPC は中の音色をプログラム 0 から順に読み込む。preemphasis が true なら波形ファイルにプリエンファシスをかける
  bool LoadToCurrentProgram(const char* path, bool preemphasis);
  // ランダムな波形（Khaos）を作る
  bool LoadKhaos();
  // 音色を外す
  void Unload();

  // 書き出し。tempo は XI のエンベロープの計算に使う
  bool SaveBRR(const char* path);
  bool SaveXI(const char* path, double tempo);
  // 保存ダイアログの初期ファイル名（"<プログラム名>.<ext>"、無ければ "program_<番号>.<ext>"）。音色が無ければ空
  std::string DefaultSaveName(const char* ext);

  // 波形のループ部分から、サンプリングレート・基準キーを推定して設定する
  void AutoCalcSampleRate();
  void AutoCalcBaseKey();

private:
  bool LoadFromBRR(RawBRRFile* file);
  bool LoadFromPlistBRR(PlistBRRFile* file);
  bool LoadFromAudioFile(AudioFile* file, bool preemphasis);
  bool LoadFromSPC(SPCFile* file);
  void SetBRR(const unsigned char* data, int size);
  void SetFilePath(int propId, const char* path);

  C700Kernel* mKernel;
  C700UIHost* mHost;
};
