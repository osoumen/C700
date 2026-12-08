// C700 の iPlug2 版の GUI 部品（IGraphics）。
// 旧 GUI（VSTGUI 3）の自作部品（MyKnob、MySlider、MyParamDisplay、MyTextEdit、LabelOnOffButton など）と
// 同じ見た目と操作になるように作る。
//
// 部品はパラメータにもプロパティにもつなげる:
//   - パラメータ: IControl の paramIdx でつなぐ。ホストへの通知などは iPlug2 が行う
//   - プロパティ: PropertyBound<部品> でつなぐ。描画のたびにカーネルの値を読み直し、操作されたら書き込む
// どちらの場合も、部品の値（0〜1）と実際の値の変換には C700Range の範囲を使う（線形。iPlug2 のパラメータと同じ）。
//
// iPlug2 は素早い 2 回目のクリックを OnMouseDblClick に送り、既定の処理はパラメータを初期値に戻す。
// ダブルクリックを使わない部品は mDblAsSingleClick を立て、2 回目も OnMouseDown で受ける
// （数値の表示はダブルクリックで入力、ノブとスライダーはダブルクリックで初期値に戻すので立てない）。
#pragma once

#include "IControl.h"
#include "IControls.h"
#include "C700UIHost.h"
#include "C700Art.h"
#include "C700Properties.h"
#include "brrcodec.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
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

// フォントごとの文字の縦位置の補正（文字の大きさ IText::mSize に対する比。下向きが正）。
// NanoVG は文字を、フォントの ascender から descender までの中央で上下の中央揃えにするので、
// この幅が字（数字）に対して上下に偏ったフォントでは字がずれる。C700UI がフォントを読み込むときに値を入れる（Windows だけ）
inline std::map<std::string, float>& TextVShiftTable() { static std::map<std::string, float> table; return table; }
inline IRECT TextRect(const IText& text, const IRECT& r)
{
  const auto& table = TextVShiftTable();
  auto it = table.find(text.mFont);
  return it == table.end() ? r : r.GetVShifted(it->second * text.mSize);
}

// ---------------------------------------------------------------------------
// 部品の値（0〜1）と実際の値の変換
class C700Range
{
public:
  void SetRange(double minValue, double maxValue) { mMin = minValue; mMax = maxValue; }
  double ToReal(double normalized) const { return mMin + normalized * (mMax - mMin); }
  double ToNorm(double real) const
  {
    if (mMax == mMin)
      return 0.;
    const double n = (real - mMin) / (mMax - mMin);
    return n < 0. ? 0. : (n > 1. ? 1. : n);
  }
  double RangeMin() const { return mMin; }
  double RangeMax() const { return mMax; }

protected:
  double mMin = 0., mMax = 1.;
};

// ---------------------------------------------------------------------------
// プロパティへのつなぎ方
struct PropertyAccess
{
  C700UIHost* host = nullptr;
  int propId = -1;
  // カーネルの値と部品の実際の値の変換（ループポイントの BRR 単位とサンプル単位など）。無ければそのまま
  std::function<double(double)> toControl;
  std::function<double(double)> fromControl;
  // 範囲の最大値が変わる場合（ループポイントは音色のサンプル数まで）
  std::function<double()> dynamicMax;
};

// 部品 Base をプロパティにつなぐ。Base は C700Range を持つ部品
template <class Base>
class PropertyBound : public Base
{
public:
  template <typename... Args>
  PropertyBound(const PropertyAccess& access, Args&&... args)
  : Base(std::forward<Args>(args)...), mAccess(access) {}

  // 描画が必要かを調べるときに、カーネルの値を読み直す（カーネル側の変化を反映する）
  bool IsDirty() override
  {
    Refresh();
    return Base::IsDirty();
  }

  // 操作されたら（triggerAction）カーネルに書き込む
  void SetDirty(bool triggerAction = true, int valIdx = kNoValIdx) override
  {
    Base::SetDirty(triggerAction, valIdx);
    if (triggerAction && mAccess.host)
    {
      const double real = this->ToReal(this->GetValue());
      mAccess.host->SetPropertyValue(mAccess.propId, mAccess.fromControl ? mAccess.fromControl(real) : real);
      mLast = std::numeric_limits<double>::quiet_NaN();   // カーネルが値を丸めることがあるので読み直す
    }
  }

private:
  void Refresh()
  {
    if (!mAccess.host)
      return;
    bool changed = false;
    if (mAccess.dynamicMax)
    {
      const double newMax = mAccess.dynamicMax();
      if (newMax != this->RangeMax())
      {
        this->SetRange(this->RangeMin(), newMax);
        changed = true;
      }
    }
    double v = mAccess.host->GetPropertyValue(mAccess.propId);
    if (mAccess.toControl)
      v = mAccess.toControl(v);
    if (changed || !(v == mLast))
    {
      mLast = v;
      Base::SetValue(this->ToNorm(v));
      Base::SetDirty(false);
    }
  }

