# JSON Lines result contract — v1

Enable `--json` on a search command. The compact format remains the default.

Every line is one ASCII JSON object with `schema: "grepmorph.results.v1"`. Matches are
followed by exactly one summary on a normally completed invocation. Diagnostics remain
on stderr. Argument-validation failures may produce no JSON at all. Help/version output
remains ordinary text.

## Match records

| Field | Meaning |
| --- | --- |
| `type` | `"match"`. |
| `path_display` | Byte-oriented display of the input path. Each byte from 0x7f upwards becomes a U+00xx escape. |
| `path_hex` | Authoritative, lossless lowercase hex of the path bytes, without a terminator. |
| `view` | `"file"` for ordinary searches, `"xor"`, `"add"` or `"sub"` for byte operations, or `"base64"` or `"base64url"` for decoded views. |
| `morph` | Concrete query representation, such as `raw`, `utf16-le` or `uint16-be`. |
| `source_offset` | Absolute input-file byte offset as `0x` plus 16 lowercase hex digits. |
| `source_length` | Covering span length in the input file, as a decimal string. |
| `match_length` | Matched pattern length in the searched view, as a decimal string. |
| `region_offset` | Base64 and Base64url absolute file offset of the complete validated token. |
| `region_length` | Base64 and Base64url encoded token length, including padding, as a decimal string. |
| `decoded_offset` | Base64 and Base64url byte offset within that token's decoded bytes, as fixed-width hex. |

Sizes/counts/offsets are strings to avoid accidental loss in consumers that represent
JSON numbers as IEEE-754 doubles. `exit_code` is a small JSON number. Consumers must not
convert file positions through floating-point values.

Paths are the producer's narrow path representation: filesystem bytes on POSIX, the
existing system-code-page paths on Windows. `path_hex` preserves those bytes. The Windows
entry point still uses narrow strings. In Python, `bytes.fromhex(record["path_hex"])`
recovers the bytes. Any subsequent path decoding must use the producer's platform rules.

### File view

`source_offset` is the actual byte-match start, and `source_length == match_length`.
Decoded-only fields are absent.

### Single-byte views

For `xor`, `add` and `sub`, `value` is the operand as a JSON integer from 0 to
255. `match_hex` contains the complete transformed span as lowercase hex,
including intervening bytes for sparse matches. File and view coordinates
are identical. The summary follows the ordinary search contract.

### Signature matches

A `--signatures` match adds the strings `signature` (unique rule name),
`category` (`format`, `algorithm` or `data`), `provenance` (rule author's
description of its source) and `match_hex` (complete matched bytes in
lowercase hex). The morph is `raw`. An explicit byte operation sets the
view and operand as above. Otherwise the view is `file`. In either case
`source_offset` identifies a byte in the original file. Results reflect
byte matches only. The ordinary search summary applies.

### Base64 view

The encoded source span covers whole four-character quanta. It can include bytes before
or after the matching decoded bytes, and final `=` padding. It is **not** a literal query
match in the encoded file. Given decoded start `d`, pattern length `n`, and token start `r`:

```text
source_offset = r + 4 * floor(d / 3)
source_length = 4 * (floor((d + n - 1) / 3) - floor(d / 3) + 1)
```

For unpadded URL tokens, clip the final quantum to the actual token end.

Every offset is measured in bytes. A reverse-engineering adapter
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
search scope finished without a limit or observed error. It cannot establish
file stability. Invalid Base64 tokens and discovered symlinks are outside the
search scope.

Input/search failures produce `complete=false` and `exit_code=2`, even when earlier matches
exist. A no-match completed search has `matches="0"`, `complete=true`, `exit_code=1`.
A final summary itself may fail to reach the consumer if output fails.

Require a final summary with `complete=true` and process exit status 0 or 1.
Missing or truncated JSON, exit 2, a signal or a timeout means incomplete results.
Keep a separate digest when file identity matters.

With positive `--max-gap`, `max_gap` gives the bound and lengths cover the observed
span, including intervening bytes. `--limit` stops immediately on reaching the cap,
even if the last result happened to be the final possible match. The summary then
includes `limited=true` and `complete=false`. Status 0 still indicates a match.

## Conversion records

`--convert --json` emits one `grepmorph.convert.v1` object per selected
morph, in search order, without a search summary. Each has `morph`, contiguous
lowercase `hex`, a `decimal` array of byte values and a contiguous `binary`
string. A single byte adds `byte`. Two, four or eight bytes add `le` and
`be`. Those objects have decimal strings `signed` and `unsigned`, plus
`float` as a string for finite four- or eight-byte interpretations.
Check the exit status before using the output.
