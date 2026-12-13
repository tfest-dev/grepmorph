#include "base64.h"
#include "morph.h"
#include "reader.h"
#include "test_check.h"

#include <string.h>
#ifndef _WIN32
#include <unistd.h>
#endif

typedef struct {
    gm_base64_match matches[1024];
    size_t count;
} collected;
static const char *fixture_path;

static void collect(const gm_base64_match *match, void *context) {
    collected *output = context;
    CHECK(output->count < sizeof(output->matches) / sizeof(output->matches[0]));
    output->matches[output->count++] = *match;
}

static FILE *fixture(const uint8_t *bytes, size_t length) {
    FILE *file = NULL;
#ifdef _MSC_VER
    CHECK(fopen_s(&file, fixture_path, "w+b") == 0);
#else
    file = fopen(fixture_path, "w+b");
#endif
    CHECK(file != NULL);
    if(length != 0) CHECK(fwrite(bytes, 1, length, file) == length);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    return file;
}

/* Independent test encoder: pad each final group using its actual input
 * length. Inputs in these fixtures are small enough that the size is bounded. */
static uint8_t *encode(const uint8_t *data, size_t length, size_t *size) {
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    *size = ((length + 2) / 3) * 4;
    uint8_t *result = malloc(*size + 1);
    CHECK(result != NULL);
    size_t written = 0;
    for(size_t i = 0; i < length; i += 3) {
        const size_t remaining = length - i;
        uint32_t word = (uint32_t)data[i] << 16;
        if(remaining > 1) word |= (uint32_t)data[i + 1] << 8;
        if(remaining > 2) word |= data[i + 2];
        result[written++] = (uint8_t)alphabet[(word >> 18) & 63];
        result[written++] = (uint8_t)alphabet[(word >> 12) & 63];
        result[written++] = remaining > 1 ? (uint8_t)alphabet[(word >> 6) & 63] : (uint8_t)'=';
        result[written++] = remaining > 2 ? (uint8_t)alphabet[word & 63] : (uint8_t)'=';
    }
    result[*size] = 0;
    return result;
}

static collected run(const uint8_t *data, size_t length, const gm_pattern *patterns,
                     size_t pattern_count, size_t chunk, uint64_t base) {
    FILE *file = fixture(data, length);
    collected output = {0};
    uint64_t count = 999;
    CHECK(gm_search_base64_regions(file, patterns, pattern_count, chunk, base,
                                   collect, &output, &count) == GM_SCAN_OK);
    CHECK(count == (uint64_t)output.count);
    CHECK(fgetc(file) == EOF); /* File position is restored after the second pass. */
    CHECK(fclose(file) == 0);
    return output;
}

static void compare(const uint8_t *data, size_t length, const uint8_t *needle,
                    size_t needle_length, size_t chunk, uint64_t base) {
    size_t encoded_length = 0;
    uint8_t *encoded = encode(data, length, &encoded_length);
    uint8_t *wrapped = malloc(encoded_length + 2);
    CHECK(wrapped != NULL);
    wrapped[0] = '!';
    memcpy(wrapped + 1, encoded, encoded_length);
    wrapped[encoded_length + 1] = '!';
    const gm_pattern pattern = {needle, needle_length, GM_MORPH_RAW, GM_COMPARE_EXACT};
    const collected output = run(wrapped, encoded_length + 2, &pattern, 1, chunk, base);
    size_t found = 0;
    for(size_t i = 0; i < length; ++i) {
        if(needle_length > length - i || memcmp(data + i, needle, needle_length) != 0) continue;
        CHECK(found < output.count);
        const gm_base64_match *match = &output.matches[found++];
        CHECK(match->decoded.offset == (uint64_t)i);
        CHECK(match->decoded.length == needle_length);
        CHECK(match->decoded.morph == GM_MORPH_RAW);
        CHECK(match->region_offset == base + 1);
        CHECK(match->region_length == (uint64_t)encoded_length);
        CHECK(match->source_offset == base + 1 + (uint64_t)(i / 3) * 4);
        CHECK(match->source_length == (uint64_t)(((i + needle_length - 1) / 3 - i / 3) * 4 + 4));
    }
    CHECK(found == output.count);
    free(wrapped);
    free(encoded);
}

