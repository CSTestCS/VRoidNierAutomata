// PlatinumGames WMB3 model, as shipped with NieR:Automata.
#pragma once
#include "common.h"
struct Bone { int id, parent; V3 local, euler, pos, tpos; M3 rest; };  // rest = world rotation of the bind pose
struct SkinVert { V3 p, n; int bone[4]; double w[4]; };
struct Wmb {
    Bytes b; std::vector<Bone> bones; std::vector<std::vector<int>> kids;
    struct Table { uint32_t off, num; };
    enum { BONES = 0x28, VGROUPS = 0x38, BATCHES = 0x40, LODS = 0x48, BONEMAP = 0x58, BONESETS = 0x60, MATERIALS = 0x68, MESHES = 0x70, MESHMATS = 0x78 };
    Table table(int at) const { return {rd<uint32_t>(b, at), rd<uint32_t>(b, at + 4)}; }
    int indexSize = 2; bool viaBoneMap = true; double winding = 1;
    std::vector<SkinVert> verts;                      // original skinned vertices (for measuring)
    std::map<uint32_t, int> normalOffset;             // vertex group -> offset of the normal in the extra stream
    size_t maxBoneSet = 0;
    explicit Wmb(Bytes data);
    std::vector<int> boneSet(uint32_t i) const;       // raw entries
    int resolve(int raw) const;                       // raw boneset entry -> bone index
    bool isUnder(int bone, int ancestor) const { for (; bone >= 0; bone = bones[bone].parent) if (bone == ancestor) return true; return false; }
};
