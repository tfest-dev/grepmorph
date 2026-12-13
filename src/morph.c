/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "morph.h"

#include <errno.h>
#include <float.h>
#include <math.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *gm_morph_name(gm_morph morph) {
    switch(morph) {
        case GM_MORPH_RAW:            return "raw";
        case GM_MORPH_UTF8:           return "utf8";
        case GM_MORPH_UTF16_LE:       return "utf16-le";
        case GM_MORPH_UTF16_BE:       return "utf16-be";
        case GM_MORPH_HEX_TEXT:       return "hex-text";
        case GM_MORPH_BASE64_DECODED: return "base64-decoded";
        case GM_MORPH_UINT_LE:        return "uint-le";
        case GM_MORPH_UINT_BE:        return "uint-be";
        case GM_MORPH_UINT8: return "uint8";
        case GM_MORPH_UINT16_LE: return "uint16-le";
        case GM_MORPH_UINT16_BE: return "uint16-be";
        case GM_MORPH_UINT32_LE: return "uint32-le";
        case GM_MORPH_UINT32_BE: return "uint32-be";
        case GM_MORPH_UINT64_LE: return "uint64-le";
        case GM_MORPH_UINT64_BE: return "uint64-be";
        case GM_MORPH_INT8: return "int8";
        case GM_MORPH_INT16_LE: return "int16-le";
        case GM_MORPH_INT16_BE: return "int16-be";
        case GM_MORPH_INT32_LE: return "int32-le";
        case GM_MORPH_INT32_BE: return "int32-be";
        case GM_MORPH_INT64_LE: return "int64-le";
        case GM_MORPH_INT64_BE: return "int64-be";
        case GM_MORPH_FLOAT32_LE: return "float32-le";
        case GM_MORPH_FLOAT32_BE: return "float32-be";
        case GM_MORPH_FLOAT64_LE: return "float64-le";
        case GM_MORPH_FLOAT64_BE: return "float64-be";
        case GM_MORPH_UTF32_LE: return "utf32-le";
        case GM_MORPH_UTF32_BE: return "utf32-be";
        case GM_MORPH_WINDOWS_1252: return "windows-1252";
        case GM_MORPH_HEX_SPACE: return "hex-space";
        case GM_MORPH_HEX_COLON: return "hex-colon";
        case GM_MORPH_HEX_DASH: return "hex-dash";
        case GM_MORPH_HEX_ESCAPED: return "hex-escaped";
        default:                      return "unknown";
    }
}

static gm_morph_status parse_integer(const uint8_t *query, size_t length,
                                    uint64_t *value, size_t *error_offset) {
    size_t offset = 0;
    unsigned int base = 10;
    if(length >= 2 && query[0] == '0' && (query[1] == 'x' || query[1] == 'X')) {
        offset = 2;
        base = 16;
    }
    if(offset == length) {
        if(error_offset != NULL) *error_offset = offset;
        return GM_MORPH_INVALID_INTEGER;
    }
    uint64_t result = 0;
    for(; offset < length; ++offset) {
        const uint8_t byte = query[offset];
        unsigned int digit = 16;
        if(byte >= '0' && byte <= '9') digit = (unsigned int)(byte - '0');
        else if(byte >= 'a' && byte <= 'f') digit = (unsigned int)(byte - 'a') + 10u;
        else if(byte >= 'A' && byte <= 'F') digit = (unsigned int)(byte - 'A') + 10u;
        if(digit >= base) {
            if(error_offset != NULL) *error_offset = offset;
            return GM_MORPH_INVALID_INTEGER;
        }
        if(result > (UINT64_MAX - digit) / base) return GM_MORPH_INTEGER_RANGE;
        result = result * base + digit;
    }
    *value = result;
    return GM_MORPH_OK;
}

bool gm_parse_uint(const char *text, uint64_t *value) {
    return parse_integer((const uint8_t *)text, strlen(text), value, NULL) == GM_MORPH_OK;
}

uint64_t gm_read_bits(const uint8_t *data, size_t n, bool big) {
    uint64_t value = 0;
    for(size_t i = 0; i < n; ++i) value = (value << 8) | data[big ? i : n - 1 - i];
    return value;
}

