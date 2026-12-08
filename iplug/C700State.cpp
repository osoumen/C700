// C700 の iPlug2 版の保存と復元。
//
// 新しい形式（SerializeState が書く）:
//   int magic = 'C7ST', int version = 1, int size, 続けて size バイトの状態チャンク
//   状態チャンクは旧 VST2 版と同じ ChunkReader 形式（C700Kernel::CreateStateChunk）で、
//   パラメータだけは正規化値ではなく実際の値で入れる。
//   iPlug2 は VST2 ではこの前に 'pfft' ヘッダを付け、VST3 では後ろにバイパスの状態を付ける。
//
// 読み込める旧形式:
//   - 旧 VST2 版のチャンク（fxb / fxp と同じ。ヘッダなし）: UnserializeState で判別する
//   - 旧 AU 版の ClassInfo（"data" に AUBase のパラメータ、pgNNN などのキー）: SetState で判別する
#include "C700Kernel.h"   // iPlug2 のヘッダより先に読み込む（C700Plugin.cpp 参照）
#include "C700Plugin.h"

#include <cstring>

namespace
{
  const int kStateMagic = 'C7ST';
  const int kStateVersion = 1;

  int ReadIntLE(const uint8_t* p)
  {
    return static_cast<int>(p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24));
  }

  // 旧 VST2 版のチャンクが単体プリセット（fxp）のものかどうか。
  // 旧 fxp のチャンクには音色が1つだけ入っていて、パラメータは入っていない。
  // iPlug2 はヘッダのないチャンクをバンクか単体か区別せずに渡すので、中身で判別する。
  bool IsLegacyPresetChunk(const uint8_t* data, int size)
  {
    int pos = 0;
    int programs = 0;
    while (size - pos > 8)
    {
      const int type = ReadIntLE(data + pos);
      const int len = ReadIntLE(data + pos + 4);
      if (type < kNumberOfParameters)
        return false;
      if (type >= CKID_PROGRAM_DATA && type < CKID_PROGRAM_DATA + 128)
        programs++;
      else
        return false;
      if (len < 0 || len > size - pos - 8)
        break;
      pos += 8 + len;
    }
    return programs == 1;
  }
}

void C700Plugin::SetRealParamFunc(int paramID, float value, void* userData)
{
  C700Plugin* This = static_cast<C700Plugin*>(userData);
  if (paramID < 0 || paramID >= This->NParams())
    return;
  This->GetParam(paramID)->Set(value);
  This->OnParamChange(paramID);
}

void C700Plugin::SetNormalizedParamFunc(int paramID, float value, void* userData)
{
  C700Plugin* This = static_cast<C700Plugin*>(userData);
  if (paramID < 0 || paramID >= This->NParams())
    return;
  // 旧 VST2 版と同じ float の計算で実際の値に直す（iPlug2 の SetNormalized は double で計算するので値がわずかにずれる）
  const float real = ConvertFromVSTValue(value, C700Kernel::GetParameterMin(paramID), C700Kernel::GetParameterMax(paramID));
  This->GetParam(paramID)->Set(real);
  This->OnParamChange(paramID);
}

bool C700Plugin::SerializeState(IByteChunk& chunk) const
{
  ChunkReader* state = mKernel->CreateStateChunk(false, true);
  PutLinkState(state);   // 複数インスタンスの連携の設定（カーネルは読み飛ばす）
  int magic = kStateMagic;
  int version = kStateVersion;
  int size = state->GetDataUsed();
  chunk.Put(&magic);
  chunk.Put(&version);
  chunk.Put(&size);
  chunk.PutBytes(state->GetDataPtr(), size);
  delete state;
  return true;
}

int C700Plugin::UnserializeState(const IByteChunk& chunk, int startPos)
{
  const uint8_t* data = chunk.GetData() + startPos;
  const int left = chunk.Size() - startPos;

  if (left >= 12 && ReadIntLE(data) == kStateMagic)
  {
    const int version = ReadIntLE(data + 4);
    const int size = ReadIntLE(data + 8);
    if (version > kStateVersion || size < 0 || size > left - 12)
      return -1;
    RestoreScope restoring(*this);
    mKernel->RestoreStateChunk(data + 12, size, false, SetRealParamFunc, this);
    RestoreLinkState(data + 12, size);
    MarkLinkDirty();
    return startPos + 12 + size;
  }

  // 旧 VST2 版のチャンク（パラメータは正規化値で入っている）
  if (left <= 0)
    return -1;
  const bool isPreset = IsLegacyPresetChunk(data, left);
  RestoreScope restoring(*this);
  mKernel->RestoreStateChunk(data, left, isPreset, SetNormalizedParamFunc, this);
  MarkLinkDirty();
  return chunk.Size();
}

