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
    bank("Gentle Glue", {{0, 0.f}, {1, 38.f}, {4, 2.f}, {5, 20.f}, {11, 90.f}});
    bank("GLUE Master Warmth", {{0, 0.f}, {1, 28.f}, {2, 2.f}, {5, 28.f}, {11, 80.f}});
    bank("GLUE Console Punch", {{0, 0.f}, {1, 52.f}, {4, 1.f}, {5, 25.f}, {6, 0.802493f}, {7, 1.f}, {8, 0.438512f}, {11, 80.f}});
    bank("GLUE Clear Water", {{1, 48.f}, {2, 0.f}, {4, 2.f}, {5, 5.f}, {6, 0.35f}, {11, 60.f}});
    bank("GLUE Mid Side Master", {{0, -1.1f}, {1, 55.f}, {2, 3.f}, {4, 0.f}, {5, 25.f}, {9, 25.f}, {11, 110.f}, {12, 0.f}, {13, 1.f}});
    bank("GLUE Loud And Proud", {{1, 68.f}, {2, 3.f}, {4, 0.f}, {5, 42.f}, {6, 0.62f}, {9, 10.f}, {11, 90.f}});
    bank("GLUE Parallel Bus", {{1, 78.f}, {2, 1.f}, {4, 0.f}, {5, 35.f}, {10, 42.f}, {11, 80.f}});
    bank("DRUM Drum Smash", {{0, 0.f}, {1, 75.f}, {2, 1.f}, {3, 1.f}, {4, 1.f}, {5, 55.f}, {7, 1.f}, {8, 0.300177f}, {9, 30.f}, {10, 50.f}, {14, 10.f}});
    bank("DRUM Loop Crush", {{0, 0.f}, {1, 85.f}, {2, 1.f}, {3, 1.f}, {5, 70.f}, {6, 0.599845f}, {7, 2.f}, {8, 0.357143f}, {9, 40.f}, {10, 80.f}, {14, 25.f}});
    bank("DRUM Snap Back", {{0, 0.f}, {1, 60.f}, {2, 1.f}, {4, 2.f}, {5, 30.f}, {6, 0.76113f}, {7, 1.f}, {8, 0.340226f}});
    bank("DRUM Exploding Room", {{0, 0.f}, {1, 100.f}, {2, 1.f}, {3, 1.f}, {5, 45.f}, {9, 70.f}, {10, 40.f}, {14, 20.f}});
    bank("DRUM Dirt Underneath", {{0, 0.f}, {1, 90.f}, {2, 1.f}, {4, 2.f}, {5, 95.f}, {7, 1.f}, {8, 0.250021f}, {10, 38.f}});
    bank("DRUM Dusty Break", {{0, 0.f}, {1, 72.f}, {2, 2.f}, {5, 75.f}, {9, 15.f}, {14, 45.f}});
    bank("DRUM Slow Hands", {{0, -1.4f}, {1, 58.f}, {2, 3.f}, {4, 2.f}, {5, 20.f}, {6, 0.9f}, {7, 1.f}, {8, 0.3f}});
    bank("DRUM Flat Iron", {{0, -1.4f}, {1, 80.f}, {2, 1.f}, {4, 2.f}, {5, 30.f}, {6, 0.18f}, {7, 1.f}, {8, 0.22f}});
    bank("DRUM Room Mic", {{1, 92.f}, {2, 1.f}, {3, 1.f}, {4, 0.f}, {5, 60.f}, {7, 1.f}, {8, 0.42f}, {9, 55.f}, {10, 62.f}});
    bank("DRUM Snare Spit", {{1, 66.f}, {2, 1.f}, {4, 1.f}, {5, 72.f}, {6, 0.7f}, {7, 1.f}, {8, 0.2f}, {11, 160.f}});
    bank("DRUM Cardboard Kit", {{0, -1.3f}, {1, 74.f}, {2, 2.f}, {4, 0.f}, {5, 88.f}, {6, 0.3f}, {9, 5.f}, {14, 35.f}});
    bank("PUMP Pumping Bus", {{0, 0.f}, {1, 65.f}, {5, 30.f}, {6, 0.659024f}, {7, 2.f}, {8, 0.571429f}, {9, 45.f}});
    bank("PUMP Eighth Breather", {{0, 0.f}, {1, 82.f}, {5, 40.f}, {6, 0.484474f}, {7, 2.f}, {8, 0.357143f}, {9, 80.f}});
    bank("PUMP Nervous Sixteens", {{0, 0.f}, {1, 80.f}, {2, 1.f}, {4, 1.f}, {5, 50.f}, {7, 2.f}, {8, 0.142857f}, {9, 60.f}, {10, 75.f}});
    bank("PUMP Half Note Swell", {{0, 0.f}, {1, 75.f}, {5, 25.f}, {6, 0.397198f}, {7, 2.f}, {8, 0.785714f}, {9, 80.f}});
    bank("PUMP Four On The Floor", {{0, -1.9f}, {1, 78.f}, {2, 3.f}, {4, 0.f}, {5, 22.f}, {6, 0.25f}, {7, 2.f}, {8, 0.571429f}, {9, 65.f}});
    bank("PUMP Dotted Breath", {{0, -1.3f}, {1, 92.f}, {2, 0.f}, {4, 0.f}, {5, 35.f}, {6, 0.12f}, {7, 2.f}, {8, 0.5f}, {9, 100.f}});
    bank("PUMP Bar Swell", {{0, -1.6f}, {1, 82.f}, {2, 0.f}, {4, 2.f}, {5, 20.f}, {6, 0.2f}, {7, 2.f}, {8, 0.928571f}, {9, 90.f}});
    bank("VOICE Vocal Glass", {{0, 0.f}, {1, 50.f}, {2, 0.f}, {4, 1.f}, {5, 25.f}, {11, 120.f}});
    bank("VOICE Vocal Up Front", {{0, 0.f}, {1, 72.f}, {2, 1.f}, {4, 1.f}, {6, 0.484474f}, {7, 1.f}, {8, 0.415006f}, {10, 60.f}, {11, 130.f}});
    bank("VOICE Soft Hand", {{0, 1.1f}, {1, 55.f}, {2, 2.f}, {4, 1.f}, {5, 40.f}, {6, 0.3f}, {11, 60.f}, {14, 20.f}});
    bank("VOICE Close Mic", {{1, 70.f}, {2, 0.f}, {4, 0.f}, {5, 30.f}, {6, 0.4f}, {7, 1.f}, {8, 0.5f}, {9, 20.f}, {11, 130.f}, {14, 25.f}});
    bank("VOICE Pinned Keys", {{1, 84.f}, {2, 1.f}, {4, 2.f}, {5, 18.f}, {6, 0.3f}, {7, 1.f}, {8, 0.55f}, {10, 80.f}});
    bank("BASS Bass Grip", {{0, 0.f}, {1, 55.f}, {2, 1.f}, {4, 2.f}, {5, 45.f}, {6, 0.535526f}, {7, 1.f}, {8, 0.388356f}});
    bank("BASS Rusty Bass", {{0, 0.f}, {1, 70.f}, {2, 2.f}, {4, 2.f}, {5, 85.f}});
    bank("BASS Steady Floor", {{0, 1.2f}, {1, 62.f}, {2, 0.f}, {4, 0.f}, {5, 20.f}, {6, 0.5f}, {7, 1.f}, {8, 0.48f}});
    bank("BASS Tube Chest", {{0, 1.3f}, {1, 58.f}, {2, 2.f}, {4, 1.f}, {5, 70.f}, {6, 0.6f}});
    bank("TONE Warm Valve Tape", {{0, 0.f}, {1, 45.f}, {2, 2.f}, {5, 50.f}, {9, 10.f}, {11, 70.f}, {14, 20.f}});
    bank("TONE Deep Trench", {{0, 0.f}, {1, 100.f}, {2, 0.f}, {4, 1.f}, {5, 85.f}, {7, 2.f}, {8, 0.785714f}, {9, 60.f}, {11, 60.f}, {12, 70.f}, {13, 1.f}, {14, 35.f}});
    bank("TONE Hot Tape", {{1, 34.f}, {2, 0.f}, {4, 0.f}, {5, 100.f}, {6, 0.5f}, {14, 15.f}});
    bank("TONE Iron Edge", {{1, 40.f}, {2, 3.f}, {4, 2.f}, {5, 100.f}, {14, 40.f}});
    bank("TONE Blown Tube", {{1, 48.f}, {2, 2.f}, {4, 1.f}, {5, 100.f}, {10, 75.f}});
    bank("HAND Two Bar Plunge", {{0, 0.f}, {1, 30.f}, {4, 2.f}, {5, 20.f}, {11, 80.f}, {17, 3.f}});
    bank("HAND Crush Depth", {{0, 0.f}, {1, 45.f}, {2, 1.f}, {4, 1.f}, {5, 40.f}, {7, 2.f}, {8, 0.357143f}, {9, 35.f}, {10, 70.f}, {14, 15.f}});
    bank("HAND Slow Dive", {{1, 34.f}, {2, 3.f}, {4, 2.f}, {5, 15.f}, {11, 80.f}, {17, 4.f}});
    bank("HAND Snap Crush", {{1, 40.f}, {2, 1.f}, {4, 0.f}, {5, 30.f}, {9, 30.f}, {17, 0.f}});
}
