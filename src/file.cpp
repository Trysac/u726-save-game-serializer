#include "trysac/save_game_serializer/file.hpp"

#include <cstdint>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>

#include "trysac/save_game_serializer/archive.hpp"
#include "trysac/save_game_serializer/errors.hpp"

namespace trysac::save_game_serializer {

namespace {

std::filesystem::path with_suffix(std::filesystem::path path, const std::string& suffix) {
  path += suffix;
  return path;
}

// Reads a file and checks that it holds a complete save.
std::vector<std::byte> read_save(const std::filesystem::path& path) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) {
    throw SaveError(SaveErrorCode::io_error, "the save file does not exist or is not a regular file");
  }
  const auto size = std::filesystem::file_size(path, ec);
  std::ifstream in(path, std::ios::binary);
  if (ec || !in) {
    throw SaveError(SaveErrorCode::io_error, "cannot open file for reading");
  }
  std::string chars(static_cast<size_t>(size), '\0');
  in.read(chars.data(), static_cast<std::streamsize>(size));
  if (!in) {
    throw SaveError(SaveErrorCode::io_error, "cannot read the whole file");
  }
  std::vector<std::byte> data;
  data.reserve(chars.size());
  for (const char ch : chars) {
    data.push_back(static_cast<std::byte>(ch));
  }
  detail::validate_save_data(data);
  return data;
}

bool holds_valid_save(const std::filesystem::path& path) {
  try {
    return !read_save(path).empty();
  } catch (const SaveError&) {
    return false;
  }
}

bool write_file(const std::filesystem::path& path, const std::vector<std::byte>& data) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  for (const auto b : data) {
    out.put(std::to_integer<char>(b));
  }
  out.close();
  return !out.fail();
}

[[noreturn]] void discard_and_throw(const std::filesystem::path& tmp, const std::string& message) {
  std::error_code ec;
  std::filesystem::remove(tmp, ec);
  throw SaveError(SaveErrorCode::io_error, message);
}

}  // namespace

void save_file(const std::filesystem::path& path, const std::vector<std::byte>& data) {
  detail::validate_save_data(data);
  const auto tmp = with_suffix(path, ".tmp");
  const auto bak = with_suffix(path, ".bak");

  if (!write_file(tmp, data)) {
    discard_and_throw(tmp, "cannot write the temporary file");
  }

  // Each rename replaces its target. If the program stops between the two, `load_file` finds the `.bak`.
  std::error_code ec;
  const bool keep_previous = holds_valid_save(path);
  if (keep_previous) {
    std::filesystem::rename(path, bak, ec);
    if (ec) {
      discard_and_throw(tmp, "cannot move existing file to backup");
    }
  }
  std::filesystem::rename(tmp, path, ec);
  if (ec) {
    if (keep_previous) {
      std::filesystem::rename(bak, path, ec);
    }
    discard_and_throw(tmp, "cannot rename temporary file to target");
  }
}

LoadResult load_file(const std::filesystem::path& path) {
  try {
    return LoadResult{.data = read_save(path), .recovered = false};
  } catch (const SaveError&) {
    const auto bak = with_suffix(path, ".bak");
    if (!holds_valid_save(bak)) {
      throw;
    }
    return LoadResult{.data = read_save(bak), .recovered = true};
  }
}

}  // namespace trysac::save_game_serializer
