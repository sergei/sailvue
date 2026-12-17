#ifndef SAILVUE_PATHUTILS_H
#define SAILVUE_PATHUTILS_H

#include <filesystem>

// The folder itself if it exists, otherwise its closest existing parent.
// Returns fallback if no parent exists (or the path is empty).
std::filesystem::path existingFolder(const std::filesystem::path &folder, const std::filesystem::path &fallback);

#endif //SAILVUE_PATHUTILS_H
