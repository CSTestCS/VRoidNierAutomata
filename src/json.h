// Minimal JSON reader (enough for glTF).
#pragma once
#include "common.h"
struct Json {
    enum T { Null, Bool, Num, Str, Arr, Obj } t = Null;
    double n = 0; std::string s; std::vector<Json> a; std::map<std::string, Json> o;
    static const Json& null() { static Json j; return j; }
    const Json& operator[](const char* k) const { auto i = o.find(k); return i == o.end() ? null() : i->second; }
    const Json& operator[](size_t i) const { return i < a.size() ? a[i] : null(); }
    bool has(const char* k) const { return o.count(k) > 0; }
    explicit operator bool() const { return t != Null; }
    double num(double d = 0) const { return t == Num ? n : (t == Bool ? n : d); }
    int i(int d = -1) const { return t == Num && std::fabs(n) < 2e9 ? int(n) : d; }
    size_t size() const { return a.size(); }
};
Json parseJson(const char* p, const char* end);
