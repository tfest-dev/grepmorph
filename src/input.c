/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "input.h"

#include <stdlib.h>
#include <string.h>

static int hex_digit(unsigned char character) {
    if(character >= '0' && character <= '9') return character - '0';
    if(character >= 'a' && character <= 'f') return character - 'a' + 10;
    if(character >= 'A' && character <= 'F') return character - 'A' + 10;
    return -1;
}

static bool hex_space(unsigned char character) {
    return character == ' ' || character == '\t' || character == '\r' ||
           character == '\n' || character == '\v' || character == '\f';
}

/* A bit string and a hex string differ only in digit width. */
uint8_t *gm_parse_digits(const char *query, size_t *length, bool binary) {
    unsigned bits = binary ? 1u : 4u;
    size_t digits = 0, written = 0;
    if(!*query) return NULL;
    uint8_t *bytes = malloc(strlen(query));
    if(!bytes) return NULL;
    unsigned value = 0;
    for(const unsigned char *p = (const unsigned char *)query; *p; ++p) {
        if(hex_space(*p)) continue;
        int digit = hex_digit(*p);
        if(digit < 0 || (binary && digit > 1)) {
            free(bytes);
            return NULL;
        }
        value = (value << bits) | (unsigned)digit;
        if(++digits == 8u / bits) {
            bytes[written++] = (uint8_t)value;
            value = 0;
            digits = 0;
        }
    }
    if(!written || digits) {
        free(bytes);
        return NULL;
    }
    *length = written;
    return bytes;
}

uint8_t *gm_parse_decimal(const char *query, size_t *length) {
    size_t written = 0;
    if(!*query) return NULL;
    uint8_t *bytes = malloc(strlen(query));
    if(!bytes) return NULL;
    const unsigned char *p = (const unsigned char *)query;
    while(*p) {
        if(hex_space(*p)) {
            ++p;
            continue;
        }
        unsigned value = 0;
        while(*p && !hex_space(*p)) {
            if(*p < '0' || *p > '9') goto invalid;
            value = value * 10 + (unsigned)(*p++ - '0');
            if(value > 255) goto invalid;
        }
        bytes[written++] = (uint8_t)value;
    }
    if(!written) goto invalid;
    *length = written;
    return bytes;
invalid:
    free(bytes);
    return NULL;
}

uint8_t *gm_parse_escaped(const char *query, size_t *length) {
    if(!*query) return NULL;
    uint8_t *bytes = malloc(strlen(query));
    if(!bytes) return NULL;
    size_t pos = 0;
    const unsigned char *p = (const unsigned char *)query;
    while(*p) {
        if(*p != '\\') {
            bytes[pos++] = *p++;
            continue;
        }
        switch(*++p) {
            case '\\': bytes[pos++] = '\\'; break;
            case '0': bytes[pos++] = 0; break;
            case 'n': bytes[pos++] = '\n'; break;
            case 't': bytes[pos++] = '\t'; break;
            case 'r': bytes[pos++] = '\r'; break;
            case 'x':
                if(hex_digit(p[1]) < 0 || hex_digit(p[2]) < 0) goto invalid;
                bytes[pos++] = (uint8_t)(hex_digit(p[1]) * 16 + hex_digit(p[2]));
                p += 2;
                break;
            default: goto invalid;
        }
        ++p;
    }
    *length = pos;
    return bytes;
invalid:
    free(bytes);
    return NULL;
}
