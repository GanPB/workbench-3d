#pragma once

#include <filesystem>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace wb {

/// Replaces `target` with `source` in one step. std::filesystem::rename refuses
/// to overwrite an existing file on Windows, and the replace has to be atomic
/// there too, so the platform's own call is used where it exists.
inline bool replaceFile(const std::filesystem::path& source, const std::filesystem::path& target)
{
#ifdef _WIN32
    return MoveFileExW(source.c_str(), target.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    std::error_code failure;
    std::filesystem::rename(source, target, failure);
    return !failure;
#endif
}

}  // namespace wb
