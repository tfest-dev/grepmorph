# Signature scans

```sh
./build/grepmorph --signatures data/signatures.gm --context 8 client.exe
./build/grepmorph --signatures data/signatures.gm -r --json --limit 20 samples/
./build/grepmorph --signatures examples/lantern.gm examples/lantern.log
```

Pass the database explicitly. The [starter file](../data/signatures.gm) is
also installed at `share/grepmorph/signatures.gm` under the install prefix.
There is no automatic lookup or download. A malformed database fails before
any target scan. Keep a copy of the rules alongside your findings.

The existing streaming matcher checks all rules in one pass per file. It
reports every eligible occurrence, including overlaps, in file offset order
and then rule order. Readable context rereads the neighbourhood of a hit.
An offset or alignment rejection doesn't consume `--limit`. A single
[`--transform`](usage.md#single-byte-views) is optional. Query options,
Base64 and sparse matching are excluded. Use [JSON Lines](json-results.md)
for scripts. Compact output also includes the bytes and provenance.

## Writing rules

Use printable ASCII, LF or CRLF and up to 1024 characters per line. Empty
lines and lines starting with `#` are ignored. Each rule has six fields
separated by literal pipes. Fields are case-sensitive without quoting,
escaping or automatic trimming. The file can contain 1 to 128 rules and
at most 128 KiB in total.

```text
# name|category|offset|alignment|hex|provenance
badge|data|*|2|41 42 00|Example AB followed by a zero byte
```

| Field | Meaning |
| --- | --- |
| name | Unique identifier of 1 to 64 letters, digits, dots, underscores or hyphens |
| category | `format` for a file marker, `algorithm` for a fingerprint or `data` for a custom clue |
| offset | Absolute unsigned 64-bit byte offset or `*` for anywhere |
| alignment | Power of two from 1 to 4096. The start offset must be a multiple of it |
| hex | Exact sequence of 1 to 128 bytes, whole hex pairs after ignoring spaces |
| provenance | Nonblank description of where the bytes came from, without a pipe |

Offsets and alignments accept decimal or 0x hex. Example rule `badge`
matches at 0 or 2 but skips 1. Use `--convert` to check the bytes for a
new rule. Write a separate rule per byte order. The format has no embedded
code, implicit conversions or Signsrch directives.

## Checking the supplied rules

* PNG, ELF and MZ use the same prefixes already recognised by
  [inspection](../src/inspect.c). MZ alone does not establish a PE image.
  The gzip and XZ prefixes were taken from Python's gzip and lzma outputs.
  These five rules are anchored at zero. The ZIP local header marker from
  Python's zipfile can occur more than once and is allowed anywhere.
* CRC32-le and CRC32-be cover the first four 32-bit words of a reflected
  CRC-32 table. For each byte i from 0 to 3, compute
  `zlib.crc32(bytes([i]), 0xffffffff) ^ 0xffffffff`. The tests independently
  apply the bit recurrence from [RFC 1952](https://www.rfc-editor.org/rfc/rfc1952.html#section-8).
* SHA224-256-le and SHA224-256-be use the first four shared round constants
  in [FIPS 180-4, section 4.2.2](https://nvlpubs.nist.gov/nistpubs/FIPS/NIST.FIPS.180-4.pdf).
  Take the first 32 fractional bits of the cube roots of 2, 3, 5 and 7.
  The rules were generated with decimal arithmetic. Tests use integer cube roots.

Run `ctest --test-dir build -R 'acceptance_(database|signatures)' --output-on-failure`
with Python enabled. Both algorithm families are tested across read boundaries
in each byte order. A table prefix could be unused or shared, and different
implementations may omit the table. A hit establishes only the observed bytes.
The [Lantern example](trace.md#from-a-signature-to-a-reference) uses a separate
data rule derived from a local log.