  PropertyAccess mAccess;
  double mLast = std::numeric_limits<double>::quiet_NaN();
};

// ---------------------------------------------------------------------------
// ノブ（CMyKnob）: 背景の絵の上に、中心から針を描く。
// VSTGUI の CKnob と同じく、値 0 で 225 度（左下）、値 1 で -45 度（右下）。時計回りに 270 度。
class C700Knob : public IKnobControlBase, public C700Range
{
public:
  C700Knob(const IRECT& bounds, int paramIdx, const C700Art& background)
  : IKnobControlBase(bounds, paramIdx), mBackground(background) {}

  void Draw(IGraphics& g) override
  {
    mBackground.Draw(g, mRECT, 0, &mBlend);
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
  C700Art mBackground;
};

// ---------------------------------------------------------------------------
// スライダー（CMySlider）: 中心線を描いてから、つまみの絵を描く。
// つまみの位置とマウスの扱いは iPlug2 の IBSliderControl（画像のつまみのスライダー）と同じ
class C700Slider : public ISliderControlBase, public C700Range
{
public:
  C700Slider(const IRECT& bounds, int paramIdx, const C700Art& handle, EDirection dir, bool integerOnly)
  : ISliderControlBase(bounds, paramIdx, dir, DEFAULT_GEARING, dir == EDirection::Vertical ? handle.h : handle.w)
  , mHandle(handle), mIntegerOnly(integerOnly) {}

  void Draw(IGraphics& g) override
  {
    if (mDirection == EDirection::Vertical)
      g.DrawLine(kHandleColor, mRECT.MW(), mRECT.T, mRECT.MW(), mRECT.B, &mBlend, 2.f);
    else
      g.DrawLine(kHandleColor, mRECT.L, mRECT.MH(), mRECT.R, mRECT.MH(), &mBlend, 2.f);
    mHandle.Draw(g, HandleBounds(), 0, &mBlend);
  }

  void OnResize() override
  {
    if (mDirection == EDirection::Vertical)
      mTrackBounds = mRECT.GetMidHPadded(mHandle.w / 2.f);
    else
      mTrackBounds = mRECT.GetMidVPadded(mHandle.h / 2.f);
    SetDirty(false);
  }

  // 旧 GUI と同じく、スライダーで設定できるのは整数値だけにする（C700GUI::valueChanged で (int) に切り捨てていた）。
  // 例外は EQ のバンド（integerOnly = false）
  void SetDirty(bool triggerAction = true, int valIdx = kNoValIdx) override
  {
    if (triggerAction && mIntegerOnly)
      SetValue(ToNorm((double)(int)ToReal(GetValue())));
    ISliderControlBase::SetDirty(triggerAction, valIdx);
  }

private:
  IRECT HandleBounds() const
  {
    IRECT r(mTrackBounds.L, mTrackBounds.T, mTrackBounds.L + mHandle.w, mTrackBounds.T + mHandle.h);
    const float v = (float)GetValue();
    if (mDirection == EDirection::Vertical)
      r.Translate(0.f, (1.f - v) * (mTrackBounds.H() - mHandle.h));
    else
      r.Translate(v * (mTrackBounds.W() - mHandle.w), 0.f);
    return r;
  }

  C700Art mHandle;
  bool mIntegerOnly;
};

// ---------------------------------------------------------------------------
// 数値の表示（CMyParamDisplay）: 値 × 倍率 と単位を表示する。上下にドラッグすると値が変わる（3 ピクセルで 1）。
// ダブルクリックすると数値を直接入力できる（表示と同じく 値 × 倍率 で入力する。読むだけの表示では入力できない）
class C700ParamDisplay : public IControl, public C700Range
{
public:
  C700ParamDisplay(const IRECT& bounds, int paramIdx, const IText& text, float multiplier, const char* unit)
  : IControl(bounds, paramIdx), mMultiplier(multiplier == 0 ? 1.f : multiplier), mUnit(unit ? unit : "")
  {
    mText = text;
    if (mUnit == "0")
      mUnit.clear();
  }

