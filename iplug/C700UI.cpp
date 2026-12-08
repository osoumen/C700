// C700 の iPlug2 版の GUI の組み立て。
// 旧 GUI と同じ表（ControlInstacnesDefs.h の sCntl[]）から部品を作る。
//
// 表の ID で、部品のつなぎ先が決まる（旧 GUI の C700GUI::valueChanged と同じ）:
//   - 64000 未満: パラメータ（kParam_*）。同じパラメータを複数の部品に割り当てるため 1000 の倍数が足してある
//   - 64000〜69999: プロパティ（kAudioUnitCustomProperty_*）。同じく 1000 の倍数が足してある
//   - 70000 以上: コマンド（kControl*）
//
// メインの画面のほか、録音設定の画面（RecordingViewCntls.h の sRecordingViewCntls[]）とヘルプの画面も作る。
// 作らないもの: XMSNES 用の文字列と、その Copy ボタンの動作（旧 GUI でも無効になっている）
#include "C700Kernel.h"   // iPlug2 のヘッダより先に読み込む（C700Plugin.cpp 参照）
#include "ControlInstacnesDefs.h"
#include "RecordingViewCntls.h"
#include "C700UI.h"
#include "C700Link.h"

#if IPLUG_EDITOR

#include "C700Controls.h"

#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>

#ifdef OS_MAC
#include <CoreText/CoreText.h>
#endif

using namespace iplug;
using namespace iplug::igraphics;
using namespace c700ui;

namespace
{
  // 旧 GUI のラベルのフォント（GUIUtils.cpp の g_LabelFont: Arial Bold 9）
  const char* kLabelFontID = "Arial-Bold";

  EAlign ToAlign(CHoriTxtAlign a)
  {
    switch (a)
    {
      case kLeftText: return EAlign::Near;
      case kRightText: return EAlign::Far;
      default: return EAlign::Center;
    }
  }

