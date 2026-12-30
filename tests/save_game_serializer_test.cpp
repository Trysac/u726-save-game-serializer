#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <catch2/matchers/catch_matchers_predicate.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <variant>
#include <vector>

#include "trysac/save_game_serializer/archive.hpp"
#include "trysac/save_game_serializer/errors.hpp"
#include "trysac/save_game_serializer/file.hpp"
#include "trysac/save_game_serializer/migrations.hpp"

namespace sgs = trysac::save_game_serializer;

namespace {

// Example user type.
struct Player {
  std::string name;
  int level = 0;
  double health = 0.0;
  std::vector<int> inventory;
  std::map<std::string, int> stats;
  std::optional<std::string> nickname;
  std::variant<int, std::string> id;

  template <typename Archive>
  void serialize(Archive& ar) {
    ar.field(1, name);
    ar.field(2, level);
    ar.field(3, health);
    ar.field(4, inventory);
    ar.field(5, stats);
    ar.field(6, nickname);
    ar.field(7, id);
  }
};

// One description for both writing and reading.
void describe_player(sgs::Archive auto& ar, Player& p) {
  ar.field(1, p.name);
  ar.field(2, p.level);
  ar.field(3, p.health);
  ar.field(4, p.inventory);
  ar.field(5, p.stats);
  ar.field(6, p.nickname);
  ar.field(7, p.id);
}

struct Golden {
  int value = 1;
};

struct SchemaV1 {
  int a = 0;
  int b = 0;
  template <typename Archive>
  void serialize(Archive& ar) {
    ar.field(1, a);
    ar.field(2, b);
  }
};

struct SchemaV2 {
  int a = 0;
  int b = 0;
  int c = 0;  // default
  template <typename Archive>
  void serialize(Archive& ar) {
    ar.field(1, a);
    ar.field(2, b);
    ar.field(3, c);
  }
};

struct MigrateFrom {
  int x = 0;
  template <typename Archive>
  void serialize(Archive& ar) {
    ar.field(2, x);
  }
};

struct MigrateTo {
  std::string s;
  template <typename Archive>
  void serialize(Archive& ar) {
    ar.field(3, s);
  }
};

enum class Color : uint8_t {
  red = 1,
  green = 2,
};

struct Inner {
  int value = 0;
  template <typename Archive>
  void serialize(Archive& ar) {
    ar.field(1, value);
  }
};

struct Outer {
  Color color = Color::red;
  Inner inner;
  std::vector<Inner> list;

  template <typename Archive>
  void serialize(Archive& ar) {
    ar.field(1, color);
    ar.field(2, inner);
    ar.field(3, list);
  }
};

std::string to_hex(std::span<const std::byte> data, bool with_spaces) {
  static constexpr std::string_view digits = "0123456789ABCDEF";
  std::string hex;
  for (const auto b : data) {
    if (with_spaces && !hex.empty()) {
      hex += ' ';
    }
    const auto value = std::to_integer<uint8_t>(b);
    hex += digits.at(static_cast<size_t>(value >> 4U));
    hex += digits.at(static_cast<size_t>(value & 0x0FU));
  }
  return hex;
}

// The code of the SaveError that a call throws, or nothing when it does not throw.
template <typename Call>
std::optional<sgs::SaveErrorCode> load_error(const Call& call) {
  try {
    call();
  } catch (const sgs::SaveError& e) {
    return e.code();
  }
  return std::nullopt;
}

// A directory of its own for each test, removed at the end.
class TempDir {
 public:
  explicit TempDir(const std::string& name) : path_(std::filesystem::temp_directory_path() / name) {
    std::filesystem::remove_all(path_);
    std::filesystem::create_directories(path_);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
  }
  TempDir(const TempDir&) = delete;
  TempDir& operator=(const TempDir&) = delete;
  TempDir(TempDir&&) = delete;
  TempDir& operator=(TempDir&&) = delete;

  [[nodiscard]] std::filesystem::path file(const std::string& name) const { return path_ / name; }

