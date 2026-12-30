# Architecture

## Overview

The library serializes C++ objects to a versioned binary save format. A user description lists fields with numeric ids and is used by `ArchiveWriter` for writing and by `ArchiveReader` for reading. `save` and `load` are the public entry points; `SaveError` reports failures with a machine-readable code.

## Binary format

A save has a 16-byte header followed by a payload length of `length - 4` bytes and a 4-byte CRC-32:

- bytes 0..3: ASCII magic `SAVE`;
- bytes 4..7: unsigned 32-bit little-endian format version (must be `1`);
- bytes 8..11: unsigned 32-bit little-endian schema version (must be non-zero);
- bytes 12..15: unsigned 32-bit little-endian `length`, the size of payload plus CRC (must be at least 4 and exactly match the bytes after the header);
- next `length - 4` bytes: payload;
- last 4 bytes: CRC-32 of the header and the payload, little-endian. It is checked before the schema version is compared, so a damaged version is reported as damage.

Integers in the binary writer use LEB128 varints; signed values are zigzag-encoded before writing. Floats and doubles are written as their little-endian bit patterns. The reader rejects reads past the end and varints longer than 64 bits or overflowing 64 bits. A field id must be between 1 and 2^32 - 1 and appear once per object, both when writing and when reading. A field must be used up by the type that reads it, integers must fit that type, and flags must be 0 or 1.

## Serialization mechanism

`detail::BinaryWriter` and `detail::BinaryReader` implement the primitive encodings. `ArchiveWriter` writes fields through a `BinaryWriter` and a schema version; `ArchiveReader` reads fields from a `FieldMap` and a schema version. A `FieldMap` maps field ids to raw byte vectors. The payload is parsed into a `FieldMap` by `parse_field_map` before fields are read. A description that does not ask for a stored id ignores it; a description that asks for an id absent from the map does not overwrite the target. Supported user values include `std::string`, `std::vector`, `std::map`, `std::optional`, `std::variant`, enumerations and nested types that expose `serialize(Archive&)`.

## Schema evolution

`parse_save` reads the stored schema version, rejects version `0`, and rejects a stored version greater than the supplied target with `version_too_new`. `Migrations::add(from, to, function)` registers one transformation of a `FieldMap`; a repeated pair, a target that is not later than the start, or an empty function throws `invalid_migration`. `read_field` and `write_field` convert the stored bytes of a field to and from C++ values; a nested object is read as another `FieldMap`. `Migrations::apply(from, to, fields)` finds the shortest path over the registered pairs and applies each step on it from `from` to `to`; if no path exists it throws `missing_migration` before changing any field. Applying from a version to itself does nothing.

## File safety

`save_file(path, data)` checks that `data` is a valid save, writes `path + ".tmp"`, renames a valid existing `path` over `path + ".bak"`, and renames the temporary file to `path`. A damaged existing file is not kept, so the last good backup survives. If a rename fails, the previous file is put back, the temporary file is removed and `io_error` is thrown. `load_file(path)` reads and validates `path`; if that throws `SaveError`, it tries `path + ".bak"`. A valid backup is returned with `LoadResult::recovered == true`; otherwise the error from the main file is rethrown. The code does not call `fsync` or otherwise force data to stable storage.

## Error handling

All described library failures throw `SaveError` carrying a `SaveErrorCode`. The codes used by the implementation are `truncated`, `invalid_header`, `unsupported_format_version`, `version_too_new`, `checksum_mismatch`, `invalid_varint`, `invalid_migration`, `missing_migration`, `invalid_field`, `type_mismatch` and `io_error`.

## Design decisions

- A `FieldMap` of raw field bytes separates binary decoding from user descriptions and lets migrations operate on fields.
- CRC-32 is used for accidental-corruption detection; it is not a signature.
- The format accepts only format version `1`.
