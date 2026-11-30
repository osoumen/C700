// C700 の iPlug2 版の GUI の組み立て。
// 旧 GUI と同じ表（ControlInstacnesDefs.h の sCntl[]）から部品を作る。
// G1: 背景、固定のラベル、パラメータにつながる部品（ノブ、スライダー、数値の表示と入力欄、
//     ラベル付きボタン、横方向の切り替え、メニュー）。プロパティとコマンドの部品はまだ作らない。
#include "C700Kernel.h"   // iPlug2 のヘッダより先に読み込む（C700Plugin.cpp 参照）
#include "ControlInstacnesDefs.h"
#include "C700UI.h"

#if IPLUG_EDITOR

#include "C700Controls.h"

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

  // 表の ID がパラメータを指していればその番号、そうでなければ kNoParameter。
  // 同じパラメータを複数の部品に割り当てるため、ID には 1000 の倍数が足してある
  int ParamIndexOf(int id)
  {
    if (id < 0 || id >= kAudioUnitCustomProperty_Begin)
      return kNoParameter;
    const int idx = id % 1000;
    return idx < kNumberOfParameters ? idx : kNoParameter;
  }
}

void C700BuildUI(IGraphics* g)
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

  const int n = sizeof(sCntl) / sizeof(sCntl[0]);
  for (int i = 0; i < n; i++)
  {
    const ControlInstances& d = sCntl[i];
    IRECT r = RectXYWH(d.x, d.y, d.w, d.h);
    const int paramIdx = ParamIndexOf(d.id);

    if (d.kind_sig == 'appl' && d.kind == 'stxt')
    {
      // 固定のラベル（旧 GUI は 2 ピクセル上にずらしていた）
      if (d.id != -1)
        continue;   // 内容が変わるラベルは G2 以降
      const float size = d.fontsize > 0 ? (float)d.fontsize : 9.f;
      const char* font = d.fontname[0] ? UseFont(g, fonts, d.fontname) : kLabelFontID;
      IText text(size, COLOR_BLACK, font, ToAlign(d.fontalign));
      g->AttachControl(new ITextControl(r.GetVShifted(-2.f), d.title, text, COLOR_TRANSPARENT));
      continue;
    }

    if (paramIdx == kNoParameter)
      continue;   // プロパティとコマンドの部品は G2 以降

    if (d.kind_sig == 'airy')
    {
      switch (d.kind)
      {
        case 'knob':
          if (knobBack.IsValid())
            g->AttachControl(new C700Knob(r, knobBack, paramIdx));
          break;
        case 'slid':
          if (sliderThumb.IsValid())
            g->AttachControl(new C700Slider(r, sliderThumb, paramIdx, d.w < d.h ? EDirection::Vertical : EDirection::Horizontal));
          break;
        case 'dtxt':
        {
          // title: "フォント名 サイズ R G B 横余白 縦余白 倍率 単位"
          char fontName[100] = "", unit[100] = "";
          float fontSize = 9, cr = 0, cg = 0, cb = 0, hb, vb, mul = 1;
          sscanf(d.title, "%99s %f %f %f %f %f %f %f %99s", fontName, &fontSize, &cr, &cg, &cb, &hb, &vb, &mul, unit);
          IText text(fontSize, IColor(255, (int)cr, (int)cg, (int)cb), UseFont(g, fonts, fontName), ToAlign(d.fontalign));
          g->AttachControl(new C700ParamDisplay(r, paramIdx, text, mul, unit));
          break;
        }
        case 'eutx':
        {
          const float size = d.fontsize > 0 ? (float)d.fontsize : 10.f;
          IText text(size, kValueTextColor, UseFont(g, fonts, d.fontname[0] ? d.fontname : "Monaco"), ToAlign(d.fontalign));
          g->AttachControl(new C700TextEdit(r.GetVShifted(-2.f), paramIdx, text, d.futureuse == 1));
          break;
        }
        case 'cbtn':
        {
          IText text(9.f, COLOR_BLACK, kLabelFontID, EAlign::Near);
          if (checkBox.IsValid())
            g->AttachControl(new C700LabelOnOffButton(r, paramIdx, checkBox, d.title, text));
          break;
        }
        case 'hzsw':
        {
          char name[300];
          snprintf(name, sizeof(name), "%s.png", d.title);
          const int states = d.maximum - d.minimum + 1;
          const IBitmap bitmap = g->LoadBitmap(name, states);
          if (bitmap.IsValid())
            g->AttachControl(new C700HorizontalSwitch(r, paramIdx, bitmap));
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
      g->AttachControl(new C700Menu(r, paramIdx, d.title, text));
    }
  }
}

#endif
