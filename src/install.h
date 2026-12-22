#pragma once
#include "common.h"
struct Installer {
    fs::path game, modDir; Decoder decode; Progress progress;
    std::vector<fs::path> avatars() const;            // VRoid\*.vrm, sorted
    bool upToDate(const fs::path& vrm) const;
    void restore() const;                             // remove generated files, put back anything they replaced
    std::string apply(const fs::path& vrm) const;     // returns a warning or ""
    std::string lastChoice() const; void setChoice(const std::string& name) const;
};
