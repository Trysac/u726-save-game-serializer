# Testing

## Running

```sh
cmake -P scripts/check.cmake -- tests  # tests with coverage
cmake -P scripts/check.cmake           # every gate
```

## Policy

The tests are Catch2 v3 `TEST_CASE`s in `tests/`. They use the public API and `detail::BinaryWriter`/`detail::BinaryReader` for encoding checks, assert thrown `SaveError` codes with `CHECK_THROWS_MATCHES` or `CHECK_THROWS_AS`, and use fixed random seeds. They perform no network access and have no wall-clock dependence.

## Tiers

The cases that prove the specification are tagged `[acceptance]`; the others are tagged by area (`[fields]`, `[migrations]`, `[file]`, `[readme]`). `round_trip property test` is also tagged `[property]`. The conformance suite was not run for this repository.

## Layout

- `tests/save_game_serializer_test.cpp`: format, fields, migrations, damage and files.
- `tests/readme_example_test.cpp`: the examples of the README.

The property test saves and loads 1,000 generated `Player` values using `std::mt19937` seeded from `{20260101U, 37U, 91U}`. `tests/fixtures/golden_save.txt` holds the expected hexadecimal bytes for the golden-file check; the test opens it as `tests/fixtures/golden_save.txt` relative to the repository root.
