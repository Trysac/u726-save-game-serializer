# Security

## Integrity

The format's integrity check is CRC-32 over the header and the payload. The parser also validates the 16-byte header (magic `SAVE`, format version `1`, non-zero schema version, and length matching the available bytes) and rejects truncated reads and invalid varints. `save_file` writes a temporary file and keeps the previous file as `.bak` when it is a valid save; `load_file` validates the main file and falls back to `.bak` with `LoadResult::recovered == true` when the main file raises `SaveError`. If the backup also fails, the main error is rethrown.

Defended: accidental corruption of the payload or header, truncation, impossible declared lengths before payload use, varint overflow, and replacement with a temporary file plus one backup file.

Not defended: intentional modification. Anyone who can edit a save file can change the payload and recompute the CRC-32. There is no signature, MAC, encryption or obfuscation. `save_file` does not call `fsync`; a power loss after a rename is not guaranteed to leave the data durable by this code alone. The `.bak` file can be overwritten or removed by other processes or by the next `save_file` call. The library has no compression and no cloud or network I/O.

## Threats out of scope

- **Cheating**: The checksum does not prevent a user from modifying the save file and recomputing the CRC. This library does not protect against malicious tampering.
- **Encryption**: The format is plaintext; do not store sensitive data without additional encryption.
- **Compression**: Not included.
- **Cloud storage**: File I/O is local only; synchronisation is the caller's responsibility.

## Recommendations

- If the game needs anti-cheat, use digital signatures or server-side validation outside this library.
- For sensitive data, encrypt the serialized bytes before writing them.
