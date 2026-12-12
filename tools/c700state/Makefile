# c700state: C700 の保存データを比較用テキストに書き出すツール
# 使い方は README.md を参照

ROOT    := ../..
BUILD   := build
CXX     ?= clang++
CXXFLAGS := -DPATH_LEN_MAX=1024 -std=c++17 -O1 -Wall -Wno-unknown-pragmas -Wno-missing-declarations -I$(ROOT) -I$(ROOT)/vstsdk2.4
LDFLAGS := -framework CoreFoundation -framework AudioToolbox

SRCS := c700state.cpp $(ROOT)/C700Properties.cpp $(ROOT)/C700Parameters.cpp

$(BUILD)/c700state: $(SRCS) $(ROOT)/C700Properties.h $(ROOT)/C700Parameters.h $(ROOT)/C700defines.h
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ $(SRCS) $(LDFLAGS)

clean:
	rm -f $(BUILD)/c700state

.PHONY: clean