  // 値によって文字の色を変える（使用 RAM が実機の容量を超えたら赤くする）
  void SetColorFunc(std::function<IColor(double)> f) { mColorFunc = f; }

  // ダブルクリックでの数値の入力を許すか（発音数や使用 RAM のような、読むだけの表示では許さない）
  void SetEditable(bool editable) { mEditable = editable; }

  // ドラッグで動かす量。step ずつ、pixelsPerStep ピクセルごとに変える（ループポイントは 16 サンプル単位）
  void SetDragStep(double step, float pixelsPerStep) { mDragStep = step; mPixelsPerStep = pixelsPerStep; }

  // 小数の桁数（倍率が 1 以上のとき）。0 なら整数で表示し、入力も整数にする（Gain は 1 桁で 0.1dB 単位）
  void SetDecimals(int decimals) { mDecimals = decimals; }

  void Draw(IGraphics& g) override
  {
    char str[64];
    const double v = ToReal(GetValue());
    if (mMultiplier < 1)
      snprintf(str, sizeof(str), "%.1f%s", v * mMultiplier, mUnit.c_str());
    else if (mDecimals > 0)
      snprintf(str, sizeof(str), "%.*f%s", mDecimals, v * mMultiplier, mUnit.c_str());
    else
      snprintf(str, sizeof(str), "%d%s", (int)std::lround(v * mMultiplier), mUnit.c_str());
    IText text = mText;
    if (mColorFunc)
      text.mFGColor = mColorFunc(v);
    g.FillRect(COLOR_BLACK, mRECT, &mBlend);   // VSTGUI の CParamDisplay と同じく黒い背景
    g.DrawText(text, str, TextRect(text, mRECT), &mBlend);
  }

  // ホストへの編集開始・終了の通知は、マウスの押下・解放時に IGraphics が行う
  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    mStartY = y;
    mStartValue = ToReal(GetValue());
  }

  void OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod) override
  {
    double real;
    if (mDecimals > 0)   // 小数の刻み（Gain）。開始値は浮動小数の誤差で刻みからずれないように四捨五入する
      real = (std::round(mStartValue / mDragStep) - (double)(int)((y - mStartY) / mPixelsPerStep)) * mDragStep;
    else
      real = (double)(int)(mStartValue / mDragStep - (y - mStartY) / mPixelsPerStep) * mDragStep;
    SetValue(ToNorm(real));
    SetDirty(true);
  }

  // ダブルクリック: 今の値（単位なし）を入れた入力欄を出す
  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (!mEditable)
      return;
    char str[64];
    const double v = ToReal(GetValue()) * mMultiplier;
    if (mMultiplier < 1)
      snprintf(str, sizeof(str), "%.1f", v);
    else if (mDecimals > 0)
      snprintf(str, sizeof(str), "%.*f", mDecimals, v);
    else
      snprintf(str, sizeof(str), "%d", (int)std::lround(v));
    // valIdx に kNoValIdx を渡す。値の番号を渡すと、パラメータにつながっている部品では iPlug2 が入力された文字列を
    // そのままパラメータの値にしてしまい（IGraphics::SetControlValueAfterTextEdit）、倍率で割れない（Delay Time がずれる）
    GetUI()->CreateTextEntry(*this, mText, mRECT, str, kNoValIdx);
  }

  // 入力された数値（値 × 倍率。単位は付いていてもよい）を倍率で割り、ドラッグと同じく整数にして範囲に収める
  void OnTextEntryCompletion(const char* str, int valIdx) override
  {
    float input;
    if (!mEditable || !str || sscanf(str, "%f", &input) != 1)
      return;
    const double quantum = std::pow(10.0, -mDecimals);
    double real = std::round(input / mMultiplier / quantum) * quantum;
    real = real < RangeMin() ? RangeMin() : (real > RangeMax() ? RangeMax() : real);
    if (GetParamIdx() > kNoParameter)
    {
      SetNonNormalizedValueFromUserInput(0, real);   // ホストへの編集開始・終了の通知も行う
    }
    else
    {
      SetValue(ToNorm(real));
      SetDirty(true);   // PropertyBound がカーネルに書き込む
    }
  }

private:
  float mMultiplier;
  std::string mUnit;
  std::function<IColor(double)> mColorFunc;
  bool mEditable = true;
  int mDecimals = 0;
  double mDragStep = 1.;
  float mPixelsPerStep = 3.f;
  float mStartY = 0;
  double mStartValue = 0;
};

