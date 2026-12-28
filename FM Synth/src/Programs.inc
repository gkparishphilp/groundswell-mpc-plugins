// Programs.inc - FM Synth's built-in programs. Included inside the FMSynth class.
//
// Each starts from the parameter defaults and changes what it needs:
//   o(op, ratio, level, velocity, A, D, S, R)   then optionally wave / fine / key scale through set()

struct Patch
{
    std::vector<float> v;
    Patch& o(int n, float ratio, float level, float vel, float a, float d, float s, float r)
    {
        const int b = pOp0 + (n - 1) * kOpSlots;
        v[(size_t)(b + oRatio)] = (float)ratioIndex(ratio);
        v[(size_t)(b + oLevel)] = level; v[(size_t)(b + oVel)] = vel;
        v[(size_t)(b + oA)] = a; v[(size_t)(b + oD)] = d; v[(size_t)(b + oS)] = s; v[(size_t)(b + oR)] = r;
        return *this;
    }
    Patch& set(int index, float x) { v[(size_t)index] = x; return *this; }
    Patch& opx(int n, int slot, float x) { return set(pOp0 + (n - 1) * kOpSlots + slot, x); }
    Patch& algo(int number, float feedback) { return set(pAlgo, (float)(number - 1)).set(pFeedback, feedback); }
    Patch& fx(float chorus, float delay, float reverb)
    {
        set(pChorus, chorus).set(pDelay, delay).set(pReverb, reverb);
        return set(pDlyTone, 60).set(pRevSize, 62).set(pRevTone, 55).set(pRevPre, 12);
    }
    Patch& unison(int choice, float cents, float width) { return set(pUnison, (float)choice).set(pDetune, cents).set(pWidth, width); }
    Patch& lfo(float hz) { return set(pL1Rate, lfoKnobForHz(hz)); }
    Patch& route(int slot, int src, int dst, float amount) { return set(pSrc1 + slot - 1, (float)src).set(pDst1 + slot - 1, (float)dst).set(pAmt1 + slot - 1, amount); }
    Patch& vib(float hz, float semitones, float fadeMs) { return lfo(hz).set(pL1Fade, fadeMs).route(1, sLfo1, dPitch, modPitchPercent(semitones)); }
};

