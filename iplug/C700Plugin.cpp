// C700 の iPlug2 版（GUI なしの試作）。
// C700 のヘッダは iPlug2 のヘッダより先に読み込む（VST3 SDK が RELEASE マクロを定義し直すため。engine_prefix.h 参照）
#include "C700Kernel.h"
#include "C700Plugin.h"
#include "C700FileOps.h"
#include "C700UI.h"
#include "IPlug_include_in_plug_src.h"

#include <cmath>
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
                            i == kParam_gain ? 0.1 : 0.000001,
                            i == kParam_gain ? "dB" : "",
                            i == kParam_gain ? IParam::kFlagStepped : 0);   // Gain は 0.1dB 刻み（ノブもこの刻みで動く）
  }

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() {
    // 拡大率は初期設定に保存したもの（背景の右クリックのメニューで選ぶ。C700UI.cpp の C700Background）
    const float uiScale = mKernel ? mKernel->GetPropertyValue(kAudioUnitCustomProperty_UIScale) : 1.f;
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT) * uiScale);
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
  ReleaseLink();
  ReleaseHw();
  delete mFileOps;
  delete mKernel;
}

void C700Plugin::OnReset()
{
  mKernel->SetSampleRate(GetSampleRate());
  UpdateLatency();
}

// メインスレッドの定期的な呼び出し。子は親の遅延が変わるとレイテンシが変わるので、ここで知らせ直す
void C700Plugin::OnIdle()
{
  if (mLinkMode != c700link::kModeOff)
    UpdateLatency();
  // 親なら子の音色と設定を写す。親をやめたら写したものを片付ける
  SyncLinkedChildren();
  // 親のいる子は実機を親に譲る
  UpdateLinkHw();
}

// 入力はサイドチェーン専用（config.h の PLUG_CHANNEL_IO）
void C700Plugin::GetBusName(ERoute direction, int busIdx, int nBuses, WDL_String& str) const
{
  if (direction == ERoute::kInput)
    str.Set("Link Sidechain");
  else
    Plugin::GetBusName(direction, busIdx, nBuses, str);
}

void C700Plugin::OnParamChange(int paramIdx)
{
  mKernel->SetParameter(paramIdx, static_cast<float>(GetParam(paramIdx)->Value()));

  // 連携の子なら、枠ごとのパラメータの変更を親に送る（ProcessLinkChild でイベントにする）。
  // オートメーションはオーディオスレッドから、GUI の操作はメインスレッドから来るので、値は atomic に置く
  if (c700link::IsSlotParam(paramIdx))
  {
    mLinkParamValue[paramIdx].store(static_cast<float>(GetParam(paramIdx)->Value()), std::memory_order_relaxed);
    mLinkParamDirty.fetch_or(uint64_t(1) << paramIdx, std::memory_order_release);
  }

  if (paramIdx == kParam_alwaysDelayNote)
    UpdateLatency();
}

// レイテンシ（発音を遅らせる時間）をホストに知らせる。値が変わったときだけ知らせる。
// iPlug2 の SetLatency は、VST3 では値が同じでも毎回 restartComponent(kLatencyChanged) を送る。Cubase はそれを受けると
// 処理を止めて設定し直し（setProcessing / setupProcessing）、そこから OnReset が呼ばれてまた送る、を繰り返していた
// （Cubase の UI が重くなる）
void C700Plugin::UpdateLatency()
{
  int latency = static_cast<int>(mKernel->GetProcessDelayTime() * GetSampleRate());
  // 連携の親は、子のイベントを待つために決まった時間だけ遅れて鳴らす。子も同じだけ知らせる（C700Link.h）
  latency += LinkLatencySamples();
  if (latency != GetLatency())
    SetLatency(latency);
}

// ---------------------------------------------------------------------------
// C700UIHost