// ---------------------------------------------------------------------------
// 数値の入力欄（CMyTextEdit）: 値を表示し、クリックすると文字入力になる。
class C700TextEdit : public IControl, public C700Range
{
public:
  C700TextEdit(const IRECT& bounds, int paramIdx, const IText& text, bool showDecimal)
  : IControl(bounds, paramIdx), mShowDecimal(showDecimal)
  {
    mText = text;
    mDblAsSingleClick = true;   // 素早い 2 回目のクリックもダブルクリックではなくクリックとして受ける
  }

  void Draw(IGraphics& g) override
  {
    char str[64];
    FormatValue(str, sizeof(str));
    g.FillRect(COLOR_BLACK, mRECT, &mBlend);   // VSTGUI の CTextEdit と同じく黒い背景
    g.DrawText(mText, str, TextRect(mText, mRECT), &mBlend);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    char str[64];
    FormatValue(str, sizeof(str));
    GetUI()->CreateTextEntry(*this, mText, mRECT, str);
  }

  void OnTextEntryCompletion(const char* str, int valIdx) override
  {
    float v;
    if (!str || sscanf(str, "%f", &v) != 1)
      return;
    if (GetParamIdx() > kNoParameter)
    {
      SetNonNormalizedValueFromUserInput(0, v);   // ホストへの編集開始・終了の通知も行う
    }
    else
    {
      SetValue(ToNorm(v));
      SetDirty(true);
    }
  }

private:
  void FormatValue(char* str, size_t size) const
  {
    const double v = ToReal(GetValue());
    if (mShowDecimal)
      snprintf(str, size, "%.3f", v);
    else
      snprintf(str, size, "%d", (int)v);
  }

  bool mShowDecimal;
};

// ---------------------------------------------------------------------------
// 文字列の入力欄（CMyTextEdit の自由入力。プログラム名）: 文字列のプロパティを表示し、クリックすると文字入力になる。
class C700StringEdit : public IControl
{
public:
  C700StringEdit(const IRECT& bounds, C700UIHost* host, int propId, const IText& text)
  : IControl(bounds), mHost(host), mPropId(propId)
  {
    mText = text;
    mDblAsSingleClick = true;   // 素早い 2 回目のクリックもダブルクリックではなくクリックとして受ける
  }

  bool IsDirty() override
  {
    const std::string s = mHost->GetPropertyString(mPropId);
    if (s != mString)
    {
      mString = s;
      SetDirty(false);
    }
    return IControl::IsDirty();
  }

  void Draw(IGraphics& g) override
  {
    g.FillRect(COLOR_BLACK, mRECT, &mBlend);   // VSTGUI の CTextEdit と同じく黒い背景
    g.DrawText(mText, mString.c_str(), TextRect(mText, mRECT), &mBlend);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    GetUI()->CreateTextEntry(*this, mText, mRECT, mString.c_str());
  }

  void OnTextEntryCompletion(const char* str, int valIdx) override
  {
    if (str)
      mHost->SetPropertyString(mPropId, str);
  }

private:
  C700UIHost* mHost;
  int mPropId;
  std::string mString;
};

// ---------------------------------------------------------------------------
// ラベル付きのオン/オフボタン（CLabelOnOffButton）: 2 状態の絵（チェックボックス）と、その右に文字。
class C700LabelOnOffButton : public IControl, public C700Range
{
public:
  C700LabelOnOffButton(const IRECT& bounds, int paramIdx, const C700Art& bitmap, const char* label, const IText& text)
  : IControl(bounds, paramIdx), mBitmap(bitmap), mLabel(label ? label : "")
  {
    mText = text;
    mDblAsSingleClick = true;   // 素早い 2 回目のクリックもダブルクリックではなくクリックとして受ける
  }

  void Draw(IGraphics& g) override
  {
    const IRECT box(mRECT.L, mRECT.T, mRECT.L + mBitmap.w, mRECT.T + mBitmap.h);
    mBitmap.Draw(g, box, GetValue() > 0.5 ? 1 : 0, &mBlend);
    const IRECT labelRect(mRECT.L + mBitmap.w, mRECT.T, mRECT.R, mRECT.B);
    g.DrawText(mText, mLabel.c_str(), TextRect(mText, labelRect), &mBlend);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    SetValue(GetValue() > 0.5 ? 0. : 1.);
    SetDirty(true);
  }

private:
  C700Art mBitmap;
  std::string mLabel;
};

