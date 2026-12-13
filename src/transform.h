/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef GREPMORPH_TRANSFORM_H
#define GREPMORPH_TRANSFORM_H

#include "grepmorph.h"

typedef enum { GM_UNCHANGED, GM_XOR, GM_ADD, GM_SUB } gm_operation;
typedef struct {
    gm_operation op;
    uint8_t value;
} gm_transform;

const char *gm_transform_name(gm_transform view);
bool gm_parse_transform(const char *arg, bool candidates, gm_transform *view);
/* Apply one byte operation to a private buffer, never the input stream. */
void gm_transform_bytes(gm_transform view, uint8_t *data, size_t length);
#endif
