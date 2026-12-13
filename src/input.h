/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef GREPMORPH_INPUT_H
#define GREPMORPH_INPUT_H

#include "grepmorph.h"

/* Parse a non-empty argument. Return the decoded byte length on
 * success. The caller owns the returned bytes. NULL means invalid or no memory. */
uint8_t *gm_parse_digits(const char *query, size_t *length, bool binary);
uint8_t *gm_parse_decimal(const char *query, size_t *length);
uint8_t *gm_parse_escaped(const char *query, size_t *length);
#endif
