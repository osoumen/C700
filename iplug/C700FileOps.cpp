// 編集中のプログラムへの音色の読み込みと書き出し、波形からの自動計算（C700FileOps.h 参照）。
// 処理は旧 GUI の C700GUI.cpp から移したもの。旧 GUI の EfxAccess の呼び出しは、
// プロパティは C700UIHost、BRR データとファイルパスはカーネルの呼び出しに置き換えている。
#include "C700Kernel.h"   // iPlug2 のヘッダより先に読み込む（C700Plugin.cpp 参照）
#include "C700FileOps.h"
#include "C700UIHost.h"

#include "RawBRRFile.h"
#include "PlistBRRFile.h"
#include "AudioFile.h"
#include "SPCFile.h"
#include "XIFile.h"
#include "FileAccess.h"
#include "brrcodec.h"
#if MAC
#include "czt.h"                // estimatebasefreq（vDSP を使う版）
#else
#include "noveclib/fft_czt.h"   // estimatebasefreq（Windows。旧 GUI の C700GUI.cpp と同じ）
#endif
#include "../MersenneTwister.h"   // iPlug2 にも同名のヘッダがあるので、C700 のものを明示する

#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

// ---------------------------------------------------------------------------
void C700FileOps::SetBRR(const unsigned char* data, int size)
{
  // 旧 GUI の EfxAccess::SetBRRData（VST 版）と同じ
  mKernel->SetBRRData(data, size);
}

void C700FileOps::SetFilePath(int propId, const char* path)
{
  // 旧 GUI の EfxAccess::SetFilePathProperty（VST 版）と同じ
  mKernel->SetPropertyPtrValue(propId, path, 0);
}

// ---------------------------------------------------------------------------
bool C700FileOps::LoadToCurrentProgram(const char* path, bool preemphasis)
{
  RawBRRFile brrfile(path, false);
  PlistBRRFile plbrrfile(path, false);
  AudioFile audiofile(path, false);
  SPCFile spcfile(path, false);

  brrfile.Load();
  if (brrfile.IsLoaded())
    return LoadFromBRR(&brrfile);

  plbrrfile.Load();
  if (plbrrfile.IsLoaded())
    return LoadFromPlistBRR(&plbrrfile);

  audiofile.Load();
  if (audiofile.IsLoaded())
    return LoadFromAudioFile(&audiofile, preemphasis);

  spcfile.Load();
  if (spcfile.IsLoaded())
    return LoadFromSPC(&spcfile);

  return false;
}

// ---------------------------------------------------------------------------
bool C700FileOps::LoadKhaos()
{
  // 乱数の初期化
  CMersenneTwister mersennetwister;
  mersennetwister.init_genrand((unsigned)time(NULL));
  // サンプル長を決める
  int blockNumMin = 1;
  int blockNumMax = 4;     // 仮
  int blockNum = mersennetwister.genrand_N(blockNumMax) + blockNumMin;
  BRRData brrData;
  brrData.size = blockNum * 9;    // 1ブロック=9バイト
  brrData.data = new unsigned char[brrData.size];
  for (int i = 0; i < brrData.size; i++)
  {
    brrData.data[i] = mersennetwister.genrand_N(256);
    if ((i % 9) == 0)
    {
      brrData.data[i] &= 0xfe;
      if (brrData.data[i] >= 0xd0)
      {
        brrData.data[i] &= 0x0f;
        brrData.data[i] |= 0xc0;
      }
    }
  }
  brrData.data[(blockNum - 1) * 9] |= 0x01;       // END bit
  SetBRR(brrData.data, brrData.size);

  // 名前を決める
  char instName[PROGRAMNAME_MAX_LEN];
  int nameLength = mersennetwister.genrand_N(brrData.size - 9) + 9;
  if (nameLength > PROGRAMNAME_MAX_LEN - 1)
    nameLength = PROGRAMNAME_MAX_LEN - 1;
  for (int i = 0; i < nameLength; i++)
    instName[i] = 0x20 + mersennetwister.genrand_N(0x5f);
  instName[nameLength] = 0;
  mHost->SetPropertyString(kAudioUnitCustomProperty_ProgramName, instName);

  delete[] brrData.data;

  mHost->SetPropertyValue(kAudioUnitCustomProperty_LoopPoint, 0);
  mHost->SetPropertyValue(kAudioUnitCustomProperty_Loop, 1.0f);
  mHost->SetPropertyValue(kAudioUnitCustomProperty_BaseKey, 69);
  mHost->SetPropertyValue(kAudioUnitCustomProperty_Rate, 32000);
  return true;
}

