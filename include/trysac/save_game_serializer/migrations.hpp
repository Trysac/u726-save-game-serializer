/// @file
/// @brief Schema migrations for save data.
#pragma once

#include <cstdint>
#include <functional>
#include <map>

#include "trysac/save_game_serializer/archive.hpp"  // for FieldMap

namespace trysac::save_game_serializer {

/// @brief Manages a set of migrations between schema versions.
class Migrations {
 public:
  /// @brief Registers a migration from one version to another.
  /// @param from_version The starting schema version.
  /// @param to_version The target schema version.
  /// @param migration A function that transforms a FieldMap in-place.
  /// @return This object, so that calls can be chained.
  /// @throws SaveError(invalid_migration) if a migration for this pair already exists, the target version is not
  /// later than the starting one, or the function is empty.
  Migrations& add(uint32_t from_version, uint32_t to_version, const std::function<void(FieldMap&)>& migration);

  /// @brief Applies the shortest chain of migrations that brings data from `from_version` to `to_version`.
  /// @param from_version The version of the data.
  /// @param to_version The desired version.
  /// @param fields The field map to modify.
  /// @throws SaveError(missing_migration) if no chain exists; the fields are not changed.
  void apply(uint32_t from_version, uint32_t to_version, FieldMap& fields) const;

 private:
  // Starting version -> target version -> migration.
  std::map<uint32_t, std::map<uint32_t, std::function<void(FieldMap&)>>> steps_;
};

}  // namespace trysac::save_game_serializer
