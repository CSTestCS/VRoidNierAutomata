#include "common.h"
#include <cstdarg>
#include <cstdio>
#include <fstream>
static fs::path g_log;
void setLogFile(const fs::path& p) { g_log = p; std::ofstream(p, std::ios::trunc); }
void logf(const char* fmt, ...) {
    char b[2048]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    if (g_log.empty()) return;
    std::ofstream f(g_log, std::ios::app); f << b << "\n";
}
std::string utf8(const fs::path& p) { auto s = p.u8string(); return std::string(s.begin(), s.end()); }
Bytes readFile(const fs::path& p) {
    std::ifstream f(p, std::ios::binary | std::ios::ate); if (!f) fail("Cannot open " + utf8(p));
    Bytes b(size_t(f.tellg())); f.seekg(0); f.read((char*)b.data(), std::streamsize(b.size()));
    if (!f) fail("Cannot read " + utf8(p)); return b;
}
void writeFileAtomic(const fs::path& p, const Bytes& b) {
    fs::path t = p; t += ".tmp";
    { std::ofstream f(t, std::ios::binary | std::ios::trunc); f.write((const char*)b.data(), std::streamsize(b.size())); f.close();
      if (!f) { std::error_code e; fs::remove(t, e); fail("Cannot write " + utf8(p) + " (disk full or folder is read-only?)"); } }
    fs::rename(t, p);
}