// ---------------------------------------------------------------------------
// 横方向の切り替え（CHorizontalSwitch）: N 状態の絵。クリックした横位置で状態を選ぶ。
class C700HorizontalSwitch : public IControl, public C700Range
{
public:
  C700HorizontalSwitch(const IRECT& bounds, int paramIdx, const C700Art& bitmap)
  : IControl(bounds, paramIdx), mBitmap(bitmap)
  {
    mDblAsSingleClick = true;   // 素早い 2 回目のクリックもダブルクリックではなくクリックとして受ける
  }

  void Draw(IGraphics& g) override
  {
    const int n = mBitmap.N();
    const int state = n > 1 ? (int)std::lround(GetValue() * (n - 1)) : 0;
    mBitmap.Draw(g, mRECT, state, &mBlend);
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

  C700Art mBitmap;
};

// ---------------------------------------------------------------------------
// 画像の切り替え表示（CMovieBitmap）: N 状態の絵を値に応じて表示する。操作はできない。
// 発音中のトラックの表示、実機の接続状態の表示に使う
class C700MovieBitmap : public IControl, public C700Range
{
public:
  C700MovieBitmap(const IRECT& bounds, const C700Art& bitmap)
  : IControl(bounds), mBitmap(bitmap)
  {
    SetIgnoreMouse(true);
  }

  void Draw(IGraphics& g) override
  {
    const int n = mBitmap.N();
    const int state = n > 1 ? (int)std::lround(GetValue() * (n - 1)) : 0;
    mBitmap.Draw(g, mRECT, state, &mBlend);
  }

private:
  C700Art mBitmap;
};

// ---------------------------------------------------------------------------
// ラジオボタン（旧 GUI では COnOffButton を値で切り替えていた）: プロパティの値が自分の値と同じならオンで表示する。
// クリックするとプロパティを自分の値にする。トラック（編集するチャンネル）とバンクの選択に使う
class C700RadioButton : public IControl
{
public:
  C700RadioButton(const IRECT& bounds, const C700Art& bitmap, C700UIHost* host, int propId, int myValue)
  : IControl(bounds), mBitmap(bitmap), mHost(host), mPropId(propId), mMyValue(myValue)
  {
    mDblAsSingleClick = true;   // 素早い 2 回目のクリックもダブルクリックではなくクリックとして受ける
  }

  bool IsDirty() override
  {
    const bool on = (int)mHost->GetPropertyValue(mPropId) == mMyValue;
    if (on != mOn)
    {
      mOn = on;
      SetDirty(false);
    }
    return IControl::IsDirty();
  }

  void Draw(IGraphics& g) override { mBitmap.Draw(g, mRECT, mOn ? 1 : 0, &mBlend); }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    mHost->SetPropertyValue(mPropId, mMyValue);
  }

private:
  C700Art mBitmap;
  C700UIHost* mHost;
  int mPropId;
  int mMyValue;
  bool mOn = false;
};

// ---------------------------------------------------------------------------
// 上下の矢印（CRockerSwitch）: 3 状態の絵（上が押された・押されていない・下が押された）。
// 上半分を押すと +1、下半分を押すと -1 で onStep を呼ぶ
class C700Rocker : public IControl
{
public:
  C700Rocker(const IRECT& bounds, const C700Art& bitmap, std::function<void(int)> onStep)
  : IControl(bounds), mBitmap(bitmap), mOnStep(onStep)
  {
    mDblAsSingleClick = true;   // 素早い 2 回目のクリックもダブルクリックではなくクリックとして受ける
  }

  void Draw(IGraphics& g) override
  {
    const int frame = mPressed > 0 ? 0 : (mPressed < 0 ? 2 : 1);
    mBitmap.Draw(g, mRECT, frame, &mBlend);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    mPressed = y < mRECT.MH() ? 1 : -1;
    if (mOnStep)
      mOnStep(mPressed);
    SetDirty(false);
  }

  void OnMouseUp(float x, float y, const IMouseMod& mod) override
  {
    mPressed = 0;
    SetDirty(false);
  }

private:
  C700Art mBitmap;
  std::function<void(int)> mOnStep;
  int mPressed = 0;
};

// ---------------------------------------------------------------------------
// 押しボタン（CKickButton）: 2 状態の絵（押されていない・押された）。離したときに onPush を呼ぶ
class C700KickButton : public IControl
{
public:
  C700KickButton(const IRECT& bounds, const C700Art& bitmap, std::function<void(IControl*)> onPush)
  : IControl(bounds), mBitmap(bitmap), mOnPush(onPush)
  {
    mDblAsSingleClick = true;   // 素早い 2 回目のクリックもダブルクリックではなくクリックとして受ける
  }

