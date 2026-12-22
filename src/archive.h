// CRI CPK reading and PlatinumGames DAT/DTT containers.
#pragma once
#include "common.h"
struct CpkEntry { fs::path cpk; std::string dir, name; uint64_t offset = 0, packed = 0, size = 0; };
// Finds the wanted file names (lower case) in one archive.
std::vector<CpkEntry> findInCpk(const fs::path& cpk, const std::vector<std::string>& names);
Bytes extract(const CpkEntry& e);

struct DatFile { std::string name; Bytes data; size_t align = 16; };
struct Dat {
    Bytes original; std::vector<DatFile> files;
    static Dat parse(Bytes b);
    DatFile* find(const std::string& ext);
    Bytes build() const;   // same names/order/hash table, new contents
};