#if defined AU_API
// 旧 AU 版の ClassInfo を読む。新しい形式なら iPlug2 の標準の処理に任せる。
OSStatus C700Plugin::SetState(CFPropertyListRef pPropList)
{
  if (!pPropList || CFGetTypeID(pPropList) != CFDictionaryGetTypeID())
    return kAudioUnitErr_InvalidPropertyValue;

  CFDictionaryRef dict = static_cast<CFDictionaryRef>(pPropList);

  // プリセット名を、ホストのユーザープリセットの名前として覚えておく（AUBase と同じ）。
  // GetState と kAudioUnitProperty_PresentPreset で返す（iplug/patches の IPlugAU の変更）
  CFStringRef cfname = static_cast<CFStringRef>(CFDictionaryGetValue(dict, CFSTR(kAUPresetNameKey)));
  if (cfname && CFGetTypeID(cfname) == CFStringGetTypeID())
  {
    char name[256];
    if (CFStringGetCString(cfname, name, sizeof(name), kCFStringEncodingUTF8))
      SetAUUserPresetName(name);
  }

  CFDataRef cfdata = static_cast<CFDataRef>(CFDictionaryGetValue(dict, CFSTR(kAUPresetDataKey)));
  if (!cfdata || CFGetTypeID(cfdata) != CFDataGetTypeID())
    return kAudioUnitErr_InvalidPropertyValue;

  const uint8_t* bytes = CFDataGetBytePtr(cfdata);
  const CFIndex len = CFDataGetLength(cfdata);
  if (len >= 4 && ReadIntLE(bytes) == kStateMagic)
  {
    // 新しい形式。IPlugAU::SetState は private で呼べないので、同じことをここで行う
    IByteChunk chunk;
    chunk.PutBytes(bytes, static_cast<int>(len));
    if (UnserializeState(chunk, 0) < 0)
      return kAudioUnitErr_InvalidPropertyValue;
    OnRestoreState();
    return noErr;
  }

  // 旧形式。識別子は旧版と同じなので、念のため確認だけする
  int type = 0, subtype = 0, mfr = 0;
  auto getInt = [dict](CFStringRef key, int* out) {
    CFNumberRef n = static_cast<CFNumberRef>(CFDictionaryGetValue(dict, key));
    return n && CFGetTypeID(n) == CFNumberGetTypeID() && CFNumberGetValue(n, kCFNumberSInt32Type, out);
  };
  if (!getInt(CFSTR(kAUPresetTypeKey), &type) || !getInt(CFSTR(kAUPresetSubtypeKey), &subtype) ||
      !getInt(CFSTR(kAUPresetManufacturerKey), &mfr) ||
      type != GetAUPluginType() || subtype != GetUniqueID() || mfr != GetMfrID())
    return kAudioUnitErr_InvalidPropertyValue;

  RestoreScope restoring(*this);

  // "data" は AUBase::SaveState の形式（ビッグエンディアン）:
  //   { UInt32 scope, UInt32 element, UInt32 count, { UInt32 paramID, Float32 value } * count } の繰り返し
  auto be32 = [](const uint8_t* p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]); };
  CFIndex pos = 0;
  bool hasProgram2 = false;   // MIDI チャンネル毎の設定が無かった頃（オムニ専用だった頃）のデータには無い
  bool hasLegacyMonoMode = false;   // 旧 AU 版のデータには無い。無ければモノモードを以前の動作にする
  while (len - pos >= 12)
  {
    const uint32_t scope = be32(bytes + pos);
    const uint32_t element = be32(bytes + pos + 4);
    const uint32_t count = be32(bytes + pos + 8);
    pos += 12;
    for (uint32_t i = 0; i < count && len - pos >= 8; i++, pos += 8)
    {
      const uint32_t paramID = be32(bytes + pos);
      uint32_t raw = be32(bytes + pos + 4);
      float value;
      std::memcpy(&value, &raw, sizeof(value));
      if (scope == kAudioUnitScope_Global && element == 0 && paramID < static_cast<uint32_t>(kNumberOfParameters))
      {
        SetRealParamFunc(static_cast<int>(paramID), value, this);
        if (paramID == kParam_program_2)
          hasProgram2 = true;
        if (paramID == kParam_legacyMonoMode)
          hasLegacyMonoMode = true;
      }
    }
  }

  // 音色と曲ごとの設定（旧 AU 版と同じく、パラメータの後に読む）。
  // Omni モードの項目が無いデータは Poly モードになる（表の初期値）が、オムニ専用だった頃のデータは Omni モードにする
  if (!hasLegacyMonoMode)
    SetRealParamFunc(kParam_legacyMonoMode, 1.f, this);
  mKernel->RestoreStateFromDict(dict);
  if (!hasProgram2 && !CFDictionaryContainsKey(dict, CFSTR("omnimode")))
    mKernel->SetPropertyValue(kAudioUnitCustomProperty_OmniMode, 1);
  MarkLinkDirty();

  OnRestoreState();
  return noErr;
}

// IPlugAU::GetState と同じ内容（IPlugAU::GetState は private で呼べない）。
// "name" はホストが設定したユーザープリセットの名前。無ければ、旧 AU 版が常に書いていた "C700"
OSStatus C700Plugin::GetState(CFPropertyListRef* ppPropList)
{
  CFMutableDictionaryRef dict = CFDictionaryCreateMutable(0, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  auto putInt = [dict](CFStringRef key, int value) {
    CFNumberRef n = CFNumberCreate(0, kCFNumberSInt32Type, &value);
    CFDictionarySetValue(dict, key, n);
    CFRelease(n);
  };
  putInt(CFSTR(kAUPresetVersionKey), GetPluginVersion(false));
  putInt(CFSTR(kAUPresetTypeKey), GetAUPluginType());
  putInt(CFSTR(kAUPresetSubtypeKey), GetUniqueID());
  putInt(CFSTR(kAUPresetManufacturerKey), GetMfrID());

  CFStringRef name = CFStringCreateWithCString(0, HasAUUserPreset() ? GetAUUserPresetName() : "C700", kCFStringEncodingUTF8);
  if (name)
  {
    CFDictionarySetValue(dict, CFSTR(kAUPresetNameKey), name);
    CFRelease(name);
  }

  IByteChunk chunk;
  if (SerializeState(chunk))
  {
    CFDataRef data = CFDataCreate(0, chunk.GetData(), chunk.Size());
    CFDictionarySetValue(dict, CFSTR(kAUPresetDataKey), data);
    CFRelease(data);
  }

  *ppPropList = dict;
  return noErr;
}
#endif
