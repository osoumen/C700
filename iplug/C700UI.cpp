// C700 の iPlug2 版の GUI の組み立て。
// 旧 GUI と同じ表（ControlInstacnesDefs.h の sCntl[]）から部品を作る。
//
// 表の ID で、部品のつなぎ先が決まる（旧 GUI の C700GUI::valueChanged と同じ）:
//   - 64000 未満: パラメータ（kParam_*）。同じパラメータを複数の部品に割り当てるため 1000 の倍数が足してある
//   - 64000〜69999: プロパティ（kAudioUnitCustomProperty_*）。同じく 1000 の倍数が足してある
//   - 70000 以上: コマンド（kControl*）
//
// G1: 背景、固定のラベル、パラメータにつながる部品
// G2: プロパティにつながる部品、トラック・バンクの選択、プログラムとループポイントの矢印
// まだ作らないもの: 波形表示、読み込み・保存などのボタン、XMSNES 用の文字列、録音設定（G3 以降）
#include "C700Kernel.h"   // iPlug2 のヘッダより先に読み込む（C700Plugin.cpp 参照）
#include "ControlInstacnesDefs.h"
#include "C700UI.h"

#if IPLUG_EDITOR

#include "C700Controls.h"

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
#else
    return true;
#endif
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
    if (!PlatformFontExists(family.c_str(), style) || !g->LoadFont(name, family.c_str(), style))
      return kLabelFontID;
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

