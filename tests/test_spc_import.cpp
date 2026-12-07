// Regression test for issue #28 "Error in VST when loading Bram Stoker's
// Dracula".
//
// The Psygnosis sound driver leaves DIR entries whose loop address points
// one block past the sample's END block (loop offset == sample size). This
// test builds a minimal .spc with such a sample plus a well-formed looping
// one, then runs the same import steps as C700GUI (SPCFile::Load, BRR decode
// through the loop, base-frequency estimation).

#include "SPCFile.h"
#include "RawBRRFile.h"
#include "brrcodec.h"
#include <cstdio>
#include <cstring>
#include <vector>

int estimatebasefreq(short *src, int length);

// Defined in GUIUtils.cpp (VSTGUI); not relevant to what is tested here.
void getFileNameParentPath(const char *path, char *out, int maxLen)
{
    strncpy(out, path, maxLen - 1);
    out[maxLen - 1] = 0;
}
void getFileNameDeletingPathExt(const char *path, char *out, int maxLen)
{
    strncpy(out, path, maxLen - 1);
    out[maxLen - 1] = 0;
}

// Same steps as C700GUI's BRR file import (loadProgramFromInst, no rate stored)
static int importRawBrr(const char *path)
{
    // header: loop point 18 = past the start of the last block; 2 blocks, END+LOOP on the last
    unsigned char raw[20] = { 18, 0, 0xB0, 0,0,0,0,0,0,0,0, 0xB3, 0,0,0,0,0,0,0,0 };
    FILE *fp = fopen(path, "wb");
    if (!fp) return 1;
    fwrite(raw, 1, sizeof(raw), fp);
    fclose(fp);

    RawBRRFile *file = new RawBRRFile(path, false);
    if (!file->Load()) { printf("[FAIL] RawBRRFile::Load() failed\n"); delete file; return 1; }
    InstParams inst = *file->GetLoadedInst();
    bool valid = !inst.isLoop() || inst.lp < inst.brrSize();
    printf("[%s] raw .brr: %d bytes, loop flag %d, loop point %d\n",
           valid ? "PASS" : "FAIL", inst.brrSize(), inst.isLoop(), inst.lp);
    fflush(stdout);
    if (inst.isLoop()) {
        short *buffer = new short[inst.brrSamples() * 2];
        brrdecode(inst.brrData(), buffer, inst.lp, 2);
        int length = (inst.brrSamples() - inst.brrLpSamples()) * 2;
        estimatebasefreq(buffer + inst.brrLpSamples(), length);
        delete[] buffer;
    }
    delete file;
    return valid ? 0 : 1;
}

static bool writeFixture(const char *path)
{
    std::vector<unsigned char> f(0x10200, 0);
    memcpy(&f[0], "SNES-SPC700 Sound File Data v0.30", 33);
    f[0x21] = 26; f[0x22] = 26; f[0x23] = 27; f[0x24] = 30;
    f[0x25] = 0x00; f[0x26] = 0x02;          // PC = $0200
    f[0x2B] = 0xEF;                          // SP
    unsigned char *ram = &f[0x100];
    ram[0x200] = 0x2F; ram[0x201] = 0xFE;    // $0200: bra $0200 (idle)
    // DIR at $0300
    // sample 0: start $0400, loop $0409 = one block past its only (END) block
    ram[0x300] = 0x00; ram[0x301] = 0x04; ram[0x302] = 0x09; ram[0x303] = 0x04;
    // sample 1: start $0500, 2 blocks, loop at the second block
    ram[0x304] = 0x00; ram[0x305] = 0x05; ram[0x306] = 0x09; ram[0x307] = 0x05;
    ram[0x400] = 0xB3;                       // END + LOOP
    ram[0x500] = 0xB0;
    ram[0x509] = 0xB3;                       // END + LOOP
    unsigned char *dsp = &f[0x10100];
    dsp[0x5D] = 0x03;                        // DIR = $0300
    dsp[0x6C] = 0xE0;                        // FLG: soft reset, mute, echo off

    FILE *fp = fopen(path, "wb");
    if (!fp) return false;
    bool ok = fwrite(&f[0], 1, f.size(), fp) == f.size();
    fclose(fp);
    return ok;
}

int main()
{
    const char *path = "loop_past_end.spc";
    if (!writeFixture(path)) { printf("cannot write fixture\n"); return 1; }

    SPCFile file(path, false);
    if (!file.Load()) { printf("[FAIL] Load() failed\n"); return 1; }

    int failures = 0;
    int imported = 0;
    for (int i = 0; i < 128; i++) {
        int size = 0;
        unsigned char *data = file.GetSampleIndex(i, &size);
        if (data == NULL) continue;
        int looppoint = file.GetLoopSizeIndex(i);
        bool valid = looppoint < 0 || (looppoint < size && looppoint % 9 == 0);
        printf("[%s] sample %d: %d bytes, loop offset %d\n", valid ? "PASS" : "FAIL", i, size, looppoint);
        fflush(stdout);
        if (!valid) failures++;
        imported++;

        // Same steps as C700GUI's SPC import
        if (looppoint >= 0) {
            short *buffer = new short[size / 9 * 16 * 2];
            brrdecode(data, buffer, looppoint, 2);
            int length = ((size - looppoint) * 2) / 9 * 16;
            estimatebasefreq(buffer + looppoint / 9 * 16, length);
            delete[] buffer;
        }
    }
    bool ok = imported == 2 && file.GetLoopSizeIndex(1) == 9;
    printf("[%s] imported %d samples (want 2), sample 1 loop offset %d (want 9)\n",
           ok ? "PASS" : "FAIL", imported, file.GetLoopSizeIndex(1));
    if (!ok) failures++;

    failures += importRawBrr("loop_past_end.brr");

    printf(failures ? "FAILED: %d\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
