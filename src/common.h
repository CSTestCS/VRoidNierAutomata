// Shared helpers: error type, logging, little-endian access and small maths.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
[[noreturn]] inline void fail(const std::string& m) { throw Error(m); }

void logf(const char* fmt, ...);                       // log.cpp
void setLogFile(const fs::path& p);
std::string utf8(const fs::path& p);
Bytes readFile(const fs::path& p);
void writeFileAtomic(const fs::path& p, const Bytes& b);

template <class T> T rd(const Bytes& b, size_t off) {
    if (off > b.size() || b.size() - off < sizeof(T)) fail("Unexpected end of data");
    T v; std::memcpy(&v, b.data() + off, sizeof(T)); return v;
}
template <class T> void wr(Bytes& b, size_t off, T v) {
    if (off > b.size() || b.size() - off < sizeof(T)) fail("Write outside buffer");
    std::memcpy(b.data() + off, &v, sizeof(T));
}
template <class T> void put(Bytes& b, T v) {
    size_t o = b.size(); b.resize(o + sizeof(T)); std::memcpy(b.data() + o, &v, sizeof(T));
}
inline void alignTo(Bytes& b, size_t a) { while (b.size() % a) b.push_back(0); }
inline void need(const Bytes& b, uint64_t off, uint64_t len, const char* what) {
    if (off > b.size() || len > b.size() - off) fail(std::string("Unexpected game file layout (") + what + ")");
}
inline std::string cstr(const Bytes& b, size_t off) {
    std::string s; while (off < b.size() && b[off] && s.size() < 512) s += char(b[off++]); return s;
}
inline std::string lower(std::string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }

struct V3 {
    double x = 0, y = 0, z = 0;
    V3 operator+(V3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(V3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(double s) const { return {x * s, y * s, z * s}; }
};
inline double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double len(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 norm(V3 a) { double l = len(a); return l > 1e-12 ? a * (1 / l) : V3{0, 1, 0}; }

struct M3 {
    double m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    V3 operator*(V3 v) const {
        return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z, m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
                m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
    }
    M3 operator*(const M3& o) const {
        M3 r;
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) {
            r.m[i][j] = 0; for (int k = 0; k < 3; k++) r.m[i][j] += m[i][k] * o.m[k][j];
        }
        return r;
    }
    M3 t() const { M3 r; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) r.m[i][j] = m[j][i]; return r; }
};
inline M3 axisAngle(V3 a, double ang) {
    a = norm(a); double c = std::cos(ang), s = std::sin(ang), k = 1 - c; M3 r;
    r.m[0][0] = c + a.x * a.x * k; r.m[0][1] = a.x * a.y * k - a.z * s; r.m[0][2] = a.x * a.z * k + a.y * s;
    r.m[1][0] = a.y * a.x * k + a.z * s; r.m[1][1] = c + a.y * a.y * k; r.m[1][2] = a.y * a.z * k - a.x * s;
    r.m[2][0] = a.z * a.x * k - a.y * s; r.m[2][1] = a.z * a.y * k + a.x * s; r.m[2][2] = c + a.z * a.z * k;
    return r;
}
// Smallest rotation turning direction a into direction b.
inline M3 minRot(V3 a, V3 b) {
    a = norm(a); b = norm(b); V3 c = cross(a, b); double s = len(c), d = dot(a, b);
    if (s < 1e-9) return d > 0 ? M3{} : axisAngle(std::fabs(a.y) < 0.9 ? cross(a, {0, 1, 0}) : cross(a, {1, 0, 0}), 3.14159265358979323846);
    return axisAngle(c, std::atan2(s, d));
}
inline double smooth(double a, double b, double x) { double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }

inline float halfToFloat(uint16_t h) {
    int e = (h >> 10) & 31, m = h & 1023; double v;
    if (e == 0) v = std::ldexp(m, -24); else if (e == 31) return m ? NAN : (h & 0x8000 ? -INFINITY : INFINITY);
    else v = std::ldexp(1024 + m, e - 25);
    return float(h & 0x8000 ? -v : v);
}
inline uint16_t floatToHalf(double f) {
    uint16_t s = f < 0 ? 0x8000 : 0; f = std::fabs(f); if (!(f > 0)) return s;
    if (f >= 65504) return s | 0x7bff;
    int e; std::frexp(f, &e); e = std::max(e + 14, 1);          // biased exponent
    int m = int(std::lround(std::ldexp(f, 25 - e)));            // includes hidden bit
    return s | uint16_t(m >= 1024 ? ((e - 1) << 10) + m : m);
}

struct Image { int w = 0, h = 0; Bytes rgba; };
using Decoder = std::function<Image(const uint8_t*, size_t)>;   // PNG/JPEG bytes -> RGBA
using Progress = std::function<void(int, const char*)>;

struct Settings {
    double heightMultiplier = 1.0;
    int maxTexture = 1024;
    bool physics = true;
    std::map<std::string, int> boneOverride;                    // vrm bone name -> 2B bone index
};
