// 旧 GUI の部品の画像を、コードで描く絵に置き換える（C700Art.h）。
// 形と色は graphics/ の画像に合わせてある（座標は 1 コマの左上からのピクセル単位。線の太さ 1 の線は 0.5 ずらして描く）。
// 文字のぼかし（選択中の光）と箱の周りの光は IGraphics に無いので、NanoVG を直接使う。
#include "C700Art.h"

#include "nanovg.h"

#include <cstdlib>
#include <cstring>
#include <string>

namespace c700ui
{
namespace
{
  std::string sFontID;
  float sEmScale = 1.f;

  const IColor kKnobEdge(255, 0x54, 0x5d, 0x6a);   // ノブとスライダーのつまみの縁
  const IColor kKnobFace(255, 0xe0, 0xe0, 0xe0);
  const IColor kTrackGlow(255, 0xff, 0xff, 0xbe);   // 選択中のトラック番号の光
  const IColor kVelocityGlow(255, 0xfc, 0xfa, 0xa9);  // 選択中の Velocity Curve の光と塗り

  NVGcontext* VG(IGraphics& g) { return static_cast<NVGcontext*>(g.GetDrawContext()); }

  NVGcolor ToNVG(const IColor& c, const IBlend* blend, float alpha = 1.f)
  {
    return nvgRGBAf(c.R / 255.f, c.G / 255.f, c.B / 255.f, c.A / 255.f * alpha * BlendWeight(blend));
  }

  // 文字を (cx, cy) を中心に描く。大きさは旧 GUI のポイント。maxW より幅が広ければ横に縮める。
  // blur を指定すると、ぼかした文字を passes 回重ねて描く（光の表現）
  void ArtText(IGraphics& g, const char* str, float size, const IColor& color, float cx, float cy, float maxW,
               const IBlend* blend, float blur = 0.f, int passes = 1)
  {
    if (sFontID.empty())
      return;
    NVGcontext* vg = VG(g);
    nvgSave(vg);
    nvgFontFace(vg, sFontID.c_str());
    nvgFontSize(vg, size * sEmScale);
    nvgFontBlur(vg, 0.f);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    const float width = nvgTextBounds(vg, 0.f, 0.f, str, nullptr, nullptr);
    nvgTranslate(vg, cx, cy);
    if (maxW > 0.f && width > maxW)
      nvgScale(vg, maxW / width, 1.f);
    nvgFontBlur(vg, blur);
    nvgFillColor(vg, ToNVG(color, blend));
    for (int i = 0; i < passes; i++)
      nvgText(vg, 0.f, 0.f, str, nullptr);
    nvgRestore(vg);
  }

  // box の周りをぼかした光で塗る（area の中だけ）。box の縁で alpha の半分になり、feather の幅で消える
  void BoxGlow(IGraphics& g, const IRECT& box, float feather, const IColor& color, float alpha, const IRECT& area, const IBlend* blend)
  {
    NVGcontext* vg = VG(g);
    NVGpaint paint = nvgBoxGradient(vg, box.L, box.T, box.W(), box.H(), 0.f, feather, ToNVG(color, blend, alpha), ToNVG(color, blend, 0.f));
    nvgBeginPath(vg);
    nvgRect(vg, area.L, area.T, area.W(), area.H());
    nvgFillPaint(vg, paint);
    nvgFill(vg);
    nvgBeginPath(vg);
  }

  // 上から下への 2 色のグラデーションで、角の丸い四角形を塗る（角は左上、右上、右下、左下の順）
  void FillVGradient(IGraphics& g, const IRECT& r, const IColor& top, const IColor& bottom, const IBlend* blend,
                     float tl = 0.f, float tr = 0.f, float br = 0.f, float bl = 0.f)
  {
    g.PathClear();
    g.PathRoundRect(r, tl, tr, bl, br);   // PathRoundRect の角は左上、右上、左下、右下の順
    g.PathFill(IPattern::CreateLinearGradient(r.L, r.T, r.L, r.B, { IColorStop(top, 0.f), IColorStop(bottom, 1.f) }), IFillOptions(), blend);
  }

