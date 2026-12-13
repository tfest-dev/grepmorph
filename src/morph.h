/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef GREPMORPH_MORPH_H
#define GREPMORPH_MORPH_H

#include "grepmorph.h"

#define GM_SELECT_RAW      (1u << GM_MORPH_RAW)
#define GM_SELECT_UTF8     (1u << GM_MORPH_UTF8)
#define GM_SELECT_UTF16_LE (1u << GM_MORPH_UTF16_LE)
#define GM_SELECT_UTF16_BE (1u << GM_MORPH_UTF16_BE)
#define GM_SELECT_TEXT     (GM_SELECT_UTF8 | GM_SELECT_UTF16_LE | GM_SELECT_UTF16_BE)
#define GM_SELECT_HEX_TEXT  (1u << GM_MORPH_HEX_TEXT)
#define GM_SELECT_UINT8    (1u << GM_MORPH_UINT8)
#define GM_SELECT_UINT16_LE (1u << GM_MORPH_UINT16_LE)
#define GM_SELECT_UINT16_BE (1u << GM_MORPH_UINT16_BE)
#define GM_SELECT_UINT32_LE (1u << GM_MORPH_UINT32_LE)
#define GM_SELECT_UINT32_BE (1u << GM_MORPH_UINT32_BE)
#define GM_SELECT_UINT64_LE (1u << GM_MORPH_UINT64_LE)
#define GM_SELECT_UINT64_BE (1u << GM_MORPH_UINT64_BE)
#define GM_SELECT_UINT (GM_SELECT_UINT8 | GM_SELECT_UINT16_LE | GM_SELECT_UINT16_BE | \
                        GM_SELECT_UINT32_LE | GM_SELECT_UINT32_BE | \
                        GM_SELECT_UINT64_LE | GM_SELECT_UINT64_BE)
typedef uint64_t gm_selection;
#define GM_BIT(m) (UINT64_C(1) << (m))
#define GM_RANGE(first, last) (GM_BIT((last) + 1) - GM_BIT(first))
#define GM_SELECT_SIGNED GM_RANGE(GM_MORPH_INT8, GM_MORPH_INT64_BE)
#define GM_SELECT_FLOAT GM_RANGE(GM_MORPH_FLOAT32_LE, GM_MORPH_FLOAT64_BE)
#define GM_SELECT_UNICODE (GM_SELECT_TEXT | GM_RANGE(GM_MORPH_UTF32_LE, GM_MORPH_UTF32_BE))
#define GM_SELECT_WINDOWS GM_BIT(GM_MORPH_WINDOWS_1252)
#define GM_SELECT_HEX (GM_SELECT_HEX_TEXT | GM_RANGE(GM_MORPH_HEX_SPACE, GM_MORPH_HEX_ESCAPED))
#define GM_SELECT_ALL (GM_SELECT_RAW | GM_SELECT_UNICODE | GM_SELECT_WINDOWS | GM_SELECT_HEX | \
                       GM_SELECT_UINT | GM_SELECT_SIGNED | GM_SELECT_FLOAT)
#define GM_MAX_QUERY_MORPHS (GM_MORPH_COUNT - 3) /* Three reserved identifiers. */
_Static_assert(GM_MORPH_COUNT < 64, "morph selection needs more bits");

typedef struct {
    gm_pattern patterns[GM_MAX_QUERY_MORPHS];
    size_t count;
    uint8_t *storage;
} gm_morph_set;

typedef enum {
    GM_MORPH_OK = 0,
    GM_MORPH_INVALID_ARGUMENT,
    GM_MORPH_INVALID_UTF8,
    GM_MORPH_SIZE_OVERFLOW,
    GM_MORPH_NO_MEMORY,
    GM_MORPH_INVALID_INTEGER,
    GM_MORPH_INTEGER_RANGE,
    GM_MORPH_INVALID_SIGNED,
    GM_MORPH_INVALID_FLOAT,
    GM_MORPH_UNREPRESENTABLE
} gm_morph_status;

bool gm_parse_uint(const char *text, uint64_t *value);
uint64_t gm_read_bits(const uint8_t *data, size_t width, bool big);
/* Print one exact-width word as signed/unsigned decimal and, when finite,
 * a floating-point value. The caller supplies 1, 2, 4 or 8 bytes. */
typedef struct {
    char natural[24], integer[24], real[32];
} gm_number_text;
gm_number_text gm_format_number(const uint8_t *data, size_t width, bool big);

bool gm_decode_scalar(const uint8_t *data, size_t remaining, uint32_t *scalar, size_t *used);

/* Compile a non-empty byte range in enum order. All selected conversions must
 * succeed. Text input is UTF-8. Only hex digits A-F fold. The output owns its
 * storage and must be released before reuse. Failure leaves it empty. */
gm_morph_status gm_morph_generate(
    const uint8_t *query, size_t length, gm_selection selection,
    gm_morph_set *out, size_t *error_offset
);
void gm_morph_set_free(gm_morph_set *set);
const char *gm_morph_status_name(gm_morph_status status);

#endif