static void vectors(void) {
    static const char *const plain[] = {"f", "fo", "foo", "foob", "fooba", "foobar"};
    static const char *const encoded[] = {"Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"};
    for(size_t i = 0; i < sizeof(plain) / sizeof(plain[0]); ++i) {
        const gm_pattern pattern = {(const uint8_t *)plain[i], strlen(plain[i]), GM_MORPH_RAW, GM_COMPARE_EXACT};
        for(size_t chunk = 1; chunk <= 13; ++chunk) {
            const collected output = run((const uint8_t *)encoded[i], strlen(encoded[i]), &pattern, 1, chunk, 0);
            CHECK(output.count == 1);
            CHECK(output.matches[0].source_offset == 0);
            CHECK(output.matches[0].source_length == strlen(encoded[i]));
        }
    }
}

static void alignment(void) {
    const uint8_t needle[] = "abc";
    for(size_t prefix = 0; prefix < 9; ++prefix) {
        uint8_t data[16];
        memset(data, 'x', sizeof(data));
        memcpy(data + prefix, needle, 3);
        for(size_t chunk = 1; chunk < 12; ++chunk) compare(data, prefix + 5, needle, 3, chunk, 0);
    }
}

static void binary(void) {
    const uint8_t data[] = {0, 255, 0, 255, 0, 128, 254, 253};
    const uint8_t needle[] = {0, 255, 0};
    for(size_t chunk = 1; chunk < 16; ++chunk) compare(data, sizeof(data), needle, sizeof(needle), chunk, 0);
    for(unsigned int value = 0; value < 256; ++value) {
        const uint8_t byte = (uint8_t)value;
        compare(&byte, 1, &byte, 1, 1, 0);
    }
}

static void boundaries(void) {
    const uint8_t data[] = "abcdef--abc--f";
    const uint8_t needle[] = "abc";
    for(size_t chunk = 1; chunk <= 35; ++chunk) compare(data, sizeof(data) - 1, needle, 3, chunk, 0);
}

static void overlap(void) {
    const uint8_t data[] = "aaaaaaaaaaa";
    for(size_t length = 1; length < sizeof(data); ++length) {
        for(size_t chunk = 1; chunk < 12; ++chunk) compare(data, sizeof(data) - 1, data, length, chunk, 0);
    }
}

static void long_pattern(void) {
    uint8_t data[400];
    for(size_t i = 0; i < sizeof(data); ++i) data[i] = (uint8_t)(i % 251);
    for(size_t chunk = 1; chunk < 10; ++chunk) compare(data, sizeof(data), data + 40, 300, chunk, 0);
}

static void invalid_tokens(void) {
    static const char *const bad[] = {
        "Zg", "Zg=", "Zg===", "Zg==A", "Zg==Zg==", "Zh==", "Zm9=", "=Zg=",
        "====", "A===", "Zm9vA", "Zm9v=", "Zm9v=AAA", "Zm9v-A==", "Zm9v_A=="
    };
    const uint8_t needle[] = "f";
    const gm_pattern pattern = {needle, 1, GM_MORPH_RAW, GM_COMPARE_EXACT};
    for(size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        for(size_t chunk = 1; chunk < 9; ++chunk) {
            const collected output = run((const uint8_t *)bad[i], strlen(bad[i]), &pattern, 1, chunk, 0);
            CHECK(output.count == 0); /* Invalid suffix must also cancel earlier valid groups. */
        }
    }
    const uint8_t valid_after_bad[] = "Zm9vA!Zg==";
    CHECK(run(valid_after_bad, sizeof(valid_after_bad) - 1, &pattern, 1, 2, 0).count == 1);
}

static void case_sensitive(void) {
    const gm_pattern pattern = {(const uint8_t *)"abc", 3, GM_MORPH_RAW, GM_COMPARE_EXACT};
    CHECK(run((const uint8_t *)"YWJj!ywjJ", 9, &pattern, 1, 1, 0).count == 1);
}

static void mixed_patterns(void) {
    gm_morph_set morphs = {0};
    CHECK(gm_morph_generate((const uint8_t *)"abc", 3, GM_SELECT_RAW | GM_SELECT_TEXT,
                            &morphs, NULL) == GM_MORPH_OK);
    const uint8_t data[] = "YWJjIWEAYgBjACEAYQBiAGM="; /* abc! + LE abc + ! + BE abc */
    for(size_t chunk = 1; chunk < 20; ++chunk) {
        const collected output = run(data, sizeof(data) - 1, morphs.patterns, morphs.count, chunk, 0);
        CHECK(output.count == 4);
        CHECK(output.matches[0].decoded.morph == GM_MORPH_RAW);
        CHECK(output.matches[1].decoded.morph == GM_MORPH_UTF8);
        CHECK(output.matches[2].decoded.morph == GM_MORPH_UTF16_LE);
        CHECK(output.matches[2].decoded.offset == 4);
        CHECK(output.matches[3].decoded.morph == GM_MORPH_UTF16_BE);
        CHECK(output.matches[3].decoded.offset == 11);
    }
    gm_morph_set_free(&morphs);
}

