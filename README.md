# save-game-serializer

[![CI](https://github.com/Trysac/u726-save-game-serializer/actions/workflows/ci.yml/badge.svg)](https://github.com/Trysac/u726-save-game-serializer/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)

Versioned binary format for saved games with field ids, migrations, CRC-32 checksums and safe replacement of the file on disk.

## Features

- One description lists the fields with numeric ids; the same function writes and reads.
- Unknown fields are skipped and missing fields keep their default, so additive changes need no migration.
- `Migrations` changes the stored values from one schema version to the next, nested objects included; a missing step throws `missing_migration`.
- CRC-32 over the header and the payload: a changed byte anywhere in the save throws `SaveError`.
- `save_file` replaces the file through a temporary file and keeps the previous valid save as `.bak`; `load_file` falls back to it and says so in `LoadResult::recovered`.
- Field types: integers, `bool`, `float`, `double`, `std::string`, `std::vector`, `std::map`, `std::optional`, `std::variant`, enumerations and types with a `serialize(archive)` method.
- Integers are varints (zigzag when signed); `float` and `double` keep their exact bits, `NaN` included. A stored value that does not fit the field throws `type_mismatch`.
- `long double` is not supported, and a payload must fit a 32-bit length.

## Installation

This library is not published to a package registry. Install it from the repository:

```sh
git clone https://github.com/Trysac/u726-save-game-serializer.git
cd u726-save-game-serializer
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The library has no dependencies; the build of the repository also needs Catch2 for its tests.

## Usage

```cpp
#include <iostream>
#include <string>

#include "trysac/save_game_serializer/archive.hpp"
#include "trysac/save_game_serializer/file.hpp"
#include "trysac/save_game_serializer/migrations.hpp"

namespace sgs = trysac::save_game_serializer;

struct Player {
  std::string name;
  int level = 1;
};

// The same function writes and reads.
void describe(sgs::Archive auto& archive, Player& player) {
  archive.field(1, player.name);
  archive.field(2, player.level);
}

int main() {
  const auto fields = [](auto& archive, Player& p) { describe(archive, p); };

  Player player{.name = "Alice", .level = 10};
  sgs::save_file("player.sav", sgs::save(fields, player, 1));

  Player loaded;
  const sgs::LoadResult file = sgs::load_file("player.sav");
  sgs::load(fields, loaded, file.data, 1);
  std::cout << loaded.name << " " << loaded.level << "\n";  // Alice 10
}
```

Every failure throws `SaveError`; its `code()` says which one. When a field has the wrong type, `load` may already have
read other fields, so load into a new object and replace the old one afterwards.

### Migrations

```cpp
// Version 1 stored the level as a number in field 2; version 2 stores a rank name in field 3.
const auto migrations = sgs::Migrations().add(1, 2, [](sgs::FieldMap& fields) {
  const int level = sgs::read_field<int>(fields, 2).value_or(1);
  sgs::write_field(fields, 3, std::string(level >= 10 ? "captain" : "recruit"));
  fields.erase(2);
});
sgs::load(fields, player, data, 2, migrations);
```

Steps are chained with further calls to `add`. A nested object is read with `read_field<FieldMap>`, changed and stored
again with `write_field`. Without the `migrations` argument, `load` reads older data as it is.

## How to verify

```sh
cmake -P scripts/configure.cmake  # once, after cloning
cmake -P scripts/check.cmake      # format, lint, tests, docs and security checks
```

The conformance suite was not run for this repository.

## Security

The CRC-32 checksum detects accidental damage. It does not stop a user who edits the file on purpose from changing the data and recomputing the checksum; encryption and anti-tamper measures are not part of this library. See [docs/SECURITY.md](docs/SECURITY.md) for the threat model and limits.

## License

MIT
