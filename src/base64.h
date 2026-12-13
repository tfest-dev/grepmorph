#ifndef GREPMORPH_BASE64_H
#define GREPMORPH_BASE64_H

#include "file_search.h"

typedef struct {
    gm_match decoded;        /* Offset/length in the decoded region, in bytes. */
    uint64_t region_offset;  /* Absolute file offset of the candidate token. */
    uint64_t region_length;  /* Encoded bytes, including any final '=' padding. */
    uint64_t source_offset;  /* First contributing four-character quantum. */
    uint64_t source_length;  /* Covering whole quanta, including final padding. */
} gm_base64_match;

typedef void (*gm_base64_match_sink)(const gm_base64_match *match, void *context);

/* Decode maximal contiguous standard-Base64 tokens, then search decoded bytes
 * using the selected patterns. This is a view, not a generated query morph.
 *
 * Tokens consist of ASCII letters, digits, '+', '/', '='. '-' and '_' also
 * belong to token discovery, but invalidate the token (URL-safe decoding is
 * not supported). All other bytes delimit tokens, including whitespace.
 * Entire tokens must be canonical: complete groups of four, terminal padding
 * only, and zero unused bits. Invalid tokens are skipped in their entirety.
 * No valid substring is salvaged from an invalid token. Empty tokens do not
 * match. A syntactically valid token is not proof of Base64 intent.
 *
 * A seekable binary stream is required. Validation reads the file once; each
 * valid token is reread to decode/search without buffering the token or hits.
 * Memory is O(chunk_size + longest pattern). fgetpos/fsetpos avoid narrowing
 * absolute offsets to long. Matches are ordered by token, decoded offset, then
 * input-pattern order. Source spans cover full encoding quanta, not literal
 * query bytes. base_offset labels the initial stream position without seeking.
 *
 * Concurrently changing files are not snapshots. A changed/invalid reread or
 * I/O failure returns a non-OK status; earlier results may be incomplete.
 * The caller owns the stream and patterns. The sink borrows each match.
 */
gm_scan_status gm_search_base64_regions(
    FILE *stream, const gm_pattern *patterns, size_t pattern_count,
    size_t chunk_size, uint64_t base_offset, gm_base64_match_sink sink,
    void *context, uint64_t *match_count
);

#endif
