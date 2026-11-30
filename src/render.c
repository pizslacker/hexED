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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    char  *b;
    size_t len;
    size_t cap;
} abuf_t;

int render_addr_digits(size_t file_size) {
    uint64_t sz = (uint64_t)file_size;
    if (sz > 0xFFFFFFFFFFFFULL) return 16; /* > 256 TB */
    if (sz > 0xFFFFFFFFULL)     return 12; /* > 4 GB   */
    return 8;
}

static void ab_append(abuf_t *ab, const char *s, size_t len) {
    if (ab->len + len > ab->cap) {
        size_t new_cap = ab->cap ? ab->cap * 2 : 8192;
        while (new_cap < ab->len + len) new_cap *= 2;
        char *tmp = realloc(ab->b, new_cap);
        if (!tmp) return;
        ab->b = tmp;
        ab->cap = new_cap;
    }
    memcpy(ab->b + ab->len, s, len);
    ab->len += len;
}

static void ab_str(abuf_t *ab, const char *s) {
    ab_append(ab, s, strlen(s));
}

static const char *tag_ansi_color(byte_tag_t tag) {
    switch (tag) {
        case TAG_ELF_HEADER:    return "\033[36m";   /* Cyan */
        case TAG_MBR_CODE:      return "\033[34m";   /* Blue */
        case TAG_MBR_PARTITION: return "\033[35m";   /* Magenta */
        case TAG_MBR_SIG:       return "\033[32m";   /* Green */
        case TAG_GPT_HEADER:    return "\033[1;36m"; /* Bright Cyan */
        case TAG_GPT_ENTRY:     return "\033[1;35m"; /* Bright Magenta */
        case TAG_MOD_TITLE:     return "\033[33m";   /* Yellow */
        case TAG_MOD_MAGIC:     return "\033[32m";   /* Green */
        default:                return "";
    }
}

static void render_splash_screen(abuf_t *ab, int grid_rows, int screen_cols) {
    static const char *logo[] = {
        " _                 ______ _____  ",
        "| |               |  ____|  __ \\ ",
        "| |__   _____  __ | |__  | |  | |",
        "| '_ \\ / _ \\ \\/ / |  __| | |  | |",
        "| | | |  __/>  <  | |____| |__| |",
        "|_| |_|\\___/_/\\_\\ |______|_____/ "
    };
    const int logo_lines = (int)(sizeof(logo) / sizeof(logo[0]));

    char ver_line[64];
    snprintf(ver_line, sizeof(ver_line), "hexED v%s -- zero-dependency C99 hex editor", HEXED_VERSION);
    const char *hint1 = "Usage: hexed [-r] <file> [+OFFSET]";
    const char *hint2 = "Press Insert to start a new buffer  |  Ctrl+Q to quit";

    /* Total splash block height: 6 logo + 1 blank + 1 version + 1 blank + 2 hints = 11 */
    const int total_h = logo_lines + 5;
    int start_row = (grid_rows - total_h) / 2;
    if (start_row < 0) start_row = 0;

    for (int r = 0; r < grid_rows; r++) {
        int rel = r - start_row;
        const char *text = NULL;
        const char *color = "\033[0m";

        if (rel >= 0 && rel < logo_lines) {
            text = logo[rel];
            color = "\033[1;36m"; /* Bright Cyan */
        } else if (rel == logo_lines + 1) {
            text = ver_line;
            color = "\033[1;37m"; /* Bright White */
        } else if (rel == logo_lines + 3) {
            text = hint1;
            color = "\033[90m";   /* Dim Gray */
        } else if (rel == logo_lines + 4) {
            text = hint2;
            color = "\033[33m";   /* Yellow */
        }

        if (text) {
            int tlen = (int)strlen(text);
            int pad = (screen_cols - tlen) / 2;
            if (pad < 0) pad = 0;
            for (int p = 0; p < pad; p++) ab_str(ab, " ");
            ab_str(ab, color);
            if (tlen > screen_cols) tlen = screen_cols;
            ab_append(ab, text, (size_t)tlen);
            ab_str(ab, "\033[0m\033[K\r\n");
        } else {
            ab_str(ab, "\033[90m~\033[0m\033[K\r\n");
        }
    }
}

