// C700 の iPlug2 版: VST3 での MIDI チャンネルごとのプログラムチェンジ。
//
// VST3 には MIDI のプログラムチェンジのイベントが無い。ホストは代わりに次のどちらかで知らせてくる:
//   1. IUnitInfo: getUnitByBus でチャンネルに対応するユニットを調べ、そのユニットの
//      プログラムチェンジ用パラメータ（kIsProgramChange）を変える（Cubase など）
//   2. IMidiMapping: kCtrlProgramChange を割り当てたパラメータを変える
// どちらにも同じパラメータ（チャンネルごとに1つ、値はプログラム番号 / 127）を用意する。
//
// 受け取ったら、旧 VST2 版で MIDI のプログラムチェンジを受けたときと同じく
// C700Kernel::HandleProgramChange をサンプル位置付きで呼ぶ。Program パラメータ（kParam_program 等）は変えない。
// これらのパラメータは保存せず、オートメーションもできない。
//
// iPlug2 のプロセッサはキューの最後の値しか使わないので、process で全ての値を先に読む。
// タグは iPlug2 のパラメータ（0〜NParams-1）と iPlug2 が使う範囲（65536〜）の間に置くので、iPlug2 側では無視される。
#include "C700Kernel.h"   // iPlug2 のヘッダより先に読み込む（C700Plugin.cpp 参照）
#include "C700Plugin.h"

#if defined VST3_API

#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "public.sdk/source/vst/vstparameters.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

#include <cmath>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace
{
  const int kNumMidiChannels = 16;
  const ParamID kProgramChangeTagBase = 0x7000;        // + チャンネル
  const UnitID kProgramChangeUnitBase = 0x7000;        // + チャンネル
  const ProgramListID kProgramListBase = 0x7000;       // + チャンネル
  const int kNumPrograms = 128;

  int ChannelFromTag(ParamID tag)
  {
    if (tag >= kProgramChangeTagBase && tag < kProgramChangeTagBase + kNumMidiChannels)
      return static_cast<int>(tag - kProgramChangeTagBase);
    return -1;
  }

  // UTF-8 → UTF-16（String128）。不正なバイト列は '?' にする
  void Utf8ToString128(const char* src, String128 dst)
  {
    const int maxLen = 127;
    int n = 0;
    const unsigned char* s = reinterpret_cast<const unsigned char*>(src);
    while (*s && n < maxLen)
    {
      uint32_t cp;
      int extra;
      if (s[0] < 0x80) { cp = s[0]; extra = 0; }
      else if ((s[0] & 0xe0) == 0xc0) { cp = s[0] & 0x1f; extra = 1; }
      else if ((s[0] & 0xf0) == 0xe0) { cp = s[0] & 0x0f; extra = 2; }
      else if ((s[0] & 0xf8) == 0xf0) { cp = s[0] & 0x07; extra = 3; }
      else { dst[n++] = '?'; s++; continue; }
      bool ok = true;
      for (int i = 1; i <= extra; i++)
      {
        if ((s[i] & 0xc0) != 0x80) { ok = false; break; }
        cp = (cp << 6) | (s[i] & 0x3f);
      }
      if (!ok) { dst[n++] = '?'; s++; continue; }
      s += extra + 1;
      if (cp >= 0x10000)
      {
        if (n + 2 > maxLen) break;
        cp -= 0x10000;
        dst[n++] = static_cast<char16>(0xd800 + (cp >> 10));
        dst[n++] = static_cast<char16>(0xdc00 + (cp & 0x3ff));
      }
      else
        dst[n++] = static_cast<char16>(cp);
    }
    dst[n] = 0;
  }

  int ChannelFromListId(ProgramListID id)
  {
    if (id >= kProgramListBase && id < kProgramListBase + kNumMidiChannels)
      return static_cast<int>(id - kProgramListBase);
    return -1;
  }
}