double C700Plugin::GetPropertyValue(int propId)
{
  double linked;
  if (LinkGetPropertyValue(propId, linked))
    return linked;
  switch (propId)
  {
    case c700link::kProp_Mode: return mLinkMode;
    case c700link::kProp_Group: return mLinkGroup;
    case c700link::kProp_Channel: return mLinkChannel;
    case c700link::kProp_Delay: return mLinkDelayIndex;
    case c700link::kProp_On: return mLinkMode != c700link::kModeOff ? 1. : 0.;
    default: break;
  }
  auto it = mPropertyParams.find(propId);
  if (it != mPropertyParams.end() && it->second.dataType == propertyDataTypeDouble)
    return mKernel->GetPropertyDoubleValue(propId);
  return mKernel->GetPropertyValue(propId);
}

void C700Plugin::SetPropertyValue(int propId, double value)
{
  const int iv = static_cast<int>(std::lround(value));
  switch (propId)
  {
    case c700link::kProp_Mode: mLinkMode = iv; ApplyLinkSettings(); return;
    case c700link::kProp_Group: mLinkGroup = iv; ApplyLinkSettings(); return;
    case c700link::kProp_Channel: mLinkChannel = iv; ApplyLinkSettings(); return;
    case c700link::kProp_Delay: mLinkDelayIndex = iv; ApplyLinkSettings(); return;
    case c700link::kProp_On: SetLinkOn(iv != 0); return;
    default: break;
  }
  if (LinkBlocksPropertySet(propId))
    return;
  auto it = mPropertyParams.find(propId);
  if (it != mPropertyParams.end() && it->second.dataType == propertyDataTypeDouble)
    mKernel->SetPropertyDoubleValue(propId, value);
  else
    mKernel->SetPropertyValue(propId, static_cast<float>(value));
  MarkLinkDirty();
}

std::string C700Plugin::GetPropertyString(int propId)
{
  if (propId == c700link::kProp_Status)
    return LinkStatus();
  if (propId == c700link::kProp_Hint)
    return LinkHint();
  if (propId == c700link::kProp_RoleText)
    return LinkRoleText();
  std::string linked;
  if (LinkGetPropertyString(propId, linked))
    return linked;
  const char* str = static_cast<const char*>(mKernel->GetPropertyPtrValue(propId));
  return str ? std::string(str) : std::string();
}

void C700Plugin::SetPropertyString(int propId, const char* str)
{
  if (!str)
    str = "";
  if (LinkBlocksPropertySet(propId))
    return;
  mKernel->SetPropertyPtrValue(propId, str, static_cast<int>(strlen(str)) + 1);
  MarkLinkDirty();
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

// 音色を変える操作は、連携の子なら親に知らせる（MarkLinkDirty）
bool C700Plugin::LoadFileToCurrentProgram(const char* path, bool preemphasis)
{
  const bool ok = mFileOps->LoadToCurrentProgram(path, preemphasis);
  MarkLinkDirty();
  return ok;
}
void C700Plugin::LoadKhaos() { mFileOps->LoadKhaos(); MarkLinkDirty(); }
void C700Plugin::UnloadCurrentProgram() { mFileOps->Unload(); MarkLinkDirty(); }
std::string C700Plugin::DefaultSaveName(const char* ext) { return mFileOps->DefaultSaveName(ext); }
void C700Plugin::AutoCalcSampleRate() { mFileOps->AutoCalcSampleRate(); MarkLinkDirty(); }
void C700Plugin::AutoCalcBaseKey() { mFileOps->AutoCalcBaseKey(); MarkLinkDirty(); }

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
  std::memset(outputs[0], 0, nFrames * sizeof(sample));
  std::memset(outputs[1], 0, nFrames * sizeof(sample));

  // 複数インスタンスの連携（C700Link.h）
  const int link = mLinkActive.load(std::memory_order_acquire);
  const int role = link & 0xf;
  const int group = (link >> 4) & 0xf;
  if (role == c700link::kModeChild)
  {
    if (ProcessLinkChild(group, (link >> 8) & 0xff, nFrames))
    {
      mLinkWasParent = false;
      // 親が鳴らすので、自分は鳴らさない（DSP も動かさない）
      if (mLinkForwarding)
        return;
      // 親に渡し始めたブロックだけは、自分で鳴らしていた音を止めるために動かす。
      // 止めずに DSP を止めると、親がいなくなって自分で鳴らし直したときに古い音が続きから鳴る
      mLinkForwarding = true;
      for (int ch = 0; ch < 16; ch++)
        DispatchToKernel(0xb0 | ch, 120, 0, 0);
      mKernel->Render(nFrames, outputs);
      return;
    }
    mLinkForwarding = false;
    // 親がいなければ自分で鳴らす。知らせているレイテンシ（親の遅延の分を含む）に合わせて遅らせる
    ProcessLinkDelayed(group, nFrames, c700link::GetGroup(group).delay.load(std::memory_order_relaxed), false);
    mLinkWasParent = true;
  }
  else if (role == c700link::kModeParent)
  {
    mLinkForwarding = false;
    ProcessLinkDelayed(group, nFrames, mLinkDelay.load(std::memory_order_relaxed), true);
    mLinkWasParent = true;
  }
  else
  {
    // 連携していない、または親のいない子。親をやめたときに残っていたイベントもここで鳴らす
    mLinkForwarding = false;
    if (mLinkWasParent)
    {
      for (int i = 0; i < mNumPending; i++)
        DispatchLinkEvent(mPending[i], 0);
      mNumPending = 0;
      mLinkWasParent = false;
    }
    c700link::Event e;
    while (mLinkIn.Pop(e))
      DispatchToKernel(e.status, e.d1, e.d2, e.frame < nFrames ? e.frame : nFrames - 1);
  }

  mKernel->SetTempo(GetTempo());
  mKernel->SetCurrentSampleInTimeLine(GetPPQPos());
  mKernel->SetIsPlaying(GetTransportIsRunning());
  mKernel->Render(nFrames, outputs);
}

