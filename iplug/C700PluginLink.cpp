// C700 の iPlug2 版: 複数インスタンスの連携。仕組みは C700Link.h 参照
#include "C700Kernel.h"   // iPlug2 のヘッダより先に読み込む（C700Plugin.cpp 参照）
#include "C700Plugin.h"

#include <chrono>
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
  {
    {
      Group& g = GetGroup(GroupOf(active));
      std::lock_guard<std::mutex> lock(g.mutex);
      if (g.parentKernel == mKernel)
        g.parentKernel = nullptr;
    }
    ReleaseParent(GroupOf(active), mInstanceId);
    RemoveAllLinkedSlots();
  }
  else if (Role(active) == kModeChild)
  {
    RegisterLinkChild(GroupOf(active), PortOf(active), false);
    ReleasePort(GroupOf(active), PortOf(active), mInstanceId);
  }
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
      Group& g = GetGroup(mLinkGroup);
      g.delay.store(LinkDelaySamples());
      std::lock_guard<std::mutex> lock(g.mutex);
      g.parentKernel = mKernel;
    }
    else
    {
      // グループに親が既にいれば子になる（親のトラックを複製したときなど）。保存する役割も子にする
      mLinkMode = kModeChild;
    }
  }
  if (mLinkMode == kModeChild)
  {
    mLinkPort = ClaimPort(mLinkGroup, mInstanceId);
    if (mLinkPort >= 0)
    {
      active = kModeChild | (mLinkGroup << 4) | (mLinkPort << 8) | (mLinkChannel << 16);
      RegisterLinkChild(mLinkGroup, mLinkPort, true);
    }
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
      const int children = CountChildren(mLinkGroup);
      snprintf(buf, sizeof(buf), "Parent of group %d: %d %s", group, children, children == 1 ? "child" : "children");
      if (mLinkSrcnShortage > 0)
        snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf), ", %d samples not loaded", mLinkSrcnShortage);
      break;
    }
    case kModeChild:
      if (mLinkClaimFailed)
        snprintf(buf, sizeof(buf), "Group %d has no free slot. Playing standalone.", group);
      else if (GetGroup(mLinkGroup).parent.load() == 0)
        snprintf(buf, sizeof(buf), "Waiting for the parent of group %d. Playing standalone.", group);
      else
        snprintf(buf, sizeof(buf), "Child of group %d", group);
      break;
    default:
      snprintf(buf, sizeof(buf), "Not linked");
      break;
  }
  return buf;
}

// 状態の 2 行目。次にすることの案内
std::string C700Plugin::LinkHint() const
{
  if (mLinkMode == kModeParent)
  {
    const Group& g = GetGroup(mLinkGroup);
    if (g.lateEvents.load() > 0)
      return "Some events were late. Route the children's outputs to this sidechain.";
    if (CountChildren(mLinkGroup) == 0)
      return "Turn on Link in other C700s to add them as children.";
  }
  else if (mLinkMode == kModeChild && !mLinkClaimFailed && GetGroup(mLinkGroup).parent.load() != 0)
    return "Route this track's output to the parent's sidechain input.";
  return std::string();
}

// メインの画面の Link の横に出す役割
std::string C700Plugin::LinkRoleText() const
{
  std::string s;
  switch (mLinkMode)
  {
    case kModeParent: s = "Parent"; break;
    case kModeChild:
      if (mLinkClaimFailed)
        s = "Full";
      else if (GetGroup(mLinkGroup).parent.load() == 0)
        s = "Waiting";
      else
        s = "Child";
      break;
    default:
      return "Off";
  }
  if (mLinkGroup > 0)
    s += " " + std::to_string(mLinkGroup + 1);
  return s;
}

