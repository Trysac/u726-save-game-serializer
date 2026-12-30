/// @file
/// @brief Archive description and (de)serialization.
#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "trysac/save_game_serializer/binary.hpp"
#include "trysac/save_game_serializer/errors.hpp"

namespace trysac::save_game_serializer {

/// @brief The stored values of one object: field id to encoded bytes. Migrations work on it.
///
/// `read_field` and `write_field` convert the bytes to and from C++ values; reading a nested object as a `FieldMap`
/// gives the next level of the tree.
using FieldMap = std::map<uint32_t, std::vector<std::byte>>;

class Migrations;
class ArchiveWriter;
class ArchiveReader;

/// @brief The two archives a description receives: `ArchiveWriter` when saving, `ArchiveReader` when loading.
/// @tparam A The archive type.
template <typename A>
concept Archive = std::same_as<A, ArchiveWriter> || std::same_as<A, ArchiveReader>;

namespace detail {

template <typename T>
struct always_false : std::false_type {};

template <typename T>
struct is_optional : std::false_type {};
template <typename T>
struct is_optional<std::optional<T>> : std::true_type {};

template <typename T>
struct is_vector : std::false_type {};
template <typename T, typename A>
struct is_vector<std::vector<T, A>> : std::true_type {};

template <typename T>
struct is_map : std::false_type {};
template <typename K, typename V, typename C, typename A>
struct is_map<std::map<K, V, C, A>> : std::true_type {};

template <typename T>
struct is_variant : std::false_type {};
template <typename... Ts>
struct is_variant<std::variant<Ts...>> : std::true_type {};

/// @brief Trait to detect if T has a member serialize(ArchiveWriter&).
template <typename T, typename = void>
struct has_serialize : std::false_type {};

template <typename T>
struct has_serialize<T, std::void_t<decltype(std::declval<T&>().serialize(std::declval<ArchiveWriter&>()))>>
    : std::true_type {};

/// @brief Trait to detect if T has a const-callable member serialize(ArchiveWriter&).
template <typename T, typename = void>
struct has_const_serialize : std::false_type {};

template <typename T>
struct has_const_serialize<T, std::void_t<decltype(std::declval<const T&>().serialize(std::declval<ArchiveWriter&>()))>>
    : std::true_type {};

/// @brief CRC-32 (IEEE 802.3) over a byte range.
/// @param data The bytes to checksum.
/// @return The CRC-32 value.
[[nodiscard]] uint32_t crc32(std::span<const std::byte> data);

/// @brief Parses a field map from raw field bytes.
/// @param data The raw field bytes.
/// @return The decoded map from field id to raw value bytes.
/// @throws SaveError(truncated) on malformed lengths, SaveError(invalid_field) on a wrong or repeated id.
[[nodiscard]] FieldMap parse_field_map(std::span<const std::byte> data);

/// @brief Writes a field map in the encoding of a nested object: its length, then each field.
/// @param writer The writer that receives the bytes.
/// @param fields The fields to write.
void write_field_map(BinaryWriter& writer, const FieldMap& fields);

/// @brief Reads a nested object as a field map.
/// @param reader The reader to consume bytes from.
/// @return The fields of the nested object.
/// @throws SaveError(truncated) when the declared length exceeds the remaining bytes.
[[nodiscard]] FieldMap read_field_map(BinaryReader& reader);

/// @brief Checks that a value used all the bytes stored for it.
/// @param reader The reader after the value.
/// @throws SaveError(type_mismatch) when bytes are left over.
void expect_end(const BinaryReader& reader);

/// @brief Converts a stored integer to the type of the field.
/// @param raw The stored value.
/// @return The same value as T.
/// @throws SaveError(type_mismatch) when T cannot hold it.
template <typename T, typename Raw>
[[nodiscard]] T checked_integer(Raw raw) {
  const T value = static_cast<T>(raw);
  if (static_cast<Raw>(value) != raw) {
    throw SaveError(SaveErrorCode::type_mismatch, "the stored integer does not fit the field");
  }
  return value;
}

/// @brief Serializes a value into a BinaryWriter.
/// @param writer The writer that receives the bytes.
/// @param value The value to write.
/// @param schema_version The schema version that nested archives report.
template <typename T>
void write_value(BinaryWriter& writer, const T& value, uint32_t schema_version);

/// @brief Deserializes a value from a BinaryReader.
/// @param reader The reader to consume bytes from.
/// @param value The output value.
/// @param schema_version The schema version that nested archives report.
template <typename T>
void read_value(BinaryReader& reader, T& value, uint32_t schema_version);

/// @brief Reads a variant alternative by index.
/// @param reader The reader to consume bytes from.
/// @param var The variant to fill.
/// @param index The alternative index stored in the stream.
/// @param schema_version The schema version that nested archives report.
template <size_t I = 0, typename Variant>
void read_variant_value(BinaryReader& reader, Variant& var, size_t index, uint32_t schema_version);

}  // namespace detail

/// @brief Archive for writing. User code obtains this from save().
class ArchiveWriter {
 public:
  /// @brief Constructs with the underlying binary writer and schema version.
  /// @param writer The writer that receives the field bytes.
  /// @param schema_version The schema version written into the header.
  ArchiveWriter(detail::BinaryWriter& writer, uint32_t schema_version);

