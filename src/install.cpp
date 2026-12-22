#include "install.h"
#include "archive.h"
#include "convert.h"
#include <fstream>
#include <sstream>
static const char* VERSION = "1.1.0";
static const char MARK[17] = "VROID-NIER-MOD-1";                    // trailer identifying files written by this mod
static const char* MODELS[] = {"pl0000", "pl000d"};                 // 2B, and 2B with the DLC content installed
static bool hasExt(const fs::path& p, const char* e) { return lower(utf8(p.extension())) == e; }
static bool ours(const fs::path& p) { std::ifstream f(p, std::ios::binary | std::ios::ate); if (!f || f.tellg() < 16) return false; f.seekg(-16, std::ios::end); char b[16]; f.read(b, 16); return f && !memcmp(b, MARK, 16); }
static fs::path backupOf(fs::path p) { p += ".before-vroid"; return p; }
static std::string readText(const fs::path& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }
static void writeText(const fs::path& p, const std::string& s) { writeFileAtomic(p, Bytes(s.begin(), s.end())); }

static Settings loadSettings(const fs::path& p) {
    Settings s; std::istringstream f(readText(p)); std::string l;
    while (std::getline(f, l)) { l = l.substr(0, l.find_first_of(";#\r")); auto e = l.find('='); if (e == std::string::npos) continue; auto trim = [](std::string x) { size_t a = x.find_first_not_of(" \t"), b = x.find_last_not_of(" \t"); return a == std::string::npos ? "" : x.substr(a, b - a + 1); };
        std::string k = trim(l.substr(0, e)), v = trim(l.substr(e + 1)); char* end; double d = strtod(v.c_str(), &end); if (end == v.c_str() || !std::isfinite(d)) continue;
        if (lower(k) == "height") s.heightMultiplier = std::clamp(d, .5, 1.5); else if (lower(k) == "texture_size") { s.maxTexture = 256; while (s.maxTexture < 4096 && s.maxTexture < d) s.maxTexture *= 2; } else if (lower(k) == "physics") s.physics = d != 0; else if (k.rfind("bone.", 0) == 0) s.boneOverride[k.substr(5)] = int(std::clamp(d, -1.0, 9999.0)); }
    return s;
}
static std::vector<fs::path> archives(const fs::path& game) { std::vector<fs::path> r; for (auto& e : fs::directory_iterator(game / "data")) if (e.is_regular_file() && hasExt(e.path(), ".cpk")) r.push_back(e.path()); std::sort(r.begin(), r.end()); return r; }
std::vector<fs::path> Installer::avatars() const { std::vector<fs::path> r; std::error_code ec; for (auto& e : fs::directory_iterator(modDir, ec)) if (e.is_regular_file() && hasExt(e.path(), ".vrm")) r.push_back(e.path()); std::sort(r.begin(), r.end()); return r; }
std::string Installer::lastChoice() const { return readText(modDir / "cache" / "choice.txt"); }
void Installer::setChoice(const std::string& n) const { fs::create_directories(modDir / "cache"); writeText(modDir / "cache" / "choice.txt", n); }
static std::string keyFor(const Installer& in, const fs::path& vrm) { std::ostringstream k; auto stamp = [&](const fs::path& p) { k << utf8(p.filename()) << ' ' << fs::file_size(p) << ' ' << fs::last_write_time(p).time_since_epoch().count() << '\n'; }; k << VERSION << '\n'; stamp(vrm); for (auto& c : archives(in.game)) stamp(c); k << readText(in.modDir / "settings.ini"); return k.str(); }
static std::string outputs(const Installer& in) { std::ostringstream k; for (auto m : MODELS) for (auto e : {".dat", ".dtt"}) { auto p = in.game / "data" / "pl" / (std::string(m) + e); if (ours(p)) k << m << e << ' ' << fs::file_size(p) << '\n'; } return k.str(); }
bool Installer::upToDate(const fs::path& vrm) const { auto o = outputs(*this); return !o.empty() && readText(modDir / "cache" / "state.txt") == keyFor(*this, vrm) + "\n--\n" + o; }
void Installer::restore() const {
    std::error_code ec; fs::remove(modDir / "cache" / "state.txt", ec);
    for (auto m : MODELS) for (auto e : {".dat", ".dtt"}) { auto p = game / "data" / "pl" / (std::string(m) + e), b = backupOf(p); if (fs::exists(p) && ours(p)) fs::remove(p); if (!fs::exists(p) && fs::exists(b)) fs::rename(b, p); }
}
std::string Installer::apply(const fs::path& vrm) const {
    logf("VRoid avatar for NieR:Automata %s", VERSION); progress(1, "Opening your avatar..."); restore();
    Avatar av = loadVrm(vrm); logf("Avatar: %s (\"%s\"), %d meshes, %d materials, %d images", utf8(vrm.filename()).c_str(), av.title.c_str(), int(av.meshes.size()), int(av.materials.size()) - 1, int(av.images.size()));
    Settings st = loadSettings(modDir / "settings.ini"); progress(4, "Finding 2B in the game archives...");
    std::vector<std::string> want; for (auto m : MODELS) for (auto e : {".dat", ".dtt"}) want.push_back(std::string(m) + e);
    std::map<std::string, CpkEntry> found; std::string scan; for (auto& c : archives(game)) try { std::map<std::string, CpkEntry> h; for (auto& e : findInCpk(c, want)) h[lower(e.name)] = e; for (auto m : MODELS) { std::string a = std::string(m) + ".dat", t = std::string(m) + ".dtt"; if (h.count(a) && h.count(t)) { found[a] = h[a]; found[t] = h[t]; } } } catch (const std::exception& e) { scan += utf8(c.filename()) + ": " + e.what() + "\n"; logf("  skipped %s: %s", utf8(c.filename()).c_str(), e.what()); }
    if (!found.count("pl0000.dtt")) fail("Could not find 2B (pl0000) in the game's data folder." + (scan.empty() ? std::string() : "\n" + scan));
    std::vector<std::pair<fs::path, Bytes>> out; std::string warn; int n = int(found.size() / 2), k = 0;
    for (auto m : MODELS) { std::string a = std::string(m) + ".dat", t = std::string(m) + ".dtt"; if (!found.count(a)) continue; int base = 5 + 90 * k++ / n; auto sub = [&](int p, const char* s) { progress(base + p * 90 / n / 100, s); };
        logf("Model %s from %s", m, utf8(found[t].cpk.filename()).c_str()); try { sub(1, "Unpacking 2B..."); Bytes d = extract(found[a]), q = extract(found[t]); convertModel(d, q, av, st, decode, sub); for (auto* b : {&d, &q}) b->insert(b->end(), MARK, MARK + 16); out.push_back({game / "data" / "pl" / a, std::move(d)}); out.push_back({game / "data" / "pl" / t, std::move(q)}); }
        catch (const std::exception& e) { logf("  FAILED: %s", e.what()); if (std::string(m) == "pl0000") throw; warn = std::string("The DLC version of 2B could not be replaced: ") + e.what(); } }
    progress(96, "Installing..."); fs::create_directories(game / "data" / "pl"); fs::create_directories(modDir / "cache");
    try { for (auto& [p, b] : out) { if (fs::exists(p)) fs::rename(p, backupOf(p)); writeFileAtomic(p, b); } } catch (...) { restore(); throw; }
    writeText(modDir / "cache" / "state.txt", keyFor(*this, vrm) + "\n--\n" + outputs(*this)); logf("Done."); progress(100, "Ready"); return warn;
}
