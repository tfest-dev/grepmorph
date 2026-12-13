/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "transform.h"
#include "morph.h"

#include <string.h>

const char *gm_transform_name(gm_transform view) {
    switch(view.op) {
        case GM_XOR: return "xor";
        case GM_ADD: return "add";
        case GM_SUB: return "sub";
        default: return "file";
    }
}

bool gm_parse_transform(const char *arg, bool candidates, gm_transform *view) {
    gm_operation op;
    if(!strncmp(arg, "xor", 3)) op = GM_XOR;
    else if(!strncmp(arg, "add", 3)) op = GM_ADD;
    else if(!strncmp(arg, "sub", 3)) op = GM_SUB;
    else return false;
    uint64_t value = 0;
    if(candidates) {
        if(arg[3]) return false;
    } else if(arg[3] != ':' || !gm_parse_uint(arg + 4, &value) || value > 255) return false;
    *view = (gm_transform){op, (uint8_t)value};
    return true;
}

void gm_transform_bytes(gm_transform view, uint8_t *data, size_t length) {
    if(view.op == GM_UNCHANGED) return;
    if(view.op == GM_XOR) {
        for(size_t i = 0; i < length; ++i) data[i] ^= view.value;
    } else {
        int delta = view.op == GM_ADD ? view.value : -(int)view.value;
        for(size_t i = 0; i < length; ++i) data[i] = (uint8_t)(data[i] + delta);
    }
}
