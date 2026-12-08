// 複数インスタンスの連携。
//
// 同じプロセスにいる C700 のうち、同じグループ番号の「親」1つと「子」いくつかをつなぐ。
// 子は受けた MIDI イベントにタイムライン上のサンプル位置を付けて親のキューに積み、自分では鳴らさない。
// 親は自分の MIDI と子のイベントを、自分の DSP で鳴らす。発音数・波形・エコー・録音・実機は親のものを使う。
//
// DAW が各インスタンスを処理する順番は決まっていないので、親は決まった遅延（Link Delay）だけ遅れた位置を
// 鳴らし、その分のレイテンシをホストに知らせる。遅延の間に届いたイベントは正しい位置で鳴る。
//
// 子も親と同じレイテンシをホストに知らせる。Logic・Cubase・Reaper などは、レイテンシを知らせたプラグインには
// その分だけ先の位置（と先の MIDI）を渡して補正する。親だけが知らせると、親の位置だけが先に進み、
// 遅延がその分で打ち消されて余裕が無くなる。子も同じだけ知らせれば、どちらの補正のしかたのホストでも
// 親と子の位置がそろい、余裕は遅延の分になる。
//
// グループとキューはプロセスに固定で置き、解放しない（インスタンスが消えても他のオーディオスレッドが
// 触っていて安全なように）。キューは 1 書き手・1 読み手のロックフリーのリングバッファ。
#pragma once

#include <atomic>
#include <cstdint>
#include <climits>
#include <mutex>

#include "C700Properties.h"

class C700Kernel;

namespace c700link
{
  // 連携の設定。GUI からは C700UIHost のプロパティとして読み書きする（カーネルのプロパティとは重ならない番号）
  enum
  {
    kProp_Mode = 80000,   // 0: Off, 1: Parent, 2: Child
    kProp_Group,          // 0〜kNumGroups-1
    kProp_Channel,        // 子が送る MIDI チャンネル。0: そのまま、1〜16: そのチャンネルにする
    kProp_Delay,          // 親の遅延（kDelayChoices の番号）
    kProp_Status,         // 状態の文字列（読み出しだけ）
    kProp_Hint,           // 状態の 2 行目（案内。読み出しだけ）
    kProp_LinkedChild,    // 親につながっている子なら 1（読み出しだけ。GUI が共有する部品を無効にする）
    kProp_On,             // 1 にすると、グループに親がいなければ親、いれば子になる。0 で連携をやめる
    kProp_RoleText,       // メインの画面に出す役割の短い文字列（読み出しだけ）
    kProp_DisplayParamBase = 81000,   // + パラメータの番号: 表示する値。親につながっている子で、親と共有するパラメータなら親の値
  };

  enum Mode { kModeOff = 0, kModeParent = 1, kModeChild = 2 };

  constexpr int kDelayChoices[] = { 0, 256, 512, 1024, 2048, 4096, 8192 };
  constexpr int kNumDelayChoices = sizeof(kDelayChoices) / sizeof(kDelayChoices[0]);
  // 子の出力を親のサイドチェーンにつなげば、ホストが子を先に処理するので遅延は要らない（Live・Logic・Cubase・Reaper で確認）。
  // つなげない場合の予備として遅延を選べるようにしておく
  constexpr int kDefaultDelayIndex = 0;

  constexpr int kNumGroups = 8;
  constexpr int kMaxChildren = 15;
  constexpr int kQueueSize = 1024;   // 2 のべき乗

  // タイムライン上の位置が無い（停止中など）イベント。届いたらすぐ鳴らす
  constexpr int64_t kImmediate = INT64_MIN;

  struct Event
  {
    int64_t pos = kImmediate;   // タイムライン上のサンプル位置
    int32_t frame = 0;          // 受けたブロックの中の位置（pos が kImmediate のときに使う）
    uint8_t status = 0, d1 = 0, d2 = 0;
    uint8_t slot = 0;           // 親のドライバでの枠（0 = 親、1〜 = 子のキューの番号 + 1）。親が受け取るときに付ける
    float value = 0;            // パラメータのイベント（status が kParamStatus）のときの値。d1 がパラメータの番号
  };

  // 子のパラメータの変更を送るイベントの status（MIDI のチャンネルメッセージには無い値）
  constexpr uint8_t kParamStatus = 0xff;

  class EventQueue
  {
  public:
    // 書き手（1 スレッド）だけが呼ぶ。満杯なら false
    bool Push(const Event& e)
    {
      const uint32_t w = mWrite.load(std::memory_order_relaxed);
      const uint32_t r = mRead.load(std::memory_order_acquire);
      if (w - r >= static_cast<uint32_t>(kQueueSize))
        return false;
      mBuf[w & (kQueueSize - 1)] = e;
      mWrite.store(w + 1, std::memory_order_release);
      return true;
    }

    // 読み手（1 スレッド）だけが呼ぶ
    bool Pop(Event& e)
    {
      const uint32_t r = mRead.load(std::memory_order_relaxed);
      const uint32_t w = mWrite.load(std::memory_order_acquire);
      if (r == w)
        return false;
      e = mBuf[r & (kQueueSize - 1)];
      mRead.store(r + 1, std::memory_order_release);
      return true;
    }

