// convert_test <game folder>: runs the installer natively. Test textures are raw "RAW0" w h rgba blobs.
#include "install.h"
#include <cstdio>
int main(int c, char** v) {
    if (c < 2) return 2; Installer in; in.game = v[1]; in.modDir = in.game / "VRoid"; in.progress = [](int, const char*) {}; setLogFile(in.modDir / "log.txt");
    in.decode = [](const uint8_t* p, size_t n) { Image i; if (n < 12 || memcmp(p, "RAW0", 4)) fail("bad test image"); memcpy(&i.w, p + 4, 4); memcpy(&i.h, p + 8, 4); if (n != 12 + size_t(i.w) * i.h * 4) fail("bad test image"); i.rgba.assign(p + 12, p + n); return i; };
    try { auto a = in.avatars(); if (a.empty()) { in.restore(); puts("restored"); return 0; } if (in.upToDate(a[0])) { puts("up to date"); return 0; } auto w = in.apply(a[0]); printf("applied %s\n", w.c_str()); return 0; } catch (const std::exception& e) { printf("error: %s\n", e.what()); in.restore(); return 1; }
}
