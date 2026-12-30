#include "trysac/save_game_serializer/binary.hpp"

#include <cstring>

#include "trysac/save_game_serializer/errors.hpp"

namespace trysac::save_game_serializer::detail {

BinaryWriter::BinaryWriter(std::vector<std::byte>& buffer) noexcept : buffer_(&buffer) {}

void BinaryWriter::write_byte(std::byte value) { buffer_->push_back(value); }

void BinaryWriter::write_bytes(std::span<const std::byte> bytes) {
  if (bytes.empty()) {
    return;
  }
  buffer_->insert(buffer_->end(), bytes.begin(), bytes.end());
}

void BinaryWriter::write_varint(uint64_t value) {
  while (value >= 0x80U) {
    write_byte(static_cast<std::byte>((value & 0x7FU) | 0x80U));
    value >>= 7U;
  }
  write_byte(static_cast<std::byte>(value));
}

void BinaryWriter::write_signed(int64_t value) {
  const auto uv = static_cast<uint64_t>(value);
  const auto zigzag = (uv << 1U) ^ ((value < 0) ? ~uint64_t{0} : uint64_t{0});
  write_varint(zigzag);
}

void BinaryWriter::write_float(float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  for (uint32_t i = 0; i < 4; ++i) {
    write_byte(static_cast<std::byte>((bits >> (8U * i)) & 0xFFU));
  }
}

void BinaryWriter::write_double(double value) {
  uint64_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  for (uint32_t i = 0; i < 8; ++i) {
    write_byte(static_cast<std::byte>((bits >> (8U * i)) & 0xFFU));
  }
}

const std::vector<std::byte>& BinaryWriter::buffer() const noexcept { return *buffer_; }

BinaryReader::BinaryReader(std::span<const std::byte> data) : data_(data) {}

std::byte BinaryReader::read_byte() {
  if (pos_ >= data_.size()) {
    throw SaveError(SaveErrorCode::truncated, "read past end");
  }
  const auto value = data_.subspan(pos_, 1).front();
  ++pos_;
  return value;
}

bool BinaryReader::read_flag() {
  const auto value = read_byte();
  if (value != std::byte{0} && value != std::byte{1}) {
    throw SaveError(SaveErrorCode::type_mismatch, "a flag must be 0 or 1");
  }
  return value == std::byte{1};
}

std::vector<std::byte> BinaryReader::read_bytes(size_t count) {
  if (count > data_.size() - pos_) {
    throw SaveError(SaveErrorCode::truncated, "read past end");
  }
  std::vector<std::byte> result(data_.begin() + static_cast<std::ptrdiff_t>(pos_),
                                data_.begin() + static_cast<std::ptrdiff_t>(pos_ + count));
  pos_ += count;
  return result;
}

uint64_t BinaryReader::read_varint() {
  uint64_t result = 0;
  uint32_t shift = 0;
  while (true) {
    const auto byte = static_cast<uint64_t>(std::to_integer<uint8_t>(read_byte()));
    if (shift >= 64U) {
      throw SaveError(SaveErrorCode::invalid_varint, "varint too long");
    }
    if (shift == 63U && (byte & 0x7EU) != 0U) {
      throw SaveError(SaveErrorCode::invalid_varint, "varint overflow");
    }
    result |= (byte & 0x7FU) << shift;
    if ((byte & 0x80U) == 0U) {
      break;
    }
    shift += 7U;
  }
  return result;
}

int64_t BinaryReader::read_signed() {
  const uint64_t zigzag = read_varint();
  return static_cast<int64_t>((zigzag >> 1U) ^ (~(zigzag & 1U) + 1U));
}

float BinaryReader::read_float() {
  uint32_t bits = 0;
  for (uint32_t i = 0; i < 4; ++i) {
    bits |= static_cast<uint32_t>(std::to_integer<uint8_t>(read_byte())) << (8U * i);
  }
  float value = 0.0F;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

double BinaryReader::read_double() {
  uint64_t bits = 0;
  for (uint32_t i = 0; i < 8; ++i) {
    bits |= static_cast<uint64_t>(std::to_integer<uint8_t>(read_byte())) << (8U * i);
  }
  double value = 0.0;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

std::span<const std::byte> BinaryReader::remaining() const noexcept { return data_.subspan(pos_); }
bool BinaryReader::empty() const noexcept { return pos_ >= data_.size(); }

}  // namespace trysac::save_game_serializer::detail
