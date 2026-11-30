//
//  ControlInstances.h
//  C700
//
//  GUI のコントロールを表で定義するための構造体（ControlInstacnesDefs.h、RecordingViewCntls.h）。
//  旧 GUI（VSTGUI）と iPlug2 版の GUI で共有する。CHoriTxtAlign は VSTGUI の定義を使う
//  （iPlug2 版では iplug/compat/vstgui.h が同じ値で定義する）。
//

#ifndef __C700__ControlInstances__
#define __C700__ControlInstances__

#include "vstgui.h"

typedef struct {
	unsigned int	kind_sig;
	unsigned int	kind;
	char			title[256];
	int				value;
	int				minimum;
	int				maximum;
	unsigned int	sig;
	int				id;
	unsigned int	command;
	int				x;
	int				y;
	int				w;
	int				h;
	char			fontname[256];
	int				fontsize;
	CHoriTxtAlign	fontalign;
	int				style;
	int				futureuse;
} ControlInstances;

#endif /* defined(__C700__ControlInstances__) */