gm_number_text gm_format_number(const uint8_t *data, size_t width, bool big) {
    gm_number_text text = {0};
    const uint64_t value = gm_read_bits(data, width, big);
    snprintf(text.natural, sizeof(text.natural), "%" PRIu64, value);
    if(value & (UINT64_C(1) << (width * 8 - 1))) {
        uint64_t mask = UINT64_MAX >> (64 - width * 8);
        snprintf(text.integer, sizeof(text.integer), "-%" PRIu64, (value ^ mask) + 1);
    } else snprintf(text.integer, sizeof(text.integer), "%" PRIu64, value);
    if(width == 4) {
        uint32_t raw = (uint32_t)value;
        float f;
        memcpy(&f, &raw, sizeof(f));
        if(isfinite(f)) snprintf(text.real, sizeof(text.real), "%.9g", (double)f);
    } else if(width == 8) {
        double d;
        memcpy(&d, &value, sizeof(d));
        if(isfinite(d)) snprintf(text.real, sizeof(text.real), "%.17g", d);
    }
    return text;
}

/* Decode one scalar, accepting only shortest-form UTF-8, never surrogates.
 * Bounds are checked before reading continuation bytes. */
bool gm_decode_scalar(const uint8_t *data, size_t remaining,
                          uint32_t *scalar, size_t *used) {
    if(remaining == 0) return false;
    const uint8_t first = data[0];
    uint32_t value;
    uint32_t minimum;
    size_t needed;
    if(first < 0x80) {
        *scalar = first;
        *used = 1;
        return true;
    }
    if(first >= 0xc2 && first <= 0xdf) {
        needed = 2; minimum = 0x80; value = first & 0x1fu;
    } else if(first >= 0xe0 && first <= 0xef) {
        needed = 3; minimum = 0x800; value = first & 0x0fu;
    } else if(first >= 0xf0 && first <= 0xf4) {
        needed = 4; minimum = 0x10000; value = first & 0x07u;
    } else {
        return false;
    }
    if(needed > remaining) return false;
    for(size_t i = 1; i < needed; ++i) {
        if((data[i] & 0xc0u) != 0x80u) return false;
        value = (value << 6) | (data[i] & 0x3fu);
    }
    if(value < minimum || value > 0x10ffff ||
       (value >= 0xd800 && value <= 0xdfff)) return false;
    *scalar = value;
    *used = needed;
    return true;
}

void gm_morph_set_free(gm_morph_set *set) {
    if(set == NULL) return;
    free(set->storage);
    *set = (gm_morph_set){0};
}

static int windows_byte(uint32_t scalar) {
    static const uint16_t special[32] = {
        0x20ac, 0, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
        0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017d, 0,
        0, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
        0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0, 0x017e, 0x0178
    };
    if(scalar < 128 || (scalar >= 160 && scalar <= 255)) return (int)scalar;
    for(int i = 0; i < 32; ++i) if(special[i] == scalar) return 128 + i;
    return -1;
}

static void store_bits(uint8_t *bytes, uint64_t bits, size_t width, bool big) {
    for(size_t i = 0; i < width; ++i) {
        bytes[big ? width - i - 1 : i] = (uint8_t)(bits >> (8 * i));
    }
}

static gm_morph_status parse_float(const uint8_t *query, size_t length,
                                   gm_selection selection, uint64_t values[]) {
    _Static_assert(FLT_RADIX == 2 && FLT_MANT_DIG == 24 && DBL_MANT_DIG == 53 &&
                   FLT_MAX_EXP == 128 && DBL_MAX_EXP == 1024 &&
                   sizeof(float) == 4 && sizeof(double) == 8, "IEEE binary32/64 required");
    if(length == SIZE_MAX) return GM_MORPH_SIZE_OVERFLOW;
    for(size_t i = 0; i < length; ++i) {
        uint8_t c = query[i];
        if((c < '0' || c > '9') && c != '.' && c != '+' && c != '-' && c != 'e' && c != 'E')
            return GM_MORPH_INVALID_FLOAT;
    }
    char *str = malloc(length + 1);
    if(!str) return GM_MORPH_NO_MEMORY;
    memcpy(str, query, length);
    str[length] = 0;
    char *end;
    bool valid = true;
    if(selection & GM_RANGE(GM_MORPH_FLOAT32_LE, GM_MORPH_FLOAT32_BE)) {
        errno = 0;
        float number = strtof(str, &end);
        valid = end == str + length && errno != ERANGE && isfinite(number);
        uint32_t bits;
        memcpy(&bits, &number, sizeof(bits));
        values[GM_MORPH_FLOAT32_LE] = values[GM_MORPH_FLOAT32_BE] = bits;
    }
    if(selection & GM_RANGE(GM_MORPH_FLOAT64_LE, GM_MORPH_FLOAT64_BE)) {
        errno = 0;
        double number = strtod(str, &end);
        valid = valid && end == str + length && errno != ERANGE && isfinite(number);
        memcpy(&values[GM_MORPH_FLOAT64_LE], &number, sizeof(number));
        values[GM_MORPH_FLOAT64_BE] = values[GM_MORPH_FLOAT64_LE];
    }
    free(str);
    return valid ? GM_MORPH_OK : GM_MORPH_INVALID_FLOAT;
}