// Link を On にしたとき、グループに親がいなければ親、いれば子になる。
// 決めた役割は保存するので、ソングを開き直しても読み込まれる順番で入れ替わらない
void C700Plugin::SetLinkOn(bool on)
{
  if (!on)
    mLinkMode = kModeOff;
  else if (mLinkMode == kModeOff)
    mLinkMode = GetGroup(mLinkGroup).parent.load() == 0 ? kModeParent : kModeChild;
  else
    return;
  ApplyLinkSettings();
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

  // 枠ごとのパラメータの変更。単独で動くときと同じく、ブロックの先頭で効く（MIDI イベントより先に積む）。
  // Omni モードでは Multi Bank B〜D を使わないので、Omni モードが変わったらその値も送り直す
  uint64_t dirty = mLinkParamDirty.exchange(0, std::memory_order_acquire);
  const bool omni = mKernel->IsOmniMode();
  if (omni != mLinkSentOmni)
  {
    mLinkSentOmni = omni;
    dirty |= (uint64_t(1) << kParam_bankBmulti) | (uint64_t(1) << kParam_bankCmulti) | (uint64_t(1) << kParam_bankDmulti);
  }
  for (int id = 0; dirty && id < kNumberOfParameters; id++)
  {
    if (!(dirty & (uint64_t(1) << id)))
      continue;
    Event pe;
    pe.pos = running ? pos0 : kImmediate;
    pe.frame = 0;
    pe.status = kParamStatus;
    pe.d1 = static_cast<uint8_t>(id);
    pe.value = mLinkParamValue[id].load(std::memory_order_relaxed);
    if (omni && (id == kParam_bankBmulti || id == kParam_bankCmulti || id == kParam_bankDmulti))
      pe.value = 0.f;
    if (!g.ports[port].Push(pe))
      g.droppedEvents.fetch_add(1, std::memory_order_relaxed);
  }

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
      DispatchLinkEvent(e, 0);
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
        e.slot = static_cast<uint8_t>(p + 1);   // 子の枠で鳴らす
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
      DispatchLinkEvent(ev, frame);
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

// ---------------------------------------------------------------------------
// 子の音色と設定を親に写す（メインスレッド）

namespace
{
  double NowSeconds()
  {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
  }

  // 子の波形に割り当てる波形番号の範囲。親の自分の音色は今までどおりプログラム番号（0〜127）なので、
  // それと重ならない 128〜255 を使う
  const int kChildSrcnFirst = 128;
  const int kChildSrcnEnd = 256;

  // 差し替えた音色を残しておく時間。Old / Relaxed エンジンは、鳴っているボイスが波形のメモリを直接指している
  const double kRetireSeconds = 10.0;
}

// 子: 自分のカーネルをグループに登録する（親が音色と設定を読む）
void C700Plugin::RegisterLinkChild(int group, int port, bool reg)
{
  if (port < 0 || port >= kMaxChildren)
    return;
  Group& g = GetGroup(group);
  std::lock_guard<std::mutex> lock(g.mutex);
  g.childKernel[port] = reg ? mKernel : nullptr;
  g.instGen[port].fetch_add(1);
}

// 子: 音色が変わったことを親に知らせる
void C700Plugin::MarkLinkDirty()
{
  const int active = mLinkActive.load(std::memory_order_acquire);
  if (Role(active) != kModeChild)
    return;
  const int port = PortOf(active);
  if (port < kMaxChildren)
    GetGroup(GroupOf(active)).instGen[port].fetch_add(1);
}

int C700Plugin::AllocLinkSrcn()
{
  for (int i = kChildSrcnFirst; i < kChildSrcnEnd; i++)
    if (!mLinkSrcnUsed[i])
    {
      mLinkSrcnUsed[i] = true;
      return i;
    }
  return -1;
}

// 親: 子の音色を写し、波形を自分の RAM に置く
void C700Plugin::UpdateLinkedInstruments(int port, const InstParams* src)
{
  LinkedSlot& s = mLinkedSlots[port];
  const int slot = port + 1;
  C700Driver* drv = mKernel->GetDriver();
  auto ni = std::unique_ptr<LinkedInsts>(new LinkedInsts());

  for (int prog = 0; prog < 128; prog++)
  {
    InstParams& vp = ni->vp[prog];
    vp = src[prog];
    if (src[prog].brrData() && src[prog].brrSize() > 0)
      ni->brr[prog].assign(src[prog].brrData(), src[prog].brrData() + src[prog].brrSize());
    // 波形は自分のコピーを指す（子のメモリは子が自由に解放する）
    BRRData copy;
    copy.data = ni->brr[prog].empty() ? nullptr : ni->brr[prog].data();
    copy.size = static_cast<int>(ni->brr[prog].size());
    vp.setBRRData(&copy);

    const bool had = s.srcn[prog] >= 0;
    if (vp.hasBrrData())
    {
      bool changed = !had || !s.insts || s.insts->brr[prog] != ni->brr[prog] || s.insts->vp[prog].lp != vp.lp;
      if (!had)
        s.srcn[prog] = AllocLinkSrcn();
      if (s.srcn[prog] >= 0)
      {
        if (changed)
          drv->SetBrrSample(s.srcn[prog], vp.brrData(), vp.brrSize(), vp.lp);
        drv->SetSrcn(slot, prog, s.srcn[prog]);
      }
      else
      {
        // 波形番号が足りない。鳴らさない（波形が無いものとして扱う）
        s.srcn[prog] = -2;
        const BRRData none;
        vp.setBRRData(&none);
      }
    }
    else if (had)
    {
      drv->DelBrrSample(s.srcn[prog]);
      mLinkSrcnUsed[s.srcn[prog]] = false;
      s.srcn[prog] = -1;
    }
    else
      s.srcn[prog] = -1;
  }

  if (s.insts)
  {
    drv->ReplaceVPSet(ni->vp, slot);
    mRetiredInsts.push_back({ NowSeconds(), std::move(s.insts) });
  }
  else
    drv->SetVPSet(ni->vp, slot);   // 初めて: チャンネルの状態もこの表で初期化する
  drv->RefreshKeyMap(slot);
  s.insts = std::move(ni);

  mLinkSrcnShortage = 0;
  for (auto& ls : mLinkedSlots)
    for (int n : ls.srcn)
      if (n == -2)
        mLinkSrcnShortage++;
}

// 親: 子の枠ごとのパラメータを設定する。C700Kernel::SetParameter の同じパラメータの処理の、枠ごと版
void C700Plugin::ApplySlotParam(int slot, int id, float value, int frame)
{
  C700Driver* drv = mKernel->GetDriver();
  const int ch0 = slot * 16;
  switch (id)
  {
    case kParam_velocity:
      switch (static_cast<int>(value))
      {
        case 0: drv->SetVelocityMode(kVelocityMode_Constant, slot); break;
        case 2: drv->SetVelocityMode(kVelocityMode_Linear, slot); break;
        default: drv->SetVelocityMode(kVelocityMode_Square, slot); break;
      }
      break;
    case kParam_bendrange: drv->SetPBRange(value, slot); break;
    case kParam_gain: drv->SetGain(value, slot); break;
    case kParam_vibrate: drv->SetVibFreq(ch0, value); break;
    case kParam_vibdepth2: drv->SetVibDepth(ch0, value); break;
    case kParam_bankAmulti: drv->SetMultiMode(0, value != 0, slot); break;
    case kParam_bankBmulti: drv->SetMultiMode(1, value != 0, slot); break;
    case kParam_bankCmulti: drv->SetMultiMode(2, value != 0, slot); break;
    case kParam_bankDmulti: drv->SetMultiMode(3, value != 0, slot); break;
    case kParam_program: mKernel->HandleProgramChange(ch0, static_cast<int>(value), frame); break;
    case kParam_vibdepth: mKernel->HandleControlChange(ch0, 1, static_cast<int>(value), frame); break;
    default:
      if (id >= kParam_program_2 && id <= kParam_program_16)
        mKernel->HandleProgramChange(ch0 + id - kParam_program_2 + 1, static_cast<int>(value), frame);
      else if (id >= kParam_vibdepth_2 && id <= kParam_vibdepth_16)
        mKernel->HandleControlChange(ch0 + id - kParam_vibdepth_2 + 1, 1, static_cast<int>(value), frame);
      break;
  }
}

void C700Plugin::DispatchLinkEvent(const Event& e, int frame)
{
  if (e.status == kParamStatus)
  {
    if (e.slot > 0)   // 親自身のパラメータはイベントにしない
      ApplySlotParam(e.slot, e.d1, e.value, frame);
  }
  else
    DispatchToKernel(e.status, e.d1, e.d2, frame, e.slot);
}

// 親: つないだときに、子の枠ごとのパラメータを全部写す（そのあとの変更はイベントで届く）
void C700Plugin::UpdateLinkedParams(int port, C700Kernel* child)
{
  for (int id = 0; id < kNumberOfParameters; id++)
  {
    if (!IsSlotParam(id))
      continue;
    float v = child->GetParameter(id);
    if (id == kParam_bankBmulti)
      v = child->IsMultiBankOn(1) ? v : 0.f;
    else if (id == kParam_bankCmulti)
      v = child->IsMultiBankOn(2) ? v : 0.f;
    else if (id == kParam_bankDmulti)
      v = child->IsMultiBankOn(3) ? v : 0.f;
    ApplySlotParam(port + 1, id, v);
  }
}

// 親: 子の枠を片付ける（子が外れたとき）
void C700Plugin::RemoveLinkedSlot(int port)
{
  LinkedSlot& s = mLinkedSlots[port];
  if (!s.active)
    return;
  const int slot = port + 1;
  C700Driver* drv = mKernel->GetDriver();
  for (int ch = 0; ch < 16; ch++)
    mKernel->HandleControlChange(slot * 16 + ch, 120, 0, 0);   // その枠の音を止める
  drv->ReplaceVPSet(nullptr, slot);
  for (int prog = 0; prog < 128; prog++)
  {
    if (s.srcn[prog] >= 0)
    {
      drv->DelBrrSample(s.srcn[prog]);
      mLinkSrcnUsed[s.srcn[prog]] = false;
    }
    s.srcn[prog] = -1;
  }
  if (s.insts)
    mRetiredInsts.push_back({ NowSeconds(), std::move(s.insts) });
  s.active = false;
  s.instGen = -1;
}

void C700Plugin::RemoveAllLinkedSlots()
{
  for (int port = 0; port < kMaxChildren; port++)
    RemoveLinkedSlot(port);
  mLinkSrcnShortage = 0;
}

// 親: 子の音色と設定の世代を見て、変わっていれば写し直す。OnIdle から呼ぶ
void C700Plugin::SyncLinkedChildren()
{
  const double now = NowSeconds();
  for (size_t i = 0; i < mRetiredInsts.size();)
  {
    if (now - mRetiredInsts[i].time > kRetireSeconds)
      mRetiredInsts.erase(mRetiredInsts.begin() + i);
    else
      i++;
  }

  const int active = mLinkActive.load();
  if (Role(active) != kModeParent)
  {
    RemoveAllLinkedSlots();
    return;
  }

  Group& g = GetGroup(GroupOf(active));
  std::lock_guard<std::mutex> lock(g.mutex);
  for (int port = 0; port < kMaxChildren; port++)
  {
    LinkedSlot& s = mLinkedSlots[port];
    C700Kernel* child = g.childKernel[port];
    if (!child)
    {
      RemoveLinkedSlot(port);
      continue;
    }
    const bool first = !s.active;
    s.active = true;
    const int ig = g.instGen[port].load();
    if (first || ig != s.instGen)
    {
      s.instGen = ig;
      UpdateLinkedInstruments(port, child->GetVP());
    }
    if (first)
      UpdateLinkedParams(port, child);
  }

  // RAM の使用量（自分の音色とエコー + 子の波形）
  int ram = static_cast<int>(mKernel->GetPropertyValue(kAudioUnitCustomProperty_TotalRAM));
  for (auto& s : mLinkedSlots)
    if (s.active && s.insts)
      for (int prog = 0; prog < 128; prog++)
        if (s.srcn[prog] >= 0)
          ram += s.insts->vp[prog].brrSize();
  g.totalRam.store(ram);
}

// 実機の受け渡し（OnIdle から呼ぶ）。USB の実機は先に開いたインスタンスだけが使えるので、
// 親のいる子は離し、親（と親のいない子）はほかが離したときに探し直す。連携していないインスタンスは今までどおり
void C700Plugin::UpdateLinkHw()
{
  const int active = mLinkActive.load();
  const int role = Role(active);
  const bool want = !(role == kModeChild && GetGroup(GroupOf(active)).parent.load() != 0);
  if (want != mLinkHwEnabled)
  {
    mLinkHwEnabled = want;
    if (want)
    {
      mLinkHwGen = HwReleaseGen().load();
      mKernel->SetHwEnabled(true);
    }
    else
      ReleaseHw();
  }
  if (want && role != kModeOff)
  {
    const int gen = HwReleaseGen().load();
    if (gen != mLinkHwGen)
    {
      mLinkHwGen = gen;
      mKernel->RetryHw();
    }
  }
}

// 実機を離す。掴んでいたなら、ほかのインスタンスが探し直せるように知らせる
void C700Plugin::ReleaseHw()
{
  const bool had = mKernel->IsHwAvailable();
  mKernel->SetHwEnabled(false);
  if (had)
  {
    HwReleaseGen().fetch_add(1);
    mLinkHwGen = HwReleaseGen().load();
  }
}

// ---------------------------------------------------------------------------
// 連携しているときの GUI のプロパティ（メインスレッド）

C700Kernel* C700Plugin::LockLinkParent(std::unique_lock<std::mutex>& lock)
{
  const int active = mLinkActive.load();
  if (Role(active) != kModeChild)
    return nullptr;
  Group& g = GetGroup(GroupOf(active));
  lock = std::unique_lock<std::mutex>(g.mutex);
  if (!g.parentKernel)
    lock.unlock();
  return g.parentKernel;
}

bool C700Plugin::LinkGetPropertyValue(int propId, double& value)
{
  const int active = mLinkActive.load();
  // 親: 子がいれば、RAM の使用量は子の波形を含めたもの
  if (Role(active) == kModeParent && propId == kAudioUnitCustomProperty_TotalRAM)
  {
    for (auto& s : mLinkedSlots)
      if (s.active)
      {
        value = GetGroup(GroupOf(active)).totalRam.load();
        return true;
      }
    return false;
  }

  std::unique_lock<std::mutex> lock;
  C700Kernel* parent = LockLinkParent(lock);

  if (propId == kProp_LinkedChild)
  {
    value = parent ? 1.0 : 0.0;
    return true;
  }
  if (propId >= kProp_DisplayParamBase && propId < kProp_DisplayParamBase + kNumberOfParameters)
  {
    const int id = propId - kProp_DisplayParamBase;
    value = (parent && !IsSlotParam(id)) ? parent->GetParameter(id) : GetParam(id)->Value();
    return true;
  }
  if (!parent)
    return false;

  const int slot = PortOf(active) + 1;
  if (IsSharedProperty(propId))
  {
    auto it = mPropertyParams.find(propId);
    if (it != mPropertyParams.end() && it->second.dataType == propertyDataTypeDouble)
      value = parent->GetPropertyDoubleValue(propId);
    else
      value = parent->GetPropertyValue(propId);
    return true;
  }
  if (propId == kAudioUnitCustomProperty_TotalRAM)
  {
    value = GetGroup(GroupOf(active)).totalRam.load();
    return true;
  }
  // 発音数の表示: 親のドライバでの、自分の枠のチャンネルの発音数
  if (propId >= kAudioUnitCustomProperty_NoteOnTrack_1 && propId <= kAudioUnitCustomProperty_NoteOnTrack_16)
  {
    const int ch = propId - kAudioUnitCustomProperty_NoteOnTrack_1;
    const int notes = parent->GetDriver()->GetNoteOnNotes(slot * 16 + ch);
    if (notes > mLinkMaxNote[ch])
      mLinkMaxNote[ch] = notes;
    value = notes;
    return true;
  }
  if (propId >= kAudioUnitCustomProperty_MaxNoteTrack_1 && propId <= kAudioUnitCustomProperty_MaxNoteTrack_16)
  {
    value = mLinkMaxNote[propId - kAudioUnitCustomProperty_MaxNoteTrack_1];
    return true;
  }
  // Total: 親のドライバでの、自分の枠の 16 チャンネルの合計の発音数の最大（単独のときと同じく、このインスタンスの分だけ）。
  // チャンネルごとの表示とは別に数える（Omni モードではチャンネルごとの表示が隠れていて読まれない）
  if (propId == kAudioUnitCustomProperty_MaxNoteOnTotal)
  {
    int total = 0;
    for (int ch = 0; ch < 16; ch++)
      total += parent->GetDriver()->GetNoteOnNotes(slot * 16 + ch);
    if (total > mLinkMaxTotal)
      mLinkMaxTotal = total;
    value = mLinkMaxTotal;
    return true;
  }
  return false;
}

bool C700Plugin::LinkGetPropertyString(int propId, std::string& str)
{
  if (!IsSharedProperty(propId))
    return false;
  std::unique_lock<std::mutex> lock;
  C700Kernel* parent = LockLinkParent(lock);
  if (!parent)
    return false;
  const char* s = static_cast<const char*>(parent->GetPropertyPtrValue(propId));
  str = s ? s : "";
  return true;
}

bool C700Plugin::LinkBlocksPropertySet(int propId)
{
  std::unique_lock<std::mutex> lock;
  C700Kernel* parent = LockLinkParent(lock);
  if (!parent)
    return false;
  // 発音数の最大のリセット（表示をクリック）は自分の表示の値を消す
  if (propId >= kAudioUnitCustomProperty_MaxNoteTrack_1 && propId <= kAudioUnitCustomProperty_MaxNoteTrack_16)
  {
    mLinkMaxNote[propId - kAudioUnitCustomProperty_MaxNoteTrack_1] = 0;
    return true;
  }
  if (propId == kAudioUnitCustomProperty_MaxNoteOnTotal)
  {
    mLinkMaxTotal = 0;
    return true;
  }
  return IsSharedProperty(propId);
}
