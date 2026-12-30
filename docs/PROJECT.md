# Project record

## Objective

Versioned binary format for saved games with field ids, migrations, checksums and safe replacement of the file on disk.

## Scope

- In scope: a C++20 save-game serializer with field-based descriptions, schema versions, `Migrations` between versions, CRC-32 integrity checking, and file helpers that write through a temporary file and recover from a `.bak` file.
- In scope: the public API `Archive`, `ArchiveWriter`, `ArchiveReader`, `Migrations`, `read_field`, `write_field`, `save`, `load`, `save_file`, `load_file`, `LoadResult` and `SaveError`.
- Out of scope: protection against cheating, encryption, compression and cloud storage.

## Timeline

| Date | Event                                                 |
| ---- | ----------------------------------------------------- |
| 2026 | Repository created from the factory utility template. |

## Effort metrics

Measured values only; a value that has not been measured stays "pending measurement".

| Metric                  | Value               |
| ----------------------- | ------------------- |
| Tokens (input / output) | 4288450 / 205575    |
| Hours (human)           | pending measurement |
| Cost (USD)              | 0.2457              |