void C700Plugin::ProcessMidiMsg(const IMidiMsg& msg)
{
  HandleMidi(msg.mStatus, msg.mData1, msg.mData2, msg.mOffset);
}

void C700Plugin::HandleMidi(int status, int d1, int d2, int frame)
{
  // Omni モードでは、どのチャンネルのメッセージも 1ch として扱う（連携の子なら、親の自分の枠の 1ch になる）
  if (mKernel->IsOmniMode() && status >= 0x80 && status < 0xf0)
    status &= 0xf0;
  if (mLinkActive.load(std::memory_order_acquire) == 0)
  {
    DispatchToKernel(status, d1, d2, frame);
    return;
  }
  // 連携しているときは、ProcessBlock でタイムライン上の位置を付けて振り分ける
  c700link::Event e;
  e.frame = frame < 0 ? 0 : frame;
  e.status = static_cast<uint8_t>(status);
  e.d1 = static_cast<uint8_t>(d1);
  e.d2 = static_cast<uint8_t>(d2);
  mLinkIn.Push(e);
}

void C700Plugin::DispatchToKernel(int status, int d1, int d2, int frame, int slot)
{
  // 旧 VST2 版の processEvents と同じ割り当て。子のイベントは子の枠のチャンネルにする
  const int ch = ((slot & 0x0f) << 4) | (status & 0x0f);
  d1 &= 0x7f;
  d2 &= 0x7f;

  switch (status & 0xf0)
  {
    case 0x80:
      mKernel->HandleNoteOff(ch, d1, d1 + ch * 256, frame);
      break;
    case 0x90:
      if (d2 == 0)
        mKernel->HandleNoteOff(ch, d1, d1 + ch * 256, frame);
      else
        mKernel->HandleNoteOn(ch, d1, d2, d1 + ch * 256, frame);
      break;
    case 0xb0:
      switch (d1)
      {
        case 120: mKernel->HandleAllSoundOff(ch, frame); break;
        case 121: mKernel->HandleResetAllControllers(ch, frame); break;
        case 123: mKernel->HandleAllNotesOff(ch, frame); break;
        default:  mKernel->HandleControlChange(ch, d1, d2, frame); break;
      }
      break;
    case 0xc0:
      mKernel->HandleProgramChange(ch, d1, frame);
      break;
    case 0xe0:
      mKernel->HandlePitchBend(ch, d1, d2, frame);
      break;
    default:
      break;
  }
}
