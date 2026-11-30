// C700 の iPlug2 版（GUI なしの試作）。
// エンジンは旧版と同じ C700Kernel を使い、ここではホストとのやりとりだけを行う。
#pragma once

#include "IPlug_include_in_plug_hdr.h"

class C700Kernel;

using namespace iplug;

class C700Plugin final : public Plugin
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

#if defined AU_API
  // 旧 AU 版の ClassInfo（AUBase のパラメータ + pgNNN などのキー）を読むため
  OSStatus SetState(CFPropertyListRef pPropList) override;
#endif

private:
  static void PropertyNotifyFunc(int propID, void* userData);
  static void ParameterSetFunc(int paramID, float value, void* userData);
  static void SetRealParamFunc(int paramID, float value, void* userData);
  static void SetNormalizedParamFunc(int paramID, float value, void* userData);

  C700Kernel* mKernel = nullptr;
};
