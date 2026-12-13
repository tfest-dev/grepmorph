/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef GREPMORPH_SIGNATURES_H
#define GREPMORPH_SIGNATURES_H

#include "grepmorph.h"

#define GM_MAX_SIGNATURES 128

typedef struct {
    const char *name, *category, *provenance;
    uint8_t *bytes;
    uint64_t offset, alignment;
    bool fixed;
} gm_signature;

typedef struct {
    char *text;
    gm_signature entries[GM_MAX_SIGNATURES];
    gm_pattern patterns[GM_MAX_SIGNATURES];
    size_t count;
} gm_database;

/* Load the entire rule set before opening a target. On failure line is
 * one-based for a malformed row or zero for a database-level problem. */
gm_database *gm_load_signatures(const char *path, size_t *line);
void gm_free_signatures(gm_database *db);
#endif
