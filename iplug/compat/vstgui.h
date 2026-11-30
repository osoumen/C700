// iPlug2 版のビルド用。エンジンのソースの一部（AudioFile.cpp など）は MAC マクロのために
// vstgui.h を読み込んでいる。GUI なしのビルドでは VSTGUI を使わないので、代わりにこれを読ませる。
#pragma once
#include "../engine_prefix.h"

// ControlInstances.h（GUI のコントロールの表）が使う VSTGUI の文字揃えの定義。値は VSTGUI と同じ
enum CHoriTxtAlign
{
	kLeftText = 0,
	kCenterText,
	kRightText
};
