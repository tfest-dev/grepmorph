# grepmorph

I started grepmorph while investigating old game binaries for an old MMO
restoration project. I'd have a message in a log, or a number that kept turning
up, and no idea how it was stored in the file.

I wanted to type in the thing I knew and let a small tool try the obvious
conversions for me. That's what grepmorph does. You can also look around a file
without a query, then follow a promising result into a function with Ghidra.

## Build it

You need CMake 3.20 or newer and a C17 compiler. The search and inspection
commands have no Python, Java or Ghidra dependency. If Python 3.9+ is present
at configure time, CTest includes additional command-line tests.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DGREPMORPH_WARNINGS_AS_ERRORS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Run `./build/grepmorph` directly. With Visual Studio, look for
`build\Release\grepmorph.exe`. To install the command and starter rules
on a Unix-like system, use `cmake --install build --prefix "$HOME/.local"`.

## Start with what you know

```sh
./build/grepmorph --auto --context 32 "connection failed" client.exe
./build/grepmorph --auto -r --limit 20 "character_name" data/
./build/grepmorph --number 12000 client.exe
./build/grepmorph --inspect client.exe
./build/grepmorph --inspect --offset 0x1230 --length 256 client.exe
```

`--auto` tries several kinds of text and hexadecimal storage. It also looks
inside Base64 tokens. `--number` tries the widths and byte orders that fit.
If you know exactly what you want, try `--morph uint16-le` or `--hex 'e0 2e'`.
With no options the search is a literal, case-sensitive byte search.

If you're just looking around, `--inspect` shows a slice of the file, possible
strings and encoded data. Give it an offset to see what the bytes there would
mean as different kinds of numbers.

Sometimes I just want to see what a number looks like on disk. These two
commands show the same bytes, `e0 2e`. Neither needs a file.

```sh
./build/grepmorph --convert --morph uint16-le 12000
./build/grepmorph --convert --binary '11100000 00101110'
```

If the first few bytes look scrambled, I like to compare a handful of
possibilities. Here I can try four values, then look for a word in one view.
The file stays as it was.

```sh
./build/grepmorph --inspect --candidates xor --first 0x28 --limit 4 sample.bin
./build/grepmorph --transform xor:0x2a --context 8 Lantern sample.bin
```

When I have no clue to search for, I can give grepmorph a small list of
[known patterns](docs/signatures.md). A hit tells me where to look. A few
matching constants alone can't tell me whether a program uses an algorithm.

```sh
./build/grepmorph --signatures data/signatures.gm --context 8 client.exe
```

## Try it on a file in this repository

```sh
./build/grepmorph --context 6 --decode base64 abc tests/fixtures/base64-mixed.bin
```

```text
File  tests/fixtures/base64-mixed.bin at 0x0000000000000001 (8 bytes)
Query  abc
Representation  raw in base64 at decoded offset 0x2 (token at 0x1)
Encoded  ![eHhhYmN8]YQDpAD
Decoded  xx[abc]|a...=
Decoded bytes  61 62 63
```

The brackets show the bytes that matter. Here `abc` starts two bytes into
the decoded data. It crosses two Base64 groups, so eight characters in the
file contribute to the match. Searching for the Base64 spelling of `abc`
on its own would miss it.

I use `--context` when reading results myself. For scripts there's compact
output or [JSON Lines](docs/json-results.md). Check the final `complete` flag
as well as the exit status, especially when using `--limit`.

## Follow a reference

The optional [tracing guide](docs/trace.md#try-the-lantern-example) walks from
a sample log to a small 32-bit x86 Windows executable you can build yourself.
On a POSIX host with Ghidra set up, try this from the checkout.

```sh
examples/build.sh
trace/grepmorph-trace --backend "$GH" --grepmorph ./build/grepmorph \
  --value "Lantern colour unavailable" build/lantern/lantern.exe
```

The companion analyses a temporary copy locally. It shows the mapped address,
referencing instructions, nearby function calls and a short disassembly.
It never runs the executable. Check the guide for setup, backend advisories
and an example with a relocated module. You can also
[follow a signature hit](docs/trace.md#from-a-signature-to-a-reference) in the same example.

## What a hit tells you

Two encodings can give the same bytes. A value might occur by chance.
Even a genuine reference won't tell you why the programmer used it.
Grepmorph doesn't unpack archives, recover source code or promise to find
every call. The [command reference](docs/usage.md) covers the exact conversion
rules, limits and platform caveats.

## Thanks and licence

Luigi Auriemma's [mygrep](https://aluigi.altervista.org/) inspired the idea of
trying several representations in one search. Grepmorph is a fresh implementation.

I also took inspiration from Luigi's Bynaryo, FindXOR and Signsrch. No code,
executables or signature database from those tools are bundled here.

Copyright (c) 2026 Thomas Festorazzi. Grepmorph is free software under the
[GNU GPL version 3](LICENSE) or, at your option, any later version
(`GPL-3.0-or-later`), without warranty. Earlier MIT releases keep their
[original terms](LICENSE-MIT). See [licensing and provenance](docs/licensing.md).