// ---------------------------------------------------------------------------
void C700FileOps::Unload()
{
  SetBRR(NULL, 0);
}

// ---------------------------------------------------------------------------
bool C700FileOps::LoadFromBRR(RawBRRFile* file)
{
  //RawBRRFileからデータを取得してエフェクタ側へ反映
  InstParams inst = *(file->GetLoadedInst());

  const BRRData* brr = inst.getBRRData();
  SetBRR(brr->data, brr->size);
  mHost->SetPropertyValue(kAudioUnitCustomProperty_LoopPoint, inst.lp);
  mHost->SetPropertyValue(kAudioUnitCustomProperty_Loop, inst.isLoop() ? 1.0f : .0f);

  unsigned int hasFlg = file->GetHasFlag();
  if (hasFlg & HAS_PGNAME) mHost->SetPropertyString(kAudioUnitCustomProperty_ProgramName, inst.pgname);
  if (hasFlg & HAS_RATE) mHost->SetPropertyValue(kAudioUnitCustomProperty_Rate, inst.rate);
  else
  {
    if (inst.isLoop())
    {
      double samplerate = 32000.0;
      short* buffer;
      int pitch;
      int length;
      buffer = new short[inst.brrSamples() * 2];
      brrdecode(inst.brrData(), buffer, inst.lp, 2);
      // ループを 2 回デコードし、フィルタの状態が定常になった 2 周目の 1 ループ分を解析する
      length = inst.brrSamples() - inst.brrLpSamples();
      pitch = estimatebasefreq(buffer + inst.brrSamples(), length);
      if (pitch > 0)
        samplerate = length / (double)pitch * 440.0 * pow(2.0, -9.0 / 12);
      delete[] buffer;
      mHost->SetPropertyValue(kAudioUnitCustomProperty_Rate, samplerate);
      inst.basekey = 60;
      hasFlg |= HAS_BASEKEY;
    }
  }
  if (hasFlg & HAS_BASEKEY) mHost->SetPropertyValue(kAudioUnitCustomProperty_BaseKey, inst.basekey);
  if (hasFlg & HAS_LOWKEY) mHost->SetPropertyValue(kAudioUnitCustomProperty_LowKey, inst.lowkey);
  if (hasFlg & HAS_HIGHKEY) mHost->SetPropertyValue(kAudioUnitCustomProperty_HighKey, inst.highkey);
  if (hasFlg & HAS_AR) mHost->SetPropertyValue(kAudioUnitCustomProperty_AR, inst.ar);
  if (hasFlg & HAS_DR) mHost->SetPropertyValue(kAudioUnitCustomProperty_DR, inst.dr);
  if (hasFlg & HAS_SL) mHost->SetPropertyValue(kAudioUnitCustomProperty_SL, inst.sl);
  if (hasFlg & HAS_SR1) mHost->SetPropertyValue(kAudioUnitCustomProperty_SR1, inst.sr1);
  if (hasFlg & HAS_SR2) mHost->SetPropertyValue(kAudioUnitCustomProperty_SR2, inst.sr2);
  if (hasFlg & HAS_VOLL) mHost->SetPropertyValue(kAudioUnitCustomProperty_VolL, inst.volL);
  if (hasFlg & HAS_VOLR) mHost->SetPropertyValue(kAudioUnitCustomProperty_VolR, inst.volR);
  if (hasFlg & HAS_ECHO) mHost->SetPropertyValue(kAudioUnitCustomProperty_Echo, inst.echo ? 1.0 : 0.f);
  if (hasFlg & HAS_BANK) mHost->SetPropertyValue(kAudioUnitCustomProperty_Bank, inst.bank);
  if (hasFlg & HAS_ISEMPHASIZED) mHost->SetPropertyValue(kAudioUnitCustomProperty_IsEmaphasized, inst.isEmphasized ? 1.0f : .0f);
  if (hasFlg & HAS_SOURCEFILE)
  {
    if (strlen(inst.sourceFile))
      SetFilePath(kAudioUnitCustomProperty_SourceFileRef, inst.sourceFile);
  }
  if (hasFlg & HAS_SUSTAINMODE) mHost->SetPropertyValue(kAudioUnitCustomProperty_SustainMode, inst.sustainMode ? 1.0f : .0f);
  if (hasFlg & HAS_MONOMODE) mHost->SetPropertyValue(kAudioUnitCustomProperty_MonoMode, inst.monoMode ? 1.0f : .0f);
  if (hasFlg & HAS_MONOLEGATO) mHost->SetPropertyValue(kAudioUnitCustomProperty_MonoLegato, inst.monoLegato ? 1.0f : .0f);
  if (hasFlg & HAS_PORTAMENTOON) mHost->SetPropertyValue(kAudioUnitCustomProperty_PortamentoOn, inst.portamentoOn ? 1.0f : .0f);
  if (hasFlg & HAS_PORTAMENTORATE) mHost->SetPropertyValue(kAudioUnitCustomProperty_PortamentoRate, inst.portamentoRate);
  if (hasFlg & HAS_NOTEONPRIORITY) mHost->SetPropertyValue(kAudioUnitCustomProperty_NoteOnPriority, inst.noteOnPriority);
  if (hasFlg & HAS_RELEASEPRIORITY) mHost->SetPropertyValue(kAudioUnitCustomProperty_ReleasePriority, inst.releasePriority);
  if (hasFlg & HAS_PMON) mHost->SetPropertyValue(kAudioUnitCustomProperty_PitchModulationOn, inst.pmOn ? 1.0f : .0f);
  if (hasFlg & HAS_NOISEON) mHost->SetPropertyValue(kAudioUnitCustomProperty_NoiseOn, inst.noiseOn ? 1.0f : .0f);

  return true;
}

