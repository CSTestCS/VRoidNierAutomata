#include "wmb.h"
static V3 v3(const Bytes& b, size_t o) { return {rd<float>(b, o), rd<float>(b, o + 4), rd<float>(b, o + 8)}; }
static M3 euler(V3 e, int order) {
    static const int o[6][3] = {{2, 1, 0}, {0, 1, 2}, {1, 0, 2}, {2, 0, 1}, {0, 2, 1}, {1, 2, 0}};
    M3 r[3] = {axisAngle({1, 0, 0}, e.x), axisAngle({0, 1, 0}, e.y), axisAngle({0, 0, 1}, e.z)}; return r[o[order][0]] * r[o[order][1]] * r[o[order][2]];
}
std::vector<int> Wmb::boneSet(uint32_t i) const {
    auto t = table(BONESETS); if (i >= t.num) fail("Unexpected model layout (bone set index)");
    uint32_t o = rd<uint32_t>(b, t.off + 8 * i), n = rd<uint32_t>(b, t.off + 8 * i + 4); need(b, o, uint64_t(n) * 2, "bone set"); std::vector<int> r; for (uint32_t k = 0; k < n; k++) r.push_back(rd<uint16_t>(b, o + 2 * k)); return r;
}
int Wmb::resolve(int raw) const { if (!viaBoneMap) return raw; auto m = table(BONEMAP); if (raw < 0 || uint32_t(raw) >= m.num) return -1; return int(rd<uint32_t>(b, m.off + 4 * size_t(raw))); }