static void comparison(void) {
    gm_morph_set morphs = {0};
    CHECK(gm_morph_generate((const uint8_t *)"kL", 2, GM_SELECT_HEX_TEXT, &morphs, NULL) == GM_MORPH_OK);
    const uint8_t data[] = "NkI0QyE2YjRj"; /* 6B4C!6b4c */
    CHECK(run(data, sizeof(data) - 1, morphs.patterns, morphs.count, 2, 0).count == 2);
    gm_morph_set_free(&morphs);
}

static void source_mapping(void) {
    const uint8_t data[] = "abcabcabcabc";
    for(size_t i = 0; i < 3; ++i) {
        for(size_t length = 1; length <= 7; ++length) {
            compare(data, sizeof(data) - 1, data + i, length, 3, UINT64_C(0x100000000));
        }
    }
}

static void high_offsets(void) {
    const gm_pattern pattern = {(const uint8_t *)"a", 1, GM_MORPH_RAW, GM_COMPARE_EXACT};
    const collected output = run((const uint8_t *)"YQ==", 4, &pattern, 1, 1, UINT64_MAX - 3);
    CHECK(output.count == 1);
    CHECK(output.matches[0].source_offset == UINT64_MAX - 3);
    CHECK(output.matches[0].source_length == 4);
}

static void offset_overflow(void) {
    const gm_pattern pattern = {(const uint8_t *)"a", 1, GM_MORPH_RAW, GM_COMPARE_EXACT};
    FILE *file = fixture((const uint8_t *)"YQ==", 4);
    uint64_t count = 99;
    CHECK(gm_search_base64_regions(file, &pattern, 1, 4, UINT64_MAX - 2, NULL, NULL, &count) == GM_SCAN_OFFSET_OVERFLOW);
    CHECK(count == 0);
    CHECK(fclose(file) == 0);
}

static void current_position(void) {
    const gm_pattern pattern = {(const uint8_t *)"a", 1, GM_MORPH_RAW, GM_COMPARE_EXACT};
    FILE *file = fixture((const uint8_t *)"ignore!YQ==", 11);
    CHECK(fseek(file, 7, SEEK_SET) == 0);
    collected output = {0};
    uint64_t count = 0;
    CHECK(gm_search_base64_regions(file, &pattern, 1, 3, 123, collect, &output, &count) == GM_SCAN_OK);
    CHECK(count == 1 && output.matches[0].source_offset == 123);
    CHECK(fclose(file) == 0);
}

static void no_sink(void) {
    const gm_pattern pattern = {(const uint8_t *)"aa", 2, GM_MORPH_RAW, GM_COMPARE_EXACT};
    FILE *file = fixture((const uint8_t *)"YWFh", 4);
    uint64_t count = 0;
    CHECK(gm_search_base64_regions(file, &pattern, 1, 1, 0, NULL, NULL, &count) == GM_SCAN_OK);
    CHECK(count == 2);
    CHECK(fclose(file) == 0);
}

