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
    bank("Classic Chorale", {{0, 0.f}});
    bank("ORGN Classic Tremolo", {{0, 0.f}, {2, 1.f}});
    bank("ORGN Gospel Swell", {{0, 0.f}, {10, 0.7f}, {14, 3.5f}, {18, 18.f}, {29, 85.f}, {30, 450.f}});
    bank("ORGN Wooden Box", {{0, 0.f}, {18, 22.f}, {37, 1.f}, {38, 1.f}});
    bank("ORGN Submerged Organ", {{0, 4.f}, {22, 40.f}, {32, 70.f}, {33, 45.f}});
    bank("ORGN Ballad Slow", {{0, 2.4f}, {8, 0.6f}, {12, 0.5f}, {18, 8.f}, {21, 140.f}, {22, 35.f}});
    bank("ORGN Percussive Jazz", {{0, 1.5f}, {8, 0.9f}, {10, 0.5f}, {14, 2.f}, {17, 15.f}, {18, 12.f}, {22, 12.f}, {37, 1.f}, {38, 1.f}});
    bank("ORGN Full Scream", {{0, -1.3f}, {2, 1.f}, {9, 7.4f}, {13, 6.4f}, {17, 25.f}, {18, 48.f}, {21, 150.f}, {22, 15.f}});
    bank("ORGN Heavy Drum", {{8, 0.7f}, {12, 0.9f}, {16, 1100.f}, {17, -45.f}, {18, 15.f}, {37, 1.f}});
    bank("ORGN Church Distance", {{0, 4.2f}, {8, 0.7f}, {20, 80.f}, {21, 180.f}, {22, 90.f}});
    bank("VORT Vortex Shimmer", {{0, 2.f}, {1, 70.f}, {7, 2.f}, {10, 0.5f}, {11, 0.8f}, {14, 1.f}, {15, 1.5f}, {19, 140.f}, {21, 150.f}, {28, 88.f}});
    bank("VORT Seasick", {{0, 1.5f}, {7, 2.f}, {19, 200.f}, {20, 60.f}, {28, 12.f}, {32, 25.f}, {33, 0.f}});
    bank("VORT Rising Whirl", {{0, 5.5f}, {1, 75.f}, {7, 2.f}, {19, 110.f}, {20, 70.f}, {21, 140.f}, {28, 75.f}});
    bank("VORT Falling Whirl", {{0, 5.6f}, {1, 75.f}, {7, 2.f}, {19, 110.f}, {20, 70.f}, {21, 140.f}, {28, 25.f}});
    bank("VORT Counter Spiral", {{0, 6.4f}, {7, 1.f}, {8, 0.5f}, {12, 0.4f}, {19, 140.f}, {20, 90.f}, {27, 7.f}, {34, 40.f}, {35, 0.1f}});
    bank("AMP Tube Growl", {{0, -4.5f}, {2, 1.f}, {18, 65.f}, {22, 12.f}, {37, 1.f}, {38, 1.f}});
    bank("AMP Growl Cabinet", {{0, -4.f}, {2, 1.f}, {17, 15.f}, {18, 62.f}, {21, 100.f}, {22, 10.f}});
    bank("AMP Little Combo", {{0, -4.f}, {18, 35.f}, {22, 15.f}, {37, 2.f}, {38, 1.f}});
    bank("AMP Broken Speaker", {{0, -4.f}, {8, 1.1f}, {18, 28.f}, {22, 10.f}, {37, 3.f}, {38, 1.f}});
    bank("AMP Guitar Swirl", {{0, -3.9f}, {8, 1.2f}, {18, 20.f}, {22, 15.f}, {37, 2.f}});
    bank("AMP Bluesy Throb", {{0, -4.f}, {2, 1.f}, {9, 4.5f}, {13, 4.f}, {18, 40.f}, {22, 12.f}, {37, 2.f}, {38, 1.f}});
    bank("AMP Shredded Horn", {{0, -2.f}, {2, 1.f}, {17, 25.f}, {18, 68.f}, {22, 8.f}, {37, 3.f}, {38, 1.f}});
    bank("KEYS Electric Keys", {{0, 1.f}, {1, 65.f}, {20, 70.f}, {21, 150.f}, {29, 40.f}, {30, 600.f}, {39, 1.f}});
    bank("KEYS Wide Pad", {{0, 1.f}, {8, 0.45f}, {12, 0.38f}, {21, 160.f}, {22, 35.f}, {39, 1.f}});
    bank("KEYS Soft Suitcase", {{0, 3.7f}, {1, 55.f}, {8, 1.f}, {19, 70.f}, {20, 55.f}, {22, 30.f}, {39, 1.f}});
    bank("KEYS Touch Spin", {{0, 3.8f}, {1, 75.f}, {10, 0.4f}, {14, 1.5f}, {20, 85.f}, {21, 150.f}, {29, 75.f}, {30, 200.f}, {39, 1.f}});
    bank("KEYS Glass Bells", {{0, 4.f}, {1, 60.f}, {2, 1.f}, {9, 5.f}, {13, 4.2f}, {17, 40.f}, {19, 80.f}, {20, 60.f}, {22, 20.f}, {39, 1.f}});
    bank("SYNC Synced Spin", {{0, 0.f}, {22, 20.f}, {23, 1.f}, {26, 2.f}});
    bank("SYNC Spiral Pad", {{0, 2.f}, {7, 1.f}, {20, 80.f}, {21, 170.f}, {22, 45.f}, {23, 1.f}, {24, 1.f}, {27, 5.f}, {34, 25.f}, {36, 1.f}});
    bank("SYNC Wandering Rotor", {{0, 0.f}, {18, 10.f}, {23, 1.f}, {26, 1.f}, {31, 1.f}});
    bank("SYNC Quarter Turns", {{0, 3.3f}, {22, 15.f}, {23, 1.f}, {24, 3.f}, {25, 6.f}, {26, 1.f}});
    bank("SYNC Two Bar Drift", {{0, 3.5f}, {21, 170.f}, {22, 25.f}, {23, 1.f}, {24, 0.f}, {25, 5.f}, {26, 2.f}});
    bank("SYNC Auto Two Bars", {{0, 3.4f}, {10, 0.6f}, {14, 2.f}, {23, 1.f}, {24, 2.f}, {25, 7.f}, {26, 2.f}, {31, 3.f}});
    bank("SYNC Spiral Steps", {{0, 3.7f}, {7, 1.f}, {20, 100.f}, {21, 150.f}, {22, 20.f}, {23, 1.f}, {24, 1.f}, {27, 3.f}});
    bank("LOOP Whole Mix", {{0, 0.f}, {1, 45.f}, {19, 50.f}, {20, 60.f}, {22, 20.f}, {39, 1.f}});
    bank("LOOP Worn Loop", {{0, 0.f}, {1, 80.f}, {20, 70.f}, {23, 1.f}, {24, 1.f}, {37, 3.f}, {39, 1.f}});
    bank("LOOP Orbiting Loop", {{0, 2.5f}, {1, 85.f}, {19, 50.f}, {20, 45.f}, {23, 1.f}, {24, 1.f}, {34, 85.f}});
    bank("LOOP Gentle Lift", {{0, 2.2f}, {1, 30.f}, {8, 0.5f}, {19, 35.f}, {20, 50.f}, {22, 25.f}, {39, 1.f}});
    bank("LOOP Eighth Chop", {{0, 2.8f}, {1, 75.f}, {2, 1.f}, {19, 20.f}, {20, 150.f}, {21, 180.f}, {22, 5.f}, {23, 1.f}, {25, 5.f}, {39, 1.f}});
    bank("LOOP Round The Room", {{0, 2.1f}, {1, 90.f}, {19, 40.f}, {20, 40.f}, {23, 1.f}, {24, 2.f}, {34, 100.f}, {36, 2.f}, {39, 1.f}});
    bank("DEEP Shipwreck", {{0, 2.f}, {7, 1.f}, {27, 7.f}, {32, 45.f}, {33, 60.f}, {37, 3.f}, {39, 1.f}});
    bank("DEEP Under The Pier", {{0, 2.7f}, {8, 0.5f}, {12, 0.4f}, {32, 35.f}, {33, 20.f}, {39, 1.f}});
    bank("DEEP Sea Floor", {{0, -3.f}, {8, 0.3f}, {12, 0.25f}, {19, 160.f}, {22, 60.f}, {32, 100.f}, {33, 10.f}, {39, 1.f}});
    bank("DEEP Bubble Bath", {{0, 3.3f}, {7, 1.f}, {8, 1.2f}, {32, 50.f}, {33, 100.f}, {39, 1.f}});
    bank("DIVE Down The Drain", {{0, 0.f}, {22, 20.f}, {39, 1.f}, {43, 4.f}, {44, 92.f}});
    bank("DIVE Quick Plunge", {{0, 2.8f}, {1, 70.f}, {22, 15.f}, {39, 1.f}, {43, 2.f}, {44, 80.f}});
    bank("DIVE Four Bar Sink", {{0, 3.3f}, {1, 60.f}, {8, 0.6f}, {22, 20.f}, {39, 1.f}, {43, 5.f}, {44, 100.f}});
    bank("STOP Brake Stop", {{0, 2.f}, {4, 1.f}, {6, 150.f}, {22, 15.f}});
    bank("STOP Tape Stop", {{0, 1.5f}, {1, 55.f}, {20, 70.f}, {39, 1.f}, {40, 1.f}});
    bank("STOP Power Cut", {{0, -2.5f}, {2, 1.f}, {18, 30.f}, {37, 1.f}, {38, 1.f}, {40, 1.f}, {41, 2.f}});
    bank("STOP Slow Reel", {{0, 2.9f}, {1, 45.f}, {20, 50.f}, {39, 1.f}, {40, 1.f}, {41, 3.f}});
    bank("STOP Front Parked", {{1, 100.f}, {6, 0.f}, {11, 0.5f}, {15, 1.f}, {22, 20.f}, {39, 1.f}});
}
