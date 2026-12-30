/// @file
/// @brief Low-level binary reading and writing helpers.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace trysac::save_game_serializer::detail {

/// @brief Writes binary data with little-endian order and LEB128 varints.
class BinaryWriter {
 public:
  /// @brief Constructs a writer that appends to the provided buffer.
  /// @param buffer The buffer that receives the written bytes.
  explicit BinaryWriter(std::vector<std::byte>& buffer) noexcept;

  /// @brief Writes a single byte.
  /// @param value The byte to append.
  void write_byte(std::byte value);

  /// @brief Writes raw bytes.
  /// @param bytes The bytes to append.
  void write_bytes(std::span<const std::byte> bytes);

  /// @brief Writes an unsigned integer as LEB128.
  /// @param value The value to write.
  void write_varint(uint64_t value);

  /// @brief Writes a signed integer as zigzag then LEB128.
  /// @param value The value to write.
  void write_signed(int64_t value);

  /// @brief Writes a float as its exact IEEE 754 bits (little-endian).
  /// @param value The float to write.
  void write_float(float value);

  /// @brief Writes a double as its exact IEEE 754 bits (little-endian).
  /// @param value The double to write.
  void write_double(double value);

  /// @brief Returns the accumulated buffer.
  /// @return The buffer that receives the written bytes.
  [[nodiscard]] const std::vector<std::byte>& buffer() const noexcept;

 private:
  std::vector<std::byte>* buffer_;  ///< The buffer that receives the written bytes.
};

/// @brief Reads binary data with little-endian order and LEB128 varints.
class BinaryReader {
 public:
  /// @brief Constructs a reader over the provided buffer.
  /// @param data The buffer to read from.
  /// @throws SaveError(truncated) on read past the end.
  explicit BinaryReader(std::span<const std::byte> data);

  /// @brief Reads a single byte.
  /// @return The next byte.
  /// @throws SaveError(truncated) if not enough data.
  [[nodiscard]] std::byte read_byte();

  /// @brief Reads a byte that must be 0 or 1.
  /// @return True for 1.
  /// @throws SaveError(truncated) or SaveError(type_mismatch) for any other byte.
  [[nodiscard]] bool read_flag();

  /// @brief Reads a specified number of bytes.
  /// @param count The number of bytes to read.
  /// @return The bytes that were read.
  /// @throws SaveError(truncated) if not enough data.
  [[nodiscard]] std::vector<std::byte> read_bytes(size_t count);

  /// @brief Reads an unsigned LEB128 integer.
  /// @return The decoded value.
  /// @throws SaveError(truncated) or SaveError(invalid_varint) on malformed input.
  [[nodiscard]] uint64_t read_varint();

  /// @brief Reads a zigzag-decoded signed integer.
  /// @return The decoded value.
  [[nodiscard]] int64_t read_signed();

  /// @brief Reads a float from its IEEE 754 bits.
  /// @return The decoded float.
  [[nodiscard]] float read_float();

  /// @brief Reads a double from its IEEE 754 bits.
  /// @return The decoded double.
  [[nodiscard]] double read_double();

  /// @brief Returns the remaining unread bytes.
  /// @return A view over the bytes that have not been read yet.
  [[nodiscard]] std::span<const std::byte> remaining() const noexcept;

  /// @brief Returns true if all bytes have been consumed.
  /// @return True when no unread bytes remain.
  [[nodiscard]] bool empty() const noexcept;

 private:
  std::span<const std::byte> data_;  ///< The buffer being read.
  size_t pos_ = 0;                   ///< The read offset into data_.
};

}  // namespace trysac::save_game_serializer::detail