static void invalid_arguments(void) {
    gm_pattern pattern = {(const uint8_t *)"a", 1, GM_MORPH_RAW, GM_COMPARE_EXACT};
    FILE *file = fixture(NULL, 0);
    uint64_t count = 99;
    gm_scan_options options = {.transform = {GM_XOR, 1}};
    CHECK(gm_search_encoded(file, &pattern, 1, 4, 0, NULL, NULL, &count, GM_STANDARD,
                            &options) == GM_SCAN_INVALID_ARGUMENT && count == 0);
    count = 99;
    CHECK(gm_search_base64_regions(NULL, &pattern, 1, 4, 0, NULL, NULL, &count) == GM_SCAN_INVALID_ARGUMENT && count == 0);
    CHECK(gm_search_base64_regions(file, NULL, 1, 4, 0, NULL, NULL, &count) == GM_SCAN_INVALID_ARGUMENT);
    CHECK(gm_search_base64_regions(file, &pattern, 0, 4, 0, NULL, NULL, &count) == GM_SCAN_INVALID_ARGUMENT);
    CHECK(gm_search_base64_regions(file, &pattern, 1, 0, 0, NULL, NULL, &count) == GM_SCAN_INVALID_ARGUMENT);
    CHECK(gm_search_base64_regions(file, &pattern, 1, 4, 0, NULL, NULL, NULL) == GM_SCAN_INVALID_ARGUMENT);
    pattern.comparison = (gm_comparison)77;
    CHECK(gm_search_base64_regions(file, &pattern, 1, 4, 0, NULL, NULL, &count) == GM_SCAN_INVALID_ARGUMENT);
    pattern.comparison = GM_COMPARE_EXACT;
    pattern.length = 0;
    CHECK(gm_search_base64_regions(file, &pattern, 1, 4, 0, NULL, NULL, &count) == GM_SCAN_INVALID_ARGUMENT);
    pattern.length = SIZE_MAX;
    CHECK(gm_search_base64_regions(file, &pattern, 1, 2, 0, NULL, NULL, &count) == GM_SCAN_INVALID_ARGUMENT);
    pattern.length = 1;
    pattern.bytes = NULL;
    CHECK(gm_search_base64_regions(file, &pattern, 1, 4, 0, NULL, NULL, &count) == GM_SCAN_INVALID_ARGUMENT);
    CHECK(fclose(file) == 0);
}

static uint32_t random_state = UINT32_C(0x01be628c);
static uint32_t random_value(void) {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

static void differential(void) {
    for(size_t trial = 0; trial < 180; ++trial) {
        uint8_t data[97];
        uint8_t needle[17];
        const size_t length = (size_t)(random_value() % 98);
        const size_t needle_length = 1 + (size_t)(random_value() % 17);
        for(size_t i = 0; i < length; ++i) data[i] = (uint8_t)(random_value() % 7);
        for(size_t i = 0; i < needle_length; ++i) needle[i] = (uint8_t)(random_value() % 7);
        if(trial % 2 == 0 && needle_length <= length) memcpy(data + length - needle_length, needle, needle_length);
        for(size_t chunk = 1; chunk <= 21; chunk += 4) compare(data, length, needle, needle_length, chunk, 0);
    }
}

static void dense_tokens(void) {
    uint8_t data[2500];
    for(size_t i = 0; i < sizeof(data); i += 5) memcpy(data + i, "YQ==!", 5);
    const gm_pattern pattern = {(const uint8_t *)"a", 1, GM_MORPH_RAW, GM_COMPARE_EXACT};
    const collected output = run(data, sizeof(data), &pattern, 1, 257, 0);
    CHECK(output.count == 500);
    for(size_t i = 0; i < output.count; ++i) CHECK(output.matches[i].source_offset == (uint64_t)(i * 5));
}

static void decoded_boundary(void) {
    const size_t length = 65550;
    uint8_t *data = malloc(length);
    CHECK(data != NULL);
    memset(data, 'x', length);
    memcpy(data + 65535, "abc", 3);
    compare(data, length, (const uint8_t *)"abc", 3, 65536, 0);
    free(data);
}

#ifndef _WIN32
static void nonseekable(void) {
    int descriptors[2];
    CHECK(pipe(descriptors) == 0);
    CHECK(close(descriptors[1]) == 0);
    FILE *file = fdopen(descriptors[0], "rb");
    CHECK(file != NULL);
    const gm_pattern pattern = {(const uint8_t *)"a", 1, GM_MORPH_RAW, GM_COMPARE_EXACT};
    uint64_t count = 0;
    CHECK(gm_search_base64_regions(file, &pattern, 1, 4, 0, NULL, NULL, &count) == GM_SCAN_SEEK_ERROR);
    CHECK(fclose(file) == 0);
}
#endif

int main(int argc, char **argv) {
    CHECK(argc == 3);
    fixture_path = argv[2];
    const char *name = argv[1];
#define CASE(test) if(strcmp(name, #test) == 0) { test(); return 0; }
    CASE(vectors) CASE(alignment) CASE(binary) CASE(boundaries) CASE(overlap)
    CASE(long_pattern) CASE(invalid_tokens) CASE(case_sensitive) CASE(mixed_patterns)
    CASE(comparison) CASE(source_mapping) CASE(high_offsets) CASE(offset_overflow)
    CASE(current_position) CASE(no_sink) CASE(invalid_arguments) CASE(differential)
    CASE(dense_tokens) CASE(decoded_boundary)
#ifndef _WIN32
    CASE(nonseekable)
#endif
#undef CASE
    CHECK(0);
    return 1;
}
