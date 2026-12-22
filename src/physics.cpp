#include "physics.h"
#include <set>
namespace {
uint16_t be16(const Bytes& b, size_t o) { need(b, o, 2, "cloth data"); return uint16_t(b[o] << 8 | b[o + 1]); }
uint32_t be32(const Bytes& b, size_t o) { return uint32_t(be16(b, o)) << 16 | be16(b, o + 2); }
struct Link { int no, up; };
// Cloth settings are binary XML (big endian): nodes, then name/value offsets, then text.
std::vector<Link> readLinks(const Bytes& b, const std::string& file) {
    if (b.size() < 16 || (memcmp(b.data(), "XML", 3) && memcmp(b.data(), "BXM", 3))) fail("not binary XML");
    size_t n = be16(b, 8), pairs = be16(b, 10), P = 16 + 8 * n, S = P + 4 * pairs; (void)be32(b, 12); need(b, 16, 8 * n + 4 * pairs, "cloth data");
    auto text = [&](size_t node, int which) { size_t d = be16(b, 16 + 8 * node + 6); if (d >= pairs) return std::string(); uint16_t o = be16(b, P + 4 * d + 2 * which); return o == 0xffff ? std::string() : cstr(b, S + o); };
    std::vector<Link> r; int shown = 0;
    for (size_t i = 0; i < n; i++) { size_t c = be16(b, 16 + 8 * i), f = be16(b, 16 + 8 * i + 2); if (!c || f + c > n || f <= i) continue; int no = -1, up = -1; bool a = false, d = false; std::string dump;
        for (size_t k = f; k < f + c; k++) { std::string nm = lower(text(k, 0)), v = text(k, 1); dump += " " + nm + "=" + v; if (nm == "no") { no = atoi(v.c_str()); a = !v.empty(); } if (nm == "noup") { up = atoi(v.c_str()); d = !v.empty(); } }
        bool link = a && d; if (link) r.push_back({no, up}); if ((link && shown++ < 3) || lower(text(i, 0)) == "cloth_header") logf("    %s: %s%s", file.c_str(), text(i, 0).c_str(), dump.substr(0, 900).c_str()); }
    return r;
}
double wrap(double a) { while (a > 3.14159265358979) a -= 6.28318530717959; while (a < -3.14159265358979) a += 6.28318530717959; return a; }
V3 at(const std::vector<V3>& l, double t) { double L = 0; for (size_t i = 1; i < l.size(); i++) L += len(l[i] - l[i - 1]); double d = t * L; for (size_t i = 1; i < l.size(); i++) { double s = len(l[i] - l[i - 1]); if (d <= s || i + 1 == l.size()) return l[i - 1] + (l[i] - l[i - 1]) * (s > 1e-9 ? d / s : 0); d -= s; } return l[0]; }
}
ClothChains findCloth(const Wmb& w, const Rig& rig, const std::vector<DatFile>& files) {
    std::vector<Link> links; bool any = false;
    for (auto& f : files) { auto l = lower(f.name); if (l.size() < 5 || l.substr(l.size() - 4) != ".clp") continue; any = true; try { auto r = readLinks(f.data, f.name); links.insert(links.end(), r.begin(), r.end()); } catch (const std::exception& e) { logf("  physics: %s skipped (%s)", f.name.c_str(), e.what()); } }
    ClothChains out; if (links.empty()) { logf("  physics: %s; hair and skirt will follow the body", any ? "cloth data not understood" : "no cloth data"); return out; }
    // Numbers may be bone ids or bone indices. The right reading is the one where linked bones are parent and child.
    int n = int(w.bones.size()); std::map<int, int> byId; for (int i = 0; i < n; i++) byId.emplace(w.bones[i].id, i); int score[2] = {}, valid[2] = {}, linked = 0;
    auto get = [&](int v, int mode) { if (mode) return v >= 0 && v < n ? v : -1; auto i = byId.find(v); return v >= 0 && v != 4095 && i != byId.end() ? i->second : -1; };
    for (auto& l : links) { bool lk = false; for (int m = 0; m < 2; m++) { int a = get(l.no, m), b = get(l.up, m); if (a >= 0) valid[m]++; if (a >= 0 && b >= 0) { lk = true; if (w.bones[a].parent == b || w.bones[b].parent == a) score[m]++; } } linked += lk; }
    int m = score[1] > score[0]; logf("  physics: %d cloth points, %d of %d links match the skeleton (%s)", int(links.size()), score[m], linked, m ? "by index" : "by id");
    if (score[m] < 2 || score[m] * 2 < linked || valid[m] * 2 < int(links.size())) { logf("  physics: cloth data does not match the skeleton; hair and skirt will follow the body"); return out; }
    std::set<int> sim; for (auto& l : links) { int a = get(l.no, m); if (a >= 0) sim.insert(a); } std::set<int> human(rig.spine.begin(), rig.spine.end()); for (auto& [k, v] : rig.bone) human.insert(v); human.insert(rig.root); for (int h : human) sim.erase(h);
    auto& M = rig.bone; double hipY = (w.bones[M.at("leftUpperLeg")].pos.y + w.bones[M.at("rightUpperLeg")].pos.y) / 2;
    std::map<int, std::vector<int>> best; for (auto i = sim.rbegin(); i != sim.rend(); ++i) { std::vector<int> t; for (int k : w.kids[*i]) if (sim.count(k) && best[k].size() > t.size()) t = best[k]; t.insert(t.begin(), *i); best[*i] = t; }
    for (int i : sim) { if (sim.count(w.bones[i].parent)) continue; auto& c = best[i]; if (c.size() < 2 || len(w.bones[c.back()].pos - w.bones[i].pos) < .03) continue; bool limb = false; for (auto s : {"left", "right"}) for (auto p : {"UpperArm", "UpperLeg", "Shoulder"}) { auto q = M.find(std::string(s) + p); if (q != M.end()) limb |= w.isUnder(i, q->second); } if (limb) continue;
        if (w.isUnder(i, M.at("head"))) out.hair.push_back(c); else if (w.bones[c.back()].pos.y < hipY && w.bones[i].pos.y < w.bones[rig.spine.back()].pos.y) out.skirt.push_back(c); }
    logf("  physics: %d simulated bones, %d hair chains, %d skirt chains", int(sim.size()), int(out.hair.size()), int(out.skirt.size())); return out;
}
double along(const std::vector<V3>& l, V3 p) {
    double L = 0, best = 1e18, s = 0; for (size_t i = 1; i < l.size(); i++) { V3 d = l[i] - l[i - 1]; double q = len(d); if (q < 1e-9) continue; double t = std::clamp(dot(p - l[i - 1], d) / (q * q), 0.0, 1.0), e = len(p - (l[i - 1] + d * t)); if (e < best) { best = e; s = L + t * q; } L += q; } return L > 0 ? s / L : 0;
}
// Bone k turns the piece between joints k and k+1; blend halfway across each joint.
void addChain(std::map<int, double>& W, const std::vector<int>& c, double t, double q) {
    double u = std::clamp(t, 0.0, 1.0) * (double(c.size()) - 1) - .5; int a = int(std::floor(u)), hi = int(c.size()) - 1; double f = u - a; W[c[size_t(std::clamp(a, 0, hi))]] += q * (1 - f); W[c[size_t(std::clamp(a + 1, 0, hi))]] += q * f;
}
HairFit fitHair(const Wmb& w, const std::vector<std::vector<int>>& chains, const std::vector<Strand>& st) {
    HairFit r; r.chainOf.assign(st.size(), -1); r.joints.resize(chains.size()); if (chains.empty()) return r;
    typedef std::array<V3, 2> F; std::vector<F> f; std::vector<int> use; for (size_t i = 0; i < st.size(); i++) if (st[i].verts > 0 && st[i].line.size() > 1) { double L = 0; for (size_t k = 1; k < st[i].line.size(); k++) L += len(st[i].line[k] - st[i].line[k - 1]); if (L < .05) continue; use.push_back(int(i)); f.push_back({at(st[i].line, .4), at(st[i].line, 1)}); }
    if (use.empty()) return r; auto d2 = [](const F& a, const F& b) { V3 x = a[0] - b[0], y = a[1] - b[1]; return dot(x, x) + dot(y, y); };
    size_t K = std::min(chains.size(), use.size()); std::vector<F> c; size_t first = 0; for (size_t i = 1; i < use.size(); i++) if (st[use[i]].verts > st[use[first]].verts) first = i; c.push_back(f[first]);      // group similar strands
    while (c.size() < K) { size_t far = 0; double fd = -1; for (size_t i = 0; i < f.size(); i++) { double m = 1e18; for (auto& q : c) m = std::min(m, d2(f[i], q)); if (m > fd) { fd = m; far = i; } } c.push_back(f[far]); }
    std::vector<int> g(f.size()); for (int it = 0; it < 12; it++) { std::vector<F> s(K); std::vector<double> n(K); for (size_t i = 0; i < f.size(); i++) { int b = 0; for (size_t k = 1; k < K; k++) if (d2(f[i], c[k]) < d2(f[i], c[size_t(b)])) b = int(k); g[i] = b; double v = st[use[i]].verts; for (int e = 0; e < 2; e++) s[b][e] = s[b][e] + f[i][e] * v; n[b] += v; } for (size_t k = 0; k < K; k++) if (n[k] > 0) for (int e = 0; e < 2; e++) c[k][e] = s[k][e] * (1 / n[k]); }
    std::vector<int> to(K, -1); std::vector<char> taken(chains.size());                                    // nearest free chain for each group
    for (size_t step = 0; step < K; step++) { double bd = 1e18; size_t bk = 0, bc = 0; for (size_t k = 0; k < K; k++) if (to[k] < 0) for (size_t j = 0; j < chains.size(); j++) if (!taken[j]) { F q{(w.bones[chains[j][0]].pos + w.bones[chains[j].back()].pos) * .5, w.bones[chains[j].back()].pos}; double d = d2(c[k], q); if (d < bd) { bd = d; bk = k; bc = j; } } to[bk] = int(bc); taken[bc] = 1; }
    std::vector<double> sum(chains.size()); for (size_t i = 0; i < use.size(); i++) { int j = to[size_t(g[i])]; r.chainOf[size_t(use[i])] = j; auto& J = r.joints[size_t(j)]; size_t m = chains[size_t(j)].size(); J.resize(m); double v = st[use[i]].verts; for (size_t k = 0; k < m; k++) J[k] = J[k] + at(st[use[i]].line, double(k) / double(m - 1)) * v; sum[size_t(j)] += v; }
    for (size_t j = 0; j < chains.size(); j++) for (auto& p : r.joints[j]) p = p * (1 / sum[j]); return r;
}
SkirtFit fitSkirt(const Wmb& w, const std::vector<std::vector<int>>& ch, V3 h2, V3 hips, const std::vector<V3>& v) {
    SkirtFit r; r.chains = &ch; r.centre = hips; if (ch.size() < 3 || v.size() < 12) return r; std::vector<double> ys, a(ch.size()); for (auto& p : v) ys.push_back(p.y); std::sort(ys.begin(), ys.end()); r.bottom = ys[ys.size() / 100]; r.top = ys[ys.size() - 1 - ys.size() / 100]; if (r.top - r.bottom < .06) return r;
    for (size_t i = 0; i < ch.size(); i++) { V3 p; for (int b : ch[i]) p = p + (w.bones[b].pos - h2) * (1.0 / double(ch[i].size())); a[i] = std::atan2(p.x, p.z); r.order.push_back(int(i)); } std::sort(r.order.begin(), r.order.end(), [&](int x, int y) { return a[size_t(x)] < a[size_t(y)]; });
    r.joints.resize(ch.size()); for (int i : r.order) { double t = a[size_t(i)]; r.angle.push_back(t); size_t m = ch[size_t(i)].size();
        for (size_t k = 0; k < m; k++) { double y = r.top + (r.bottom - r.top) * double(k) / double(m - 1), s = 0, n = 0; for (auto& p : v) { double x = p.x - hips.x, z = p.z - hips.z, da = wrap(std::atan2(x, z) - t) / .35, dy = (p.y - y) / .06, q = 1 / (.02 + std::pow(da * da + dy * dy, 2)); s += q * std::hypot(x, z); n += q; } double R = s / n; r.joints[size_t(i)].push_back({hips.x + std::sin(t) * R, y, hips.z + std::cos(t) * R}); } }
    return r;
}
void SkirtFit::weights(std::map<int, double>& W, V3 p, double q) const {
    double t = std::atan2(p.x - centre.x, p.z - centre.z), h = (top - p.y) / (top - bottom); size_t n = order.size(), j = 0; while (j < n && angle[j] < t) j++; size_t hi = j % n, lo = (j + n - 1) % n; double span = angle[hi] - angle[lo], x = t - angle[lo]; if (span <= 0) span += 6.28318530717959; if (x < 0) x += 6.28318530717959; double f = span > 1e-6 ? std::clamp(x / span, 0.0, 1.0) : 0;
    addChain(W, (*chains)[size_t(order[lo])], h, q * (1 - f)); addChain(W, (*chains)[size_t(order[hi])], h, q * f);
}