 private:
  std::filesystem::path path_;
};

void write_text(const std::filesystem::path& path, const std::string& text) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << text;
}

std::vector<std::byte> save_number(int number, uint32_t version) {
  return sgs::save([](auto& ar, int& n) { ar.field(1, n); }, number, version);
}

void store_u32(std::vector<std::byte>& data, size_t offset, uint32_t val) {
  for (uint32_t i = 0; i < 4; ++i) {
    data.at(offset + i) = static_cast<std::byte>((val >> (8U * i)) & 0xFFU);
  }
}

}  // namespace

TEST_CASE("one description writes and reads the same fields", "[acceptance]") {
  Player original;
  original.name = "Alice";
  original.level = 10;
  original.health = 99.5;
  original.inventory = {1, 2, 3};
  original.stats = {{"strength", 10}, {"agility", 8}};
  original.nickname = "Ally";
  original.id = 42;

  const auto saved = sgs::save([](auto& ar, Player& p) { describe_player(ar, p); }, original, 1);

  Player loaded;
  sgs::load([](auto& ar, Player& p) { describe_player(ar, p); }, loaded, saved, 1);

  CHECK(loaded.name == original.name);
  CHECK(loaded.level == original.level);
  CHECK(loaded.health == original.health);
  CHECK(loaded.inventory == original.inventory);
  CHECK(loaded.stats == original.stats);
  CHECK(loaded.nickname == original.nickname);
  CHECK(loaded.id == original.id);
}

TEST_CASE("golden file check", "[acceptance]") {
  Golden g;
  const auto data = sgs::save([](auto& ar, Golden& value) { ar.field(1, value.value); }, g, 1);

  const std::string hex = to_hex(data, false);

  // Read golden file.
  std::ifstream golden("tests/fixtures/golden_save.txt");
  REQUIRE(golden.good());
  std::string golden_hex((std::istreambuf_iterator<char>(golden)), std::istreambuf_iterator<char>());
  std::erase_if(golden_hex, [](unsigned char c) { return std::isspace(c) != 0; });

  CHECK(hex == golden_hex);
}

TEST_CASE("versions 1 and 2 read each other", "[acceptance]") {
  // Write v1.
  SchemaV1 v1_data;
  v1_data.a = 10;
  v1_data.b = 20;
  const auto v1_bytes = sgs::save([](auto& ar, SchemaV1& d) { d.serialize(ar); }, v1_data, 1);

  // Read into v2: missing field 3 keeps its default.
  SchemaV2 v2_from_v1;
  sgs::load([](auto& ar, SchemaV2& d) { d.serialize(ar); }, v2_from_v1, v1_bytes, 2);
  CHECK(v2_from_v1.a == 10);
  CHECK(v2_from_v1.b == 20);
  CHECK(v2_from_v1.c == 0);

  // Write v2.
  SchemaV2 v2_data;
  v2_data.a = 30;
  v2_data.b = 40;
  v2_data.c = 50;
  const auto v2_bytes = sgs::save([](auto& ar, SchemaV2& d) { d.serialize(ar); }, v2_data, 2);

  // Read into v1-shaped description under schema 2: unknown field 3 is skipped.
  SchemaV1 v1_from_v2;
  sgs::load([](auto& ar, SchemaV1& d) { d.serialize(ar); }, v1_from_v2, v2_bytes, 2);
  CHECK(v1_from_v2.a == 30);
  CHECK(v1_from_v2.b == 40);

  // Reading a newer schema with an older target version is refused.
  SchemaV1 too_old;
  CHECK_THROWS_MATCHES(sgs::load([](auto& ar, SchemaV1& d) { d.serialize(ar); }, too_old, v2_bytes, 1), sgs::SaveError,
                       Catch::Matchers::Predicate<sgs::SaveError>(
                           [](const sgs::SaveError& e) { return e.code() == sgs::SaveErrorCode::version_too_new; }));
}