  /// @brief Adds a field with the given id and value.
  /// @tparam T Type of the value; must be serializable (primitive, container, or have serialize member).
  /// @param id Field id, must be positive and used once per object.
  /// @param value The value to write.
  /// @throws SaveError(invalid_field) when the id is 0 or repeated.
  template <typename T>
    requires(!std::is_invocable_v<const T&, ArchiveWriter&>)
  void field(uint32_t id, const T& value) {
    std::vector<std::byte> temp;
    detail::BinaryWriter temp_writer(temp);
    detail::write_value(temp_writer, value, schema_version_);
    append_field(id, temp);
  }

  /// @brief Nested archive field using a callable that describes the sub-object.
  /// @tparam F Callable taking ArchiveWriter&.
  /// @param id Field id, must be positive and used once per object.
  /// @param f The callable that describes the sub-object.
  /// @throws SaveError(invalid_field) when the id is 0 or repeated.
  template <typename F>
    requires(std::is_invocable_v<F, ArchiveWriter&>)
  void field(uint32_t id, F&& f) {
    std::vector<std::byte> content;
    detail::BinaryWriter content_writer(content);
    ArchiveWriter sub_archive(content_writer, schema_version_);
    std::forward<F>(f)(sub_archive);

    std::vector<std::byte> temp;
    detail::BinaryWriter temp_writer(temp);
    temp_writer.write_varint(content.size());
    temp_writer.write_bytes(content);
    append_field(id, temp);
  }

  /// @brief Returns the schema version.
  /// @return The schema version of this archive.
  [[nodiscard]] uint32_t schema_version() const noexcept { return schema_version_; }

 private:
  void append_field(uint32_t id, const std::vector<std::byte>& bytes);

  detail::BinaryWriter* writer_;  ///< The writer that receives the field bytes.
  uint32_t schema_version_;       ///< The schema version of this archive.
  std::set<uint32_t> ids_;        ///< The ids already written by this archive.
};

/// @brief Archive for reading. User code obtains this from load().
class ArchiveReader {
 public:
  /// @brief Constructs with a FieldMap and target schema version.
  /// @param fields The parsed fields to read from.
  /// @param schema_version The target schema version of the current code.
  ArchiveReader(const FieldMap& fields, uint32_t schema_version) noexcept;

  /// @brief Reads a field with the given id into the output value. If absent, value remains unchanged.
  /// @tparam T Type of the value; must be deserializable.
  /// @param id Field id.
  /// @param value Output value.
  /// @throws SaveError(type_mismatch) or SaveError(truncated) when the stored bytes are not a T.
  template <typename T>
    requires(!std::is_invocable_v<T&, ArchiveReader&>)
  void field(uint32_t id, T& value) {
    const auto it = fields_->find(id);
    if (it == fields_->end()) {
      return;  // default remains
    }
    const auto& raw = it->second;
    detail::BinaryReader reader(raw);
    detail::read_value(reader, value, schema_version_);
    detail::expect_end(reader);
  }

  /// @brief Nested archive field using a callable that reads the sub-object.
  /// @tparam F Callable taking ArchiveReader&.
  /// @param id Field id.
  /// @param f The callable that reads the sub-object.
  template <typename F>
    requires(std::is_invocable_v<F, ArchiveReader&>)
  void field(uint32_t id, F&& f) {
    const auto it = fields_->find(id);
    if (it == fields_->end()) {
      return;
    }
    detail::BinaryReader reader(it->second);
    const FieldMap sub_fields = detail::read_field_map(reader);
    detail::expect_end(reader);
    ArchiveReader sub_archive(sub_fields, schema_version_);
    std::forward<F>(f)(sub_archive);
  }

