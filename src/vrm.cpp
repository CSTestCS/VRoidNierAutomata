#include "vrm.h"
#include "json.h"
namespace {
struct M4 { double m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; };   // column major
M4 mul(const M4& a, const M4& b) { M4 r; for (int c = 0; c < 4; c++) for (int i = 0; i < 4; i++) { r.m[c * 4 + i] = 0; for (int k = 0; k < 4; k++) r.m[c * 4 + i] += a.m[k * 4 + i] * b.m[c * 4 + k]; } return r; }
V3 xf(const M4& a, V3 v, double w) { return {a.m[0] * v.x + a.m[4] * v.y + a.m[8] * v.z + a.m[12] * w, a.m[1] * v.x + a.m[5] * v.y + a.m[9] * v.z + a.m[13] * w, a.m[2] * v.x + a.m[6] * v.y + a.m[10] * v.z + a.m[14] * w}; }
M4 local(const Json& n) {
    M4 r; if (n["matrix"].size() == 16) { for (int i = 0; i < 16; i++) r.m[i] = n["matrix"][i].num(); return r; }
    auto &t = n["translation"], &q = n["rotation"], &s = n["scale"]; double x = q[size_t(0)].num(), y = q[1].num(), z = q[2].num(), w = q[3].num(1);
    double R[9] = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
    for (int c = 0; c < 3; c++) { for (int i = 0; i < 3; i++) r.m[c * 4 + i] = R[c * 3 + i] * s[c].num(1); r.m[12 + c] = t[c].num(); }
    return r;
}
struct Gltf {
    Json j; Bytes bin;
    std::pair<size_t, size_t> view(int i) const { auto& v = j["bufferViews"][size_t(i)]; double o = v["byteOffset"].num(0), l = v["byteLength"].num(-1);
        if (i < 0 || v["buffer"].i(0) != 0 || l < 0 || o < 0 || o + l > double(bin.size())) fail("The avatar file is damaged (bad buffer view)"); return {size_t(o), size_t(l)}; }
    std::vector<double> acc(int i, int comps) const {
        auto& a = j["accessors"][size_t(i)]; if (i < 0 || !a) fail("The avatar file is damaged (missing accessor)");
        static const std::map<std::string, int> tc = {{"SCALAR", 1}, {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}, {"MAT4", 16}}; auto it = tc.find(a["type"].s);
        if (it == tc.end() || it->second != comps) fail("The avatar file uses an unsupported data layout");
        if (a.has("sparse")) fail("The avatar file uses sparse accessors, which are not supported. Re-export it from VRoid Studio.");
        int ct = a["componentType"].i(); size_t cs = ct == 5120 || ct == 5121 ? 1 : ct == 5122 || ct == 5123 ? 2 : 4; double cnt = a["count"].num(-1);
        if (cnt < 0 || cnt > 2e7) fail("The avatar file is damaged (bad count)"); size_t n = size_t(cnt); std::vector<double> out(n * comps); if (!a.has("bufferView")) return out;
        auto [o, l] = view(a["bufferView"].i()); size_t st = size_t(std::max(0, j["bufferViews"][size_t(a["bufferView"].i())]["byteStride"].i(0))); if (!st) st = cs * comps; size_t ao = size_t(std::max(0, a["byteOffset"].i(0)));
        if (n && ao + st * (n - 1) + cs * comps > l) fail("The avatar file is damaged (accessor out of range)");
        bool nz = a["normalized"].num() != 0;
        for (size_t k = 0; k < n; k++) for (int c = 0; c < comps; c++) { size_t p = o + ao + k * st + c * cs; double v = 0;
            switch (ct) { case 5120: v = rd<int8_t>(bin, p); if (nz) v = std::max(v / 127, -1.0); break; case 5121: v = bin[p]; if (nz) v /= 255; break; case 5122: v = rd<int16_t>(bin, p); if (nz) v = std::max(v / 32767, -1.0); break;
                case 5123: v = rd<uint16_t>(bin, p); if (nz) v /= 65535; break; case 5125: v = rd<uint32_t>(bin, p); break; case 5126: v = rd<float>(bin, p); break; default: fail("The avatar file uses an unsupported data type"); }
            if (!std::isfinite(v)) fail("The avatar file contains invalid numbers"); out[k * comps + c] = v; }
        return out;
    }
};
}
Avatar loadVrm(const fs::path& path) {
    Bytes f = readFile(path); if (f.size() < 20 || memcmp(f.data(), "glTF", 4)) fail("This is not a VRM file. In VRoid Studio use Export > Export as VRM.");
    Gltf g; size_t p = 12; bool have = false;
    while (p + 8 <= f.size()) { uint32_t l = rd<uint32_t>(f, p), t = rd<uint32_t>(f, p + 4); if (l > f.size() - p - 8) fail("The avatar file is incomplete");
        if (t == 0x4E4F534A) { g.j = parseJson((char*)f.data() + p + 8, (char*)f.data() + p + 8 + l); have = true; } else if (t == 0x004E4942) g.bin.assign(f.begin() + p + 8, f.begin() + p + 8 + l); p += 8 + size_t(l); }
    if (!have) fail("The avatar file is damaged (no JSON)");
    f.clear(); auto& J = g.j;
    for (auto& e : J["extensionsRequired"].a) if (e.s == "KHR_draco_mesh_compression" || e.s == "EXT_meshopt_compression" || e.s == "KHR_texture_basisu") fail("This VRM uses compression (" + e.s + ") that is not supported. Re-export it from VRoid Studio.");
    Avatar a; auto &v0 = J["extensions"]["VRM"], &v1 = J["extensions"]["VRMC_vrm"]; bool vrm1 = bool(v1); if (!v0 && !vrm1) fail("This file has no VRM humanoid data. In VRoid Studio use Export > Export as VRM.");
    a.title = vrm1 ? v1["meta"]["name"].s : v0["meta"]["title"].s;
    auto& nodes = J["nodes"]; size_t N = nodes.size(); a.parent.assign(N, -1); std::vector<M4> loc(N), W(N);
    for (size_t i = 0; i < N; i++) { loc[i] = local(nodes[i]); a.nodeName.push_back(nodes[i]["name"].s); for (auto& c : nodes[i]["children"].a) { int k = c.i(); if (k < 0 || size_t(k) >= N) fail("The avatar file is damaged (bad node)"); a.parent[k] = int(i); } }
    std::vector<char> st(N); std::function<void(int)> world = [&](int i) { if (st[i] == 2) return; if (st[i] == 1) fail("The avatar file is damaged (node loop)"); st[i] = 1; if (a.parent[i] >= 0) { world(a.parent[i]); W[i] = mul(W[a.parent[i]], loc[i]); } else W[i] = loc[i]; st[i] = 2; };
    double sg = vrm1 ? 1 : -1; auto turn = [&](V3 v) { return V3{v.x * sg, v.y, v.z * sg}; };          // VRM 0.x faces -Z
    for (size_t i = 0; i < N; i++) { world(int(i)); a.nodePos.push_back(turn(xf(W[i], {}, 1))); }
    auto addHuman = [&](const std::string& n, int k) { if (k >= 0 && size_t(k) < N) a.human[n] = k; };
    if (vrm1) for (auto& [k, v] : v1["humanoid"]["humanBones"].o) addHuman(k, v["node"].i());
    else for (auto& b : v0["humanoid"]["humanBones"].a) { std::string n = b["bone"].s; for (auto s : {"left", "right"}) { if (n == std::string(s) + "ThumbProximal") { n = std::string(s) + "ThumbMetacarpal"; break; } if (n == std::string(s) + "ThumbIntermediate") { n = std::string(s) + "ThumbProximal"; break; } } addHuman(n, b["node"].i()); }
    for (auto n : {"hips", "spine", "head", "leftUpperArm", "leftLowerArm", "leftHand", "rightUpperArm", "rightLowerArm", "rightHand", "leftUpperLeg", "leftLowerLeg", "leftFoot", "rightUpperLeg", "rightLowerLeg", "rightFoot"}) if (!a.human.count(n)) fail(std::string("The avatar is missing the required humanoid bone '") + n + "'.");
    // Which joints swing: VRM 0.x lists chain roots, 1.0 lists every joint.
    a.spring.assign(N, 0); auto swing = [&](int k) { if (k >= 0 && size_t(k) < N) a.spring[k] = 1; };
    for (auto& g0 : v0["secondaryAnimation"]["boneGroups"].a) for (auto& b : g0["bones"].a) swing(b.i());
    for (auto& s : J["extensions"]["VRMC_springBone"]["springs"].a) for (auto& q : s["joints"].a) swing(q["node"].i());
    { std::vector<char> root = a.spring, person(N); for (auto& [k, v] : a.human) person[v] = 1; for (size_t i = 0; i < N; i++) for (int k = int(i); k >= 0 && !person[k]; k = a.parent[k]) if (root[k]) { a.spring[i] = 1; break; } for (size_t i = 0; i < N; i++) if (person[i]) a.spring[i] = 0; }
    for (auto& i : J["images"].a) { if (!i.has("bufferView")) { a.images.emplace_back(); continue; } auto [o, l] = g.view(i["bufferView"].i()); a.images.emplace_back(g.bin.begin() + o, g.bin.begin() + o + l); }
    for (auto& m : J["materials"].a) { AvatarMaterial x; x.name = m["name"].s; auto& pbr = m["pbrMetallicRoughness"]; for (int c = 0; c < 4; c++) x.color[c] = std::clamp(pbr["baseColorFactor"][c].num(1), 0.0, 1.0);
        int t = pbr["baseColorTexture"]["index"].i(); if (t >= 0) { auto& T = J["textures"][size_t(t)]; x.image = T["source"].i(); if (x.image >= int(a.images.size())) x.image = -1; auto& s = J["samplers"][size_t(std::max(0, T["sampler"].i(0)))]; x.repeatU = s["wrapS"].i(10497) != 33071; x.repeatV = s["wrapT"].i(10497) != 33071; }
        auto& am = m["alphaMode"].s; x.cutout = am == "MASK" || am == "BLEND"; if (am == "MASK") x.cutoff = m["alphaCutoff"].num(.5); x.twoSided = m["doubleSided"].num() != 0; a.materials.push_back(x); }
    a.materials.emplace_back();                                                                    // default material
    for (size_t ni = 0; ni < N; ni++) { int mi = nodes[ni]["mesh"].i(); if (mi < 0) continue; int si = nodes[ni]["skin"].i(); std::vector<int> joints; std::vector<M4> jm;
        if (si >= 0) { auto& s = J["skins"][size_t(si)]; std::vector<double> ib; if (s.has("inverseBindMatrices")) ib = g.acc(s["inverseBindMatrices"].i(), 16);
            for (size_t k = 0; k < s["joints"].size(); k++) { int n = s["joints"][k].i(); if (n < 0 || size_t(n) >= N) fail("The avatar file is damaged (bad skin)"); M4 m; if (ib.size() >= (k + 1) * 16) std::copy_n(ib.begin() + k * 16, 16, m.m); joints.push_back(n); jm.push_back(mul(W[n], m)); } }
        for (auto& pr : J["meshes"][size_t(mi)]["primitives"].a) { if (pr["mode"].i(4) != 4) continue; auto& at = pr["attributes"]; AvatarMesh M; int mat = pr["material"].i(); M.material = mat >= 0 && mat < int(a.materials.size()) ? mat : int(a.materials.size()) - 1;
            auto P = g.acc(at["POSITION"].i(), 3); size_t n = P.size() / 3; auto opt = [&](const char* k, int c) { std::vector<double> r; if (at.has(k)) { r = g.acc(at[k].i(), c); if (r.size() != n * c) fail("The avatar file is damaged (attribute size)"); } return r; };
            auto Nn = opt("NORMAL", 3), T = opt("TEXCOORD_0", 2), Jo = opt("JOINTS_0", 4), We = opt("WEIGHTS_0", 4); M.v.resize(n);
            for (size_t k = 0; k < n; k++) { auto& v = M.v[k]; V3 lp{P[k * 3], P[k * 3 + 1], P[k * 3 + 2]}, ln; if (!Nn.empty()) ln = {Nn[k * 3], Nn[k * 3 + 1], Nn[k * 3 + 2]}; if (!T.empty()) { v.u = T[k * 2]; v.v = T[k * 2 + 1]; }
                double sum = 0; if (!joints.empty() && !Jo.empty() && !We.empty()) for (int c = 0; c < 4; c++) sum += std::max(0.0, We[k * 4 + c]);
                if (sum > 1e-6) { for (int c = 0; c < 4; c++) { double w = std::max(0.0, We[k * 4 + c]) / sum; if (w <= 0) continue; size_t q = size_t(Jo[k * 4 + c]); if (q >= joints.size()) fail("The avatar file is damaged (joint index)"); v.joint[c] = joints[q]; v.weight[c] = w; v.p = v.p + xf(jm[q], lp, 1) * w; v.n = v.n + xf(jm[q], ln, 0) * w; } }
                else { v.joint[0] = int(ni); v.weight[0] = 1; v.p = xf(W[ni], lp, 1); v.n = xf(W[ni], ln, 0); }
                v.p = turn(v.p); v.n = turn(v.n); }
            if (pr.has("indices")) for (double d : g.acc(pr["indices"].i(), 1)) { if (d >= double(n)) fail("The avatar file is damaged (vertex index)"); M.i.push_back(uint32_t(d)); } else for (size_t k = 0; k < n; k++) M.i.push_back(uint32_t(k));
            M.i.resize(M.i.size() / 3 * 3);
            if (Nn.empty()) { for (size_t k = 0; k < M.i.size(); k += 3) { V3 q = cross(M.v[M.i[k + 1]].p - M.v[M.i[k]].p, M.v[M.i[k + 2]].p - M.v[M.i[k]].p); for (int c = 0; c < 3; c++) M.v[M.i[k + c]].n = M.v[M.i[k + c]].n + q; } }
            for (auto& v : M.v) v.n = norm(v.n);
            a.meshes.push_back(std::move(M)); }
    }
    if (a.meshes.empty()) fail("The avatar contains no meshes.");
    return a;
}
