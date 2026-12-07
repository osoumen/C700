// C700 の iPlug2 版: 複数インスタンスの連携（試作）。仕組みは C700Link.h 参照
#include "C700Kernel.h"   // iPlug2 のヘッダより先に読み込む（C700Plugin.cpp 参照）
#include "C700Plugin.h"

#include <cmath>
#include <cstdio>
#include <cstring>

using namespace c700link;

namespace
{
  // 状態チャンクに入れる連携の設定のチャンク ID。カーネルは知らないチャンクを読み飛ばすので、旧版でも読める
  const int kLinkChunkId = 'C7LK';
  const int kLinkChunkVersion = 1;

  const int kNoPort = 0xff;

  int Role(int active) { return active & 0xf; }
  int GroupOf(int active) { return (active >> 4) & 0xf; }
  int PortOf(int active) { return (active >> 8) & 0xff; }
  int ChannelOf(int active) { return (active >> 16) & 0xff; }

  int Clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

  int ReadIntLE(const uint8_t* p)
  {
    return static_cast<int>(p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24));
  }
}

int C700Plugin::LinkDelaySamples() const
{
  return kDelayChoices[Clamp(mLinkDelayIndex, 0, kNumDelayChoices - 1)];
}

void C700Plugin::ReleaseLink()
{
  const int active = mLinkActive.exchange(0);
  if (Role(active) == kModeParent)
    ReleaseParent(GroupOf(active), mInstanceId);
  else if (Role(active) == kModeChild)
    ReleasePort(GroupOf(active), PortOf(active), mInstanceId);
  mLinkPort = -1;
}

void C700Plugin::ApplyLinkSettings()
{
  ReleaseLink();
  mLinkMode = Clamp(mLinkMode, kModeOff, kModeChild);
  mLinkGroup = Clamp(mLinkGroup, 0, kNumGroups - 1);
  mLinkChannel = Clamp(mLinkChannel, 0, 16);
  mLinkDelayIndex = Clamp(mLinkDelayIndex, 0, kNumDelayChoices - 1);
  mLinkClaimFailed = false;

  int active = 0;
  if (mLinkMode == kModeParent)
  {
    if (ClaimParent(mLinkGroup, mInstanceId))
    {
      active = kModeParent | (mLinkGroup << 4) | (kNoPort << 8);
      GetGroup(mLinkGroup).delay.store(LinkDelaySamples());
    }
    else
      mLinkClaimFailed = true;
  }
  else if (mLinkMode == kModeChild)
  {
    mLinkPort = ClaimPort(mLinkGroup, mInstanceId);
    if (mLinkPort >= 0)
      active = kModeChild | (mLinkGroup << 4) | (mLinkPort << 8) | (mLinkChannel << 16);
    else
      mLinkClaimFailed = true;
  }
  mLinkDelay.store(LinkDelaySamples());
  mLinkActive.store(active, std::memory_order_release);
  UpdateLatency();
}

std::string C700Plugin::LinkStatus() const
{
  char buf[200];
  const int group = mLinkGroup + 1;
  switch (mLinkMode)
  {
    case kModeParent:
    {
      if (mLinkClaimFailed)
      {
        snprintf(buf, sizeof(buf), "Group %d already has a parent. Playing standalone.", group);
        break;
      }
      const Group& g = GetGroup(mLinkGroup);
      const int slack = g.minSlack.load();
      char slackStr[32] = "-";
      if (slack != INT_MAX)
        snprintf(slackStr, sizeof(slackStr), "%d", slack);
      snprintf(buf, sizeof(buf), "Parent of group %d: children %d, late %d, dropped %d, min slack %s, SC %s",
               group, CountChildren(mLinkGroup), g.lateEvents.load(), g.droppedEvents.load(), slackStr,
               IsChannelConnected(ERoute::kInput, 0) ? "on" : "off");
      break;
    }
    case kModeChild:
    {
      if (mLinkClaimFailed)
      {
        snprintf(buf, sizeof(buf), "Group %d has no free slot. Playing standalone.", group);
        break;
      }
      const Group& g = GetGroup(mLinkGroup);
      if (g.parent.load() == 0)
        snprintf(buf, sizeof(buf), "Waiting for the parent of group %d. Playing standalone.", group);
      else
        snprintf(buf, sizeof(buf), "Linked to the parent of group %d (dropped %d)", group, g.droppedEvents.load());
      break;
    }
    default:
      snprintf(buf, sizeof(buf), "Not linked");
      break;
  }
  return buf;
}