  void Draw(IGraphics& g) override { mBitmap.Draw(g, mRECT, mPressed ? 1 : 0, &mBlend); }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    mPressed = true;
    SetDirty(false);
  }

  void OnMouseUp(float x, float y, const IMouseMod& mod) override
  {
    const bool inside = mRECT.Contains(x, y);
    mPressed = false;
    SetDirty(false);
    if (inside && mOnPush)
      mOnPush(this);
  }

private:
  C700Art mBitmap;
  std::function<void(IControl*)> mOnPush;
  bool mPressed = false;
};

// ---------------------------------------------------------------------------
// 文字の押しボタン（CTextKickButton）: 角の丸い黒枠に文字。押している間は黒く塗りつぶして白い文字にする。
// 離したときに onPush を呼ぶ。labelGetter を渡すと、文字をその返す文字列にする（描画のたびに読み直す）
class C700TextButton : public IControl
{
public:
  C700TextButton(const IRECT& bounds, const char* label, const IText& text, std::function<void(IControl*)> onPush,
                 std::function<std::string()> labelGetter = nullptr)
  : IControl(bounds), mLabel(label ? label : ""), mOnPush(onPush), mLabelGetter(labelGetter)
  {
    mText = text;
    mDblAsSingleClick = true;   // 素早い 2 回目のクリックもダブルクリックではなくクリックとして受ける
  }

  bool IsDirty() override
  {
    if (mLabelGetter)
    {
      std::string s = mLabelGetter();
      if (s != mLabel)
      {
        mLabel = std::move(s);
        SetDirty(false);
      }
    }
    return IControl::IsDirty();
  }

  void Draw(IGraphics& g) override
  {
    const IRECT r = mRECT.GetPadded(-0.5f);
    IText text = mText;
    if (mPressed)
    {
      g.FillRoundRect(COLOR_BLACK, r, 5.f, &mBlend);
      text.mFGColor = COLOR_WHITE;
    }
    else
    {
      g.DrawRoundRect(COLOR_BLACK, r, 5.f, &mBlend);
      text.mFGColor = COLOR_BLACK;
    }
    g.DrawText(text, mLabel.c_str(), TextRect(text, mRECT), &mBlend);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    mPressed = true;
    SetDirty(false);
  }

  void OnMouseUp(float x, float y, const IMouseMod& mod) override
  {
    const bool inside = mRECT.Contains(x, y);
    mPressed = false;
    SetDirty(false);
    if (inside && mOnPush)
      mOnPush(this);
  }

private:
  std::string mLabel;
  std::function<void(IControl*)> mOnPush;
  std::function<std::string()> mLabelGetter;
  bool mPressed = false;
};

// ---------------------------------------------------------------------------
// 内容が変わる文字のラベル（CTextLabel）: getter の返す文字列を表示する（描画のたびに読み直す）
class C700StringLabel : public IControl
{
public:
  C700StringLabel(const IRECT& bounds, std::function<std::string()> getter, const IText& text)
  : IControl(bounds), mGetter(getter)
  {
    mText = text;
    SetIgnoreMouse(true);
  }

  bool IsDirty() override
  {
    const std::string s = mGetter();
    if (s != mString)
    {
      mString = s;
      SetDirty(false);
    }
    return IControl::IsDirty();
  }

  void Draw(IGraphics& g) override { g.DrawText(mText, mString.c_str(), TextRect(mText, mRECT), &mBlend); }

private:
  std::function<std::string()> mGetter;
  std::string mString;
};

// ---------------------------------------------------------------------------
// 何も描かずにマウスの操作を受け止める部品。クリックすると onClick を呼ぶ（無ければ何もしない）。
// 録音設定やヘルプの画面を出している間、後ろの部品を操作できないようにする（旧 GUI の CFrame::setModalView）。
// ヘルプを開く場所（旧 GUI の CSplashScreen の範囲）にも使う
class C700ClickArea : public IControl
{
public:
  C700ClickArea(const IRECT& bounds, std::function<void()> onClick = nullptr)
  : IControl(bounds), mOnClick(onClick)
  {
    mDblAsSingleClick = true;   // 素早い 2 回目のクリックもダブルクリックではなくクリックとして受ける
  }

