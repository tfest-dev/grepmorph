# Following an x86 PE32 reference

The companion uses [Ghidra headless](https://github.com/NationalSecurityAgency/ghidra/blob/master/Ghidra/RuntimeScripts/support/analyzeHeadlessREADME.md)
on a POSIX host. Install the official Ghidra distribution and its required JDK separately.
Use Python 3.9 or newer. Point `GH` at the trusted launcher in that installation.
Ghidra is installed separately under its [own licensing terms](https://github.com/NationalSecurityAgency/ghidra/blob/master/LICENSE).
No Ghidra libraries are bundled with grepmorph.

Tested locally on Linux with Ghidra 12.1.4 and Temurin 25.0.4.1.

```sh
GH=/path/to/ghidra/support/analyzeHeadless
export PATH="$PWD/build:$PATH"
trace/grepmorph-trace --backend "$GH" --value 'Sample lamp lit' sample.exe
trace/grepmorph-trace --backend "$GH" --file-offset 0x600 sample.exe
```

Choose one coordinate, decimal or 0x hex. `--value` searches the private copy using
one `--morph` (default raw). Select `--match N` when the value occurs more than once.
For over 32 hits select a specific file offset from a separate search. Check the
file identity. `--file-offset` means an actual file byte. Decoded offsets cannot be
used as executable addresses. `--rva` is relative to the preferred image base.
`--va` is a static address. `--runtime ADDRESS --load-base BASE` subtracts the actual
module load base before mapping the RVA. `--log FILE --line N` echoes a local clue.

The script uses Ghidra's mapped file bytes and reference database. Direct references
target the selected byte. Containing-object references target the start of a recognised
data item. A reference without an instruction may be metadata. Function boundaries and
names are backend findings. Missing references do not establish absence. The report
shows one hop, up to four functions, 32 incoming references per lookup, 2048
instructions examined per function, 24 displayed and at most 256 lines of evidence.
Indirect calls remain unresolved.

The driver checks the SHA-256 of the private copy against the imported executable.
It uses a temporary project, a 512 MiB input cap, a 30-second search timeout and a
120-second headless timeout (`--timeout 1..600`). The executable is never launched.
A private workspace is not a security sandbox. Use a patched backend in an isolated
environment for untrusted files. No downloads, AI service or PDB retrieval are required.

**Backend advisory.** The installed 12.1.4 was used only for controlled test
images. Ghidra lists fixes in 12.2 for
[temporary-directory handling](https://github.com/NationalSecurityAgency/ghidra/security/advisories/GHSA-jv87-2gr3-mf6x)
and [load-spec discovery](https://github.com/NationalSecurityAgency/ghidra/security/advisories/GHSA-9hvr-c5qj-r569).
Use a maintained patched version for real inputs and check the
[upstream advisories](https://github.com/NationalSecurityAgency/ghidra/security/advisories).

## Try the lantern example

Use this repository's small Windows executable on Linux. You need Clang with
the i686 Windows target, lld-link and GNU objdump on PATH. No Windows SDK is
needed. Build the core in `build` and set `GH` and PATH as shown above.

```sh
examples/build.sh
image=build/lantern/lantern.exe
clue=$(sed -n '2p' examples/lantern.log)
grepmorph --auto --context 8 "$clue" "$image"
trace/grepmorph-trace --backend "$GH" --value "$clue" --log examples/lantern.log --line 2 "$image"
```

The second log line is “Lantern colour unavailable”. The ASCII bytes match
both UTF-8 and Windows-1252 at the same place. With Clang and LLD 23 the
message starts at file offset 0x600 in .rdata. Adding its RVA 0x2000 to the
preferred base 0x400000 gives static address 0x402000.

Compare the trace to `examples/lantern.c`, `build/lantern/lantern.map` and
`objdump -h -d "$image"`. Ghidra sees only the executable, without the map or
debug symbols. Look for these addresses even when the names look different.

| Observation | Meaning in this fixture |
| --- | --- |
| 0x401026 inside 0x401020 | report_colour references the message |
| Call at 0x401053 | start calls report_colour |
| Call at 0x40102c | report_colour calls note at 0x401000 |
| Call at 0x401040 | Indirect through optional_hook, target unresolved |

Try `--file-offset 0x608` instead of `--value` to select the word “colour”.
On the tested build the instruction points to the containing string at 0x402000.
There is no direct reference to 0x402008.

The report includes the instructions around the reference. A PE header can also
reference the start of a section. That finding has no calling instruction.
The value 12000 occurs independently as a sample count. The bytes alone
would not tell you its purpose.

For a module actually loaded at 0x650000, the same instruction would appear
at runtime as 0x651026. The load base must come from the same run as the log.

```sh
trace/grepmorph-trace --backend "$GH" --runtime 0x651026 --load-base 0x650000 "$image"
python3 tests/workflow.py --backend "$GH" --grepmorph build/grepmorph
```

The last command rebuilds the fixture twice, reads the independent map and
disassembly, checks the traces and exercises absent, duplicate, unreferenced,
unmapped and invalid inputs. Toolchain changes may move addresses. The test
derives them from your build. Neither command runs the PE.

## From a signature to a reference

Use the same build and `GH` setup as above. This time take both clues from
[lantern.log](../examples/lantern.log). The number is independent of the
message. The [example rule](../examples/lantern.gm) contains the ASCII bytes
of the second line without its newline.

```sh
examples/build.sh
image=build/lantern/lantern.exe
gm=./build/grepmorph
"$gm" --convert --morph uint16-le 12000
"$gm" --hex 'e0 2e' --context 4 "$image"
"$gm" --signatures data/signatures.gm "$image"
"$gm" --signatures examples/lantern.gm --context 4 "$image"
```

On the Clang 23 build the count is at file offset 0x642, MZ is at zero
and the message is at 0x600. Use the actual message offset from your
scan in the following commands. Check that the input is the same build.
A file coordinate can be passed directly to the companion, which handles
mapping it to a static address.

```sh
offset=0x600
"$gm" --inspect --offset "$offset" --length 26 "$image"
trace/grepmorph-trace --backend "$GH" --file-offset "$offset" "$image"
```

The reference at 0x401026 points to the message at 0x402000. Compare it
with the linker map as above. In the optional workflow test, Python checks
a complete JSON result, passes its file offset to the companion and verifies
the reference independently of symbol names. A transformed match has the
same file offset but Ghidra sees the original stored bytes.
