# Use an intermediate field map for schema migrations and compatibility

Status: accepted (generated, pending human review)

## Context

The save format must support schema evolution (migrations) and both forward and backward compatibility (unknown fields ignored, missing fields get defaults).

## Decision

Parse the binary payload into a `FieldMap` (id → raw bytes) before applying migrations and constructing the reading archive. This allows migrations to operate on a simple field collection and lets the reader ignore unknown fields and supply defaults for missing ones.

## Consequences

Migrations work on stored bytes; `read_field` and `write_field` decode and encode them, but the migration must know the type each field was saved with. The intermediate representation adds a small overhead but greatly simplifies versioning. It also enables the same `serialize` method to be used for both reading and writing because the reader can look up fields by ID.