  void Draw(IGraphics& g) override {}
  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (mOnClick)
      mOnClick();
  }

private:
  std::function<void()> mOnClick;
};

// ---------------------------------------------------------------------------
// 画像のリンク（CUrlLinkBox）: 画像を表示し、クリックすると URL を開く。ファイルをドロップすると onDrop を呼ぶ。
// visible が false を返す間は、描かずにマウスの操作も受けない（後ろの部品を操作できる）
class C700ImageLink : public IControl
{
public:
  C700ImageLink(const IRECT& bounds, const IBitmap& bitmap, const char* url,
                std::function<void(const char*)> onDrop, std::function<bool()> visible)
  : IControl(bounds), mBitmap(bitmap), mURL(url ? url : ""), mOnDrop(onDrop), mVisible(visible)
  {
    // 最初は出していない状態（mShown = false）なので、マウスも受け付けない状態に揃える。
    // 揃えていないと、プレイヤーコードが最初から読み込まれている（ずっと出さない）とき、
    // 見えないこの部品が録音設定の画面のクリックを受け取ってしまう（OK ボタンの行以外が反応しなくなる）
    SetIgnoreMouse(true);
    mDblAsSingleClick = true;   // 素早い 2 回目のクリックもダブルクリックではなくクリックとして受ける
  }

  bool IsDirty() override
  {
    const bool v = mVisible ? mVisible() : true;
    if (v != mShown)
    {
      mShown = v;
      SetIgnoreMouse(!v);
      SetDirty(false);
    }
    return IControl::IsDirty();
  }

  void Draw(IGraphics& g) override
  {
    if (mShown)
      g.DrawBitmap(mBitmap, mRECT, 1, &mBlend);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (mShown && !mURL.empty())
      GetUI()->OpenURL(mURL.c_str());
  }

  void OnDrop(const char* str) override
  {
    if (mShown && mOnDrop && str && str[0])
      mOnDrop(str);
  }

private:
  IBitmap mBitmap;
  std::string mURL;
  std::function<void(const char*)> mOnDrop;
  std::function<bool()> mVisible;
  bool mShown = false;
};

// ---------------------------------------------------------------------------
// 波形表示（CWaveView）: 編集中のプログラムの BRR を展開して描く。音色が無ければ案内の文字を出す。
// ファイルをドロップすると、編集中のプログラムに読み込む（旧 GUI と同じく波形表示が受け付ける）
class C700WaveView : public IControl
{
public:
  enum class EMode
  {
    Overview,   // 全体。ループポイントに黄色の線を引く
    Tail,       // 終わりの部分（表示の幅のサンプル数）
    LoopHead    // ループポイントから（表示の幅のサンプル数）
  };

  C700WaveView(const IRECT& bounds, C700UIHost* host, EMode mode, std::function<bool()> preemphasis)
  : IControl(bounds), mHost(host), mMode(mode), mPreemphasis(preemphasis)
  {
    mText = IText(18.f, kValueTextColor, nullptr, EAlign::Near, EVAlign::Middle);
  }

  // 音色が無いときの案内の文字（旧 GUI は Courier 18）
  void SetMessageText(const IText& text) { mText = text; }

  bool IsDirty() override
  {
    const unsigned char* data = nullptr;
    int size = 0;
    mHost->GetBRRData(&data, &size);
    const int loopPoint = (int)mHost->GetPropertyValue(kAudioUnitCustomProperty_LoopPoint) / 9 * 16;
    if (data != mData || size != mSize || loopPoint != mLoopPoint)
    {
      mData = data;
      mSize = size;
      mLoopPoint = loopPoint;
      Rebuild();
      SetDirty(false);
    }
    return IControl::IsDirty();
  }

