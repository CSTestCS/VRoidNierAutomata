#include "convert.h"
#include "archive.h"
#include "physics.h"
#include "skeleton.h"
#include "texture.h"
#include <set>
#include <unordered_map>
namespace {
struct Vtx { V3 p, n; double u, v; int b[4]; double w[4]; };
struct Mesh { int material; std::vector<Vtx> v; std::vector<uint32_t> i; };

void setWeights(Vtx& x, const std::map<int, double>& m) {
    std::vector<std::pair<double, int>> s; for (auto [b, w] : m) if (w > 1e-4) s.push_back({w, b}); std::sort(s.rbegin(), s.rend()); if (s.size() > 4) s.resize(4);
    double t = 0; for (auto& q : s) t += q.first; for (int c = 0; c < 4; c++) { x.b[c] = c < int(s.size()) ? s[c].second : -1; x.w[c] = c < int(s.size()) ? s[c].first / t : 0; }
}
Vtx mix(const Vtx& a, const Vtx& b, double t) {
    Vtx r; r.p = a.p * (1 - t) + b.p * t; r.n = norm(a.n * (1 - t) + b.n * t); r.u = a.u * (1 - t) + b.u * t; r.v = a.v * (1 - t) + b.v * t;
    std::map<int, double> m; for (int c = 0; c < 4; c++) { if (a.w[c] > 0) m[a.b[c]] += a.w[c] * (1 - t); if (b.w[c] > 0) m[b.b[c]] += b.w[c] * t; } setWeights(r, m); return r;
}

// ---- Fitting the avatar onto 2B's skeleton ---------------------------------------------------
struct Fit { std::vector<V3> newPos; std::vector<char> moved; std::vector<Mesh> meshes; };

Fit fitAvatar(const Wmb& w, const Rig& rig, const Avatar& a, const Settings& st, const ClothChains& cloth) {
    auto& B = w.bones; auto& M = rig.bone; auto T = [&](const std::string& n) { auto i = M.find(n); return i == M.end() ? -1 : i->second; };
    int nn = int(a.parent.size()); std::vector<std::string> humanOf(nn), nearest(nn); for (auto& [k, v] : a.human) humanOf[v] = k;
    std::vector<int> order; for (int i = 0; i < nn; i++) { int k = i; while (k >= 0 && humanOf[k].empty()) k = a.parent[k]; nearest[i] = k >= 0 ? humanOf[k] : "hips"; }
    auto parentHuman = [&](const std::string& h) { int k = a.parent[a.human.at(h)]; return k < 0 ? std::string() : (nearest[k] == "hips" && h == "hips" ? std::string() : nearest[k]); };
    std::vector<std::string> hs; std::set<std::string> done;                                         // parents first
    std::function<void(const std::string&, int)> visit = [&](const std::string& h, int d) { if (done.count(h) || d > 64) return; auto p = parentHuman(h); if (!p.empty() && p != h) visit(p, d + 1); if (done.insert(h).second) hs.push_back(h); };
    visit("hips", 0); for (auto& [k, v] : a.human) visit(k, 0);

    // Which 2B bone carries each avatar bone.
    std::map<std::string, int> carry; for (auto& h : hs) carry[h] = T(h);
    std::vector<std::string> sp; for (auto n : {"spine", "chest", "upperChest"}) if (a.human.count(n)) sp.push_back(n);
    int nt = int(rig.spine.size()), ns = int(sp.size());
    for (int k = 0; k < ns; k++) carry[sp[k]] = rig.spine[ns == 1 ? nt - 1 : int(std::lround(double(k) * (nt - 1) / (ns - 1)))];
    for (auto& h : hs) if (carry[h] < 0) { auto p = parentHuman(h); carry[h] = p.empty() ? M.at("hips") : carry[p]; }

    double ground2B = 1e9, near2B[3] = {-1e9, -1e9, -1e9};                                          // top of head within 6 cm / 12 cm / any distance of the head's axis
    auto crown = [](const double* c) { return c[0] > -1e8 ? c[0] : c[1] > -1e8 ? c[1] : c[2]; }; auto top = [](double* c, V3 p, V3 h) { double d = std::hypot(p.x - h.x, p.z - h.z); for (int k = d < .06 ? 0 : d < .12 ? 1 : 2; k < 3; k++) c[k] = std::max(c[k], p.y); };
    V3 head2B = B[M.at("head")].pos;
    for (auto& v : w.verts) { int b = v.bone[0]; if (b < 0) continue; if (w.isUnder(b, M.at("leftFoot")) || w.isUnder(b, M.at("rightFoot"))) ground2B = std::min(ground2B, v.p.y);
        if (w.isUnder(b, M.at("head"))) top(near2B, v.p, head2B); }
    double crown2B = crown(near2B);
    double target = (crown2B - ground2B) * st.heightMultiplier; if (!(target > .5 && target < 4)) fail("Could not measure 2B's height");

    struct Src { const AvatarMesh* m; std::vector<uint32_t> keep, idx; }; std::vector<Src> src;            // drop unreferenced vertices
    for (auto& m : a.meshes) { Src s; s.m = &m; std::vector<uint32_t> re(m.v.size(), ~0u); for (auto i : m.i) { if (re[i] == ~0u) { re[i] = uint32_t(s.keep.size()); s.keep.push_back(i); } s.idx.push_back(re[i]); } if (!s.idx.empty()) src.push_back(std::move(s)); }

    double scale = 1; { double lo = 1e9; for (auto& s : src) for (auto k : s.keep) lo = std::min(lo, s.m->v[k].p.y); double h = a.nodePos[a.human.at("head")].y - lo; if (h > .01) scale = target * .88 / h; }
    double f = rig.facing; std::map<std::string, V3> A, P; std::map<std::string, M3> D; double measured = 0;
    auto bonePos = [&](const char* s, const std::string& n) { return B[M.at(s + n)].pos; };
    auto pose = [&](const AvatarVertex& v) { V3 p0{v.p.x * f * scale, v.p.y * scale, v.p.z * f * scale}, r; for (int c = 0; c < 4; c++) if (v.weight[c] > 0) { auto& h = nearest[v.joint[c]]; r = r + (P[h] + D[h] * (p0 - A[h])) * v.weight[c]; } return r; };
    for (int iter = 0; iter < 4; iter++) {
        A.clear(); P.clear(); D.clear(); for (auto& h : hs) { V3 p = a.nodePos[a.human.at(h)]; A[h] = V3{p.x * f, p.y, p.z * f} * scale; }
        for (auto& h : hs) {
            auto ph = parentHuman(h); if (ph.empty()) { V3 q = B[M.at("hips")].pos; P[h] = {q.x, A[h].y, q.z}; D[h] = M3{}; continue; }
            M3 up = D[ph]; P[h] = P[ph] + up * (A[h] - A[ph]); D[h] = up;
            std::string side = h.rfind("left", 0) == 0 ? "left" : h.rfind("right", 0) == 0 ? "right" : ""; if (side.empty()) continue; std::string part = h.substr(side.size());
            static const std::map<std::string, std::string> next = {{"UpperArm", "LowerArm"}, {"LowerArm", "Hand"}, {"UpperLeg", "LowerLeg"}, {"LowerLeg", "Foot"}};
            std::string nx; if (next.count(part)) nx = next.at(part);
            else for (auto fn : {"Thumb", "Index", "Middle", "Ring", "Little"}) { std::string F = fn; if (part.rfind(F, 0)) continue; if (F == "Thumb") nx = part == "ThumbMetacarpal" ? "ThumbProximal" : part == "ThumbProximal" ? "ThumbDistal" : ""; else nx = part == F + "Proximal" ? F + "Intermediate" : part == F + "Intermediate" ? F + "Distal" : ""; }
            if (part == "Foot" || part == "Toes") { D[h] = M3{}; continue; }                            // soles stay flat
            if (part == "Hand") {
                std::string l = side; bool ok = true; for (auto n : {"MiddleProximal", "IndexProximal", "LittleProximal"}) ok &= a.human.count(l + n) && M.count(l + n); if (!ok) continue;
                auto frame = [&](V3 o, V3 mid, V3 ix, V3 li) { V3 x = norm(mid - o), y = norm(cross(x, ix - li)), z = cross(x, y); M3 r; double* m[3] = {r.m[0], r.m[1], r.m[2]}; V3 c[3] = {x, y, z}; for (int k = 0; k < 3; k++) { m[0][k] = c[k].x; m[1][k] = c[k].y; m[2][k] = c[k].z; } return r; };
                M3 Fa = frame(A[h], A[l + "MiddleProximal"], A[l + "IndexProximal"], A[l + "LittleProximal"]), Fb = frame(bonePos(side.c_str(), "Hand"), bonePos(side.c_str(), "MiddleProximal"), bonePos(side.c_str(), "IndexProximal"), bonePos(side.c_str(), "LittleProximal"));
                D[h] = Fb * Fa.t();
                V3 ax = norm(P[h] - P[ph]); M3 R = D[h] * up.t(); V3 e = norm(cross(ax, std::fabs(ax.y) < .9 ? V3{0, 1, 0} : V3{1, 0, 0})), g = R * e; g = norm(g - ax * dot(g, ax)); double tw = std::atan2(dot(cross(e, g), ax), dot(e, g));
                if (std::fabs(tw) < 1.8) D[ph] = axisAngle(ax, tw / 2) * D[ph];                         // share wrist twist with the forearm
                continue;
            }
            if (!nx.empty() && a.human.count(side + nx) && M.count(h) && M.count(side + nx) && M.at(h) != M.at(side + nx)) D[h] = minRot(up * (A[side + nx] - A[h]), bonePos(side.c_str(), nx) - bonePos(side.c_str(), part)) * up;
        }
        double lo = 1e9, near[3] = {-1e9, -1e9, -1e9}; V3 hd = P["head"];
        for (auto& s : src) for (auto k : s.keep) { auto& v = s.m->v[k]; V3 p = pose(v); auto& h = nearest[v.joint[0] >= 0 ? v.joint[0] : 0]; if (h.find("Foot") != std::string::npos || h.find("Toes") != std::string::npos) lo = std::min(lo, p.y); if (h == "head") top(near, p, hd); }
        double hi = crown(near);
        if (lo > 1e8 || hi < -1e8) fail("Could not measure the avatar's height (no skinned head or feet)");
        measured = hi - lo; for (auto& [k, p] : P) p.y += ground2B - lo;
        if (std::fabs(measured - target) < 1e-4) break;
        if (iter < 3) scale *= target / measured;
    }
    logf("  height: 2B %.3f m, avatar %.3f m (scale %.4f)", crown2B - ground2B, measured, scale);

    Fit out; out.newPos.resize(B.size()); out.moved.assign(B.size(), 0); std::map<int, V3> want;
    for (auto& h : hs) { int b = carry[h]; if (h != "hips" && (T(h) == b || std::find(sp.begin(), sp.end(), h) != sp.end()) && !want.count(b)) want[b] = P[h]; }
    auto spread = [&](V3 from, const std::vector<int>& chain) { V3 prev = from; for (size_t i = 0; i < chain.size(); i++) { if (want.count(chain[i])) { prev = want[chain[i]]; continue; } size_t j = i; while (j < chain.size() && !want.count(chain[j])) j++; if (j == chain.size()) break; prev = prev + (want[chain[j]] - prev) * (1.0 / double(j - i + 1)); want[chain[i]] = prev; } };
    spread(P["hips"], rig.spine); if (a.human.count("neck")) spread(P["neck"], rig.neckToHead); else spread(P[sp.back()], rig.neckToHead);
    want.erase(M.at("hips")); want.erase(rig.root);                                                       // these carry the animated body height: keep

    // Physics: gather the avatar's swinging parts, then lay 2B's simulated chains along them.
    double legY = (P["leftUpperLeg"].y + P["rightUpperLeg"].y) / 2; auto nodeAt = [&](int n) { auto& h = nearest[n]; V3 p = a.nodePos[n]; return P[h] + D[h] * (V3{p.x * f, p.y, p.z * f} * scale - A[h]); };
    std::vector<int> strandOf(nn, -1); std::vector<char> skirtNode(nn, 0); std::vector<Strand> strands; std::vector<std::vector<int>> nk(nn); for (int i = 0; i < nn; i++) if (a.parent[i] >= 0) nk[a.parent[i]].push_back(i);
    for (int i = 0; i < nn; i++) { if (!a.spring[i] || (a.parent[i] >= 0 && a.spring[a.parent[i]])) continue; auto& h = nearest[i]; bool hair = h == "head", low = h == "hips" || h == "spine" || h == "leftUpperLeg" || h == "rightUpperLeg"; if (!hair && !low) continue;
        std::vector<int> all{i}; for (size_t k = 0; k < all.size(); k++) for (int c : nk[all[k]]) if (a.spring[c]) all.push_back(c);
        if (low) { double y = 1e9; for (int k : all) y = std::min(y, nodeAt(k).y); for (int k : all) skirtNode[k] = y < legY + .02; continue; }
        std::map<int, std::pair<double, int>> reach; for (size_t k = all.size(); k-- > 0;) { auto& r = reach[all[k]]; r = {0, -1}; for (int c : nk[all[k]]) if (a.spring[c]) { double q = reach[c].first + len(nodeAt(c) - nodeAt(all[k])); if (q > r.first) r = {q, c}; } }       // longest branch = centre line
        Strand s; for (int k = i; k >= 0; k = reach[k].second) s.line.push_back(nodeAt(k)); for (int k : all) strandOf[k] = int(strands.size()); strands.push_back(s); }
    std::vector<V3> tip(strands.size()); std::vector<double> far(strands.size()); std::vector<V3> skirtVerts;
    for (auto& s : src) for (auto k : s.keep) { auto& v = s.m->v[k]; V3 p = pose(v); double sk = 0; for (int c = 0; c < 4; c++) if (v.weight[c] > 0) { int j = v.joint[c], q = strandOf[j]; if (skirtNode[j]) sk += v.weight[c]; if (q < 0) continue; strands[q].verts += v.weight[c]; auto& l = strands[q].line; V3 e = p - l.back(); double d = l.size() > 1 ? dot(e, norm(l.back() - l[l.size() - 2])) : len(e); if (v.weight[c] > .3 && d > far[q]) { far[q] = d; tip[q] = l.size() > 1 ? l.back() + norm(l.back() - l[l.size() - 2]) * d : p; } } if (sk > .5) skirtVerts.push_back(p); }
    for (size_t q = 0; q < strands.size(); q++) if (far[q] > .005) strands[q].line.push_back(tip[q]);           // hair continues past its last joint
    if (skirtVerts.size() > 6000) { std::vector<V3> t; for (size_t k = 0; k < skirtVerts.size(); k += skirtVerts.size() / 3000) t.push_back(skirtVerts[k]); skirtVerts = t; }
    HairFit hf = fitHair(w, cloth.hair, strands); SkirtFit sf = fitSkirt(w, cloth.skirt, B[M.at("hips")].pos, P["hips"], skirtVerts); bool skirtSim = !sf.joints.empty(); int nh = 0;
    for (size_t c = 0; c < cloth.hair.size(); c++) for (size_t k = 0; k < hf.joints[c].size(); k++) want[cloth.hair[c][k]] = hf.joints[c][k];
    if (skirtSim) for (size_t c = 0; c < cloth.skirt.size(); c++) for (size_t k = 0; k < cloth.skirt[c].size(); k++) want[cloth.skirt[c][k]] = sf.joints[c][k];
    for (int c : hf.chainOf) nh += c >= 0; logf("  physics: %d of %d hair strands simulated, skirt %s", nh, int(strands.size()), skirtSim ? "simulated" : skirtVerts.empty() ? "not present" : "follows the legs");
    for (size_t i = 0; i < B.size(); i++) { if (want.count(int(i))) { out.newPos[i] = want[int(i)]; out.moved[i] = 1; } else out.newPos[i] = B[i].parent < 0 ? B[i].pos : out.newPos[B[i].parent] + B[B[i].parent].rest * B[i].local; }
    for (auto n : {"UpperArm", "LowerArm", "UpperLeg", "LowerLeg"}) { auto L = std::string("left") + n; auto nx = std::string(n) == "UpperArm" ? "leftLowerArm" : std::string(n) == "LowerArm" ? "leftHand" : std::string(n) == "UpperLeg" ? "leftLowerLeg" : "leftFoot"; logf("  %s length: 2B %.3f, avatar %.3f", n, len(B[T(L)].pos - B[T(nx)].pos), len(P[L] - P[nx])); }

    // Skin weights. Loose parts (hair, skirts) follow the body so they do not cut through it.
    auto wp = [&](const std::string& h) { return P.count(h) ? P[h] : P["hips"]; };
    double neckY = a.human.count("neck") ? wp("neck").y : wp("head").y - .08, hipY = (wp("leftUpperLeg").y + wp("rightUpperLeg").y) / 2, kneeY = (wp("leftLowerLeg").y + wp("rightLowerLeg").y) / 2, hipX = wp("hips").x, legSign = wp("leftUpperLeg").x > wp("rightUpperLeg").x ? 1 : -1;
    int chest = rig.spine.back();
    for (auto& s : src) { Mesh m; m.material = s.m->material; m.i = std::move(s.idx); m.v.reserve(s.keep.size());
        for (auto k : s.keep) { auto& v = s.m->v[k]; Vtx x{}; x.p = pose(v); x.u = v.u; x.v = v.v; std::map<int, double> W;
            for (int c = 0; c < 4; c++) if (v.weight[c] > 0) { int j = v.joint[c]; auto& h = nearest[j]; double q = v.weight[c]; x.n = x.n + D[h] * V3{v.n.x * f, v.n.y, v.n.z * f} * q; bool loose = humanOf[j].empty();
                int sd = strandOf[j], ch = sd >= 0 ? hf.chainOf[sd] : -1;
                if (ch >= 0) { double t = along(strands[sd].line, x.p), g = smooth(0, .3, t); W[carry["head"]] += q * (1 - g); addChain(W, cloth.hair[ch], t, q * g); }      // roots stay on the scalp
                else if (skirtNode[j] && skirtSim) { double g = smooth(0, .15, (sf.top - x.p.y) / (sf.top - sf.bottom)); W[carry["hips"]] += q * (1 - g); sf.weights(W, x.p, q * g); }
                else if (loose && h == "head" && x.p.y < neckY) { double t = smooth(neckY, neckY - .25, x.p.y); W[chest] += q * t; W[carry[h]] += q * (1 - t); }
                else if (loose && (h == "hips" || skirtNode[j]) && x.p.y < hipY) { double t = .8 * smooth(hipY, kneeY, x.p.y), l = smooth(-.08, .08, (x.p.x - hipX) * legSign); W[carry["leftUpperLeg"]] += q * t * l; W[carry["rightUpperLeg"]] += q * t * (1 - l); W[carry[h]] += q * (1 - t); }
                else W[carry[h]] += q; }
            x.n = norm(x.n); setWeights(x, W); m.v.push_back(x); }
        out.meshes.push_back(std::move(m)); }
    return out;
}

// ---- Transparency ----------------------------------------------------------------------------
// The character shader is opaque, so eyelashes, hair tips, lace etc. are cut out as real geometry.
struct AlphaMap {
    int w, h; bool ru, rv; double cut; std::vector<uint8_t> a; std::vector<uint32_t> sat;
    AlphaMap(const Image& im, const AvatarMaterial& m) : w(im.w), h(im.h), ru(m.repeatU), rv(m.repeatV), cut(m.cutoff * 255), a(size_t(w) * h), sat(size_t(w + 1) * (h + 1)) {
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { size_t k = size_t(y) * w + x; a[k] = uint8_t(im.rgba[k * 4 + 3] * m.color[3] + .5); sat[size_t(y + 1) * (w + 1) + x + 1] = (a[k] >= cut) + sat[size_t(y) * (w + 1) + x + 1] + sat[size_t(y + 1) * (w + 1) + x] - sat[size_t(y) * (w + 1) + x]; } }
    static int wrap(int v, int n, bool r) { return r ? ((v % n) + n) % n : std::clamp(v, 0, n - 1); }
    double at(double u, double v) const { double x = std::clamp(u * w - .5, -1e8, 1e8), y = std::clamp(v * h - .5, -1e8, 1e8); int x0 = int(std::floor(x)), y0 = int(std::floor(y)); double tx = x - x0, ty = y - y0; auto g = [&](int X, int Y) { return double(a[size_t(wrap(Y, h, rv)) * w + wrap(X, w, ru)]); };
        return (g(x0, y0) * (1 - tx) + g(x0 + 1, y0) * tx) * (1 - ty) + (g(x0, y0 + 1) * (1 - tx) + g(x0 + 1, y0 + 1) * tx) * ty - cut; }
    // 1 = all solid, 0 = all clear, -1 = mixed
    int classify(double u0, double v0, double u1, double v1) const {
        double bu = ru ? std::floor(u0) : 0, bv = rv ? std::floor(v0) : 0; int x0 = int(std::floor(std::clamp((u0 - bu) * w - 1, -2.0, w + 2.0))), y0 = int(std::floor(std::clamp((v0 - bv) * h - 1, -2.0, h + 2.0))); double X1 = (u1 - bu) * w + 1, Y1 = (v1 - bv) * h + 1; int x1, y1;
        if (x0 < 0 || X1 >= w) { if (ru) { x0 = 0; x1 = w - 1; } else { x0 = std::clamp(x0, 0, w - 1); x1 = int(std::clamp(X1, 0.0, w - 1.0)); } } else x1 = int(X1);
        if (y0 < 0 || Y1 >= h) { if (rv) { y0 = 0; y1 = h - 1; } else { y0 = std::clamp(y0, 0, h - 1); y1 = int(std::clamp(Y1, 0.0, h - 1.0)); } } else y1 = int(Y1);
        auto S = [&](int x, int y) { return sat[size_t(y) * (w + 1) + x]; }; uint32_t n = S(x1 + 1, y1 + 1) - S(x0, y1 + 1) - S(x1 + 1, y0) + S(x0, y0), all = uint32_t(x1 - x0 + 1) * uint32_t(y1 - y0 + 1); return n == all ? 1 : n == 0 ? 0 : -1; }
};
void cutOut(Mesh& m, const AlphaMap& am) {
    double cell = 5; std::vector<Vtx> v0 = m.v; std::vector<uint32_t> out;
    for (int attempt = 0; attempt < 5; attempt++, cell *= 2) {
        m.v = v0; out.clear(); std::unordered_map<uint64_t, uint32_t> mid, edge; bool over = false;
        auto key = [](uint32_t a, uint32_t b) { return a < b ? uint64_t(a) << 32 | b : uint64_t(b) << 32 | a; };
        auto split = [&](uint32_t a, uint32_t b) { auto k = key(a, b); auto i = mid.find(k); if (i != mid.end()) return i->second; uint32_t id = uint32_t(m.v.size()); Vtx x = mix(m.v[std::min(a, b)], m.v[std::max(a, b)], .5); m.v.push_back(x); mid[k] = id; return id; };
        auto crossing = [&](uint32_t a, uint32_t b) { if (a > b) std::swap(a, b); auto k = key(a, b); auto i = edge.find(k); if (i != edge.end()) return i->second; double x = am.at(m.v[a].u, m.v[a].v), y = am.at(m.v[b].u, m.v[b].v); uint32_t id = uint32_t(m.v.size()); Vtx q = mix(m.v[a], m.v[b], std::clamp(x / (x - y), .001, .999)); m.v.push_back(q); edge[k] = id; return id; };
        std::vector<std::array<uint32_t, 3>> st;
        for (size_t k = 0; k < m.i.size() && !over; k += 3) { st.push_back({m.i[k], m.i[k + 1], m.i[k + 2]});
            while (!st.empty()) { auto t = st.back(); st.pop_back(); if (out.size() > 900000) { over = true; break; } auto &A = m.v[t[0]], &B = m.v[t[1]], &C = m.v[t[2]];
                int c = am.classify(std::min({A.u, B.u, C.u}), std::min({A.v, B.v, C.v}), std::max({A.u, B.u, C.u}), std::max({A.v, B.v, C.v})); if (c == 0) continue; if (c == 1) { out.insert(out.end(), t.begin(), t.end()); continue; }
                auto el = [&](const Vtx& a, const Vtx& b) { return std::hypot((a.u - b.u) * am.w, (a.v - b.v) * am.h); }; double l[3] = {el(A, B), el(B, C), el(C, A)}; int e = l[0] >= l[1] && l[0] >= l[2] ? 0 : l[1] >= l[2] ? 1 : 2;
                if (l[e] > cell) { uint32_t a = t[e], b = t[(e + 1) % 3], d = t[(e + 2) % 3], q = split(a, b); st.push_back({a, q, d}); st.push_back({q, b, d}); continue; }
                bool in[3]; int n = 0; for (int i = 0; i < 3; i++) { in[i] = am.at(m.v[t[i]].u, m.v[t[i]].v) >= 0; n += in[i]; } if (n == 0) continue; if (n == 3) { out.insert(out.end(), t.begin(), t.end()); continue; }
                int o = 0; while (in[o] != (n == 1)) o++; uint32_t a = t[o], b = t[(o + 1) % 3], d = t[(o + 2) % 3], ab = crossing(a, b), ad = crossing(a, d);
                if (n == 1) out.insert(out.end(), {a, ab, ad}); else out.insert(out.end(), {ab, b, d, ab, d, ad}); } }
        st.clear(); if (!over) break;
    }
    m.i = out;
}

// ---- Animation files -------------------------------------------------------------------------
// Tracks that store an absolute joint offset for a bone we moved must move with it.
double pg2f(uint16_t h) { int e = h >> 9 & 63, m = h & 511; double v = e ? std::ldexp(512 + m, e - 56) : 0; return h & 0x8000 ? -v : v; }     // 1-6-9 half, bias 47
uint16_t f2pg(double f) { uint16_t s = f < 0 ? 0x8000 : 0; f = std::fabs(f); if (f < 1e-9) return s; int e; std::frexp(f, &e); e = e - 1 + 47; int m = int(std::lround(std::ldexp(f, 56 - e))); if (m >= 1024) { m /= 2; e++; } return e <= 0 ? s : e > 62 ? s | (62 << 9 | 511) : uint16_t(s | e << 9 | (m & 511)); }
int patchMotion(Bytes& b, const std::map<int, std::pair<V3, V3>>& move) {                             // id -> old local, new local
    if (b.size() < 44 || memcmp(b.data(), "mot", 3)) return 0; uint32_t ro = rd<uint32_t>(b, 12), rn = rd<uint32_t>(b, 16); if (rn > 100000 || uint64_t(ro) + uint64_t(rn) * 12 > b.size()) return 0;
    uint32_t first = ~0u; for (uint32_t i = 0; i < rn; i++) if (b[ro + 12 * i + 3] >= 1 && b[ro + 12 * i + 3] <= 8) first = std::min(first, rd<uint32_t>(b, ro + 12 * i + 8));
    bool curves = first != ~0u && first >= ro + rn * 12 - 12 && first <= ro + rn * 12 + 32; int n = 0;
    for (uint32_t i = 0; i < rn; i++) { size_t r = ro + 12 * size_t(i); auto it = move.find(rd<int16_t>(b, r)); int axis = b[r + 2], type = b[r + 3]; if (it == move.end() || axis > 2) continue;
        auto ax = [&](V3 v) { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; }; double o = ax(it->second.first), d = ax(it->second.second) - o; auto addF = [&](size_t p) { wr<float>(b, p, float(rd<float>(b, p) + d)); };
        if (type == 0) { addF(r + 8); n++; continue; } if (!curves || type > 8) continue; size_t p = rd<uint32_t>(b, r + 8); uint32_t cnt = rd<uint16_t>(b, r + 4);
        if (type == 1) { need(b, p, 4ull * cnt, "animation"); for (uint32_t k = 0; k < cnt; k++) addF(p + 4 * k); }
        else if (type == 4) { need(b, p, 16ull * cnt, "animation"); for (uint32_t k = 0; k < cnt; k++) addF(p + 16 * k + 4); }
        else if (type == 2 || type == 5) addF(p);
        else { uint16_t h = rd<uint16_t>(b, p); double x = pg2f(h), y = halfToFloat(h); wr<uint16_t>(b, p, std::fabs(x - o) <= std::fabs(y - o) || !std::isfinite(y) ? f2pg(x + d) : floatToHalf(y + d)); }
        n++; }
    return n;
}

// ---- Texture archive (WTA index in .dat, WTP pixels in .dtt) ----------------------------------
struct Wta {
    struct Tex { uint32_t off, size, flags, id; uint32_t info[5]; }; Bytes head; std::vector<Tex> t; Bytes& wtp; bool info;
    Wta(const Bytes& b, Bytes& p) : head(b.begin(), b.begin() + std::min<size_t>(b.size(), 12)), wtp(p) {
        if (b.size() < 32 || memcmp(b.data(), "WTB", 3)) fail("Unexpected texture index layout"); uint32_t n = rd<uint32_t>(b, 8), o[5]; for (int k = 0; k < 5; k++) o[k] = rd<uint32_t>(b, 12 + 4 * k); info = o[4] != 0; if (!o[0] || !o[1] || !o[3] || n > 10000) fail("Unexpected texture index layout");
        for (uint32_t i = 0; i < n; i++) { Tex x{}; x.off = rd<uint32_t>(b, o[0] + 4 * i); x.size = rd<uint32_t>(b, o[1] + 4 * i); x.flags = o[2] ? rd<uint32_t>(b, o[2] + 4 * i) : 0x20000020; x.id = rd<uint32_t>(b, o[3] + 4 * i); if (info) for (int k = 0; k < 5; k++) x.info[k] = rd<uint32_t>(b, o[4] + 20 * i + 4 * k); t.push_back(x); } }
    const Tex* byId(uint32_t id) const { for (auto& x : t) if (x.id == id) return &x; return nullptr; }
    uint32_t add(const Image& im, const Tex* like) {
        static const int fm[] = {71, 72, 77, 78}; Tex x{}; int f = 71; if (like) { x = *like; if (info && std::find(fm, fm + 4, int(like->info[0])) != fm + 4) f = int(like->info[0]); else if (wtp.size() >= size_t(like->off) + 128 && !memcmp(&wtp[like->off + 84], "DXT5", 4)) f = 77; }
        else { for (auto& q : t) if (!info || q.info[0] == 71) { x = q; break; } } Bytes d = encodeDds(im, f); x.info[0] = uint32_t(f); x.info[1] = 3; x.info[2] = 0; x.info[3] = 1; if (!x.flags) x.flags = 0x20000020;
        x.id = 0x56520000; while (byId(x.id)) x.id++; alignTo(wtp, 4096); x.off = uint32_t(wtp.size()); x.size = uint32_t(d.size()); wtp.insert(wtp.end(), d.begin(), d.end()); t.push_back(x); return x.id; }
    Bytes build() const { Bytes b = head; b.resize(32); wr<uint32_t>(b, 8, uint32_t(t.size())); auto tab = [&](int k, auto g) { alignTo(b, 32); wr<uint32_t>(b, 12 + 4 * k, uint32_t(b.size())); for (auto& x : t) g(x); }; tab(0, [&](auto& x) { put(b, x.off); }); tab(1, [&](auto& x) { put(b, x.size); }); tab(2, [&](auto& x) { put(b, x.flags); }); tab(3, [&](auto& x) { put(b, x.id); }); if (info) tab(4, [&](auto& x) { for (auto v : x.info) put(b, v); }); alignTo(b, 32); return b; }
};
}

