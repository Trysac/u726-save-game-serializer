/// @file
/// @brief Error types for the save-game serializer.
#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

namespace trysac::save_game_serializer {

/// @brief Machine-readable error codes for all failures.
enum class SaveErrorCode : std::uint8_t {
  invalid_header,              ///< The magic, schema version or length field is invalid.
  unsupported_format_version,  ///< The binary format version is not supported.
  missing_migration,           ///< No migration chain reaches the target schema version.
  version_too_new,             ///< The save was written by a newer schema version.
  truncated,                   ///< The data ends before a declared length.
  checksum_mismatch,           ///< The CRC-32 of the payload does not match.
  invalid_varint,              ///< A varint is too long or overflows.
  io_error,                    ///< Reading or writing a file failed.
  type_mismatch,               ///< A stored value does not match the expected type.
  invalid_migration,           ///< A migration rule is invalid or duplicated.
  invalid_field,               ///< A field id is 0, too large or used twice in one description.
};

/// @brief Base error for the library. Carries a stable code and a human-readable message.
class SaveError : public std::runtime_error {
 public:
  /// @brief Creates a SaveError.
  /// @param code The error code.
  /// @param message A message without secrets or long input snippets.
  SaveError(SaveErrorCode code, const std::string& message);

  /// @brief Returns the error code.
  /// @return The stable machine-readable error code.
  [[nodiscard]] SaveErrorCode code() const noexcept;

 private:
  SaveErrorCode code_;  ///< The stable machine-readable error code.
};

}  // namespace trysac::save_game_serializer
