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
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __linux__
#include <linux/fs.h>
#endif

#define INITIAL_CAP  4096
#define INITIAL_UNDO 256

bool buf_init(hexed_state_t *st) {
    memset(st, 0, sizeof(*st));
    st->bytes_per_row = 16;
    st->focus  = EDIT_FOCUS_HEX;
    st->mode   = EDIT_MODE_OVERWRITE;
    st->endian = ENDIAN_LITTLE;
    st->mmap_fd = -1;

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
    if (st->is_mmap) {
        if (st->data && st->data != MAP_FAILED && st->size > 0) {
            munmap(st->data, st->size);
        }
        if (st->mmap_fd >= 0) {
            close(st->mmap_fd);
        }
    } else {
        free(st->data);
        free(st->dirty_map);
    }

    free(st->patches);
    free(st->filename);
    free(st->undo_stack);

    st->filename     = NULL;
    st->data         = NULL;
    st->dirty_map    = NULL;
    st->patches      = NULL;
    st->undo_stack   = NULL;
    st->is_mmap      = false;
    st->is_block_dev = false;
    st->mmap_fd      = -1;
}

static bool patch_find(const hexed_state_t *st, size_t offset, size_t *idx_out) {
    size_t lo = 0;
    size_t hi = st->patch_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (st->patches[mid].offset < offset) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    *idx_out = lo;
    return (lo < st->patch_count && st->patches[lo].offset == offset);
}

static bool patch_set(hexed_state_t *st, size_t offset, uint8_t val) {
    size_t idx = 0;
    bool exists = patch_find(st, offset, &idx);

    if (val == st->data[offset]) {
        if (exists) {
            memmove(&st->patches[idx], &st->patches[idx + 1],
                    (st->patch_count - idx - 1) * sizeof(patch_entry_t));
            st->patch_count--;
        }
        return true;
    }

    if (exists) {
        st->patches[idx].val = val;
        return true;
    }

    if (st->patch_count == st->patch_cap) {
        size_t new_cap = st->patch_cap ? st->patch_cap * 2 : 64;
        patch_entry_t *tmp = realloc(st->patches, new_cap * sizeof(patch_entry_t));
        if (!tmp) return false;
        st->patches = tmp;
        st->patch_cap = new_cap;
    }

    if (idx < st->patch_count) {
        memmove(&st->patches[idx + 1], &st->patches[idx],
                (st->patch_count - idx) * sizeof(patch_entry_t));
    }
    st->patches[idx].offset = offset;
    st->patches[idx].val = val;
    st->patch_count++;
    return true;
}

uint8_t buf_read_byte(const hexed_state_t *st, size_t offset) {
    if (!st->data || offset >= st->size) return 0;
    if (st->is_mmap && st->patch_count > 0) {
        size_t idx = 0;
        if (patch_find(st, offset, &idx)) {
            return st->patches[idx].val;
        }
    }
    return st->data[offset];
}

void buf_read_slice(const hexed_state_t *st, size_t offset, uint8_t *dst, size_t len) {
    if (!st->data || offset >= st->size || len == 0) return;
    if (offset + len > st->size) len = st->size - offset;

    memcpy(dst, st->data + offset, len);
    if (st->is_mmap && st->patch_count > 0) {
        size_t idx = 0;
        patch_find(st, offset, &idx);
        while (idx < st->patch_count && st->patches[idx].offset < offset + len) {
            dst[st->patches[idx].offset - offset] = st->patches[idx].val;
            idx++;
        }
    }
}

bool buf_is_dirty(const hexed_state_t *st, size_t offset) {
    if (offset >= st->size) return false;
    if (st->is_mmap) {
        size_t idx = 0;
        return patch_find(st, offset, &idx);
    }
    return st->dirty_map ? st->dirty_map[offset] : false;
}

