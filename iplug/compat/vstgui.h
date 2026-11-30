// iPlug2 版のビルド用。エンジンのソースの一部（AudioFile.cpp など）は MAC マクロのために
// vstgui.h を読み込んでいる。GUI なしのビルドでは VSTGUI を使わないので、代わりにこれを読ませる。
#pragma once
#include "../engine_prefix.h"
