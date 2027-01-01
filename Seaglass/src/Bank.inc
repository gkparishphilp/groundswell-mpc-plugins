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
    bank("Seaglass", {{7, 0.f}});
    bank("HALL Wave-Worn", {{0, 45.f}, {1, 12.f}, {2, 40.f}, {3, 2600.f}, {4, 70.f}, {5, 60.f}, {7, 0.5f}});
    bank("HALL Sea Cave", {{0, 45.f}, {1, 9.f}, {2, 30.f}, {3, 5000.f}, {4, 90.f}, {5, 35.f}, {7, 0.5f}, {20, 3.f}});
    bank("HALL Velvet Hall", {{0, 34.f}, {1, 3.6f}, {2, 35.f}, {3, 4500.f}, {4, 140.f}, {5, 35.f}});
    bank("HALL Late Concert", {{0, 38.f}, {1, 6.5f}, {2, 70.f}, {3, 6000.f}, {4, 160.f}, {5, 30.f}, {20, 2.f}});
    bank("HALL Stone Nave", {{0, 44.f}, {1, 14.f}, {2, 55.f}, {3, 3600.f}, {4, 100.f}, {5, 25.f}, {7, 1.5f}, {20, 3.f}});
    bank("HALL Thin Air", {{0, 40.f}, {1, 8.f}, {2, 20.f}, {3, 13000.f}, {4, 700.f}, {5, 45.f}});
    bank("HALL Mono Well", {{0, 40.f}, {1, 4.5f}, {2, 10.f}, {3, 2800.f}, {4, 90.f}, {5, 15.f}, {6, 0.f}, {7, 1.4f}, {20, 1.f}});
    bank("ROOM Rock Pool", {{0, 32.f}, {1, 0.9f}, {2, 5.f}, {3, 8000.f}, {4, 150.f}, {5, 25.f}, {7, 0.f}, {20, 0.f}});
    bank("ROOM Silver Sheet", {{1, 2.2f}, {2, 25.f}, {3, 9000.f}, {4, 200.f}, {5, 30.f}, {7, 0.f}, {20, 1.f}});
    bank("ROOM Frosted Shore", {{0, 30.f}, {1, 2.8f}, {2, 30.f}, {3, 9500.f}, {4, 180.f}, {5, 30.f}, {7, 0.f}});
    bank("ROOM Tight Closet", {{0, 26.f}, {1, 0.5f}, {2, 0.f}, {3, 5000.f}, {4, 200.f}, {5, 10.f}, {6, 70.f}, {20, 0.f}});
    bank("ROOM Tiled Bath", {{0, 36.f}, {1, 1.3f}, {2, 3.f}, {3, 14000.f}, {4, 180.f}, {5, 15.f}, {20, 0.f}});
    bank("ROOM Snare Plate", {{0, 32.f}, {1, 1.5f}, {2, 12.f}, {3, 10500.f}, {4, 420.f}, {5, 20.f}, {20, 1.f}});
    bank("ROOM Dark Plate", {{0, 32.f}, {1, 2.8f}, {2, 18.f}, {3, 3200.f}, {4, 160.f}, {5, 35.f}, {20, 1.f}});
    bank("ROOM Big Warehouse", {{0, 34.f}, {1, 3.4f}, {2, 45.f}, {3, 4200.f}, {4, 110.f}, {5, 20.f}, {20, 3.f}});
    bank("SHIM Tumbled Light", {{0, 45.f}, {1, 10.f}, {3, 8000.f}, {5, 45.f}, {7, 0.5f}, {10, 55.f}});
    bank("SHIM Moon Pool", {{0, 50.f}, {1, 14.f}, {2, 60.f}, {3, 6500.f}, {5, 55.f}, {7, 1.f}, {10, 45.f}, {17, 0.416667f}});
    bank("SHIM Bell Buoy", {{0, 45.f}, {1, 9.f}, {2, 35.f}, {3, 9500.f}, {4, 250.f}, {7, 0.5f}, {10, 45.f}, {17, 0.816667f}});
    bank("SHIM Kelp Shadow", {{0, 40.f}, {1, 9.f}, {3, 3800.f}, {4, 60.f}, {6, 85.f}, {7, 0.f}, {10, 40.f}, {17, -0.583333f}});
    bank("SHIM Drift Glass", {{0, 55.f}, {1, 16.f}, {3, 6000.f}, {5, 30.f}, {7, 1.5f}, {10, 70.f}, {17, 0.075f}});
    bank("SHIM First Snow", {{0, 42.f}, {1, 7.f}, {2, 40.f}, {3, 11000.f}, {4, 300.f}, {5, 35.f}, {10, 28.f}, {17, 0.583333f}});
    bank("SHIM Two Octaves Up", {{0, 40.f}, {1, 10.f}, {2, 50.f}, {3, 12000.f}, {4, 350.f}, {5, 50.f}, {10, 42.f}, {17, 0.983333f}});
    bank("SHIM Amber Fourths", {{0, 44.f}, {1, 10.f}, {3, 5000.f}, {4, 140.f}, {5, 40.f}, {7, 1.1f}, {10, 48.f}, {17, 0.35f}});
    bank("SHIM Abyssal", {{0, 44.f}, {1, 16.f}, {3, 2600.f}, {4, 40.f}, {5, 55.f}, {7, 1.7f}, {10, 55.f}, {17, -0.583333f}, {20, 3.f}});
    bank("SHIM Sour Glass", {{0, 42.f}, {1, 9.f}, {3, 7000.f}, {4, 180.f}, {5, 60.f}, {10, 50.f}, {17, -0.075f}});
    bank("MOVE Choir Loft", {{0, 50.f}, {1, 12.f}, {3, 6500.f}, {4, 180.f}, {7, 1.f}, {10, 40.f}, {20, 3.f}, {21, 1.f}, {22, 60.f}, {23, 0.3f}});
    bank("MOVE Jet Foam", {{0, 45.f}, {1, 4.f}, {3, 9000.f}, {4, 180.f}, {7, 0.5f}, {20, 1.f}, {21, 2.f}, {22, 75.f}, {23, 0.15f}});
    bank("MOVE Chorus Plate", {{0, 36.f}, {1, 3.f}, {2, 15.f}, {3, 8000.f}, {4, 180.f}, {20, 1.f}, {21, 1.f}, {22, 70.f}, {23, 0.6f}});
    bank("MOVE Slow Phase Hall", {{0, 42.f}, {1, 8.f}, {3, 7000.f}, {4, 150.f}, {7, 1.f}, {21, 3.f}, {22, 80.f}, {23, 0.06f}});
    bank("MOVE Underwater Room", {{0, 46.f}, {1, 2.4f}, {3, 2400.f}, {4, 80.f}, {5, 90.f}, {7, 1.3f}, {20, 0.f}, {21, 3.f}, {22, 85.f}, {23, 0.9f}});
    bank("MOVE Jet Cathedral", {{0, 42.f}, {1, 11.f}, {3, 9500.f}, {4, 260.f}, {7, 1.1f}, {20, 3.f}, {21, 2.f}, {22, 65.f}, {23, 0.05f}});
    bank("SWELL Cobalt Bloom", {{0, 50.f}, {1, 8.f}, {3, 7500.f}, {7, 1.5f}, {10, 20.f}, {12, 85.f}, {13, 2.5f}});
    bank("SWELL Ghost Tide", {{0, 60.f}, {1, 18.f}, {3, 5500.f}, {5, 55.f}, {7, 3.f}, {10, 30.f}, {12, 100.f}, {13, 4.f}});
    bank("SWELL After You", {{0, 46.f}, {1, 5.f}, {2, 0.f}, {3, 7000.f}, {4, 160.f}, {7, 2.4f}, {12, 70.f}, {13, 0.6f}});
    bank("SWELL Breathing Room", {{0, 50.f}, {1, 3.f}, {2, 0.f}, {3, 6000.f}, {4, 120.f}, {7, 3.f}, {12, 90.f}, {13, 0.3f}, {20, 1.f}});
    bank("SWELL Slow Dawn", {{0, 56.f}, {1, 20.f}, {2, 0.f}, {3, 8000.f}, {4, 200.f}, {5, 60.f}, {7, 3.9f}, {10, 35.f}, {12, 95.f}, {13, 6.f}});
    bank("LAYER Glass Chord", {{0, 70.f}, {1, 6.f}, {5, 45.f}, {7, 2.f}, {9, 400.f}, {16, 60.f}});
    bank("LAYER Endless Shoal", {{0, 60.f}, {1, 20.f}, {2, 10.f}, {3, 6000.f}, {5, 45.f}, {7, 2.f}, {9, 1200.f}, {16, 30.f}});
    bank("LAYER Shore Layers", {{0, 55.f}, {1, 10.f}, {3, 6500.f}, {5, 50.f}, {7, 1.5f}, {9, 900.f}, {10, 25.f}});
    bank("LAYER Living Glass", {{0, 60.f}, {1, 8.f}, {3, 6500.f}, {7, 2.f}, {9, 600.f}, {16, 60.f}, {21, 3.f}, {22, 70.f}, {23, 0.12f}});
    bank("LAYER Glass Organ", {{0, 65.f}, {1, 10.f}, {3, 5500.f}, {4, 100.f}, {5, 20.f}, {9, 150.f}, {10, 20.f}, {16, 70.f}, {21, 1.f}, {22, 45.f}, {23, 0.8f}});
    bank("LAYER Dark Drone", {{0, 65.f}, {1, 24.f}, {3, 1900.f}, {4, 40.f}, {5, 65.f}, {7, 2.9f}, {9, 2500.f}, {10, 30.f}, {16, 30.f}, {17, -0.583333f}});
    bank("LAYER Silver Thread", {{0, 52.f}, {1, 12.f}, {3, 14000.f}, {4, 800.f}, {5, 50.f}, {7, 3.1f}, {9, 1500.f}, {10, 40.f}, {16, 80.f}, {17, 0.583333f}});
}
