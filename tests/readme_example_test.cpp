// The examples of README.md, with checks in place of the output.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>

#include "trysac/save_game_serializer/archive.hpp"
#include "trysac/save_game_serializer/file.hpp"
#include "trysac/save_game_serializer/migrations.hpp"

namespace sgs = trysac::save_game_serializer;

namespace {

struct Player {
  std::string name;
  int level = 1;
};

// The same function writes and reads.
void describe(sgs::Archive auto& archive, Player& player) {
  archive.field(1, player.name);
  archive.field(2, player.level);
}

}  // namespace

TEST_CASE("the README example runs as written", "[readme]") {
  const auto fields = [](auto& archive, Player& p) { describe(archive, p); };

  Player player{.name = "Alice", .level = 10};
  sgs::save_file("player.sav", sgs::save(fields, player, 1));

  Player loaded;
  const sgs::LoadResult file = sgs::load_file("player.sav");
  sgs::load(fields, loaded, file.data, 1);

  CHECK(loaded.name == "Alice");
  CHECK(loaded.level == 10);
  CHECK_FALSE(file.recovered);
  std::filesystem::remove("player.sav");
}

TEST_CASE("the README migration runs as written", "[readme]") {
  // Version 1 stored the level as a number in field 2; version 2 stores a rank name in field 3.
  const auto migrations = sgs::Migrations().add(1, 2, [](sgs::FieldMap& fields) {
    const int level = sgs::read_field<int>(fields, 2).value_or(1);
    sgs::write_field(fields, 3, std::string(level >= 10 ? "captain" : "recruit"));
    fields.erase(2);
  });

  Player player{.name = "Alice", .level = 10};
  const auto data = sgs::save([](auto& archive, Player& p) { describe(archive, p); }, player, 1);
  std::string rank;
  sgs::load([](auto& archive, std::string& r) { archive.field(3, r); }, rank, data, 2, migrations);
  CHECK(rank == "captain");
}
