// VRM 0.x / 1.0 loader. Output: metres, Y up, facing +Z, rest pose.
#pragma once
#include "common.h"
struct AvatarVertex { V3 p, n; double u = 0, v = 0; int joint[4] = {-1, -1, -1, -1}; double weight[4] = {}; };  // joint = node index
struct AvatarMaterial { std::string name; int image = -1; double color[4] = {1, 1, 1, 1}; bool cutout = false, twoSided = false, repeatU = true, repeatV = true; double cutoff = 0.5; };
struct AvatarMesh { int material = 0; std::vector<AvatarVertex> v; std::vector<uint32_t> i; };
struct Avatar {
    std::string title;
    std::vector<int> parent; std::vector<V3> nodePos; std::vector<std::string> nodeName;
    std::vector<char> spring;                         // node swings (hair, skirt, ...)
    std::map<std::string, int> human;                 // VRM 1.0 bone name -> node
    std::vector<AvatarMaterial> materials; std::vector<AvatarMesh> meshes; std::vector<Bytes> images;
};
Avatar loadVrm(const fs::path& p);