  void Draw(IGraphics& g) override
  {
    static const IColor kBack(255, 67, 75, 88);
    g.FillRect(kBack, mRECT, &mBlend);
    g.DrawRect(COLOR_BLACK, mRECT, &mBlend);

    if (mColumns.empty())
    {
#if defined OS_MAC
      const char* msg = "Drop .aif .wav .brr .spc";
#else
      const char* msg = "Drop .wav .brr .spc";
#endif
      g.DrawText(mText, msg, mRECT.GetTranslated(10.f, 16.f), &mBlend);
      return;
    }

    // 1 ピクセルごとの最小値と最大値を結ぶ（旧 GUI の CWaveView::setWave と同じ描き方）
    const float center = mRECT.H() / 2.f - 1.f;
    float prevX = 0, prevY = 0;
    for (size_t i = 0; i < mColumns.size(); i++)
    {
      const float x = mRECT.L + 1.f + (float)i;
      const float yMin = mRECT.T + center - mColumns[i].first * center + 2.f;
      const float yMax = mRECT.T + center - mColumns[i].second * center + 2.f;
      if (i > 0)
        g.DrawLine(kValueTextColor, prevX, prevY, x, yMin, &mBlend);
      if (yMin != yMax)
        g.DrawLine(kValueTextColor, x, yMin, x, yMax, &mBlend);
      prevX = x;
      prevY = yMax;
    }

    if (mMode == EMode::Overview && mLoopPoint > 0 && mNumSamples > 0)
    {
      const float x = mRECT.L + mRECT.W() * mLoopPoint / mNumSamples;
      g.DrawLine(COLOR_YELLOW, x, mRECT.T + 2.f, x, mRECT.B - 1.f, &mBlend);
    }
  }

  void OnDrop(const char* str) override
  {
    if (str && str[0])
      mHost->LoadFileToCurrentProgram(str, mPreemphasis ? mPreemphasis() : false);
  }

private:
  void Rebuild()
  {
    mColumns.clear();
    mNumSamples = 0;
    if (!mData || mSize < 9)
      return;

    const int total = mSize / 9 * 16;
    std::vector<short> wave(total);
    brrdecode(const_cast<unsigned char*>(mData), wave.data(), 0, 0);   // brrdecode は書き換えないが const を取らない

    const int width = (int)mRECT.W();
    int start = 0, length = total;
    if (mMode == EMode::Tail)
    {
      start = total < width ? 0 : total - width;
      length = total < width ? total : width;
    }
    else if (mMode == EMode::LoopHead)
    {
      start = mLoopPoint < total ? mLoopPoint : total;
      length = (start + width) < total ? width : (total - start);
    }
    if (length <= 0)
      return;
    mNumSamples = (mMode == EMode::Overview) ? total : length;

    // 表示の幅（左右 1 ピクセルの余白を除く）に、各列の最小値と最大値を求める
    const float pixelPerFrame = (float)width / (float)length;
    float xLoc = 1.f;
    float mn = 0.f, mx = 0.f;
    bool first = true;
    for (int i = 0; i < length; i++)
    {
      const float v = wave[start + i] / 32768.f;
      if (first) { mn = mx = v; first = false; }
      if (v < mn) mn = v;
      if (v > mx) mx = v;
      xLoc += pixelPerFrame;
      if (xLoc >= 1.f)
      {
        float whole;
        xLoc = std::modf(xLoc, &whole);
        for (int k = 0; k < (int)whole; k++)
          mColumns.push_back(std::make_pair(mn, mx));
        first = true;
      }
    }
  }

  C700UIHost* mHost;
  EMode mMode;
  std::function<bool()> mPreemphasis;
  const unsigned char* mData = nullptr;
  int mSize = -1;
  int mLoopPoint = -1;
  int mNumSamples = 0;
  std::vector<std::pair<float, float>> mColumns;   // 列ごとの（最小値, 最大値）。-1〜1
};

// ---------------------------------------------------------------------------
// ポップアップメニュー（COptionMenu）: 項目名は ";" 区切り。黒地に水色の文字。
class C700Menu : public IControl, public C700Range
{
public:
  C700Menu(const IRECT& bounds, int paramIdx, const char* items, const IText& text)
  : IControl(bounds, paramIdx)
  {
    mText = text;
    mDblAsSingleClick = true;   // 素早い 2 回目のクリックもダブルクリックではなくクリックとして受ける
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
      g.DrawText(mText, mItems[idx].c_str(), TextRect(mText, mRECT), &mBlend);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    mMenu.CheckItemAlone(CurrentIndex());
    GetUI()->CreatePopupMenu(*this, mMenu, mRECT);
  }

  void OnPopupMenuSelection(IPopupMenu* pSelectedMenu, int valIdx) override
  {
    if (!pSelectedMenu)
      return;
    const int idx = pSelectedMenu->GetChosenItemIdx();
    if (idx < 0)
      return;
    // 編集開始はマウスの押下時に、終了はメニューを閉じたときに IGraphics が通知する
    SetValue(ToNorm(idx));
    SetDirty(true);
  }

private:
  int CurrentIndex() const { return (int)std::lround(ToReal(GetValue())); }

  std::vector<std::string> mItems;
  IPopupMenu mMenu;
};

} // namespace c700ui
