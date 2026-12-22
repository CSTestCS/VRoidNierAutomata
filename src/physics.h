// Hair and skirt physics. The game already simulates 2B's hair and skirt bones; we find those bone
// chains, lay them along the avatar's hair strands and skirt, and bind the avatar's vertices to them.
#pragma once
#include "archive.h"
#include "skeleton.h"
struct ClothChains { std::vector<std::vector<int>> hair, skirt; };          // each chain runs root -> tip
ClothChains findCloth(const Wmb& w, const Rig& rig, const std::vector<DatFile>& files);

struct Strand { std::vector<V3> line; double verts = 0; };                  // posed centre line of one avatar hair strand
struct HairFit {
    std::vector<int> chainOf; std::vector<std::vector<V3>> joints;          // strand -> chain (-1 = none); chain -> joint positions
};
HairFit fitHair(const Wmb& w, const std::vector<std::vector<int>>& chains, const std::vector<Strand>& strands);
double along(const std::vector<V3>& line, V3 p);                            // 0 at the root, 1 at the tip
void addChain(std::map<int, double>& W, const std::vector<int>& chain, double t, double q);

struct SkirtFit {
    std::vector<int> order; std::vector<double> angle; std::vector<std::vector<V3>> joints; double top = 0, bottom = 0; V3 centre; const std::vector<std::vector<int>>* chains = nullptr;
    void weights(std::map<int, double>& W, V3 p, double q) const;
};
SkirtFit fitSkirt(const Wmb& w, const std::vector<std::vector<int>>& chains, V3 hips2B, V3 hips, const std::vector<V3>& verts);