  void FillHGradient(IGraphics& g, const IRECT& r, const IColor& left, const IColor& right, const IBlend* blend)
  {
    g.PathClear();
    g.PathRect(r);
    g.PathFill(IPattern::CreateLinearGradient(r.L, r.T, r.R, r.T, { IColorStop(left, 0.f), IColorStop(right, 1.f) }), IFillOptions(), blend);
  }

  IColor Gray(int v) { return IColor(255, v, v, v); }

  // 丸いつまみ（ノブの背景とスライダーのつまみ）: 灰色の縁（太さ 2）と明るい面
  C700Art MakeRoundArt(float size)
  {
    C700Art art;
    art.w = art.h = size;
    art.frames = 1;
    art.draw = [size](IGraphics& g, const IRECT& r, int, const IBlend* blend) {
      const float radius = size / 2.f;
      const float cx = r.L + radius, cy = r.T + radius;
      g.FillCircle(kKnobEdge, cx, cy, radius, blend);
      g.FillCircle(kKnobFace, cx, cy, radius - 2.f, blend);
    };
    return art;
  }

  // 画像の押しボタン（Load... など）。1 コマは幅 w、高さ 14。
  // 押されていない: 白い面と、その下の灰色の縁と影。押された: 一段下がった白い面と、内側の上と左の影
  C700Art MakeTextButtonArt(const char* label, float w)
  {
    C700Art art;
    art.w = w;
    art.h = 14.f;
    art.frames = 2;
    const std::string text(label);
    art.draw = [text, w](IGraphics& g, const IRECT& r, int frame, const IBlend* blend) {
      const float x = r.L, y = r.T;
      const float faceW = w - 3.f;
      if (frame == 0)
      {
        BoxGlow(g, IRECT(x + 1.f, y + 1.f, x + faceW + 1.f, y + 11.f), 4.f, COLOR_BLACK, 0.55f, IRECT(x, y, x + w, y + 14.f), blend);
        g.FillRoundRect(COLOR_WHITE, IRECT(x, y, x + faceW, y + 11.f), 0.f, 0.f, 2.f, 2.f, blend);
        FillVGradient(g, IRECT(x, y + 9.f, x + faceW, y + 11.f), Gray(0xda), Gray(0x91), blend, 0.f, 0.f, 2.f, 2.f);
        ArtText(g, text.c_str(), 11.f, COLOR_BLACK, x + faceW / 2.f, y + 5.f, faceW - 4.f, blend);
      }
      else
      {
        BoxGlow(g, IRECT(x + 2.f, y + 2.f, x + w, y + 12.5f), 3.f, COLOR_BLACK, 0.45f, IRECT(x, y, x + w, y + 14.f), blend);
        g.FillRect(COLOR_WHITE, IRECT(x + 1.f, y + 1.f, x + w - 1.f, y + 12.f), blend);
        FillVGradient(g, IRECT(x + 1.f, y + 1.f, x + w - 1.f, y + 3.f), Gray(0x91), Gray(0xda), blend);
        FillHGradient(g, IRECT(x + 1.f, y + 1.f, x + 3.f, y + 12.f), Gray(0xb0), Gray(0xe8), blend);
        ArtText(g, text.c_str(), 11.f, COLOR_BLACK, x + faceW / 2.f + 1.f, y + 6.f, faceW - 4.f, blend);
      }
    };
    return art;
  }

  // Khaos! のボタン（33 x 12）: 黒い枠に黒い文字。押すと黒く塗りつぶして白い文字
  C700Art MakeKhaosArt()
  {
    C700Art art;
    art.w = 33.f;
    art.h = 12.f;
    art.frames = 2;
    art.draw = [](IGraphics& g, const IRECT& r, int frame, const IBlend* blend) {
      const float x = r.L, y = r.T;
      if (frame == 0)
      {
        g.DrawRect(COLOR_BLACK, IRECT(x + 0.5f, y + 0.5f, x + 32.5f, y + 11.5f), blend, 1.f);
        ArtText(g, "Khaos!", 11.f, COLOR_BLACK, x + 16.5f, y + 6.f, 29.f, blend);
      }
      else
      {
        g.FillRect(COLOR_BLACK, IRECT(x, y, x + 33.f, y + 12.f), blend);
        ArtText(g, "Khaos!", 11.f, COLOR_WHITE, x + 16.f, y + 6.f, 29.f, blend);
      }
    };
    return art;
  }

