/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef GREPMORPH_EVIDENCE_H
#define GREPMORPH_EVIDENCE_H

#include "base64.h"
#include "signatures.h"

typedef struct {
    uint64_t size;
    int64_t seconds;
    long nanoseconds;
} gm_stamp;

bool gm_stamp_file(FILE *stream, gm_stamp *stamp);
bool gm_unchanged(FILE *stream, const gm_stamp *before);
bool gm_read_at(FILE *stream, uint64_t pos, uint8_t *data, size_t length);
void gm_print_path(FILE *out, const char *path);
void gm_print_ascii(const uint8_t *data, size_t length);
void gm_print_hex(const uint8_t *data, size_t length);

typedef struct {
    FILE *stream;
    gm_stamp before;
    const char *path, *query;
    size_t radius, gap;
    gm_transform transform;
    const gm_signature *signature;
} gm_evidence;

bool gm_show_match(const gm_evidence *input, const gm_match *match, const gm_base64_match *token);
#endif
