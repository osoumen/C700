// 旧 GUI の部品の画像（graphics/*.png）を、コードで描く絵に置き換える（Retina などの高解像度の画面でも鮮明にするため）。
// 絵は旧 GUI の画像と同じく、同じ大きさのコマが縦に並んだものとして扱い、コマの番号（0 から）を指定して描く。
// 置き換えていない画像（背景、ヘルプなど）は、画像をそのまま描く絵にする（C700Art::FromBitmap）。
#pragma once

#include "IGraphics.h"

#include <functional>

namespace c700ui
{
using namespace iplug;
using namespace iplug::igraphics;

struct C700Art
{
  float w = 0.f, h = 0.f;   // 1 コマの大きさ（旧 GUI の画像の 1 コマと同じ）
  int frames = 0;           // コマ数
  std::function<void(IGraphics& g, const IRECT& r, int frame, const IBlend* blend)> draw;

  bool IsValid() const { return frames > 0 && (bool)draw; }
  int N() const { return frames; }

  // r に frame 番目のコマを描く（範囲外の番号は端のコマにする）
  void Draw(IGraphics& g, const IRECT& r, int frame, const IBlend* blend) const
  {
    if (!IsValid())
      return;
    draw(g, r, frame < 0 ? 0 : (frame >= frames ? frames - 1 : frame), blend);
  }

  static C700Art FromBitmap(const IBitmap& bitmap)
  {
    C700Art art;
    if (!bitmap.IsValid())
      return art;
    art.w = (float)bitmap.FW();
    art.h = (float)bitmap.FH();
    art.frames = bitmap.N();
    art.draw = [bitmap](IGraphics& g, const IRECT& r, int frame, const IBlend* blend) { g.DrawBitmap(bitmap, r, frame + 1, blend); };
    return art;
  }
};

// 絵の文字に使うフォント（ラベルのフォント、Arial Bold）。emScale は C700UI の文字の大きさの補正（gFontScale）
void SetArtFont(const char* fontID, float emScale);

C700Art MakeKnobArt();          // knobBack.png: ノブの背景
C700Art MakeSliderThumbArt();   // sliderThumb.png: スライダーのつまみ
C700Art MakeCheckBoxArt();      // bt_check.png: チェックボックス（オフ・オン）
C700Art MakeRockerArt();        // rocker_sw.png: 上下の矢印（上が押された・押されていない・下が押された）

// 文字を (x, baseline) から左揃えで描く（背景の「C700」のロゴ用）。fontID のフォントの大きさの補正 emScale を掛ける。
// maxW より幅が広ければ横に縮める。shadowAlpha > 0 なら、1 ピクセル下にぼかした黒い影を付ける
void DrawArtTextAt(IGraphics& g, const char* fontID, float emScale, const char* str, float size, const IColor& color,
                   float x, float baseline, float maxW, const IBlend* blend, float shadowAlpha = 0.f);

// 表の画像名（ControlInstances の title）の代わりの絵。置き換えていない画像なら IsValid() でない絵を返す
C700Art MakeArtForImage(const char* title, int frames);

} // namespace c700ui