void render_refresh_screen(hexed_state_t *st) {
    int addr_digits = render_addr_digits(st->size);
    int min_cols_16 = 78 + (addr_digits - 8);
    st->bytes_per_row = (st->screen_cols < min_cols_16) ? 8 : 16;

    /* Reserve 1 row top header + 4 rows bottom inspector/status */
    int grid_rows = st->screen_rows - 5;
    if (grid_rows < 1) grid_rows = 1;

    /* Clamp cursor and adjust viewport scroll */
    if (st->size > 0 && st->cursor >= st->size) {
        st->cursor = st->size - 1;
    } else if (st->size == 0) {
        st->cursor = 0;
    }

    size_t cursor_row = st->cursor / st->bytes_per_row;
    size_t top_row = st->row_offset / st->bytes_per_row;
    if (cursor_row < top_row) {
        top_row = cursor_row;
    } else if (cursor_row >= top_row + (size_t)grid_rows) {
        top_row = cursor_row - (size_t)grid_rows + 1;
    }
    st->row_offset = top_row * st->bytes_per_row;

    abuf_t ab = { NULL, 0, 0 };
    ab_str(&ab, "\033[H"); /* Move cursor home */

    /* 1. Top Header Bar */
    char header[256];
    const char *fname = st->filename ? st->filename : "[No Name]";
    snprintf(header, sizeof(header),
             " hexED v%s | %s%s%s%s | %zu bytes (0x%zX) | %s | %s ",
             HEXED_VERSION,
             fname,
             st->modified ? " [+]" : "",
             st->read_only ? " [RO]" : "",
             st->is_block_dev ? " [BLK]" : (st->is_mmap ? " [MMAP]" : ""),
             st->size, st->size,
             st->mode == EDIT_MODE_OVERWRITE ? "OVR" : "INS",
             st->focus == EDIT_FOCUS_HEX ? "HEX" : "ASCII");

    ab_str(&ab, "\033[7m");
    int hlen = (int)strlen(header);
    if (hlen > st->screen_cols) hlen = st->screen_cols;
    ab_append(&ab, header, (size_t)hlen);
    for (int i = hlen; i < st->screen_cols; i++) ab_str(&ab, " ");
    ab_str(&ab, "\033[0m\033[K\r\n");

    /* 2. Splash Screen (when no file is loaded and buffer is empty) or Hex + ASCII Grid */
    if (!st->filename && st->size == 0) {
        render_splash_screen(&ab, grid_rows, st->screen_cols);
    } else {
        for (int r = 0; r < grid_rows; r++) {
            size_t row_addr = st->row_offset + (size_t)r * st->bytes_per_row;
            if (row_addr >= st->size && !(row_addr == 0 && st->size == 0)) {
                ab_str(&ab, "\033[90m~\033[0m\033[K\r\n");
                continue;
            }

            char addr_buf[40];
            snprintf(addr_buf, sizeof(addr_buf), "\033[90m%0*zX:\033[0m ", addr_digits, row_addr);
            ab_str(&ab, addr_buf);

            /* Hex Columns */
            for (size_t c = 0; c < st->bytes_per_row; c++) {
                if (c == st->bytes_per_row / 2) ab_str(&ab, " ");
                size_t idx = row_addr + c;
                if (idx < st->size) {
                    uint8_t b = buf_read_byte(st, idx);
                    bool is_cur = (idx == st->cursor);
                    bool is_dirty = buf_is_dirty(st, idx);
                    byte_tag_t tag = inspect_tag_byte(st, idx, NULL);

                    char hex_pair[4];
                    snprintf(hex_pair, sizeof(hex_pair), "%02X", b);

                    if (is_cur && st->focus == EDIT_FOCUS_HEX) {
                        /* Highlight active nibble in reverse-bold, companion nibble underlined */
                        if (st->nibble_idx == 0) {
                            ab_str(&ab, "\033[1;7m");
                            ab_append(&ab, &hex_pair[0], 1);
                            ab_str(&ab, "\033[0;4m");
                            ab_append(&ab, &hex_pair[1], 1);
                            ab_str(&ab, "\033[0m ");
                        } else {
                            ab_str(&ab, "\033[4m");
                            ab_append(&ab, &hex_pair[0], 1);
                            ab_str(&ab, "\033[0;1;7m");
                            ab_append(&ab, &hex_pair[1], 1);
                            ab_str(&ab, "\033[0m ");
                        }
                    } else if (is_cur) {
                        ab_str(&ab, "\033[4m");
                        ab_append(&ab, hex_pair, 2);
                        ab_str(&ab, "\033[0m ");
                    } else if (is_dirty) {
                        ab_str(&ab, "\033[1;33m");
                        ab_append(&ab, hex_pair, 2);
                        ab_str(&ab, "\033[0m ");
                    } else if (tag != TAG_NONE) {
                        ab_str(&ab, tag_ansi_color(tag));
                        ab_append(&ab, hex_pair, 2);
                        ab_str(&ab, "\033[0m ");
                    } else {
                        ab_append(&ab, hex_pair, 2);
                        ab_str(&ab, " ");
                    }
                } else {
                    ab_str(&ab, "   ");
                }
            }

            ab_str(&ab, "\033[90m|\033[0m");

            /* ASCII Gutter */
            for (size_t c = 0; c < st->bytes_per_row; c++) {
                size_t idx = row_addr + c;
                if (idx < st->size) {
                    uint8_t b = buf_read_byte(st, idx);
                    char ch = isprint(b) ? (char)b : '.';
                    bool is_cur = (idx == st->cursor);
                    bool is_dirty = buf_is_dirty(st, idx);

                    if (is_cur && st->focus == EDIT_FOCUS_ASCII) {
                        ab_str(&ab, "\033[1;7m");
                        ab_append(&ab, &ch, 1);
                        ab_str(&ab, "\033[0m");
                    } else if (is_cur) {
                        ab_str(&ab, "\033[4m");
                        ab_append(&ab, &ch, 1);
                        ab_str(&ab, "\033[0m");
                    } else if (is_dirty) {
                        ab_str(&ab, "\033[1;33m");
                        ab_append(&ab, &ch, 1);
                        ab_str(&ab, "\033[0m");
                    } else if (!isprint(b)) {
                        ab_str(&ab, "\033[90m.\033[0m");
                    } else {
                        ab_append(&ab, &ch, 1);
                    }
                } else {
                    ab_str(&ab, " ");
                }
            }
            ab_str(&ab, "\033[90m|\033[0m\033[K\r\n");
        }
    }

    /* 3. Live Data Inspector Footer (3 lines) */
    inspector_values_t iv;
    inspect_at(st, st->cursor, &iv);
    const char *tag_desc = NULL;
    inspect_tag_byte(st, st->cursor, &tag_desc);

    char line1[256];
    snprintf(line1, sizeof(line1),
             "\033[7m Offset: 0x%0*zX (%zu) | Endian: %s (Ctrl+E) | %s \033[0m\033[K\r\n",
             addr_digits, st->cursor, st->cursor,
             st->endian == ENDIAN_LITTLE ? "LE" : "BE",
             tag_desc ? tag_desc : "Raw Data");
    ab_str(&ab, line1);

    char line2[256];
    if (iv.avail >= 4) {
        snprintf(line2, sizeof(line2),
                 " u8:%-3u i8:%-4d | u16:%-5u i16:%-6d | u32:%-10u i32:%-11d | f32:%.4g\033[K\r\n",
                 iv.u8, iv.i8, iv.u16, iv.i16, iv.u32, iv.i32, (double)iv.f32);
    } else if (iv.avail >= 2) {
        snprintf(line2, sizeof(line2),
                 " u8:%-3u i8:%-4d | u16:%-5u i16:%-6d | u32:N/A | i32:N/A\033[K\r\n",
                 iv.u8, iv.i8, iv.u16, iv.i16);
    } else if (iv.avail == 1) {
        snprintf(line2, sizeof(line2),
                 " u8:%-3u i8:%-4d | u16:N/A | u32:N/A\033[K\r\n",
                 iv.u8, iv.i8);
    } else {
        snprintf(line2, sizeof(line2), " [EOF - Empty Buffer]\033[K\r\n");
    }
    ab_str(&ab, line2);

    char line3[256];
    if (iv.avail >= 8) {
        snprintf(line3, sizeof(line3),
                 " u64:%-20llu | bits:%s | %s\033[K",
                 (unsigned long long)iv.u64, iv.bits,
                 st->status_msg[0] ? st->status_msg : "^S Save  ^Q Quit  ^Z Undo  ^G Goto  / Find  Tab Focus");
    } else {
        snprintf(line3, sizeof(line3),
                 " u64:N/A | bits:%s | %s\033[K",
                 iv.bits,
                 st->status_msg[0] ? st->status_msg : "^S Save  ^Q Quit  ^Z Undo  ^G Goto  / Find  Tab Focus");
    }
    ab_str(&ab, line3);

    ssize_t unused = write(STDOUT_FILENO, ab.b, ab.len);
    (void)unused;
    free(ab.b);
}