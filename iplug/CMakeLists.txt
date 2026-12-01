cmake_minimum_required(VERSION 3.14)
project(C700 VERSION 1.0.0)

# 先に iplug/setup.sh を実行して、サブモジュールと SDK へのリンクを用意しておく
set(IPLUG2_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps/iPlug2" CACHE PATH "iPlug2 root directory")
set(C700_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

# iPlug2 は既定でビルドのたびに ~/Library/Audio/Plug-Ins へコピーし、インストール済みの C700 を上書きしてしまう。
# 試作の間は無効にしておく（DAW で試すときだけ -DIPLUG_DEPLOY_PLUGINS=ON を付ける）
set(IPLUG_DEPLOY_PLUGINS OFF CACHE BOOL "Deploy built plugins to system directories")

include(${IPLUG2_DIR}/iPlug2.cmake)
find_package(iPlug2 REQUIRED)

# 旧版と共有するエンジンのソース（GUI と AU / VST2 のラッパーは含めない）
set(C700_ENGINE_SOURCES
  AudioFile.cpp
  C700DSP.cpp
  C700Driver.cpp
  C700Kernel.cpp
  C700Parameters.cpp
  C700Properties.cpp
  ChunkReader.cpp
  DataBuffer.cpp
  DspController.cpp
  DspRegFIFO.cpp
  DynamicVoiceAllocator.cpp
  EchoKernel.cpp
  FileAccess.cpp
  MemManager.cpp
  MidiDriverBase.cpp
  PlayerCodeReader.cpp
  PlayingFileGenerateBase.cpp
  PlistBRRFile.cpp
  RawBRRFile.cpp
  RegisterLogger.cpp
  SPCFile.cpp
  SmcFileGenerate.cpp
  SpcFileGenerate.cpp
  XIFile.cpp
  brrcodec.cpp
  czt.cpp
  commusb/ControlUSB.cpp
  commusb/SpcControlDevice.cpp
  snes_spc/SNES_SPC.cpp
  snes_spc/SNES_SPC_misc.cpp
  snes_spc/SNES_SPC_state.cpp
  snes_spc/SPC_DSP.cpp
  snes_spc/SPC_Filter.cpp
  snes_spc/dsp.cpp
  snes_spc/spc.cpp
)
if(APPLE)
  list(APPEND C700_ENGINE_SOURCES macOSUtils.mm)
endif()
list(TRANSFORM C700_ENGINE_SOURCES PREPEND "${C700_ROOT}/")

set(C700_PLUGIN_SOURCES
  ${CMAKE_CURRENT_SOURCE_DIR}/C700Plugin.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/C700Plugin.h
  ${CMAKE_CURRENT_SOURCE_DIR}/C700State.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/C700VST3.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/C700UI.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/C700UI.h
  ${CMAKE_CURRENT_SOURCE_DIR}/C700Controls.h
  ${CMAKE_CURRENT_SOURCE_DIR}/C700UIHost.h
  ${CMAKE_CURRENT_SOURCE_DIR}/C700FileOps.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/C700FileOps.h
)

# 旧ビルドのプレフィックスヘッダの代わり（MAC マクロ、標準ヘッダ、CoreFoundation）
set_source_files_properties(${C700_ENGINE_SOURCES} ${C700_PLUGIN_SOURCES} PROPERTIES
  COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/engine_prefix.h;-w")

# GUI の画像（旧 GUI と共有）。バンドルの Resources に入る
file(GLOB C700_GUI_IMAGES "${C700_ROOT}/graphics/*.png")

iplug_add_plugin(${PROJECT_NAME}
  SOURCES ${C700_PLUGIN_SOURCES} ${C700_ENGINE_SOURCES}
  RESOURCES ${C700_GUI_IMAGES}
  FORMATS AU VST2 VST3
  DEFINES SAMPLE_TYPE_FLOAT VST3_NUM_MIDI_IN_CHANS=16 VST3_NUM_CC_CHANS=16
)

foreach(_t C700-au C700-vst2 C700-vst3)
  if(TARGET ${_t})
    target_include_directories(${_t} PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}
      ${CMAKE_CURRENT_SOURCE_DIR}/compat
      ${C700_ROOT}
      ${C700_ROOT}/snes_spc
      ${C700_ROOT}/commusb)
    target_link_libraries(${_t} PRIVATE "-framework IOKit" "-framework AudioToolbox" "-framework CoreServices" "-framework Accelerate")
  endif()
endforeach()

# iPlug2 の VST2 ラッパーは aeffectx.h を SDK の最上位から探すが、vstsdk2.4 では pluginterfaces/vst2.x にある
if(TARGET C700-vst2)
  target_include_directories(C700-vst2 PRIVATE ${C700_ROOT}/vstsdk2.4/pluginterfaces/vst2.x)
endif()

# 旧 AU 版と同じく、AU 版のエンジンは AU=1 でコンパイルする（旧 ClassInfo の辞書を読むため）
if(TARGET C700-au)
  target_compile_definitions(C700-au PRIVATE AU=1)
endif()
