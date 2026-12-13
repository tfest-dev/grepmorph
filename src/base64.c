/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "base64.h"
#include "reader.h"

#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/types.h>
#endif

_Static_assert(SIZE_MAX <= UINT64_MAX, "size_t must fit in uint64_t");

static int sextet(uint8_t byte, bool url) {
    if(byte >= 'A' && byte <= 'Z') return byte - 'A';
    if(byte >= 'a' && byte <= 'z') return byte - 'a' + 26;
    if(byte >= '0' && byte <= '9') return byte - '0' + 52;
    if(byte == (url ? '-' : '+')) return 62;
    if(byte == (url ? '_' : '/')) return 63;
    return -1;
}

/* Unpadded terminal groups are permitted only for the URL alphabet. */
size_t gm_decode_group(const uint8_t *input, size_t length, uint8_t output[3], bool url) {
    if(!input || !output || length < 2 || length > 4 || (length < 4 && (!url || input[length - 1] == '=')))
        return 0;
    const int a = sextet(input[0], url);
    const int b = sextet(input[1], url);
    if(a < 0 || b < 0) return 0;
    output[0] = (uint8_t)((a << 2) | (b >> 4));
    if(length == 2) return (b & 15) == 0 ? 1 : 0;
    if(input[2] == '=') {
        return input[3] == '=' && (b & 15) == 0 ? 1 : 0;
    }
    const int c = sextet(input[2], url);
    if(c < 0) return 0;
    output[1] = (uint8_t)(((b & 15) << 4) | (c >> 2));
    if(length == 3 || input[3] == '=') return (c & 3) == 0 ? 2 : 0;
    const int d = sextet(input[3], url);
    if(d < 0) return 0;
    output[2] = (uint8_t)(((c & 3) << 6) | d);
    return 3;
}

bool gm_token_byte(uint8_t byte) {
    return sextet(byte, false) >= 0 || byte == '=' || byte == '-' || byte == '_';
}

typedef struct {
    bool active;
    bool url;
    bool standard;
    bool invalid;
    bool padded;
    uint8_t quad[4];
    size_t used;
    uint64_t offset;
    uint64_t length;
    uint64_t decoded_length;
    fpos_t checkpoint;
    size_t skip;
} candidate;

typedef struct {
    FILE *stream;
    bool url;
    uint64_t remaining;
    uint8_t input[4096];
    size_t input_used;
    size_t input_length;
    uint8_t pending[3];
    size_t pending_used;
    size_t pending_length;
} decoded_reader;

static gm_scan_status read_decoded(void *context, uint8_t *buffer, size_t capacity,
                                   size_t *received, bool *final) {
    decoded_reader *reader = context;
    *received = 0;
    *final = false;
    while(*received < capacity) {
        if(reader->pending_used < reader->pending_length) {
            buffer[(*received)++] = reader->pending[reader->pending_used++];
            continue;
        }
        if(reader->input_used == reader->input_length) {
            if(reader->remaining == 0) break;
            const size_t wanted = reader->remaining < sizeof(reader->input) ?
                                  (size_t)reader->remaining : sizeof(reader->input);
            reader->input_length = fread(reader->input, 1, wanted, reader->stream);
            reader->input_used = 0;
            if(reader->input_length != wanted || ferror(reader->stream)) {
                return ferror(reader->stream) ? GM_SCAN_IO_ERROR : GM_SCAN_INVALID_ENCODING;
            }
            reader->remaining -= (uint64_t)wanted;
        }
        size_t group = reader->input_length - reader->input_used;
        if(group > 4) group = 4;
        const size_t decoded = gm_decode_group(reader->input + reader->input_used, group,
                                               reader->pending, reader->url);
        reader->input_used += group;
        if(decoded == 0 || (decoded < 3 &&
           (reader->remaining != 0 || reader->input_used != reader->input_length))) {
            return GM_SCAN_INVALID_ENCODING;
        }
        reader->pending_length = decoded;
        reader->pending_used = 0;
    }
    *final = reader->remaining == 0 && reader->input_used == reader->input_length &&
             reader->pending_used == reader->pending_length;
    return GM_SCAN_OK;
}