  /// @brief Returns the schema version.
  /// @return The target schema version of this archive.
  [[nodiscard]] uint32_t schema_version() const noexcept { return schema_version_; }

 private:
  const FieldMap* fields_;   ///< The parsed fields to read from.
  uint32_t schema_version_;  ///< The target schema version of this archive.
};

namespace detail {

template <typename T>
void write_value(BinaryWriter& writer, const T& value, uint32_t schema_version) {
  if constexpr (std::is_same_v<T, bool>) {
    writer.write_byte(value ? std::byte{1} : std::byte{0});
  } else if constexpr (std::is_same_v<T, char>) {
    // The sign of char depends on the platform; the file must not.
    writer.write_varint(static_cast<unsigned char>(value));
  } else if constexpr (std::is_same_v<T, FieldMap>) {
    write_field_map(writer, value);
  } else if constexpr (std::is_integral_v<T>) {
    if constexpr (std::is_signed_v<T>) {
      writer.write_signed(static_cast<int64_t>(value));
    } else {
      writer.write_varint(static_cast<uint64_t>(value));
    }
  } else if constexpr (std::is_floating_point_v<T>) {
    if constexpr (std::is_same_v<T, float>) {
      writer.write_float(value);
    } else {
      static_assert(std::is_same_v<T, double>, "long double has no portable encoding");
      writer.write_double(value);
    }
  } else if constexpr (std::is_same_v<T, std::string>) {
    writer.write_varint(static_cast<uint64_t>(value.size()));
    writer.write_bytes(std::as_bytes(std::span(value.data(), value.size())));
  } else if constexpr (std::is_enum_v<T>) {
    using underlying = std::underlying_type_t<T>;
    write_value(writer, static_cast<underlying>(value), schema_version);
  } else if constexpr (is_optional<T>::value) {
    if (value.has_value()) {
      writer.write_byte(std::byte{1});
      write_value(writer, *value, schema_version);
    } else {
      writer.write_byte(std::byte{0});
    }
  } else if constexpr (is_vector<T>::value) {
    writer.write_varint(static_cast<uint64_t>(value.size()));
    for (const auto& elem : value) {
      write_value(writer, elem, schema_version);
    }
  } else if constexpr (is_map<T>::value) {
    writer.write_varint(static_cast<uint64_t>(value.size()));
    for (const auto& [k, v] : value) {
      write_value(writer, k, schema_version);
      write_value(writer, v, schema_version);
    }
  } else if constexpr (is_variant<T>::value) {
    const auto index = value.index();
    writer.write_varint(static_cast<uint64_t>(index));
    std::visit([&writer, schema_version](const auto& alt) { write_value(writer, alt, schema_version); }, value);
  } else if constexpr (has_serialize<T>::value) {
    std::vector<std::byte> temp;
    BinaryWriter temp_writer(temp);
    ArchiveWriter sub_archive(temp_writer, schema_version);
    if constexpr (has_const_serialize<T>::value) {
      value.serialize(sub_archive);
    } else {
      T copy = value;
      copy.serialize(sub_archive);
    }
    writer.write_varint(static_cast<uint64_t>(temp.size()));
    writer.write_bytes(temp);
  } else {
    static_assert(always_false<T>::value, "Unsupported serialization type");
  }
}

template <typename T>
void read_value(BinaryReader& reader, T& value, uint32_t schema_version) {
  if constexpr (std::is_same_v<T, bool>) {
    value = reader.read_flag();
  } else if constexpr (std::is_same_v<T, char>) {
    value = static_cast<char>(checked_integer<unsigned char>(reader.read_varint()));
  } else if constexpr (std::is_same_v<T, FieldMap>) {
    value = read_field_map(reader);
  } else if constexpr (std::is_integral_v<T>) {
    if constexpr (std::is_signed_v<T>) {
      value = checked_integer<T>(reader.read_signed());
    } else {
      value = checked_integer<T>(reader.read_varint());
    }
  } else if constexpr (std::is_floating_point_v<T>) {
    if constexpr (std::is_same_v<T, float>) {
      value = reader.read_float();
    } else {
      value = reader.read_double();
    }
  } else if constexpr (std::is_same_v<T, std::string>) {
    const auto len = reader.read_varint();
    if (len > reader.remaining().size()) {
      throw SaveError(SaveErrorCode::truncated, "string length exceeds remaining bytes");
    }
    const auto bytes = reader.read_bytes(static_cast<size_t>(len));
    value.clear();
    value.reserve(bytes.size());
    for (const auto b : bytes) {
      value.push_back(std::to_integer<char>(b));
    }
  } else if constexpr (std::is_enum_v<T>) {
    using underlying = std::underlying_type_t<T>;
    underlying temp{};
    read_value(reader, temp, schema_version);
    value = static_cast<T>(temp);
  } else if constexpr (is_optional<T>::value) {
    if (reader.read_flag()) {
      typename T::value_type val{};
      read_value(reader, val, schema_version);
      value = std::move(val);
    } else {
      value.reset();
    }
  } else if constexpr (is_vector<T>::value) {
    const auto len = reader.read_varint();
    if (len > reader.remaining().size()) {
      throw SaveError(SaveErrorCode::truncated, "vector length exceeds remaining bytes");
    }
    value.clear();
    value.reserve(static_cast<size_t>(len));
    for (size_t i = 0; i < static_cast<size_t>(len); ++i) {
      typename T::value_type elem{};
      read_value(reader, elem, schema_version);
      value.push_back(std::move(elem));
    }
  } else if constexpr (is_map<T>::value) {
    const auto len = reader.read_varint();
    if (len > reader.remaining().size()) {
      throw SaveError(SaveErrorCode::truncated, "map length exceeds remaining bytes");
    }
    value.clear();
    for (size_t i = 0; i < static_cast<size_t>(len); ++i) {
      typename T::key_type k{};
      typename T::mapped_type v{};
      read_value(reader, k, schema_version);
      read_value(reader, v, schema_version);
      value.emplace(std::move(k), std::move(v));
    }
  } else if constexpr (is_variant<T>::value) {
    const auto index = reader.read_varint();
    if (index >= std::variant_size_v<T>) {
      throw SaveError(SaveErrorCode::type_mismatch, "variant index out of range");
    }
    read_variant_value(reader, value, static_cast<size_t>(index), schema_version);
  } else if constexpr (has_serialize<T>::value) {
    const FieldMap sub_fields = read_field_map(reader);
    ArchiveReader sub_archive(sub_fields, schema_version);
    value.serialize(sub_archive);
  } else {
    static_assert(always_false<T>::value, "Unsupported deserialization type");
  }
}

template <size_t I, typename Variant>
void read_variant_value(BinaryReader& reader, Variant& var, size_t index, uint32_t schema_version) {
  if constexpr (I == std::variant_size_v<Variant>) {
    throw SaveError(SaveErrorCode::type_mismatch, "variant index out of range");
  } else {
    if (index == I) {
      using Alt = std::variant_alternative_t<I, Variant>;
      Alt alt{};
      read_value(reader, alt, schema_version);
      var.template emplace<I>(std::move(alt));
      return;
    }
    read_variant_value<I + 1>(reader, var, index, schema_version);
  }
}

/// @brief Result of parsing and validating a save buffer.
struct ParsedSave {
  FieldMap fields;              ///< The decoded field map of the payload.
  uint32_t schema_version = 0;  ///< The schema version stored in the header.
};

/// @brief Puts the header and the CRC-32 around a payload.
/// @param payload The encoded fields.
/// @param schema_version The schema version of the payload.
/// @return The full save bytes.
/// @throws SaveError(invalid_header) when the schema version is 0 or the payload does not fit a 32-bit length.
[[nodiscard]] std::vector<std::byte> frame_save(std::span<const std::byte> payload, uint32_t schema_version);

/// @brief Validates a full save buffer: header, length, CRC and parses its fields.
/// @param data The full save bytes.
/// @param target_schema_version The schema version of the current code.
/// @return The parsed save.
[[nodiscard]] ParsedSave parse_save(const std::vector<std::byte>& data, uint32_t target_schema_version);

/// @brief Validates only the header, length and CRC of a save buffer.
/// @param data The full save bytes.
void validate_save_data(const std::vector<std::byte>& data);

/// @brief Applies a migration chain through the Migrations object.
/// @param migrations The migration rules to use.
/// @param from_version The schema version of the data.
/// @param to_version The desired schema version.
/// @param fields The field map to transform in place.
void apply_migrations(const Migrations& migrations, uint32_t from_version, uint32_t to_version, FieldMap& fields);

}  // namespace detail

/// @brief Writes serialized data for a value using its describe function.
/// @tparam Describe Callable taking ArchiveWriter& and T&.
/// @tparam T The value type.
/// @param describe The function that lists fields.
/// @param value The value to save.
/// @param schema_version The current schema version.
/// @return A byte buffer containing the full save file (header, payload, CRC).
/// @throws SaveError(invalid_field) on a wrong field id, SaveError(invalid_header) when the schema version is 0.
template <typename Describe, typename T>
[[nodiscard]] std::vector<std::byte> save(Describe&& describe, T& value, uint32_t schema_version) {
  std::vector<std::byte> payload;
  detail::BinaryWriter writer(payload);
  ArchiveWriter archive(writer, schema_version);
  std::forward<Describe>(describe)(archive, value);
  return detail::frame_save(payload, schema_version);
}

/// @brief Reads one stored field as a C++ value, for use in migrations.
/// @tparam T The type the field was saved with, or `FieldMap` for a nested object.
/// @param fields The fields to read from.
/// @param id Field id.
/// @return The value, or nothing when the field is absent.
/// @throws SaveError(type_mismatch) or SaveError(truncated) when the stored bytes are not a T.
template <typename T>
[[nodiscard]] std::optional<T> read_field(const FieldMap& fields, uint32_t id) {
  if (!fields.contains(id)) {
    return std::nullopt;
  }
  T value{};
  ArchiveReader(fields, 0).field(id, value);
  return value;
}

/// @brief Stores a C++ value as a field, replacing the one with the same id, for use in migrations.
/// @tparam T The type the current description reads the field with, or `FieldMap` for a nested object.
/// @param fields The fields to change.
/// @param id Field id, must be positive.
/// @param value The value to store.
/// @throws SaveError(invalid_field) when the id is 0.
template <typename T>
void write_field(FieldMap& fields, uint32_t id, const T& value) {
  if (id == 0) {
    throw SaveError(SaveErrorCode::invalid_field, "field id 0 is invalid");
  }
  std::vector<std::byte> bytes;
  detail::BinaryWriter writer(bytes);
  detail::write_value(writer, value, 0);
  fields.insert_or_assign(id, std::move(bytes));
}

/// @brief Reads serialized data into a value using its describe function, without migrations.
///
/// Data of an older schema version is read as it is: absent fields keep their value.
/// @tparam Describe Callable taking ArchiveReader& and T&.
/// @tparam T The value type.
/// @param describe The function that lists fields.
/// @param value The output value.
/// @param data The input bytes.
/// @param target_schema_version The schema version of the current code.
/// @throws SaveError on any failure. After `type_mismatch` or `truncated` some fields of `value` may already be read.
template <typename Describe, typename T>
void load(Describe&& describe, T& value, const std::vector<std::byte>& data, uint32_t target_schema_version) {
  const detail::ParsedSave parsed = detail::parse_save(data, target_schema_version);
  ArchiveReader reader(parsed.fields, target_schema_version);
  std::forward<Describe>(describe)(reader, value);
}

/// @brief Reads serialized data into a value using its describe function, applying migrations if needed.
/// @tparam Describe Callable taking ArchiveReader& and T&.
/// @tparam T The value type.
/// @param describe The function that lists fields.
/// @param value The output value.
/// @param data The input bytes.
/// @param target_schema_version The schema version of the current code.
/// @param migrations Migrations to apply if the data is older.
/// @throws SaveError on any failure. After `type_mismatch` or `truncated` some fields of `value` may already be read.
template <typename Describe, typename T>
void load(Describe&& describe, T& value, const std::vector<std::byte>& data, uint32_t target_schema_version,
          const Migrations& migrations) {
  detail::ParsedSave parsed = detail::parse_save(data, target_schema_version);
  if (parsed.schema_version < target_schema_version) {
    detail::apply_migrations(migrations, parsed.schema_version, target_schema_version, parsed.fields);
  }
  ArchiveReader reader(parsed.fields, target_schema_version);
  std::forward<Describe>(describe)(reader, value);
}

}  // namespace trysac::save_game_serializer