tresult PLUGIN_API C700Plugin::initialize(FUnknown* context)
{
  tresult result = Plugin::initialize(context);
  if (result != kResultOk)
    return result;

  for (int ch = 0; ch < kNumMidiChannels; ch++)
  {
    String128 str;
    char name[32];

    snprintf(name, sizeof(name), "MIDI Ch %d", ch + 1);
    UnitInfo unitInfo{};
    unitInfo.id = kProgramChangeUnitBase + ch;
    unitInfo.parentUnitId = kRootUnitId;
    unitInfo.programListId = kProgramListBase + ch;
    UString(unitInfo.name, str16BufferSize(String128)).fromAscii(name);
    addUnit(new Unit(unitInfo));

    // 名前は getProgramName でカーネルの音色名を返すので、ここでは番号だけ入れておく
    ProgramList* list = new ProgramList(unitInfo.name, kProgramListBase + ch, unitInfo.id);
    for (int pg = 0; pg < kNumPrograms; pg++)
    {
      char pgName[8];
      snprintf(pgName, sizeof(pgName), "%d", pg);
      UString(str, str16BufferSize(String128)).fromAscii(pgName);
      list->addProgram(str);
    }
    addProgramList(list);

    snprintf(name, sizeof(name), "Program Change Ch%d", ch + 1);
    ParameterInfo info{};
    info.id = kProgramChangeTagBase + ch;
    UString(info.title, str16BufferSize(String128)).fromAscii(name);
    info.stepCount = kNumPrograms - 1;
    info.defaultNormalizedValue = 0;
    info.unitId = unitInfo.id;
    info.flags = ParameterInfo::kIsProgramChange | ParameterInfo::kIsList;
    parameters.addParameter(info);
  }

  return kResultOk;
}

tresult PLUGIN_API C700Plugin::process(ProcessData& data)
{
  if (IParameterChanges* changes = data.inputParameterChanges)
  {
    const int32 count = changes->getParameterCount();
    for (int32 i = 0; i < count; i++)
    {
      IParamValueQueue* queue = changes->getParameterData(i);
      if (!queue)
        continue;
      const int ch = ChannelFromTag(queue->getParameterId());
      if (ch < 0)
        continue;
      for (int32 p = 0; p < queue->getPointCount(); p++)
      {
        int32 offset = 0;
        ParamValue value = 0;
        if (queue->getPoint(p, offset, value) != kResultTrue)
          continue;
        const int pg = static_cast<int>(std::lround(value * (kNumPrograms - 1)));
        mKernel->HandleProgramChange(ch, pg, offset < 0 ? 0 : offset);
      }
    }
  }
  return Plugin::process(data);
}

tresult PLUGIN_API C700Plugin::getMidiControllerAssignment(int32 busIndex, int16 channel, CtrlNumber midiCCNumber, ParamID& tag)
{
  if (midiCCNumber == ControllerNumbers::kCtrlProgramChange)
  {
    if (busIndex == 0 && channel >= 0 && channel < kNumMidiChannels)
    {
      tag = kProgramChangeTagBase + channel;
      return kResultTrue;
    }
    return kResultFalse;
  }
  return Plugin::getMidiControllerAssignment(busIndex, channel, midiCCNumber, tag);
}

tresult PLUGIN_API C700Plugin::getUnitByBus(MediaType type, BusDirection dir, int32 busIndex, int32 channel, UnitID& unitId)
{
  if (type == MediaTypes::kEvent && dir == BusDirections::kInput && busIndex == 0 && channel >= 0 && channel < kNumMidiChannels)
  {
    unitId = kProgramChangeUnitBase + channel;
    return kResultTrue;
  }
  return kResultFalse;
}

// iPlug2 は IUnitInfo のプログラムリストを自前の内蔵プリセット用に差し替えているので、
// EditControllerEx1（addProgramList で登録したもの）の処理に戻す
int32 PLUGIN_API C700Plugin::getProgramListCount()
{
  return EditControllerEx1::getProgramListCount();
}

tresult PLUGIN_API C700Plugin::getProgramListInfo(int32 listIndex, ProgramListInfo& info)
{
  return EditControllerEx1::getProgramListInfo(listIndex, info);
}

tresult PLUGIN_API C700Plugin::getProgramName(ProgramListID listId, int32 programIndex, String128 name)
{
  if (ChannelFromListId(listId) < 0 || programIndex < 0 || programIndex >= kNumPrograms)
    return kResultFalse;

  // 音色名があれば "番号: 名前"、なければ番号だけ
  char str[PROGRAMNAME_MAX_LEN + 8];
  const InstParams& vp = mKernel->GetVP()[programIndex];
  if (vp.hasBrrData() && vp.pgname[0])
    snprintf(str, sizeof(str), "%d: %s", programIndex, vp.pgname);
  else
    snprintf(str, sizeof(str), "%d", programIndex);
  // 音色名は UTF-8 で保存されている（日本語を含むことがある）
  Utf8ToString128(str, name);
  return kResultTrue;
}

#endif