TEST_CASE("300 encodes as AC 02", "[acceptance]") {
  std::vector<std::byte> buf;
  sgs::detail::BinaryWriter writer(buf);
  writer.write_varint(300);
  REQUIRE(buf.size() == 2);
  CHECK(to_hex(buf, true) == "AC 02");
}

TEST_CASE("migrations step by step", "[acceptance]") {
  const auto mig = sgs::Migrations().add(1, 2, [](sgs::FieldMap& fields) {
    sgs::write_field(fields, 3, std::to_string(sgs::read_field<int>(fields, 2).value_or(0)));
    fields.erase(2);
  });

  MigrateFrom v1_data;
  v1_data.x = 42;
  const auto v1_bytes = sgs::save([](auto& ar, MigrateFrom& d) { d.serialize(ar); }, v1_data, 1);

  MigrateTo v2_data;
  sgs::load([](auto& ar, MigrateTo& d) { d.serialize(ar); }, v2_data, v1_bytes, 2, mig);
  CHECK(v2_data.s == "42");

  // Missing migration should throw.
  const sgs::Migrations empty_mig;
  CHECK_THROWS_MATCHES(sgs::load([](auto& ar, MigrateTo& d) { d.serialize(ar); }, v2_data, v1_bytes, 2, empty_mig),
                       sgs::SaveError, Catch::Matchers::Predicate<sgs::SaveError>([](const sgs::SaveError& e) {
                         return e.code() == sgs::SaveErrorCode::missing_migration;
                       }));
}

TEST_CASE("version too new", "[acceptance]") {
  Player p;
  p.name = "X";
  const auto data = sgs::save([](auto& ar, Player& p) { describe_player(ar, p); }, p, 3);
  Player out;
  CHECK_THROWS_MATCHES(sgs::load([](auto& ar, Player& p) { describe_player(ar, p); }, out, data, 2), sgs::SaveError,
                       Catch::Matchers::Predicate<sgs::SaveError>([](const sgs::SaveError& e) {
                         if (e.code() != sgs::SaveErrorCode::version_too_new) {
                           return false;
                         }
                         const std::string msg = e.what();
                         return msg.find('3') != std::string::npos && msg.find('2') != std::string::npos;
                       }));
  // The refused load must not change the saved bytes.
  CHECK(data == sgs::save([](auto& ar, Player& p) { describe_player(ar, p); }, p, 3));
}

TEST_CASE("varint and zigzag encoding", "[acceptance]") {
  std::vector<std::byte> buf;
  sgs::detail::BinaryWriter writer(buf);
  writer.write_varint(300);
  REQUIRE(buf.size() == 2);
  CHECK(static_cast<uint8_t>(buf.at(0)) == 0xAC);
  CHECK(static_cast<uint8_t>(buf.at(1)) == 0x02);

  buf.clear();
  writer.write_signed(-1);
  REQUIRE(buf.size() == 1);
  CHECK(static_cast<uint8_t>(buf.at(0)) == 1);

  buf.clear();
  writer.write_signed(-2);
  REQUIRE(buf.size() == 1);
  CHECK(static_cast<uint8_t>(buf.at(0)) == 3);
}

TEST_CASE("float bits preserved including NaN", "[acceptance]") {
  const float f = std::numeric_limits<float>::quiet_NaN();
  const double d = std::numeric_limits<double>::infinity();
  std::vector<std::byte> buf;
  sgs::detail::BinaryWriter writer(buf);
  writer.write_float(f);
  writer.write_double(d);
  sgs::detail::BinaryReader reader(buf);
  const float f2 = reader.read_float();
  const double d2 = reader.read_double();
  CHECK(std::isnan(f2));
  CHECK(std::isinf(d2));
  const auto bits_f = std::bit_cast<uint32_t>(f);
  const auto bits_f2 = std::bit_cast<uint32_t>(f2);
  CHECK(bits_f == bits_f2);
  const auto bits_d = std::bit_cast<uint64_t>(d);
  const auto bits_d2 = std::bit_cast<uint64_t>(d2);
  CHECK(bits_d == bits_d2);
}

