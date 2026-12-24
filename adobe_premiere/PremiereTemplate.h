#ifndef SAILVUE_PREMIERETEMPLATE_H
#define SAILVUE_PREMIERETEMPLATE_H

#include <filesystem>
#include <optional>

// Reads what sailvue has to know from a Premiere project file: gzipped XML, where objects refer to each other by ID.
namespace PremiereTemplate {
    // Where the last clip on the video tracks of 01-FIRST-CUT ends, sec: in the template, the length of the intro.
    // Build First Cut puts the cut there. 0 if the sequence is empty, nothing if the file can't be read or has none.
    std::optional<double> introSec(const std::filesystem::path &prproj);
}

#endif //SAILVUE_PREMIERETEMPLATE_H
