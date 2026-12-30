#include "trysac/save_game_serializer/migrations.hpp"

#include <algorithm>
#include <map>
#include <queue>
#include <string>
#include <vector>

#include "trysac/save_game_serializer/errors.hpp"

namespace trysac::save_game_serializer {

Migrations& Migrations::add(uint32_t from_version, uint32_t to_version,
                            const std::function<void(FieldMap&)>& migration) {
  if (from_version == 0 || to_version <= from_version) {
    throw SaveError(SaveErrorCode::invalid_migration, "a migration must go from a version to a later one");
  }
  if (!migration) {
    throw SaveError(SaveErrorCode::invalid_migration, "the migration function is empty");
  }
  if (!steps_[from_version].try_emplace(to_version, migration).second) {
    throw SaveError(SaveErrorCode::invalid_migration, "migration already exists for this version pair");
  }
  return *this;
}

void Migrations::apply(uint32_t from_version, uint32_t to_version, FieldMap& fields) const {
  // Breadth-first search: each reached version remembers the one before it.
  std::map<uint32_t, uint32_t> previous{{from_version, from_version}};
  std::queue<uint32_t> pending;
  pending.push(from_version);
  while (!pending.empty() && !previous.contains(to_version)) {
    const uint32_t current = pending.front();
    pending.pop();
    const auto steps = steps_.find(current);
    if (steps == steps_.end()) {
      continue;
    }
    for (const auto& step : steps->second) {
      if (previous.try_emplace(step.first, current).second) {
        pending.push(step.first);
      }
    }
  }
  if (!previous.contains(to_version)) {
    throw SaveError(SaveErrorCode::missing_migration,
                    "no migration path from " + std::to_string(from_version) + " to " + std::to_string(to_version));
  }

  std::vector<uint32_t> path;
  for (uint32_t version = to_version; version != from_version; version = previous.at(version)) {
    path.push_back(version);
  }
  std::ranges::reverse(path);

  uint32_t current = from_version;
  for (const uint32_t next : path) {
    steps_.at(current).at(next)(fields);
    current = next;
  }
}

}  // namespace trysac::save_game_serializer
