#include "base64.h"
#include "reader.h"

#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/types.h>
#endif

_Static_assert(SIZE_MAX <= UINT64_MAX, "size_t must fit in uint64_t");

static int sextet(uint8_t byte) {
    if(byte >= 'A' && byte <= 'Z') return byte - 'A';
    if(byte >= 'a' && byte <= 'z') return byte - 'a' + 26;
    if(byte >= '0' && byte <= '9') return byte - '0' + 52;
    if(byte == '+') return 62;
    if(byte == '/') return 63;
    return -1;
}

/* Exactly four accessible input bytes; returns zero for a noncanonical group.
 * No padding bytes are read as data. Each conversion is within uint8_t range. */
static size_t decode_quad(const uint8_t input[4], uint8_t output[3]) {
    const int a = sextet(input[0]);
    const int b = sextet(input[1]);
    if(a < 0 || b < 0) return 0;
    output[0] = (uint8_t)((a << 2) | (b >> 4));
    if(input[2] == '=') {
        return input[3] == '=' && (b & 15) == 0 ? 1 : 0;
    }
    const int c = sextet(input[2]);
    if(c < 0) return 0;
    output[1] = (uint8_t)(((b & 15) << 4) | (c >> 2));
    if(input[3] == '=') return (c & 3) == 0 ? 2 : 0;
    const int d = sextet(input[3]);
    if(d < 0) return 0;
    output[2] = (uint8_t)(((c & 3) << 6) | d);
    return 3;
}

static bool token_byte(uint8_t byte) {
    return sextet(byte) >= 0 || byte == '=' || byte == '-' || byte == '_';
}

typedef struct {
    bool active;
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
        if(reader->input_length - reader->input_used < 4) return GM_SCAN_INVALID_ENCODING;
        const size_t decoded = decode_quad(reader->input + reader->input_used, reader->pending);
        reader->input_used += 4;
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
    if(output->region->length < 4 ||
       last / 3 > (output->region->length - 4) / 4) {
        output->status = GM_SCAN_INVALID_ENCODING;
        return;
    }
    const uint64_t first_quantum = (match->offset / 3) * 4;
    const uint64_t last_quantum = (last / 3) * 4;
    const gm_base64_match mapped = {
        .decoded = *match,
        .region_offset = output->region->offset,
        .region_length = output->region->length,
        .source_offset = output->region->offset + first_quantum,
        .source_length = last_quantum - first_quantum + 4,
    };
    ++*output->count;
    if(output->sink != NULL) output->sink(&mapped, output->context);
}

static gm_scan_status search_candidate(
    FILE *stream, const candidate *region, const gm_pattern *patterns, size_t pattern_count,
    size_t chunk_size, gm_base64_match_sink sink, void *context, uint64_t *count
) {
    if(!region->active || region->invalid || region->used != 0 || region->length < 4) {
        return GM_SCAN_OK;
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
    decoded_reader reader = {.stream = stream, .remaining = region->length};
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
                                        chunk_size, 0, map_match, &output, &local_count);
    if(output.status != GM_SCAN_OK) status = output.status;
restore:
    if(fsetpos(stream, &resume) != 0) status = GM_SCAN_SEEK_ERROR;
    return status;
}

gm_scan_status gm_search_base64_regions(
    FILE *stream, const gm_pattern *patterns, size_t pattern_count,
    size_t chunk_size, uint64_t base_offset, gm_base64_match_sink sink,
    void *context, uint64_t *match_count
) {
    if(match_count != NULL) *match_count = 0;
    if(stream == NULL || patterns == NULL || pattern_count == 0 ||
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
            if(!token_byte(byte)) {
                status = search_candidate(stream, &region, patterns, pattern_count,
                                           chunk_size, sink, context, match_count);
                if(status != GM_SCAN_OK) goto done;
                region.active = false;
                continue;
            }
            if(!region.active) {
                region.active = true;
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
            if(region.padded || byte == '-' || byte == '_') {
                region.invalid = true;
                continue;
            }
            region.quad[region.used++] = byte;
            if(region.used == 4) {
                uint8_t decoded[3];
                const size_t length = decode_quad(region.quad, decoded);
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
                                            chunk_size, sink, context, match_count);
            break;
        }
    }
done:
    free(buffer);
    return status;
}