void convertModel(Bytes& datB, Bytes& dttB, const Avatar& av, const Settings& st, const Decoder& decode, const Progress& prog) {
    Dat dat = Dat::parse(std::move(datB)), dtt = Dat::parse(std::move(dttB));
    auto *fw = dtt.find(".wmb"), *fp = dtt.find(".wtp"), *fa = dat.find(".wta"); if (!fw || !fp || !fa) fail("2B's model files are missing expected parts");
    prog(10, "Reading 2B's skeleton..."); Wmb w(std::move(fw->data)); Rig rig = detectRig(w, st.boneOverride); Bytes& b = w.b;
    prog(20, "Fitting your avatar..."); ClothChains cloth; if (st.physics) cloth = findCloth(w, rig, dat.files); else logf("  physics: switched off in settings.ini");
    Fit fit = fitAvatar(w, rig, av, st, cloth);

    // ---- pick the material of 2B's body as a template
    struct Info { uint32_t vg, mesh, mat; int32_t col; uint32_t pair; int32_t unk; };
    auto lods = w.table(Wmb::LODS), bat = w.table(Wmb::BATCHES), mt = w.table(Wmb::MATERIALS), ms = w.table(Wmb::MESHES), mm = w.table(Wmb::MESHMATS), vg = w.table(Wmb::VGROUPS), bs = w.table(Wmb::BONESETS), bm = w.table(Wmb::BONEMAP), bn = w.table(Wmb::BONES);
    auto meshName = [&](uint32_t i) { return cstr(b, rd<uint32_t>(b, ms.off + 44 * size_t(i))); }; Info tpl{}; double bestScore = -1; std::vector<std::vector<Info>> infos(lods.num);
    for (uint32_t l = 0; l < lods.num; l++) { size_t o = lods.off + 20 * size_t(l); uint32_t start = rd<uint32_t>(b, o + 8), io = rd<uint32_t>(b, o + 12), n = rd<uint32_t>(b, o + 16); need(b, io, 24ull * n, "level of detail"); if (uint64_t(start) + n > bat.num) fail("Unexpected level-of-detail layout");
        for (uint32_t k = 0; k < n; k++) { Info x = rd<Info>(b, io + 24 * size_t(k)); size_t q = bat.off + 28 * size_t(start + k); if (x.vg != rd<uint32_t>(b, q) || x.mesh >= ms.num || x.mat >= mt.num) fail("Unexpected batch description layout"); infos[l].push_back(x);
            if (rd<int32_t>(b, q + 4) < 0 || !w.normalOffset.count(x.vg) || w.normalOffset[x.vg] < 0) continue; size_t m = mt.off + 48 * size_t(x.mat); std::string sh = cstr(b, rd<uint32_t>(b, m + 12)); uint32_t to = rd<uint32_t>(b, m + 24), tn = rd<uint32_t>(b, m + 28); bool albedo = false; for (uint32_t t = 0; t < tn; t++) albedo |= lower(cstr(b, rd<uint32_t>(b, to + 8 * size_t(t)))).find("albedo") != std::string::npos; if (!albedo) continue;
            double s = sh.rfind("PBS", 0) == 0 ? 40 : sh.rfind("CLT", 0) == 0 ? 30 : sh.rfind("HAR", 0) == 0 || sh.rfind("EYE", 0) == 0 ? 0 : 10; if (lower(meshName(x.mesh)).find("body") != std::string::npos) s += 15; s += std::min(9.0, rd<uint32_t>(b, q + 16) / 2000.0); if (s > bestScore) { bestScore = s; tpl = x; } } }
    if (bestScore < 0) fail("Could not find a usable material on 2B's model");
    for (uint32_t i = 0; i < ms.num; i++) logf("    mesh %u: %s", i, meshName(i).c_str());
    size_t tm = mt.off + 48 * size_t(tpl.mat), tv = vg.off + 48 * size_t(tpl.vg); logf("  template material: %s, shader %s, vertex flags 0x%x", cstr(b, rd<uint32_t>(b, tm + 8)).c_str(), cstr(b, rd<uint32_t>(b, tm + 12)).c_str(), rd<uint32_t>(b, tv + 36));

    // ---- layout of the template's second vertex stream
    uint32_t es = rd<uint32_t>(b, tv + 20), en = rd<uint32_t>(b, tv + 32); int no = w.normalOffset[tpl.vg]; size_t eo = rd<uint32_t>(b, tv + 4); std::map<int, uint32_t> fixed; std::vector<int> uvs;
    for (int c = 0; c + 4 <= int(es); c += 4) { if (c == no || c == no + 4) continue; std::map<uint32_t, int> seen; int uv = 0, tot = 0; for (uint32_t k = 0; k < en; k += std::max(1u, en / 2000)) { uint32_t v = rd<uint32_t>(b, eo + size_t(k) * es + c); seen[v]++; float x = halfToFloat(uint16_t(v)), y = halfToFloat(uint16_t(v >> 16)); uv += std::isfinite(x) && std::isfinite(y) && std::fabs(x) < 32 && std::fabs(y) < 32; tot++; }
        auto top = std::max_element(seen.begin(), seen.end(), [](auto& p, auto& q) { return p.second < q.second; }); if (top->second < tot * 3 / 4 && uv > tot * 19 / 20) uvs.push_back(c); else fixed[c] = top->first; }

    // ---- textures and materials
    Wta wta(fa->data, fp->data); std::vector<int> used; for (auto& m : fit.meshes) if (std::find(used.begin(), used.end(), m.material) == used.end()) used.push_back(m.material);
    uint32_t to = rd<uint32_t>(b, tm + 24), tn = rd<uint32_t>(b, tm + 28), vo = rd<uint32_t>(b, tm + 40), vn = rd<uint32_t>(b, tm + 44); need(b, to, 8ull * tn, "material"); need(b, vo, 8ull * vn, "material");
    std::map<int, Image> img; std::map<int, uint32_t> albedoId; std::map<std::string, uint32_t> cache; std::map<uint32_t, uint32_t> flat; std::vector<int> kind(tn);
    for (uint32_t t = 0; t < tn; t++) { std::string n = lower(cstr(b, rd<uint32_t>(b, to + 8 * size_t(t)))); uint32_t id = rd<uint32_t>(b, to + 8 * size_t(t) + 4); auto* like = wta.byId(id); logf("    texture slot %s (id %08x, format %d)", n.c_str(), id, like ? int(like->info[0]) : -1);
        if (n.find("albedo") != std::string::npos) kind[t] = 1; else if (n.find("normal") != std::string::npos) kind[t] = 2; else if (n.find("mask") != std::string::npos) kind[t] = 3; else continue;
        if (kind[t] > 1) { Wta::Tex copy{}; if (like) copy = *like; flat[t] = wta.add(kind[t] == 2 ? solid(64, 128, 128, 255, 128) : solid(64, 0, 90, 255, 255), like ? &copy : nullptr); } }
    Wta::Tex alCopy{}; bool haveAl = false; for (uint32_t t = 0; t < tn; t++) if (kind[t] == 1 && wta.byId(rd<uint32_t>(b, to + 8 * size_t(t) + 4))) { if (!haveAl) alCopy = *wta.byId(rd<uint32_t>(b, to + 8 * size_t(t) + 4)); haveAl = true; }
    int step = 0;
    for (int m : used) { prog(30 + 45 * step++ / int(used.size()), "Converting textures and materials..."); auto& mat = av.materials[m]; Image im;
        if (mat.image >= 0 && !av.images[mat.image].empty()) { if (!img.count(mat.image)) { Image x = decode(av.images[mat.image].data(), av.images[mat.image].size()); if (x.w < 1 || x.h < 1 || x.rgba.size() != size_t(x.w) * x.h * 4) fail("A texture in the avatar could not be decoded"); img[mat.image] = resizePow2(x, st.maxTexture); } im = img[mat.image]; } else im = solid(64, 255, 255, 255, 255);
        if (mat.cutout) { AlphaMap am(im, mat); for (auto& x : fit.meshes) if (x.material == m) cutOut(x, am); }
        char key[160]; snprintf(key, sizeof key, "%d %.3f %.3f %.3f", mat.image, mat.color[0], mat.color[1], mat.color[2]);
        if (!cache.count(key)) { for (int c = 0; c < 3; c++) { double g = std::pow(mat.color[c], 1 / 2.2); if (g < .999) for (size_t k = c; k < im.rgba.size(); k += 4) im.rgba[k] = uint8_t(im.rgba[k] * g + .5); }
            // Clear texels are gone once cut out; force opaque so shader-side alpha has no effect.
            for (size_t k = 3; k < im.rgba.size(); k += 4) im.rgba[k] = 255; cache[key] = wta.add(im, haveAl ? &alCopy : nullptr); } albedoId[m] = cache[key]; }

    // ---- one mesh per material, plus back faces for two-sided materials
    prog(80, "Building the model..."); struct Chunk { int mat; std::vector<Vtx> v; std::vector<uint32_t> i; std::vector<int> bones; }; std::vector<Chunk> chunks; size_t budget = std::clamp<size_t>(w.maxBoneSet, 12, 255);
    for (int m : used) { std::vector<Vtx> V; std::vector<uint32_t> I; for (auto& x : fit.meshes) if (x.material == m) { uint32_t o = uint32_t(V.size()); V.insert(V.end(), x.v.begin(), x.v.end()); for (auto k : x.i) I.push_back(k + o); x = Mesh{-1, {}, {}}; }
        if (av.materials[m].twoSided) { uint32_t o = uint32_t(V.size()); size_t ni = I.size(); V.reserve(V.size() * 2); for (uint32_t k = 0; k < o; k++) { Vtx x = V[k]; x.p = x.p - x.n * .0006; x.n = x.n * -1; V.push_back(x); } for (size_t k = 0; k < ni; k += 3) { uint32_t p = I[k] + o, q = I[k + 1] + o, r = I[k + 2] + o; I.insert(I.end(), {p, r, q}); } }
        Chunk c{m, {}, {}, {}}; std::unordered_map<uint32_t, uint32_t> re; std::set<int> pal; auto flush = [&] { if (!c.i.empty()) { c.bones.assign(pal.begin(), pal.end()); chunks.push_back(std::move(c)); } c = Chunk{m, {}, {}, {}}; re.clear(); pal.clear(); };
        for (size_t k = 0; k < I.size(); k += 3) { if (I[k] == I[k + 1] || I[k + 1] == I[k + 2] || I[k] == I[k + 2]) continue; std::set<int> extra; for (int e = 0; e < 3; e++) for (int j = 0; j < 4; j++) if (V[I[k + e]].w[j] > 0 && !pal.count(V[I[k + e]].b[j])) extra.insert(V[I[k + e]].b[j]);
            if (pal.size() + extra.size() > budget || c.v.size() + 3 > 65000) { flush(); extra.clear(); for (int e = 0; e < 3; e++) for (int j = 0; j < 4; j++) if (V[I[k + e]].w[j] > 0) extra.insert(V[I[k + e]].b[j]); }
            pal.insert(extra.begin(), extra.end()); for (int e = 0; e < 3; e++) { uint32_t s = I[k + (w.winding > 0 ? e : (3 - e) % 3)]; auto it = re.find(s); if (it == re.end()) { it = re.emplace(s, uint32_t(c.v.size())).first; c.v.push_back(V[s]); } c.i.push_back(it->second); } }
        flush(); }
    if (chunks.empty()) fail("Nothing of the avatar is visible");

    // ---- edit bones in place (rest rotations are untouched, only joint positions change)
    std::map<int, std::pair<V3, V3>> moves; auto putV = [&](size_t o, V3 v) { wr<float>(b, o, float(v.x)); wr<float>(b, o + 4, float(v.y)); wr<float>(b, o + 8, float(v.z)); }; std::vector<V3> loc(w.bones.size()), tp(w.bones.size());
    for (size_t i = 0; i < w.bones.size(); i++) { auto& x = w.bones[i]; loc[i] = x.local; tp[i] = x.tpos; if (x.parent >= 0) { if (fit.moved[i]) loc[i] = w.bones[x.parent].rest.t() * (fit.newPos[i] - fit.newPos[x.parent]); tp[i] = tp[x.parent] + (x.tpos - w.bones[x.parent].tpos) + (loc[i] - x.local); }
        size_t o = bn.off + 88 * i; if (fit.moved[i]) { putV(o + 4, loc[i]); moves[x.id] = {x.local, loc[i]}; } putV(o + 40, fit.newPos[i]); putV(o + 76, tp[i]); }
    int pm = 0, nm = 0; for (auto& f : dat.files) { auto l = lower(f.name); if (l.size() > 4 && l.substr(l.size() - 4) == ".mot") { nm++; pm += patchMotion(f.data, moves); } } logf("  animations: %d files, %d joint offset tracks adjusted", nm, pm);

    // ---- hide 2B: every original triangle collapses to nothing
    for (uint32_t i = 0; i < vg.num; i++) { size_t q = vg.off + 48 * size_t(i); size_t io = rd<uint32_t>(b, q + 40); std::fill_n(b.begin() + io, size_t(rd<uint32_t>(b, q + 44)) * w.indexSize, 0); }

    // ---- append the avatar and new tables
    auto copyTable = [&](Wmb::Table t, size_t s) { return Bytes(b.begin() + t.off, b.begin() + t.off + size_t(t.num) * s); }; auto here = [&](size_t a = 16) { alignTo(b, a); return uint32_t(b.size()); };
    auto append = [&](const Bytes& d) { uint32_t o = here(); b.insert(b.end(), d.begin(), d.end()); return o; }; auto str = [&](const std::string& s) { uint32_t o = uint32_t(b.size()); b.insert(b.end(), s.begin(), s.end()); b.push_back(0); return o; };
    auto setTable = [&](int at, const Bytes& d, size_t s) { uint32_t o = append(d); wr<uint32_t>(b, at, o); wr<uint32_t>(b, at + 4, uint32_t(d.size() / s)); };
    Bytes VG = copyTable(vg, 48), BS = copyTable(bs, 8), BM = copyTable(bm, 4), MT = copyTable(mt, 48), MS = copyTable(ms, 44), MM = copyTable(mm, 8), LD = copyTable(lods, 20), newBatches;
    std::map<int, uint32_t> matIndex; std::map<int, int> mapEntry; if (w.viaBoneMap) for (uint32_t i = 0; i < bm.num; i++) mapEntry.emplace(int(rd<uint32_t>(BM, 4 * i)), int(i)); std::set<int> allBones; size_t tris = 0, nverts = 0;
    for (int m : used) { bool any = false; for (auto& c : chunks) any |= c.mat == m; if (!any) continue; uint32_t name = str("VRoid_" + std::to_string(m)); Bytes x(b.begin() + tm, b.begin() + tm + 48), tx(b.begin() + to, b.begin() + to + 8 * size_t(tn)), va(b.begin() + vo, b.begin() + vo + 8 * size_t(vn));
        for (uint32_t t = 0; t < tn; t++) if (kind[t]) wr<uint32_t>(tx, 8 * size_t(t) + 4, kind[t] == 1 ? albedoId[m] : flat[t]);
        for (uint32_t k = 0; k < vn; k++) { auto n = lower(cstr(b, rd<uint32_t>(va, 8 * size_t(k)))); if (n.find("albedocolor") != std::string::npos) wr<float>(va, 8 * size_t(k) + 4, 1.f); }
        wr<uint32_t>(x, 8, name); wr<uint32_t>(x, 24, append(tx)); if (vn) wr<uint32_t>(x, 40, append(va)); matIndex[m] = uint32_t(MT.size() / 48); MT.insert(MT.end(), x.begin(), x.end()); }
    for (auto& c : chunks) { Bytes v, e, ix, set; std::map<int, int> slot; for (int bi : c.bones) { slot[bi] = int(slot.size()); allBones.insert(bi); int raw = bi; if (w.viaBoneMap) { if (!mapEntry.count(bi)) { mapEntry[bi] = int(BM.size() / 4); put(BM, uint32_t(bi)); } raw = mapEntry[bi]; } put(set, uint16_t(raw)); }
        for (auto& q : c.v) { put(v, float(q.p.x)); put(v, float(q.p.y)); put(v, float(q.p.z)); V3 t = norm(cross(std::fabs(q.n.y) < .9 ? V3{0, 1, 0} : V3{1, 0, 0}, q.n)); for (double d : {t.x, t.y, t.z}) put(v, uint8_t(std::lround(d * 127 + 127.5 - .5))); put(v, uint8_t(255)); uint16_t hu = floatToHalf(q.u), hv = floatToHalf(q.v); put(v, hu); put(v, hv);
            int iw[4], sum = 0; for (int k = 0; k < 4; k++) { iw[k] = int(std::lround(q.w[k] * 255)); sum += iw[k]; } iw[0] += 255 - sum; for (int k = 0; k < 4; k++) put(v, uint8_t(iw[k] > 0 ? slot[q.b[k]] : 0)); for (int k = 0; k < 4; k++) put(v, uint8_t(iw[k]));
            size_t eb = e.size(); e.resize(eb + es); for (auto [o, val] : fixed) wr<uint32_t>(e, eb + o, val); for (int o : uvs) { wr<uint16_t>(e, eb + o, hu); wr<uint16_t>(e, eb + o + 2, hv); } wr<uint16_t>(e, eb + no, floatToHalf(q.n.x)); wr<uint16_t>(e, eb + no + 2, floatToHalf(q.n.y)); wr<uint16_t>(e, eb + no + 4, floatToHalf(q.n.z)); }
        for (auto k : c.i) if (w.indexSize == 4) put(ix, k); else put(ix, uint16_t(k));
        uint32_t so = append(set), v0 = append(v), e0 = append(e), i0 = append(ix), g = uint32_t(VG.size() / 48); put(BS, so); put(BS, uint32_t(c.bones.size())); Bytes h(b.begin() + tv, b.begin() + tv + 48); wr(h, 0, v0); wr(h, 4, e0); wr(h, 32, uint32_t(c.v.size())); wr(h, 40, i0); wr(h, 44, uint32_t(c.i.size())); VG.insert(VG.end(), h.begin(), h.end());
        for (uint32_t d : {g, uint32_t(BS.size() / 8 - 1), 0u, 0u, uint32_t(c.v.size()), uint32_t(c.i.size()), uint32_t(c.i.size() / 3)}) put(newBatches, d); tris += c.i.size() / 3; nverts += c.v.size(); }

    // The avatar hangs on its own mesh, and on 2B's body meshes, so it stays visible whichever of them the game shows.
    std::vector<uint32_t> hosts{ms.num}; for (uint32_t i = 0; i < ms.num; i++) if (lower(meshName(i)).find("body") != std::string::npos) hosts.push_back(i);
    { Bytes x(MS.begin() + 44 * size_t(tpl.mesh), MS.begin() + 44 * size_t(tpl.mesh) + 44); wr<uint32_t>(x, 0, str("VRoid")); for (int k = 0; k < 6; k++) wr<float>(x, 4 + 4 * k, rd<float>(b, 0x10 + 4 * k)); MS.insert(MS.end(), x.begin(), x.end()); }
    std::map<std::pair<uint32_t, int>, uint32_t> pair;
    for (uint32_t h : hosts) { size_t o = 44 * size_t(h); auto list = [&](size_t at) { uint32_t p = rd<uint32_t>(MS, o + at), n = rd<uint32_t>(MS, o + at + 4); std::vector<uint16_t> r; for (uint32_t k = 0; k < n; k++) r.push_back(rd<uint16_t>(b, p + 2 * size_t(k))); return r; };
        auto save = [&](size_t at, const std::vector<uint16_t>& v) { Bytes d; for (auto x : v) put(d, x); wr<uint32_t>(MS, o + at, append(d)); wr<uint32_t>(MS, o + at + 4, uint32_t(v.size())); };
        auto mats = h == ms.num ? std::vector<uint16_t>{} : list(28); for (auto [m, i] : matIndex) { mats.push_back(uint16_t(i)); pair[{h, m}] = uint32_t(MM.size() / 8); put(MM, h); put(MM, i); } save(28, mats);
        auto bl = list(36); std::set<uint16_t> s(bl.begin(), bl.end()); for (int x : allBones) s.insert(uint16_t(x)); save(36, {s.begin(), s.end()}); }
    Bytes BA; for (uint32_t l = 0; l < lods.num; l++) { size_t o = 20 * size_t(l); uint32_t start = rd<uint32_t>(LD, o + 8); Bytes inf; if (infos[l].empty()) { wr<uint32_t>(LD, o + 8, uint32_t(BA.size() / 28)); continue; } uint32_t ns = uint32_t(BA.size() / 28);
        BA.insert(BA.end(), b.begin() + bat.off + 28 * size_t(start), b.begin() + bat.off + 28 * size_t(start + infos[l].size())); for (auto& x : infos[l]) put(inf, x);
        for (uint32_t h : hosts) { BA.insert(BA.end(), newBatches.begin(), newBatches.end()); for (size_t c = 0; c < chunks.size(); c++) put(inf, Info{vg.num + uint32_t(c), h, matIndex[chunks[c].mat], tpl.col, pair[{h, chunks[c].mat}], tpl.unk}); }
        wr<uint32_t>(LD, o + 8, ns); wr<uint32_t>(LD, o + 12, append(inf)); wr<uint32_t>(LD, o + 16, uint32_t(inf.size() / 24)); }
    setTable(Wmb::VGROUPS, VG, 48); setTable(Wmb::BATCHES, BA, 28); setTable(Wmb::LODS, LD, 20); setTable(Wmb::BONEMAP, BM, 4); setTable(Wmb::BONESETS, BS, 8); setTable(Wmb::MATERIALS, MT, 48); setTable(Wmb::MESHES, MS, 44); setTable(Wmb::MESHMATS, MM, 8); alignTo(b, 16);
    logf("  avatar: %d vertices, %d triangles, %d materials, %d draw calls, %d bones used", int(nverts), int(tris), int(matIndex.size()), int(chunks.size()), int(allBones.size()));
    prog(92, "Packing files..."); Wmb check(b); (void)check;                                              // re-parse our own output before it reaches the game
    fw->data = std::move(b); fa->data = wta.build(); datB = dat.build(); dttB = dtt.build();
}
