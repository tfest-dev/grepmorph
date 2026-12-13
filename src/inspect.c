/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "inspect.h"
#include "evidence.h"
#include "morph.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

static const char *signature(const uint8_t *data, size_t n) {
    if(n >= 8 && !memcmp(data, "\x89PNG\r\n\x1a\n", 8)) return "PNG signature";
    if(n >= 4 && !memcmp(data, "\x7f" "ELF", 4)) return "ELF signature";
    if(n >= 4 && !memcmp(data, "PK\x03\x04", 4)) return "ZIP local header signature";
    if(n >= 2 && !memcmp(data, "MZ", 2)) {
        if(n >= 64) {
            uint64_t off = gm_read_bits(data + 60, 4, false);
            if(off >= 64 && off <= n - 24 && !memcmp(data + off, "PE\0\0", 4))
                return gm_read_bits(data + off + 4, 2, false) == 0x14c ?
                       "PE signature, x86 machine" : "PE signature";
        }
        return "MZ signature";
    }
    return "unknown signature";
}

static void dump(const uint8_t *data, size_t n, uint64_t offset) {
    size_t shown = n < 256 ? n : 256;
    for(size_t pos = 0; pos < shown; pos += 16) {
        size_t width = shown - pos < 16 ? shown - pos : 16;
        printf("0x%016" PRIx64 "  ", offset + pos);
        gm_print_hex(data + pos, width);
        for(size_t j = width; j < 16; ++j) fputs("   ", stdout);
        fputs("  |", stdout);
        gm_print_ascii(data + pos, width);
        puts("|");
    }
    if(n > shown) puts("Byte preview limited to 256 bytes.");
}

static void numbers(const uint8_t *data, size_t n) {
    puts("Possible numbers at the selected offset");
    for(size_t width = 1; width <= 8 && width <= n; width *= 2) {
        for(int order = 0; order < (width == 1 ? 1 : 2); ++order) {
            gm_number_text value = gm_format_number(data, width, order != 0);
            printf("  %zu-bit %s  unsigned %s  signed %s", width * 8,
                   width == 1 ? "" : order ? "BE" : "LE", value.natural, value.integer);
            if(*value.real) printf("  float %s", value.real);
            putchar('\n');
        }
    }
}

static bool character(const uint8_t *p, size_t n, int form, uint32_t *cp, size_t *used) {
    if(!form) {
        if(!gm_decode_scalar(p, n, cp, used)) return false;
    } else {
        if(n < 2) return false;
        *used = 2;
        *cp = (uint32_t)gm_read_bits(p, 2, form == 2);
        if(*cp >= 0xd800 && *cp <= 0xdfff) {
            if(*cp >= 0xdc00 || n < 4) return false;
            uint32_t low = (uint32_t)gm_read_bits(p + 2, 2, form == 2);
            if(low < 0xdc00 || low > 0xdfff) return false;
            *cp = 0x10000 + ((*cp - 0xd800) << 10) + low - 0xdc00;
            *used = 4;
        }
    }
    return *cp >= 32 && (*cp < 127 || *cp >= 160) && *cp != 0xffff && *cp != 0xfffe;
}

static void strings(const uint8_t *data, size_t n, uint64_t offset, int form, size_t limit) {
    const char *names[] = {"ASCII/UTF-8", "UTF-16LE", "UTF-16BE"};
    size_t step = form ? 2u : 1u;
    for(size_t alignment = 0; alignment < step; ++alignment) {
        size_t pos = alignment;
        while(pos < n) {
            size_t start = pos, count = 0, ascii = 0, used;
            uint32_t cp, preview[64];
            while(pos < n && character(data + pos, n - pos, form, &cp, &used)) {
                if(cp <= 126) ++ascii;
                if(count < 64) preview[count] = cp;
                ++count;
                pos += used;
            }
            /* Require some evidence of text in wide runs to limit random pairs. */
            if(count >= 4 && (!form || ascii >= 2)) {
                printf("0x%016" PRIx64 "  %s candidate  ", offset + start, names[form]);
                for(size_t j = 0; j < count && j < 64; ++j) {
                    if(preview[j] < 127) putchar((int)preview[j]);
                    else printf("\\u{%" PRIx32 "}", preview[j]);
                }
                puts(count > 64 ? "..." : "");
                if(!--limit) {
                    printf("%s candidate limit reached.\n", names[form]);
                    return;
                }
            }
            pos += step;
        }
    }
}

static void encoded(const uint8_t *data, size_t n, uint64_t offset, bool more, size_t limit) {
    for(size_t pos = 0; pos < n;) {
        if(!gm_token_byte(data[pos])) {
            ++pos;
            continue;
        }
        size_t start = pos;
        bool url = false, standard = false;
        while(pos < n && gm_token_byte(data[pos])) {
            uint8_t ch = data[pos++];
            if(ch == '-' || ch == '_') url = true;
            if(ch == '+' || ch == '/') standard = true;
        }
        if((!start && offset) || (pos == n && more) || pos - start < 8) continue;
        if((pos - start) % 4) url = true;
        if(url && standard) continue;
        uint8_t preview[48];
        size_t shown = 0;
        bool valid = true;
        for(size_t i = start; i < pos; i += 4) {
            uint8_t block[3];
            size_t width = pos - i > 4 ? 4 : pos - i;
            size_t count = gm_decode_group(data + i, width, block, url);
            if(!count || (count != 3 && pos - i > 4)) {
                valid = false;
                break;
            }
            for(size_t j = 0; j < count && shown < sizeof(preview); ++j) preview[shown++] = block[j];
        }
        if(!valid) continue;
        printf("0x%016" PRIx64 "  %s candidate (%zu bytes)  ", offset + start,
               url ? "Base64url" : "Base64", pos - start);
        gm_print_ascii(preview, shown);
        puts(pos - start > 64 ? "..." : "");
        if(!--limit) {
            puts("Encoded candidate limit reached.");
            return;
        }
    }
}

