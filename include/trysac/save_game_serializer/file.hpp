/// @file
/// @brief File I/O with safe replacement and backup recovery.
#pragma once

#include <cstddef>
#include <filesystem>
#include <vector>

#include "trysac/save_game_serializer/errors.hpp"

namespace trysac::save_game_serializer {

/// @brief Result of load_file, indicating whether recovery from backup was needed.
struct LoadResult {
  /// @brief The loaded data (file contents).
  std::vector<std::byte> data;
  /// @brief True if the main file was corrupt and the backup was used.
  bool recovered = false;
};

/// @brief Replaces a save file through a temporary file and a rename, keeping the previous save as `.bak`.
///
/// A damaged file is not kept, so it never replaces a good `.bak`.
/// @param path The target file path.
/// @param data The bytes to write, as returned by `save`.
/// @throws SaveError(io_error) on a file failure, or the error of the check when `data` is not a valid save.
void save_file(const std::filesystem::path& path, const std::vector<std::byte>& data);

/// @brief Loads data from a file, attempting recovery from a .bak file if the main file is corrupt.
/// @param path The file path.
/// @return LoadResult with data and recovery flag.
/// @throws SaveError with the error of the main file if neither file holds a valid save.
[[nodiscard]] LoadResult load_file(const std::filesystem::path& path);

}  // namespace trysac::save_game_serializer
