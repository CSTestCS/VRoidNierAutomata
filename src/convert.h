#pragma once
#include "vrm.h"
// Rewrites 2B's .dat and .dtt (in place) so the model is the avatar on 2B's skeleton.
void convertModel(Bytes& dat, Bytes& dtt, const Avatar& avatar, const Settings& s, const Decoder& decode, const Progress& progress);
