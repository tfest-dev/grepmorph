/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "evidence.h"
#include "morph.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

bool gm_stamp_file(FILE *stream, gm_stamp *stamp) {
#ifdef _WIN32
    struct _stat64 info;
    if(_fstat64(_fileno(stream), &info) || info.st_size < 0) return false;
    stamp->nanoseconds = 0;
#else
    struct stat info;
    if(fstat(fileno(stream), &info) || info.st_size < 0) return false;
#ifdef __APPLE__
    stamp->nanoseconds = info.st_mtimespec.tv_nsec;
#else
    stamp->nanoseconds = info.st_mtim.tv_nsec;
#endif
#endif
    stamp->seconds = (int64_t)info.st_mtime;
    stamp->size = (uint64_t)info.st_size;
    return true;
}

bool gm_unchanged(FILE *stream, const gm_stamp *before) {
    gm_stamp now;
    return gm_stamp_file(stream, &now) && now.size == before->size &&
           now.seconds == before->seconds && now.nanoseconds == before->nanoseconds;
}

bool gm_read_at(FILE *stream, uint64_t pos, uint8_t *data, size_t length) {
    if(pos > INT64_MAX) return false;
#ifdef _WIN32
    if(_fseeki64(stream, (int64_t)pos, SEEK_SET)) return false;
#else
    if(fseeko(stream, (off_t)pos, SEEK_SET)) return false;
#endif
    return fread(data, 1, length, stream) == length && !ferror(stream);
}

void gm_print_ascii(const uint8_t *data, size_t length) {
    for(size_t i = 0; i < length; ++i)
        putchar(data[i] >= 32 && data[i] <= 126 ? data[i] : '.');
}

void gm_print_hex(const uint8_t *data, size_t length) {
    for(size_t i = 0; i < length; ++i) printf("%s%02x", i ? " " : "", (unsigned)data[i]);
}

static void nearby(const char *label, const uint8_t *data, size_t left, size_t span, size_t right) {
    printf("%s  ", label);
    gm_print_ascii(data, left);
    putchar('[');
    gm_print_ascii(data + left, span > 128 ? 128 : span);
    if(span > 128) fputs("...", stdout);
    putchar(']');
    gm_print_ascii(data + left + span, right);
    putchar('\n');
}

static size_t clip(uint64_t available, size_t request) {
    return available < request ? (size_t)available : request;
}

/* A byte gutter obscures wide ASCII with NULs. Align complete neighbouring
 * units to the hit, including hits at odd file offsets. */
static void wide_preview(const gm_match *m, const uint8_t *data, size_t left, size_t right) {
    size_t width;
    if(m->morph == GM_MORPH_UTF16_LE || m->morph == GM_MORPH_UTF16_BE) width = 2;
    else if(m->morph == GM_MORPH_UTF32_LE || m->morph == GM_MORPH_UTF32_BE) width = 4;
    else return;
    bool big = m->morph == GM_MORPH_UTF16_BE || m->morph == GM_MORPH_UTF32_BE;
    size_t start = left - left % width;
    data += left % width;
    size_t end = start + m->length;
    fputs("Wide text  ", stdout);
    for(size_t i = 0; i < end + right - right % width; i += width) {
        if(i == start) putchar('[');
        if(i == start + 128 && end > i) {
            fputs("...", stdout);
            i = end - width;
        } else {
            uint64_t unit = gm_read_bits(data + i, width, big);
            putchar(unit >= 32 && unit <= 126 ? (int)unit : '.');
        }
        if(i + width == end) putchar(']');
    }
    putchar('\n');
}

/* Re-read enough complete groups to cover decoded neighbours. Never decode
 * outside the validated token, even when the encoded preview includes delimiters. */
