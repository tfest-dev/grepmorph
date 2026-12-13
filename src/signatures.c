/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "signatures.h"
#include "evidence.h"
#include "input.h"
#include "morph.h"

#include <stdlib.h>
#include <string.h>

void gm_free_signatures(gm_database *db) {
    if(!db) return;
    for(size_t i = 0; i < db->count; ++i) free(db->entries[i].bytes);
    free(db->text);
    free(db);
}

/* Retain the fields in the database buffer, one pattern per distinct name.
 * Identical bytes may have different meanings or location constraints. */
static bool add_rule(gm_database *db, char *line) {
    if(db->count == GM_MAX_SIGNATURES) return false;
    char *field[6] = {line};
    for(size_t i = 1; i < 6; ++i) {
        char *bar = strchr(field[i - 1], '|');
        if(!bar) return false;
        *bar = 0;
        field[i] = bar + 1;
    }
    const char *name = field[0], *category = field[1], *source = field[5];
    const char *allowed = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-";
    if(!*name || strlen(name) > 64 || name[strspn(name, allowed)] ||
       (strcmp(category, "format") && strcmp(category, "algorithm") && strcmp(category, "data")) ||
       strchr(source, '|') || !source[strspn(source, " ")]) return false;
    for(size_t i = 0; i < db->count; ++i)
        if(!strcmp(db->entries[i].name, name)) return false;

    gm_signature rule = {.name = name, .category = category, .provenance = source,
                         .fixed = strcmp(field[2], "*") != 0};
    if((rule.fixed && !gm_parse_uint(field[2], &rule.offset)) ||
       !gm_parse_uint(field[3], &rule.alignment) || !rule.alignment ||
       rule.alignment > 4096 || (rule.alignment & (rule.alignment - 1)) ||
       rule.offset % rule.alignment) return false;
    size_t length = 0;
    rule.bytes = gm_parse_digits(field[4], &length, false);
    if(!rule.bytes || length > 128 || rule.offset > UINT64_MAX - (length - 1)) {
        free(rule.bytes);
        return false;
    }
    db->entries[db->count] = rule;
    db->patterns[db->count++] = (gm_pattern){rule.bytes, length, GM_MORPH_RAW, GM_COMPARE_EXACT};
    return true;
}

static bool parse_rules(gm_database *db, size_t size, size_t *line) {
    char *start = db->text;
    *line = 1;
    for(size_t i = 0; i <= size; ++i) {
        char *p = db->text + i;
        if(i != size && *p != '\n') {
            if(*p == '\r' && i + 1 < size && p[1] == '\n') continue;
            unsigned char byte = (unsigned char)*p;
            if(byte < ' ' || byte > '~' || p - start >= 1024) return false;
            continue;
        }
        if(p != start && p[-1] == '\r') p[-1] = 0;
        *p = 0;
        if(*start && *start != '#' && !add_rule(db, start)) return false;
        start = p + 1;
        ++*line;
    }
    *line = 0;
    return db->count != 0;
}

gm_database *gm_load_signatures(const char *path, size_t *line) {
    *line = 0;
    FILE *stream = gm_open_regular_file(path);
    if(!stream) return NULL;
    gm_stamp stamp = {0};
    gm_database *db = calloc(1, sizeof(*db));
    bool ok = db && gm_stamp_file(stream, &stamp) && stamp.size && stamp.size <= 131072;
    if(ok) {
        size_t size = (size_t)stamp.size;
        db->text = malloc(size + 1);
        ok = db->text && gm_read_at(stream, 0, (uint8_t *)db->text, size) &&
             gm_unchanged(stream, &stamp) && parse_rules(db, size, line);
    }
    if(fclose(stream) || !ok) {
        gm_free_signatures(db);
        return NULL;
    }
    return db;
}
