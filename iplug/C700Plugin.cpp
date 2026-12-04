// C700 の iPlug2 版（GUI なしの試作）。
// C700 のヘッダは iPlug2 のヘッダより先に読み込む（VST3 SDK が RELEASE マクロを定義し直すため。engine_prefix.h 参照）
#include "C700Kernel.h"
#include "C700Plugin.h"
#include "C700FileOps.h"
#include "C700UI.h"
#include "IPlug_include_in_plug_src.h"

#include <cstring>

C700Plugin::C700Plugin(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumberOfParameters, 1))
{
  // パラメータの番号・範囲・初期値は旧版と同じ（C700Parameters の表）。
  // 正規化は旧 VST2 版と同じく線形（min + n * (max - min)）。
  for (int i = 0; i < kNumberOfParameters; i++)
  {
    GetParam(i)->InitDouble(C700Kernel::GetParameterName(i),
                            C700Kernel::GetParameterDefault(i),
                            C700Kernel::GetParameterMin(i),
                            C700Kernel::GetParameterMax(i),
                            0.000001);
  }

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };
  mLayoutFunc = [&](iplug::igraphics::IGraphics* pGraphics) {
    if (pGraphics->NControls())
      return;
    C700BuildUI(pGraphics, this);
  };
#endif

  createPropertyParamMap(mPropertyParams);
  mKernel = new C700Kernel();
  mFileOps = new C700FileOps(mKernel, this);
  mKernel->SetParameterSetFunc(ParameterSetFunc, this);
  // カーネルは通知先が未設定かを確かめずに呼ぶところがある（SetBRRData など）ので、必ず設定する
  mKernel->SetPropertyNotifyFunc(PropertyNotifyFunc, this);

  for (int i = 0; i < kNumberOfParameters; i++)
    OnParamChange(i);

#if !defined AU_API
  // 旧 VST2 版はコンストラクタで内蔵の音色を読み込んでいた（旧 AU 版は読み込まない）
  mKernel->SelectPreset(1);
#endif
}

C700Plugin::~C700Plugin()
{
  delete mFileOps;
  delete mKernel;
}

void C700Plugin::OnReset()
{
  mKernel->SetSampleRate(GetSampleRate());
  UpdateLatency();
}

void C700Plugin::OnParamChange(int paramIdx)
{
  mKernel->SetParameter(paramIdx, static_cast<float>(GetParam(paramIdx)->Value()));

  if (paramIdx == kParam_alwaysDelayNote)
    UpdateLatency();
}

// レイテンシ（発音を遅らせる時間）をホストに知らせる。値が変わったときだけ知らせる。
// iPlug2 の SetLatency は、VST3 では値が同じでも毎回 restartComponent(kLatencyChanged) を送る。Cubase はそれを受けると
// 処理を止めて設定し直し（setProcessing / setupProcessing）、そこから OnReset が呼ばれてまた送る、を繰り返していた
// （Cubase の UI が重くなる）
void C700Plugin::UpdateLatency()
{
  const int latency = static_cast<int>(mKernel->GetProcessDelayTime() * GetSampleRate());
  if (latency != GetLatency())
    SetLatency(latency);
}

// ---------------------------------------------------------------------------
// C700UIHost

double C700Plugin::GetPropertyValue(int propId)
{
  auto it = mPropertyParams.find(propId);
  if (it != mPropertyParams.end() && it->second.dataType == propertyDataTypeDouble)
    return mKernel->GetPropertyDoubleValue(propId);
  return mKernel->GetPropertyValue(propId);
}

void C700Plugin::SetPropertyValue(int propId, double value)
{
  auto it = mPropertyParams.find(propId);
  if (it != mPropertyParams.end() && it->second.dataType == propertyDataTypeDouble)
    mKernel->SetPropertyDoubleValue(propId, value);
  else
    mKernel->SetPropertyValue(propId, static_cast<float>(value));
}

std::string C700Plugin::GetPropertyString(int propId)
{
  const char* str = static_cast<const char*>(mKernel->GetPropertyPtrValue(propId));
  return str ? std::string(str) : std::string();
}

void C700Plugin::SetPropertyString(int propId, const char* str)
{
  if (!str)
    str = "";
  mKernel->SetPropertyPtrValue(propId, str, static_cast<int>(strlen(str)) + 1);
}

int C700Plugin::GetBRRSampleCount()
{
  const BRRData* brr = mKernel->GetBRRData();
  return (brr && brr->data) ? brr->samples() : 0;
}

void C700Plugin::GetBRRData(const unsigned char** data, int* size)
{
  const BRRData* brr = mKernel->GetBRRData();
  *data = brr ? brr->data : nullptr;
  *size = brr ? brr->size : 0;
}

bool C700Plugin::LoadFileToCurrentProgram(const char* path, bool preemphasis) { return mFileOps->LoadToCurrentProgram(path, preemphasis); }
void C700Plugin::LoadKhaos() { mFileOps->LoadKhaos(); }
void C700Plugin::UnloadCurrentProgram() { mFileOps->Unload(); }
std::string C700Plugin::DefaultSaveName(const char* ext) { return mFileOps->DefaultSaveName(ext); }
void C700Plugin::AutoCalcSampleRate() { mFileOps->AutoCalcSampleRate(); }
void C700Plugin::AutoCalcBaseKey() { mFileOps->AutoCalcBaseKey(); }