// ---------------------------------------------------------------------------
bool C700FileOps::LoadFromPlistBRR(PlistBRRFile* file)
{
#if AU
  // 旧 AU 版と同じく、音色の辞書（PGDictionary）として読み込む
  const void* plist = file->GetPlistData();
  if (!plist)
    return false;
  mKernel->SetPropertyPtrValue(kAudioUnitCustomProperty_PGDictionary, plist, 0);
  mHost->SetPropertyValue(kAudioUnitCustomProperty_SustainMode, .0f);
  return true;
#else
  // 旧 VST 版と同じく、AU 版以外では読み込まない（カーネルの辞書の処理が AU 版にしかない）
  return false;
#endif
}

// ---------------------------------------------------------------------------
bool C700FileOps::LoadFromAudioFile(AudioFile* file, bool preemphasis)
{
  AudioFile::InstData inst;
  short* wavedata;
  long numSamples;
  BRRData brr;
  int looppoint;
  bool loop;
  int pad;

  //波形ファイルの情報を取得
  wavedata = file->GetAudioData();
  numSamples = file->GetLoadedSamples();
  file->GetInstData(&inst);

  if (preemphasis)
    emphasis(wavedata, numSamples);

  brr.data = new unsigned char[numSamples / 16 * 9 + 18];
  if (inst.loop)
    numSamples = inst.lp_end;
  looppoint = (inst.lp + 15) / 16 * 9;
  loop = inst.loop ? true : false;
  pad = 16 - (numSamples % 16);
  brr.size = brrencode(wavedata, brr.data, numSamples, loop, (looppoint / 9) * 16, pad);
  looppoint += pad / 16 * 9;

  //波形データを設定
  SetBRR(brr.data, brr.size);
  mHost->SetPropertyValue(kAudioUnitCustomProperty_Rate, inst.srcSamplerate);
  mHost->SetPropertyValue(kAudioUnitCustomProperty_BaseKey, inst.basekey);
  mHost->SetPropertyValue(kAudioUnitCustomProperty_LowKey, inst.lowkey);
  mHost->SetPropertyValue(kAudioUnitCustomProperty_HighKey, inst.highkey);
  mHost->SetPropertyValue(kAudioUnitCustomProperty_LoopPoint, looppoint);
  mHost->SetPropertyValue(kAudioUnitCustomProperty_Loop, loop ? 1.0f : .0f);

  //元波形データの情報をセットする
  SetFilePath(kAudioUnitCustomProperty_SourceFileRef, file->GetFilePath());
  mHost->SetPropertyValue(kAudioUnitCustomProperty_IsEmaphasized, preemphasis ? 1.0f : .0f);

  //拡張子を除いたファイル名をプログラム名に設定する
  char pgname[256];
  getFileNameDeletingPathExt(file->GetFilePath(), pgname, 256);
  mHost->SetPropertyString(kAudioUnitCustomProperty_ProgramName, pgname);

  delete[] brr.data;

  return true;
}

