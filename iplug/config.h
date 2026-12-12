// C700 の iPlug2 版の設定。
// 互換性のため、プラグインの識別子は旧版と同じにする（AU: aumu / C700 / VeMa、VST2: 'C700'）。
#pragma once

#define PLUG_NAME "C700"
#define PLUG_MFR "osoumen"
#define PLUG_VERSION_HEX 0x00030000
#define PLUG_VERSION_STR "3.0.0"
#define PLUG_UNIQUE_ID 'C700'
#define PLUG_MFR_ID 'VeMa'
#define PLUG_URL_STR "https://github.com/osoumen/C700"
#define PLUG_EMAIL_STR ""
#define PLUG_COPYRIGHT_STR "Copyright osoumen"
#define PLUG_CLASS_NAME C700Plugin

// iPlug2 は macOS で BUNDLE_DOMAIN.BUNDLE_MFR.<形式>.BUNDLE_NAME のバンドル ID で自分のバンドルを探し、
// 画像などのリソースを読む。resources/*-Info.plist の CFBundleIdentifier（旧版と同じ
// com.picopicose.{audiounit,vst,vst3}.C700）と一致させること。一致しないと画像が読めない
#define BUNDLE_NAME "C700"
#define BUNDLE_MFR "picopicose"
#define BUNDLE_DOMAIN "com"

// 入力はサイドチェーン専用（複数インスタンスの連携の実験。子の出力を親のサイドチェーンにつなぐと、
// ホストは子を先に処理する。C700Link.h）。VST3 では入力バスを aux にする（patches/iPlug2-vst3-instrument-sidechain.patch）
#define PLUG_CHANNEL_IO "2-2"
#define SHARED_RESOURCES_SUBPATH "C700"

#define PLUG_LATENCY 0
#define PLUG_TYPE 1
#define PLUG_DOES_MIDI_IN 1
#define PLUG_DOES_MIDI_OUT 0
#define PLUG_DOES_MPE 0
#define PLUG_DOES_STATE_CHUNKS 1
#define PLUG_HAS_UI 1
// 旧 GUI と同じ大きさ（背景画像 graphics/AUBackground.png の大きさ）
#define PLUG_WIDTH 536
#define PLUG_HEIGHT 406
#define PLUG_FPS 60
#define PLUG_SHARED_RESOURCES 0
#define PLUG_HOST_RESIZE 0

#define AUV2_ENTRY C700Plugin_Entry
#define AUV2_ENTRY_STR "C700Plugin_Entry"
#define AUV2_FACTORY C700Plugin_Factory
#define AUV2_VIEW_CLASS C700Plugin_View
#define AUV2_VIEW_CLASS_STR "C700Plugin_View"

#define VST3_SUBCATEGORY "Instrument|Synth"

// VST3 のクラス ID は、旧 VST2 版から決まる値にする。Cubase などは、この ID の VST3 を
// 同じプラグインの VST2 版の置き換えとして扱い、VST2 で保存したプロジェクトを VST3 で開く。
// Steinberg の VST2 ラッパーと同じ規則: "VST" + 'T'（プロセッサ）または 'E'（コントローラ）の16進6桁、
// VST2 の Unique ID（'C700'）の16進8桁、旧 VST2 版のエフェクト名（getEffectName の "C700VST"）を
// 小文字にした先頭9バイトの16進18桁（足りない分は 00）。一度リリースしたら変えないこと。
#define VST3_PROCESSOR_UID 0x56535443, 0x37303063, 0x37303076, 0x73740000
#define VST3_CONTROLLER_UID 0x56534543, 0x37303063, 0x37303076, 0x73740000

#define APP_NUM_CHANNELS 2
#define APP_N_VECTOR_WAIT 0
#define APP_MULT 1
#define APP_COPY_AUV3 0
#define APP_SIGNAL_VECTOR_SIZE 64
