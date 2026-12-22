#include "archive.h"
#include <fstream>
namespace {
uint64_t be(const Bytes& b, size_t o, int n) { need(b, o, n, "CPK table"); uint64_t v = 0; while (n--) v = v << 8 | b[o++]; return v; }

struct Utf {
    struct Row { std::map<std::string, uint64_t> n; std::map<std::string, std::string> s; };
    std::vector<Row> rows;
    explicit Utf(Bytes b) {
        if (b.size() < 32) fail("Unexpected game archive layout");
        if (memcmp(b.data(), "@UTF", 4)) {                      // lightly scrambled header variant
            uint32_t m = 0x655f; for (auto& c : b) { c ^= uint8_t(m); m *= 0x15; }
            if (memcmp(b.data(), "@UTF", 4)) fail("Unexpected game archive table");
        }
        size_t rowsAt = 8 + be(b, 10, 2), strAt = 8 + be(b, 12, 4); int cols = int(be(b, 24, 2)); size_t rowLen = be(b, 26, 2), n = be(b, 28, 4);
        struct Col { int kind, type; std::string name; size_t cpos; }; std::vector<Col> cs; size_t p = 32;
        auto width = [](int t) { return t <= 1 ? 1 : t <= 3 ? 2 : t <= 5 ? 4 : t <= 7 ? 8 : t == 8 ? 4 : t == 9 ? 8 : t == 10 ? 4 : 8; };
        for (int i = 0; i < cols; i++) {
            int f = int(be(b, p, 1)); if (!f) { p += 4; f = int(be(b, p, 1)); }
            Col c{f & 0xf0, f & 15, cstr(b, strAt + be(b, p + 1, 4)), 0}; p += 5;
            if (c.kind == 0x30) { c.cpos = p; p += width(c.type); } cs.push_back(c);
        }
        if (rowLen * n > b.size()) fail("Unexpected game archive table");
        rows.resize(n);
        for (size_t r = 0; r < n; r++) { size_t q = rowsAt + r * rowLen;
            for (auto& c : cs) { size_t at = c.kind == 0x30 ? c.cpos : q; if (c.kind == 0x50) q += width(c.type); else if (c.kind != 0x30) continue;
                uint64_t v = be(b, at, width(c.type)); if (c.type == 10) rows[r].s[c.name] = cstr(b, strAt + v); else rows[r].n[c.name] = v; } }
    }
};
Bytes readAt(std::ifstream& f, uint64_t off, uint64_t n) {
    if (n > (1u << 30)) fail("Unexpected game archive layout");
    Bytes b(n); f.seekg(std::streamoff(off)); f.read((char*)b.data(), std::streamsize(n)); if (!f) fail("Game archive is truncated"); return b;
}
Bytes chunk(std::ifstream& f, uint64_t off, const char* tag) {
    Bytes h = readAt(f, off, 16); if (memcmp(h.data(), tag, 4)) fail(std::string("Game archive chunk not found: ") + tag);
    return readAt(f, off + 16, rd<uint64_t>(h, 8));
}
Bytes decompress(const Bytes& in) {
    uint32_t usize = rd<uint32_t>(in, 8), hdr = rd<uint32_t>(in, 12); need(in, uint64_t(hdr) + 16, 256, "compressed file");
    if (usize > (1u << 30)) fail("Unexpected compressed file");
    Bytes out(size_t(usize) + 256); std::copy_n(in.begin() + hdr + 16, 256, out.begin());
    size_t ip = size_t(hdr) + 16; uint32_t pool = 0; int left = 0;
    auto bits = [&](int n) { uint32_t v = 0; while (n) { if (!left) { if (ip <= 16) fail("Compressed game file is damaged"); pool = in[--ip]; left = 8; }
        int k = std::min(n, left); v = v << k | ((pool >> (left - k)) & ((1u << k) - 1)); left -= k; n -= k; } return v; };
    size_t op = out.size(); static const int lens[4] = {2, 3, 5, 8};
    while (op > 256) {
        if (!bits(1)) { out[--op] = uint8_t(bits(8)); continue; }
        size_t dist = bits(13) + 3, n = 3; int l = 0;
        for (; l < 4; l++) { uint32_t v = bits(lens[l]); n += v; if (v != (1u << lens[l]) - 1) break; }
        if (l == 4) for (uint32_t v = 255; v == 255;) { v = bits(8); n += v; }
        while (n-- && op > 256) { op--; if (op + dist >= out.size()) fail("Compressed game file is damaged"); out[op] = out[op + dist]; }
    }
    return out;
}
}
std::vector<CpkEntry> findInCpk(const fs::path& path, const std::vector<std::string>& names) {
    std::ifstream f(path, std::ios::binary); if (!f) fail("Cannot open " + utf8(path));
    Utf h(chunk(f, 0, "CPK ")); if (h.rows.empty()) return {};
    auto& r = h.rows[0].n; uint64_t toc = r.count("TocOffset") ? r["TocOffset"] : 0, content = r.count("ContentOffset") ? r["ContentOffset"] : 0;
    if (!toc) return {};
    Utf t(chunk(f, toc, "TOC ")); std::vector<CpkEntry> out; uint64_t base = content ? std::min(toc, content) : toc;
    for (auto& e : t.rows) { std::string n = e.s["FileName"]; if (std::find(names.begin(), names.end(), lower(n)) == names.end()) continue;
        out.push_back({path, e.s["DirName"], n, base + e.n["FileOffset"], e.n["FileSize"], e.n["ExtractSize"]}); }
    return out;
}
Bytes extract(const CpkEntry& e) {
    std::ifstream f(e.cpk, std::ios::binary); Bytes b = readAt(f, e.offset, e.packed);
    if (b.size() > 272 && !memcmp(b.data(), "CRILAYLA", 8)) b = decompress(b);
    if (e.size && b.size() != e.size) fail("Extracted size mismatch for " + e.name);
    return b;
}
Dat Dat::parse(Bytes b) {
    Dat d; if (b.size() < 32 || memcmp(b.data(), "DAT", 4)) fail("Game model container is not a DAT file");
    uint32_t n = rd<uint32_t>(b, 4), off = rd<uint32_t>(b, 8), nam = rd<uint32_t>(b, 16), siz = rd<uint32_t>(b, 20);
    if (n > 100000) fail("Unexpected DAT layout"); uint32_t nl = rd<uint32_t>(b, nam);
    for (uint32_t i = 0; i < n; i++) { uint32_t o = rd<uint32_t>(b, off + 4 * i), s = rd<uint32_t>(b, siz + 4 * i); if (s) need(b, o, s, "DAT entry");
        DatFile f; f.name = cstr(b, nam + 4 + size_t(nl) * i); if (s) f.data.assign(b.begin() + o, b.begin() + o + s);
        while (o && f.align < 4096 && o % (f.align * 2) == 0) f.align *= 2; d.files.push_back(std::move(f)); }
    d.original = std::move(b); return d;
}
DatFile* Dat::find(const std::string& ext) { for (auto& f : files) { auto l = lower(f.name); if (l.size() >= ext.size() && l.compare(l.size() - ext.size(), ext.size(), ext) == 0) return &f; } return nullptr; }
Bytes Dat::build() const {
    uint32_t off = rd<uint32_t>(original, 8), siz = rd<uint32_t>(original, 20); size_t first = original.size();
    for (size_t i = 0; i < files.size(); i++) { size_t o = rd<uint32_t>(original, off + 4 * i); if (o) first = std::min(first, o); }
    Bytes b(original.begin(), original.begin() + first);
    for (size_t i = 0; i < files.size(); i++) { if (files[i].data.empty()) { wr<uint32_t>(b, siz + 4 * i, 0); continue; }
        alignTo(b, files[i].align); wr<uint32_t>(b, off + 4 * i, uint32_t(b.size())); wr<uint32_t>(b, siz + 4 * i, uint32_t(files[i].data.size())); b.insert(b.end(), files[i].data.begin(), files[i].data.end()); }
    alignTo(b, 16); return b;
}
