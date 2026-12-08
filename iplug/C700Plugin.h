// C700 の iPlug2 版（GUI なしの試作）。
// エンジンは旧版と同じ C700Kernel を使い、ここではホストとのやりとりだけを行う。
#pragma once

#include "IPlug_include_in_plug_hdr.h"
#include "C700UIHost.h"
#include "C700Properties.h"
#include "C700Link.h"

#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

class C700Kernel;
class C700FileOps;
class ChunkReader;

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
  void OnIdle() override;
  void GetBusName(ERoute direction, int busIdx, int nBuses, WDL_String& str) const override;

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

  // MIDI イベントの入口。連携していなければカーネルに渡し、していれば mLinkIn に積んで ProcessBlock で振り分ける
  void HandleMidi(int status, int d1, int d2, int frame);
  // slot は親のドライバでの枠（0 = 自分、1〜 = 子）。チャンネルは slot * 16 + MIDI ch になる
  void DispatchToKernel(int status, int d1, int d2, int frame, int slot = 0);

  // 複数インスタンスの連携（C700Link.h）
  void ApplyLinkSettings();               // 設定を変えたあとに呼ぶ（UI スレッドか状態の復元から）
  void ReleaseLink();
  int LinkDelaySamples() const;
  std::string LinkStatus() const;
  std::string LinkHint() const;
  std::string LinkRoleText() const;
  void SetLinkOn(bool on);                // 親がいなければ親、いれば子になる
  bool ProcessLinkChild(int group, int port, int nFrames);   // 親がいれば送って true
  // 自分（と drainChildren なら子）のイベントを、delay だけ遅れた位置でカーネルに渡す
  void ProcessLinkDelayed(int group, int nFrames, int64_t delay, bool drainChildren);
  int LinkLatencySamples() const;
  void PutLinkState(ChunkReader* chunk) const;

  // 連携しているときの GUI のプロパティの読み書き。子は親と共有する設定を親から読み、書かない。
  // 扱ったら true（C700PluginLink.cpp）
  bool LinkGetPropertyValue(int propId, double& value);
  bool LinkGetPropertyString(int propId, std::string& str);
  bool LinkBlocksPropertySet(int propId);
  // 子: 親につながっていれば、グループの mutex を持ったまま親のカーネルを返す。いなければ nullptr
  C700Kernel* LockLinkParent(std::unique_lock<std::mutex>& lock);
  int mLinkMaxNote[16] = {};   // 子: 自分のチャンネルの発音数の最大（表示用）
  int mLinkMaxTotal = 0;       // 子: 自分の 16 チャンネルの合計の発音数の最大（Total の表示用）

  // 子: 音色が変わったことを親に知らせる（グループの世代を進める）
  void MarkLinkDirty();
  // 親: 子の枠ごとのパラメータを、自分のドライバの子の枠に設定する
  void ApplySlotParam(int slot, int paramIdx, float value, int frame = 0);
  // 連携のイベント（MIDI か子のパラメータの変更）をカーネルに渡す
  void DispatchLinkEvent(const c700link::Event& e, int frame);
  void RegisterLinkChild(int group, int port, bool reg);

  // 親: 子の音色と設定を、自分のドライバの子の枠に写す（メインスレッド。OnIdle から）
  struct LinkedInsts
  {
    InstParams vp[128];
    std::vector<unsigned char> brr[128];
  };
  struct LinkedSlot
  {
    bool active = false;
    int instGen = -1;
    std::unique_ptr<LinkedInsts> insts;
    int srcn[128];                        // 波形番号。-1 = 波形なし、-2 = 波形はあるが番号が足りない
    LinkedSlot() { for (auto& n : srcn) n = -1; }
  };
  void SyncLinkedChildren();
  void UpdateLinkHw();
  void ReleaseHw();
  bool mLinkHwEnabled = true;                         // 実機を使うか。親のいる子は使わない
  int mLinkHwGen = c700link::HwReleaseGen().load();
  void UpdateLinkedInstruments(int port, const InstParams* src);
  void UpdateLinkedParams(int port, C700Kernel* child);
  void RemoveLinkedSlot(int port);
  void RemoveAllLinkedSlots();
  int AllocLinkSrcn();
  LinkedSlot mLinkedSlots[c700link::kMaxChildren];   // 添え字は子のキューの番号。ドライバの枠は + 1
  bool mLinkSrcnUsed[256] = {};
  int mLinkSrcnShortage = 0;                          // 波形番号が足りずに鳴らせない子の波形の数
  struct RetiredInsts { double time; std::unique_ptr<LinkedInsts> insts; };
  std::vector<RetiredInsts> mRetiredInsts;            // 差し替えた音色。鳴っているボイスが波形を指していることがあるので、しばらく残す
  void RestoreLinkState(const uint8_t* data, int size);

  const int mInstanceId = c700link::NewInstanceId();
  int mLinkMode = c700link::kModeOff;     // 設定（UI スレッド）
  int mLinkGroup = 0;
  int mLinkChannel = 0;
  int mLinkDelayIndex = c700link::kDefaultDelayIndex;
  bool mLinkClaimFailed = false;          // 子になろうとしたが、そのグループに空きが無かった
  int mLinkPort = -1;                     // 子のとき、使っているキュー
  // オーディオスレッドが読む設定: 役割 | グループ << 4 | キュー << 8 | チャンネル << 16。0 なら連携しない
  std::atomic<int> mLinkActive{0};
  std::atomic<int> mLinkDelay{0};
  // 子: 変わった枠ごとのパラメータ。どのスレッドからでも書き、オーディオスレッドで親へのイベントにする
  std::atomic<float> mLinkParamValue[kNumberOfParameters];
  std::atomic<uint64_t> mLinkParamDirty{0};
  static_assert(kNumberOfParameters <= 64, "mLinkParamDirty");

  // オーディオスレッドだけが使う
  c700link::EventQueue mLinkIn;           // このインスタンスが受けた MIDI イベント
  static constexpr int kMaxPending = 4096;
  c700link::Event mPending[kMaxPending];  // 親で、まだ鳴らす位置に来ていないイベント（位置の順）
  int mNumPending = 0;
  int64_t mLinkExpectedPos = 0;           // 親で、次のブロックの先頭のはずの位置（ジャンプの検出用）
  bool mLinkWasRunning = false;
  bool mLinkWasParent = false;
  bool mLinkForwarding = false;           // 子で、親に鳴らしてもらっている
  bool mLinkSentOmni = true;              // 子で、親に送った Multi Bank B〜D の値が Omni モードのものか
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
