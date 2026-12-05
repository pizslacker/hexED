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
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>

static volatile sig_atomic_t resize_pending = 0;

static void handle_sigwinch(int sig) {
    (void)sig;
    resize_pending = 1;
}

static int parse_hex_digit(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void handle_mouse_click(hexed_state_t *st, int mx, int my) {
    /* Row 1 is header; grid starts at row 2 (1-based terminal coords) */
    int grid_rows = st->screen_rows - 5;
    if (my < 2 || my >= 2 + grid_rows) return;

    size_t clicked_row = (size_t)(my - 2);
    size_t row_base = st->row_offset + clicked_row * st->bytes_per_row;
    if (row_base >= st->size) return;

    /* Address prefix is "00000000: " -> 10 chars (1-based col 11 is byte 0) */
    int addr_digits = render_addr_digits(st->size);
    int hex_start = addr_digits + 3;
    int half = (int)(st->bytes_per_row / 2);
    int hex_width = (int)st->bytes_per_row * 3 + 1; /* +1 for center gap */
    int ascii_start = hex_start + hex_width + 1;    /* +1 for '|' separator */

    if (mx >= hex_start && mx < hex_start + hex_width) {
        int rel = mx - hex_start;
        if (rel == half * 3) return; /* Clicked center gap */
        if (rel > half * 3) rel--;
        size_t col = (size_t)(rel / 3);
        if (col < st->bytes_per_row && row_base + col < st->size) {
            st->cursor = row_base + col;
            st->nibble_idx = (uint8_t)(rel % 3 == 1 ? 1 : 0);
            st->focus = EDIT_FOCUS_HEX;
        }
    } else if (mx >= ascii_start && mx < ascii_start + (int)st->bytes_per_row) {
        size_t col = (size_t)(mx - ascii_start);
        if (row_base + col < st->size) {
            st->cursor = row_base + col;
            st->nibble_idx = 0;
            st->focus = EDIT_FOCUS_ASCII;
        }
    }
}

static void print_usage(const char *prog) {
    fprintf(stderr, "Usage: %s [-r] [-v] [<file> [+OFFSET]]\n", prog);
}

int main(int argc, char **argv) {
    const char *filepath = NULL;
    size_t start_offset = 0;
    bool force_ro = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--version") == 0) {
            printf("hexed %s\n"
                "Written by k!M (pizslacker)\n",
                HEXED_VERSION);
            return 0;
        }
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "-r") == 0) {
            force_ro = true;
        } else if (argv[i][0] == '+') {
            char *end = NULL;
            unsigned long long val = strtoull(argv[i] + 1, &end, 0);
            if (end && *end == '\0') {
                start_offset = (size_t)val;
            }
        } else if (!filepath) {
            filepath = argv[i];
        } else {
            print_usage(argv[0]);
            return 1;
        }
    }

    hexed_state_t st;
    if (!buf_init(&st)) {
        fprintf(stderr, "hexed: memory allocation failed\n");
        return 1;
    }

    if (!filepath) {
        if (!isatty(STDIN_FILENO)) {
            /* Drain piped binary data from stdin before switching stdin to /dev/tty */
            if (!buf_load_stream(&st, STDIN_FILENO)) {
                fprintf(stderr, "hexed: failed reading from stdin: %s\n", strerror(errno));
                buf_free(&st);
                return 1;
            }

            int tty_fd = open("/dev/tty", O_RDONLY);
            if (tty_fd < 0) {
                fprintf(stderr, "hexed: cannot open /dev/tty for interactive input: %s\n",
                        strerror(errno));
                buf_free(&st);
                return 1;
            }
            if (dup2(tty_fd, STDIN_FILENO) < 0) {
                fprintf(stderr, "hexed: dup2(/dev/tty) failed: %s\n", strerror(errno));
                close(tty_fd);
                buf_free(&st);
                return 1;
            }
            close(tty_fd);

            if (st.size > 0) {
                st.cursor = (start_offset < st.size) ? start_offset : st.size - 1;
            }
            snprintf(st.status_msg, sizeof(st.status_msg),
                     "Loaded %zu bytes from stdin (Ctrl+S to Save As).", st.size);
        } else {
            /* Interactive launch with no file: show centered splash screen */
            st.cursor = 0;
        }
        if (force_ro) st.read_only = true;
    } else {
        if (!buf_load_file(&st, filepath)) {
            fprintf(stderr, "hexed: cannot open '%s': %s\n", filepath, strerror(errno));
            buf_free(&st);
            return 1;
        }
        if (force_ro) st.read_only = true;
        if (st.size > 0) {
            st.cursor = (start_offset < st.size) ? start_offset : st.size - 1;
        }
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_sigwinch;
    sigaction(SIGWINCH, &sa, NULL);

    if (!term_enable_raw_mode()) {
        fprintf(stderr, "hexed: failed to initialize terminal raw mode\n");
        buf_free(&st);
        return 1;
    }

    term_get_window_size(&st.screen_rows, &st.screen_cols);

    char last_search[128] = {0};
    int quit_confirm = 0;

    while (1) {
        if (resize_pending) {
            resize_pending = 0;
            term_get_window_size(&st.screen_rows, &st.screen_cols);
        }

        render_refresh_screen(&st);

        input_event_t ev = term_read_event();
        if (ev.key == KEY_NULL) continue;

        if (ev.key != KEY_CTRL_Q) quit_confirm = 0;

        switch (ev.key) {
            case KEY_CTRL_Q:
                if (st.modified && quit_confirm == 0) {
                    snprintf(st.status_msg, sizeof(st.status_msg),
                             "Unsaved changes! Press Ctrl+Q again to quit.");
                    quit_confirm = 1;
                } else {
                    goto cleanup;
                }
                break;

            case KEY_CTRL_S:
                if (st.read_only) {
                    snprintf(st.status_msg, sizeof(st.status_msg), "File is read-only.");
                } else {
                    if (!st.filename) {
                        char save_path[256];
                        if (!term_prompt(&st, "Save as: ", save_path, sizeof(save_path))) {
                            snprintf(st.status_msg, sizeof(st.status_msg), "Save cancelled.");
                            break;
                        }
                        st.filename = strdup(save_path);
                        if (!st.filename) {
                            snprintf(st.status_msg, sizeof(st.status_msg), "Out of memory.");
                            break;
                        }
                    }

                    if (buf_save_atomic(&st)) {
                        snprintf(st.status_msg, sizeof(st.status_msg),
                                 "Saved %zu bytes atomically.", st.size);
                    } else {
                        snprintf(st.status_msg, sizeof(st.status_msg),
                                 "Save failed: %s", strerror(errno));
                    }
                }
                break;

            case KEY_CTRL_Z:
                if (buf_undo(&st)) {
                    snprintf(st.status_msg, sizeof(st.status_msg), "Undid edit.");
                }
                break;

            case KEY_CTRL_R:
                if (buf_redo(&st)) {
                    snprintf(st.status_msg, sizeof(st.status_msg), "Redid edit.");
                }
                break;

            case KEY_CTRL_E:
                st.endian = (st.endian == ENDIAN_LITTLE) ? ENDIAN_BIG : ENDIAN_LITTLE;
                break;

            case KEY_TAB:
                st.focus = (st.focus == EDIT_FOCUS_HEX) ? EDIT_FOCUS_ASCII : EDIT_FOCUS_HEX;
                st.nibble_idx = 0;
                break;

            case KEY_INSERT:
                if (st.is_mmap) {
                    snprintf(st.status_msg, sizeof(st.status_msg),
                             "Insert mode disabled for mmap files (>64 MB).");
                } else {
                    st.mode = (st.mode == EDIT_MODE_OVERWRITE) ? EDIT_MODE_INSERT : EDIT_MODE_OVERWRITE;
                }
                break;

            case KEY_CTRL_G: {
                char input[64];
                if (term_prompt(&st, "Goto offset (hex 0x.. or dec): ", input, sizeof(input))) {
                    char *end = NULL;
                    unsigned long long target = strtoull(input, &end, 0);
                    if (end && *end == '\0' && st.size > 0) {
                        st.cursor = (target < st.size) ? (size_t)target : st.size - 1;
                        st.nibble_idx = 0;
                    } else {
                        snprintf(st.status_msg, sizeof(st.status_msg), "Invalid offset.");
                    }
                }
                break;
            }

            case '/': {
                char query[128];
                if (term_prompt(&st, "Find (ASCII or hex:AA BB): ", query, sizeof(query))) {
                    snprintf(last_search, sizeof(last_search), "%s", query);
                    size_t found = 0;
                    size_t start = (st.size > 0) ? (st.cursor + 1) % st.size : 0;
                    if (search_find_next(&st, last_search, start, &found)) {
                        st.cursor = found;
                        st.nibble_idx = 0;
                        snprintf(st.status_msg, sizeof(st.status_msg), "Match at 0x%zX", found);
                    } else {
                        snprintf(st.status_msg, sizeof(st.status_msg), "Pattern not found.");
                    }
                }
                break;
            }

            case 'n':
                if (st.focus == EDIT_FOCUS_HEX && last_search[0] != '\0') {
                    size_t found = 0;
                    size_t start = (st.size > 0) ? (st.cursor + 1) % st.size : 0;
                    if (search_find_next(&st, last_search, start, &found)) {
                        st.cursor = found;
                        st.nibble_idx = 0;
                        snprintf(st.status_msg, sizeof(st.status_msg), "Match at 0x%zX", found);
                    } else {
                        snprintf(st.status_msg, sizeof(st.status_msg), "Pattern not found.");
                    }
                } else {
                    goto handle_printable;
                }
                break;

            case KEY_ARROW_LEFT:
                if (st.focus == EDIT_FOCUS_HEX && st.nibble_idx == 1) {
                    st.nibble_idx = 0;
                } else if (st.cursor > 0) {
                    st.cursor--;
                    st.nibble_idx = (st.focus == EDIT_FOCUS_HEX) ? 1 : 0;
                }
                break;

            case KEY_ARROW_RIGHT:
                if (st.focus == EDIT_FOCUS_HEX && st.nibble_idx == 0) {
                    st.nibble_idx = 1;
                } else if (st.cursor + 1 < st.size) {
                    st.cursor++;
                    st.nibble_idx = 0;
                }
                break;

            case KEY_ARROW_UP:
                if (st.cursor >= st.bytes_per_row) {
                    st.cursor -= st.bytes_per_row;
                }
                break;

            case KEY_ARROW_DOWN:
                if (st.cursor + st.bytes_per_row < st.size) {
                    st.cursor += st.bytes_per_row;
                } else if (st.size > 0) {
                    st.cursor = st.size - 1;
                }
                break;

            case KEY_HOME:
                st.cursor = (st.cursor / st.bytes_per_row) * st.bytes_per_row;
                st.nibble_idx = 0;
                break;

            case KEY_END: {
                size_t row_end = ((st.cursor / st.bytes_per_row) + 1) * st.bytes_per_row - 1;
                st.cursor = (row_end < st.size) ? row_end : (st.size > 0 ? st.size - 1 : 0);
                st.nibble_idx = 0;
                break;
            }

            case KEY_PAGE_UP: {
                size_t page = (size_t)(st.screen_rows - 5) * st.bytes_per_row;
                st.cursor = (st.cursor > page) ? st.cursor - page : 0;
                st.nibble_idx = 0;
                break;
            }

            case KEY_PAGE_DOWN: {
                size_t page = (size_t)(st.screen_rows - 5) * st.bytes_per_row;
                if (st.cursor + page < st.size) {
                    st.cursor += page;
                } else if (st.size > 0) {
                    st.cursor = st.size - 1;
                }
                st.nibble_idx = 0;
                break;
            }

            case KEY_DEL:
                if (st.mode == EDIT_MODE_INSERT && !st.read_only && st.size > 0) {
                    buf_delete_byte(&st, st.cursor);
                    if (st.cursor >= st.size && st.size > 0) st.cursor = st.size - 1;
                    st.nibble_idx = 0;
                }
                break;

            case KEY_MOUSE_CLICK:
                handle_mouse_click(&st, ev.mouse_x, ev.mouse_y);
                break;

            default:
            handle_printable:
                if (st.read_only) {
                    if (ev.key >= 32 && ev.key <= 126) {
                        snprintf(st.status_msg, sizeof(st.status_msg), "Read-only mode.");
                    }
                    break;
                }

                if (st.focus == EDIT_FOCUS_HEX) {
                    int nib = parse_hex_digit(ev.key);
                    if (nib >= 0) {
                        st.status_msg[0] = '\0';
                        if (st.mode == EDIT_MODE_INSERT && st.nibble_idx == 0) {
                            uint8_t new_b = (uint8_t)(nib << 4);
                            if (buf_insert_byte(&st, st.cursor, new_b)) {
                                st.nibble_idx = 1;
                            }
                        } else if (st.size > 0) {
                            uint8_t cur_b = st.data[st.cursor];
                            uint8_t new_b = (st.nibble_idx == 0)
                                ? (uint8_t)((nib << 4) | (cur_b & 0x0F))
                                : (uint8_t)((cur_b & 0xF0) | nib);
                            if (buf_write_byte(&st, st.cursor, new_b)) {
                                if (st.nibble_idx == 0) {
                                    st.nibble_idx = 1;
                                } else {
                                    st.nibble_idx = 0;
                                    if (st.cursor + 1 < st.size) st.cursor++;
                                }
                            }
                        }
                    }
                } else if (st.focus == EDIT_FOCUS_ASCII) {
                    if (ev.key >= 32 && ev.key <= 126) {
                        st.status_msg[0] = '\0';
                        bool ok = (st.mode == EDIT_MODE_INSERT)
                            ? buf_insert_byte(&st, st.cursor, (uint8_t)ev.key)
                            : buf_write_byte(&st, st.cursor, (uint8_t)ev.key);
                        if (ok && st.cursor + 1 < st.size) {
                            st.cursor++;
                        }
                    }
                }
                break;
        }
    }

cleanup:
    term_disable_raw_mode();
    buf_free(&st);
    return 0;
}
