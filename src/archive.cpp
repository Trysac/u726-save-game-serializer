#include "trysac/save_game_serializer/archive.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <string>

#include "trysac/save_game_serializer/migrations.hpp"

namespace trysac::save_game_serializer {

namespace {

constexpr std::array<std::byte, 4> magic{std::byte{'S'}, std::byte{'A'}, std::byte{'V'}, std::byte{'E'}};
constexpr uint32_t format_version = 1;
constexpr size_t header_size = 16;
constexpr size_t crc_size = 4;

void append_u32(std::vector<std::byte>& out, uint32_t value) {
  for (uint32_t i = 0; i < 4; ++i) {
    out.push_back(static_cast<std::byte>((value >> (8U * i)) & 0xFFU));
  }
}

uint32_t read_u32(const std::vector<std::byte>& data, size_t offset) {
  uint32_t value = 0;
  for (uint32_t i = 0; i < 4; ++i) {
    value |= std::to_integer<uint32_t>(data.at(offset + i)) << (8U * i);
  }
  return value;
}

}  // namespace

namespace detail {

uint32_t crc32(std::span<const std::byte> data) {
  static const std::array<uint32_t, 256> table = [] {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int j = 0; j < 8; ++j) {
        c = ((c & 1U) != 0U) ? (0xEDB88320U ^ (c >> 1U)) : (c >> 1U);
      }
      t.at(i) = c;
    }
    return t;
  }();

  uint32_t c = 0xFFFFFFFFU;
  for (const auto b : data) {
    const auto idx = static_cast<size_t>((c ^ static_cast<uint32_t>(std::to_integer<uint8_t>(b))) & 0xFFU);
    c = table.at(idx) ^ (c >> 8U);
  }
  return c ^ 0xFFFFFFFFU;
}

FieldMap parse_field_map(std::span<const std::byte> data) {
  BinaryReader reader(data);
  FieldMap fields;
  while (!reader.empty()) {
    const auto id = reader.read_varint();
    if (id == 0 || id > std::numeric_limits<uint32_t>::max()) {
      throw SaveError(SaveErrorCode::invalid_field, "field id out of range");
    }
    const auto len = reader.read_varint();
    if (len > reader.remaining().size()) {
      throw SaveError(SaveErrorCode::truncated, "field length exceeds remaining bytes");
    }
    if (!fields.try_emplace(static_cast<uint32_t>(id), reader.read_bytes(static_cast<size_t>(len))).second) {
      throw SaveError(SaveErrorCode::invalid_field, "field id " + std::to_string(id) + " is repeated");
    }
  }
  return fields;
}

void write_field_map(BinaryWriter& writer, const FieldMap& fields) {
  std::vector<std::byte> content;
  BinaryWriter content_writer(content);
  for (const auto& [id, bytes] : fields) {
    content_writer.write_varint(id);
    content_writer.write_varint(bytes.size());
    content_writer.write_bytes(bytes);
  }
  writer.write_varint(content.size());
  writer.write_bytes(content);
}

FieldMap read_field_map(BinaryReader& reader) {
  const auto len = reader.read_varint();
  if (len > reader.remaining().size()) {
    throw SaveError(SaveErrorCode::truncated, "nested length exceeds remaining bytes");
  }
  return parse_field_map(reader.read_bytes(static_cast<size_t>(len)));
}

void expect_end(const BinaryReader& reader) {
  if (!reader.empty()) {
    throw SaveError(SaveErrorCode::type_mismatch, "the field holds more bytes than its type reads");
  }
}

std::vector<std::byte> frame_save(std::span<const std::byte> payload, uint32_t schema_version) {
  if (schema_version == 0) {
    throw SaveError(SaveErrorCode::invalid_header, "schema version 0 is invalid");
  }
  if (payload.size() > std::numeric_limits<uint32_t>::max() - crc_size) {
    throw SaveError(SaveErrorCode::invalid_header, "the payload does not fit a 32-bit length");
  }

  std::vector<std::byte> result(magic.begin(), magic.end());
  result.reserve(header_size + payload.size() + crc_size);
  append_u32(result, format_version);
  append_u32(result, schema_version);
  append_u32(result, static_cast<uint32_t>(payload.size() + crc_size));
  result.insert(result.end(), payload.begin(), payload.end());
  append_u32(result, crc32(result));
  return result;
}

ParsedSave parse_save(const std::vector<std::byte>& data, uint32_t target_schema_version) {
  if (data.size() < header_size) {
    throw SaveError(SaveErrorCode::truncated, "data too short for header");
  }
  if (!std::equal(magic.begin(), magic.end(), data.begin())) {
    throw SaveError(SaveErrorCode::invalid_header, "bad magic");
  }
  const uint32_t stored_format = read_u32(data, 4);
  if (stored_format != format_version) {
    throw SaveError(SaveErrorCode::unsupported_format_version,
                    "unsupported format version " + std::to_string(stored_format));
  }

  const size_t length = read_u32(data, 12);
  const size_t available = data.size() - header_size;
  if (length < crc_size) {
    throw SaveError(SaveErrorCode::invalid_header, "length too small");
  }
  if (length > available) {
    throw SaveError(SaveErrorCode::truncated, "length exceeds available bytes");
  }
  if (length < available) {
    throw SaveError(SaveErrorCode::invalid_header, "bytes after the declared length");
  }

  // The checksum comes before the schema version: a damaged version must not look like a newer save.
  const size_t crc_offset = data.size() - crc_size;
  if (crc32(std::span(data).first(crc_offset)) != read_u32(data, crc_offset)) {
    throw SaveError(SaveErrorCode::checksum_mismatch, "CRC mismatch");
  }

  const uint32_t schema_version = read_u32(data, 8);
  if (schema_version == 0) {
    throw SaveError(SaveErrorCode::invalid_header, "schema version 0 is invalid");
  }
  if (schema_version > target_schema_version) {
    throw SaveError(SaveErrorCode::version_too_new, "schema version " + std::to_string(schema_version) +
                                                        " is newer than supported version " +
                                                        std::to_string(target_schema_version));
  }

  ParsedSave parsed;
  parsed.schema_version = schema_version;
  parsed.fields = parse_field_map(std::span(data).subspan(header_size, length - crc_size));
  return parsed;
}

void validate_save_data(const std::vector<std::byte>& data) {
  (void)parse_save(data, std::numeric_limits<uint32_t>::max());
}

void apply_migrations(const Migrations& migrations, uint32_t from_version, uint32_t to_version, FieldMap& fields) {
  migrations.apply(from_version, to_version, fields);
}

}  // namespace detail

ArchiveWriter::ArchiveWriter(detail::BinaryWriter& writer, uint32_t schema_version)
    : writer_(&writer), schema_version_(schema_version) {}

void ArchiveWriter::append_field(uint32_t id, const std::vector<std::byte>& bytes) {
  if (id == 0) {
    throw SaveError(SaveErrorCode::invalid_field, "field id 0 is invalid");
  }
  if (!ids_.insert(id).second) {
    throw SaveError(SaveErrorCode::invalid_field, "field id " + std::to_string(id) + " is used twice");
  }
  writer_->write_varint(id);
  writer_->write_varint(bytes.size());
  writer_->write_bytes(bytes);
}

ArchiveReader::ArchiveReader(const FieldMap& fields, uint32_t schema_version) noexcept
    : fields_(&fields), schema_version_(schema_version) {}

}  // namespace trysac::save_game_serializer