// ---------------------------------------------------------------------------
bool C700FileOps::LoadFromSPC(SPCFile* file)
{
  BRRData brr;
  double samplerate;
  int looppoint;
  bool loop;
  int pitch;
  int length;
  short* buffer;
  int cEditNum = 0;

  for (int i = 0; i < 128; i++)
  {
    brr.data = file->GetSampleIndex(i, &brr.size);
    if (brr.data == NULL) continue;

    looppoint = file->GetLoopSizeIndex(i);
    loop = looppoint >= 0 ? true : false;

    samplerate = 32000;
    if (loop)
    {
      buffer = new short[brr.samples() * 2];
      brrdecode(brr.data, buffer, looppoint, 2);
      // ループを 2 回デコードし、フィルタの状態が定常になった 2 周目の 1 ループ分を解析する
      length = (brr.size - looppoint) / 9 * 16;
      pitch = estimatebasefreq(buffer + brr.size / 9 * 16, length);
      if (pitch > 0)
        samplerate = length / (double)pitch * 440.0 * pow(2.0, -9.0 / 12);
      delete[] buffer;
    }

    mHost->SetPropertyValue(kAudioUnitCustomProperty_EditingProgram, cEditNum);
    SetBRR(brr.data, brr.size);
    mHost->SetPropertyValue(kAudioUnitCustomProperty_Rate, samplerate);
    mHost->SetPropertyValue(kAudioUnitCustomProperty_BaseKey, 60);
    mHost->SetPropertyValue(kAudioUnitCustomProperty_LowKey, 0);
    mHost->SetPropertyValue(kAudioUnitCustomProperty_HighKey, 127);
    mHost->SetPropertyValue(kAudioUnitCustomProperty_LoopPoint, looppoint);
    mHost->SetPropertyValue(kAudioUnitCustomProperty_Loop, loop ? 1.0f : .0f);

    //ファイルネームの処理
    char pgname[256];
    char filename[256];
    getFileNameDeletingPathExt(file->GetFilePath(), filename, 256);
    snprintf(pgname, 255, "%s#%02x", filename, i);
    mHost->SetPropertyString(kAudioUnitCustomProperty_ProgramName, pgname);

    cEditNum++;
  }

  return true;
}

