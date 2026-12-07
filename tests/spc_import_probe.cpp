// Probe for issue #28 "Error in VST when loading Bram Stoker's Dracula".
//
// Replays what C700GUI does when an .spc file is dropped on the plugin:
// SPCFile::Load(), then for every sample: decode the BRR (twice through the
// loop) and estimate its base frequency. Prints progress after every step so
// a hang or crash shows exactly where it happens.

#include "SPCFile.h"
#include "brrcodec.h"
#include <cstdio>
#include <cstring>
#include <ctime>

int estimatebasefreq(short *src, int length);

// Defined in GUIUtils.cpp (VSTGUI); only used by DataBuffer's write path.
void getFileNameParentPath(const char *path, char *out, int maxLen)
{
    strncpy(out, path, maxLen - 1);
    out[maxLen - 1] = 0;
}

static double now() { return (double)clock() / CLOCKS_PER_SEC; }

int main(int argc, char **argv)
{
    int failures = 0;
    for (int f = 1; f < argc; f++) {
        const char *path = argv[f];
        printf("== %s\n", path);
        fflush(stdout);

        double t0 = now();
        SPCFile *file = new SPCFile(path, false);
        bool loaded = file->Load();
        printf("   Load() -> %d in %.2fs\n", loaded, now() - t0);
        fflush(stdout);
        if (!loaded) { delete file; continue; }

        int samples = 0;
        long long totalBytes = 0;
        for (int i = 0; i < 128; i++) {
            int size = 0;
            unsigned char *data = file->GetSampleIndex(i, &size);
            if (data == NULL) continue;
            int looppoint = file->GetLoopSizeIndex(i);
            printf("   sample %3d: %6d bytes, loop %6d ... ", i, size, looppoint);
            fflush(stdout);
            double ts = now();
            if (looppoint >= 0) {
                int nsamples = size / 9 * 16;
                short *buffer = new short[nsamples * 2];
                brrdecode(data, buffer, looppoint, 2);
                int length = ((size - looppoint) * 2) / 9 * 16;
                int pitch = estimatebasefreq(buffer + looppoint / 9 * 16, length);
                delete[] buffer;
                printf("pitch %d, ", pitch);
            }
            printf("%.3fs\n", now() - ts);
            fflush(stdout);
            samples++;
            totalBytes += size;
        }
        printf("   %d samples, %lld BRR bytes total (APU RAM holds %d), %.2fs\n",
               samples, totalBytes, 0x10000 - 0x600, now() - t0);
        if (totalBytes > 0x10000) {
            printf("   SUSPICIOUS: sample data larger than the whole APU RAM\n");
            failures++;
        }
        fflush(stdout);
        delete file;
    }
    return failures ? 1 : 0;
}
