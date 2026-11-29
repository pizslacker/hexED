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

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define INITIAL_CAP  4096
#define INITIAL_UNDO 256

bool buf_init(hexed_state_t *st) {
    memset(st, 0, sizeof(*st));
    st->bytes_per_row = 16;
    st->focus  = EDIT_FOCUS_HEX;
    st->mode   = EDIT_MODE_OVERWRITE;
    st->endian = ENDIAN_LITTLE;

    st->data = calloc(INITIAL_CAP, 1);
    st->dirty_map = calloc(INITIAL_CAP, sizeof(bool));
    st->undo_stack = calloc(INITIAL_UNDO, sizeof(undo_entry_t));
    if (!st->data || !st->dirty_map || !st->undo_stack) {
        buf_free(st);
        return false;
    }
    st->capacity = INITIAL_CAP;
    st->undo_cap = INITIAL_UNDO;
    return true;
}

void buf_free(hexed_state_t *st) {
    free(st->filename);
    free(st->data);
    free(st->dirty_map);
    free(st->undo_stack);
    st->filename   = NULL;
    st->data       = NULL;
    st->dirty_map  = NULL;
    st->undo_stack = NULL;
}

static bool buf_ensure_cap(hexed_state_t *st, size_t needed) {
    if (needed <= st->capacity) return true;
    size_t new_cap = st->capacity ? st->capacity : INITIAL_CAP;
    while (new_cap < needed) {
        new_cap *= 2;
    }
    uint8_t *new_data = realloc(st->data, new_cap);
    if (!new_data) return false;
    st->data = new_data;

    bool *new_dirty = realloc(st->dirty_map, new_cap * sizeof(bool));
    if (!new_dirty) return false;
    memset(new_dirty + st->capacity, 0, (new_cap - st->capacity) * sizeof(bool));
    st->dirty_map = new_dirty;

    st->capacity = new_cap;
    return true;
}

static void push_undo(hexed_state_t *st, undo_entry_t entry) {
    if (st->undo_pos < st->undo_count) {
        st->undo_count = st->undo_pos;
    }
    if (st->undo_count == st->undo_cap) {
        size_t new_cap = st->undo_cap * 2;
        undo_entry_t *tmp = realloc(st->undo_stack, new_cap * sizeof(undo_entry_t));
        if (!tmp) return;
        st->undo_stack = tmp;
        st->undo_cap = new_cap;
    }
    st->undo_stack[st->undo_count++] = entry;
    st->undo_pos = st->undo_count;
}

bool buf_load_file(hexed_state_t *st, const char *path) {
    struct stat sb;
    if (stat(path, &sb) < 0) return false;
    if (S_ISDIR(sb.st_mode)) {
        errno = EISDIR;
        return false;
    }

    FILE *fp = fopen(path, "rb");
    if (!fp) return false;

    size_t fsize = (size_t)sb.st_size;
    if (!buf_ensure_cap(st, fsize > 0 ? fsize : 1)) {
        fclose(fp);
        return false;
    }

    if (fsize > 0) {
        size_t nread = fread(st->data, 1, fsize, fp);
        if (nread != fsize && ferror(fp)) {
            fclose(fp);
            return false;
        }
        st->size = nread;
    } else {
        st->size = 0;
    }
    fclose(fp);

    free(st->filename);
    st->filename = strdup(path);
    memset(st->dirty_map, 0, st->capacity * sizeof(bool));
    st->modified = false;
    st->undo_count = 0;
    st->undo_pos = 0;

    if (access(path, W_OK) != 0) {
        st->read_only = true;
    }
    return true;
}

bool buf_write_byte(hexed_state_t *st, size_t offset, uint8_t val) {
    if (st->read_only) return false;

    if (offset == st->size) {
        return buf_insert_byte(st, offset, val);
    }
    if (offset > st->size) return false;

    uint8_t old = st->data[offset];
    if (old == val) return true;

    st->data[offset] = val;
    st->dirty_map[offset] = true;
    st->modified = true;

    undo_entry_t e = {
        .offset = offset,
        .old_val = old,
        .new_val = val,
        .is_insert = false,
        .is_delete = false
    };
    push_undo(st, e);
    return true;
}

bool buf_insert_byte(hexed_state_t *st, size_t offset, uint8_t val) {
    if (st->read_only || offset > st->size) return false;
    if (!buf_ensure_cap(st, st->size + 1)) return false;

    if (offset < st->size) {
        memmove(st->data + offset + 1, st->data + offset, st->size - offset);
        memmove(st->dirty_map + offset + 1, st->dirty_map + offset,
                (st->size - offset) * sizeof(bool));
    }
    st->data[offset] = val;
    st->dirty_map[offset] = true;
    st->size++;
    st->modified = true;

    undo_entry_t e = {
        .offset = offset,
        .old_val = 0,
        .new_val = val,
        .is_insert = true,
        .is_delete = false
    };
    push_undo(st, e);
    return true;
}