typedef struct {
    const candidate *region;
    gm_base64_match_sink sink;
    void *context;
    uint64_t *count;
    gm_scan_status status;
} mapped_output;

static void map_match(const gm_match *match, void *context) {
    mapped_output *output = context;
    if(output->status != GM_SCAN_OK) return;
    if(*output->count == UINT64_MAX) {
        output->status = GM_SCAN_MATCH_OVERFLOW;
        return;
    }
    /* The generic matcher ensures offset + length - 1 is in range. Confirm
     * encoded coverage before multiplying, including for high base offsets. */
    const uint64_t last = match->offset + (uint64_t)(match->length - 1);
    if(last >= output->region->decoded_length) {
        output->status = GM_SCAN_INVALID_ENCODING;
        return;
    }
    const uint64_t first_quantum = (match->offset / 3) * 4;
    const uint64_t last_quantum = (last / 3) * 4;
    const gm_base64_match mapped = {
        .url = output->region->url,
        .decoded = *match,
        .region_offset = output->region->offset,
        .region_length = output->region->length,
        .source_offset = output->region->offset + first_quantum,
        .source_length = last_quantum - first_quantum +
            (output->region->length - last_quantum < 4 ? output->region->length - last_quantum : 4),
    };
    ++*output->count;
    if(output->sink != NULL) output->sink(&mapped, output->context);
}

