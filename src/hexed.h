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

#ifndef HEXED_H
#define HEXED_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HEXED_VERSION  "1.1.0"
#define MMAP_THRESHOLD (64ULL * 1024ULL * 1024ULL) /* 64 MB */

typedef enum {
    EDIT_FOCUS_HEX = 0,
    EDIT_FOCUS_ASCII
} edit_focus_t;

typedef enum {
    EDIT_MODE_OVERWRITE = 0,
    EDIT_MODE_INSERT
} edit_mode_t;

typedef enum {
    ENDIAN_LITTLE = 0,
    ENDIAN_BIG
} endian_t;

typedef enum {
    TAG_NONE = 0,
    TAG_ELF_HEADER,
    TAG_MBR_CODE,
    TAG_MBR_PARTITION,
    TAG_MBR_SIG,
    TAG_GPT_HEADER,
    TAG_GPT_ENTRY,
    TAG_MOD_TITLE,
    TAG_MOD_MAGIC
} byte_tag_t;

typedef struct {
    size_t   offset;
    uint8_t  old_val;
    uint8_t  new_val;
    bool     is_insert;
    bool     is_delete;
} undo_entry_t;

typedef struct {
    size_t   offset;
    uint8_t  val;
} patch_entry_t;

typedef struct {
    char          *filename;
    uint8_t       *data;          /* Heap buffer (small files) or mmap base (large files) */
    size_t         size;
    size_t         capacity;
    bool          *dirty_map;     /* Heap mode dirty tracker (NULL in mmap mode) */

    /* mmap sparse overlay for large files (>= 64 MB) */
    bool           is_mmap;
    bool           is_block_dev;
    int            mmap_fd;
    patch_entry_t *patches;
    size_t         patch_count;
    size_t         patch_cap;

    bool           modified;
    bool           read_only;

    /* Cursor & viewport */
    size_t         cursor;
    uint8_t        nibble_idx;    /* 0 = high nibble, 1 = low nibble */
    size_t         row_offset;    /* Top visible byte offset */
    size_t         bytes_per_row; /* Typically 16, or 8 on narrow terminals */

    /* Modes */
    edit_focus_t   focus;
    edit_mode_t    mode;
    endian_t       endian;

    /* Undo/Redo */
    undo_entry_t  *undo_stack;
    size_t         undo_count;
    size_t         undo_cap;
    size_t         undo_pos;

    /* Terminal geometry & status */
    int            screen_rows;
    int            screen_cols;
    char           status_msg[128];
} hexed_state_t;

typedef struct {
    size_t     avail;
    int8_t     i8;
    uint8_t    u8;
    int16_t    i16;
    uint16_t   u16;
    int32_t    i32;
    uint32_t   u32;
    int64_t    i64;
    uint64_t   u64;
    float      f32;
    double     f64;
    char       bits[9];
} inspector_values_t;

/* Key codes */
enum {
    KEY_NULL = 0,
    KEY_CTRL_E = 5,
    KEY_CTRL_G = 7,
    KEY_BACKSPACE = 8,
    KEY_TAB = 9,
    KEY_ENTER = 13,
    KEY_CTRL_Q = 17,
    KEY_CTRL_R = 18,
    KEY_CTRL_S = 19,
    KEY_CTRL_Z = 26,
    KEY_ESC = 27,
    KEY_DEL_CHAR = 127,
    KEY_ARROW_LEFT = 1000,
    KEY_ARROW_RIGHT,
    KEY_ARROW_UP,
    KEY_ARROW_DOWN,
    KEY_DEL,
    KEY_HOME,
    KEY_END,
    KEY_PAGE_UP,
    KEY_PAGE_DOWN,
    KEY_INSERT,
    KEY_MOUSE_CLICK
};

typedef struct {
    int key;
    int mouse_x;
    int mouse_y;
} input_event_t;

/* buffer.c */
bool    buf_init(hexed_state_t *st);
void    buf_free(hexed_state_t *st);
bool    buf_load_file(hexed_state_t *st, const char *path);
bool    buf_load_stream(hexed_state_t *st, int fd);
uint8_t buf_read_byte(const hexed_state_t *st, size_t offset);
void    buf_read_slice(const hexed_state_t *st, size_t offset, uint8_t *dst, size_t len);
bool    buf_is_dirty(const hexed_state_t *st, size_t offset);
bool    buf_save_atomic(hexed_state_t *st);
bool    buf_write_byte(hexed_state_t *st, size_t offset, uint8_t val);
bool    buf_insert_byte(hexed_state_t *st, size_t offset, uint8_t val);
bool    buf_delete_byte(hexed_state_t *st, size_t offset);
bool    buf_undo(hexed_state_t *st);
bool    buf_redo(hexed_state_t *st);

/* inspector.c */
void       inspect_at(const hexed_state_t *st, size_t offset, inspector_values_t *out);
byte_tag_t inspect_tag_byte(const hexed_state_t *st, size_t offset, const char **desc_out);

/* terminal.c */
bool          term_enable_raw_mode(void);
void          term_disable_raw_mode(void);
bool          term_get_window_size(int *rows, int *cols);
input_event_t term_read_event(void);
bool          term_prompt(hexed_state_t *st, const char *prompt, char *out_buf, size_t out_cap);

/* search.c */
bool search_find_next(const hexed_state_t *st, const char *query, size_t start_offset, size_t *match_out);

/* render.c */
int  render_addr_digits(size_t file_size);
void render_refresh_screen(hexed_state_t *st);

#endif /* HEXED_H */