static bool decoded_context(const gm_evidence *in, const gm_base64_match *token,
                            const uint8_t *source) {
    const gm_match *m = &token->decoded;
    uint64_t start = m->offset - clip(m->offset, in->radius);
    uint64_t group = (start / 3) * 4;
    size_t left = (size_t)(m->offset - start);
    size_t skip = (size_t)(start % 3);
    if(m->length > SIZE_MAX / 4 - 1024 || group >= token->region_length) return false;
    size_t want = ((m->length + left + in->radius + skip + 2) / 3) * 4;
    size_t n = clip(token->region_length - group, want);
    uint8_t *data = malloc(n);
    if(!data) return false;
    bool ok = gm_read_at(in->stream, token->region_offset + group, data, n);
    uint64_t relative = token->source_offset - token->region_offset - group;
    if(relative > n || token->source_length > n - relative ||
       (ok && memcmp(data + relative, source, (size_t)token->source_length))) ok = false;
    size_t used = 0;
    for(size_t i = 0; ok && i < n; i += 4) {
        uint8_t bytes[3];
        size_t len = gm_decode_group(data + i, clip(n - i, 4), bytes, token->url);
        ok = len != 0 && (len == 3 || token->region_length - group - i <= 4);
        memcpy(data + used, bytes, len);
        used += len;
    }
    size_t end = skip + left + m->length;
    ok = ok && used >= end && !memcmp(data + skip + left, m->observed, m->length);
    if(ok) {
        size_t right = clip(used - end, in->radius);
        nearby("Decoded", data + skip, left, m->length, right);
        wide_preview(m, data + skip, left, right);
    }
    free(data);
    return ok;
}

bool gm_show_match(const gm_evidence *in, const gm_match *m, const gm_base64_match *token) {
    if(token && in->transform.op) return false;
    const uint64_t pos = token ? token->source_offset : m->offset;
    const uint64_t span = token ? token->source_length : m->length;
    if(in->radius > 256 || pos > in->before.size || span > in->before.size - pos ||
       span > SIZE_MAX - 512 || !gm_unchanged(in->stream, &in->before)) return false;
    size_t left = clip(pos, in->radius);
    size_t right = clip(in->before.size - pos - span, in->radius);
    size_t n = left + (size_t)span + right;
    fpos_t resume;
    if(fgetpos(in->stream, &resume)) return false;
    uint8_t *data = malloc(n);
    if(!data) return false;
    bool ok = gm_read_at(in->stream, pos - left, data, n);
    uint8_t stored[128];
    if(ok && in->transform.op) {
        memcpy(stored, data + left, clip(m->length, sizeof(stored)));
        gm_transform_bytes(in->transform, data, n);
    }
    if(ok && !token) ok = memcmp(data + left, m->observed, m->length) == 0;
    if(ok) {
        fputs("\nFile  ", stdout);
        gm_print_path(stdout, in->path);
        printf(" at 0x%016" PRIx64 " (%" PRIu64 " bytes)\n", pos, span);
        if(in->signature) {
            const gm_signature *rule = in->signature;
            printf("Signature  %s (%s pattern)\nProvenance  %s",
                   rule->name, rule->category, rule->provenance);
        } else {
            fputs("Query  ", stdout);
            gm_print_path(stdout, in->query);
        }
        printf("\nRepresentation  %s", gm_morph_name(m->morph));
        if(in->transform.op)
            printf(" in %s:0x%02x", gm_transform_name(in->transform), (unsigned)in->transform.value);
        if(in->gap) printf(" with up to %zu intervening bytes", in->gap);
        if(token) printf(" in %s at decoded offset 0x%" PRIx64 " (token at 0x%" PRIx64 ")",
                         token->url ? "base64url" : "base64", m->offset, token->region_offset);
        putchar('\n');
        nearby(token ? "Encoded" : "Nearby", data, left, (size_t)span, right);
        if(token) ok = decoded_context(in, token, data + left);
        else wide_preview(m, data, left, right);
        if(in->transform.op) {
            fputs("Stored bytes  ", stdout);
            gm_print_hex(stored, clip(m->length, sizeof(stored)));
            puts(m->length > sizeof(stored) ? " ..." : "");
        }
        printf("%s bytes  ", token ? "Decoded" : in->transform.op ? "Transformed" : "Stored");
        gm_print_hex(m->observed, clip(m->length, 128));
        puts(m->length > 128 ? " ..." : "");
    }
    free(data);
    return fsetpos(in->stream, &resume) == 0 && ok && gm_unchanged(in->stream, &in->before);
}

/* Do not let a filename inject terminal control characters into output. */
void gm_print_path(FILE *stream, const char *path) {
    for(const unsigned char *p = (const unsigned char *)path; *p != 0; ++p) {
        if(*p == '\\') {
            fputs("\\\\", stream);
        } else if(*p < 0x20 || *p == 0x7f) {
            fprintf(stream, "\\x%02x", (unsigned int)*p);
        } else {
            fputc(*p, stream);
        }
    }
}
