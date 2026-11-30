// C700 の iPlug2 版の GUI 部品（IGraphics）。
// 旧 GUI（VSTGUI 3）の自作部品（MyKnob、MySlider、MyParamDisplay、MyTextEdit、LabelOnOffButton など）と
// 同じ見た目と操作になるように作る。
#pragma once

#include "IControl.h"
#include "IControls.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace c700ui
{
using namespace iplug;
using namespace iplug::igraphics;

// 旧 GUI の色
static const IColor kHandleColor(255, 67, 75, 88);       // ノブの針、スライダーの中心線
static const IColor kValueTextColor(255, 180, 248, 255); // 数値の表示と入力欄の文字

// 旧 GUI の矩形（x, y, w, h）を IRECT にする
inline IRECT RectXYWH(int x, int y, int w, int h) { return IRECT((float)x, (float)y, (float)(x + w), (float)(y + h)); }

// パラメータの実際の値（正規化前）
inline double RealValue(const IControl& c)
{
  const IParam* p = c.GetParam();
  return p ? p->FromNormalized(c.GetValue()) : c.GetValue();
}

// ---------------------------------------------------------------------------
// ノブ（CMyKnob）: 背景画像の上に、中心から針を描く。
// VSTGUI の CKnob と同じく、値 0 で 225 度（左下）、値 1 で -45 度（右下）。時計回りに 270 度。
class C700Knob : public IKnobControlBase
{
public:
  C700Knob(const IRECT& bounds, const IBitmap& background, int paramIdx)
  : IKnobControlBase(bounds, paramIdx), mBackground(background) {}

  void Draw(IGraphics& g) override
  {
    g.DrawBitmap(mBackground, mRECT, 0, &mBlend);
    const float startAngle = 5.f * PI / 4.f;
    const float rangeAngle = -3.f * PI / 2.f;
    const float alpha = startAngle + (float)GetValue() * rangeAngle;
    const float radius = mRECT.W() / 2.f;
    const float inset = 1.f;
    const float cx = mRECT.L + radius, cy = mRECT.T + radius;
    const float px = cx + std::cos(alpha) * (radius - inset);
    const float py = cy - std::sin(alpha) * (radius - inset);
    g.DrawLine(kHandleColor, cx, cy, px, py, &mBlend, 2.f);
  }

private:
  IBitmap mBackground;
};

// ---------------------------------------------------------------------------
// スライダー（CMySlider）: 中心線を描いてから、つまみの画像を描く。
class C700Slider : public IBSliderControl
{
public:
  C700Slider(const IRECT& bounds, const IBitmap& handle, int paramIdx, EDirection dir)
  : IBSliderControl(bounds, handle, IBitmap(), paramIdx, dir) {}

  void Draw(IGraphics& g) override
  {
    if (mDirection == EDirection::Vertical)
      g.DrawLine(kHandleColor, mRECT.MW(), mRECT.T, mRECT.MW(), mRECT.B, &mBlend, 2.f);
    else
      g.DrawLine(kHandleColor, mRECT.L, mRECT.MH(), mRECT.R, mRECT.MH(), &mBlend, 2.f);
    IBSliderControl::Draw(g);
  }

  // 旧 GUI と同じく、スライダーで設定できるのは整数値だけにする（C700GUI::valueChanged で (int) に切り捨てていた。
  // 例外の EQ バンドはパラメータではないので、ここには来ない）
  void SetDirty(bool triggerAction = true, int valIdx = kNoValIdx) override
  {
    if (triggerAction)
    {
      if (const IParam* p = GetParam())
        SetValue(p->ToNormalized((double)(int)p->FromNormalized(GetValue())));
    }
    IBSliderControl::SetDirty(triggerAction, valIdx);
  }
};

// ---------------------------------------------------------------------------
// 数値の表示（CMyParamDisplay）: 値 × 倍率 と単位を表示する。上下にドラッグすると値が変わる（3 ピクセルで 1）。
class C700ParamDisplay : public IControl
{
public:
  C700ParamDisplay(const IRECT& bounds, int paramIdx, const IText& text, float multiplier, const char* unit)
  : IControl(bounds, paramIdx), mMultiplier(multiplier == 0 ? 1.f : multiplier), mUnit(unit ? unit : "")
  {
    mText = text;
    if (mUnit == "0")
      mUnit.clear();
  }

  void Draw(IGraphics& g) override
  {
    char str[64];
    const double v = RealValue(*this);
    if (mMultiplier < 1)
      snprintf(str, sizeof(str), "%.1f%s", v * mMultiplier, mUnit.c_str());
    else
      snprintf(str, sizeof(str), "%d%s", (int)std::lround(v * mMultiplier), mUnit.c_str());
    g.DrawText(mText, str, mRECT, &mBlend);
  }

  // ホストへの編集開始・終了の通知は、マウスの押下・解放時に IGraphics が行う
  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    mStartY = y;
    mStartValue = RealValue(*this);
  }

  void OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod) override
  {
    const IParam* p = GetParam();
    if (!p)
      return;
    const double real = (double)(int)(mStartValue - (y - mStartY) / 3.f);
    SetValue(p->ToNormalized(real));
    SetDirty(true);
  }

private:
  float mMultiplier;
  std::string mUnit;
  float mStartY = 0;
  double mStartValue = 0;
};

