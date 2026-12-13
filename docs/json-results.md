# JSON Lines result contract — v1

Status: implemented. Enable `--json` on a search command. Default human-readable output
is unchanged. This is a CLI interchange format, not a decompiler interface or a claim
that a match establishes a field, function, or file encoding.

Every line is one ASCII JSON object with `schema: "grepmorph.results.v1"`. Matches are
followed by exactly one summary on a normally completed invocation. Diagnostics remain
on stderr. Argument-validation failures may produce no JSON at all. Help/version output
remains ordinary text.

## Match records

| Field | Meaning |
| --- | --- |
| `type` | `"match"`. |
| `path_display` | Byte-oriented display of the input path. Bytes >= 0x7f become U+00xx escapes; this is not Unicode path decoding. |
| `path_hex` | Authoritative, lossless lowercase hex of the path bytes, without a terminator. |
| `view` | `"file"` for ordinary searches, or `"base64"` or `"base64url"` for decoded views. |
| `morph` | Concrete query representation, such as `raw`, `utf16-le` or `uint16-be`. |
| `source_offset` | Absolute input-file byte offset as `0x` plus 16 lowercase hex digits. |
| `source_length` | Covering span length in the input file, as a decimal string. |
| `match_length` | Matched pattern length in the searched view, as a decimal string. |
| `region_offset` | Base64 only: absolute file offset of the complete validated token. |
| `region_length` | Base64 only: encoded token length, including padding, as a decimal string. |
| `decoded_offset` | Base64 only: byte offset within that token's decoded bytes, as fixed-width hex. |

Sizes/counts/offsets are strings to avoid accidental loss in consumers that represent
JSON numbers as IEEE-754 doubles. `exit_code` is a small JSON number. Consumers must not
convert file positions through floating-point values.

Paths are the producer's narrow path representation: filesystem bytes on POSIX, the
existing system-code-page paths on Windows. `path_hex` preserves those bytes; it does not
make the Windows entry point Unicode-native. In Python, `bytes.fromhex(record["path_hex"])`
recovers the bytes. Any subsequent path decoding must use the producer's platform rules.

### File view

`source_offset` is the actual byte-match start, and `source_length == match_length`.
Decoded-only fields are absent.

### Base64 view

The encoded source span covers whole four-character quanta. It can include bytes before
or after the matching decoded bytes, and final `=` padding. It is **not** a literal query
match in the encoded file. Given decoded start `d`, pattern length `n`, and token start `r`:

```text
source_offset = r + 4 * floor(d / 3)
source_length = 4 * (floor((d + n - 1) / 3) - floor(d / 3) + 1)
```

For unpadded URL tokens, clip the final quantum to the actual token end.\n
All offsets are bytes, not characters or virtual addresses. A reverse-engineering adapter
must map file positions through executable sections before using decompiler addresses.
Base64 data is not automatically executable code.

Example, using the supplied fixture:

```sh
./build/grepmorph --json --decode base64 abc tests/fixtures/base64-mixed.bin
```

The match has `view=base64`, `morph=raw`, `source_offset=0x0000000000000001`,
`source_length="8"`, `match_length="3"`, `region_offset=0x0000000000000001`,
`region_length="24"`, and `decoded_offset=0x0000000000000002`.

## Summary and completeness

```json
{"schema":"grepmorph.results.v1","type":"summary","matches":"1","complete":true,"exit_code":0}
```

`matches` counts emitted match records across input files. `complete` means the selected
search scope completed without an observed input/search error. It does **not** certify
exhaustive interpretation of every possible encoding, a filesystem snapshot, or source
reconstruction. Invalid Base64 tokens and discovered symlinks are excluded by the documented
scope, not counted as I/O errors.

Input/search failures produce `complete=false` and `exit_code=2`, even when earlier matches
exist. A no-match completed search has `matches="0"`, `complete=true`, `exit_code=1`.
A final summary itself may fail to reach the consumer if output fails.

An automated consumer must require **both** a final summary and process exit status 0 or 1
before treating a scan as complete. Missing/truncated JSON, exit 2, a signal, or a timeout
means incomplete results. Do not infer completion from the presence of match records.

The format intentionally contains observed offsets and representations, not AI confidence
scores or generated explanations. Preserve file identity/digests outside the scanner when
building a reconstruction workflow; paths and offsets alone do not identify immutable input.

With positive `--max-gap`, `max_gap` gives the bound and lengths cover the observed
span, including intervening bytes. `--limit` stops immediately on reaching the cap,
even if the last result happened to be the final possible match. The summary then
includes `limited=true` and `complete=false`. Status 0 still indicates a match.
**Always check `complete` in addition to process status.**
