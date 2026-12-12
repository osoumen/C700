// C700 の iPlug2 版の GUI の組み立て（C700UI.cpp）
#pragma once

#include "IPlug_include_in_plug_hdr.h"

#if IPLUG_EDITOR
#include "IGraphics.h"
#include "C700UIHost.h"

void C700BuildUI(iplug::igraphics::IGraphics* g, C700UIHost* host);
#endif