// ---------------------------------------------------------------------------
// 数値の入力欄（CMyTextEdit）: 値を表示し、クリックすると文字入力になる。
class C700TextEdit : public IControl
{
public:
  C700TextEdit(const IRECT& bounds, int paramIdx, const IText& text, bool showDecimal)
  : IControl(bounds, paramIdx), mShowDecimal(showDecimal)
  {
    mText = text;
  }

  void Draw(IGraphics& g) override
  {
    char str[64];
    FormatValue(str, sizeof(str));
    g.DrawText(mText, str, mRECT, &mBlend);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    char str[64];
    FormatValue(str, sizeof(str));
    GetUI()->CreateTextEntry(*this, mText, mRECT, str);
  }

  void OnTextEntryCompletion(const char* str, int valIdx) override
  {
    const IParam* p = GetParam();
    float v;
    if (!p || !str || sscanf(str, "%f", &v) != 1)
      return;
    SetNonNormalizedValueFromUserInput(0, v);   // ホストへの編集開始・終了の通知も行う
  }

private:
  void FormatValue(char* str, size_t size) const
  {
    const double v = RealValue(*this);
    if (mShowDecimal)
      snprintf(str, size, "%.3f", v);
    else
      snprintf(str, size, "%d", (int)v);
  }

  bool mShowDecimal;
};

// ---------------------------------------------------------------------------
// ラベル付きのオン/オフボタン（CLabelOnOffButton）: 2 状態の画像（縦に並ぶ）と、その右に文字。
class C700LabelOnOffButton : public IControl
{
public:
  C700LabelOnOffButton(const IRECT& bounds, int paramIdx, const IBitmap& bitmap, const char* label, const IText& text)
  : IControl(bounds, paramIdx), mBitmap(bitmap), mLabel(label ? label : "")
  {
    mText = text;
  }

  void Draw(IGraphics& g) override
  {
    const IRECT box(mRECT.L, mRECT.T, mRECT.L + mBitmap.W(), mRECT.T + mBitmap.FH());
    g.DrawBitmap(mBitmap, box, GetValue() > 0.5 ? 2 : 1, &mBlend);
    const IRECT labelRect(mRECT.L + mBitmap.W(), mRECT.T, mRECT.R, mRECT.B);
    g.DrawText(mText, mLabel.c_str(), labelRect, &mBlend);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    SetValue(GetValue() > 0.5 ? 0. : 1.);
    SetDirty(true);
  }

private:
  IBitmap mBitmap;
  std::string mLabel;
};

// ---------------------------------------------------------------------------
// 横方向の切り替え（CHorizontalSwitch）: N 状態の画像（縦に並ぶ）。クリックした横位置で状態を選ぶ。
class C700HorizontalSwitch : public IControl
{
public:
  C700HorizontalSwitch(const IRECT& bounds, int paramIdx, const IBitmap& bitmap)
  : IControl(bounds, paramIdx), mBitmap(bitmap) {}

  void Draw(IGraphics& g) override
  {
    const int n = mBitmap.N();
    const int state = n > 1 ? (int)std::lround(GetValue() * (n - 1)) : 0;
    g.DrawBitmap(mBitmap, mRECT, state + 1, &mBlend);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override { Select(x); }
  void OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod) override { Select(x); }

private:
  void Select(float x)
  {
    const int n = mBitmap.N();
    if (n < 2)
      return;
    int state = (int)((x - mRECT.L) / mRECT.W() * n);
    state = state < 0 ? 0 : (state >= n ? n - 1 : state);
    SetValue((double)state / (n - 1));
    SetDirty(true);
  }

  IBitmap mBitmap;
};

// ---------------------------------------------------------------------------
// ポップアップメニュー（COptionMenu）: 項目名は ";" 区切り。黒地に水色の文字。
class C700Menu : public IControl
{
public:
  C700Menu(const IRECT& bounds, int paramIdx, const char* items, const IText& text)
  : IControl(bounds, paramIdx)
  {
    mText = text;
    std::string s(items ? items : "");
    size_t start = 0;
    while (start <= s.size())
    {
      size_t end = s.find(';', start);
      if (end == std::string::npos) end = s.size();
      mItems.push_back(s.substr(start, end - start));
      start = end + 1;
    }
    for (auto& item : mItems)
      mMenu.AddItem(item.c_str());
  }

  void Draw(IGraphics& g) override
  {
    g.FillRect(COLOR_BLACK, mRECT, &mBlend);
    const int idx = CurrentIndex();
    if (idx >= 0 && idx < (int)mItems.size())
      g.DrawText(mText, mItems[idx].c_str(), mRECT, &mBlend);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    mMenu.CheckItemAlone(CurrentIndex());
    GetUI()->CreatePopupMenu(*this, mMenu, mRECT);
  }

  void OnPopupMenuSelection(IPopupMenu* pSelectedMenu, int valIdx) override
  {
    const IParam* p = GetParam();
    if (!pSelectedMenu || !p)
      return;
    const int idx = pSelectedMenu->GetChosenItemIdx();
    if (idx < 0)
      return;
    // 編集開始はマウスの押下時に、終了はメニューを閉じたときに IGraphics が通知する
    SetValue(p->ToNormalized(idx));
    SetDirty(true);
  }

private:
  int CurrentIndex() const { return (int)std::lround(RealValue(*this)); }

  std::vector<std::string> mItems;
  IPopupMenu mMenu;
};

} // namespace c700ui
