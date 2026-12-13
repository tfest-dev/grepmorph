# Licensing and provenance

Copyright (c) 2026 Thomas Festorazzi. Grepmorph, including its own rules and
examples, is distributed under the [GNU General Public License](../LICENSE)
version 3 or, at your option, any later version (GPL-3.0-or-later). It comes
without warranty. The [original MIT notice](../LICENSE-MIT) remains with the
pre-existing code through commit `32a9570`. Previous MIT releases retain their
terms. Include both notices when redistributing this tree.

## Reference utilities

Luigi Auriemma's mygrep inspired the original search. Bynaryo, FindXOR and
Signsrch informed the feature choices. Grepmorph's implementations are
independent. No legacy sources, binaries or signature entries were imported.

* Bynaryo 0.1 and its display header specify GPL-2.0-or-later.
* FindXOR's display header specifies GPL-2.0-or-later. Its main file credits
  Luigi without a separate licence grant.
* Signsrch 0.2.4's main file and several helpers specify GPL-2.0-or-later.
  This also applies to Oleh Yuschuk's separately credited disassembler files.
  The search code in hal_search.c credits Andrew and work by David Musser
  and Nishanov. It, pe_nonwin.h and utils.c lack a clear file-level grant.
* The 23 July 2016 signsrch.sig credits research and contributions from
  others, without clear redistribution terms for the collection. A general
  statement about the author's website cannot settle those contributions.
  Its TITLE, TYPE and DATA directives can generate byte-order variants and
  CRC tables and express proximity searches. Grepmorph uses explicit bytes
  and its own rule format with per-entry provenance.

The [FSF compatibility guide](https://www.gnu.org/licenses/quick-guide-gplv3.pdf#page=4)
covers the permissive MIT (Expat) terms and the later-version option.
GPL-2.0-or-later permits choosing v3. GPL-2.0-only would require separate
permission to combine with v3. No reliance is placed on ambiguous grants.

[Ghidra](https://github.com/NationalSecurityAgency/ghidra/blob/master/LICENSE)
remains a separately installed optional tool with its own terms.
