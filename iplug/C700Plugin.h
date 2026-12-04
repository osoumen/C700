// C700 の iPlug2 版（GUI なしの試作）。
// エンジンは旧版と同じ C700Kernel を使い、ここではホストとのやりとりだけを行う。
#pragma once

#include "IPlug_include_in_plug_hdr.h"
#include "C700UIHost.h"
#include "C700Properties.h"

#include <map>

class C700Kernel;
class C700FileOps;

using namespace iplug;

class C700Plugin final : public Plugin, public C700UIHost
{
public:
  C700Plugin(const InstanceInfo& info);
  ~C700Plugin();

  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
  void ProcessMidiMsg(const IMidiMsg& msg) override;
  void OnReset() override;
  void OnParamChange(int paramIdx) override;

  // 保存と復元。新しい形式と、旧 VST2 版のチャンク形式の両方を読む（C700State.cpp）
  bool SerializeState(IByteChunk& chunk) const override;
  int UnserializeState(const IByteChunk& chunk, int startPos) override;

#if defined VST3_API
  // MIDI チャンネルごとのプログラムチェンジ（C700VST3.cpp）
  Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) override;
  // VST2 版から置き換えられたときに渡される VST2 の状態（fxb 形式）を読むため
  Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream* state) override;
  Steinberg::tresult PLUGIN_API process(Steinberg::Vst::ProcessData& data) override;
  Steinberg::tresult PLUGIN_API getMidiControllerAssignment(Steinberg::int32 busIndex, Steinberg::int16 channel,
                                                            Steinberg::Vst::CtrlNumber midiCCNumber, Steinberg::Vst::ParamID& tag) override;
  Steinberg::tresult PLUGIN_API getUnitByBus(Steinberg::Vst::MediaType type, Steinberg::Vst::BusDirection dir, Steinberg::int32 busIndex,
                                             Steinberg::int32 channel, Steinberg::Vst::UnitID& unitId) override;
  Steinberg::int32 PLUGIN_API getProgramListCount() override;
  Steinberg::tresult PLUGIN_API getProgramListInfo(Steinberg::int32 listIndex, Steinberg::Vst::ProgramListInfo& info) override;
  Steinberg::tresult PLUGIN_API getProgramName(Steinberg::Vst::ProgramListID listId, Steinberg::int32 programIndex,
                                               Steinberg::Vst::String128 name) override;
#endif

#if defined AU_API
  // 旧 AU 版の ClassInfo（AUBase のパラメータ + pgNNN などのキー）を読むため
  OSStatus SetState(CFPropertyListRef pPropList) override;
  // ClassInfo を書く。IPlugAU::GetState と同じ内容で、データだけ C700 の形式にする
  OSStatus GetState(CFPropertyListRef* ppPropList) override;
#endif

  // C700UIHost（GUI からのプロパティの読み書き。UI スレッドから呼ばれる）
  double GetPropertyValue(int propId) override;
  void SetPropertyValue(int propId, double value) override;
  std::string GetPropertyString(int propId) override;
  void SetPropertyString(int propId, const char* str) override;
  int GetBRRSampleCount() override;
  void GetBRRData(const unsigned char** data, int* size) override;
  bool LoadFileToCurrentProgram(const char* path, bool preemphasis) override;
  void LoadKhaos() override;
  void UnloadCurrentProgram() override;
  bool SaveCurrentProgram(const char* path, bool asXI) override;
  std::string DefaultSaveName(const char* ext) override;
  void AutoCalcSampleRate() override;
  void AutoCalcBaseKey() override;
  bool LoadSongPlayerCode(const char* path) override;

private:
  void UpdateLatency();
  static void PropertyNotifyFunc(int propID, void* userData);
  static void ParameterSetFunc(int paramID, float value, void* userData);
  static void SetRealParamFunc(int paramID, float value, void* userData);
  static void SetNormalizedParamFunc(int paramID, float value, void* userData);

  C700Kernel* mKernel = nullptr;
  C700FileOps* mFileOps = nullptr;
  std::map<int, PropertyDescription> mPropertyParams;   // プロパティの型を調べるため（C700Properties.cpp の表）

  // 状態の復元中かどうか。復元中にカーネルが変えたパラメータはホストに通知しない（ParameterSetFunc）
  int mRestoringState = 0;
  struct RestoreScope
  {
    C700Plugin& mPlug;
    explicit RestoreScope(C700Plugin& plug) : mPlug(plug) { mPlug.mRestoringState++; }
    ~RestoreScope() { mPlug.mRestoringState--; }
  };
};