static bool buf_ensure_cap(hexed_state_t *st, size_t needed) {
    if (st->is_mmap) return false;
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

static bool query_block_device_size(int fd, size_t *size_out) {
#if defined(__linux__) && defined(BLKGETSIZE64)
    uint64_t blk_bytes = 0;
    if (ioctl(fd, BLKGETSIZE64, &blk_bytes) == 0) {
        *size_out = (size_t)blk_bytes;
        return true;
    }
#endif
    off_t end = lseek(fd, 0, SEEK_END);
    if (end >= 0) {
        lseek(fd, 0, SEEK_SET);
        *size_out = (size_t)end;
        return true;
    }
    return false;
}

bool buf_load_file(hexed_state_t *st, const char *path) {
    struct stat sb;
    if (stat(path, &sb) < 0) return false;
    if (S_ISDIR(sb.st_mode)) {
        errno = EISDIR;
        return false;
    }

    bool is_blk = S_ISBLK(sb.st_mode);
    size_t fsize = 0;
    int blk_fd = -1;

    if (is_blk) {
        blk_fd = open(path, O_RDONLY);
        if (blk_fd < 0) return false;
        if (!query_block_device_size(blk_fd, &fsize) || fsize == 0) {
            close(blk_fd);
            errno = ENODEV;
            return false;
        }
    } else {
        fsize = (size_t)sb.st_size;
    }

    /* Use zero-copy mmap + sparse overlay for block devices or files >= 64 MB */
    if (is_blk || fsize >= MMAP_THRESHOLD) {
        int fd = is_blk ? blk_fd : open(path, O_RDONLY);
        if (fd < 0) return false;

        void *mapped = mmap(NULL, fsize, PROT_READ, MAP_PRIVATE, fd, 0);
        if (mapped == MAP_FAILED) {
            close(fd);
            return false;
        }

        free(st->data);
        free(st->dirty_map);
        st->dirty_map = NULL;
        st->capacity = 0;

        st->data = (uint8_t *)mapped;
        st->size = fsize;
        st->is_mmap = true;
        st->is_block_dev = is_blk;
        st->mmap_fd = fd;
        st->patch_count = 0;
        st->mode = EDIT_MODE_OVERWRITE;
    } else {
        FILE *fp = fopen(path, "rb");
        if (!fp) return false;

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
        st->is_block_dev = false;
        memset(st->dirty_map, 0, st->capacity * sizeof(bool));
    }

    free(st->filename);
    st->filename = strdup(path);
    st->modified = false;
    st->undo_count = 0;
    st->undo_pos = 0;

    if (access(path, W_OK) != 0) {
        st->read_only = true;
    }
    return true;
}

bool buf_load_stream(hexed_state_t *st, int fd) {
    uint8_t chunk[65536];
    size_t total = 0;

    while (1) {
        ssize_t n = read(fd, chunk, sizeof(chunk));
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) break; /* EOF */

        if (!buf_ensure_cap(st, total + (size_t)n)) {
            return false;
        }
        memcpy(st->data + total, chunk, (size_t)n);
        total += (size_t)n;
    }

    st->size = total;
    st->is_mmap = false;
    st->is_block_dev = false;
    if (st->dirty_map && st->capacity > 0) {
        memset(st->dirty_map, 0, st->capacity * sizeof(bool));
    }

    free(st->filename);
    st->filename = NULL;
    st->modified = false;
    st->undo_count = 0;
    st->undo_pos = 0;
    return true;
}

bool buf_write_byte(hexed_state_t *st, size_t offset, uint8_t val) {
    if (st->read_only) return false;

    if (offset == st->size && !st->is_mmap) {
        return buf_insert_byte(st, offset, val);
    }
    if (offset >= st->size) return false;

    uint8_t old = buf_read_byte(st, offset);
    if (old == val) return true;

    if (st->is_mmap) {
        if (!patch_set(st, offset, val)) return false;
        st->modified = (st->patch_count > 0);
    } else {
        st->data[offset] = val;
        st->dirty_map[offset] = true;
        st->modified = true;
    }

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
    if (st->read_only || st->is_mmap || offset > st->size) return false;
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
    if (st->read_only || st->is_mmap || offset >= st->size) return false;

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

    if (st->is_mmap) {
        patch_set(st, e.offset, e.old_val);
        st->modified = (st->patch_count > 0);
    } else if (e.is_insert) {
        memmove(st->data + e.offset, st->data + e.offset + 1, st->size - e.offset - 1);
        memmove(st->dirty_map + e.offset, st->dirty_map + e.offset + 1,
                (st->size - e.offset - 1) * sizeof(bool));
        st->size--;
        st->modified = (st->undo_pos > 0);
    } else if (e.is_delete) {
        if (!buf_ensure_cap(st, st->size + 1)) return false;
        memmove(st->data + e.offset + 1, st->data + e.offset, st->size - e.offset);
        memmove(st->dirty_map + e.offset + 1, st->dirty_map + e.offset,
                (st->size - e.offset) * sizeof(bool));
        st->data[e.offset] = e.old_val;
        st->dirty_map[e.offset] = true;
        st->size++;
        st->modified = (st->undo_pos > 0);
    } else {
        st->data[e.offset] = e.old_val;
        st->modified = (st->undo_pos > 0);
    }

    st->cursor = (e.offset < st->size) ? e.offset : (st->size > 0 ? st->size - 1 : 0);
    st->nibble_idx = 0;
    return true;
}