  private:
    Event mBuf[kQueueSize];
    std::atomic<uint32_t> mWrite{0};
    std::atomic<uint32_t> mRead{0};
  };

  struct Group
  {
    std::atomic<int> parent{0};                 // 親のインスタンス番号（0 = いない）
    std::atomic<int> delay{0};                  // 親の遅延（サンプル数）。子も同じだけレイテンシを知らせる
    std::atomic<int> portOwner[kMaxChildren];   // 子のインスタンス番号（0 = 空き）
    EventQueue ports[kMaxChildren];             // 子 → 親

    // 子の音色（メインスレッドで読み書きする。mutex で守る）。
    // 子は自分のカーネルを登録し、音色を変えたら世代を進める。親は定期処理で世代を見て、変わっていれば読み直す。
    // 子の枠ごとのパラメータ（Program、Velocity など）は、つないだときに定期処理で読み、そのあとの変更はイベントで送る
    std::mutex mutex;
    C700Kernel* childKernel[kMaxChildren] = {};   // mutex
    C700Kernel* parentKernel = nullptr;           // mutex。子の画面が、親と共有する設定の値を読む
    std::atomic<int> totalRam{0};                 // 親の RAM の使用量（親の音色 + 子の波形 + エコー）。親の定期処理が書く
    std::atomic<int> instGen[kMaxChildren];      // 音色（波形とプログラムの設定）の世代。登録し直したときも進める

    // 状態の表示用
    std::atomic<int> lateEvents{0};      // 親が鳴らす位置を過ぎてから届いたイベントの数
    std::atomic<int> droppedEvents{0};   // キューが満杯で捨てたイベントの数
    std::atomic<int> minSlack{INT_MAX};  // 親で、イベントが届いたときに鳴らす位置まで残っていたサンプル数の最小値

    Group()
    {
      for (auto& o : portOwner)
        o.store(0);
      for (int i = 0; i < kMaxChildren; i++)
        instGen[i].store(0);
    }
  };

  // 子の枠ごとのパラメータか（Velocity、Bend Range、Vibrato、Multi Bank、各チャンネルのプログラムとモジュレーション）。
  // それ以外のパラメータは、連携していると親の値を使う
  inline bool IsSlotParam(int id)
  {
    switch (id)
    {
      case kParam_velocity:
      case kParam_bendrange:
      case kParam_vibrate:
      case kParam_vibdepth2:
      case kParam_bankAmulti:
      case kParam_bankBmulti:
      case kParam_bankCmulti:
      case kParam_bankDmulti:
      case kParam_program:
      case kParam_vibdepth:
        return true;
      default:
        return (id >= kParam_program_2 && id <= kParam_program_16) || (id >= kParam_vibdepth_2 && id <= kParam_vibdepth_16);
    }
  }

  // 連携していると親の値を使うプロパティ（EQ、録音の設定、プレイヤーコード、実機の接続）
  inline bool IsSharedProperty(int propId)
  {
    switch (propId)
    {
      case kAudioUnitCustomProperty_Band1:
      case kAudioUnitCustomProperty_Band2:
      case kAudioUnitCustomProperty_Band3:
      case kAudioUnitCustomProperty_Band4:
      case kAudioUnitCustomProperty_Band5:
      case kAudioUnitCustomProperty_IsHwConnected:
      case kAudioUnitCustomProperty_SongRecordPath:
      case kAudioUnitCustomProperty_RecSaveAsSpc:
      case kAudioUnitCustomProperty_RecSaveAsSmc:
      case kAudioUnitCustomProperty_RecordStartBeatPos:
      case kAudioUnitCustomProperty_RecordLoopStartBeatPos:
      case kAudioUnitCustomProperty_RecordEndBeatPos:
      case kAudioUnitCustomProperty_TimeBaseForSmc:
      case kAudioUnitCustomProperty_GameTitle:
      case kAudioUnitCustomProperty_SongTitle:
      case kAudioUnitCustomProperty_NameOfDumper:
      case kAudioUnitCustomProperty_ArtistOfSong:
      case kAudioUnitCustomProperty_SongComments:
      case kAudioUnitCustomProperty_RepeatNumForSpc:
      case kAudioUnitCustomProperty_FadeMsTimeForSpc:
      case kAudioUnitCustomProperty_SongPlayerCode:
      case kAudioUnitCustomProperty_SongPlayerCodeVer:
      case kAudioUnitCustomProperty_MaxNoteOnTotal:
        return true;
      default:
        return false;
    }
  }

  // インスタンスごとの番号（1 から）
  int NewInstanceId();

  // index は 0〜kNumGroups-1
  Group& GetGroup(int index);

  // 親になる。他の親がいれば false
  bool ClaimParent(int group, int id);
  void ReleaseParent(int group, int id);

  // 子のキューを1つ取る。取れたらその番号、空きが無ければ -1
  int ClaimPort(int group, int id);
  void ReleasePort(int group, int port, int id);

  int CountChildren(int group);

  // 実機（USB）を離したインスタンスが増やす。連携しているインスタンスは、これが変わると実機を探し直す
  // （USB の実機は先に開いたインスタンスだけが使え、ほかが離しても知らせが来ないため）
  std::atomic<int>& HwReleaseGen();
}