void C700BuildUI(IGraphics* g, C700UIHost* host)
{
  g->EnableMouseOver(false);
  g->LoadFont(kLabelFontID, "Arial", ETextStyle::Bold);
  std::set<std::string> fonts;

  // 画像が読めないまま描くとホストごと落ちる（IGraphicsNanoVG::DrawBitmap）ので、読めなかった部品は作らない
  const IBitmap background = g->LoadBitmap("AUBackground.png");
  if (background.IsValid())
    g->AttachControl(new IBitmapControl(g->GetBounds(), background));

  const IBitmap knobBack = g->LoadBitmap("knobBack.png");
  const IBitmap sliderThumb = g->LoadBitmap("sliderThumb.png");
  const IBitmap checkBox = g->LoadBitmap("bt_check.png", 2);
  const IBitmap rocker = g->LoadBitmap("rocker_sw.png", 3);

  // Preemphasis のチェックボックス。プロパティではなく GUI だけの状態で、波形ファイルを読み込むときに使う
  // （旧 GUI の C700GUI::IsPreemphasisOn）
  // 部品を作り終えたあとも使うので、ボタンへのポインタを共有する
  auto preemphasisRef = std::make_shared<IControl*>(nullptr);
  auto preemphasisGetter = [preemphasisRef]() { return *preemphasisRef && (*preemphasisRef)->GetValue() > 0.5; };

  auto loadTitleBitmap = [g](const char* title, int states) {
    char name[300];
    snprintf(name, sizeof(name), "%s.png", title);
    return g->LoadBitmap(name, states);
  };

  const int n = sizeof(sCntl) / sizeof(sCntl[0]);
  for (int i = 0; i < n; i++)
  {
    const ControlInstances& d = sCntl[i];
    const IRECT r = RectXYWH(d.x, d.y, d.w, d.h);

    if (d.kind_sig == 'appl' && d.kind == 'stxt')
    {
      // 固定のラベル（旧 GUI は 2 ピクセル上にずらしていた）
      if (d.id != -1)
        continue;   // 内容が変わるラベル（XMSNES 用の文字列）は G3
      const float size = d.fontsize > 0 ? (float)d.fontsize : 9.f;
      const char* font = d.fontname[0] ? UseFont(g, fonts, d.fontname) : kLabelFontID;
      IText text(size, COLOR_BLACK, font, ToAlign(d.fontalign));
      g->AttachControl(new ITextControl(r.GetVShifted(-2.f), d.title, text, COLOR_TRANSPARENT));
      continue;
    }

    Binding b;
    if (!MakeBinding(d, host, b))
    {
      // コマンドの部品
      if (d.id >= kControlBankDBtn && d.id <= kControlBankABtn && d.kind == 'bttn')
      {
        // バンクの選択（D, C, B, A の順）
        const IBitmap bitmap = loadTitleBitmap(d.title, 2);
        if (bitmap.IsValid())
          g->AttachControl(new C700RadioButton(r, bitmap, host, kAudioUnitCustomProperty_Bank, 3 - (d.id - kControlBankDBtn)));
      }
      else if (d.id >= kControlSelectTrack16 && d.id <= kControlSelectTrack1 && d.kind == 'bttn')
      {
        // 編集するチャンネルの選択（16, 15, ... 1 の順）
        const IBitmap bitmap = loadTitleBitmap(d.title, 2);
        if (bitmap.IsValid())
          g->AttachControl(new C700RadioButton(r, bitmap, host, kAudioUnitCustomProperty_EditingChannel, 15 - (d.id - kControlSelectTrack16)));
      }
      else if (d.id == kControlButtonChangeProgram && rocker.IsValid())
      {
        // 編集するプログラムの番号を上下させる
        g->AttachControl(new C700Rocker(r, rocker, [host](int step) {
          host->SetPropertyValue(kAudioUnitCustomProperty_EditingProgram,
                                 host->GetPropertyValue(kAudioUnitCustomProperty_EditingProgram) + step);
        }));
      }
      else if (d.kind == 'push' && d.kind_sig == 'airy')
      {
        // 画像の押しボタン（読み込み・保存など）
        const IBitmap bitmap = loadTitleBitmap(d.title, 2);
        std::function<void(IControl*)> action = MakeCommand(d.id, host, preemphasisGetter);
        if (bitmap.IsValid())
          g->AttachControl(new C700KickButton(r, bitmap, action));
      }
      else if (d.id == kControlButtonPreemphasis && d.kind == 'cbtn' && checkBox.IsValid())
      {
        IText text(9.f, COLOR_BLACK, kLabelFontID, EAlign::Near);
        Binding none;
        C700LabelOnOffButton* c = Create<C700LabelOnOffButton>(none, r, checkBox, d.title, text);
        c->SetValue(d.value > 0 ? 1. : 0.);   // 表の初期値（旧 GUI ではオン）
        *preemphasisRef = c;
        g->AttachControl(c);
      }
      else if (d.id == kControlButtonChangeLoopPoint && rocker.IsValid())
      {
        // ループポイントを 1 ブロック（BRR で 9 バイト、16 サンプル）上下させる
        g->AttachControl(new C700Rocker(r, rocker, [host](int step) {
          host->SetPropertyValue(kAudioUnitCustomProperty_LoopPoint,
                                 host->GetPropertyValue(kAudioUnitCustomProperty_LoopPoint) + step * 9);
        }));
      }
      continue;   // そのほかのコマンドは G3 以降
    }

    if (d.kind == 'wave')
    {
      // 波形表示: 64001 は全体、65001 は終わりの部分、66001 はループポイントから（旧 GUI の C700Edit::SetBRRData と同じ）
      const int which = (d.id - kAudioUnitCustomProperty_BRRData) / 1000;
      const C700WaveView::EMode mode = which == 0 ? C700WaveView::EMode::Overview
                                     : (which == 1 ? C700WaveView::EMode::Tail : C700WaveView::EMode::LoopHead);
      C700WaveView* wave = new C700WaveView(r, host, mode, preemphasisGetter);
      wave->SetMessageFont(UseFont(g, fonts, "Courier"));
      g->AttachControl(wave);
      continue;
    }

    if (b.isProperty && b.access.propId == kAudioUnitCustomProperty_ProgramName)
    {
      // プログラム名（自由入力の文字列）
      const float size = d.fontsize > 0 ? (float)d.fontsize : 10.f;
      IText text(size, kValueTextColor, UseFont(g, fonts, d.fontname[0] ? d.fontname : "Monaco"), ToAlign(d.fontalign));
      g->AttachControl(new C700StringEdit(r.GetVShifted(-2.f), host, b.access.propId, text));
      continue;
    }

    if (d.kind_sig == 'airy')
    {
      switch (d.kind)
      {
        case 'knob':
          if (knobBack.IsValid())
            g->AttachControl(Create<C700Knob>(b, r, knobBack));
          break;
        case 'slid':
          if (sliderThumb.IsValid())
          {
            const bool isEQBand = b.isProperty && b.access.propId >= kAudioUnitCustomProperty_Band1 && b.access.propId <= kAudioUnitCustomProperty_Band5;
            g->AttachControl(Create<C700Slider>(b, r, sliderThumb, d.w < d.h ? EDirection::Vertical : EDirection::Horizontal, !isEQBand));
          }
          break;
        case 'dtxt':
        {
          // title: "フォント名 サイズ R G B 横余白 縦余白 倍率 単位"
          char fontName[100] = "", unit[100] = "";
          float fontSize = 9, cr = 0, cg = 0, cb = 0, hb, vb, mul = 1;
          sscanf(d.title, "%99s %f %f %f %f %f %f %f %99s", fontName, &fontSize, &cr, &cg, &cb, &hb, &vb, &mul, unit);
          const IColor color(255, (int)cr, (int)cg, (int)cb);
          IText text(fontSize, color, UseFont(g, fonts, fontName), ToAlign(d.fontalign));
          C700ParamDisplay* disp = Create<C700ParamDisplay>(b, r, text, mul, unit);
          if (b.isProperty && b.access.propId == kAudioUnitCustomProperty_TotalRAM)
          {
            // 使用 RAM が実機の容量を超えたら赤くする（旧 GUI の C700Edit::setParameter と同じ）
            const double ramMax = BRR_ENDADDR - BRR_STARTADDR;
            disp->SetColorFunc([color, ramMax](double v) { return v > ramMax ? IColor(255, 255, 0, 0) : color; });
          }
          g->AttachControl(disp);
          break;
        }
        case 'eutx':
        {
          const float size = d.fontsize > 0 ? (float)d.fontsize : 10.f;
          IText text(size, kValueTextColor, UseFont(g, fonts, d.fontname[0] ? d.fontname : "Monaco"), ToAlign(d.fontalign));
          g->AttachControl(Create<C700TextEdit>(b, r.GetVShifted(-2.f), text, d.futureuse == 1));
          break;
        }
        case 'cbtn':
        {
          IText text(9.f, COLOR_BLACK, kLabelFontID, EAlign::Near);
          if (checkBox.IsValid())
            g->AttachControl(Create<C700LabelOnOffButton>(b, r, checkBox, d.title, text));
          break;
        }
        case 'hzsw':
        {
          const IBitmap bitmap = loadTitleBitmap(d.title, d.maximum - d.minimum + 1);
          if (bitmap.IsValid())
            g->AttachControl(Create<C700HorizontalSwitch>(b, r, bitmap));
          break;
        }
        case 'valp':
        {
          // 画像の切り替え表示（発音中のトラック、実機の接続状態）。プロパティのみ
          const IBitmap bitmap = loadTitleBitmap(d.title, 2);
          if (bitmap.IsValid() && b.isProperty)
          {
            auto* c = new PropertyBound<C700MovieBitmap>(b.access, r, bitmap);
            c->SetRange(b.min, b.max);
            g->AttachControl(c);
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
      IText text(size, kValueTextColor, kLabelFontID, ToAlign(d.fontalign));
      g->AttachControl(Create<C700Menu>(b, r, d.title, text));
    }
  }
}

#endif
