// Regression test for issue #21 "note keeps playing after letting go of it".
//
// Drives the real MidiDriverBase + DynamicVoiceAllocator with the same event
// flow the plugin uses (note-offs immediate, note-ons delayed by the note-off
// interval) and records which DSP voices are keyed on, the way C700Driver does.

#include "MidiDriverBase.h"
#include <cstdio>

class TestDriver : public MidiDriverBase {
public:
    unsigned keyedOn;   // bit per DSP voice that is currently sounding
    TestDriver() : MidiDriverBase(8), keyedOn(0) {}

protected:
    // Same voice bookkeeping as C700Driver: note-off keys the voice off,
    // a stolen voice is keyed off, the delayed note-on keys the voice on.
    void handleNoteOff(const MIDIEvt *, int vo) { keyedOn &= ~(1u << vo); }
    bool handleNoteOnFirst(uint8_t vo, uint8_t, uint8_t, uint8_t, bool, int killedMidiCh) {
        if (killedMidiCh >= 0) keyedOn &= ~(1u << vo);
        return true;
    }
    bool handleNoteOnDelayed(uint8_t vo, uint8_t, uint8_t, uint8_t, bool isLegato) {
        if (!isLegato) keyedOn |= 1u << vo;
        return !isLegato;
    }
    void handleAfterTouchPoly(int, int, int) {}
    void handleProgramChange(int, int) {}
    void handleAfterTouchChannel(int, int) {}
    void handlePitchBend(int, sint16_t) {}
    void handleAllSoundOff(int) { keyedOn = 0; }
    void handleModWheelChange(int, int) {}
    void handleDamperChange(int, bool) {}
    void handleVolumeChange(int, int) {}
    void handleExpressionChange(int, int) {}
    void handlePanpotChange(int, int) {}
    void handlePortamentOnChange(int, bool) {}
    void handlePortaTimeChange(int, int, float) {}
    void handlePortamentStartNoteChange(int, int) {}
    int getKeyOnPriority(int, int) { return 64; }
    int getReleasePriority(int, int) { return 0; }
    bool isMonoMode(int, int) { return false; }
    bool isPatchLoaded(int, int) { return true; }
    float getPortamentFreq() { return 1000.0f; }
};

static void send(TestDriver &d, MidiDriverBase::EvtType type, int note)
{
    MidiDriverBase::MIDIEvt e = MidiDriverBase::MIDIEvt();
    e.type = type;
    e.ch = 0;
    e.data1 = note;
    e.data2 = 100;
    e.uniqueID = note;          // the hosts pass note + ch*256
    e.toWaitCycles = 0;
    d.EnqueueMidiEvent(&e);
}

static void run(TestDriver &d, int cycles)
{
    for (int i = 0; i < cycles; i++) d.ProcessMidiEvents();
}

static int countBits(unsigned v) { int n = 0; while (v) { n += v & 1; v >>= 1; } return n; }

int main()
{
    int failures = 0;
    const int keyOnDelay = 64;

    // --- 1. A note shorter than the key-on delay leaves a stale id behind ---
    {
        TestDriver d;
        d.SetNoteOffIntervalCycles(keyOnDelay);
        // Play and release an 8-note chord so every slot has been used once.
        for (int n = 40; n < 48; n++) { send(d, MidiDriverBase::NOTE_ON, n); run(d, 100); }
        for (int n = 40; n < 48; n++) { send(d, MidiDriverBase::NOTE_OFF, n); run(d, 100); }
        // A very short note (released before its delayed key-on fires).
        send(d, MidiDriverBase::NOTE_ON, 60); run(d, 10);
        send(d, MidiDriverBase::NOTE_OFF, 60); run(d, 100);
        // The same key again, held normally and then released.
        send(d, MidiDriverBase::NOTE_ON, 60); run(d, 100);
        bool sounded = d.keyedOn != 0;
        send(d, MidiDriverBase::NOTE_OFF, 60); run(d, 100);

        bool ok = sounded && d.keyedOn == 0;
        printf("[%s] short note then re-trigger: note sounded=%d, voices still keyed on after note-off=0x%02x\n",
               ok ? "PASS" : "FAIL", sounded, d.keyedOn);
        if (!ok) failures++;
    }

    // --- 2. All Sound Off must not corrupt the per-channel note counter ---
    {
        TestDriver d;
        d.SetNoteOffIntervalCycles(keyOnDelay);
        send(d, MidiDriverBase::NOTE_ON, 60); run(d, 100);
        d.AllSoundOff(0);
        int count = d.GetNoteOnNotes(0);
        // Consequence check: CC55 channel limit of 1 must still be enforced.
        d.changeChLimit(0, 1);
        send(d, MidiDriverBase::NOTE_ON, 60); run(d, 100);
        send(d, MidiDriverBase::NOTE_ON, 62); run(d, 100);
        int sounding = countBits(d.keyedOn);
        bool ok = count == 0 && sounding == 1;
        printf("[%s] All Sound Off: note counter=%d (want 0), voices with channel limit 1=%d (want 1)\n",
               ok ? "PASS" : "FAIL", count, sounding);
        if (!ok) failures++;
    }

    printf(failures ? "FAILED: %d\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