// ---------------------------------------------------------------------------
bool C700FileOps::SaveBRR(const char* path)
{
  // 旧 GUI の EfxAccess::CreateBRRFileData（VST 版）と C700GUI::saveFromCurrentProgram
  const int editProg = (int)mHost->GetPropertyValue(kAudioUnitCustomProperty_EditingProgram);
  const InstParams* inst = mKernel->GetVP();
  if (!inst || !inst[editProg].hasBrrData())
    return false;
  RawBRRFile file(NULL, true);
  file.StoreInst(&inst[editProg]);
  file.SetFilePath(path);
  return file.Write();
}

bool C700FileOps::SaveXI(const char* path, double tempo)
{
  // 旧 GUI の EfxAccess::CreateXIFileData（VST 版）と C700GUI::saveFromCurrentProgramToXI
  XIFile file(NULL);
  file.SetDataFromChip(mKernel->GetDriver(), (int)mHost->GetPropertyValue(kAudioUnitCustomProperty_EditingProgram), tempo);
  if (!file.IsLoaded())
    return false;
  file.SetFilePath(path);
  return file.Write();
}

std::string C700FileOps::DefaultSaveName(const char* ext)
{
  if (mHost->GetBRRSampleCount() == 0)
    return std::string();
  char defaultName[PROGRAMNAME_MAX_LEN + 16];
  const std::string pgname = mHost->GetPropertyString(kAudioUnitCustomProperty_ProgramName);
  if (pgname.empty())
    snprintf(defaultName, sizeof(defaultName), "program_%03d.%s", (int)mHost->GetPropertyValue(kAudioUnitCustomProperty_EditingProgram), ext);
  else
    snprintf(defaultName, sizeof(defaultName), "%s.%s", pgname.c_str(), ext);
  return defaultName;
}

// ---------------------------------------------------------------------------
void C700FileOps::AutoCalcSampleRate()
{
  // 波形のサンプリングレートを検出
  const BRRData* brr = mKernel->GetBRRData();
  if (!brr || brr->data == NULL) return;

  int looppoint = (int)mHost->GetPropertyValue(kAudioUnitCustomProperty_LoopPoint);
  const bool hasLoop = looppoint != brr->size;
  if (!hasLoop)
    looppoint = 0;

  const int key = (int)mHost->GetPropertyValue(kAudioUnitCustomProperty_BaseKey);

  short* buffer = new short[brr->samples()];
  brrdecode(brr->data, buffer, 0, 0);
  const int length = (brr->size - looppoint) / 9 * 16;
  const int pitch = estimatebasefreq(buffer + looppoint / 9 * 16, length);
  // ループしない波形で周期性が見つからなかったとき (1) は変更しない
  if (pitch > (hasLoop ? 0 : 1))
  {
    const double samplerate = length / (double)pitch * 440.0 * pow(2.0, (key - 69.0) / 12);
    mHost->SetPropertyValue(kAudioUnitCustomProperty_Rate, samplerate);
  }
  delete[] buffer;
}

void C700FileOps::AutoCalcBaseKey()
{
  // 波形の基本ノートを検出
  const BRRData* brr = mKernel->GetBRRData();
  if (!brr || brr->data == NULL) return;

  int looppoint = (int)mHost->GetPropertyValue(kAudioUnitCustomProperty_LoopPoint);
  const bool hasLoop = looppoint != brr->size;
  if (!hasLoop)
    looppoint = 0;

  const double samplerate = mHost->GetPropertyValue(kAudioUnitCustomProperty_Rate);

  short* buffer = new short[brr->samples()];
  brrdecode(brr->data, buffer, 0, 0);
  const int length = (brr->size - looppoint) / 9 * 16;
  const int pitch = estimatebasefreq(buffer + looppoint / 9 * 16, length);
  // ループしない波形で周期性が見つからなかったとき (1) は変更しない
  if (pitch > (hasLoop ? 0 : 1))
  {
    const double freq = samplerate / (length / (double)pitch);
    int key = (int)floor(log(freq) * 17.312 - 36.376 + 0.5);
    if (key < 0) key = 0;
    if (key > 127) key = 127;
    mHost->SetPropertyValue(kAudioUnitCustomProperty_BaseKey, key);
  }
  delete[] buffer;
}