Wmb::Wmb(Bytes data) : b(std::move(data)) {
    if (b.size() < 0x90 || memcmp(b.data(), "WMB3", 4)) fail("2B's model is not in the expected WMB3 format");
    static const std::pair<int, int> stride[] = {{BONES, 88}, {VGROUPS, 48}, {BATCHES, 28}, {LODS, 20}, {BONEMAP, 4}, {BONESETS, 8}, {MATERIALS, 48}, {MESHES, 44}, {MESHMATS, 8}};
    for (auto [at, s] : stride) { auto t = table(at); if (!t.num) fail("Unexpected model layout (empty table)"); need(b, t.off, uint64_t(t.num) * s, "model table"); }
    auto named = [&](uint32_t at) { auto n = at < b.size() ? cstr(b, at) : std::string(); bool ok = !n.empty() && n.size() < 200; for (unsigned char c : n) ok &= c > 31 && c < 127; return ok; };
    for (auto [at, s, f] : {std::array<uint32_t, 3>{MESHES, 44, 0}, {MATERIALS, 48, 8}, {MATERIALS, 48, 12}, {LODS, 20, 0}}) { auto t = table(int(at)); for (uint32_t i = 0; i < t.num; i++) if (!named(rd<uint32_t>(b, t.off + size_t(s) * i + f))) fail("Unexpected model layout (names)"); }
    auto bt = table(BONES); kids.resize(bt.num);
    for (uint32_t i = 0; i < bt.num; i++) { size_t o = bt.off + 88 * size_t(i); Bone x; x.id = rd<int16_t>(b, o); x.parent = rd<int16_t>(b, o + 2); x.local = v3(b, o + 4); x.euler = v3(b, o + 16); x.pos = v3(b, o + 40); x.tpos = v3(b, o + 76);
        if (x.parent >= int(i)) fail("Unexpected skeleton layout (bone order)"); if (x.parent >= 0) kids[x.parent].push_back(int(i)); bones.push_back(x); }
    // The rotation order is not documented by the game, so prove it against the stored world positions.
    double bestErr = 1e9; int best = 0;
    for (int ord = 0; ord < 6; ord++) { std::vector<M3> R(bones.size()); double err = 0; for (size_t i = 0; i < bones.size(); i++) { auto& x = bones[i]; M3 l = euler(x.euler, ord); if (x.parent < 0) { R[i] = l; continue; } R[i] = R[x.parent] * l; err = std::max(err, len(bones[x.parent].pos + R[x.parent] * x.local - x.pos)); }
        if (err < bestErr) { bestErr = err; best = ord; for (size_t i = 0; i < bones.size(); i++) bones[i].rest = R[i]; } }
    logf("  skeleton: %d bones, rotation order %d, max position error %.5f", int(bones.size()), best, bestErr);
    if (bestErr > 0.01) fail("2B's skeleton could not be verified (rest pose mismatch)");

    auto vg = table(VGROUPS), ba = table(BATCHES); int bad2 = 0, bad4 = 0; bool can4 = true;
    for (uint32_t i = 0; i < vg.num; i++) { size_t o = vg.off + 48 * size_t(i); uint32_t vs = rd<uint32_t>(b, o + 16), es = rd<uint32_t>(b, o + 20), n = rd<uint32_t>(b, o + 32), io = rd<uint32_t>(b, o + 40), in = rd<uint32_t>(b, o + 44);
        if (vs < 12 || vs > 128 || es > 128) fail("Unexpected vertex layout"); need(b, rd<uint32_t>(b, o), uint64_t(vs) * n, "vertices"); if (es) need(b, rd<uint32_t>(b, o + 4), uint64_t(es) * n, "vertices"); need(b, io, uint64_t(in) * 2, "indices");
        for (uint32_t k = 0; k < in; k++) if (rd<uint16_t>(b, io + 2 * size_t(k)) >= n) bad2++;
        if (uint64_t(io) + uint64_t(in) * 4 > b.size()) can4 = false; else for (uint32_t k = 0; k < in; k++) if (rd<uint32_t>(b, io + 4 * size_t(k)) >= n) bad4++; }
    bool f4 = (rd<uint32_t>(b, 12) & 8) != 0; bool ok2 = !bad2, ok4 = can4 && !bad4; if (!ok2 && !ok4) fail("Unexpected index layout"); indexSize = f4 ? (ok4 ? 4 : 2) : (ok2 ? 2 : 4);
    // 32-bit data read as 16-bit is full of zero high words but still "in range": prefer 32-bit if it is valid everywhere.
    if (ok2 && ok4) indexSize = 4;

    double dist[2] = {}; long cnt = 0; double wind = 0; auto bm = table(BONEMAP);
    for (int pass = 0; pass < 2; pass++) {
        if (pass) { if (!cnt) fail("2B's model has no skinned vertices"); viaBoneMap = dist[1] <= dist[0]; }
        for (uint32_t i = 0; i < ba.num; i++) { size_t o = ba.off + 28 * size_t(i); uint32_t g = rd<uint32_t>(b, o); int bs = rd<int32_t>(b, o + 4); uint32_t v0 = rd<uint32_t>(b, o + 8), i0 = rd<uint32_t>(b, o + 12), nv = rd<uint32_t>(b, o + 16), ni = rd<uint32_t>(b, o + 20);
            if (g >= vg.num) fail("Unexpected batch layout"); size_t q = vg.off + 48 * size_t(g); uint32_t vs = rd<uint32_t>(b, q + 16), es = rd<uint32_t>(b, q + 20), n = rd<uint32_t>(b, q + 32), in = rd<uint32_t>(b, q + 44);
            if (uint64_t(v0) + nv > n || uint64_t(i0) + ni > in) fail("Unexpected batch layout (range)");
            if (bs < 0 || vs != 28) continue; auto set = boneSet(uint32_t(bs)); maxBoneSet = std::max(maxBoneSet, set.size());
            size_t base = rd<uint32_t>(b, q) + size_t(v0) * vs, ex = rd<uint32_t>(b, q + 4) + size_t(v0) * es;
            if (!pass) { for (uint32_t k = 0; k < nv; k += 7) { int s = b[base + k * 28 + 20]; if (b[base + k * 28 + 24] < 200 || size_t(s) >= set.size()) continue; V3 P = v3(b, base + k * 28); int raw = set[s]; cnt++;
                    dist[0] += raw < int(bones.size()) ? std::min(1.0, len(P - bones[raw].pos)) : 1; uint32_t m = uint32_t(raw) < bm.num ? rd<uint32_t>(b, bm.off + 4 * size_t(raw)) : ~0u; dist[1] += m < bones.size() ? std::min(1.0, len(P - bones[m].pos)) : 1; } continue; }
            if (!normalOffset.count(g)) { int found = -1; for (uint32_t c = 0; c + 8 <= es && found < 0; c += 4) { int good = 0, tot = 0; for (uint32_t k = 0; k < nv && tot < 500; k++, tot++) { double L = 0; for (int a = 0; a < 3; a++) { double h = halfToFloat(rd<uint16_t>(b, ex + k * es + c + 2 * a)); L += h * h; } if (L > .9 && L < 1.1) good++; } if (tot && good > tot * 9 / 10) found = int(c); } normalOffset[g] = found; }
            int no = normalOffset[g]; long badW = 0; size_t first = verts.size();
            for (uint32_t k = 0; k < nv; k++) { SkinVert v; v.p = v3(b, base + k * 28); double sum = 0; for (int c = 0; c < 4; c++) { v.w[c] = b[base + k * 28 + 24 + c] / 255.0; sum += v.w[c]; int s = b[base + k * 28 + 20 + c]; v.bone[c] = size_t(s) < set.size() ? resolve(set[s]) : -1; if (v.w[c] > 0 && (v.bone[c] < 0 || v.bone[c] >= int(bones.size()))) badW++; } if (std::fabs(sum - 1) > .03) badW++;
                if (no >= 0) v.n = {halfToFloat(rd<uint16_t>(b, ex + k * es + no)), halfToFloat(rd<uint16_t>(b, ex + k * es + no + 2)), halfToFloat(rd<uint16_t>(b, ex + k * es + no + 4))}; verts.push_back(v); }
            if (badW > long(nv) / 20) fail("Unexpected vertex layout (skin weights)");
            // Triangle winding relative to the normals; indices may or may not be relative to the batch.
            if (no >= 0 && ni >= 3) { uint32_t lo = ~0u, io = rd<uint32_t>(b, q + 40); auto ix = [&](uint32_t k) { size_t a = io + size_t(i0 + k) * indexSize; return indexSize == 4 ? rd<uint32_t>(b, a) : uint32_t(rd<uint16_t>(b, a)); }; uint32_t hi = 0; for (uint32_t k = 0; k < ni; k++) { lo = std::min(lo, ix(k)); hi = std::max(hi, ix(k)); }
                uint32_t sub = v0 && lo >= v0 && hi >= nv ? v0 : 0; for (uint32_t k = 0; k + 2 < ni; k += 3) { uint32_t t[3]; bool in = true; for (int c = 0; c < 3; c++) { t[c] = ix(k + c) - sub; in &= t[c] < nv; } if (!in) continue; auto &A = verts[first + t[0]], &B = verts[first + t[1]], &C = verts[first + t[2]]; double d = dot(cross(B.p - A.p, C.p - A.p), A.n + B.n + C.n); wind += d > 0 ? 1 : d < 0 ? -1 : 0; } }
        }
    }
    winding = wind < 0 ? -1 : 1;
    logf("  mesh: %d skinned vertices, %d-bit indices, winding %+.0f, bone sets %s (%.3f / %.3f), max bone set %d", int(verts.size()), indexSize * 8, winding, viaBoneMap ? "via bone map" : "direct", dist[1] / cnt, dist[0] / cnt, int(maxBoneSet));
}
