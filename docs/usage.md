# Search reference

By default the query is literal bytes. Use `--` before a negative or dash-leading query.
`--hex` accepts pairs of hex digits with optional ASCII whitespace. `--escaped` accepts
literal bytes plus `\\`, `\0`, `\t`, `\n`, `\r` and `\xHH` (exactly two hex digits).
Both byte input modes support raw and hex storage forms. Quote escapes for your shell.

Repeat **--morph NAME** for a union. Every requested conversion must succeed.

* **raw** matches bytes. **utf8**, **utf16-le**, **utf16-be**, **utf32-le**, **utf32-be**
  and **windows-1252** take valid UTF-8. Windows-1252 rejects unrepresentable scalars.
  No BOM, terminator, normalisation, case folding or alignment is assumed.
  **--text** selects UTF-8 and both UTF-16 orders.
* **hex-text**, **hex-space**, **hex-colon**, **hex-dash** and **hex-escaped** match
  literal forms such as `fa0b`, `fa 0b`, `fa:0b`, `fa-0b`, `\xfa\x0b` respectively.
  Only A–F ignore case. Each separator is exactly one character.
* **uint8**, **int8**, **uint** or **int** followed by **16**, **32** or **64** and
  **-le** or **-be** (e.g. **int16-be**) take decimal or 0x-prefixed hexadecimal.
  Leading zeros remain decimal. Only signed types allow a leading minus. Signed storage
  uses two's complement. No plus, whitespace, separators or truncation.
* **float32-le**, **float32-be**, **float64-le**, **float64-be** take finite decimal
  literals with optional sign, point and e/E exponent. C-locale strtof/strtod round
  directly to each width. Range errors (including reported underflow) are rejected.
  Matching compares exact IEEE 754 bits, including the sign of zero. Builds assume
  binary32/64 with the same byte order as the corresponding integers.

**--decode base64** or **--decode base64url** searches the decoded view alone.
Tokens are maximal runs of ASCII alphanumerics and the characters + / - _ =.
Only the selected alphabet is allowed, with zero unused bits and canonical terminal
padding. URL tokens may also omit padding. Whitespace separates tokens. No nesting.

## Presets and limits

`--auto` selects UTF-8, both UTF-16 and UTF-32 orders, Windows-1252 when
representable and hex forms. It searches the file, then both Base64 alphabets.
Shared canonical tokens are searched once as standard Base64. Equivalent byte
patterns with different labels remain distinct observations.

`--number` selects fitting unsigned widths for non-negative integers, signed widths
for minus-prefixed integers, and fitting float formats for decimal point or exponent
input. Both byte orders are used. Presets print selected morphs to stderr.

`--max-gap N` allows up to N intervening bytes between each pair of raw query bytes.
Zero uses the exact engine. Positive gaps are limited to 256 and 128 query bytes
and use a backwards dynamic programme over overlapping chunks. Each start gets one
span ending at the earliest viable completion. `--limit N` stops globally at N hits.

## Reading findings

`--readable` or `--context N` shows the original query and marks each span in
brackets. Context defaults to 16 bytes per side, up to 256. Dots stand for
non-printable or non-ASCII bytes. Spans longer than 128 bytes show a prefix and
ellipsis. The full span length remains visible. Decoded offsets start at the
beginning of the token. The encoded view covers contributing groups.

Context comes from the same open file. A mismatch against the observed bytes,
a failed reread or a detected size or modification time change makes the search
incomplete. Metadata can miss changes, particularly on coarse clocks. Use a
stable copy for repeatable evidence. This is a live read without snapshot isolation.

## Inspecting a file

`--inspect [--offset N] [--length N] [--limit N] FILE` reads a selected region
(default first 4096 bytes, maximum 65536), with a 256-byte dump. Numbers accept
decimal and 0x hex. Only an explicit offset requests numeric interpretations.
Signatures at file start are evidence of particular bytes, without full validation.

Candidate strings need four characters. UTF-16 runs need two printable ASCII
characters to reduce noise. Non-ASCII scalars are escaped. Base64 candidates need
eight token bytes, known boundaries and valid padding bits. Preview lengths are
64 characters or 48 decoded bytes. Each kind shows up to eight candidates by
default (adjustable to 32). Candidates can be coincidences.