static void encode_text(uint8_t *dest, const uint8_t *query, size_t length, gm_morph kind) {
    const bool big = kind == GM_MORPH_UTF16_BE || kind == GM_MORPH_UTF32_BE;
    for(size_t pos = 0; pos < length;) {
        uint32_t cp;
        size_t used;
        if(!gm_decode_scalar(query + pos, length - pos, &cp, &used)) return; /* Prevalidated. */
        pos += used;
        if(kind == GM_MORPH_WINDOWS_1252) {
            *dest++ = (uint8_t)windows_byte(cp);
        } else if(kind == GM_MORPH_UTF32_LE || kind == GM_MORPH_UTF32_BE) {
            store_bits(dest, cp, 4, big);
            dest += 4;
        } else {
            if(cp > 0xffff) {
                cp -= 0x10000;
                store_bits(dest, 0xd800u + (cp >> 10), 2, big);
                dest += 2;
                cp = 0xdc00u + (cp & 0x3ffu);
            }
            store_bits(dest, cp, 2, big);
            dest += 2;
        }
    }
}

static void encode_hex(uint8_t *dest, const uint8_t *query, size_t length, gm_morph kind) {
    static const uint8_t digits[] = "0123456789abcdef";
    for(size_t i = 0; i < length; ++i) {
        if(kind == GM_MORPH_HEX_ESCAPED) {
            *dest++ = '\\';
            *dest++ = 'x';
        } else if(i && kind != GM_MORPH_HEX_TEXT) {
            *dest++ = (uint8_t)(kind == GM_MORPH_HEX_SPACE ? ' ' :
                                kind == GM_MORPH_HEX_COLON ? ':' : '-');
        }
        *dest++ = digits[query[i] >> 4];
        *dest++ = digits[query[i] & 15];
    }
}