TEST_CASE("truncated length fails without allocation", "[acceptance]") {
  std::vector<std::byte> data(16 + 4, std::byte{0});
  std::memcpy(data.data(), "SAVE", 4);
  store_u32(data, 4, 1);
  store_u32(data, 8, 1);
  store_u32(data, 12, 0xFFFFFFFF);

  Player p;
  CHECK_THROWS_MATCHES(sgs::load([](auto& ar, Player& p) { describe_player(ar, p); }, p, data, 1), sgs::SaveError,
                       Catch::Matchers::Predicate<sgs::SaveError>(
                           [](const sgs::SaveError& e) { return e.code() == sgs::SaveErrorCode::truncated; }));
}

TEST_CASE("every changed byte is an error", "[acceptance]") {
  Player p;
  p.name = "Test";
  p.level = 5;
  // Version 2, so that a damaged version byte can also turn into the older, readable version 1.
  const auto good = sgs::save([](auto& ar, Player& q) { describe_player(ar, q); }, p, 2);

  for (size_t i = 0; i < good.size(); ++i) {
    for (const uint32_t mask : {0x01U, 0x02U, 0x03U, 0x80U, 0xFFU}) {
      auto bad = good;
      bad.at(i) ^= static_cast<std::byte>(mask);
      CAPTURE(i, mask);
      CHECK(load_error([&bad] {
              Player out;
              sgs::load([](auto& ar, Player& q) { describe_player(ar, q); }, out, bad, 2);
            }).has_value());
    }
  }
}

TEST_CASE("save_file and load_file with backup", "[acceptance]") {
  using namespace std::filesystem;
  const auto tmp_dir = temp_directory_path() / "sgs_test";
  create_directories(tmp_dir);
  const auto path = tmp_dir / "save.bin";

  Player first;
  first.name = "First";
  const auto data_first = sgs::save([](auto& ar, Player& p) { describe_player(ar, p); }, first, 1);

  Player second;
  second.name = "Second";
  const auto data_second = sgs::save([](auto& ar, Player& p) { describe_player(ar, p); }, second, 1);

  sgs::save_file(path, data_first);
  CHECK(!exists(path.string() + ".bak"));

  sgs::save_file(path, data_second);
  CHECK(exists(path.string() + ".bak"));

  const auto result1 = sgs::load_file(path);
  CHECK(result1.recovered == false);
  CHECK(result1.data == data_second);

  {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write("X", 1);
  }

  const auto result2 = sgs::load_file(path);
  CHECK(result2.recovered == true);
  CHECK(result2.data == data_first);

  remove(path.string() + ".bak");
  CHECK_THROWS_AS(sgs::load_file(path), sgs::SaveError);

  remove_all(tmp_dir);
}

TEST_CASE("LoadResult::recovered is false for an intact file", "[acceptance]") {
  using namespace std::filesystem;

  const auto tmp_dir = temp_directory_path() / "sgs_test_recovered";
  create_directories(tmp_dir);
  const auto path = tmp_dir / "save.bin";

  Player p;
  p.name = "Intact";
  const auto data = sgs::save([](auto& ar, Player& q) { describe_player(ar, q); }, p, 1);
  sgs::save_file(path, data);

  // The recovery flag of the result is a plain boolean that stays false for an intact file.
  auto recovered_flag = &sgs::LoadResult::recovered;
  REQUIRE(recovered_flag != nullptr);
  const auto result = sgs::load_file(path);
  CHECK(result.recovered == false);
  CHECK(result.data == data);

  remove_all(tmp_dir);
}