bool buf_redo(hexed_state_t *st) {
    if (st->undo_pos >= st->undo_count) return false;
    undo_entry_t e = st->undo_stack[st->undo_pos++];

    if (st->is_mmap) {
        patch_set(st, e.offset, e.new_val);
        st->modified = (st->patch_count > 0);
    } else if (e.is_insert) {
        if (!buf_ensure_cap(st, st->size + 1)) return false;
        memmove(st->data + e.offset + 1, st->data + e.offset, st->size - e.offset);
        memmove(st->dirty_map + e.offset + 1, st->dirty_map + e.offset,
                (st->size - e.offset) * sizeof(bool));
        st->data[e.offset] = e.new_val;
        st->dirty_map[e.offset] = true;
        st->size++;
        st->modified = true;
    } else if (e.is_delete) {
        memmove(st->data + e.offset, st->data + e.offset + 1, st->size - e.offset - 1);
        memmove(st->dirty_map + e.offset, st->dirty_map + e.offset + 1,
                (st->size - e.offset - 1) * sizeof(bool));
        st->size--;
        st->modified = true;
    } else {
        st->data[e.offset] = e.new_val;
        st->dirty_map[e.offset] = true;
        st->modified = true;
    }

    st->cursor = (e.offset < st->size) ? e.offset : (st->size > 0 ? st->size - 1 : 0);
    st->nibble_idx = 0;
    return true;
}

static bool write_all(int fd, const uint8_t *buf, size_t len) {
    size_t written = 0;
    while (written < len) {
        ssize_t n = write(fd, buf + written, len - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        written += (size_t)n;
    }
    return true;
}

bool buf_save_atomic(hexed_state_t *st) {
    if (!st->filename || st->read_only) return false;

    /* Block devices cannot be replaced via rename(); write patched bytes in-place */
    if (st->is_block_dev) {
        int fd = open(st->filename, O_WRONLY);
        if (fd < 0) return false;

        for (size_t i = 0; i < st->patch_count; i++) {
            ssize_t n = pwrite(fd, &st->patches[i].val, 1, (off_t)st->patches[i].offset);
            if (n != 1) {
                close(fd);
                return false;
            }
        }
        if (fsync(fd) < 0) {
            close(fd);
            return false;
        }
        close(fd);
        st->patch_count = 0;
        st->modified = false;
        return true;
    }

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

    bool ok = true;
    if (st->is_mmap) {
        size_t pos = 0;
        for (size_t i = 0; i < st->patch_count && ok; i++) {
            size_t poff = st->patches[i].offset;
            if (poff > pos) {
                ok = write_all(fd, st->data + pos, poff - pos);
            }
            if (ok) {
                ok = write_all(fd, &st->patches[i].val, 1);
            }
            pos = poff + 1;
        }
        if (ok && pos < st->size) {
            ok = write_all(fd, st->data + pos, st->size - pos);
        }
    } else {
        ok = write_all(fd, st->data, st->size);
    }

    if (!ok || fsync(fd) < 0) {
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

    if (st->is_mmap) {
        int new_fd = open(st->filename, O_RDONLY);
        if (new_fd >= 0) {
            void *new_map = mmap(NULL, st->size, PROT_READ, MAP_PRIVATE, new_fd, 0);
            if (new_map != MAP_FAILED) {
                munmap(st->data, st->size);
                close(st->mmap_fd);
                st->data = (uint8_t *)new_map;
                st->mmap_fd = new_fd;
            } else {
                close(new_fd);
            }
        }
        st->patch_count = 0;
    } else {
        memset(st->dirty_map, 0, st->capacity * sizeof(bool));
    }

    st->modified = false;
    return true;
}