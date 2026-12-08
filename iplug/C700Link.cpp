// 複数インスタンスの連携（試作）。C700Link.h 参照
#include "C700Link.h"

namespace c700link
{
  namespace
  {
    std::atomic<int> gNextId{1};

    Group* Groups()
    {
      // プロセスが終わるまで解放しない
      static Group* groups = new Group[kNumGroups];
      return groups;
    }

    bool ValidGroup(int group) { return group >= 0 && group < kNumGroups; }
  }

  int NewInstanceId() { return gNextId.fetch_add(1); }

  std::atomic<int>& HwReleaseGen()
  {
    static std::atomic<int> gen{0};
    return gen;
  }

  Group& GetGroup(int index) { return Groups()[ValidGroup(index) ? index : 0]; }

  bool ClaimParent(int group, int id)
  {
    if (!ValidGroup(group))
      return false;
    int expected = 0;
    Group& g = GetGroup(group);
    if (g.parent.compare_exchange_strong(expected, id) || expected == id)
    {
      g.lateEvents.store(0);
      g.droppedEvents.store(0);
      g.minSlack.store(INT_MAX);
      return true;
    }
    return false;
  }

  void ReleaseParent(int group, int id)
  {
    if (!ValidGroup(group))
      return;
    int expected = id;
    GetGroup(group).parent.compare_exchange_strong(expected, 0);
  }

  int ClaimPort(int group, int id)
  {
    if (!ValidGroup(group))
      return -1;
    Group& g = GetGroup(group);
    for (int i = 0; i < kMaxChildren; i++)
    {
      int expected = 0;
      if (g.portOwner[i].compare_exchange_strong(expected, id) || expected == id)
        return i;
    }
    return -1;
  }

  void ReleasePort(int group, int port, int id)
  {
    if (!ValidGroup(group) || port < 0 || port >= kMaxChildren)
      return;
    int expected = id;
    GetGroup(group).portOwner[port].compare_exchange_strong(expected, 0);
  }

  int CountChildren(int group)
  {
    if (!ValidGroup(group))
      return 0;
    int n = 0;
    for (auto& o : GetGroup(group).portOwner)
      if (o.load() != 0)
        n++;
    return n;
  }
}