  // バンクの文字（12 x 12）: 選択中は枠で囲む
  C700Art MakeBankArt(char letter)
  {
    C700Art art;
    art.w = art.h = 12.f;
    art.frames = 2;
    const char str[2] = { letter, 0 };
    const std::string text(str);
    art.draw = [text](IGraphics& g, const IRECT& r, int frame, const IBlend* blend) {
      const float x = r.L, y = r.T;
      if (frame == 1)
        g.DrawRect(IColor(191, 0, 0, 0), IRECT(x + 0.5f, y + 0.5f, x + 11.5f, y + 11.5f), blend, 1.f);
      ArtText(g, text.c_str(), 14.f, COLOR_BLACK, x + 6.f, y + 6.f, 11.f, blend);
    };
    return art;
  }

  // トラック番号（20 x 20）: 2 コマ目は番号の周りが黄色く光る
  C700Art MakeTrackArt(int number)
  {
    C700Art art;
    art.w = art.h = 20.f;
    art.frames = 2;
    const std::string text = std::to_string(number);
    art.draw = [text](IGraphics& g, const IRECT& r, int frame, const IBlend* blend) {
      const float cx = r.L + 10.f, cy = r.T + 10.5f;
      if (frame == 1)
        ArtText(g, text.c_str(), 15.f, kTrackGlow, cx, cy, 17.f, blend, 3.f, 3);
      ArtText(g, text.c_str(), 15.f, COLOR_BLACK, cx, cy, 17.f, blend);
    };
    return art;
  }

  // 編集中のトラックの枠（20 x 20）: 2 コマ目に太さ 2 の黒い枠
  C700Art MakeTrackIndicatorArt()
  {
    C700Art art;
    art.w = art.h = 20.f;
    art.frames = 2;
    art.draw = [](IGraphics& g, const IRECT& r, int frame, const IBlend* blend) {
      if (frame == 1)
        g.DrawRect(COLOR_BLACK, IRECT(r.L + 1.f, r.T + 1.f, r.L + 19.f, r.T + 19.f), blend, 2.f);
    };
    return art;
  }

  // 実機の接続の表示（16 x 16）: 2 コマ目に IC の絵（右下に薄い影）
  C700Art MakeHardwareArt()
  {
    C700Art art;
    art.w = art.h = 16.f;
    art.frames = 2;
    art.draw = [](IGraphics& g, const IRECT& r, int frame, const IBlend* blend) {
      if (frame != 1)
        return;
      auto chip = [&](float x, float y, const IColor& c) {
        g.DrawRect(c, IRECT(x + 3.5f, y + 3.5f, x + 11.5f, y + 11.5f), blend, 1.f);
        for (int i = 0; i < 4; i++)
        {
          const float p = 4.5f + 2.f * i;
          g.DrawLine(c, x + p, y + 1.f, x + p, y + 3.f, blend, 1.f);     // 上の足
          g.DrawLine(c, x + p, y + 12.f, x + p, y + 14.f, blend, 1.f);   // 下の足
          g.DrawLine(c, x + 1.f, y + p, x + 3.f, y + p, blend, 1.f);     // 左の足
          g.DrawLine(c, x + 12.f, y + p, x + 14.f, y + p, blend, 1.f);   // 右の足
        }
      };
      chip(r.L + 1.f, r.T + 1.f, IColor(64, 0, 0, 0));
      chip(r.L, r.T, COLOR_BLACK);
    };
    return art;
  }