static void candidates(const uint8_t *data, size_t n, gm_transform view,
                       uint64_t first, uint64_t limit) {
    uint8_t sample[256];
    puts("Source bytes");
    gm_print_hex(data, n);
    puts("\nCandidates in value order (unranked)");
    for(uint64_t i = first; i < first + limit && i <= 255; ++i) {
        view.value = (uint8_t)i;
        memcpy(sample, data, n);
        gm_transform_bytes(view, sample, n);
        printf("%s:0x%02x  ", gm_transform_name(view), (unsigned)i);
        gm_print_hex(sample, n);
        fputs("  |", stdout);
        gm_print_ascii(sample, n);
        puts("|");
    }
}

int gm_inspect(int argc, char **argv) {
    uint64_t offset = 0, requested = 4096, limit = 8;
    bool at = false, length_set = false, limit_set = false;
    gm_transform view = {0};
    bool preview = false, first_set = false;
    uint64_t first = 0;
    int i = 0;
    while(i < argc && argv[i][0] == '-') {
        const char *arg = argv[i++];
        if(!strcmp(arg, "--")) break;
        if(i == argc) goto invalid;
        if(!strcmp(arg, "--first") && !first_set) {
            if(!gm_parse_uint(argv[i++], &first) || first > 255) goto invalid;
            first_set = true;
        } else if((!strcmp(arg, "--transform") || !strcmp(arg, "--candidates")) && !view.op) {
            preview = !strcmp(arg, "--candidates");
            if(!gm_parse_transform(argv[i++], preview, &view)) goto invalid;
        } else if(!strcmp(arg, "--offset") && !at) {
            if(!gm_parse_uint(argv[i++], &offset)) goto invalid;
            at = true;
        } else if(!strcmp(arg, "--length") && !length_set) {
            if(!gm_parse_uint(argv[i++], &requested) || !requested || requested > 65536) goto invalid;
            length_set = true;
        } else if(!strcmp(arg, "--limit") && !limit_set) {
            if(!gm_parse_uint(argv[i++], &limit) || !limit || limit > 32) goto invalid;
            limit_set = true;
        } else goto invalid;
    }
    if(i + 1 != argc || (first_set && !preview)) goto invalid;
    if(preview && !length_set) requested = 64;
    if(preview && requested > 256) goto invalid;
    FILE *stream = gm_open_regular_file(argv[i]);
    if(!stream) {
        fputs("grepmorph: cannot open regular file for inspection\n", stderr);
        return 2;
    }
    gm_stamp stamp = {0};
    uint8_t *data = malloc((size_t)requested);
    bool ok = data && gm_stamp_file(stream, &stamp) && offset <= stamp.size;
    if(ok) {
        uint64_t remaining = stamp.size - offset;
        size_t n = (size_t)(remaining < requested ? remaining : requested);
        ok = gm_read_at(stream, offset, data, n);
        if(ok) {
            fputs("File  ", stdout);
            gm_print_path(stdout, argv[i]);
            printf(" (%" PRIu64 " bytes)\n%s  %zu bytes at 0x%" PRIx64 "\n", stamp.size,
                   !offset && n == stamp.size ? "Whole file" : "Selected region", n, offset);
            if(preview) {
                if(n) candidates(data, n, view, first, limit);
                else puts("Empty region, no candidates.");
            } else {
                if(view.op) {
                    puts("Source bytes");
                    dump(data, n, offset);
                    printf("View  %s:0x%02x\n", gm_transform_name(view), (unsigned)view.value);
                    gm_transform_bytes(view, data, n);
                }
                if(!offset) puts(signature(data, n));
                dump(data, n, offset);
                if(at && n) numbers(data, n);
                for(int form = 0; form < 3; ++form) strings(data, n, offset, form, (size_t)limit);
                if(!view.op) encoded(data, n, offset, n < remaining, (size_t)limit);
            }
            ok = gm_unchanged(stream, &stamp);
        }
    }
    free(data);
    if(fclose(stream) || fflush(stdout) || ferror(stdout)) ok = false;
    if(!ok) fputs("grepmorph: inspection failed (offset past end, I/O, memory or change)\n", stderr);
    return ok ? 0 : 2;
invalid:
    fputs("grepmorph: --inspect [--offset N] [--length 1..65536] [--limit 1..32] "
          "[--transform OP:N | --candidates OP [--first N]] FILE\n"
          "OP is xor, add or sub. Candidates use at most 256 bytes.\n", stderr);
    return 2;
}
