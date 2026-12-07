// Minimal stand-in for C700DSP used by the MemManager test: only the 64KB
// APU RAM that MemManager writes samples and the DIR table into.
#pragma once
#include <cstring>
#include "C700defines.h"

class C700DSP {
public:
    unsigned char ram[0x10000];
    C700DSP() { memset(ram, 0, sizeof(ram)); }
    void WriteRam(int addr, const unsigned char *data, int size)
    {
        for (int i = 0; i < size; i++) ram[(addr + i) & 0xffff] = data[i];
    }
    void WriteRam(int addr, unsigned char data) { ram[addr & 0xffff] = data; }
};