  // Velocity Curve の切り替え（80 x 12 のコマが 3 つ）: 16 x 12 の枠の中に、一定・曲線・直線の絵。
  // コマの番号の絵が選択中で、黄色く塗られて周りが光る
  C700Art MakeVelocityArt()
  {
    C700Art art;
    art.w = 80.f;
    art.h = 12.f;
    art.frames = 3;
    art.draw = [](IGraphics& g, const IRECT& r, int frame, const IBlend* blend) {
      const IRECT area(r.L, r.T, r.L + 80.f, r.T + 12.f);
      for (int i = 0; i < 3; i++)
      {
        const float x = r.L + 8.f + 24.f * i, y = r.T;
        const IRECT box(x, y, x + 16.f, y + 12.f);
        if (i == frame)
        {
          BoxGlow(g, box, 12.f, kVelocityGlow, 0.65f, area, blend);
          g.FillRect(IColor(176, kVelocityGlow.R, kVelocityGlow.G, kVelocityGlow.B), box, blend);
        }
        g.DrawRect(COLOR_BLACK, box.GetPadded(-0.5f), blend, 1.f);
        if (i == 0)
        {
          g.DrawLine(COLOR_BLACK, x + 1.f, y + 3.5f, x + 15.f, y + 3.5f, blend, 1.f);
        }
        else if (i == 1)
        {
          // (x+1, y+10.5) から (x+15, y+1) への 2 次曲線（制御点 (x+8, y+10.5)）を 3 次で描く
          const float x0 = x + 1.f, y0 = y + 10.5f, cx = x + 8.f, cy = y + 10.5f, x1 = x + 15.f, y1 = y + 1.f;
          g.PathClear();
          g.PathMoveTo(x0, y0);
          g.PathCubicBezierTo(x0 + (cx - x0) * 2.f / 3.f, y0 + (cy - y0) * 2.f / 3.f,
                              x1 + (cx - x1) * 2.f / 3.f, y1 + (cy - y1) * 2.f / 3.f, x1, y1);
          g.PathStroke(COLOR_BLACK, 1.f, IStrokeOptions(), blend);
        }
        else
        {
          g.DrawLine(COLOR_BLACK, x + 1.f, y + 11.f, x + 15.f, y + 1.f, blend, 1.f);
        }
      }
    };
    return art;
  }
} // namespace

void DrawArtTextAt(IGraphics& g, const char* fontID, float emScale, const char* str, float size, const IColor& color,
                   float x, float baseline, float maxW, const IBlend* blend, float shadowAlpha)
{
  if (!fontID || !str)
    return;
  NVGcontext* vg = VG(g);
  nvgSave(vg);
  nvgFontFace(vg, fontID);
  nvgFontSize(vg, size * emScale);
  nvgFontBlur(vg, 0.f);
  nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_BASELINE);
  const float width = nvgTextBounds(vg, 0.f, 0.f, str, nullptr, nullptr);
  nvgTranslate(vg, x, baseline);
  if (maxW > 0.f && width > maxW)
    nvgScale(vg, maxW / width, 1.f);
  if (shadowAlpha > 0.f)
  {
    nvgFontBlur(vg, 1.f);
    nvgFillColor(vg, ToNVG(COLOR_BLACK, blend, shadowAlpha));
    nvgText(vg, 0.f, 1.f, str, nullptr);
    nvgFontBlur(vg, 0.f);
  }
  nvgFillColor(vg, ToNVG(color, blend));
  nvgText(vg, 0.f, 0.f, str, nullptr);
  nvgRestore(vg);
}

void SetArtFont(const char* fontID, float emScale)
{
  sFontID = fontID ? fontID : "";
  sEmScale = emScale > 0.f ? emScale : 1.f;
}

C700Art MakeKnobArt() { return MakeRoundArt(32.f); }
C700Art MakeSliderThumbArt() { return MakeRoundArt(16.f); }