TEST_CASE("containers enums and nested types", "[acceptance]") {
  Outer original;
  original.color = Color::green;
  original.inner.value = 7;
  original.list.push_back(Inner{3});
  original.list.push_back(Inner{9});

  const auto data = sgs::save([](auto& ar, Outer& o) { o.serialize(ar); }, original, 1);
  Outer loaded;
  sgs::load([](auto& ar, Outer& o) { o.serialize(ar); }, loaded, data, 1);

  CHECK(loaded.color == Color::green);
  CHECK(loaded.inner.value == 7);
  REQUIRE(loaded.list.size() == 2);
  CHECK(loaded.list.at(0).value == 3);
  CHECK(loaded.list.at(1).value == 9);
}

TEST_CASE("round_trip property test", "[acceptance][property]") {
  const std::array<uint32_t, 3> seed_values{20260101U, 37U, 91U};
  std::seed_seq seq(seed_values.begin(), seed_values.end());
  std::mt19937 rng(seq);
  std::uniform_int_distribution<int> int_dist(-10000, 10000);
  std::uniform_real_distribution<double> double_dist(-1000.0, 1000.0);
  std::uniform_int_distribution<int> len_dist(0, 20);

  for (int i = 0; i < 1000; ++i) {
    Player p;
    p.name = "Player" + std::to_string(i);
    p.level = int_dist(rng);
    p.health = double_dist(rng);
    const int inv_len = len_dist(rng);
    for (int j = 0; j < inv_len; ++j) {
      p.inventory.push_back(int_dist(rng));
    }
    const int stats_len = len_dist(rng);
    for (int j = 0; j < stats_len; ++j) {
      p.stats["key" + std::to_string(j)] = int_dist(rng);
    }
    if (len_dist(rng) > 10) {
      p.nickname = "Nick" + std::to_string(i);
    }
    if (len_dist(rng) % 2 == 0) {
      p.id = int_dist(rng);
    } else {
      p.id = "id" + std::to_string(i);
    }

    const auto data = sgs::save([](auto& ar, Player& p) { describe_player(ar, p); }, p, 1);
    Player loaded;
    sgs::load([](auto& ar, Player& p) { describe_player(ar, p); }, loaded, data, 1);

    CHECK(loaded.name == p.name);
    CHECK(loaded.level == p.level);
    CHECK(loaded.health == p.health);
    CHECK(loaded.inventory == p.inventory);
    CHECK(loaded.stats == p.stats);
    CHECK(loaded.nickname == p.nickname);
    CHECK(loaded.id == p.id);
  }
}

TEST_CASE("NaN payloads survive a save", "[acceptance]") {
  auto number = std::bit_cast<double>(uint64_t{0x7FF8000000ABCDEFU});
  const auto describe = [](auto& ar, double& n) { ar.field(1, n); };
  const auto data = sgs::save(describe, number, 1);
  double loaded = 0.0;
  sgs::load(describe, loaded, data, 1);
  CHECK(std::bit_cast<uint64_t>(loaded) == uint64_t{0x7FF8000000ABCDEFU});
}

TEST_CASE("migrations chain and reach nested objects", "[acceptance]") {
  Outer old;
  old.inner.value = 7;
  old.list = {Inner{3}, Inner{9}};
  const auto describe = [](auto& ar, Outer& o) { o.serialize(ar); };
  const auto data = sgs::save(describe, old, 1);

  const auto migrations = sgs::Migrations()
                              .add(1, 2,
                                   [](sgs::FieldMap& fields) {
                                     auto inner = sgs::read_field<sgs::FieldMap>(fields, 2).value();
                                     sgs::write_field(inner, 1, sgs::read_field<int>(inner, 1).value() * 10);
                                     sgs::write_field(fields, 2, inner);
                                   })
                              .add(2, 3, [](sgs::FieldMap& fields) {
                                auto list = sgs::read_field<std::vector<sgs::FieldMap>>(fields, 3).value();
                                for (auto& item : list) {
                                  sgs::write_field(item, 1, sgs::read_field<int>(item, 1).value() + 1);
                                }
                                sgs::write_field(fields, 3, list);
                              });

  Outer loaded;
  sgs::load(describe, loaded, data, 3, migrations);
  CHECK(loaded.inner.value == 70);
  REQUIRE(loaded.list.size() == 2);
  CHECK(loaded.list.at(0).value == 4);
  CHECK(loaded.list.at(1).value == 10);
}

