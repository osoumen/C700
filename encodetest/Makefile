# encodetest: BRR エンコーダ（brrcodec）のテスト。AIFF を読み込み、高域強調と BRR エンコードをして .spc に書き出す
#   make
#   build/encodetest test/sine.aif
# AIFF の読み込みに使う libMiniAiff.a には arm64 版が無いので、x86_64 でビルドする（Apple Silicon では Rosetta で動く）

ROOT     := ..
BUILD    := build
CXX      ?= clang++
ARCH     := -arch x86_64
CXXFLAGS := $(ARCH) -O1 -w -Wno-c++11-narrowing -I$(ROOT) -I.
LDFLAGS  := $(ARCH) -L. -lMiniAiff -framework CoreServices -framework AudioToolbox

SRCS := enccodetest.cpp $(ROOT)/brrcodec.cpp

$(BUILD)/encodetest: $(SRCS) MiniAiff.h $(ROOT)/brrcodec.h
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ $(SRCS) $(LDFLAGS)

clean:
	rm -rf $(BUILD)

.PHONY: clean
