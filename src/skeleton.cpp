#include "skeleton.h"
#include <set>
static std::vector<int> pathUp(const Wmb& w, int b) { std::vector<int> p; for (; b >= 0; b = w.bones[b].parent) p.push_back(b); return p; }
static int lca(const Wmb& w, int a, int b) { for (int x : pathUp(w, a)) if (w.isUnder(b, x)) return x; fail("2B's skeleton is not connected"); }
Rig detectRig(const Wmb& w, const std::map<std::string, int>& ov) {
    auto& B = w.bones; int n = int(B.size()); std::vector<double> use(n), sub(n);
    for (auto& v : w.verts) for (int c = 0; c < 4; c++) if (v.w[c] > 0 && v.bone[c] >= 0) use[v.bone[c]] += v.w[c];
    std::vector<int> cnt(n, 0); for (int i = n - 1; i >= 0; i--) { sub[i] += use[i]; if (use[i] > 0) cnt[i]++; if (B[i].parent >= 0) { sub[B[i].parent] += sub[i]; cnt[B[i].parent] += cnt[i]; } }
    // Joint path from an extremity to the root, then its two longest neighbouring segments = the limb.
    struct Limb { int a, b, c, tip; double l1, l2; };
    auto limb = [&](int tip) { auto p = pathUp(w, tip); Limb r{-1, -1, -1, tip, 0, 0}; double best = 0; for (size_t i = 0; i + 2 < p.size(); i++) { double l1 = len(B[p[i + 1]].pos - B[p[i]].pos), l2 = len(B[p[i + 2]].pos - B[p[i + 1]].pos); double s = std::min(l1, l2); if (s > best) { best = s; r = {p[i + 2], p[i + 1], p[i], tip, l2, l1}; } } return r; };
    // Search all skinned bones, longest limb first by reach: feet are lowest, hands are farthest along an arm.
    auto extremity = [&](int side, bool foot) { int best = -1; double bs = -1e9; for (int i = 0; i < n; i++) { if (use[i] <= 0) continue; auto& p = B[i].pos; if (p.x * side < 0.02) continue; Limb l = limb(i); double lo = foot ? .28 : .15; if (l.a < 0 || B[l.a].pos.x * side < .03 || std::min(l.l1, l.l2) < lo) continue;
            V3 d = B[l.c].pos - B[l.a].pos; bool down = -d.y > 0.95 * len(d); if (foot != (down && B[l.a].pos.y < 1.1 && B[l.c].pos.y < .3)) continue;
            if (!foot && B[l.a].pos.y < 1.0) continue; double s = foot ? -p.y : len(p - B[l.a].pos); if (s > bs) { bs = s; best = i; } } return best; };
    Rig r; auto& M = r.bone; int tipF[2], tipH[2]; Limb leg[2], arm[2];
    for (int s = 0; s < 2; s++) { int sg = s ? -1 : 1; tipF[s] = extremity(sg, true); tipH[s] = extremity(sg, false); if (tipF[s] < 0 || tipH[s] < 0) fail(std::string("Could not recognise 2B's ") + (tipF[s] < 0 ? "legs" : "arms")); leg[s] = limb(tipF[s]); arm[s] = limb(tipH[s]); }
    // Facing: toes are in front of ankles. Up x forward = left in the game's right-handed space.
    double fz = 0; for (int s = 0; s < 2; s++) { double za = 0; int c = 0; for (int i = 0; i < n; i++) if (i != leg[s].c && use[i] > 0 && w.isUnder(i, leg[s].c)) { za += B[i].pos.z - B[leg[s].c].pos.z; c++; } if (c) fz += za / c; }
    double vz = 0, vc = 0; for (auto& v : w.verts) for (int s = 0; s < 2; s++) if (v.w[0] > .5 && v.bone[0] >= 0 && w.isUnder(v.bone[0], leg[s].c)) { vz += v.p.z - B[leg[s].c].pos.z; vc++; } if (std::fabs(fz) < .02 && vc) fz = vz / vc;
    r.facing = fz < 0 ? -1 : 1;
    int hips = lca(w, leg[0].a, leg[1].a), chest = lca(w, arm[0].a, arm[1].a); r.root = lca(w, hips, chest); M["hips"] = hips;
    if (chest == r.root) fail("Could not recognise 2B's spine");
    for (int b : pathUp(w, chest)) { if (b == r.root) break; r.spine.insert(r.spine.begin(), b); }
    for (int s = 0; s < 2; s++) { bool left = (s == 0) == (r.facing > 0); std::string L = left ? "left" : "right"; auto &a = arm[s], &l = leg[s];
        M[L + "UpperArm"] = a.a; M[L + "LowerArm"] = a.b; M[L + "Hand"] = a.c; M[L + "UpperLeg"] = l.a; M[L + "LowerLeg"] = l.b; M[L + "Foot"] = l.c;
        auto up = pathUp(w, a.a); int sh = -1; for (int b : up) { if (b == chest) break; if (b != a.a) sh = b; } if (sh >= 0) M[L + "Shoulder"] = sh;
        int toe = -1; double bz = .01; for (int c : w.kids[l.c]) { double z = (B[c].pos.z - B[l.c].pos.z) * r.facing; if (sub[c] > 0 && z > bz) { bz = z; toe = c; } } if (toe >= 0) M[L + "Toes"] = toe;
        // Fingers: skinned chains below the hand.
        std::vector<std::vector<int>> chains; std::set<int> used;
        std::vector<int> leaves; for (int i = 0; i < n; i++) if (i != a.c && use[i] > 0 && w.isUnder(i, a.c)) { bool leaf = true; for (int k : w.kids[i]) if (sub[k] > 0) leaf = false; if (leaf) leaves.push_back(i); }
        for (int f : leaves) { std::vector<int> c; for (int b : pathUp(w, f)) { if (b == a.c) break; c.insert(c.begin(), b); } if (c.size() >= 2 && len(B[c.back()].pos - B[a.c].pos) > .05) chains.push_back(c); }
        std::sort(chains.begin(), chains.end(), [](auto& x, auto& y) { return x.size() > y.size(); }); std::vector<std::vector<int>> fin;
        for (auto& c : chains) { std::vector<int> k; if (c.size() > 3) k.assign(c.end() - 3, c.end()); else k = c; bool ov2 = false; for (int b : k) ov2 |= used.count(b) > 0; if (ov2) { k.clear(); for (int b : c) if (!used.count(b)) k.push_back(b); if (k.size() < 2) continue; } for (int b : k) used.insert(b); fin.push_back(k); }
        if (fin.size() == 5) { V3 ax = norm(B[a.c].pos - B[a.b].pos); auto along = [&](auto& c) { return dot(B[c[0]].pos - B[a.c].pos, ax); }; std::sort(fin.begin(), fin.end(), [&](auto& x, auto& y) { return along(x) < along(y); });
            V3 th = B[fin[0][0]].pos; std::sort(fin.begin() + 1, fin.end(), [&](auto& x, auto& y) { return len(B[x[0]].pos - th) < len(B[y[0]].pos - th); });
            const char* nm[5] = {"Thumb", "Index", "Middle", "Ring", "Little"}; for (int f = 0; f < 5; f++) { const char* seg[3] = {f ? "Proximal" : "Metacarpal", f ? "Intermediate" : "Proximal", "Distal"}; for (size_t k = 0; k < fin[f].size(); k++) M[L + nm[f] + seg[k]] = fin[f][k]; } }
        else logf("  note: found %d finger chains on the %s hand (expected 5); fingers follow the hand", int(fin.size()), L.c_str());
    }
    // Neck/head: follow the central chain that carries the face and hair.
    int neck = -1; double bs = 0; for (int c : w.kids[chest]) { if (w.isUnder(arm[0].a, c) || w.isUnder(arm[1].a, c) || std::fabs(B[c].pos.x) > .03) continue; double top = -1; for (int i = 0; i < n; i++) if (use[i] > 0 && w.isUnder(i, c)) top = std::max(top, B[i].pos.y); double s = top > B[arm[0].a].pos.y ? sub[c] : 0; if (s > bs) { bs = s; neck = c; } }
    if (neck < 0) fail("Could not recognise 2B's neck");
    int head = neck; r.neckToHead = {neck};
    for (;;) { int nx = -1; for (int c : w.kids[head]) if (sub[c] > .6 * sub[neck] && cnt[c] > cnt[head] / 2 && std::fabs(B[c].pos.x) < .02 && B[c].pos.y > B[head].pos.y + .015 && B[c].pos.y - B[neck].pos.y < .2) nx = c; if (nx < 0) break; head = nx; r.neckToHead.push_back(head); }
    if (head == neck) fail("Could not recognise 2B's head"); M["neck"] = neck; M["head"] = head;
    for (auto& [k, v] : ov) if (v >= 0 && v < n) { M[k] = v; logf("  override: %s = bone %d", k.c_str(), v); }
    for (int i = 0; i < n; i++) { std::string tag; for (auto& [k, v] : M) if (v == i) tag += " " + k; for (int s : r.spine) if (s == i) tag += " [spine]"; logf("    bone %3d id %4d parent %3d  (%.3f %.3f %.3f) rot (%.2f %.2f %.2f) use %.0f%s", i, B[i].id, B[i].parent, B[i].pos.x, B[i].pos.y, B[i].pos.z, B[i].euler.x, B[i].euler.y, B[i].euler.z, use[i], tag.c_str()); }
    return r;
}
