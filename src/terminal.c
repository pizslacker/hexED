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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static struct termios orig_termios;
static bool raw_enabled = false;

void term_disable_raw_mode(void) {
    if (!raw_enabled) return;
    /* Disable SGR mouse, show cursor, leave alternate screen */
    const char *cleanup = "\033[?1006l\033[?1000l\033[?25h\033[?1049l";
    ssize_t unused = write(STDOUT_FILENO, cleanup, strlen(cleanup));
    (void)unused;
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
    raw_enabled = false;
}

bool term_enable_raw_mode(void) {
    if (!isatty(STDIN_FILENO)) return false;
    if (tcgetattr(STDIN_FILENO, &orig_termios) < 0) return false;
    atexit(term_disable_raw_mode);

    struct termios raw = orig_termios;
    raw.c_iflag &= ~(unsigned)(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    raw.c_oflag &= ~(unsigned)(OPOST);
    raw.c_cflag |= (unsigned)(CS8);
    raw.c_lflag &= ~(unsigned)(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 1; /* 100ms read timeout */

    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) < 0) return false;
    raw_enabled = true;

    /* Alternate screen, hide cursor, enable SGR mouse clicks */
    const char *init_seq = "\033[?1049h\033[?25l\033[?1000h\033[?1006h";
    ssize_t unused = write(STDOUT_FILENO, init_seq, strlen(init_seq));
    (void)unused;
    return true;
}

bool term_get_window_size(int *rows, int *cols) {
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == -1 || ws.ws_col == 0) {
        *rows = 24;
        *cols = 80;
        return false;
    }
    *rows = ws.ws_row;
    *cols = ws.ws_col;
    return true;
}

static int read_byte_timeout(char *c) {
    ssize_t n;
    while ((n = read(STDIN_FILENO, c, 1)) == -1) {
        if (errno != EAGAIN && errno != EINTR) return -1;
    }
    return (int)n;
}

input_event_t term_read_event(void) {
    input_event_t ev = { .key = KEY_NULL, .mouse_x = 0, .mouse_y = 0 };
    char c = 0;
    int n = read_byte_timeout(&c);
    if (n <= 0) return ev;

    if (c != '\033') {
        ev.key = (unsigned char)c;
        return ev;
    }

    char seq[32];
    if (read_byte_timeout(&seq[0]) <= 0) {
        ev.key = KEY_ESC;
        return ev;
    }
    if (read_byte_timeout(&seq[1]) <= 0) {
        ev.key = KEY_ESC;
        return ev;
    }

    if (seq[0] == '[') {
        /* SGR Mouse: \033[<btn;x;yM or m */
        if (seq[1] == '<') {
            size_t idx = 0;
            char mbuf[32];
            while (idx < sizeof(mbuf) - 1) {
                if (read_byte_timeout(&mbuf[idx]) <= 0) break;
                if (mbuf[idx] == 'M' || mbuf[idx] == 'm') {
                    mbuf[idx + 1] = '\0';
                    int btn = 0, mx = 0, my = 0;
                    if (sscanf(mbuf, "%d;%d;%d", &btn, &mx, &my) == 3) {
                        if (mbuf[idx] == 'M' && btn == 0) {
                            ev.key = KEY_MOUSE_CLICK;
                            ev.mouse_x = mx;
                            ev.mouse_y = my;
                        }
                    }
                    return ev;
                }
                idx++;
            }
            return ev;
        }

        if (seq[1] >= '0' && seq[1] <= '9') {
            if (read_byte_timeout(&seq[2]) <= 0) {
                ev.key = KEY_ESC;
                return ev;
            }
            if (seq[2] == '~') {
                switch (seq[1]) {
                    case '1': ev.key = KEY_HOME; break;
                    case '2': ev.key = KEY_INSERT; break;
                    case '3': ev.key = KEY_DEL; break;
                    case '4': ev.key = KEY_END; break;
                    case '5': ev.key = KEY_PAGE_UP; break;
                    case '6': ev.key = KEY_PAGE_DOWN; break;
                    case '7': ev.key = KEY_HOME; break;
                    case '8': ev.key = KEY_END; break;
                    default:  ev.key = KEY_ESC; break;
                }
                return ev;
            }
        } else {
            switch (seq[1]) {
                case 'A': ev.key = KEY_ARROW_UP; return ev;
                case 'B': ev.key = KEY_ARROW_DOWN; return ev;
                case 'C': ev.key = KEY_ARROW_RIGHT; return ev;
                case 'D': ev.key = KEY_ARROW_LEFT; return ev;
                case 'H': ev.key = KEY_HOME; return ev;
                case 'F': ev.key = KEY_END; return ev;
                default: break;
            }
        }
    } else if (seq[0] == 'O') {
        switch (seq[1]) {
            case 'H': ev.key = KEY_HOME; return ev;
            case 'F': ev.key = KEY_END; return ev;
            default: break;
        }
    }

    ev.key = KEY_ESC;
    return ev;
}

bool term_prompt(hexed_state_t *st, const char *prompt, char *out_buf, size_t out_cap) {
    size_t len = 0;
    out_buf[0] = '\0';

    while (1) {
        snprintf(st->status_msg, sizeof(st->status_msg), "%s%s_", prompt, out_buf);
        render_refresh_screen(st);

        input_event_t ev = term_read_event();
        if (ev.key == KEY_NULL) continue;

        if (ev.key == KEY_ESC) {
            st->status_msg[0] = '\0';
            return false;
        }
        if (ev.key == KEY_ENTER) {
            st->status_msg[0] = '\0';
            return len > 0;
        }
        if (ev.key == KEY_DEL_CHAR || ev.key == KEY_BACKSPACE) {
            if (len > 0) {
                out_buf[--len] = '\0';
            }
            continue;
        }
        if (ev.key >= 32 && ev.key <= 126 && len + 1 < out_cap) {
            out_buf[len++] = (char)ev.key;
            out_buf[len] = '\0';
        }
    }
}
