/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "convert.h"
#include "evidence.h"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

static void show_word(const gm_pattern *p, bool json, bool big) {
    gm_number_text word = gm_format_number(p->bytes, p->length, big);
    const char *order = p->length == 1 ? "byte" : big ? "be" : "le";
    if(json) {
        printf(",\"%s\":{\"unsigned\":\"%s\",\"signed\":\"%s\"", order, word.natural, word.integer);
        if(*word.real) printf(",\"float\":\"%s\"", word.real);
        putchar('}');
    } else {
        printf("\n  %s  unsigned %s  signed %s", order, word.natural, word.integer);
        if(*word.real) printf("  float %s", word.real);
    }
}

static void show_pattern(const gm_pattern *p, bool json) {
    if(json) {
        printf("{\"schema\":\"grepmorph.convert.v1\",\"morph\":\"%s\",\"hex\":\"",
               gm_morph_name(p->morph));
        for(size_t i = 0; i < p->length; ++i) printf("%02x", (unsigned)p->bytes[i]);
    } else {
        printf("%s  (%zu byte%s)\n  ASCII    ", gm_morph_name(p->morph), p->length,
               p->length == 1 ? "" : "s");
        gm_print_ascii(p->bytes, p->length);
        fputs("\n  Hex      ", stdout);
        gm_print_hex(p->bytes, p->length);
    }
    fputs(json ? "\",\"decimal\":[" : "\n  Decimal  ", stdout);
    for(size_t i = 0; i < p->length; ++i) {
        if(i) putchar(json ? ',' : ' ');
        printf("%u", (unsigned)p->bytes[i]);
    }
    fputs(json ? "],\"binary\":\"" : "\n  Binary   ", stdout);
    for(size_t i = 0; i < p->length; ++i) {
        if(i && !json) putchar(' ');
        for(unsigned mask = 128; mask; mask >>= 1) putchar(p->bytes[i] & mask ? '1' : '0');
    }
    if(json) putchar('"');
    if(p->length == 1 || p->length == 2 || p->length == 4 || p->length == 8) {
        show_word(p, json, false);
        if(p->length > 1) show_word(p, json, true);
    }
    puts(json ? "}" : "");
}

int gm_convert(const gm_morph_set *set, bool json, bool raw) {
    if(raw) {
        if(set->count != 1) {
            fputs("grepmorph: --raw-output requires exactly one representation\n", stderr);
            return 2;
        }
#ifdef _WIN32
        if(_setmode(_fileno(stdout), _O_BINARY) == -1) return 2;
#endif
        const gm_pattern *p = set->patterns;
        if(fwrite(p->bytes, 1, p->length, stdout) != p->length) goto failed;
    } else {
        for(size_t i = 0; i < set->count; ++i) show_pattern(&set->patterns[i], json);
    }
    if(fflush(stdout) == 0 && !ferror(stdout)) return 0;
failed:
    fputs("grepmorph: output write failed\n", stderr);
    return 2;
}
