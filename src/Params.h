#pragma once
// Shared model. Frequencies Hz, times in seconds, signed controls in -1..+1.
namespace rm {
struct Params {
    float loHz=4, hiHz=55, side=0, mix=.32f, lpf=1600, touch=0, level=0; // level in dB
    bool hi=true;
    int wave=0; // 0 sine, 1 square, 2 triangle, 3 saw
    float altSide=.6f, altOct=1; // relative side -2..2, relative cutoff log2 (±log2(100))
    bool altToggle=false; // Patch setting only. Live hold/latch stays in AltSwitch.
    int mode=0, lastMode=3; // off 0 run 1 pick 2 alt 3
    bool down=false, sync=false, touchRate=false;
    float seconds=4, beats=8, width=2; // .1..50, beats .25 .5 1 2 4 8 16, 1..3
    float altInMs=140.f, altOutMs=200.f, touchMemory=0.f; // 5..4000 ms, memory 0..1
    bool altReverse=false; // RUN and PICK only
    bool touchLPF=true, touchFreq=false, touchSide=false;
    float waveCurve=0, waveSym=.5f, waveFold=0; // Shared by the four carriers in one patch.
    bool operator==(const Params&) const = default;
};
struct Play {
    bool bypass=false, alt=false;
    float pedal=0, bpm=120, reference=.25f; // 0..1, 20..320, peak at hardest pluck .001..1
    int recall=0; // changed for PC loads, reinitialise PICK & smooth tone transition
    bool alignDry=false; // Per AU instance, outside the shared preset bank.
};
struct Meter {
    float lpf=1600, side=0, glide=0, pedal=0, strength=0;
    float direction=1.f, memory=0.f, freq=0.f;
};
}