  // 指定のファミリーとスタイルのフォントがシステムにあるか。
  // IGraphics::LoadFont はフォントが見つからないと落ちる（CoreTextHelpers::LoadPlatformFont）ので、先に確かめる
  bool PlatformFontExists(const char* family, ETextStyle style)
  {
#ifdef OS_MAC
    CFStringRef fam = CFStringCreateWithCString(NULL, family, kCFStringEncodingUTF8);
    CFStringRef sty = CFStringCreateWithCString(NULL, style == ETextStyle::Bold ? "Bold" : (style == ETextStyle::Italic ? "Italic" : "Regular"), kCFStringEncodingUTF8);
    CFStringRef keys[] = { kCTFontFamilyNameAttribute, kCTFontStyleNameAttribute };
    CFTypeRef values[] = { fam, sty };
    CFDictionaryRef dict = CFDictionaryCreate(NULL, (const void**)keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CTFontDescriptorRef desc = CTFontDescriptorCreateWithAttributes(dict);
    CFSetRef keySet = CFSetCreate(NULL, (const void**)keys, 2, &kCFTypeSetCallBacks);
    CFArrayRef matched = CTFontDescriptorCreateMatchingFontDescriptors(desc, keySet);
    const bool found = matched && CFArrayGetCount(matched) > 0;
    if (matched) CFRelease(matched);
    CFRelease(keySet); CFRelease(desc); CFRelease(dict); CFRelease(sty); CFRelease(fam);
    return found;
#elif defined OS_WIN
    // IGraphicsWin::LoadPlatformFont と同じく、そのファミリーがあるかを列挙で調べる
    LOGFONTW lf = {};
    lf.lfCharSet = DEFAULT_CHARSET;
    MultiByteToWideChar(CP_UTF8, 0, family, -1, lf.lfFaceName, LF_FACESIZE);
    HDC hdc = GetDC(NULL);
    // 見つかったらコールバックが -1 を返して列挙を止め、その値が返る（IGraphicsWin の GetHFont と同じ判定）
    const int result = EnumFontFamiliesExW(hdc, &lf, [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM) -> int { return -1; }, 0, 0);
    ReleaseDC(NULL, hdc);
    return result == -1;
#else
    return true;
#endif
  }

  // 旧 GUI のフォント名の、Windows での代わり。旧 GUI（VSTGUI）は Windows でも同じ名前を指定していたが、
  // Monaco などは Windows に無い。見つからないとラベルのフォントになるので、似た等幅のフォントにする
  // sizeRatio には、代わりのフォントの字を元のフォントと同じくらいの大きさにするための倍率を返す。
  // Monaco の代わりは Lucida Console（デザインが近く、字幅 0.60 em・字の高さもほぼ同じ。Consolas は 1 割ほど小さく細い）
  std::string SubstituteFamily(const std::string& family, float& sizeRatio)
  {
    sizeRatio = 1.f;
#ifdef OS_WIN
    if (family == "Monaco") return "Lucida Console";
    if (family == "Courier") return "Courier New";
#endif
    return family;
  }

  // 文字の大きさの補正。旧 GUI（VSTGUI）はフォントの大きさを CoreText のポイント（em の大きさ）として使っていた。
  // IGraphics の NanoVG の描画は、大きさを「アセンダからディセンダまでの高さ」として扱う（fontstash）ので、
  // そのままでは em が (ascender - descender) / unitsPerEm 倍だけ小さくなる。
  // フォントを読み込むときにこの比を求めておき、文字の大きさに掛ける（iPlug2 の Skia の描画と同じ補正）
  std::map<std::string, float> gFontScale;

  // vshift には、字（数字の 0）が上下の中央に来るための縦位置の補正（文字の大きさ IText::mSize に対する比）を返す。
  // Windows だけで求める（Mac の Monaco や Arial はずれがほとんど無いので補正しない）
  float MeasureFontScale(const char* family, ETextStyle style, float& vshift)
  {
    vshift = 0.f;
#ifdef OS_MAC
    CFStringRef fam = CFStringCreateWithCString(NULL, family, kCFStringEncodingUTF8);
    CFStringRef sty = CFStringCreateWithCString(NULL, style == ETextStyle::Bold ? "Bold" : (style == ETextStyle::Italic ? "Italic" : "Regular"), kCFStringEncodingUTF8);
    CFStringRef keys[] = { kCTFontFamilyNameAttribute, kCTFontStyleNameAttribute };
    CFTypeRef values[] = { fam, sty };
    CFDictionaryRef dict = CFDictionaryCreate(NULL, (const void**)keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CTFontDescriptorRef desc = CTFontDescriptorCreateWithAttributes(dict);
    CTFontRef font = CTFontCreateWithFontDescriptor(desc, 1.0, NULL);
    const float scale = font ? (float)(CTFontGetAscent(font) + CTFontGetDescent(font)) : 1.f;
    if (font) CFRelease(font);
    CFRelease(desc); CFRelease(dict); CFRelease(sty); CFRelease(fam);
    return scale > 0.f ? scale : 1.f;
#elif defined OS_WIN
    // NanoVG（fontstash / stb_truetype）が使うのと同じ値（TrueType の hhea の ascender・descender と head の unitsPerEm）で求める
    HDC hdc = CreateCompatibleDC(NULL);
    wchar_t face[LF_FACESIZE] = {};
    MultiByteToWideChar(CP_UTF8, 0, family, -1, face, LF_FACESIZE);
    HFONT font = CreateFontW(-1000, 0, 0, 0, style == ETextStyle::Bold ? FW_BOLD : FW_REGULAR, style == ETextStyle::Italic, 0, 0,
                             DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, face);
    HGDIOBJ old = SelectObject(hdc, font);
    auto be16 = [](const unsigned char* p) { return (int)(short)((p[0] << 8) | p[1]); };
    unsigned char hhea[8] = {}, head[20] = {};
    float scale = 1.f;
    const DWORD tagHhea = 'h' | ('h' << 8) | ('e' << 16) | ('a' << 24);   // GetFontData のタグはリトルエンディアン
    const DWORD tagHead = 'h' | ('e' << 8) | ('a' << 16) | ('d' << 24);
    if (GetFontData(hdc, tagHhea, 0, hhea, sizeof(hhea)) == sizeof(hhea) &&
        GetFontData(hdc, tagHead, 0, head, sizeof(head)) == sizeof(head))
    {
      const int ascender = be16(hhea + 4), descender = be16(hhea + 6);
      const int unitsPerEm = (head[18] << 8) | head[19];
      if (unitsPerEm > 0 && ascender - descender > 0)
      {
        scale = (float)(ascender - descender) / (float)unitsPerEm;
        // 字の上端（em = 1000 ピクセルの GDI のフォントでの、ベースラインからの高さ）
        GLYPHMETRICS gm = {};
        const MAT2 identity = { {0, 1}, {0, 0}, {0, 0}, {0, 1} };
        if (GetGlyphOutlineW(hdc, L'0', GGO_METRICS, &gm, 0, NULL, &identity) != GDI_ERROR && gm.gmptGlyphOrigin.y > 0)
        {
          // NanoVG が中央に置くのは、ベースラインから (ascender + descender) / 2 の高さ。字の中央はその上 glyphTop / 2。
          // 差（em 単位）を、文字の大きさ（= em × scale）に対する比にする
          const float glyphTop = gm.gmptGlyphOrigin.y / 1000.f;
          const float center = (float)(ascender + descender) / 2.f / (float)unitsPerEm;
          vshift = (glyphTop / 2.f - center) / scale;
        }
      }
    }
    SelectObject(hdc, old);
    DeleteObject(font);
    DeleteDC(hdc);
    return scale;
#else
    return 1.f;
#endif
  }

  // 旧 GUI と同じ大きさ（ポイント）で描く IText を作る
  IText Text(float pointSize, const IColor& color, const char* fontID, EAlign align)
  {
    auto it = gFontScale.find(fontID ? fontID : "");
    const float scale = it != gFontScale.end() ? it->second : 1.f;
    return IText(pointSize * scale, color, fontID, align);
  }

  // 表のフォント名から IGraphics のフォントを用意し、そのフォント ID を返す。
  // 旧 GUI（VSTGUI）はフォント名をそのまま使っていた。IGraphics はファミリー名とスタイルで探すので、
  // "Arial Bold" のように太さが付いた名前はファミリーとスタイルに分ける。見つからなければラベルのフォントを使う
  const char* UseFont(IGraphics* g, std::set<std::string>& loaded, const char* name)
  {
    if (!name || !name[0])
      return kLabelFontID;
    auto it = loaded.find(name);
    if (it != loaded.end())
      return it->c_str();

    std::string family(name);
    ETextStyle style = ETextStyle::Normal;
    const std::string boldSuffix = " Bold";
    if (family.size() > boldSuffix.size() && family.compare(family.size() - boldSuffix.size(), boldSuffix.size(), boldSuffix) == 0)
    {
      family.resize(family.size() - boldSuffix.size());
      style = ETextStyle::Bold;
    }
    float sizeRatio;
    family = SubstituteFamily(family, sizeRatio);
    if (!PlatformFontExists(family.c_str(), style) || !g->LoadFont(name, family.c_str(), style))
      return kLabelFontID;
    float vshift;
    gFontScale[name] = MeasureFontScale(family.c_str(), style, vshift) * sizeRatio;
    if (vshift != 0.f)
      TextVShiftTable()[name] = vshift / sizeRatio;
    return loaded.insert(name).first->c_str();
  }

  // 部品のつなぎ先
  struct Binding
  {
    int paramIdx = kNoParameter;   // パラメータにつなぐとき
    bool isProperty = false;       // プロパティにつなぐとき
    PropertyAccess access;
    double min = 0., max = 1.;     // 部品の値の範囲（実際の値）
  };

  // 部品 T を作り、つなぎ先と範囲を設定する。プロパティなら PropertyBound<T> にする。
  // T のコンストラクタは T(bounds, paramIdx, ...) の形
  template <class T, typename... Args>
  T* Create(const Binding& b, const IRECT& r, Args&&... args)
  {
    T* c;
    if (b.isProperty)
      c = new PropertyBound<T>(b.access, r, kNoParameter, std::forward<Args>(args)...);
    else
      c = new T(r, b.paramIdx, std::forward<Args>(args)...);
    c->SetRange(b.min, b.max);
    return c;
  }

  // 押しボタンのコマンド（旧 GUI の C700GUI::valueChanged と同じ）
  std::function<void(IControl*)> MakeCommand(int id, C700UIHost* host, std::function<bool()> preemphasis)
  {
    switch (id)
    {
      case kControlButtonLoad:
        return [host, preemphasis](IControl* c) {
          WDL_String fileName, path;
          c->GetUI()->PromptForFile(fileName, path, EFileAction::Open, "brr aif aiff aifc wav sd2 spc");
          if (fileName.GetLength())
            host->LoadFileToCurrentProgram(fileName.Get(), preemphasis());
        };
      case kControlButtonUnload:
        return [host](IControl*) { host->UnloadCurrentProgram(); };
      case kControlButtonSave:
      case kControlButtonSaveXI:
      {
        const bool asXI = (id == kControlButtonSaveXI);
        return [host, asXI](IControl* c) {
          // 音色が無ければ何もしない
          const std::string defaultName = host->DefaultSaveName(asXI ? "xi" : "brr");
          if (defaultName.empty())
            return;
          WDL_String fileName(defaultName.c_str()), path;
          c->GetUI()->PromptForFile(fileName, path, EFileAction::Save, asXI ? "xi" : "brr");
          if (fileName.GetLength())
            host->SaveCurrentProgram(fileName.Get(), asXI);
        };
      }
      case kControlButtonAutoSampleRate:
        return [host](IControl*) { host->AutoCalcSampleRate(); };
      case kControlButtonAutoKey:
        return [host](IControl*) { host->AutoCalcBaseKey(); };
      case kControlButtonKhaos:
        return [host](IControl*) { host->LoadKhaos(); };
      default:
        // kControlButtonCopy: 旧 GUI では XMSNES 用の文字列をコピーするボタンだが、その文字列を作る処理
        // （C700Edit::UpdateXMSNESText）が無効になっているので、何もしない
        return nullptr;
    }
  }

  // 表の ID からつなぎ先を決める。コマンドなら false
  bool MakeBinding(const ControlInstances& d, C700UIHost* host, Binding& b)
  {
    if (d.id < 0)
      return false;
    if (d.id < kAudioUnitCustomProperty_Begin)
    {
      const int idx = d.id % 1000;
      if (idx >= kNumberOfParameters)
        return false;
      b.paramIdx = idx;
      b.min = C700Kernel::GetParameterMin(idx);
      b.max = C700Kernel::GetParameterMax(idx);
      return true;
    }
    if (d.id < kControlCommandsFirst)
    {
      const int propId = ((d.id - kAudioUnitCustomProperty_Begin) % 1000) + kAudioUnitCustomProperty_Begin;
      b.isProperty = true;
      b.access.host = host;
      b.access.propId = propId;
      b.min = d.minimum;
      b.max = d.maximum;
      if (d.minimum >= d.maximum)
        b.max = 1e7;   // 表示だけの部品（使用 RAM など）は範囲が無いので、十分大きくとる
      if (d.kind == 'eutx' && d.futureuse == 1)
        b.max = 0x7fffffff;   // 小数の入力欄は最大値の制限を外す（旧 GUI と同じ）
      if (propId == kAudioUnitCustomProperty_RepeatNumForSpc)
      {
        // 繰り返し回数は 10 倍した値で操作する（旧 GUI の RecordingSettingsGUI と同じ）
        b.access.toControl = [](double v) { return v * 10.0; };
        b.access.fromControl = [](double v) { return v / 10.0; };
      }
      if (propId == kAudioUnitCustomProperty_LoopPoint)
      {
        // ループポイントはカーネルでは BRR のバイト数（9 バイトで 16 サンプル）、表示はサンプル数。
        // 入力は 16 サンプル単位に切り捨てる。最大値は音色のサンプル数（旧 GUI の C700Edit::SetBRRData と同じ）
        b.access.toControl = [](double v) { return (double)((int)v / 9 * 16); };
        b.access.fromControl = [](double v) { return (double)((int)v / 16 * 9); };
        b.access.dynamicMax = [host]() { return (double)host->GetBRRSampleCount(); };
        b.min = 0;
      }
      return true;
    }
    return false;
  }
}

// 表から部品を作るときに共有するもの
struct BuildContext
{
  IGraphics* g = nullptr;
  C700UIHost* host = nullptr;
  std::set<std::string> fonts;
  C700Art knobBack, sliderThumb, checkBox, rocker;   // 部品の絵（C700Art.cpp）
  std::function<bool()> preemphasis;            // Preemphasis のチェックボックスの状態
  std::shared_ptr<IControl*> preemphasisRef;    // Preemphasis のチェックボックス
  std::function<void(bool)> showRecorder;       // 録音設定の画面を出す・閉じる
  std::function<void()> showHelp;               // ヘルプの画面を出す
  std::function<void(bool)> showLink;           // 連携の設定の画面を出す・閉じる

  // 複数インスタンスの連携で親と共有する部品。親につながっている子では無効にし、パラメータなら親の値を表示する
  struct LinkShared { IControl* c; int paramIdx; double min, max; };
  std::vector<LinkShared> linkShared;

  // Poly モードでだけ出す部品（チャンネルの選択と発音の表示、Multi Bank B〜D）。Omni モードでは隠す
  std::vector<IControl*> polyOnly;
  std::vector<IControl*> omniOnly;   // Omni モードでだけ出す部品

  // 表の画像名の絵。コードで描く絵（C700Art.cpp）があればそれを、無ければ graphics/ の画像を使う
  C700Art LoadTitleBitmap(const char* title, int states)
  {
    C700Art art = MakeArtForImage(title, states);
    if (art.IsValid())
      return art;
    char name[300];
    snprintf(name, sizeof(name), "%s.png", title);
    return C700Art::FromBitmap(g->LoadBitmap(name, states));
  }
};

namespace
{
  // 固定のラベルと文字のボタンのフォント（旧 GUI の GUIUtils.cpp と同じ規則）:
  // フォント名もサイズも無ければラベルのフォント（Arial Bold 9）、どちらかがあれば Arial（太字ではない）か指定のフォント
  IText LabelText(BuildContext& ctx, const ControlInstances& d, const IColor& color)
  {
    if (!d.fontname[0] && d.fontsize == 0)
      return Text(9.f, color, kLabelFontID, ToAlign(d.fontalign));
    const float size = d.fontsize > 0 ? (float)d.fontsize : 9.f;
    return Text(size, color, UseFont(ctx.g, ctx.fonts, d.fontname[0] ? d.fontname : "Arial"), ToAlign(d.fontalign));
  }

  // 文字のボタン（VeMa push）のコマンド
  std::function<void(IControl*)> MakeTextCommand(BuildContext& ctx, int id)
  {
    C700UIHost* host = ctx.host;
    // 録音の開始・ループ開始・終了の位置を、ホストの現在位置にする
    auto setPosFromHost = [host](int propId) {
      return [host, propId](IControl*) {
        host->SetPropertyValue(propId, host->GetPropertyValue(kAudioUnitCustomProperty_HostBeatPos));
      };
    };
    switch (id)
    {
      case kControlButtonOpenRecordingSettings:
      {
        auto show = ctx.showRecorder;
        return [show](IControl*) { show(true); };
      }
      case kControlButtonRecordSettingExit:
      {
        auto show = ctx.showRecorder;
        return [show](IControl*) { show(false); };
      }
      case kControlButtonLinkSettings:
      {
        auto show = ctx.showLink;
        return [show](IControl*) { show(true); };
      }
      case kControlButtonChooseRecordPath:
        return [host](IControl* c) {
          WDL_String dir;
          c->GetUI()->PromptForDirectory(dir);
          if (dir.GetLength())
            host->SetPropertyString(kAudioUnitCustomProperty_SongRecordPath, dir.Get());
        };
      case kControlButtonSetRecordStart:
        return setPosFromHost(kAudioUnitCustomProperty_RecordStartBeatPos);
      case kControlButtonSetRecordLoopStart:
        return setPosFromHost(kAudioUnitCustomProperty_RecordLoopStartBeatPos);
      case kControlButtonSetRecordEnd:
        return setPosFromHost(kAudioUnitCustomProperty_RecordEndBeatPos);
      case kControlButtonLoadPlayerCode:
        return [host](IControl* c) {
          WDL_String fileName, path;
          c->GetUI()->PromptForFile(fileName, path, EFileAction::Open);
          if (fileName.GetLength())
            host->LoadSongPlayerCode(fileName.Get());
        };
      default:
        return nullptr;
    }
  }

  std::string PlayerCodeStatus(C700UIHost* host)
  {
    const int codeVer = (int)host->GetPropertyValue(kAudioUnitCustomProperty_SongPlayerCodeVer);
    if (codeVer <= 0)
      return "not Loaded";
    char str[32];
    snprintf(str, sizeof(str), "Valid [%08x]", codeVer);
    return str;
  }
}

// 表の部品を、(ox, oy) だけずらして作る。group を指定すると、その名前のグループに入れる
static void AddTableControls(BuildContext& ctx, const ControlInstances* table, int n, float ox, float oy, const char* group)
{
  IGraphics* g = ctx.g;
  C700UIHost* host = ctx.host;
  // 表の項目が親と共有するもの（連携）なら、作った部品を ctx.linkShared に入れる
  int sharedParam = -1;
  bool shared = false;
  bool polyOnly = false;
  bool omniOnly = false;
  auto attach = [g, group, &ctx, &sharedParam, &shared, &polyOnly, &omniOnly](IControl* c) {
    g->AttachControl(c, kNoTag, group ? group : "");
    if (polyOnly)
      ctx.polyOnly.push_back(c);
    if (omniOnly)
      ctx.omniOnly.push_back(c);
    if (shared)
      ctx.linkShared.push_back({ c, sharedParam,
                                 sharedParam >= 0 ? C700Kernel::GetParameterMin(sharedParam) : 0.,
                                 sharedParam >= 0 ? C700Kernel::GetParameterMax(sharedParam) : 1. });
  };

  for (int i = 0; i < n; i++)
  {
    const ControlInstances& d = table[i];
    const IRECT r = RectXYWH(d.x, d.y, d.w, d.h).GetTranslated(ox, oy);

    polyOnly = (d.id >= kAudioUnitCustomProperty_NoteOnTrack_1 && d.id <= kAudioUnitCustomProperty_NoteOnTrack_16) ||
               (d.id >= kAudioUnitCustomProperty_MaxNoteTrack_1 && d.id <= kAudioUnitCustomProperty_MaxNoteTrack_16) ||
               (d.id >= kControlSelectTrack16 && d.id <= kControlSelectTrack1) ||
               d.id == kParam_bankAmulti || d.id == kParam_bankBmulti || d.id == kParam_bankCmulti || d.id == kParam_bankDmulti ||
               (d.id >= kControlBankDBtn && d.id <= kControlBankABtn) ||
               (d.id == -1 && d.kind == 'stxt' && std::strcmp(d.title, "Bank") == 0);
    omniOnly = d.id == kControlOmniMultiSample || d.id == kControlOmniIncludeInMulti;
    sharedParam = -1;
    shared = false;
    if (d.id >= 0 && d.id < kAudioUnitCustomProperty_Begin && d.id % 1000 < kNumberOfParameters)
    {
      shared = !c700link::IsSlotParam(d.id % 1000);
      sharedParam = shared ? d.id % 1000 : -1;
    }
    else if (d.id >= kAudioUnitCustomProperty_Begin && d.id < kControlCommandsFirst)
      shared = c700link::IsSharedProperty(((d.id - kAudioUnitCustomProperty_Begin) % 1000) + kAudioUnitCustomProperty_Begin);
    else
      shared = d.id == kControlButtonChooseRecordPath || d.id == kControlButtonSetRecordStart ||
               d.id == kControlButtonSetRecordLoopStart || d.id == kControlButtonSetRecordEnd ||
               d.id == kControlButtonLoadPlayerCode;

    if (d.kind_sig == 'appl' && d.kind == 'stxt')
    {
      // ラベル（旧 GUI は 2 ピクセル上にずらしていた）
      const IText text = LabelText(ctx, d, COLOR_BLACK);
      if (d.id == -1)
        attach(new ITextControl(r.GetVShifted(-2.f), d.title, text, COLOR_TRANSPARENT));
      else if (d.id == kAudioUnitCustomProperty_SongRecordPath)
        attach(new C700StringLabel(r.GetVShifted(-2.f), [host]() { return host->GetPropertyString(kAudioUnitCustomProperty_SongRecordPath); }, text));
      else if (d.id == kAudioUnitCustomProperty_SongPlayerCodeVer)
        attach(new C700StringLabel(r.GetVShifted(-2.f), [host]() { return PlayerCodeStatus(host); }, text));
      // kControlXMSNESText: 旧 GUI でも内容を作る処理（C700Edit::UpdateXMSNESText）が無効なので作らない
      continue;
    }

    if (d.kind_sig == 'appl' && d.kind == 'sepa')
    {
      // 区切り線（旧 GUI の CSeparatorLine。高さの中ほどに 1 ピクセルの線を引く）
      const float y = std::floor(r.T + r.H() / 2.f) + 0.5f;
      attach(new ILambdaControl(r, [y](ILambdaControl*, IGraphics& g, IRECT& rect) {
        g.DrawLine(IColor(255, 96, 96, 96), rect.L, y, rect.R, y);
      }, DEFAULT_ANIMATION_DURATION, false, false, kNoParameter, true));
      continue;
    }

    if (d.kind_sig == 'VeMa' && d.kind == 'push')
    {
      // 文字の押しボタン。連携の設定のボタンは、文字を今の役割（Off、Parent、Child など）にする
      std::function<std::string()> labelGetter;
      if (d.id == kControlButtonLinkSettings)
        labelGetter = [host]() { return host->GetPropertyString(c700link::kProp_RoleText); };
      attach(new C700TextButton(r, d.title, LabelText(ctx, d, COLOR_BLACK), MakeTextCommand(ctx, d.id), labelGetter));
      continue;
    }

    if (d.kind_sig == 'VeMa' && d.kind == 'spls')
    {
      // ヘルプを開く場所（旧 GUI の CSplashScreen）
      auto showHelp = ctx.showHelp;
      attach(new C700ClickArea(r, [showHelp]() { showHelp(); }));
      continue;
    }

    Binding b;
    if (!MakeBinding(d, host, b))
    {
      // コマンドの部品
      if (d.id >= kControlBankDBtn && d.id <= kControlBankABtn && d.kind == 'bttn')
      {
        // バンクの選択（D, C, B, A の順）
        const C700Art bitmap = ctx.LoadTitleBitmap(d.title, 2);
        if (bitmap.IsValid())
          attach(new C700RadioButton(r, bitmap, host, kAudioUnitCustomProperty_Bank, 3 - (d.id - kControlBankDBtn)));
      }
      else if (d.id >= kControlSelectTrack16 && d.id <= kControlSelectTrack1 && d.kind == 'bttn')
      {
        // 編集するチャンネルの選択（16, 15, ... 1 の順）
        const C700Art bitmap = ctx.LoadTitleBitmap(d.title, 2);
        if (bitmap.IsValid())
          attach(new C700RadioButton(r, bitmap, host, kAudioUnitCustomProperty_EditingChannel, 15 - (d.id - kControlSelectTrack16)));
      }
      else if (d.id == kControlButtonChangeProgram && ctx.rocker.IsValid())
      {
        // 編集するプログラムの番号を上下させる
        attach(new C700Rocker(r, ctx.rocker, [host](int step) {
          host->SetPropertyValue(kAudioUnitCustomProperty_EditingProgram,
                                 host->GetPropertyValue(kAudioUnitCustomProperty_EditingProgram) + step);
        }));
      }
      else if (d.id == kControlButtonCopy)
      {
        // XMSNES 用の文字列のコピー。旧 GUI でも文字列を作る処理が無効で何もしないボタンなので作らない
        // （Set Recorder... のボタンの下に隠れていた）
      }
      else if (d.id == kControlButtonLink && d.kind == 'cbtn' && ctx.checkBox.IsValid())
      {
        // 複数インスタンスの連携の On/Off。On にすると、グループに親がいなければ親、いれば子になる
        Binding b;
        b.isProperty = true;
        b.access.host = host;
        b.access.propId = c700link::kProp_On;
        IText text = Text(9.f, COLOR_BLACK, kLabelFontID, EAlign::Near);
        attach(Create<C700LabelOnOffButton>(b, r, ctx.checkBox, d.title, text));
      }
      else if (d.id == kControlOmniMultiSample && d.kind == 'cbtn' && ctx.checkBox.IsValid())
      {
        // Omni モードの Multi Sample。Omni モードではバンクは A だけなので、Multi Bank A のパラメータを A と書かずに出す
        Binding b;
        b.paramIdx = kParam_bankAmulti;
        b.min = C700Kernel::GetParameterMin(kParam_bankAmulti);
        b.max = C700Kernel::GetParameterMax(kParam_bankAmulti);
        IText text = Text(9.f, COLOR_BLACK, kLabelFontID, EAlign::Near);
        attach(Create<C700LabelOnOffButton>(b, r, ctx.checkBox, d.title, text));
      }
      else if (d.id == kControlOmniIncludeInMulti && d.kind == 'cbtn' && ctx.checkBox.IsValid())
      {
        // Omni モードで、編集中の音色を Multi Sample に含めるか。A〜D の選択の代わりで、含めるならバンク A、
        // 含めないならバンク B にする（Omni モードでは B〜D はどれも Multi Sample にならない）
        Binding b;
        b.isProperty = true;
        b.access.host = host;
        b.access.propId = kAudioUnitCustomProperty_Bank;
        b.access.toControl = [](double bank) { return bank == 0 ? 1. : 0.; };
        b.access.fromControl = [](double on) { return on > 0.5 ? 0. : 1.; };
        IText text = Text(9.f, COLOR_BLACK, kLabelFontID, EAlign::Near);
        attach(Create<C700LabelOnOffButton>(b, r, ctx.checkBox, d.title, text));
      }
      else if (d.kind == 'push' && d.kind_sig == 'airy')
      {
        // 画像の押しボタン（読み込み・保存など）
        const C700Art bitmap = ctx.LoadTitleBitmap(d.title, 2);
        std::function<void(IControl*)> action = MakeCommand(d.id, host, ctx.preemphasis);
        if (bitmap.IsValid())
          attach(new C700KickButton(r, bitmap, action));
      }
      else if (d.id == kControlButtonPreemphasis && d.kind == 'cbtn' && ctx.checkBox.IsValid())
      {
        IText text = Text(9.f, COLOR_BLACK, kLabelFontID, EAlign::Near);
        Binding none;
        C700LabelOnOffButton* c = Create<C700LabelOnOffButton>(none, r, ctx.checkBox, d.title, text);
        c->SetValue(d.value > 0 ? 1. : 0.);   // 表の初期値（旧 GUI ではオン）
        *ctx.preemphasisRef = c;
        attach(c);
      }
      else if (d.id == kControlButtonChangeRootKeyOctave && ctx.rocker.IsValid())
      {
        // 実音を 1 オクターブ上下させる。Root Key は鳴らすキーに対する基準なので、上げるときは 12 下げる。
        // 0〜127 を外れるなら何もしない
        attach(new C700Rocker(r, ctx.rocker, [host](int step) {
          const double key = host->GetPropertyValue(kAudioUnitCustomProperty_BaseKey) - step * 12;
          if (key >= 0 && key <= 127)
            host->SetPropertyValue(kAudioUnitCustomProperty_BaseKey, key);
        }));
      }
      else if (d.id == kControlButtonChangeLoopPoint && ctx.rocker.IsValid())
      {
        // ループポイントを 1 ブロック（BRR で 9 バイト、16 サンプル）上下させる
        attach(new C700Rocker(r, ctx.rocker, [host](int step) {
          host->SetPropertyValue(kAudioUnitCustomProperty_LoopPoint,
                                 host->GetPropertyValue(kAudioUnitCustomProperty_LoopPoint) + step * 9);
        }));
      }
      continue;
    }

    if (d.kind == 'wave')
    {
      // 波形表示: 64001 は全体、65001 は終わりの部分、66001 はループポイントから（旧 GUI の C700Edit::SetBRRData と同じ）
      const int which = (d.id - kAudioUnitCustomProperty_BRRData) / 1000;
      const C700WaveView::EMode mode = which == 0 ? C700WaveView::EMode::Overview
                                     : (which == 1 ? C700WaveView::EMode::Tail : C700WaveView::EMode::LoopHead);
      C700WaveView* wave = new C700WaveView(r, host, mode, ctx.preemphasis);
      wave->SetMessageText(Text(18.f, kValueTextColor, UseFont(g, ctx.fonts, "Courier"), EAlign::Near));
      attach(wave);
      continue;
    }

    if (b.isProperty && d.kind == 'eutx' && d.futureuse == 2)
    {
      // 文字列の入力欄（プログラム名、spc のタグなど）
      const float size = d.fontsize > 0 ? (float)d.fontsize : 10.f;
      IText text = Text(size, kValueTextColor, UseFont(g, ctx.fonts, d.fontname[0] ? d.fontname : "Monaco"), ToAlign(d.fontalign));
      attach(new C700StringEdit(r.GetVShifted(-2.f), host, b.access.propId, text));
      continue;
    }

    if (d.kind_sig == 'airy')
    {
      switch (d.kind)
      {
        case 'knob':
          if (ctx.knobBack.IsValid())
            attach(Create<C700Knob>(b, r, ctx.knobBack));
          break;
        case 'slid':
          if (ctx.sliderThumb.IsValid())
          {
            const bool isEQBand = b.isProperty && b.access.propId >= kAudioUnitCustomProperty_Band1 && b.access.propId <= kAudioUnitCustomProperty_Band5;
            attach(Create<C700Slider>(b, r, ctx.sliderThumb, d.w < d.h ? EDirection::Vertical : EDirection::Horizontal, !isEQBand));
          }
          break;
        case 'dtxt':
        {
          // title: "フォント名 サイズ R G B 横余白 縦余白 倍率 単位"
          char fontName[100] = "", unit[100] = "";
          float fontSize = 9, cr = 0, cg = 0, cb = 0, hb, vb, mul = 1;
          sscanf(d.title, "%99s %f %f %f %f %f %f %f %99s", fontName, &fontSize, &cr, &cg, &cb, &hb, &vb, &mul, unit);
          const IColor color(255, (int)cr, (int)cg, (int)cb);
          // 旧 GUI は数値の表示に表の文字揃えを設定していなかった（makeControlFrom）ので、
          // CParamDisplay の既定の中央揃えになる（使用 RAM は表では右揃えだが、実際は中央）
          IText text = Text(fontSize, color, UseFont(g, ctx.fonts, fontName), EAlign::Center);
          C700ParamDisplay* disp = Create<C700ParamDisplay>(b, r, text, mul, unit);
          // Gain は 0.1dB 単位で表示・入力し、数値のドラッグも 0.1dB ずつ動かす
          if (b.paramIdx == kParam_gain)
          {
            disp->SetDecimals(1);
            disp->SetDragStep(0.1, 1.f);
          }
          // 発音数と使用 RAM は読むだけの表示なので、ダブルクリックでの入力を許さない
          if (b.isProperty && (b.access.propId == kAudioUnitCustomProperty_TotalRAM ||
                               (b.access.propId >= kAudioUnitCustomProperty_NoteOnTrack_1 &&
                                b.access.propId <= kAudioUnitCustomProperty_NoteOnTrack_16)))
            disp->SetEditable(false);
          if (b.isProperty && b.access.propId == kAudioUnitCustomProperty_TotalRAM)
          {
            // 使用 RAM が実機の容量を超えたら赤くする（旧 GUI の C700Edit::setParameter と同じ）
            const double ramMax = BRR_ENDADDR - BRR_STARTADDR;
            disp->SetColorFunc([color, ramMax](double v) { return v > ramMax ? IColor(255, 255, 0, 0) : color; });
          }
          attach(disp);
          break;
        }
        case 'eutx':
        {
          const float size = d.fontsize > 0 ? (float)d.fontsize : 10.f;
          IText text = Text(size, kValueTextColor, UseFont(g, ctx.fonts, d.fontname[0] ? d.fontname : "Monaco"), ToAlign(d.fontalign));
          const bool dragEdit = b.isProperty ? (b.access.propId == kAudioUnitCustomProperty_BaseKey ||
                                                b.access.propId == kAudioUnitCustomProperty_LowKey ||
                                                b.access.propId == kAudioUnitCustomProperty_HighKey ||
                                                b.access.propId == kAudioUnitCustomProperty_LoopPoint)
                                             : (b.paramIdx >= kParam_fir0 && b.paramIdx <= kParam_fir7);
          if (dragEdit)
          {
            // キーの範囲・基準キー・ループポイント・FIR の係数は、ほかの数値の表示と同じく、ドラッグで変え、ダブルクリックで入力する
            C700ParamDisplay* disp = Create<C700ParamDisplay>(b, r.GetVShifted(-2.f), text, 1.f, "");
            if (b.access.propId == kAudioUnitCustomProperty_LoopPoint)
              disp->SetDragStep(16., 1.f);   // 1 ブロック（16 サンプル）ずつ。サンプル数が多いので 1 ピクセルごとに動かす
            attach(disp);
          }
          else
            attach(Create<C700TextEdit>(b, r.GetVShifted(-2.f), text, d.futureuse == 1));
          break;
        }
        case 'cbtn':
        {
          IText text = Text(9.f, COLOR_BLACK, kLabelFontID, EAlign::Near);
          if (ctx.checkBox.IsValid())
            attach(Create<C700LabelOnOffButton>(b, r, ctx.checkBox, d.title, text));
          break;
        }
        case 'hzsw':
        {
          const C700Art bitmap = ctx.LoadTitleBitmap(d.title, d.maximum - d.minimum + 1);
          if (bitmap.IsValid())
            attach(Create<C700HorizontalSwitch>(b, r, bitmap));
          break;
        }
        case 'valp':
        {
          // 画像の切り替え表示（発音中のトラック、実機の接続状態）。プロパティのみ
          const C700Art bitmap = ctx.LoadTitleBitmap(d.title, 2);
          if (bitmap.IsValid() && b.isProperty)
          {
            auto* c = new PropertyBound<C700MovieBitmap>(b.access, r, bitmap);
            c->SetRange(b.min, b.max);
            attach(c);
          }
          break;
        }
        default:
          break;
      }
    }
    else if (d.kind_sig == 'VeMa' && d.kind == 'menu')
    {
      const float size = d.fontsize > 0 ? (float)d.fontsize : 9.f;
      IText text = Text(size, kValueTextColor, kLabelFontID, ToAlign(d.fontalign));
      attach(Create<C700Menu>(b, r, d.title, text));
    }
  }
}

// Omni モードでは、チャンネルの選択と発音の表示、Multi Bank B〜D、バンクの選択を隠し、Omni モード用の部品を出す。
// 何も描かず、描画の確認のたびにモードを見る
// 見張り役（これと C700LinkWatcher）は背景のすぐ後に置き、見張る部品より先に描画の確認（IsDirty）を受ける。
// 後に置くと、見張り役が付けた描き直しの印を、確認の済んだ部品については iPlug2 がその回の終わりに消してしまい
// （IGraphicsMac_view の render の SetAllControlsClean）、ほかの部品が描き直される回だと表示が変わらない
class C700OmniWatcher : public IControl
{
public:
  C700OmniWatcher(C700UIHost* host) : IControl(IRECT()), mHost(host)
  {
    SetIgnoreMouse(true);
  }

  // 部品を作り終えてから渡す
  void SetItems(const std::vector<IControl*>& polyOnly, const std::vector<IControl*>& omniOnly)
  {
    mPolyOnly = polyOnly;
    mOmniOnly = omniOnly;
    mOmni = -1;
  }

  void Draw(IGraphics& g) override {}

  bool IsDirty() override
  {
    const int omni = mHost->GetPropertyValue(kAudioUnitCustomProperty_OmniMode) > 0.5 ? 1 : 0;
    if (omni == mOmni)
      return false;
    mOmni = omni;
    for (IControl* c : mPolyOnly)
      c->Hide(omni != 0);
    for (IControl* c : mOmniOnly)
      c->Hide(omni == 0);
    return false;
  }

private:
  C700UIHost* mHost;
  std::vector<IControl*> mPolyOnly;
  std::vector<IControl*> mOmniOnly;
  int mOmni = -1;
};

// 複数インスタンスの連携: 親につながっている子なら、親と共有する部品を無効にし、パラメータの部品には親の値を出す。
// 何も描かず、描画の確認（IsDirty）のたびに状態を見る
class C700LinkWatcher : public IControl
{
public:
  C700LinkWatcher(C700UIHost* host) : IControl(IRECT()), mHost(host)
  {
    SetIgnoreMouse(true);
  }

  // 部品を作り終えてから渡す（C700OmniWatcher の説明を参照）
  void SetItems(const std::vector<BuildContext::LinkShared>& items)
  {
    mItems = items;
    mLinked = false;
  }

  void Draw(IGraphics& g) override {}

  bool IsDirty() override
  {
    const bool linked = mHost->GetPropertyValue(c700link::kProp_LinkedChild) > 0.5;
    const bool changed = linked != mLinked;
    mLinked = linked;
    for (auto& item : mItems)
    {
      if (changed)
        item.c->SetDisabled(linked);
      // つながっている間は親の値を出す。外れたら自分の値に戻す
      if (item.paramIdx >= 0 && (linked || changed) && item.max > item.min)
      {
        const double v = mHost->GetPropertyValue(c700link::kProp_DisplayParamBase + item.paramIdx);
        double norm = (v - item.min) / (item.max - item.min);
        norm = norm < 0. ? 0. : (norm > 1. ? 1. : norm);
        if (changed || item.c->GetValue() != norm)
        {
          item.c->SetValue(norm);
          item.c->SetDirty(false);
        }
      }
    }
    return false;
  }

private:
  C700UIHost* mHost;
  std::vector<BuildContext::LinkShared> mItems;
  bool mLinked = false;
};

// GUI の拡大率の選択肢（右クリックのメニュー）
static const float kUIScales[] = { 0.75f, 1.f, 1.25f, 1.5f, 1.75f, 2.f };

// 背景（AUBackground.png）。IBitmapControl なので、画面の倍率が変わると 2 倍の画像（AUBackground@2x.png）に読み直す。
// 1 倍の画像は左上に「C700」のロゴが入っていて、拡大するとぼやけるので、右隣の無地の部分 (40, 0) で覆ってから
// 文字として描き直す（Arial Black、字の高さ 9 ピクセル、影付き）。2 倍の画像にはロゴが無いので、覆っても模様が重なるだけ
// 部品の無いところを右クリック（Mac では Control + クリックも）すると、GUI の拡大率のメニューを出す。
// 選んだ拡大率は初期設定（全インスタンス共通）に保存し、次に GUI を開くときにも使う（C700Plugin の mMakeGraphicsFunc）
class C700Background : public IBitmapControl
{
public:
  C700Background(const IRECT& bounds, const IBitmap& bitmap, const std::string& logoFont, float logoScale, C700UIHost* host)
  : IBitmapControl(bounds, bitmap), mLogoFont(logoFont), mLogoScale(logoScale), mHost(host), mMenu("UI Scale")
  {
    for (float s : kUIScales)
    {
      char str[16];
      snprintf(str, sizeof(str), "%d%%", (int)std::lround(s * 100.f));
      mMenu.AddItem(str);
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (!mod.R && !(mod.L && mod.C))
      return;
    const float current = GetUI()->GetDrawScale();
    int checked = -1;
    for (int i = 0; i < (int)(sizeof(kUIScales) / sizeof(kUIScales[0])); i++)
      if (std::fabs(kUIScales[i] - current) < 0.01f)
        checked = i;
    mMenu.CheckItemAlone(checked);
    GetUI()->CreatePopupMenu(*this, mMenu, x, y);
  }

  void OnPopupMenuSelection(IPopupMenu* pSelectedMenu, int valIdx) override
  {
    if (!pSelectedMenu)
      return;
    const int idx = pSelectedMenu->GetChosenItemIdx();
    if (idx < 0 || idx >= (int)(sizeof(kUIScales) / sizeof(kUIScales[0])))
      return;
    const float scale = kUIScales[idx];
    mHost->SetPropertyValue(kAudioUnitCustomProperty_UIScale, scale);
    IGraphics* g = GetUI();
    g->Resize(g->Width(), g->Height(), scale);
  }

  void Draw(IGraphics& g) override
  {
    g.DrawBitmap(mBitmap, mRECT, 1, &mBlend);
    g.DrawBitmap(mBitmap, IRECT(mRECT.L, mRECT.T, mRECT.L + 37.f, mRECT.T + 15.f), 40, 0, &mBlend);
    DrawArtTextAt(g, mLogoFont.c_str(), mLogoScale, "C700", 12.5f, COLOR_BLACK, mRECT.L, mRECT.T + 11.f, 34.5f, &mBlend, 0.35f);
  }

private:
  std::string mLogoFont;
  float mLogoScale;
  C700UIHost* mHost;
  IPopupMenu mMenu;
};

void C700BuildUI(IGraphics* g, C700UIHost* host)
{
  g->EnableMouseOver(false);
  g->LoadFont(kLabelFontID, "Arial", ETextStyle::Bold);
  float labelVShift;   // ラベル（Arial）はずれがほとんど無いので補正しない
  gFontScale[kLabelFontID] = MeasureFontScale("Arial", ETextStyle::Bold, labelVShift);

  BuildContext ctx;
  ctx.g = g;
  ctx.host = host;

  // 画像が読めないまま描くとホストごと落ちる（IGraphicsNanoVG::DrawBitmap）ので、読めなかった部品は作らない
  // 背景。高解像度の画面では AUBackground@2x.png を使う（C700Background が画面の倍率に合わせて読み直す）
  const IBitmap background = g->LoadBitmap("AUBackground.png");
  if (background.IsValid())
  {
    // フォント ID は文字列として持つ（UseFont が返すのは ctx.fonts の中を指すポインタで、GUI を作り終えると無効になる）
    const std::string logoFont = UseFont(g, ctx.fonts, "Arial Black");
    const float logoScale = gFontScale.count(logoFont) ? gFontScale[logoFont] : 1.f;
    g->AttachControl(new C700Background(g->GetBounds(), background, logoFont, logoScale, host));
  }

  // 見張り役は部品より先に置く（C700OmniWatcher の説明を参照）。見張る部品は作り終えてから渡す
  C700LinkWatcher* linkWatcher = new C700LinkWatcher(host);
  C700OmniWatcher* omniWatcher = new C700OmniWatcher(host);
  g->AttachControl(linkWatcher);
  g->AttachControl(omniWatcher);

  // 部品の絵は、高解像度の画面でも鮮明になるようにコードで描く（旧 GUI の knobBack.png などの代わり）
  SetArtFont(kLabelFontID, gFontScale[kLabelFontID]);
  ctx.knobBack = MakeKnobArt();
  ctx.sliderThumb = MakeSliderThumbArt();
  ctx.checkBox = MakeCheckBoxArt();
  ctx.rocker = MakeRockerArt();

  // Preemphasis のチェックボックス。プロパティではなく GUI だけの状態で、波形ファイルを読み込むときに使う
  // （旧 GUI の C700GUI::IsPreemphasisOn）。部品を作り終えたあとも使うので、ボタンへのポインタを共有する
  ctx.preemphasisRef = std::make_shared<IControl*>(nullptr);
  auto preemphasisRef = ctx.preemphasisRef;
  ctx.preemphasis = [preemphasisRef]() { return *preemphasisRef && (*preemphasisRef)->GetValue() > 0.5; };

  // 録音設定とヘルプの画面は、それぞれ部品のグループとして作り、出すときに表示する
  static const char* kRecorderGroup = "recorder";
  static const char* kHelpGroup = "help";
  ctx.showRecorder = [g](bool show) { g->ForControlInGroup(kRecorderGroup, [show](IControl* c) { c->Hide(!show); }); };
  ctx.showHelp = [g]() { g->ForControlInGroup(kHelpGroup, [](IControl* c) { c->Hide(false); }); };
  static const char* kLinkGroup = "link";
  ctx.showLink = [g](bool show) { g->ForControlInGroup(kLinkGroup, [show](IControl* c) { c->Hide(!show); }); };

  // メインの画面
  AddTableControls(ctx, sCntl, sizeof(sCntl) / sizeof(sCntl[0]), 0, 0, nullptr);

  // 録音設定の画面（旧 GUI の RecordingSettingsGUI）。メインの画面の (50, 50) に、幅 - 114、高さ - 100 の大きさで出す。
  // 出している間は後ろの部品を操作できない
  {
    const IRECT bounds = g->GetBounds();
    const IRECT view(50.f, 50.f, 50.f + bounds.W() - 114.f, 50.f + bounds.H() - 100.f);
    g->AttachControl(new C700ClickArea(bounds), kNoTag, kRecorderGroup);
    g->AttachControl(new IPanelControl(view, IColor(255, 144, 144, 144)), kNoTag, kRecorderGroup);
    AddTableControls(ctx, sRecordingViewCntls, sizeof(sRecordingViewCntls) / sizeof(sRecordingViewCntls[0]), view.L, view.T, kRecorderGroup);

    // プレイヤーコードが読み込まれていなければ、配布ページへのリンクの画像を設定の上に出す（OK ボタンの行は残す）。
    // プレイヤーコードのファイルをドロップすると読み込む
    const IBitmap firstOpen = g->LoadBitmap("firstopen.png");
    if (firstOpen.IsValid())
    {
      const IRECT linkRect(view.L, view.T, view.R, view.B - 32.f);
      g->AttachControl(new C700ImageLink(linkRect, firstOpen, "http://picopicose.com/software.html",
                                         [host](const char* path) { host->LoadSongPlayerCode(path); },
                                         [host]() { return host->GetPropertyValue(kAudioUnitCustomProperty_SongPlayerCodeVer) <= 0; }),
                       kNoTag, kRecorderGroup);
    }
    ctx.showRecorder(false);
  }

  // 複数インスタンスの連携の設定（C700Link.h）。メインの画面の Link の横の、役割を表示しているボタンから出す
  {
    auto showLink = ctx.showLink;
    const IText label = Text(9.f, COLOR_BLACK, kLabelFontID, EAlign::Near);
    const IText button = Text(9.f, COLOR_BLACK, kLabelFontID, EAlign::Center);
    const IText value = Text(9.f, kValueTextColor, kLabelFontID, EAlign::Center);

    const IRECT view(88.f, 110.f, 448.f, 266.f);
    g->AttachControl(new C700ClickArea(g->GetBounds()), kNoTag, kLinkGroup);
    g->AttachControl(new IPanelControl(view, IColor(255, 144, 144, 144)), kNoTag, kLinkGroup);
    g->AttachControl(new ITextControl(RectXYWH(view.L + 10.f, view.T + 8.f, 340.f, 12.f), "Multi-instance link", label, COLOR_TRANSPARENT),
                     kNoTag, kLinkGroup);

    float y = view.T + 28.f;
    auto addMenu = [&](const char* title, int propId, const char* items, int maxIndex) {
      g->AttachControl(new ITextControl(RectXYWH(view.L + 10.f, y - 2.f, 80.f, 12.f), title, label, COLOR_TRANSPARENT), kNoTag, kLinkGroup);
      PropertyAccess access;
      access.host = host;
      access.propId = propId;
      auto* menu = new PropertyBound<C700Menu>(access, RectXYWH(view.L + 96.f, y, 90.f, 12.f), kNoParameter, items, value);
      menu->SetRange(0, maxIndex);
      g->AttachControl(menu, kNoTag, kLinkGroup);
      y += 18.f;
    };
    addMenu("Role", c700link::kProp_Mode, "Off;Parent;Child", 2);
    addMenu("Group", c700link::kProp_Group, "1;2;3;4;5;6;7;8", c700link::kNumGroups - 1);
    addMenu("Child MIDI Ch", c700link::kProp_Channel, "Thru;1;2;3;4;5;6;7;8;9;10;11;12;13;14;15;16", 16);
    addMenu("Parent Delay", c700link::kProp_Delay, "0;256;512;1024;2048;4096;8192", c700link::kNumDelayChoices - 1);

    g->AttachControl(new C700StringLabel(RectXYWH(view.L + 10.f, y + 2.f, 340.f, 12.f),
                                         [host]() { return host->GetPropertyString(c700link::kProp_Status); }, label),
                     kNoTag, kLinkGroup);
    g->AttachControl(new C700StringLabel(RectXYWH(view.L + 10.f, y + 16.f, 340.f, 12.f),
                                         [host]() { return host->GetPropertyString(c700link::kProp_Hint); }, label),
                     kNoTag, kLinkGroup);
    g->AttachControl(new C700TextButton(RectXYWH(view.R - 74.f, view.B - 22.f, 64.f, 14.f), "OK", button, [showLink](IControl*) { showLink(false); }),
                     kNoTag, kLinkGroup);
    showLink(false);
  }

  // ヘルプの画面（旧 GUI の CSplashScreen）。help.png を (10, 10) に出し、どこかをクリックすると閉じる
  {
    const IBitmap help = g->LoadBitmap("help.png");
    if (help.IsValid())
    {
      g->AttachControl(new C700ClickArea(g->GetBounds(), [g]() {
                         g->ForControlInGroup(kHelpGroup, [](IControl* c) { c->Hide(true); });
                       }), kNoTag, kHelpGroup);
      IBitmapControl* image = new IBitmapControl(10.f, 10.f, help);
      image->SetIgnoreMouse(true);
      g->AttachControl(image, kNoTag, kHelpGroup);
    }
    g->ForControlInGroup(kHelpGroup, [](IControl* c) { c->Hide(true); });
  }

  // 連携で親と共有する部品の無効化と親の値の表示、Omni モードで切り替える部品
  linkWatcher->SetItems(ctx.linkShared);
  omniWatcher->SetItems(ctx.polyOnly, ctx.omniOnly);
}

#endif