void addPrograms()
{
    Patch base;
    for (int i = 0; i < kNumParams; ++i) base.v.push_back(param(i).def);
    auto add = [this](const char* name, const Patch& p) { addProgram(name, p.v); };
    Patch p;

    // ---- keys ----
    p = base; add("Init EP", p);

    p = base; p.algo(5, 0).fx(35, 0, 22);
    p.o(1, 1, 95, 35, 1, 3500, 0, 350).o(2, 1, 34, 70, 1, 1600, 10, 350);
    p.o(3, 1, 62, 45, 1, 2200, 0, 300).o(4, 14, 24, 90, 1, 180, 0, 150);
    p.opx(3, oFine, 4).opx(4, oKey, -40).lfo(2.64f).route(1, sLfo1, dLevel, 6.38f);
    p.set(pMaster, -4.5f); add("Tine Keys", p);

    p = base; p.algo(4, 12).fx(12, 0, 15).set(pDrive, 18);
    p.o(1, 1, 100, 45, 1, 1500, 15, 180).o(2, 2, 34, 85, 1, 700, 20, 180).o(3, 1, 34, 80, 1, 900, 25, 180).o(4, 5, 14, 90, 1, 90, 0, 90);
    p.lfo(5.69f).route(1, sLfo1, dLevel, 12.4f);
    p.set(pMaster, -6.0f); add("Reed Keys", p);

    p = base; p.algo(3, 30).set(pFilterType, kFiltHP).set(pCutoff, 120);
    p.o(1, 1, 100, 45, 1, 900, 0, 60).o(2, 3, 42, 70, 1, 500, 10, 60).o(3, 4, 30, 80, 1, 160, 0, 60).o(4, 7, 26, 90, 1, 60, 0, 60);
    p.opx(1, oWave, kPulse);
    p.set(pMaster, -7.0f); add("Snap Clav", p);

    p = base; p.algo(8, 6).fx(28, 0, 18).unison(0, 12, 30);
    p.o(1, 0.5f, 78, 0, 2, 1000, 100, 40).o(2, 1, 82, 0, 2, 1000, 100, 40).o(3, 3, 52, 0, 2, 1000, 100, 40).o(4, 4, 44, 30, 1, 180, 25, 40);
    p.vib(6.06f, 0.06f, 0);
    p.set(pMaster, -5.0f); add("Drawbars", p);

    p = base; p.algo(5, 0).fx(20, 0, 20);
    p.o(1, 1, 90, 20, 1, 700, 45, 120).o(2, 2, 48, 40, 1, 260, 30, 120).o(3, 0.5f, 72, 20, 1, 500, 40, 120).o(4, 3, 46, 50, 1, 120, 15, 120);
    p.set(pMaster, -6.0f); add("House Organ", p);

    // ---- mallets and bells ----
    p = base; p.algo(5, 0).fx(0, 0, 40);
    p.o(1, 1, 90, 40, 1, 5000, 0, 2500).o(2, 3.46f, 42, 60, 1, 3000, 0, 2000).o(3, 2, 55, 40, 1, 3500, 0, 2000).o(4, 7, 26, 80, 1, 1200, 0, 900);
    p.opx(3, oFine, 5);
    add("Glass Bell", p);

    p = base; p.algo(6, 0).fx(0, 0, 45);
    p.o(1, 1, 80, 40, 1, 8000, 0, 4000).o(2, 2.82f, 55, 40, 1, 5000, 0, 3000).o(3, 4.24f, 40, 50, 1, 2500, 0, 2000).o(4, 1.41f, 34, 60, 1, 4000, 0, 2000);
    p.set(pMaster, -4.0f); add("Tower Bell", p);

    p = base; p.algo(5, 0).fx(0, 12, 30);
    p.o(1, 4, 85, 40, 1, 1400, 0, 900).o(2, 14, 13, 70, 1, 120, 0, 120).o(3, 8, 36, 50, 1, 700, 0, 500).o(4, 11, 15, 80, 1, 60, 0, 60);
    p.set(pMaster, -3.5f); add("Music Box", p);

    p = base; p.algo(5, 0).fx(0, 0, 18);
    p.o(1, 1, 100, 50, 1, 650, 0, 250).o(2, 4, 34, 80, 1, 70, 0, 60).o(3, 4, 34, 60, 1, 180, 0, 120).o(4, 10, 24, 90, 1, 30, 0, 30);
    p.opx(1, oKey, 10);
    p.set(pMaster, -3.5f); add("Marimba", p);

    p = base; p.algo(5, 0).fx(0, 0, 25);
    p.o(1, 1, 95, 45, 1, 4000, 0, 900).o(2, 4, 20, 80, 1, 200, 0, 150).o(3, 4, 32, 50, 1, 1800, 0, 600).o(4, 10, 16, 90, 1, 50, 0, 50);
    p.lfo(5).route(1, sLfo1, dLevel, 29);
    p.set(pMaster, -6.2f); add("Vibes", p);

    // ---- basses ----
    p = base; p.algo(3, 22).set(pPlayMode, kMono);
    p.o(1, 1, 100, 25, 1, 2500, 60, 90).o(2, 1, 46, 55, 1, 420, 22, 90).o(3, 3, 26, 60, 1, 180, 0, 90).o(4, 2, 32, 75, 1, 90, 0, 60);
    p.set(pMaster, -4.0f); add("Solid Bass", p);

    p = base; p.algo(1, 35).set(pPlayMode, kLegato).set(pGlide, 70).set(pDrive, 20);
    p.o(1, 0.5f, 100, 20, 1, 2000, 85, 90).o(2, 0.5f, 50, 50, 1, 600, 35, 90).o(3, 1, 30, 50, 1, 350, 30, 90).o(4, 1, 38, 50, 1, 300, 40, 90);
    p.lfo(2.04f).set(pWheelFm, 100);
    p.set(pMaster, -9.0f); add("Growl Bass", p);

    p = base; p.algo(4, 0).set(pPlayMode, kMono);
    p.o(1, 1, 100, 15, 1, 1400, 0, 160).o(2, 1, 20, 40, 1, 500, 0, 160).o(3, 2, 34, 80, 1, 45, 0, 40).o(4, 5, 24, 80, 1, 25, 0, 25);
    p.set(pPitchAmt, 12).set(pPitchTime, 35).set(pDrive, 25);
    p.set(pMaster, -7.0f); add("Log Drum", p);

    p = base; p.algo(2, 45).set(pPlayMode, kMono).set(pGlide, 40).set(pCutoff, 420).set(pReso, 55).set(pFiltEnv, 55).set(pFD, 220).set(pDrive, 30);
    p.o(1, 1, 100, 20, 1, 1500, 70, 60).o(2, 1, 55, 40, 1, 300, 35, 60).o(3, 2, 30, 40, 1, 250, 20, 60).o(4, 1, 40, 40, 1, 400, 40, 60);
    p.opx(1, oWave, kHalf);
    p.set(pMaster, -9.0f); add("Acid FM", p);

    // ---- leads ----
    p = base; p.algo(2, 60).set(pPlayMode, kLegato).set(pGlide, 60).unison(1, 9, 45).fx(0, 28, 15).set(pDlyTime, 9);
    p.o(1, 1, 90, 15, 3, 1000, 100, 160).o(2, 1, 48, 40, 5, 900, 65, 160).o(3, 2, 26, 40, 2, 500, 40, 160).o(4, 1, 34, 40, 2, 900, 60, 160);
    p.vib(5.33f, 0.18f, 700);
    add("Saw Lead", p);

    p = base; p.algo(1, 0).set(pPlayMode, kLegato).set(pGlide, 90).fx(0, 25, 25);
    p.o(1, 2, 90, 15, 15, 1000, 100, 200).o(2, 2, 14, 40, 30, 900, 70, 200).o(3, 1, 0, 0, 1, 500, 0, 100).o(4, 1, 0, 0, 1, 500, 0, 100);
    p.vib(5, 0.22f, 500);
    p.set(pMaster, -8.0f); add("Whistle", p);

    p = base; p.algo(4, 70).fx(15, 0, 18);
    p.o(1, 1, 95, 30, 35, 1200, 88, 180).o(2, 1, 52, 45, 70, 700, 62, 200).o(3, 1, 22, 50, 50, 500, 40, 200).o(4, 1, 26, 60, 20, 300, 20, 200);
    p.set(pPitchAmt, -0.4f).set(pPitchTime, 90).vib(4.69f, 0.05f, 900);
    p.set(pMaster, -6.5f); add("Brass", p);

    p = base; p.algo(3, 65).fx(0, 0, 28);
    p.o(1, 1, 92, 20, 60, 900, 90, 150).o(2, 2, 24, 40, 80, 600, 70, 150).o(3, 1, 12, 20, 40, 400, 60, 100).o(4, 9, 12, 60, 10, 110, 25, 80);
    p.vib(4.4f, 0.12f, 800).route(2, sLfo1, dLevel, 5.26f);
    p.set(pMaster, -7.9f); add("Flute", p);

    // ---- pads and textures ----
    p = base; p.algo(5, 20).unison(1, 14, 90).fx(45, 0, 45);
    p.o(1, 1, 85, 15, 700, 4000, 85, 1800).o(2, 1, 32, 20, 1800, 5000, 55, 1800).o(3, 2, 48, 15, 1200, 4000, 70, 1800).o(4, 1, 34, 20, 2500, 5000, 50, 1800);
    p.lfo(0.158f).route(1, sLfo1, dFm, 30);
    p.set(pMaster, -4.5f); add("Glass Pad", p);

    p = base; p.algo(2, 72).unison(2, 16, 100).fx(40, 0, 40).set(pCutoff, 3200).set(pFiltEnv, 15).set(pFA, 1500).set(pFS, 70);
    p.o(1, 1, 80, 10, 350, 3000, 95, 900).o(2, 1, 44, 15, 600, 3000, 75, 900).o(3, 2, 20, 15, 900, 3000, 60, 900).o(4, 1, 26, 15, 500, 3000, 70, 900);
    add("Ensemble", p);

    p = base; p.algo(7, 40).unison(1, 20, 100).fx(20, 30, 60).set(pDlyTime, 13);
    p.o(1, 1, 75, 10, 2500, 8000, 80, 4000).o(2, 1.5f, 45, 10, 3500, 8000, 70, 4000).o(3, 4, 36, 10, 4000, 9000, 60, 4000).o(4, 3.46f, 40, 10, 5000, 9000, 60, 4000);
    p.lfo(0.0834f).route(1, sLfo1, dFm, 60).route(2, sLfo1, dLevel, 8.11f);
    p.set(pMaster, -5.7f); add("Deep Drift", p);

    p = base; p.algo(5, 25).unison(1, 10, 70).fx(0, 35, 25).set(pDlyTime, 9);
    p.o(1, 1, 90, 40, 1, 380, 0, 200).o(2, 2, 52, 70, 1, 180, 0, 150).o(3, 0.5f, 60, 30, 1, 300, 0, 200).o(4, 3, 44, 70, 1, 120, 0, 120);
    add("Pluck Stab", p);

    p = base; p.algo(1, 80).fx(0, 35, 40).set(pL1Shape, kLfoSteps).set(pL1Mode, kLfoSync).set(pL1Rate, lfoKnobForBeats(0.25f)).route(1, sLfo1, dFm, 90);
    p.o(1, 1, 80, 20, 5, 3000, 70, 900).o(2, 2.45f, 50, 30, 5, 3000, 60, 900).o(3, 5.19f, 30, 30, 5, 2000, 50, 900).o(4, 0.5f, 34, 30, 5, 2000, 50, 900);
    add("Circuit Talk", p);

    // ---- Shift ----
    p = base; p.algo(3, 25).set(pPlayMode, kMono).set(pDrive, 15);                               // a bass that says three vowels
    p.o(1, 1, 100, 20, 1, 1800, 45, 80).o(2, 1, 58, 35, 1, 600, 45, 80).o(3, 1, 22, 40, 1, 260, 10, 80).o(4, 1, 34, 50, 1, 260, 20, 60);
    p.set(pShiftBy, kShiftCycle).set(pShiftSteps, 3);
    p.set(pMaster, -6.0f); add("Vowel Bass", p);

    p = base; p.algo(5, 0).fx(10, 30, 28).set(pDlyTime, 9);                                    // five colours against the bar
    p.o(1, 1, 100, 30, 1, 1500, 0, 350).o(2, 1, 58, 35, 1, 1100, 0, 300).o(3, 2, 48, 30, 1, 1100, 0, 300).o(4, 1, 46, 45, 1, 700, 0, 200);
    p.set(pShiftBy, kShiftCycle).set(pShiftSteps, 5);
    p.set(pMaster, -3.0f); add("Five Colours", p);

    p = base; p.algo(4, 0).fx(25, 0, 25);                                                        // soft is round, hard is glass
    p.o(1, 1, 98, 40, 1, 4000, 0, 400).o(2, 1, 46, 40, 1, 2400, 10, 400).o(3, 1, 30, 45, 1, 1600, 0, 300).o(4, 3, 12, 80, 1, 200, 0, 150);
    p.set(pShiftBy, kShiftVelocity).set(pShiftSteps, 6);
    p.set(pMaster, -3.0f); add("Touch Keys", p);

    p = base; p.algo(2, 10).fx(0, 25, 35).set(pDlyTime, 9);                                    // every note throws for its colour
    p.o(1, 1, 98, 30, 1, 2000, 0, 600).o(2, 1, 54, 35, 1, 1400, 0, 500).o(3, 2, 26, 45, 1, 500, 0, 250).o(4, 3.46f, 18, 65, 1, 160, 0, 120);
    p.set(pShiftBy, kShiftRandom).set(pShiftSteps, 7);
    p.set(pMaster, -6.0f); add("Dice Mallet", p);
}
