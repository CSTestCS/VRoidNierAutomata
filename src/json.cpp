#include "json.h"
#include <cstdlib>
namespace {
struct P {
    const char *p, *e; int depth = 0;
    void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
    char peek() { ws(); if (p >= e) fail("The avatar file is damaged (truncated JSON)"); return *p; }
    void expect(char c) { if (peek() != c) fail("The avatar file is damaged (bad JSON)"); p++; }
    unsigned hex() { if (e - p < 4) fail("The avatar file is damaged (bad JSON)"); unsigned v = unsigned(std::strtoul(std::string(p, 4).c_str(), nullptr, 16)); p += 4; return v; }
    void u8(std::string& s, unsigned c) {
        if (c < 0x80) s += char(c);
        else if (c < 0x800) { s += char(0xC0 | c >> 6); s += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { s += char(0xE0 | c >> 12); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
        else { s += char(0xF0 | c >> 18); s += char(0x80 | (c >> 12 & 63)); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
    }
    std::string str() {
        expect('"'); std::string s;
        while (p < e && *p != '"') {
            if (*p != '\\') { s += *p++; continue; }
            if (++p >= e) break;
            char c = *p++;
            switch (c) {
                case 'n': s += '\n'; break; case 't': s += '\t'; break; case 'r': s += '\r'; break;
                case 'b': s += '\b'; break; case 'f': s += '\f'; break;
                case 'u': { unsigned v = hex();
                    if (v >= 0xD800 && v < 0xDC00 && e - p > 6 && p[0] == '\\' && p[1] == 'u') { p += 2; v = 0x10000 + ((v - 0xD800) << 10) + ((hex() - 0xDC00) & 1023); }
                    u8(s, v); break; }
                default: s += c;
            }
        }
        if (p >= e) fail("The avatar file is damaged (truncated JSON)");
        p++; return s;
    }
    bool lit(const char* w) { size_t n = strlen(w); if (size_t(e - p) >= n && !memcmp(p, w, n)) { p += n; return true; } return false; }
    Json val() {
        if (++depth > 200) fail("The avatar file is damaged (JSON nesting)");
        Json j; char c = peek();
        if (c == '{') { p++; j.t = Json::Obj; if (peek() == '}') p++; else for (;;) { ws(); auto k = str(); expect(':'); j.o[k] = val(); if (peek() == ',') { p++; continue; } expect('}'); break; } }
        else if (c == '[') { p++; j.t = Json::Arr; if (peek() == ']') p++; else for (;;) { j.a.push_back(val()); if (peek() == ',') { p++; continue; } expect(']'); break; } }
        else if (c == '"') { j.t = Json::Str; j.s = str(); }
        else if (lit("true")) { j.t = Json::Bool; j.n = 1; }
        else if (lit("false")) j.t = Json::Bool;
        else if (lit("null")) {}
        else { const char* q = p; while (p < e && (isdigit((unsigned char)*p) || strchr("+-.eE", *p))) p++; if (p == q) fail("The avatar file is damaged (bad JSON)"); j.t = Json::Num; j.n = std::strtod(std::string(q, p).c_str(), nullptr); }
        depth--; return j;
    }
};
}
Json parseJson(const char* p, const char* end) { P x{p, end}; return x.val(); }