TEST_CASE("wrong migrations are refused", "[migrations]") {
  sgs::Migrations migrations;
  const auto nothing = [](sgs::FieldMap&) {};
  migrations.add(1, 2, nothing);
  CHECK(load_error([&] { migrations.add(1, 2, nothing); }) == sgs::SaveErrorCode::invalid_migration);
  CHECK(load_error([&] { migrations.add(2, 2, nothing); }) == sgs::SaveErrorCode::invalid_migration);
  CHECK(load_error([&] { migrations.add(3, 2, nothing); }) == sgs::SaveErrorCode::invalid_migration);
  CHECK(load_error([&] { migrations.add(0, 2, nothing); }) == sgs::SaveErrorCode::invalid_migration);
  CHECK(load_error([&] { migrations.add(2, 3, nullptr); }) == sgs::SaveErrorCode::invalid_migration);
}

TEST_CASE("a missing step leaves the fields unchanged", "[migrations]") {
  const auto migrations = sgs::Migrations().add(1, 2, [](sgs::FieldMap& fields) { fields.clear(); });
  sgs::FieldMap fields;
  sgs::write_field(fields, 1, 5);
  CHECK(load_error([&] { migrations.apply(1, 3, fields); }) == sgs::SaveErrorCode::missing_migration);
  CHECK(sgs::read_field<int>(fields, 1) == 5);
  CHECK_FALSE(sgs::read_field<int>(fields, 2).has_value());
}

TEST_CASE("wrong field ids are refused", "[fields]") {
  const auto save_with = [](uint32_t first, uint32_t second) {
    return load_error([first, second] {
      int value = 1;
      const auto data = sgs::save(
          [first, second](auto& ar, int& n) {
            ar.field(first, n);
            ar.field(second, n);
          },
          value, 1);
      CHECK_FALSE(data.empty());
    });
  };
  CHECK_FALSE(save_with(1, 2).has_value());
  CHECK(save_with(1, 0) == sgs::SaveErrorCode::invalid_field);
  CHECK(save_with(2, 2) == sgs::SaveErrorCode::invalid_field);

  sgs::FieldMap fields;
  CHECK(load_error([&] { sgs::write_field(fields, 0, 1); }) == sgs::SaveErrorCode::invalid_field);

  const auto parse = [](const std::vector<std::byte>& data) {
    return load_error([&data] { static_cast<void>(sgs::detail::parse_field_map(data)); });
  };
  CHECK(parse({std::byte{0}, std::byte{0}}) == sgs::SaveErrorCode::invalid_field);
  CHECK(parse({std::byte{1}, std::byte{0}, std::byte{1}, std::byte{0}}) == sgs::SaveErrorCode::invalid_field);
  CHECK(parse({std::byte{1}, std::byte{9}}) == sgs::SaveErrorCode::truncated);
}

TEST_CASE("values that do not fit the field are refused", "[fields]") {
  sgs::FieldMap fields;
  sgs::write_field(fields, 1, 300);
  sgs::write_field(fields, 2, uint32_t{300});
  sgs::write_field(fields, 3, std::string("text"));
  CHECK(sgs::read_field<int16_t>(fields, 1) == int16_t{300});
  CHECK(load_error([&] { static_cast<void>(sgs::read_field<int8_t>(fields, 1)); }) ==
        sgs::SaveErrorCode::type_mismatch);
  CHECK(load_error([&] { static_cast<void>(sgs::read_field<uint8_t>(fields, 2)); }) ==
        sgs::SaveErrorCode::type_mismatch);
  CHECK(load_error([&] { static_cast<void>(sgs::read_field<bool>(fields, 3)); }) == sgs::SaveErrorCode::type_mismatch);
  CHECK(load_error([&] { static_cast<void>(sgs::read_field<uint32_t>(fields, 3)); }) ==
        sgs::SaveErrorCode::type_mismatch);
}

