// Generated from bank.txt by tools/bank.py. Do not edit: change bank.txt and run it again.
// Included inside addPrograms(). Each program starts from the parameters' defaults; a number is a parameter's index.
{
    const auto bank = [this](const char* name, std::initializer_list<std::pair<int, float>> changes)
    {
        std::vector<float> v;
        for (int i = 0; i < numParams(); ++i) v.push_back(param(i).def);
        for (const auto& c : changes) v[(size_t)c.first] = c.second;
        addProgram(name, std::move(v));
    };
    bank("Drum Smasher", {{0, 0.f}, {2, 70.f}, {4, 15.f}, {5, 1.f}, {6, 15.f}, {7, 50.f}, {9, 55.f}});
    bank("DRUM Glue Fuzz", {{0, 0.f}, {1, 5.f}, {2, 40.f}, {5, 1.f}, {6, 20.f}, {7, 35.f}, {9, 45.f}, {11, -4.f}, {16, 1.f}});
    bank("DRUM Crushed Room", {{0, 0.f}, {1, 6.f}, {2, 60.f}, {6, 45.f}, {7, 70.f}, {9, 50.f}, {11, -4.f}});
    bank("DRUM Snare Hair", {{0, -0.f}, {1, 3.f}, {2, 45.f}, {4, 25.f}, {5, 1.f}, {6, 10.f}, {7, 15.f}, {9, 40.f}, {10, 180.f}});
    bank("DRUM Paper Cones", {{0, 1.7f}, {1, 2.f}, {2, 40.f}, {4, 10.f}, {6, 35.f}, {7, 20.f}, {9, 80.f}, {10, 90.f}});
    bank("DRUM Loop Chewer", {{0, -1.7f}, {1, 1.f}, {2, 60.f}, {4, 15.f}, {5, 1.f}, {6, 45.f}, {7, 25.f}, {8, 20.f}, {9, 65.f}});
    bank("DRUM Soft Clip Bus", {{0, 1.5f}, {1, 5.f}, {2, 18.f}, {4, 5.f}, {6, 10.f}, {7, 10.f}, {9, 85.f}, {16, 1.f}});
    bank("DRUM Boom And Grit", {{0, -1.4f}, {1, 0.f}, {2, 60.f}, {4, -15.f}, {5, 2.f}, {6, 20.f}, {7, 65.f}, {9, 45.f}});
    bank("PULS Throb", {{0, 0.f}, {1, 5.f}, {2, 70.f}, {22, 85.f}});
    bank("PULS Tear On The Beat", {{0, 0.f}, {1, 2.f}, {2, 55.f}, {6, 10.f}, {22, 80.f}, {23, 2.f}, {24, 1.f}, {25, 1.f}});
    bank("PULS Chopped Fuzz", {{0, 0.f}, {2, 65.f}, {6, 15.f}, {22, 100.f}, {23, 0.f}, {24, 3.f}, {25, 3.f}});
    bank("PULS Four Bar Tide", {{0, 0.f}, {1, 4.f}, {6, 20.f}, {22, 70.f}, {23, 7.f}, {24, 2.f}});
    bank("PULS Eighth Pump", {{0, -0.9f}, {1, 6.f}, {2, 60.f}, {6, 30.f}, {9, 75.f}, {22, 80.f}, {23, 2.f}, {25, 2.f}});
    bank("PULS Triplet Chop", {{0, 3.8f}, {1, 7.f}, {2, 60.f}, {6, 20.f}, {22, 100.f}, {23, 1.f}, {24, 3.f}, {25, 3.f}});
    bank("PULS Slow Starve", {{0, 3.6f}, {1, 0.f}, {2, 65.f}, {6, 45.f}, {7, 30.f}, {22, 90.f}, {23, 6.f}, {24, 1.f}});
    bank("PULS Tone Steps", {{0, -5.4f}, {1, 3.f}, {2, 55.f}, {6, 25.f}, {22, 85.f}, {23, 3.f}, {24, 2.f}, {25, 3.f}});
    bank("BASS Bass Grind", {{0, 0.f}, {1, 3.f}, {2, 60.f}, {4, -10.f}, {5, 1.f}, {6, 20.f}, {7, 30.f}, {10, 130.f}, {12, 1.f}});
    bank("BASS Chain Bass", {{0, 0.f}, {1, 7.f}, {2, 35.f}, {4, -10.f}, {6, 10.f}, {10, 120.f}, {12, 1.f}});
    bank("BASS Warm Tubes", {{0, 1.7f}, {1, 5.f}, {2, 38.f}, {4, -15.f}, {5, 2.f}, {6, 25.f}, {7, 15.f}, {10, 90.f}, {12, 1.f}});
    bank("BASS Folded Sub", {{0, 1.8f}, {1, 4.f}, {2, 40.f}, {4, -5.f}, {6, 15.f}, {7, 10.f}, {10, 110.f}, {12, 1.f}});
    bank("BASS Gated Growl", {{0, 1.4f}, {1, 3.f}, {2, 58.f}, {4, -10.f}, {5, 1.f}, {6, 60.f}, {7, 15.f}, {8, 35.f}, {10, 110.f}, {12, 1.f}});
    bank("BASS Octave Top", {{0, -0.2f}, {1, 1.f}, {2, 50.f}, {5, 1.f}, {6, 40.f}, {7, 10.f}, {9, 55.f}, {10, 200.f}, {12, 1.f}});
    bank("LEAD Octave Spit", {{0, 0.f}, {1, 1.f}, {2, 65.f}, {4, 10.f}, {5, 1.f}, {6, 80.f}, {7, 30.f}, {8, 15.f}, {12, 1.f}});
    bank("LEAD Gentle Hair", {{0, 0.f}, {1, 5.f}, {2, 25.f}, {5, 1.f}, {6, 15.f}, {7, 15.f}, {9, 70.f}});
    bank("LEAD Tight Chainsaw", {{0, 0.f}, {1, 7.f}, {2, 65.f}, {6, 35.f}, {7, 0.f}, {8, 30.f}, {12, 1.f}});
    bank("LEAD Feedback Solo", {{0, 0.f}, {1, 6.f}, {2, 70.f}, {6, 40.f}, {17, 55.f}});
    bank("LEAD Singing Drive", {{0, -1.3f}, {1, 5.f}, {2, 70.f}, {4, 5.f}, {5, 1.f}, {6, 20.f}, {7, 35.f}, {10, 60.f}});
    bank("LEAD Razor Solo", {{0, -2.7f}, {1, 7.f}, {2, 80.f}, {4, 20.f}, {6, 20.f}, {7, 10.f}, {8, 20.f}, {10, 110.f}});
    bank("LEAD Violin Fuzz", {{0, 0.3f}, {1, 6.f}, {2, 55.f}, {4, -35.f}, {5, 1.f}, {6, 15.f}, {7, 30.f}});
    bank("LEAD Howling Low", {{0, 1.4f}, {1, 6.f}, {2, 65.f}, {5, 1.f}, {6, 30.f}, {17, 35.f}, {18, 60.f}});
    bank("FUZZ Dying Battery", {{0, 0.f}, {2, 75.f}, {4, -20.f}, {6, 75.f}, {7, 40.f}, {8, 25.f}, {12, 1.f}});
    bank("FUZZ Torn Speaker", {{0, 0.f}, {1, 2.f}, {2, 55.f}, {6, 60.f}, {7, 30.f}});
    bank("FUZZ Folded Synth", {{0, 0.f}, {1, 4.f}, {2, 55.f}, {4, 5.f}, {6, 20.f}, {7, 10.f}});
    bank("FUZZ Endless Wall", {{0, 0.f}, {1, 6.f}, {2, 80.f}, {6, 55.f}, {7, 10.f}});
    bank("FUZZ Total Urchin", {{0, 0.f}, {1, 3.f}, {2, 85.f}, {3, 80.f}, {4, 20.f}, {5, 1.f}, {6, 90.f}, {7, 60.f}, {8, 60.f}});
    bank("FUZZ Velcro Rip", {{0, 0.5f}, {1, 0.f}, {2, 90.f}, {4, 10.f}, {6, 90.f}, {7, 5.f}, {8, 50.f}, {12, 1.f}});
    bank("FUZZ Broken Radio", {{0, -4.5f}, {1, 2.f}, {2, 75.f}, {4, 45.f}, {5, 1.f}, {6, 70.f}, {7, 10.f}, {9, 85.f}, {10, 250.f}});
    bank("FUZZ Glass Folds", {{0, -0.9f}, {1, 4.f}, {2, 85.f}, {4, 30.f}, {6, 55.f}, {7, 5.f}});
    bank("FUZZ Warm Blanket", {{0, -2.8f}, {1, 6.f}, {2, 45.f}, {4, -60.f}, {5, 2.f}, {6, 10.f}, {7, 20.f}, {9, 80.f}});
    bank("DUAL Twin Amps", {{0, 0.f}, {1, 5.f}, {2, 55.f}, {5, 1.f}, {6, 20.f}, {13, 1.f}});
    bank("DUAL Split Spit", {{0, 0.f}, {1, 1.f}, {2, 55.f}, {4, 5.f}, {5, 1.f}, {6, 70.f}, {8, 10.f}, {13, 3.f}, {14, 80.f}});
    bank("DUAL Wall And Saw", {{0, 0.f}, {1, 6.f}, {2, 65.f}, {6, 35.f}, {13, 8.f}, {14, 80.f}});
    bank("DUAL Clean And Ruined", {{0, -1.6f}, {1, 5.f}, {2, 45.f}, {4, 10.f}, {6, 10.f}, {13, 3.f}, {14, 100.f}});
    bank("DUAL Wide Folds", {{0, 1.8f}, {1, 4.f}, {2, 50.f}, {6, 25.f}, {13, 4.f}, {14, 90.f}});
    bank("DUAL Octave Halo", {{0, -1.9f}, {1, 5.f}, {2, 40.f}, {5, 1.f}, {6, 15.f}, {7, 20.f}, {9, 80.f}, {13, 2.f}, {14, 70.f}});
    bank("HAND One Bar Ruin", {{0, 0.f}, {1, 5.f}, {2, 25.f}, {6, 15.f}, {9, 60.f}, {11, -4.f}, {21, 3.f}});
    bank("HAND Instant Ruin", {{0, -0.4f}, {1, 5.f}, {2, 22.f}, {6, 10.f}, {9, 65.f}});
    bank("HAND Four Bar Burn", {{0, -2.8f}, {1, 6.f}, {2, 20.f}, {6, 15.f}, {9, 55.f}, {21, 5.f}});
}
