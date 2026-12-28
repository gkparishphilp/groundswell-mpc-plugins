// Programs.inc - Chromatic Sample Player's built-in programs. Included inside the ChromaticSamplePlayer class.
// Each lists only what differs from the parameter defaults (program 1).

void addPrograms()
{
    using Change = std::pair<int, float>;
    auto add = [this](const char* name, std::initializer_list<Change> changes)
    {
        std::vector<float> v;
        for (int i = 0; i < kNumParams; ++i) v.push_back(param(i).def);
        for (const Change& c : changes) v[(size_t)c.first] = c.second;
        addProgram(name, v);
    };
    // Positions of the starter sounds in Content/Sounds
    enum { TineKeys = 1, Vibes, Marimba, Kalimba, Nylon, MusicBox, Organ, Strings, Choir, Brass, Cello, MinorStab };
    const auto hz = [](float rate) { return lfoKnobForHz(rate); };
    const auto beats = [](float b) { return lfoKnobForBeats(b); };
    const float autoLoop = kLoopAuto, setLoop = kLoopSet;

    add("Init", {});
    // Straight from the recordings
    add("Tine Keys", {{pVelCut, 35}, {pCutoff, 9000}, {pChorus, 25}, {pReverb, 14}, {pAR, 220}});
    add("Harbour Vibes", {{pSound, Vibes}, {pAR, 900}, {pReverb, 22}, {pSrc1, sLfo1}, {pDst1, dLevel}, {pAmt1, 22}, {pL1Rate, hz(5)}});
    add("Marimba", {{pSound, Marimba}, {pTrigger, 1}, {pVelCut, 30}, {pReverb, 14}, {pSpread, 25}});
    add("Kalimba", {{pSound, Kalimba}, {pTrigger, 1}, {pReverb, 22}, {pDelay, 14}, {pSpread, 30}});
    add("Nylon", {{pSound, Nylon}, {pAR, 180}, {pVelStart, 8}, {pVelCut, 25}, {pReverb, 14}});
    add("Music Box", {{pSound, MusicBox}, {pTrigger, 1}, {pDrift, 6}, {pReverb, 28}, {pRevSize, 60}});
    add("Drawbar Organ", {{pSound, Organ}, {pLoop, autoLoop}, {pMaster, -6}, {pVelocity, 0}, {pAR, 40}, {pChorus, 45}, {pReverb, 12}, {pDrive, 8}});
    add("String Machine", {{pSound, Strings}, {pLoop, autoLoop}, {pAA, 90}, {pAR, 700}, {pChorus, 45}, {pReverb, 24}, {pCutoff, 9000}, {pLoopFade, 60}});
    add("Breath Choir", {{pSound, Choir}, {pLoop, autoLoop}, {pAA, 140}, {pAR, 900}, {pChorus, 30}, {pReverb, 38}, {pRevSize, 70}, {pLoopFade, 60}});
    add("Soft Brass", {{pSound, Brass}, {pLoop, autoLoop}, {pAR, 260}, {pVelCut, 40}, {pCutoff, 7000}, {pReverb, 18}});
    add("Solo Cello", {{pSound, Cello}, {pLoop, autoLoop}, {pMaster, 3}, {pVoices, kLegatoMode}, {pGlide, 90}, {pAA, 30}, {pAR, 280}, {pReverb, 24}, {pLoopFade, 60}});
    add("Minor Stab", {{pSound, MinorStab}, {pTrigger, 1}, {pDelay, 20}, {pReverb, 14}});
    // What a sampler does to them
    add("Lo-Fi Keys", {{pLoFi, 52}, {pCutoff, 3200}, {pReso, 8}, {pDrift, 14}, {pDrive, 12}, {pAR, 200}, {pSrc1, sLfo1}, {pDst1, dPitch}, {pAmt1, modPitchPercent(0.096f)}, {pL1Rate, hz(0.2f)}});
    add("Reverse Vibes", {{pSound, Vibes}, {pReverse, 1}, {pStart, 0}, {pEnd, 45}, {pAR, 300}, {pReverb, 40}, {pRevSize, 70}, {pDelay, 20}});
    add("Frozen Tines", {{pLoop, setLoop}, {pLoopStart, 12}, {pLoopEnd, 30}, {pLoopFade, 100}, {pAA, 500}, {pAR, 1800}, {pChorus, 50}, {pReverb, 45}, {pRevSize, 75}, {pCutoff, 5000}, {pSpread, 40}});
    add("Dark Choir Pad", {{pSound, Choir}, {pLoop, autoLoop}, {pLoopFade, 80}, {pTune, -12}, {pFilter, kLadder}, {pCutoff, 700}, {pReso, 15}, {pEnvAmt, 30}, {pFA, 1500}, {pFS, 60}, {pFD, 3000}, {pFR, 1500},
                           {pAA, 600}, {pAR, 2200}, {pChorus, 40}, {pReverb, 45}, {pRevSize, 75}});
    add("Swell Strings", {{pSound, Strings}, {pLoop, autoLoop}, {pLoopFade, 60}, {pFilter, kLadder}, {pCutoff, 450}, {pEnvAmt, 60}, {pFA, 900}, {pFD, 4000}, {pFS, 70}, {pFR, 1200}, {pAA, 250}, {pAR, 1200}, {pReverb, 30}});
    add("Acid Organ", {{pSound, Organ}, {pLoop, autoLoop}, {pVoices, kMonoMode}, {pGlide, 45}, {pFilter, kAcid}, {pCutoff, 260}, {pReso, 78}, {pDrive, 35}, {pEnvAmt, 60}, {pFD, 240}, {pVelCut, 40}, {pAR, 60}, {pTune, -12}, {pDelay, 14}});
    add("Growl Cello", {{pSound, Cello}, {pLoop, autoLoop}, {pVoices, kMonoMode}, {pGlide, 60}, {pFilter, kGrowl}, {pCutoff, 380}, {pReso, 55}, {pDrive, 40}, {pTune, -12}, {pEnvAmt, 35}, {pFD, 500}, {pFS, 40},
                        {pSrc1, sLfo1}, {pDst1, dCutoff}, {pAmt1, 28}, {pL1Mode, kLfoSync}, {pL1Rate, beats(0.6666667f)}, {pAR, 120}});
    add("Pluck Bass", {{pSound, Nylon}, {pVoices, kMonoMode}, {pTune, -12}, {pFilter, kLadder}, {pCutoff, 500}, {pReso, 20}, {pEnvAmt, 45}, {pFD, 260}, {pDrive, 30}, {pAR, 70}, {pVelCut, 30}});
    add("Stab Machine", {{pSound, MinorStab}, {pFilter, kLadder}, {pCutoff, 600}, {pReso, 30}, {pEnvAmt, 55}, {pFD, 300}, {pLoFi, 30}, {pTrigger, 1}, {pDelay, 32}, {pDlyFdbk, 50}, {pReverb, 18}});
    add("Gated Choir", {{pSound, Choir}, {pMaster, -6}, {pLoop, autoLoop}, {pLoopFade, 60}, {pAR, 400}, {pSrc1, sLfo1}, {pDst1, dLevel}, {pAmt1, 100}, {pL1Mode, kLfoSync}, {pL1Rate, beats(0.25f)}, {pL1Shape, kLfoSquare}, {pReverb, 25}, {pDelay, 18},
                        {pSrc2, sLfo2}, {pDst2, dCutoff}, {pAmt2, 35}, {pL2Mode, kLfoSync}, {pL2Rate, beats(4)}, {pCutoff, 2500}});
    add("Scattered Box", {{pSound, MusicBox}, {pSrc1, sRandom}, {pDst1, dPan}, {pAmt1, 80}, {pSrc2, sRandom}, {pDst2, dDelay}, {pAmt2, 60}, {pSrc3, sVelocity}, {pDst3, dReverb}, {pAmt3, 40}, {pTrigger, 1}, {pDrift, 12}, {pDelay, 15}, {pDlyFdbk, 60}});
}