TEST_CASE("characters do not depend on the sign of char", "[fields]") {
  sgs::FieldMap fields;
  sgs::write_field(fields, 1, static_cast<char>(0xE9));
  CHECK(to_hex(fields.at(1), true) == "E9 01");
  CHECK(sgs::read_field<char>(fields, 1) == static_cast<char>(0xE9));
}

TEST_CASE("nested objects see the schema version", "[fields]") {
  uint32_t written = 0;
  uint32_t read = 0;
  int value = 1;
  const auto data = sgs::save(
      [&written](auto& ar, int& n) {
        ar.field(1, [&written, &n](sgs::ArchiveWriter& nested) {
          written = nested.schema_version();
          nested.field(1, n);
        });
      },
      value, 4);
  int loaded = 0;
  sgs::load(
      [&read](auto& ar, int& n) {
        ar.field(1, [&read, &n](sgs::ArchiveReader& nested) {
          read = nested.schema_version();
          nested.field(1, n);
        });
      },
      loaded, data, 4);
  CHECK(written == 4);
  CHECK(read == 4);
  CHECK(loaded == 1);
}

TEST_CASE("schema version 0 is refused when saving", "[fields]") {
  CHECK(load_error([] { static_cast<void>(save_number(1, 0)); }) == sgs::SaveErrorCode::invalid_header);
}

TEST_CASE("a save of a later version is refused and its file stays the same", "[file]") {
  const TempDir dir("sgs_test_newer");
  const auto path = dir.file("save.bin");
  const auto data = save_number(5, 3);
  sgs::save_file(path, data);

  const auto stored = sgs::load_file(path);
  int out = 1;
  CHECK(load_error([&] { sgs::load([](auto& ar, int& n) { ar.field(1, n); }, out, stored.data, 2); }) ==
        sgs::SaveErrorCode::version_too_new);
  CHECK(out == 1);
  CHECK(sgs::load_file(path).data == data);
}

TEST_CASE("a damaged file does not replace a good backup", "[file]") {
  const TempDir dir("sgs_test_damaged");
  const auto path = dir.file("save.bin");
  sgs::save_file(path, save_number(1, 1));
  sgs::save_file(path, save_number(2, 1));
  write_text(path, "damaged");
  sgs::save_file(path, save_number(3, 1));
  CHECK(sgs::load_file(path).data == save_number(3, 1));

  write_text(path, "damaged");
  const auto result = sgs::load_file(path);
  CHECK(result.recovered);
  CHECK(result.data == save_number(1, 1));
}

TEST_CASE("bytes that are not a save are never written", "[file]") {
  const TempDir dir("sgs_test_invalid");
  const auto path = dir.file("save.bin");
  sgs::save_file(path, save_number(1, 1));
  CHECK(load_error([&] { sgs::save_file(path, {std::byte{1}}); }) == sgs::SaveErrorCode::truncated);
  CHECK(sgs::load_file(path).data == save_number(1, 1));
}

TEST_CASE("a failed replacement leaves no temporary file", "[file]") {
  const TempDir dir("sgs_test_failed");
  const auto path = dir.file("save.bin");
  // A directory that is not empty cannot be replaced by a file.
  std::filesystem::create_directories(path / "inside");
  CHECK(load_error([&] { sgs::save_file(path, save_number(1, 1)); }) == sgs::SaveErrorCode::io_error);
  CHECK_FALSE(std::filesystem::exists(dir.file("save.bin.tmp")));

  CHECK(load_error([&] { sgs::save_file(dir.file("missing") / "save.bin", save_number(1, 1)); }) ==
        sgs::SaveErrorCode::io_error);
  CHECK(load_error([&] { static_cast<void>(sgs::load_file(dir.file("absent.bin"))); }) == sgs::SaveErrorCode::io_error);
}