gm_morph_status gm_morph_generate(
    const uint8_t *query, size_t length, gm_selection selection,
    gm_morph_set *out, size_t *error_offset
) {
    if(error_offset) *error_offset = 0;
    if(!out) return GM_MORPH_INVALID_ARGUMENT;
    *out = (gm_morph_set){0};
    if(!query || !length || !selection || (selection & ~GM_SELECT_ALL))
        return GM_MORPH_INVALID_ARGUMENT;

    uint64_t values[GM_MORPH_COUNT] = {0};
    size_t sizes[GM_MORPH_COUNT] = {0};
    bool big[GM_MORPH_COUNT] = {false};
    if(selection & (GM_SELECT_UINT | GM_SELECT_SIGNED)) {
        bool negative = query[0] == '-' && !(selection & GM_SELECT_UINT);
        uint64_t magnitude;
        gm_morph_status status = parse_integer(query + negative, length - negative,
                                               &magnitude, error_offset);
        if(status == GM_MORPH_INVALID_INTEGER && !(selection & GM_SELECT_UINT)) {
            if(negative && error_offset) ++*error_offset;
            return GM_MORPH_INVALID_SIGNED;
        }
        if(status != GM_MORPH_OK) return status;
        for(int m = GM_MORPH_UINT8; m <= GM_MORPH_INT64_BE; ++m) {
            if(!(selection & GM_BIT(m))) continue;
            bool sign = m >= GM_MORPH_INT8;
            int index = m - (sign ? GM_MORPH_INT8 : GM_MORPH_UINT8);
            size_t width = (size_t)1 << ((index + 1) / 2);
            uint64_t maximum = UINT64_MAX >> (64 - width * 8);
            if(sign) maximum = (maximum >> 1) + (uint64_t)negative;
            if(magnitude > maximum) return GM_MORPH_INTEGER_RANGE;
            values[m] = negative ? UINT64_C(0) - magnitude : magnitude;
            sizes[m] = width;
            big[m] = index != 0 && index % 2 == 0;
        }
    }
    if(selection & GM_SELECT_FLOAT) {
        gm_morph_status status = parse_float(query, length, selection, values);
        if(status != GM_MORPH_OK) return status;
        sizes[GM_MORPH_FLOAT32_LE] = sizes[GM_MORPH_FLOAT32_BE] = 4;
        sizes[GM_MORPH_FLOAT64_LE] = sizes[GM_MORPH_FLOAT64_BE] = 8;
        big[GM_MORPH_FLOAT32_BE] = big[GM_MORPH_FLOAT64_BE] = true;
    }
    if(selection & (GM_SELECT_UNICODE | GM_SELECT_WINDOWS)) {
        size_t wide = 0, count = 0;
        for(size_t pos = 0; pos < length;) {
            uint32_t cp;
            size_t used;
            if(!gm_decode_scalar(query + pos, length - pos, &cp, &used)) {
                if(error_offset) *error_offset = pos;
                return GM_MORPH_INVALID_UTF8;
            }
            if((selection & GM_SELECT_WINDOWS) && windows_byte(cp) < 0)
                return GM_MORPH_UNREPRESENTABLE;
            if(count == SIZE_MAX / 4) return GM_MORPH_SIZE_OVERFLOW;
            ++count;
            wide += cp > 0xffff ? 4u : 2u;
            pos += used;
        }
        sizes[GM_MORPH_UTF16_LE] = sizes[GM_MORPH_UTF16_BE] = wide;
        sizes[GM_MORPH_UTF32_LE] = sizes[GM_MORPH_UTF32_BE] = count * 4;
        sizes[GM_MORPH_WINDOWS_1252] = count;
    }
    sizes[GM_MORPH_RAW] = sizes[GM_MORPH_UTF8] = length;
    size_t total = 0;
    for(int m = 0; m < GM_MORPH_COUNT; ++m) {
        if(!(selection & GM_BIT(m))) continue;
        if(GM_SELECT_HEX & GM_BIT(m)) {
            size_t factor = m == GM_MORPH_HEX_TEXT ? 2u : m == GM_MORPH_HEX_ESCAPED ? 4u : 3u;
            if(length > SIZE_MAX / factor) return GM_MORPH_SIZE_OVERFLOW;
            sizes[m] = length * factor - (factor == 3 ? 1u : 0u);
        }
        if(sizes[m] > SIZE_MAX - total) return GM_MORPH_SIZE_OVERFLOW;
        total += sizes[m];
    }
    uint8_t *dest = malloc(total);
    if(!dest) return GM_MORPH_NO_MEMORY;
    out->storage = dest;
    for(int m = 0; m < GM_MORPH_COUNT; ++m) {
        if(!(selection & GM_BIT(m))) continue;
        gm_morph kind = (gm_morph)m;
        bool hex = (GM_SELECT_HEX & GM_BIT(m)) != 0;
        if(hex) encode_hex(dest, query, length, kind);
        else if(kind == GM_MORPH_RAW || kind == GM_MORPH_UTF8) memcpy(dest, query, length);
        else if((GM_SELECT_UNICODE | GM_SELECT_WINDOWS) & GM_BIT(m))
            encode_text(dest, query, length, kind);
        else store_bits(dest, values[m], sizes[m], big[m]);
        out->patterns[out->count++] = (gm_pattern){
            dest, sizes[m], kind, hex ? GM_COMPARE_HEX_TEXT : GM_COMPARE_EXACT
        };
        dest += sizes[m];
    }
    return GM_MORPH_OK;
}

const char *gm_morph_status_name(gm_morph_status status) {
    switch(status) {
        case GM_MORPH_OK:               return "ok";
        case GM_MORPH_INVALID_ARGUMENT: return "invalid query or morph selection";
        case GM_MORPH_INVALID_UTF8:     return "invalid UTF-8 query";
        case GM_MORPH_SIZE_OVERFLOW:    return "query morph size overflow";
        case GM_MORPH_NO_MEMORY:        return "cannot allocate query morphs";
        case GM_MORPH_INVALID_INTEGER: return "invalid unsigned integer query";
        case GM_MORPH_INTEGER_RANGE: return "integer value does not fit every selected width (maximum 64 bits)";
        case GM_MORPH_INVALID_SIGNED: return "invalid signed integer query";
        case GM_MORPH_INVALID_FLOAT: return "expected a finite decimal float in range";
        case GM_MORPH_UNREPRESENTABLE: return "text cannot be represented in Windows-1252";
        default:                       return "unknown morph error";
    }
}
