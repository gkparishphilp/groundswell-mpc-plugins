// Programs.h - SID Synth's built-in programs. Included once, at the end of SIDSynth.cpp.
//
// SPDX-License-Identifier: MIT
//
// Each lists only what differs from the defaults. Volume is set by tests/sidtest.cpp's loudness table.

void SIDSynth::addPrograms()
{
    using namespace mpc::dsp;               // LFO shapes, modes and rates
    std::vector<float> base((size_t)numParams());
    for (int i = 0; i < numParams(); ++i) base[(size_t)i] = get(i);

    struct Route { int src, dst; float amount; };
    using Edits = std::initializer_list<std::pair<int, float>>;
    auto program = [&](const char* name, Edits edits, std::initializer_list<Route> routes = {})
    {
        std::vector<float> v = base;
        for (const auto& e : edits) v[(size_t)e.first] = e.second;
        int slot = 0;
        for (const Route& r : routes)
        {
            v[(size_t)(kSrc1 + slot)] = (float)r.src; v[(size_t)(kDst1 + slot)] = (float)r.dst; v[(size_t)(kAmt1 + slot++)] = r.amount;
        }
        addProgram(name, std::move(v));
    };
    enum { W1 = osc(0, oWave), PW1, L1, M1, S1, F1, FL1, PM1, W2, PW2, L2, M2, S2, F2, FL2, PM2, W3, PW3, L3, M3, S3, F3, FL3, PM3 };
    enum { Ring = 1, Sync = 2 };
    const auto table = [](const char* name) { for (int i = 0; i < kNumTables; ++i) if (std::string(kTables[i].name) == name) return (float)(i + 2); return 0.0f; };
    const auto frames = [](int n) { return (float)(n - 1); };
    const auto inTime = [](const char* name) { for (int i = 0; i < 11; ++i) if (std::string(kNoteSpeeds[i].name) == name) return (float)(kFrameSpeeds + i); return 0.0f; };
    const auto hertz = [](float hz) { return lfoKnobForHz(hz); };
    const auto beats = [](float b) { return lfoKnobForBeats(b); };
    const float vibrato = modPitchPercent(0.25f);

    program("Init", {{kVolume, -4}});

    // ----- leads
    program("Swirl Lead", {{kVolume, -4}, {W1, kPulse}, {PW1, 42}, {PM1, 75}, {W2, kPulse}, {PW2, 55}, {PM2, 75}, {F2, 9}, {L2, 65}, {kPwmRate, 0.45f},
        {kPlay, kMono}, {kGlide, 45}, {kLegato, 1}, {kCutoff, 4200}, {kReso, 25}, {kFiltEnv, 15}, {kFiltD, 500}, {kAmpS, 85}, {kAmpR, 220},
        {kL1Rate, hertz(5.8f)}, {kL1Mode, kLfoRetrig}, {kL1Fade, 500}, {kDelay, 18}, {kDlyFdbk, 35}},
        {{sLfo1, dPitch, vibrato}, {sWheel, dCutoff, 40}});
    program("Sync Scream", {{kVolume, 0}, {W1, kSaw}, {M1, Sync}, {S1, 7}, {W2, kPulse}, {PM2, 50}, {L2, 35}, {S2, -12}, {kPlay, kMono}, {kGlide, 60}, {kLegato, 1},
        {kCutoff, 7000}, {kReso, 30}, {kDrive, 45}, {kAmpS, 90}, {kAmpR, 180}, {kMAttack, 1}, {kMDecay, 900}, {kMSustain, 25},
        {kL1Rate, hertz(6.0f)}, {kL1Mode, kLfoRetrig}, {kL1Fade, 600}},
        {{sModEnv, dPitch1, 100}, {sWheel, dPitch1, 90}, {sLfo1, dPitch, vibrato}});
    program("Ring Lead", {{kVolume, 1}, {W1, kTri}, {M1, Ring}, {S1, 12}, {W3, kOff}, {S3, 7}, {W2, kPulse}, {PW2, 25}, {L2, 40}, {kPlay, kMono}, {kGlide, 30},
        {kCutoff, 9000}, {kAmpS, 80}, {kAmpR, 200}, {kL1Rate, hertz(5.5f)}, {kL1Fade, 400}, {kDelay, 15}},
        {{sLfo1, dPitch, vibrato}, {sWheel, dPitch3, 70}});
    program("Hollow Whistle", {{kVolume, 1}, {W1, kTriPulse}, {PW1, 40}, {PM1, 40}, {W2, kTri}, {S2, 12}, {L2, 45}, {kPlay, kMono}, {kGlide, 70}, {kLegato, 1},
        {kAmpA, 25}, {kAmpS, 90}, {kAmpR, 260}, {kCutoff, 5000}, {kL1Rate, hertz(5.2f)}, {kL1Mode, kLfoRetrig}, {kL1Fade, 300}, {kReverb, 22}},
        {{sLfo1, dPitch, modPitchPercent(0.35f)}});
    program("Clean Eighty-Five", {{kVolume, 1.5f}, {kChip, kNew}, {W1, kSawPulse}, {PW1, 48}, {PM1, 45}, {W2, kSaw}, {F2, -8}, {L2, 45}, {kPlay, kMono}, {kGlide, 35},
        {kCutoff, 2600}, {kReso, 55}, {kFiltEnv, 30}, {kFiltD, 420}, {kFiltS, 25}, {kAmpS, 85}, {kChorus, 25}}, {{sWheel, dCutoff, 40}});

    // ----- basses
    program("Filter Bass", {{kVolume, -3}, {W1, kPulse}, {PW1, 45}, {PM1, 45}, {W2, kSaw}, {F2, 7}, {L2, 60}, {kPwmRate, 0.35f}, {kPlay, kMono}, {kGlide, 0},
        {kCutoff, 260}, {kReso, 60}, {kDrive, 50}, {kFiltEnv, 52}, {kFiltD, 190}, {kKeyTrack, 40}, {kAmpS, 70}, {kAmpR, 80}},
        {{sVel, dCutoff, 18}, {sWheel, dCutoff, 40}});
    program("Kick Bass", {{kVolume, -1.5f}, {W1, kPulse}, {PW1, 40}, {PM1, 50}, {kPwmRate, 0.4f}, {kTable, table("Kick Bass")}, {kPlay, kMono}, {kCutoff, 1400}, {kReso, 35},
        {kFiltEnv, 30}, {kFiltD, 120}, {kDrive, 40}, {kAmpS, 75}, {kAmpR, 60}});
    program("Growler", {{kVolume, 0}, {W1, kSaw}, {W2, kPulse}, {PW2, 30}, {F2, -12}, {L2, 70}, {W3, kTri}, {S3, -12}, {FL3, 0}, {L3, 70}, {kPlay, kMono}, {kGlide, 40},
        {kLegato, 1}, {kCutoff, 420}, {kReso, 70}, {kDrive, 85}, {kKeyTrack, 40}, {kAmpS, 95}, {kAmpR, 100}, {kL1Shape, kLfoTriangle}, {kL1Mode, kLfoSync}, {kL1Rate, beats(1)}},
        {{sLfo1, dCutoff, 26}, {sWheel, dCutoff, 45}});
    program("Octave Runner", {{kVolume, -2}, {W1, kPulse}, {PW1, 30}, {PM1, 35}, {kTable, table("Octave")}, {kTableSpeed, frames(5)}, {kPlay, kMono}, {kCutoff, 900}, {kReso, 45},
        {kFiltEnv, 35}, {kFiltD, 260}, {kDrive, 35}, {kAmpS, 80}, {kAmpR, 70}});
    program("Triangle Sub", {{kVolume, 3}, {W1, kTri}, {L1, 100}, {FL1, 0}, {W2, kPulse}, {PW2, 50}, {L2, 22}, {kPlay, kMono}, {kGlide, 35}, {kLegato, 1}, {kCutoff, 380},
        {kReso, 15}, {kFiltEnv, 25}, {kFiltD, 150}, {kAmpS, 90}, {kAmpR, 90}}, {{sWheel, dLevel2, 70}});
    program("Metal Bass", {{kVolume, 1.5f}, {W1, kSaw}, {M1, Sync}, {S1, 12}, {W2, kTri}, {S2, 0}, {L2, 60}, {FL2, 0}, {kPlay, kMono}, {kCutoff, 1200}, {kReso, 50}, {kDrive, 55},
        {kFiltEnv, 30}, {kFiltD, 220}, {kMDecay, 260}, {kAmpS, 60}, {kAmpR, 80}}, {{sModEnv, dPitch1, 85}});

    // ----- trills
    program("Major Trill", {{kVolume, 2}, {W1, kPulse}, {PW1, 35}, {PM1, 60}, {kPwmRate, 0.7f}, {kTable, table("Major")}, {kCutoff, 7000}, {kAmpD, 900}, {kAmpS, 45}, {kAmpR, 250}, {kDelay, 20}});
    program("Minor Trill", {{kVolume, 2.5f}, {W1, kPulse}, {PW1, 25}, {PM1, 40}, {kTable, table("Minor Oct")}, {kTableSpeed, frames(2)}, {kCutoff, 3200}, {kReso, 40}, {kFiltEnv, 22}, {kFiltD, 700},
        {kAmpD, 900}, {kAmpS, 50}, {kAmpR, 250}, {kDelay, 25}});
    program("Hold A Chord", {{kVolume, -1.5f}, {W1, kPulse}, {PW1, 40}, {PM1, 70}, {W2, kSaw}, {L2, 40}, {F2, 6}, {kPlay, kTrill}, {kTrillOct, 2}, {kCutoff, 5200}, {kReso, 30}, {kAmpS, 80}, {kAmpR, 200},
        {kDelay, 22}, {kReverb, 12}}, {{sWheel, dCutoff, -40}});
    program("Seventh Heaven", {{kVolume, -2}, {kChip, kNew}, {W1, kTriSaw}, {W2, kPulse}, {PW2, 30}, {PM2, 50}, {L2, 35}, {kTableOsc, 2}, {kTable, table("Minor 7")}, {kTableSpeed, frames(2)}, {kSpread, 60},
        {kCutoff, 4500}, {kAmpA, 8}, {kAmpD, 1500}, {kAmpS, 40}, {kAmpR, 500}, {kReverb, 28}, {kDelay, 18}});

    // ----- keys and plucks
    program("Pulse Keys", {{kVolume, -4}, {W1, kPulse}, {PW1, 35}, {PM1, 30}, {W2, kTri}, {S2, 12}, {L2, 40}, {kSpread, 40}, {kCutoff, 1800}, {kReso, 25}, {kFiltEnv, 32}, {kFiltD, 350},
        {kAmpD, 1100}, {kAmpS, 35}, {kAmpR, 260}, {kChorus, 25}}, {{sVel, dCutoff, 18}});
    program("Tape Harpsichord", {{kVolume, 1.5f}, {W1, kPulse}, {PW1, 14}, {W2, kSaw}, {S2, 12}, {L2, 45}, {kCutoff, 9000}, {kFiltMode, kHigh}, {kKeyTrack, 100}, {FL1, 0}, {kAmpD, 700}, {kAmpS, 0},
        {kAmpR, 180}, {kSpread, 35}, {kTable, table("Noise Tick")}, {kReverb, 15}});
    program("Ring Bells", {{kVolume, -1.5f}, {W1, kTri}, {M1, Ring}, {S1, 24}, {S3, 17}, {F3, 20}, {W2, kTri}, {L2, 45}, {kCutoff, 12000}, {kKeyTrack, 0}, {kAmpD, 2600}, {kAmpS, 0}, {kAmpR, 1500},
        {kSpread, 70}, {kReverb, 35}, {kDelay, 15}});
    program("Glass Pluck", {{kVolume, -1}, {kChip, kNew}, {W1, kSawPulse}, {PW1, 60}, {W2, kTriPulse}, {PW2, 35}, {S2, 12}, {L2, 55}, {kCutoff, 700}, {kReso, 55}, {kFiltEnv, 60}, {kFiltD, 160},
        {kAmpD, 600}, {kAmpS, 0}, {kAmpR, 400}, {kSpread, 60}, {kDelay, 28}, {kReverb, 20}}, {{sVel, dCutoff, 20}, {sRandom, dCutoff, 6}});

    // ----- pads
    program("Slow Swirl Pad", {{kVolume, -7.5f}, {W1, kPulse}, {PW1, 45}, {PM1, 80}, {W2, kPulse}, {PW2, 55}, {PM2, 80}, {F2, 8}, {W3, kPulse}, {PM3, 80}, {F3, -8}, {L1, 60}, {L2, 60}, {L3, 60},
        {kPwmRate, 0.16f}, {kSpread, 80}, {kCutoff, 1600}, {kReso, 25}, {kAmpA, 600}, {kAmpS, 90}, {kAmpR, 1600}, {kL2Shape, kLfoTriangle}, {kL2Rate, hertz(0.1f)}, {kReverb, 30}},
        {{sLfo2, dCutoff, 16}, {sWheel, dCutoff, 40}});
    program("One-Chip Choir", {{kVolume, -1.5f}, {kPlay, kOneChip}, {W1, kSaw}, {W2, kPulse}, {PM2, 60}, {F2, 10}, {L2, 60}, {kFiltMode, kBand}, {kCutoff, 900}, {kReso, 55}, {kKeyTrack, 20},
        {kAmpA, 250}, {kAmpS, 90}, {kAmpR, 700}, {kL2Shape, kLfoSine}, {kL2Rate, hertz(0.2f)}, {kChorus, 40}, {kReverb, 30}}, {{sLfo2, dCutoff, 22}, {sWheel, dCutoff, 45}});
    program("Cold Strings", {{kVolume, -4}, {kChip, kNew}, {W1, kSaw}, {W2, kSaw}, {F2, 12}, {L2, 70}, {W3, kTriSaw}, {S3, 12}, {L3, 35}, {kSpread, 90}, {kCutoff, 3800}, {kReso, 10}, {kAmpA, 220},
        {kAmpS, 90}, {kAmpR, 800}, {kChorus, 45}, {kChType, 1}, {kReverb, 22}, {kL1Rate, hertz(5.0f)}, {kL1Fade, 900}}, {{sLfo1, dPitch, modPitchPercent(0.08f)}});
    program("Broken Transmission", {{kVolume, 4.5f}, {W1, kAllThree}, {PW1, 30}, {PM1, 60}, {M1, Ring}, {S3, -5}, {W2, kNoise}, {S2, 24}, {L2, 16}, {kPwmRate, 0.09f}, {kSpread, 80}, {kFiltMode, kBand}, {kCutoff, 1500},
        {kReso, 70}, {kDrive, 60}, {kAmpA, 900}, {kAmpS, 90}, {kAmpR, 2000}, {kL2Shape, kLfoSteps}, {kL2Rate, hertz(3.0f)}, {kReverb, 40}, {kDelay, 25}},
        {{sLfo2, dCutoff, 24}, {sRandom, dPitch3, 45}});

    // ----- sequences and stepped things
    program("Frame Stepper", {{kVolume, -2}, {W1, kPulse}, {PM1, 90}, {kPwmRate, 1.4f}, {W2, kSaw}, {S2, -12}, {L2, 50}, {kStepped, 1}, {kPlay, kMono}, {kGlide, 160}, {kCutoff, 700}, {kReso, 70}, {kDrive, 50},
        {kFiltEnv, 48}, {kFiltD, 450}, {kAmpS, 85}, {kAmpR, 150}, {kDelay, 15}});
    program("Bar Sweep Stab", {{kVolume, -3}, {W1, kSaw}, {W2, kPulse}, {PM2, 40}, {F2, 7}, {L2, 60}, {kSpread, 50}, {kCutoff, 900}, {kReso, 60}, {kDrive, 40}, {kAmpD, 260}, {kAmpS, 25}, {kAmpR, 120},
        {kL1Shape, kLfoSawUp}, {kL1Mode, kLfoSync}, {kL1Rate, beats(8)}, {kDelay, 28}}, {{sLfo1, dCutoff, 45}});
    program("My Table: Riff", {{kVolume, -1}, {W1, kPulse}, {PW1, 35}, {PM1, 40}, {kTable, 1}, {kTableSpeed, inTime("1/16")}, {kMySteps, 8}, {kMyLoop, 1},
        {kStepNote + 1, 12}, {kStepNote + 2, 7}, {kStepNote + 3, 10}, {kStepNote + 4, 0}, {kStepNote + 5, 15}, {kStepNote + 6, 12}, {kStepNote + 7, 7},
        {kStepWave + 1, kSaw}, {kStepWave + 5, kSaw}, {kPlay, kMono}, {kCutoff, 2400}, {kReso, 45}, {kFiltEnv, 15}, {kAmpS, 80}, {kAmpR, 150}, {kDelay, 25}});

    // ----- drums and effects, played from the keys
    program("Table Kick", {{kVolume, 6}, {W1, kTri}, {L1, 100}, {FL1, 0}, {kTable, table("Kick")}, {kAmpA, 1}, {kAmpD, 260}, {kAmpS, 0}, {kAmpR, 200}, {kVelLevel, 60}});
    program("Table Snare", {{kVolume, 6}, {W1, kPulse}, {L1, 100}, {kTable, table("Snare")}, {kAmpA, 1}, {kAmpD, 240}, {kAmpS, 0}, {kAmpR, 200}, {kCutoff, 9000}, {kKeyTrack, 0}, {kVelLevel, 60}});
    program("Table Hat", {{kVolume, 6}, {W1, kNoise}, {L1, 100}, {kTable, table("Hat")}, {kAmpA, 1}, {kAmpD, 70}, {kAmpS, 0}, {kAmpR, 60}, {kFiltMode, kHigh}, {kCutoff, 5000}, {kKeyTrack, 0}, {kChip, kNew}, {kVelLevel, 70}});
    program("Laser", {{kVolume, 3.5f}, {W1, kPulse}, {PW1, 30}, {kTable, table("Zap Down")}, {kAmpA, 1}, {kAmpD, 320}, {kAmpS, 0}, {kAmpR, 250}, {kCutoff, 9000}, {kDelay, 25}});
    program("Engine Room", {{kVolume, 2}, {W1, kNoise}, {S1, -24}, {L1, 70}, {W2, kSawPulse}, {S2, -24}, {PM2, 90}, {kPwmRate, 7.0f}, {W3, kTri}, {S3, -36}, {L3, 60}, {kPlay, kMono}, {kGlide, 400},
        {kCutoff, 500}, {kReso, 60}, {kDrive, 80}, {kAmpA, 200}, {kAmpS, 100}, {kAmpR, 900}, {kL1Rate, hertz(0.3f)}, {kL1Shape, kLfoSmooth}},
        {{sLfo1, dCutoff, 25}, {sWheel, dPitch, 100}});

    // ----- since 1.1: in time with the song
    program("Sixteenth Trill", {{kVolume, -2.5f}, {W1, kPulse}, {PW1, 40}, {PM1, 65}, {W2, kSaw}, {L2, 40}, {F2, 7}, {kPlay, kTrill}, {kTrillSpeed, inTime("1/16")}, {kTrillOct, 2}, {kCutoff, 2600}, {kReso, 50},
        {kDrive, 35}, {kAmpS, 85}, {kAmpR, 200}, {kL1Mode, kLfoSync}, {kL1Rate, beats(16)}, {kDelay, 25}, {kDlyFdbk, 45}}, {{sLfo1, dCutoff, 35}, {sWheel, dCutoff, 30}});
    program("Eighth Bounce Bass", {{kVolume, -2.5f}, {W1, kPulse}, {PW1, 35}, {PM1, 45}, {W2, kSaw}, {F2, -7}, {L2, 45}, {kTableOsc, 1}, {kTable, table("Octave")}, {kTableSpeed, inTime("1/8")}, {kPlay, kMono}, {kCutoff, 700},
        {kReso, 50}, {kDrive, 45}, {kFiltEnv, 30}, {kFiltD, 300}, {kAmpS, 85}, {kAmpR, 70}}, {{sWheel, dCutoff, 40}});
}
