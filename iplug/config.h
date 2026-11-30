// C700 の iPlug2 版の設定。
// 互換性のため、プラグインの識別子は旧版と同じにする（AU: aumu / C700 / VeMa、VST2: 'C700'）。
#pragma once

#define PLUG_NAME "C700"
#define PLUG_MFR "VeMa"
#define PLUG_VERSION_HEX 0x00010000
#define PLUG_VERSION_STR "1.0.0"
#define PLUG_UNIQUE_ID 'C700'
#define PLUG_MFR_ID 'VeMa'
#define PLUG_URL_STR "https://github.com/osoumen/C700"
#define PLUG_EMAIL_STR ""
#define PLUG_COPYRIGHT_STR "Copyright osoumen"
#define PLUG_CLASS_NAME C700Plugin

#define BUNDLE_NAME "C700"
#define BUNDLE_MFR "osoumen"
#define BUNDLE_DOMAIN "com"

#define PLUG_CHANNEL_IO "0-2"
#define SHARED_RESOURCES_SUBPATH "C700"

#define PLUG_LATENCY 0
#define PLUG_TYPE 1
#define PLUG_DOES_MIDI_IN 1
#define PLUG_DOES_MIDI_OUT 0
#define PLUG_DOES_MPE 0
#define PLUG_DOES_STATE_CHUNKS 1
#define PLUG_HAS_UI 0
#define PLUG_WIDTH 1
#define PLUG_HEIGHT 1
#define PLUG_FPS 60
#define PLUG_SHARED_RESOURCES 0
#define PLUG_HOST_RESIZE 0

#define AUV2_ENTRY C700Plugin_Entry
#define AUV2_ENTRY_STR "C700Plugin_Entry"
#define AUV2_FACTORY C700Plugin_Factory
#define AUV2_VIEW_CLASS C700Plugin_View
#define AUV2_VIEW_CLASS_STR "C700Plugin_View"

#define VST3_SUBCATEGORY "Instrument|Synth"

#define APP_NUM_CHANNELS 2
#define APP_N_VECTOR_WAIT 0
#define APP_MULT 1
#define APP_COPY_AUV3 0
#define APP_SIGNAL_VECTOR_SIZE 64
