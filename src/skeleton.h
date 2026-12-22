#pragma once
#include "wmb.h"
// Finds 2B's humanoid joints from the shape of her skeleton. Keys are VRM 1.0 bone names.
struct Rig { std::map<std::string, int> bone; std::vector<int> spine; std::vector<int> neckToHead; int root = 0; double facing = 1; };
Rig detectRig(const Wmb& w, const std::map<std::string, int>& overrides);
