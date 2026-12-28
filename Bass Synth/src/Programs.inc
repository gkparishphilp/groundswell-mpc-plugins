// Programs.inc - Bass Synth's built-in programs. Included inside the BassSynth class.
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
    const float warm = Dirt::kWarm, fuzz = Dirt::kFuzz, fold = Dirt::kFold, bits = Dirt::kBits;
    const float ladder = AcidFilter::kLadder, clean = AcidFilter::kClean;
    const auto beats = [](float b) { return lfoKnobForBeats(b); };

    // Acid
    add("Init Acid", {});
    add("Silver Box", {{pCutoff, 260}, {pReso, 78}, {pEnvMod, 55}, {pDecay, 320}, {pAccent, 75}, {pDrive, 0}, {pSubLevel, 0}, {pSplit, 20}, {pAS, 30}, {pTopLevel, 80}});
    add("Square Acid", {{pShape, 100}, {pCutoff, 240}, {pReso, 80}, {pEnvMod, 52}, {pDecay, 260}, {pAccent, 80}, {pDrive, 18}, {pSubLevel, 55}});
    add("Screamer", {{pCutoff, 420}, {pReso, 90}, {pEnvMod, 58}, {pDecay, 550}, {pAccent, 90}, {pBuild, 80}, {pDrive, 48}, {pDriveType, fuzz}, {pAccDrive, 30}, {pTone, 85}, {pTopLevel, 62}, {pSplit, 130}, {pDelay, 18}});
    add("Climbing Acid", {{pCutoff, 200}, {pReso, 82}, {pEnvMod, 40}, {pDecay, 220}, {pAccent, 100}, {pBuild, 95}, {pDrive, 30}, {pDelay, 22}, {pDlyFdbk, 50}});
    add("Folded Acid", {{pCutoff, 300}, {pReso, 60}, {pEnvMod, 50}, {pDrive, 38}, {pDriveType, fold}, {pTopLevel, 56}, {pTone, 80}, {pSplit, 120}});
    // Sub and 808
    add("Deep Sub", {{pTopLevel, 0}, {pSubLevel, 78}, {pWarmth, 15}, {pSS, 100}, {pSA, 6}, {pSR, 80}});
    add("Warm Sub", {{pTopLevel, 50}, {pCutoff, 220}, {pReso, 5}, {pEnvMod, 20}, {pDrive, 10}, {pFilter, ladder}, {pSubLevel, 74}, {pWarmth, 55}, {pSS, 95}, {pSR, 90}, {pAR, 60}});
    add("Long 808", {{pTopLevel, 0}, {pSubLevel, 80}, {pWarmth, 45}, {pPunch, 24}, {pPunchTime, 60}, {pSA, 1}, {pSD, 3500}, {pSS, 0}, {pSR, 500}, {pSlide, 120}});
    add("Dirty 808", {{pTopLevel, 48}, {pShape, 0}, {pCutoff, 500}, {pReso, 10}, {pEnvMod, 35}, {pDecay, 180}, {pFilter, ladder}, {pDrive, 55}, {pDriveType, fuzz}, {pTone, 55}, {pSplit, 150}, {pAS, 0}, {pAD, 1400}, {pAR, 250},
                      {pSubLevel, 76}, {pWarmth, 70}, {pPunch, 24}, {pPunchTime, 45}, {pSA, 1}, {pSD, 2600}, {pSS, 0}, {pSR, 400}, {pSlide, 120}});
    add("House Organ", {{pTopLevel, 45}, {pTopOct, 1}, {pShape, 100}, {pFilter, clean}, {pCutoff, 700}, {pReso, 5}, {pEnvMod, 25}, {pDecay, 120}, {pDrive, 8}, {pAD, 350}, {pAS, 25}, {pAR, 40},
                        {pSubWave, 1}, {pSubLevel, 78}, {pWarmth, 60}, {pPunch, 7}, {pPunchTime, 15}, {pSD, 450}, {pSS, 45}});
    // Fingers, plucks and analogue
    add("Round Pluck", {{pFilter, ladder}, {pCutoff, 180}, {pReso, 15}, {pEnvMod, 48}, {pDecay, 230}, {pDrive, 15}, {pAccent, 35}, {pAD, 900}, {pAS, 15}, {pAR, 60}, {pVelCut, 40}, {pSD, 900}, {pSS, 35}, {pTopLevel, 70}});
    add("Model Bass", {{pFilter, ladder}, {pShape, 25}, {pFat, 60}, {pDetune, 7}, {pCutoff, 210}, {pReso, 28}, {pEnvMod, 42}, {pDecay, 500}, {pDrive, 28}, {pAccent, 40}, {pAS, 65}, {pAR, 50}, {pSubLevel, 55}});
    add("Funk Squelch", {{pFilter, ladder}, {pShape, 70}, {pWidth, 30}, {pCutoff, 190}, {pReso, 62}, {pEnvMod, 60}, {pDecay, 170}, {pFiltA, 25}, {pDrive, 22}, {pVelCut, 35}, {pAS, 40}, {pAR, 40}, {pTopLevel, 70}});
    add("Rubber Band", {{pShape, 100}, {pWidth, 22}, {pFilter, clean}, {pCutoff, 260}, {pReso, 45}, {pEnvMod, 45}, {pDecay, 200}, {pDrive, 20}, {pAD, 700}, {pAS, 20}, {pAR, 50}, {pSlide, 90}, {pTopLevel, 70}});
    // Reese, wobble and dirt
    add("Reese", {{pFat, 100}, {pDetune, 16}, {pFilter, ladder}, {pCutoff, 600}, {pReso, 12}, {pEnvMod, 8}, {pDecay, 900}, {pDrive, 30}, {pAccent, 20}, {pAS, 90}, {pAR, 120}, {pSS, 100}, {pSR, 120}, {pSplit, 110}, {pChorus, 25}, {pSlide, 110}});
    add("Wide Reese", {{pFat, 100}, {pDetune, 28}, {pFilter, ladder}, {pCutoff, 900}, {pReso, 20}, {pEnvMod, 0}, {pDrive, 45}, {pAccent, 20}, {pAS, 100}, {pAR, 150}, {pSS, 100}, {pSR, 150}, {pSplit, 140}, {pChorus, 60}, {pL1Mode, kLfoSync}, {pL1Rate, beats(4)}, {pSrc1, sLfo1}, {pDst1, dCutoff}, {pAmt1, 22}, {pSlide, 150}});
    add("Wobble", {{pFat, 70}, {pDetune, 14}, {pFilter, ladder}, {pCutoff, 420}, {pReso, 40}, {pEnvMod, 0}, {pDrive, 50}, {pAccent, 25}, {pAS, 100}, {pAR, 60}, {pSS, 100}, {pSplit, 120}, {pL1Mode, kLfoSync}, {pL1Rate, beats(0.5f)}, {pSrc1, sLfo1}, {pDst1, dCutoff}, {pAmt1, 55}, {pTopLevel, 70}});
    add("Triplet Growl", {{pShape, 60}, {pWidth, 35}, {pCutoff, 380}, {pReso, 60}, {pEnvMod, 0}, {pDrive, 55}, {pDriveType, fold}, {pAS, 100}, {pAR, 60}, {pSS, 100}, {pSplit, 130}, {pL1Mode, kLfoSync}, {pL1Rate, beats(0.3333333f)}, {pL1Shape, kLfoTriangle}, {pSrc1, sLfo1}, {pDst1, dCutoff}, {pAmt1, 50}, {pTopLevel, 58}, {pTone, 80}});
    add("Fuzz Bass", {{pFilter, clean}, {pCutoff, 900}, {pReso, 10}, {pEnvMod, 25}, {pDecay, 350}, {pDrive, 70}, {pDriveType, fuzz}, {pTone, 60}, {pSplit, 140}, {pTopLevel, 60}, {pAS, 80}, {pAR, 40}, {pSubLevel, 75}});
    add("Crushed", {{pShape, 100}, {pFilter, clean}, {pCutoff, 1200}, {pReso, 25}, {pEnvMod, 35}, {pDecay, 180}, {pDrive, 72}, {pDriveType, bits}, {pTopLevel, 58}, {pSplit, 120}, {pAS, 60}, {pSubWave, 1}});
    add("Rolling Offbeat", {{pFilter, ladder}, {pShape, 0}, {pFat, 35}, {pDetune, 8}, {pCutoff, 240}, {pReso, 30}, {pEnvMod, 52}, {pDecay, 110}, {pDrive, 25}, {pDriveType, warm}, {pAD, 260}, {pAS, 0}, {pAR, 25}, {pSD, 300}, {pSS, 0}, {pSR, 30}, {pPunch, 12}, {pPunchTime, 20}, {pSubLevel, 78}});
    // Modulated (1.1): what the slots are for
    const auto route = [](int slot, int src, int dst, float amount)
    {
        return std::vector<Change>{{pSrc1 + slot - 1, (float)src}, {pDst1 + slot - 1, (float)dst}, {pAmt1 + slot - 1, amount}};
    };
    auto addMod = [&](const char* name, std::vector<Change> c, std::initializer_list<std::vector<Change>> routes)
    {
        for (const auto& r : routes) c.insert(c.end(), r.begin(), r.end());
        std::vector<float> v;
        for (int k = 0; k < kNumParams; ++k) v.push_back(param(k).def);
        for (const Change& x : c) v[(size_t)x.first] = x.second;
        addProgram(name, v);
    };
    const float triangle = kLfoTriangle, sawDown = kLfoSawDown, square = kLfoSquare, random = kLfoSteps;
    // Accents throw an echo; the plain notes stay dry.
    addMod("Echo Throws", {{pCutoff, 250}, {pReso, 80}, {pEnvMod, 50}, {pDecay, 260}, {pAccent, 85}, {pDrive, 30}, {pDlyFdbk, 62}},
           {route(1, sAccent, dDelay, 85), route(2, sAccent, dReverb, 30)});
    // Every note a little different: its decay, its shape, and a slow drift underneath.
    addMod("Living Acid", {{pCutoff, 260}, {pReso, 78}, {pEnvMod, 48}, {pDecay, 280}, {pAccent, 75}, {pDrive, 28}, {pShape, 40}, {pL2Mode, kLfoSync}, {pL2Rate, beats(8)}},
           {route(1, sRandom, dDecay, 45), route(2, sRandom, dShape, 45), route(3, sLfo2, dCutoff, 22), route(4, sLfo2, dReso, 12)});
    // The mod wheel speeds the wobble up in steps, always in time.
    addMod("Wheel Wobble", {{pFat, 80}, {pDetune, 15}, {pFilter, ladder}, {pCutoff, 380}, {pReso, 45}, {pEnvMod, 0}, {pDrive, 50}, {pAccent, 25}, {pAS, 100}, {pAR, 60}, {pSS, 100},
                            {pSplit, 120}, {pTopLevel, 68}, {pL1Mode, kLfoSync}, {pL1Rate, beats(1)}, {pWheelCut, 0}, {pL2Mode, kLfoSync}, {pL2Rate, beats(4)}},
           {route(1, sWheel, dLfo1Rate, 40), route(2, sLfo1, dDrive, 25), route(3, sLfo2, dDetune, 30), route(4, sLfo1, dCutoff, 58)});
    // Two LFOs at different speeds make vowels out of Cutoff and Resonance.
    addMod("Talk Box", {{pShape, 80}, {pWidth, 35}, {pCutoff, 480}, {pReso, 68}, {pEnvMod, 0}, {pDrive, 45}, {pDriveType, fold}, {pAccent, 20}, {pAS, 100}, {pAR, 60}, {pSS, 100}, {pSplit, 140},
                        {pTopLevel, 60}, {pTone, 85}, {pL1Mode, kLfoSync}, {pL1Rate, beats(0.75f)}, {pL1Shape, triangle}, {pL2Mode, kLfoSync}, {pL2Rate, beats(2)}, {pL2Shape, kLfoSine}},
           {route(1, sLfo2, dCutoff, 28), route(2, sLfo1, dReso, -30), route(3, sLfo2, dWidth, 35), route(4, sLfo1, dCutoff, 40)});
    // Ducks on every beat, as if the kick were pushing it down.
    addMod("Pumping Reese", {{pFat, 100}, {pDetune, 20}, {pFilter, ladder}, {pCutoff, 850}, {pReso, 15}, {pEnvMod, 0}, {pDrive, 35}, {pAccent, 15}, {pAS, 100}, {pAR, 150}, {pSS, 100}, {pSR, 150},
                             {pSplit, 120}, {pTopLevel, 42}, {pSubLevel, 38}, {pChorus, 40}, {pSlide, 120}, {pL1Mode, kLfoSync}, {pL1Rate, beats(1)}, {pL1Shape, sawDown}, {pL2Mode, kLfoSync}, {pL2Rate, beats(8)}},
           {route(1, sLfo1, dTopLevel, -40), route(2, sLfo1, dSubLevel, -36), route(3, sLfo2, dCutoff, 20)});
    // A slow pulse-width sweep over a held sub.
    addMod("Moving Pulse", {{pShape, 100}, {pWidth, 45}, {pFat, 45}, {pDetune, 9}, {pFilter, ladder}, {pCutoff, 420}, {pReso, 18}, {pEnvMod, 32}, {pDecay, 600}, {pDrive, 18}, {pAccent, 30}, {pAS, 80},
                            {pAR, 90}, {pSS, 95}, {pChorus, 20}, {pL1Rate, lfoKnobForHz(0.363f)}},
           {route(1, sLfo1, dWidth, 40), route(2, sVelocity, dEnvMod, 35), route(3, sWheel, dDrive, 60)});
    // A square LFO chops the top in sixteenths while the sub holds.
    addMod("Trance Gate", {{pFat, 90}, {pDetune, 14}, {pFilter, ladder}, {pCutoff, 700}, {pReso, 25}, {pEnvMod, 10}, {pDrive, 35}, {pAccent, 20}, {pAS, 100}, {pAR, 40}, {pSS, 100}, {pSplit, 130},
                           {pTopLevel, 40}, {pL1Mode, kLfoSync}, {pL1Rate, beats(0.25f)}, {pL1Shape, square}, {pL2Mode, kLfoSync}, {pL2Rate, beats(8)}, {pDelay, 12}},
           {route(1, sLfo1, dTopLevel, 40), route(2, sLfo2, dCutoff, 30)});
    // Stepped random cutoff in time with the song, more of it the harder you play.
    addMod("Robot Steps", {{pShape, 100}, {pWidth, 40}, {pCutoff, 420}, {pReso, 74}, {pEnvMod, 0}, {pDrive, 40}, {pDriveType, bits}, {pAccent, 30}, {pAS, 100}, {pAR, 40}, {pSS, 100}, {pSplit, 130},
                           {pTopLevel, 60}, {pL1Mode, kLfoSync}, {pL1Rate, beats(0.25f)}, {pL1Shape, random}, {pL2Mode, kLfoSync}, {pL2Rate, beats(0.5f)}, {pL2Shape, random}},
           {route(1, sLfo2, dShape, -60), route(2, sLfo1, dReso, 20), route(3, sBuild, dDrive, 40), route(4, sLfo1, dCutoff, 40)});
}
