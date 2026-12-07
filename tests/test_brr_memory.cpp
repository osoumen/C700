// Regression test for issue #14 "Samples sometimes stop looping after I
// import a sample".
//
// C700Kernel::SetBRRData() hands every (re)imported sample to
// MemManager::WriteData() for the emulated APU RAM. This test imports into the
// same program repeatedly (re-import, preset/project reload) and then walks the
// APU RAM the way the S-DSP does, from the DIR entry to the END block.

#include "MemManager.h"
#include <cstdio>
#include <vector>

static std::vector<unsigned char> makeBrr(int blocks, bool loop)
{
    std::vector<unsigned char> d(blocks * 9, 0);
    for (int b = 0; b < blocks; b++) d[b * 9] = 0xb0;   // range 11, filter 0
    d[(blocks - 1) * 9] |= 1 | (loop ? 2 : 0);          // END (+ LOOP) flags
    return d;
}

// True when the sample the DSP would play for srcn has its END block exactly
// where the original data had it, with the expected LOOP flag.
static bool sampleIntact(C700DSP &dsp, int dirAddr, int srcn, int expectedSize, bool loop)
{
    int start = dsp.ram[dirAddr + srcn * 4] | (dsp.ram[dirAddr + srcn * 4 + 1] << 8);
    for (int off = 0; off < expectedSize; off += 9) {
        unsigned char h = dsp.ram[(start + off) & 0xffff];
        if (h & 1) return off == expectedSize - 9 && ((h & 2) != 0) == loop;
    }
    return false;
}

int main()
{
    MemManager mm;
    C700DSP dsp;
    int failures = 0;

    std::vector<unsigned char> a = makeBrr(1000, true);   // 9000 bytes
    std::vector<unsigned char> b = makeBrr(500, true);    // 4500 bytes

    mm.WriteData(1, b.data(), (int)b.size(), 0);
    mm.UpdateMem(&dsp);

    for (int i = 1; i <= 10; i++) {
        mm.WriteData(0, a.data(), (int)a.size(), 0);      // re-import into program 0
        mm.UpdateMem(&dsp);
        bool okA = sampleIntact(dsp, mm.GetDirAddr(), 0, (int)a.size(), true);
        bool okB = sampleIntact(dsp, mm.GetDirAddr(), 1, (int)b.size(), true);
        printf("[%s] import #%d into program 0: program 0 %s, program 1 %s\n",
               (okA && okB) ? "PASS" : "FAIL", i,
               okA ? "loops" : "BROKEN (END/LOOP block missing)",
               okB ? "loops" : "BROKEN (END/LOOP block missing)");
        if (!okA || !okB) failures++;
    }

    bool wrote = mm.WriteData(2, b.data(), (int)b.size(), 0);
    mm.UpdateMem(&dsp);
    bool okC = wrote && sampleIntact(dsp, mm.GetDirAddr(), 2, (int)b.size(), true);
    printf("[%s] new sample in program 2 after the re-imports: %s\n",
           okC ? "PASS" : "FAIL", okC ? "loops" : (wrote ? "BROKEN (truncated)" : "BROKEN (not written: RAM reported full)"));
    if (!okC) failures++;

    printf(failures ? "FAILED: %d\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
