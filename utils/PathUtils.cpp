#include "PathUtils.h"

namespace fs = std::filesystem;

fs::path existingFolder(const fs::path &folder, const fs::path &fallback) {
    if (folder.empty()) return fallback;
    std::error_code ec;
    fs::path p = folder.lexically_normal();
    while (true) {
        if (fs::is_directory(p, ec)) return p;
        fs::path parent = p.parent_path();
        if (parent.empty() || parent == p) return fallback;
        p = parent;
    }
}
