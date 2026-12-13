/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef GREPMORPH_H
#define GREPMORPH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    GM_MORPH_RAW = 0,
    GM_MORPH_UTF8,
    GM_MORPH_UTF16_LE,
    GM_MORPH_UTF16_BE,
    GM_MORPH_HEX_TEXT,
    GM_MORPH_BASE64_DECODED,
    GM_MORPH_UINT_LE,
    GM_MORPH_UINT_BE, /* Legacy widthless identifiers remain reserved. */
    GM_MORPH_UINT8,
    GM_MORPH_UINT16_LE,
    GM_MORPH_UINT16_BE,
    GM_MORPH_UINT32_LE,
    GM_MORPH_UINT32_BE,
    GM_MORPH_UINT64_LE,
    GM_MORPH_UINT64_BE,
    GM_MORPH_INT8,
    GM_MORPH_INT16_LE,
    GM_MORPH_INT16_BE,
    GM_MORPH_INT32_LE,
    GM_MORPH_INT32_BE,
    GM_MORPH_INT64_LE,
    GM_MORPH_INT64_BE,
    GM_MORPH_FLOAT32_LE,
    GM_MORPH_FLOAT32_BE,
    GM_MORPH_FLOAT64_LE,
    GM_MORPH_FLOAT64_BE,
    GM_MORPH_UTF32_LE,
    GM_MORPH_UTF32_BE,
    GM_MORPH_WINDOWS_1252,
    GM_MORPH_HEX_SPACE,
    GM_MORPH_HEX_COLON,
    GM_MORPH_HEX_DASH,
    GM_MORPH_HEX_ESCAPED,
    GM_MORPH_COUNT
} gm_morph;

typedef enum {
    GM_COMPARE_EXACT = 0,
    GM_COMPARE_HEX_TEXT /* Only ASCII A-F and a-f are equivalent. */
} gm_comparison;

/* A borrowed byte pattern. The owner keeps bytes alive during a search. */
typedef struct {
    const uint8_t *bytes;
    size_t length;
    gm_morph morph;
    gm_comparison comparison;
} gm_pattern;

typedef struct {
    uint64_t offset;
    size_t length;
    gm_morph morph;
    const uint8_t *observed; /* Borrowed only during the sink call. */
    size_t pattern_index; /* Position in the supplied pattern array. */
} gm_match;

typedef void (*gm_match_sink)(const gm_match *match, void *context);

const char *gm_morph_name(gm_morph morph);

/* Match a pattern at the beginning of data, using its explicit comparison rule.
 * NULL pointers, invalid rules, empty or overlong patterns return false.
 * All nonempty supplied ranges must refer to valid memory. */
bool gm_pattern_matches(const uint8_t *data, size_t length, const gm_pattern *pattern);

/*
 * Count exact byte matches, including overlaps. All supplied ranges must refer
 * to valid memory. NULL data, an empty needle, or a needle larger than the
 * haystack returns zero without reading either range. sink may be NULL.
 * No case folding or encoding conversion occurs here.
 */
size_t gm_search_exact(
    const uint8_t *haystack,
    size_t haystack_length,
    const uint8_t *needle,
    size_t needle_length,
    gm_morph morph,
    gm_match_sink sink,
    void *context
);

#endif
