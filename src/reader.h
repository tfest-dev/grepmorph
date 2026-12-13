/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef GREPMORPH_READER_H
#define GREPMORPH_READER_H

#include "file_search.h"

/* Internal pull interface: initialise received/final on every call. A failing
 * read may still supply a valid prefix; the scanner reports that prefix and
 * returns the failure. Returning no bytes without EOF/error is an I/O failure. */
typedef gm_scan_status (*gm_read_fn)(void *context, uint8_t *buffer,
                                   size_t capacity, size_t *received, bool *final);

gm_scan_status gm_search_reader_patterns(
    gm_read_fn read, void *reader_context, const gm_pattern *patterns,
    size_t pattern_count, size_t chunk_size, uint64_t base_offset,
    gm_match_sink sink, void *context, uint64_t *match_count, gm_scan_options *options
);

#endif
