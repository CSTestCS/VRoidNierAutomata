#include "texture.h"
Image solid(int n, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    Image i; i.w = i.h = n; i.rgba.resize(size_t(n) * n * 4);
    for (size_t k = 0; k < i.rgba.size(); k += 4) { i.rgba[k] = r; i.rgba[k + 1] = g; i.rgba[k + 2] = b; i.rgba[k + 3] = a; }
    return i;
}
static Image half(const Image& in) {
    Image o; o.w = std::max(1, in.w / 2); o.h = std::max(1, in.h / 2); o.rgba.resize(size_t(o.w) * o.h * 4);
    for (int y = 0; y < o.h; y++) for (int x = 0; x < o.w; x++) for (int c = 0; c < 4; c++) {
        int x0 = std::min(x * 2, in.w - 1), x1 = std::min(x * 2 + 1, in.w - 1), y0 = std::min(y * 2, in.h - 1), y1 = std::min(y * 2 + 1, in.h - 1);
        auto g = [&](int X, int Y) { return int(in.rgba[(size_t(Y) * in.w + X) * 4 + c]); };
        o.rgba[(size_t(y) * o.w + x) * 4 + c] = uint8_t((g(x0, y0) + g(x1, y0) + g(x0, y1) + g(x1, y1) + 2) / 4);
    }
    return o;
}
Image resizePow2(const Image& in, int maxSize) {
    auto p2 = [&](int v) { int p = 4; while (p * 2 <= maxSize && p < v) p *= 2; return p; };
    int w = p2(in.w), h = p2(in.h); Image cur = in;
    while (cur.w >= w * 2 && cur.h >= h * 2) cur = half(cur);
    if (cur.w == w && cur.h == h) return cur;
    Image o; o.w = w; o.h = h; o.rgba.resize(size_t(w) * h * 4);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        double fx = std::clamp((x + .5) * cur.w / w - .5, 0.0, cur.w - 1.0), fy = std::clamp((y + .5) * cur.h / h - .5, 0.0, cur.h - 1.0);
        int x0 = int(fx), y0 = int(fy), x1 = std::min(x0 + 1, cur.w - 1), y1 = std::min(y0 + 1, cur.h - 1); double tx = fx - x0, ty = fy - y0;
        for (int c = 0; c < 4; c++) { auto g = [&](int X, int Y) { return double(cur.rgba[(size_t(Y) * cur.w + X) * 4 + c]); };
            o.rgba[(size_t(y) * w + x) * 4 + c] = uint8_t((g(x0, y0) * (1 - tx) + g(x1, y0) * tx) * (1 - ty) + (g(x0, y1) * (1 - tx) + g(x1, y1) * tx) * ty + .5); }
    }
    return o;
}
static void colorBlock(const uint8_t px[16][4], Bytes& out) {
    // Principal-axis endpoints, slightly inset, nearest of four palette colours.
    double mean[3] = {}, cov[3][3] = {}; for (int i = 0; i < 16; i++) for (int c = 0; c < 3; c++) mean[c] += px[i][c] / 16.0;
    for (int i = 0; i < 16; i++) for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) cov[a][b] += (px[i][a] - mean[a]) * (px[i][b] - mean[b]);
    double v[3] = {.577, .578, .576}; int big = cov[0][0] > cov[1][1] ? (cov[0][0] > cov[2][2] ? 0 : 2) : (cov[1][1] > cov[2][2] ? 1 : 2);
    for (int c = 0; c < 3; c++) v[c] = cov[big][c];
    for (int k = 0; k < 4; k++) { double n[3]; double m = 0; for (int a = 0; a < 3; a++) { n[a] = cov[a][0] * v[0] + cov[a][1] * v[1] + cov[a][2] * v[2]; m = std::max(m, std::fabs(n[a])); } if (m < 1e-9) break; for (int a = 0; a < 3; a++) v[a] = n[a] / m; }
    double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l > 1e-9) for (auto& c : v) c /= l;
    double lo = 1e9, hi = -1e9; for (int i = 0; i < 16; i++) { double d = 0; for (int c = 0; c < 3; c++) d += (px[i][c] - mean[c]) * v[c]; lo = std::min(lo, d); hi = std::max(hi, d); }
    double in = (hi - lo) / 32; lo += in; hi -= in;
    auto pack = [&](double t) { int q[3]; for (int c = 0; c < 3; c++) { double x = std::clamp(mean[c] + v[c] * t, 0.0, 255.0); q[c] = int(x * (c == 1 ? 63 : 31) / 255 + .5); } return uint16_t(q[0] << 11 | q[1] << 5 | q[2]); };
    uint16_t c0 = pack(hi), c1 = pack(lo); if (c0 < c1) std::swap(c0, c1);
    uint32_t idx = 0;
    if (c0 != c1) {
        int p[4][3]; auto un = [](uint16_t c, int* o) { int r = c >> 11, g = c >> 5 & 63, b = c & 31; o[0] = r << 3 | r >> 2; o[1] = g << 2 | g >> 4; o[2] = b << 3 | b >> 2; };
        un(c0, p[0]); un(c1, p[1]); for (int c = 0; c < 3; c++) { p[2][c] = (2 * p[0][c] + p[1][c]) / 3; p[3][c] = (p[0][c] + 2 * p[1][c]) / 3; }
        for (int i = 0; i < 16; i++) { int best = 0, bd = 1 << 30; for (int k = 0; k < 4; k++) { int d = 0; for (int c = 0; c < 3; c++) { int e = px[i][c] - p[k][c]; d += e * e; } if (d < bd) { bd = d; best = k; } } idx |= uint32_t(best) << (2 * i); }
    }
    put(out, c0); put(out, c1); put(out, idx);
}
static void alphaBlock(const uint8_t px[16][4], Bytes& out) {
    int lo = 255, hi = 0; for (int i = 0; i < 16; i++) { lo = std::min<int>(lo, px[i][3]); hi = std::max<int>(hi, px[i][3]); }
    put(out, uint8_t(hi)); put(out, uint8_t(lo)); uint64_t bits = 0;
    if (hi > lo) for (int i = 0; i < 16; i++) { int s = ((px[i][3] - lo) * 7 + (hi - lo) / 2) / (hi - lo); int code = s == 7 ? 0 : s == 0 ? 1 : 8 - s; bits |= uint64_t(code) << (3 * i); }
    for (int i = 0; i < 6; i++) put(out, uint8_t(bits >> (8 * i)));
}
Bytes encodeDds(Image img, int dxgi) {
    bool bc1 = dxgi == 71 || dxgi == 72; int mips = 1; for (int s = std::max(img.w, img.h); s > 1; s /= 2) mips++;
    Bytes b(128); std::memcpy(b.data(), "DDS ", 4);
    uint32_t h[] = {124, 0xA1007, uint32_t(img.h), uint32_t(img.w), uint32_t((img.w + 3) / 4 * ((img.h + 3) / 4) * (bc1 ? 8 : 16)), 1, uint32_t(mips)};
    std::memcpy(b.data() + 4, h, sizeof h); wr<uint32_t>(b, 76, 32); wr<uint32_t>(b, 80, 4); std::memcpy(b.data() + 84, bc1 ? "DXT1" : "DXT5", 4); wr<uint32_t>(b, 108, 0x401008);
    for (int m = 0; m < mips; m++) {
        for (int y = 0; y < img.h; y += 4) for (int x = 0; x < img.w; x += 4) {
            uint8_t px[16][4]; for (int i = 0; i < 16; i++) std::memcpy(px[i], &img.rgba[(size_t(std::min(y + i / 4, img.h - 1)) * img.w + std::min(x + i % 4, img.w - 1)) * 4], 4);
            if (!bc1) alphaBlock(px, b);
            colorBlock(px, b);
        }
        if (m + 1 < mips) img = half(img);
    }
    return b;
}