// 状態の 2 行目。遅れて届いたイベントがあれば、子の出力を親のサイドチェーンにつなぐよう案内する
std::string C700Plugin::LinkHint() const
{
  if (mLinkMode == kModeParent && !mLinkClaimFailed && GetGroup(mLinkGroup).lateEvents.load() > 0)
    return "Some events were late. Route the children's outputs to this sidechain.";
  return std::string();
}

// ---------------------------------------------------------------------------
// オーディオスレッド

// 子: 受けたイベントにタイムライン上の位置を付けて親に送る。親がいなければ false（単独で鳴らす）
bool C700Plugin::ProcessLinkChild(int group, int port, int nFrames)
{
  Group& g = GetGroup(group);
  if (port < 0 || port >= kMaxChildren || g.parent.load(std::memory_order_acquire) == 0)
    return false;

  const bool running = GetTransportIsRunning();
  const int64_t pos0 = static_cast<int64_t>(std::llround(GetSamplePos()));
  const int ch = ChannelOf(mLinkActive.load(std::memory_order_relaxed));

  // 親がいない間に自分で鳴らすために待たせていたイベントは、親に渡す（ノートオフが失われないように）
  for (int i = 0; i < mNumPending; i++)
  {
    Event pe = mPending[i];
    if (ch > 0)
      pe.status = static_cast<uint8_t>((pe.status & 0xf0) | (ch - 1));
    if (!g.ports[port].Push(pe))
      g.droppedEvents.fetch_add(1, std::memory_order_relaxed);
  }
  mNumPending = 0;

  Event e;
  while (mLinkIn.Pop(e))
  {
    e.pos = running ? pos0 + e.frame : kImmediate;
    if (ch > 0)
      e.status = static_cast<uint8_t>((e.status & 0xf0) | (ch - 1));
    if (!g.ports[port].Push(e))
      g.droppedEvents.fetch_add(1, std::memory_order_relaxed);
  }
  return true;
}

// 遅延の分のレイテンシ。親は自分の遅延、子は親の遅延（C700Link.h）
int C700Plugin::LinkLatencySamples() const
{
  const int active = mLinkActive.load();
  if (Role(active) == kModeParent)
    return mLinkDelay.load();
  if (Role(active) == kModeChild)
    return GetGroup(GroupOf(active)).delay.load();
  return 0;
}

