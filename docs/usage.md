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

## Converting a value

`--convert [options] [--] VALUE` takes exactly one nonempty argument. The
default is raw argument bytes. Use the same `--morph`, `--number`, `--auto`
or `--text` selections as a search. Only the query is compiled. No file,
Base64 decoding, traversal, context or search limits are involved.

Besides `--hex` and `--escaped`, conversion accepts `--binary` (0/1 digits,
most significant bit first, ignoring ASCII whitespace, complete bytes only)
and `--decimal` (ASCII whitespace between unsigned decimal bytes, 0 to 255).
Choose one byte input and raw or hex storage. For a single larger decimal
value choose a numeric morph, e.g. `--convert --morph int32-be -- -300`.

Each result shows printable ASCII (dots for other bytes), hex, decimal bytes
and bits. Exactly 1, 2, 4 or 8 bytes also show whole-word interpretations,
including both byte orders where distinct and finite floats for 4 or 8 bytes.
Use `--raw-output` for one exact representation without a newline, e.g.
`grepmorph --convert --raw-output --hex '48 69'` writes Hi. Raw output
can contain control bytes. Use a pipe or a fresh destination for binary data.
Choose raw output or JSON, never both. Exit 0 means success and 2 means error.

## Presets and limits

`--auto` selects UTF-8, both UTF-16 and UTF-32 orders, Windows-1252 when
representable and hex forms. It searches the file, then both Base64 alphabets.
Shared canonical tokens are searched once as standard Base64. Equivalent byte
patterns with different labels remain distinct observations.

`--number` selects fitting unsigned widths for non-negative integers, signed widths
for minus-prefixed integers, and fitting float formats for decimal point or exponent
input. Both byte orders are used. Selected morphs appear on stderr or in the readable summary.

`--max-gap N` allows up to N intervening bytes between each pair of raw query bytes.
Zero uses the exact engine. For positive gaps, N is at most 256 and the query can contain up to 128 bytes.
The matcher works backwards over overlapping chunks. Each start gets one
span ending at the earliest viable completion. `--limit N` stops globally at N hits.

## Reading findings

`--readable` or `--context N` shows the original query and marks each span in
brackets. Context defaults to 16 bytes per side, up to 256. Dots stand for
non-printable or non-ASCII bytes. Spans longer than 128 bytes show a prefix and
ellipsis. Wide text shows printable ASCII units aligned to the match, with
dots for other units. The full span length remains visible. Decoded offsets start at the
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

## Single-byte views

For search or after `--inspect`, use `--transform xor:N`, `add:N` or `sub:N`.
N is one decimal or 0x-prefixed byte (0 to 255). Each source byte is XORed
with N, increased by N or decreased by N, wrapping modulo 256. Offsets and
lengths stay in file coordinates. Only private read buffers change. Use one
operation per invocation. It excludes `--auto`, Base64 decoding and conversion.
Use `--text`, `--number` or individual morphs to search in the selected view.

Readable results show stored and transformed bytes with neighbours in the
selected view. Compact output includes the operation, value, morph, span and
transformed hex. Inspection shows the original and transformed slice and skips
Base64 interpretation in these views.

`--inspect --candidates OP [--first N] [--limit K]` compares K consecutive
values starting at N (defaults 8 and 0). OP is xor, add or sub. K is 1 to 32,
stopping at 255 without wrapping. Use `--offset` and `--length` to choose the
sample (64 bytes by default, maximum 256). Each row starts from the same
source bytes. Values appear in numeric order with no score or inference of
correct decoding. An empty region yields no candidates.

## Searching without a query

`--signatures DATABASE [options] PATH ...` reads [external rules](signatures.md).
Use a single selected view or the original bytes. File handling, ordering,
context, limits and exit codes are the same as for an ordinary search.

## Files, ordering and exit status

Place options before the query. Supply one or more regular files, or add `-r`
for directories. Explicit paths follow links. Recursive discovery includes hidden
entries, skips links and special files, and sorts directory children by path bytes.
There are no ignore rules or duplicate removal. Use trusted directory trees,
as ancestor paths can change during traversal. Windows uses narrow CRT arguments
and paths. Non-ASCII input may depend on the active code page.

Search results include overlapping and unaligned matches. Each file view uses
64 KiB reads plus the longest required overlap. Directory memory grows with the
pending paths. Compact output is `path:0xOFFSET:morph` with span details for
positive gaps and decoded coordinates for Base64. Search exits 0 for findings,
1 for none or 2 for an error, even after earlier hits. A limit stops traversal
and reports incomplete results. Inspection exits 0 on success or 2 on failure.