bool C700Plugin::LoadSongPlayerCode(const char* path)
{
  // 旧 GUI の EfxAccess::LoadSongPlayerCode（VST 版）と同じ
  DataBuffer codeFile(path);
  if (codeFile.GetDataUsed() <= 1)
    return false;
  mKernel->SetPropertyPtrValue(kAudioUnitCustomProperty_SongPlayerCode, codeFile.GetDataPtr(), codeFile.GetDataSize());
  return true;
}

bool C700Plugin::SaveCurrentProgram(const char* path, bool asXI)
{
  if (!asXI)
    return mFileOps->SaveBRR(path);
  // XI のエンベロープの計算にホストのテンポを使う（旧 VST 版と同じく、取れなければ 125）
  const double tempo = GetTempo() > 0 ? GetTempo() : 125.0;
  return mFileOps->SaveXI(path, tempo);
}

// カーネル側でプロパティが変わったとき。GUI を作るときに UI への通知に使う
void C700Plugin::PropertyNotifyFunc(int propID, void* userData)
{
}

// カーネル側でパラメータが変わったときに呼ばれる。呼ばれるのは次の2か所だけで、どちらも GUI の操作か
// 状態の復元から（オーディオスレッドからは呼ばれない）:
//   - 編集中のプログラム（kAudioUnitCustomProperty_EditingProgram）の変更 → そのチャンネルの Program パラメータ
//   - EQ のバンド（kAudioUnitCustomProperty_Band1〜5）の変更 → FIR 係数（kParam_fir0〜7）。復元中はカーネルが呼ばない
void C700Plugin::ParameterSetFunc(int paramID, float value, void* userData)
{
  C700Plugin* This = static_cast<C700Plugin*>(userData);
  if (paramID < 0 || paramID >= This->NParams())
    return;

  // 旧 VST2 版と同じく、カーネルにも設定し直す（setParameter を呼んでいた）。
  // カーネルのパラメータの値がそのまま保存されるので、ここで揃えておかないと保存内容がずれる
  // （例: editprog の復元で Program が変わる）
  This->GetParam(paramID)->Set(value);
  This->OnParamChange(paramID);

  // GUI に新しい値を知らせる。ここは GUI の操作か状態の復元からしか呼ばれない（UI スレッド）ので、直接知らせる。
  // SendParameterValueFromAPI のキューは、VST3 版では iPlug2 が取り出さない（ホストの setParamNormalized で
  // GUI が更新される前提）。Reaper の VST3 はプラグインからの変更では setParamNormalized を呼ばないので、
  // キューを使うと GUI の表示（Filter の数値など）が変わらなかった
  This->SendParameterValueFromDelegate(paramID, This->GetParam(paramID)->Value(), false);

  // ホストには、ユーザーがそのパラメータを操作したのと同じように知らせる
  // （AU: パラメータ変更のイベント、VST2: audioMasterAutomate、VST3: beginEdit/performEdit/endEdit）。
  // GUI の部品を操作したときと同じ経路（SendParameterValueFromUI）を使う。VST3 ではこの経路が、
  // ホストが getParamNormalized で読むコントローラ側の値も更新する。InformHostOfParamChange だけでは
  // その値が古いままで、Reaper の VST3 では古い値が送り返されて変更が戻ってしまった。
  // 状態の復元中は知らせない。復元のあとはホストが値を読み直すので不要で、オートメーションの記録にもなりうる。
  if (This->mRestoringState == 0)
  {
    const double normalized = This->GetParam(paramID)->GetNormalized();
    This->BeginInformHostOfParamChange(paramID);
    This->SendParameterValueFromUI(paramID, normalized);
    This->EndInformHostOfParamChange(paramID);
  }
}

void C700Plugin::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  mKernel->SetTempo(GetTempo());
  mKernel->SetCurrentSampleInTimeLine(GetPPQPos());
  mKernel->SetIsPlaying(GetTransportIsRunning());

  std::memset(outputs[0], 0, nFrames * sizeof(sample));
  std::memset(outputs[1], 0, nFrames * sizeof(sample));
  mKernel->Render(nFrames, outputs);
}

void C700Plugin::ProcessMidiMsg(const IMidiMsg& msg)
{
  // 旧 VST2 版の processEvents と同じ割り当て
  const int ch = msg.Channel();
  const int d1 = msg.mData1 & 0x7f;
  const int d2 = msg.mData2 & 0x7f;
  const int frame = msg.mOffset;

  switch (msg.StatusMsg())
  {
    case IMidiMsg::kNoteOff:
      mKernel->HandleNoteOff(ch, d1, d1 + ch * 256, frame);
      break;
    case IMidiMsg::kNoteOn:
      if (d2 == 0)
        mKernel->HandleNoteOff(ch, d1, d1 + ch * 256, frame);
      else
        mKernel->HandleNoteOn(ch, d1, d2, d1 + ch * 256, frame);
      break;
    case IMidiMsg::kControlChange:
      switch (d1)
      {
        case 120: mKernel->HandleAllSoundOff(ch, frame); break;
        case 121: mKernel->HandleResetAllControllers(ch, frame); break;
        case 123: mKernel->HandleAllNotesOff(ch, frame); break;
        default:  mKernel->HandleControlChange(ch, d1, d2, frame); break;
      }
      break;
    case IMidiMsg::kProgramChange:
      mKernel->HandleProgramChange(ch, d1, frame);
      break;
    case IMidiMsg::kPitchWheel:
      mKernel->HandlePitchBend(ch, d1, d2, frame);
      break;
    default:
      break;
  }
}