static gm_scan_status search_candidate(
    FILE *stream, candidate *region, const gm_pattern *patterns, size_t pattern_count,
    size_t chunk_size, gm_base64_match_sink sink, void *context, uint64_t *count,
    gm_scan_options *options
) {
    if(!region->active || region->invalid) return GM_SCAN_OK;
    if(region->used) {
        if(region->standard) return GM_SCAN_OK;
        uint8_t bytes[3];
        size_t n = gm_decode_group(region->quad, region->used, bytes, true);
        if(!n) return GM_SCAN_OK;
        region->decoded_length += n;
        region->url = true;
    }
    bool can_match = false;
    for(size_t i = 0; i < pattern_count; ++i) {
        if((uint64_t)patterns[i].length <= region->decoded_length) can_match = true;
    }
    if(!can_match) return GM_SCAN_OK;
    fpos_t resume;
    if(fgetpos(stream, &resume) != 0) return GM_SCAN_SEEK_ERROR;
    if(fsetpos(stream, &region->checkpoint) != 0) return GM_SCAN_SEEK_ERROR;
    gm_scan_status status = GM_SCAN_OK;
    decoded_reader reader = {.stream = stream, .url = region->url, .remaining = region->length};
    /* Only the small within-chunk displacement is numeric; the absolute
     * position is restored opaquely. Avoid rereading the chunk prefix for
     * every short token in a dense file. */
    if((uint64_t)region->skip > INT64_MAX) {
        status = GM_SCAN_OFFSET_OVERFLOW;
        goto restore;
    }
#ifdef _WIN32
    if(_fseeki64(stream, (int64_t)region->skip, SEEK_CUR) != 0) {
#else
    _Static_assert(sizeof(off_t) >= sizeof(int64_t), "64-bit file offsets required");
    if(fseeko(stream, (off_t)region->skip, SEEK_CUR) != 0) {
#endif
        status = GM_SCAN_SEEK_ERROR;
        goto restore;
    }
    mapped_output output = {
        .region = region, .sink = sink, .context = context,
        .count = count, .status = GM_SCAN_OK,
    };
    uint64_t local_count = 0;
    status = gm_search_reader_patterns(read_decoded, &reader, patterns, pattern_count,
                                        chunk_size, 0, map_match, &output, &local_count, options);
    if(output.status != GM_SCAN_OK) status = output.status;
restore:
    if(fsetpos(stream, &resume) != 0) status = GM_SCAN_SEEK_ERROR;
    return status;
}

gm_scan_status gm_search_encoded(
    FILE *stream, const gm_pattern *patterns, size_t pattern_count,
    size_t chunk_size, uint64_t base_offset, gm_base64_match_sink sink,
    void *context, uint64_t *match_count, gm_alphabet alphabet, gm_scan_options *options
) {
    if(match_count != NULL) *match_count = 0;
    if((alphabet != GM_STANDARD && alphabet != GM_URL && alphabet != GM_EITHER) ||
       (options && (options->gap || options->transform.op)) ||
       stream == NULL || patterns == NULL || pattern_count == 0 ||
       chunk_size == 0 || match_count == NULL) return GM_SCAN_INVALID_ARGUMENT;
    for(size_t i = 0; i < pattern_count; ++i) {
        if(patterns[i].bytes == NULL || patterns[i].length == 0 ||
           patterns[i].length - 1 > SIZE_MAX - chunk_size ||
           (patterns[i].comparison != GM_COMPARE_EXACT &&
            patterns[i].comparison != GM_COMPARE_HEX_TEXT)) return GM_SCAN_INVALID_ARGUMENT;
    }
    uint8_t *buffer = malloc(chunk_size);
    if(buffer == NULL) return GM_SCAN_NO_MEMORY;
    gm_scan_status status = GM_SCAN_OK;
    candidate region = {0};
    uint64_t consumed = 0;
    for(;;) {
        fpos_t checkpoint;
        if(fgetpos(stream, &checkpoint) != 0) {
            status = GM_SCAN_SEEK_ERROR;
            break;
        }
        const size_t received = fread(buffer, 1, chunk_size, stream);
        const bool failed = ferror(stream) != 0;
        const bool final = received == 0 || feof(stream) || failed;
        if(received != 0 &&
           ((uint64_t)received > UINT64_MAX - consumed ||
            base_offset > UINT64_MAX - (consumed + (uint64_t)received - 1))) {
            status = GM_SCAN_OFFSET_OVERFLOW;
            break;
        }
        for(size_t i = 0; i < received; ++i) {
            const uint8_t byte = buffer[i];
            if(!gm_token_byte(byte)) {
                status = search_candidate(stream, &region, patterns, pattern_count,
                                           chunk_size, sink, context, match_count, options);
                if(status != GM_SCAN_OK || (options && options->stop)) {
                    if(failed) status = GM_SCAN_IO_ERROR;
                    goto done;
                }
                region.active = false;
                continue;
            }
            if(!region.active) {
                region.active = true;
                region.url = alphabet == GM_URL;
                region.standard = alphabet == GM_STANDARD;
                region.invalid = false;
                region.padded = false;
                region.used = 0;
                region.offset = base_offset + consumed + (uint64_t)i;
                region.length = 0;
                region.decoded_length = 0;
                memcpy(&region.checkpoint, &checkpoint, sizeof(checkpoint));
                region.skip = i;
            }
            ++region.length;
            if(region.invalid) continue;
            if(byte == '-' || byte == '_') region.url = true;
            if(byte == '+' || byte == '/') region.standard = true;
            if(region.padded || (region.standard && region.url)) {
                region.invalid = true;
                continue;
            }
            region.quad[region.used++] = byte;
            if(region.used == 4) {
                uint8_t decoded[3];
                const size_t length = gm_decode_group(region.quad, 4, decoded, region.url);
                region.used = 0;
                if(length == 0) region.invalid = true;
                else {
                    region.decoded_length += (uint64_t)length;
                    if(length < 3) region.padded = true;
                }
            }
        }
        consumed += (uint64_t)received;
        if(final) {
            if(failed) status = GM_SCAN_IO_ERROR;
            else status = search_candidate(stream, &region, patterns, pattern_count,
                                            chunk_size, sink, context, match_count, options);
            break;
        }
    }
done:
    free(buffer);
    return status;
}

gm_scan_status gm_search_base64_regions(
    FILE *stream, const gm_pattern *patterns, size_t pattern_count,
    size_t chunk_size, uint64_t base_offset, gm_base64_match_sink sink,
    void *context, uint64_t *match_count
) {
    return gm_search_encoded(stream, patterns, pattern_count, chunk_size, base_offset,
                             sink, context, match_count, GM_STANDARD, NULL);
}
