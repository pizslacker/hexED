/*
 * hexed
 * Copyright (C) k!M/pizslacker 2026
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#include "hexed.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static size_t parse_hex_pattern(const char *str, uint8_t *out, size_t max_out) {
    size_t count = 0;
    int high = -1;

    for (size_t i = 0; str[i] != '\0'; i++) {
        if (isspace((unsigned char)str[i])) continue;
        int v = hex_val(str[i]);
        if (v < 0) return 0; /* Invalid hex character */

        if (high < 0) {
            high = v;
        } else {
            if (count >= max_out) break;
            out[count++] = (uint8_t)((high << 4) | v);
            high = -1;
        }
    }
    if (high >= 0) return 0; /* Odd number of nibbles */
    return count;
}

bool search_find_next(const hexed_state_t *st, const char *query, size_t start_offset, size_t *match_out) {
    if (!st->data || st->size == 0 || !query || query[0] == '\0') return false;

    uint8_t needle[256];
    size_t needle_len = 0;

    if (strncmp(query, "hex:", 4) == 0) {
        needle_len = parse_hex_pattern(query + 4, needle, sizeof(needle));
        if (needle_len == 0) return false;
    } else {
        needle_len = strlen(query);
        if (needle_len > sizeof(needle)) needle_len = sizeof(needle);
        memcpy(needle, query, needle_len);
    }

    if (needle_len > st->size) return false;

    uint8_t win[256];

    /* Search from start_offset to EOF, then wrap around from 0 */
    for (size_t step = 0; step < st->size; step++) {
        size_t pos = (start_offset + step) % st->size;
        if (pos + needle_len <= st->size) {
            if (!st->is_mmap || st->patch_count == 0) {
                if (memcmp(st->data + pos, needle, needle_len) == 0) {
                    *match_out = pos;
                    return true;
                }
            } else {
                buf_read_slice(st, pos, win, needle_len);
                if (memcmp(win, needle, needle_len) == 0) {
                    *match_out = pos;
                    return true;
                }
            }
        }
    }
    return false;
}