// 親: 自分と子のイベントを集め、遅延 D だけ前の位置（このブロックで鳴らす範囲）に来たものをカーネルに渡す。
// 親のいない子も、自分のイベントだけをこれで鳴らす（drainChildren = false）
void C700Plugin::ProcessLinkDelayed(int group, int nFrames, int64_t delay, bool drainChildren)
{
  Group& g = GetGroup(group);
  const bool running = GetTransportIsRunning();
  const int64_t pos0 = static_cast<int64_t>(std::llround(GetSamplePos()));

  // 位置の順に入れる（kImmediate は最小の値なので先頭に来る）。入りきらなければすぐ鳴らす
  auto add = [&](const Event& e) {
    if (mNumPending >= kMaxPending)
    {
      DispatchToKernel(e.status, e.d1, e.d2, 0);
      g.droppedEvents.fetch_add(1, std::memory_order_relaxed);
      return;
    }
    int i = mNumPending++;
    while (i > 0 && mPending[i - 1].pos > e.pos)
    {
      mPending[i] = mPending[i - 1];
      i--;
    }
    mPending[i] = e;
  };

  Event e;
  while (mLinkIn.Pop(e))
  {
    e.pos = running ? pos0 + e.frame : kImmediate;
    add(e);
  }
  if (drainChildren)
  {
    const int64_t windowStart = pos0 - delay;
    int minSlack = INT_MAX;
    for (int p = 0; p < kMaxChildren; p++)
      while (g.ports[p].Pop(e))
      {
        // 届いた時点で、鳴らす位置まで何サンプル残っていたか（状態の表示用）
        if (running && e.pos != kImmediate)
        {
          const int64_t slack = e.pos - windowStart;
          if (slack < minSlack)
            minSlack = static_cast<int>(slack < INT_MIN ? INT_MIN : slack);
        }
        add(e);
      }
    int cur = g.minSlack.load(std::memory_order_relaxed);
    while (minSlack < cur && !g.minSlack.compare_exchange_weak(cur, minSlack, std::memory_order_relaxed)) {}
  }

  // ループなどでタイムラインが飛んだか
  const bool jumped = running && mLinkWasRunning && pos0 != mLinkExpectedPos;
  const int64_t windowStart = pos0 - delay;
  const int64_t windowEnd = windowStart + nFrames;

  int keep = 0;
  for (int i = 0; i < mNumPending; i++)
  {
    const Event& ev = mPending[i];
    int frame = -1;
    if (ev.pos == kImmediate)
      frame = Clamp(ev.frame, 0, nFrames - 1);
    else if (!running)
      frame = 0;
    else if (ev.pos < windowStart)
    {
      // 鳴らす位置を過ぎていた。ジャンプの直後は飛ぶ前のイベントなので数えない
      frame = 0;
      if (!jumped && drainChildren)
        g.lateEvents.fetch_add(1, std::memory_order_relaxed);
    }
    else if (ev.pos < windowEnd)
      frame = static_cast<int>(ev.pos - windowStart);
    else if (jumped && ev.pos >= windowEnd + delay + 8 * static_cast<int64_t>(nFrames))
      frame = 0;   // 飛ぶ前の先の位置のイベント（ノートオフなど）が残らないように、すぐ鳴らす

    if (frame >= 0)
      DispatchToKernel(ev.status, ev.d1, ev.d2, frame);
    else
      mPending[keep++] = ev;
  }
  mNumPending = keep;
  mLinkExpectedPos = pos0 + nFrames;
  mLinkWasRunning = running;
}

// ---------------------------------------------------------------------------
// 保存と復元

void C700Plugin::PutLinkState(ChunkReader* chunk) const
{
  // 連携していなければ書かない（保存内容を今までと同じにする）
  if (mLinkMode == kModeOff)
    return;
  const int32_t data[5] = { kLinkChunkVersion, mLinkMode, mLinkGroup, mLinkChannel, mLinkDelayIndex };
  chunk->addChunk(kLinkChunkId, data, sizeof(data));
}

void C700Plugin::RestoreLinkState(const uint8_t* data, int size)
{
  mLinkMode = kModeOff;
  int pos = 0;
  while (size - pos >= 8)
  {
    const int type = ReadIntLE(data + pos);
    const int len = ReadIntLE(data + pos + 4);
    if (len < 0 || len > size - pos - 8)
      break;
    if (type == kLinkChunkId && len >= 20 && ReadIntLE(data + pos + 8) == kLinkChunkVersion)
    {
      mLinkMode = ReadIntLE(data + pos + 12);
      mLinkGroup = ReadIntLE(data + pos + 16);
      mLinkChannel = ReadIntLE(data + pos + 20);
      mLinkDelayIndex = ReadIntLE(data + pos + 24);
      break;
    }
    pos += 8 + len;
  }
  ApplyLinkSettings();
}