C700Art MakeCheckBoxArt()
{
  C700Art art;
  art.w = 8.f;
  art.h = 12.f;
  art.frames = 2;
  art.draw = [](IGraphics& g, const IRECT& r, int frame, const IBlend* blend) {
    const float x = r.L, y = r.T;
    g.DrawRect(COLOR_BLACK, IRECT(x + 0.5f, y + 2.5f, x + 7.5f, y + 9.5f), blend, 1.f);
    if (frame == 1)
    {
      g.DrawLine(COLOR_BLACK, x + 1.f, y + 3.f, x + 7.f, y + 9.f, blend, 1.f);
      g.DrawLine(COLOR_BLACK, x + 7.f, y + 3.f, x + 1.f, y + 9.f, blend, 1.f);
    }
  };
  return art;
}

C700Art MakeRockerArt()
{
  // 12 x 20 のコマが 3 つ。角の丸い枠の上半分と下半分に矢印。押されている側は青くする
  C700Art art;
  art.w = 12.f;
  art.h = 20.f;
  art.frames = 3;
  art.draw = [](IGraphics& g, const IRECT& r, int frame, const IBlend* blend) {
    const float x = r.L, y = r.T;
    const IRECT body(x + 0.5f, y + 0.5f, x + 10.5f, y + 18.5f);
    const float radius = 5.f;
    const IRECT upper(body.L, body.T, body.R, y + 9.f), lower(body.L, y + 9.f, body.R, body.B);
    const IColor blueTop(255, 0x22, 0x9c, 0xf5), blueBottom(255, 0x1e, 0x8b, 0xda);
    if (frame == 0)
      FillVGradient(g, upper, blueTop, blueBottom, blend, radius, radius, 0.f, 0.f);
    else
      FillVGradient(g, upper, Gray(0xf6), Gray(0xe3), blend, radius, radius, 0.f, 0.f);
    if (frame == 2)
      FillVGradient(g, lower, blueTop, blueBottom, blend, 0.f, 0.f, radius, radius);
    else
      FillVGradient(g, lower, Gray(0xe4), Gray(0xf1), blend, 0.f, 0.f, radius, radius);
    g.DrawRoundRect(Gray(0x55), body, radius, blend, 1.f);

    const IColor arrow(255, 0x2d, 0x2d, 0x2d), arrowOnBlue(255, 0x0c, 0x38, 0x58);
    g.FillTriangle(frame == 0 ? arrowOnBlue : arrow, x + 5.5f, y + 4.f, x + 7.5f, y + 7.f, x + 3.5f, y + 7.f, blend);
    g.FillTriangle(frame == 2 ? arrowOnBlue : arrow, x + 3.5f, y + 13.f, x + 7.5f, y + 13.f, x + 5.5f, y + 16.f, blend);
  };
  return art;
}

C700Art MakeArtForImage(const char* title, int frames)
{
  if (!title)
    return C700Art();
  struct Button { const char* title; const char* label; float w; };
  static const Button kButtons[] = {
    { "bt_load", "Load...", 40.f },
    { "bt_save", "Save Smpl...", 68.f },
    { "bt_save_xi", "Export...", 49.f },
    { "bt_unload", "Unload", 41.f },
    { "bt_calc", "Auto", 29.f },
    { "bt_copy", "Copy", 33.f },
  };
  for (const Button& b : kButtons)
    if (strcmp(title, b.title) == 0)
      return MakeTextButtonArt(b.label, b.w);
  if (strcmp(title, "bt_khaos") == 0)
    return MakeKhaosArt();
  if (strcmp(title, "bt_velocitysens") == 0 && frames == 3)
    return MakeVelocityArt();
  if (strcmp(title, "ind_track") == 0)
    return MakeTrackIndicatorArt();
  if (strcmp(title, "hwconn") == 0)
    return MakeHardwareArt();
  if (strncmp(title, "bank_", 5) == 0 && title[5] >= 'a' && title[5] <= 'd' && title[6] == 0)
    return MakeBankArt((char)(title[5] - 'a' + 'A'));
  if (strncmp(title, "track", 5) == 0)
  {
    const int number = atoi(title + 5);
    if (number >= 1 && number <= 16)
      return MakeTrackArt(number);
  }
  return C700Art();
}

} // namespace c700ui
