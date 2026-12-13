# Following an x86 PE32 reference

The companion uses [Ghidra headless](https://github.com/NationalSecurityAgency/ghidra/blob/master/Ghidra/RuntimeScripts/support/analyzeHeadlessREADME.md)
on a POSIX host. Install the official Ghidra distribution and its required JDK separately.
Use Python 3.9 or newer. Point `GH` at the trusted launcher in that installation.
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

The driver checks the SHA-256 of the private copy against the imported programme.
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