bool buf_delete_byte(hexed_state_t *st, size_t offset) {
    if (st->read_only || offset >= st->size) return false;

    uint8_t old = st->data[offset];
    if (offset + 1 < st->size) {
        memmove(st->data + offset, st->data + offset + 1, st->size - offset - 1);
        memmove(st->dirty_map + offset, st->dirty_map + offset + 1,
                (st->size - offset - 1) * sizeof(bool));
    }
    st->size--;
    st->modified = true;

    undo_entry_t e = {
        .offset = offset,
        .old_val = old,
        .new_val = 0,
        .is_insert = false,
        .is_delete = true
    };
    push_undo(st, e);
    return true;
}

bool buf_undo(hexed_state_t *st) {
    if (st->undo_pos == 0) return false;
    undo_entry_t e = st->undo_stack[--st->undo_pos];

    if (e.is_insert) {
        memmove(st->data + e.offset, st->data + e.offset + 1, st->size - e.offset - 1);
        memmove(st->dirty_map + e.offset, st->dirty_map + e.offset + 1,
                (st->size - e.offset - 1) * sizeof(bool));
        st->size--;
    } else if (e.is_delete) {
        if (!buf_ensure_cap(st, st->size + 1)) return false;
        memmove(st->data + e.offset + 1, st->data + e.offset, st->size - e.offset);
        memmove(st->dirty_map + e.offset + 1, st->dirty_map + e.offset,
                (st->size - e.offset) * sizeof(bool));
        st->data[e.offset] = e.old_val;
        st->dirty_map[e.offset] = true;
        st->size++;
    } else {
        st->data[e.offset] = e.old_val;
    }

    st->cursor = (e.offset < st->size) ? e.offset : (st->size > 0 ? st->size - 1 : 0);
    st->nibble_idx = 0;
    st->modified = (st->undo_pos > 0);
    return true;
}

bool buf_redo(hexed_state_t *st) {
    if (st->undo_pos >= st->undo_count) return false;
    undo_entry_t e = st->undo_stack[st->undo_pos++];

    if (e.is_insert) {
        if (!buf_ensure_cap(st, st->size + 1)) return false;
        memmove(st->data + e.offset + 1, st->data + e.offset, st->size - e.offset);
        memmove(st->dirty_map + e.offset + 1, st->dirty_map + e.offset,
                (st->size - e.offset) * sizeof(bool));
        st->data[e.offset] = e.new_val;
        st->dirty_map[e.offset] = true;
        st->size++;
    } else if (e.is_delete) {
        memmove(st->data + e.offset, st->data + e.offset + 1, st->size - e.offset - 1);
        memmove(st->dirty_map + e.offset, st->dirty_map + e.offset + 1,
                (st->size - e.offset - 1) * sizeof(bool));
        st->size--;
    } else {
        st->data[e.offset] = e.new_val;
        st->dirty_map[e.offset] = true;
    }

    st->cursor = (e.offset < st->size) ? e.offset : (st->size > 0 ? st->size - 1 : 0);
    st->nibble_idx = 0;
    st->modified = true;
    return true;
}

bool buf_save_atomic(hexed_state_t *st) {
    if (!st->filename || st->read_only) return false;

    struct stat orig_stat;
    bool has_orig = (stat(st->filename, &orig_stat) == 0);

    size_t path_len = strlen(st->filename);
    char *tmp_path = malloc(path_len + 16);
    if (!tmp_path) return false;
    snprintf(tmp_path, path_len + 16, "%s.tmp.XXXXXX", st->filename);

    int fd = mkstemp(tmp_path);
    if (fd < 0) {
        free(tmp_path);
        return false;
    }

    size_t written = 0;
    while (written < st->size) {
        ssize_t n = write(fd, st->data + written, st->size - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            close(fd);
            unlink(tmp_path);
            free(tmp_path);
            return false;
        }
        written += (size_t)n;
    }

    if (fsync(fd) < 0) {
        close(fd);
        unlink(tmp_path);
        free(tmp_path);
        return false;
    }
    close(fd);

    if (has_orig) {
        chmod(tmp_path, orig_stat.st_mode & 07777);
    }

    if (rename(tmp_path, st->filename) < 0) {
        unlink(tmp_path);
        free(tmp_path);
        return false;
    }

    free(tmp_path);
    memset(st->dirty_map, 0, st->capacity * sizeof(bool));
    st->modified = false;
    return true;
}
