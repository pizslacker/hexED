/*
 * test_hexed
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

#include "../src/hexed.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int tests_run = 0;
static int tests_failed = 0;

#define ASSERT_TRUE(cond) do { \
    tests_run++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        tests_failed++; \
    } \
} while (0)

#define ASSERT_EQ_INT(a, b) do { \
    tests_run++; \
    long long _va = (long long)(a); \
    long long _vb = (long long)(b); \
    if (_va != _vb) { \
        fprintf(stderr, "FAIL: %s:%d: expected %lld, got %lld (%s vs %s)\n", \
                __FILE__, __LINE__, _vb, _va, #a, #b); \
        tests_failed++; \
    } \
} while (0)

#define ASSERT_EQ_UINT(a, b) do { \
    tests_run++; \
    unsigned long long _va = (unsigned long long)(a); \
    unsigned long long _vb = (unsigned long long)(b); \
    if (_va != _vb) { \
        fprintf(stderr, "FAIL: %s:%d: expected 0x%llX, got 0x%llX (%s vs %s)\n", \
                __FILE__, __LINE__, _vb, _va, #a, #b); \
        tests_failed++; \
    } \
} while (0)

static void test_buffer_edits_and_undo_redo(void) {
    hexed_state_t st;
    ASSERT_TRUE(buf_init(&st));

    /* Insert bytes */
    ASSERT_TRUE(buf_insert_byte(&st, 0, 0xDE));
    ASSERT_TRUE(buf_insert_byte(&st, 1, 0xAD));
    ASSERT_TRUE(buf_insert_byte(&st, 2, 0xBE));
    ASSERT_TRUE(buf_insert_byte(&st, 3, 0xEF));
    ASSERT_EQ_UINT(st.size, 4);
    ASSERT_TRUE(st.modified);

    /* Overwrite byte at index 1 */
    ASSERT_TRUE(buf_write_byte(&st, 1, 0x42));
    ASSERT_EQ_UINT(st.data[1], 0x42);
    ASSERT_TRUE(st.dirty_map[1]);

    /* Delete byte at index 2 (0xBE) */
    ASSERT_TRUE(buf_delete_byte(&st, 2));
    ASSERT_EQ_UINT(st.size, 3);
    ASSERT_EQ_UINT(st.data[2], 0xEF);

    /* Undo delete -> 0xBE returns */
    ASSERT_TRUE(buf_undo(&st));
    ASSERT_EQ_UINT(st.size, 4);
    ASSERT_EQ_UINT(st.data[2], 0xBE);

    /* Undo overwrite -> 0xAD returns */
    ASSERT_TRUE(buf_undo(&st));
    ASSERT_EQ_UINT(st.data[1], 0xAD);

    /* Redo overwrite -> 0x42 returns */
    ASSERT_TRUE(buf_redo(&st));
    ASSERT_EQ_UINT(st.data[1], 0x42);

    /* Undo all 5 actions -> modified flag resets */
    ASSERT_TRUE(buf_undo(&st)); /* undo overwrite */
    ASSERT_TRUE(buf_undo(&st)); /* undo insert 0xEF */
    ASSERT_TRUE(buf_undo(&st)); /* undo insert 0xBE */
    ASSERT_TRUE(buf_undo(&st)); /* undo insert 0xAD */
    ASSERT_TRUE(buf_undo(&st)); /* undo insert 0xDE */
    ASSERT_EQ_UINT(st.size, 0);
    ASSERT_TRUE(!st.modified);
    ASSERT_TRUE(!buf_undo(&st)); /* empty undo stack */

    buf_free(&st);
}

static void test_atomic_save_and_load(void) {
    char tmp_path[] = "/tmp/hexed_test_XXXXXX";
    int fd = mkstemp(tmp_path);
    ASSERT_TRUE(fd >= 0);

    const uint8_t init_data[4] = { 0x01, 0x02, 0x03, 0x04 };
    ssize_t w = write(fd, init_data, sizeof(init_data));
    ASSERT_EQ_INT(w, 4);
    close(fd);
    chmod(tmp_path, 0750);

    hexed_state_t st;
    ASSERT_TRUE(buf_init(&st));
    ASSERT_TRUE(buf_load_file(&st, tmp_path));
    ASSERT_EQ_UINT(st.size, 4);
    ASSERT_TRUE(!st.read_only);

    ASSERT_TRUE(buf_write_byte(&st, 0, 0x7F));
    ASSERT_TRUE(buf_insert_byte(&st, 4, 0x99));
    ASSERT_TRUE(buf_save_atomic(&st));
    ASSERT_TRUE(!st.modified);
    ASSERT_TRUE(!st.dirty_map[0]);

    struct stat sb;
    ASSERT_EQ_INT(stat(tmp_path, &sb), 0);
    ASSERT_EQ_UINT(sb.st_mode & 0777, 0750);
    ASSERT_EQ_UINT(sb.st_size, 5);

    buf_free(&st);

    /* Reload and verify contents */
    ASSERT_TRUE(buf_init(&st));
    ASSERT_TRUE(buf_load_file(&st, tmp_path));
    ASSERT_EQ_UINT(st.size, 5);
    ASSERT_EQ_UINT(st.data[0], 0x7F);
    ASSERT_EQ_UINT(st.data[4], 0x99);

    buf_free(&st);
    unlink(tmp_path);
}

static void test_endian_inspector(void) {
    hexed_state_t st;
    ASSERT_TRUE(buf_init(&st));

    const uint8_t sample[8] = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x80 };
    for (size_t i = 0; i < 8; i++) {
        ASSERT_TRUE(buf_insert_byte(&st, i, sample[i]));
    }

    inspector_values_t iv;

    /* Little-Endian */
    st.endian = ENDIAN_LITTLE;
    inspect_at(&st, 0, &iv);
    ASSERT_EQ_UINT(iv.avail, 8);
    ASSERT_EQ_UINT(iv.u8, 0x01);
    ASSERT_EQ_INT(iv.i8, 1);
    ASSERT_EQ_UINT(iv.u16, 0x0201);
    ASSERT_EQ_UINT(iv.u32, 0x04030201);
    ASSERT_EQ_UINT(iv.u64, 0x8007060504030201ULL);
    ASSERT_TRUE(strcmp(iv.bits, "00000001") == 0);

    /* Big-Endian */
    st.endian = ENDIAN_BIG;
    inspect_at(&st, 0, &iv);
    ASSERT_EQ_UINT(iv.u16, 0x0102);
    ASSERT_EQ_UINT(iv.u32, 0x01020304);
    ASSERT_EQ_UINT(iv.u64, 0x0102030405060780ULL);

    /* IEEE 754 float (1.0f = 0x3F800000) */
    const uint8_t fbytes[4] = { 0x00, 0x00, 0x80, 0x3F };
    for (size_t i = 0; i < 4; i++) {
        ASSERT_TRUE(buf_write_byte(&st, i, fbytes[i]));
    }
    st.endian = ENDIAN_LITTLE;
    inspect_at(&st, 0, &iv);
    ASSERT_TRUE(fabsf(iv.f32 - 1.0f) < 1e-6f);

    /* Near EOF truncation check */
    inspect_at(&st, 7, &iv);
    ASSERT_EQ_UINT(iv.avail, 1);
    ASSERT_EQ_UINT(iv.u8, 0x80);
    ASSERT_EQ_INT(iv.i8, -128);
    ASSERT_EQ_UINT(iv.u16, 0);

    buf_free(&st);
}

static void test_signature_tagging(void) {
    hexed_state_t st;
    ASSERT_TRUE(buf_init(&st));

    /* 1. ELF64 header */
    for (size_t i = 0; i < 64; i++) ASSERT_TRUE(buf_insert_byte(&st, i, 0x00));
    ASSERT_TRUE(buf_write_byte(&st, 0, 0x7F));
    ASSERT_TRUE(buf_write_byte(&st, 1, 'E'));
    ASSERT_TRUE(buf_write_byte(&st, 2, 'L'));
    ASSERT_TRUE(buf_write_byte(&st, 3, 'F'));
    ASSERT_TRUE(buf_write_byte(&st, 4, 2)); /* 64-bit */

    const char *desc = NULL;
    ASSERT_EQ_INT(inspect_tag_byte(&st, 0, &desc), TAG_ELF_HEADER);
    ASSERT_TRUE(desc != NULL && strstr(desc, "ELF") != NULL);
    ASSERT_EQ_INT(inspect_tag_byte(&st, 24, &desc), TAG_ELF_HEADER);
    ASSERT_TRUE(desc != NULL && strstr(desc, "e_entry") != NULL);

    /* 2. 512-byte MBR boot sector */
    buf_free(&st);
    ASSERT_TRUE(buf_init(&st));
    for (size_t i = 0; i < 512; i++) ASSERT_TRUE(buf_insert_byte(&st, i, 0x90));
    ASSERT_TRUE(buf_write_byte(&st, 510, 0x55));
    ASSERT_TRUE(buf_write_byte(&st, 511, 0xAA));

    ASSERT_EQ_INT(inspect_tag_byte(&st, 0, &desc), TAG_MBR_CODE);
    ASSERT_EQ_INT(inspect_tag_byte(&st, 446, &desc), TAG_MBR_PARTITION);
    ASSERT_EQ_INT(inspect_tag_byte(&st, 510, &desc), TAG_MBR_SIG);

    /* 3. ProTracker .MOD file */
    buf_free(&st);
    ASSERT_TRUE(buf_init(&st));
    for (size_t i = 0; i < 1084; i++) ASSERT_TRUE(buf_insert_byte(&st, i, 0x00));
    ASSERT_TRUE(buf_write_byte(&st, 1080, 'M'));
    ASSERT_TRUE(buf_write_byte(&st, 1081, '.'));
    ASSERT_TRUE(buf_write_byte(&st, 1082, 'K'));
    ASSERT_TRUE(buf_write_byte(&st, 1083, '.'));

    ASSERT_EQ_INT(inspect_tag_byte(&st, 0, &desc), TAG_MOD_TITLE);
    ASSERT_EQ_INT(inspect_tag_byte(&st, 1080, &desc), TAG_MOD_MAGIC);

    buf_free(&st);
}

static void test_gpt_signature_tagging(void) {
    hexed_state_t st;
    ASSERT_TRUE(buf_init(&st));

    /* Allocate 0x480 (1152) bytes: LBA 0 (PMBR) + LBA 1 (GPT Header) + LBA 2 (Entry #1) */
    for (size_t i = 0; i < 0x480; i++) {
        ASSERT_TRUE(buf_insert_byte(&st, i, 0x00));
    }

    /* Protective MBR boot signature (0x55AA at 0x1FE) + 0xEE GPT guard partition type */
    ASSERT_TRUE(buf_write_byte(&st, 0x1BE + 4, 0xEE));
    ASSERT_TRUE(buf_write_byte(&st, 0x1FE, 0x55));
    ASSERT_TRUE(buf_write_byte(&st, 0x1FF, 0xAA));

    /* GPT Header signature "EFI PART" at LBA 1 (0x200) */
    const char *efi_sig = "EFI PART";
    for (size_t i = 0; i < 8; i++) {
        ASSERT_TRUE(buf_write_byte(&st, 0x200 + i, (uint8_t)efi_sig[i]));
    }

    const char *desc = NULL;

    /* 1. Verify Protective MBR labels distinguish GPT guard entry from plain MBR */
    ASSERT_EQ_INT(inspect_tag_byte(&st, 0x000, &desc), TAG_MBR_CODE);
    ASSERT_TRUE(desc != NULL && strstr(desc, "Protective MBR") != NULL);

    ASSERT_EQ_INT(inspect_tag_byte(&st, 0x1BE, &desc), TAG_MBR_PARTITION);
    ASSERT_TRUE(desc != NULL && strstr(desc, "GPT Guard Entry") != NULL);

    ASSERT_EQ_INT(inspect_tag_byte(&st, 0x1FE, &desc), TAG_MBR_SIG);

    /* 2. Verify GPT Header fields at 0x200..0x25B */
    ASSERT_EQ_INT(inspect_tag_byte(&st, 0x200, &desc), TAG_GPT_HEADER);
    ASSERT_TRUE(desc != NULL && strstr(desc, "EFI PART") != NULL);

    ASSERT_EQ_INT(inspect_tag_byte(&st, 0x220, &desc), TAG_GPT_HEADER);
    ASSERT_TRUE(desc != NULL && strstr(desc, "Backup LBA") != NULL);

    ASSERT_EQ_INT(inspect_tag_byte(&st, 0x238, &desc), TAG_GPT_HEADER);
    ASSERT_TRUE(desc != NULL && strstr(desc, "Disk GUID") != NULL);

    ASSERT_EQ_INT(inspect_tag_byte(&st, 0x258, &desc), TAG_GPT_HEADER);
    ASSERT_TRUE(desc != NULL && strstr(desc, "Partition Array CRC32") != NULL);

    /* Gap between GPT header end (0x25C) and LBA 2 (0x400) should be untagged */
    ASSERT_EQ_INT(inspect_tag_byte(&st, 0x300, &desc), TAG_NONE);
    ASSERT_TRUE(desc == NULL);

    /* 3. Verify GPT Partition Entry #1 fields at LBA 2 (0x400..0x47F) */
    ASSERT_EQ_INT(inspect_tag_byte(&st, 0x400, &desc), TAG_GPT_ENTRY);
    ASSERT_TRUE(desc != NULL && strstr(desc, "Partition Type GUID") != NULL);

    ASSERT_EQ_INT(inspect_tag_byte(&st, 0x420, &desc), TAG_GPT_ENTRY);
    ASSERT_TRUE(desc != NULL && strstr(desc, "Starting LBA") != NULL);

    ASSERT_EQ_INT(inspect_tag_byte(&st, 0x440, &desc), TAG_GPT_ENTRY);
    ASSERT_TRUE(desc != NULL && strstr(desc, "UTF-16LE") != NULL);

    buf_free(&st);
}

static void test_search_patterns(void) {
    hexed_state_t st;
    ASSERT_TRUE(buf_init(&st));

    const char *payload = "AMIGA_DEMO_k!M_1991";
    size_t len = strlen(payload);
    for (size_t i = 0; i < len; i++) {
        ASSERT_TRUE(buf_insert_byte(&st, i, (uint8_t)payload[i]));
    }
    ASSERT_TRUE(buf_insert_byte(&st, len, 0x55));
    ASSERT_TRUE(buf_insert_byte(&st, len + 1, 0xAA));

    size_t match = 0;

    /* ASCII forward search */
    ASSERT_TRUE(search_find_next(&st, "k!M", 0, &match));
    ASSERT_EQ_UINT(match, 11);

    /* Wrap-around ASCII search */
    ASSERT_TRUE(search_find_next(&st, "AMIGA", 12, &match));
    ASSERT_EQ_UINT(match, 0);

    /* Hex pattern search with whitespace */
    ASSERT_TRUE(search_find_next(&st, "hex:55 aa", 0, &match));
    ASSERT_EQ_UINT(match, len);

    /* Invalid hex pattern (odd nibbles / non-hex chars) */
    ASSERT_TRUE(!search_find_next(&st, "hex:55a", 0, &match));
    ASSERT_TRUE(!search_find_next(&st, "hex:ZZ", 0, &match));

    /* Missing pattern */
    ASSERT_TRUE(!search_find_next(&st, "ATARI", 0, &match));

    buf_free(&st);
}

static void test_mmap_sparse_patching(void) {
    char tmp_path[] = "/tmp/hexed_mmap_XXXXXX";
    int fd = mkstemp(tmp_path);
    ASSERT_TRUE(fd >= 0);

    /* Create a sparse 64 MB file to trigger MMAP_THRESHOLD without heavy disk I/O */
    off_t target_size = (off_t)MMAP_THRESHOLD;
    ASSERT_EQ_INT(ftruncate(fd, target_size), 0);

    /* Write recognizable sentinel bytes at the start and near the end */
    const uint8_t head_sig[4] = { 0x7F, 'E', 'L', 'F' };
    ASSERT_EQ_INT(pwrite(fd, head_sig, 4, 0), 4);
    const uint8_t tail_sig[2] = { 0x55, 0xAA };
    ASSERT_EQ_INT(pwrite(fd, tail_sig, 2, target_size - 2), 2);
    close(fd);
    chmod(tmp_path, 0640);

    hexed_state_t st;
    ASSERT_TRUE(buf_init(&st));
    ASSERT_TRUE(buf_load_file(&st, tmp_path));
    ASSERT_TRUE(st.is_mmap);
    ASSERT_EQ_UINT(st.size, (size_t)target_size);
    ASSERT_EQ_UINT(st.patch_count, 0);
    ASSERT_TRUE(!st.modified);

    /* Verify reads from mmap base */
    ASSERT_EQ_UINT(buf_read_byte(&st, 0), 0x7F);
    ASSERT_EQ_UINT(buf_read_byte(&st, (size_t)target_size - 1), 0xAA);

    /* Insert/delete must be rejected in mmap mode */
    ASSERT_TRUE(!buf_insert_byte(&st, 0, 0xFF));
    ASSERT_TRUE(!buf_delete_byte(&st, 0));

    /* Apply sparse byte patches across distant offsets */
    size_t mid_off = (size_t)target_size / 2;
    ASSERT_TRUE(buf_write_byte(&st, 1, 'X'));
    ASSERT_TRUE(buf_write_byte(&st, mid_off, 0xDE));
    ASSERT_TRUE(buf_write_byte(&st, (size_t)target_size - 2, 0x99));
    ASSERT_EQ_UINT(st.patch_count, 3);
    ASSERT_TRUE(st.modified);
    ASSERT_TRUE(buf_is_dirty(&st, mid_off));
    ASSERT_TRUE(!buf_is_dirty(&st, mid_off + 1));

    /* Verify slice read merges mmap base and sparse patches */
    uint8_t slice[4] = {0};
    buf_read_slice(&st, 0, slice, 4);
    ASSERT_EQ_UINT(slice[0], 0x7F);
    ASSERT_EQ_UINT(slice[1], 'X');
    ASSERT_EQ_UINT(slice[2], 'L');
    ASSERT_EQ_UINT(slice[3], 'F');

    /* Verify search finds patched bytes inside mmap file ({ 0x7F, 'X', 'L', 'F' }) */
    size_t found = 0;
    ASSERT_TRUE(search_find_next(&st, "hex:7f 58 4c 46", 0, &found));
    ASSERT_EQ_UINT(found, 0);

    /* Undo/redo in mmap mode */
    ASSERT_TRUE(buf_undo(&st)); /* Reverts offset target_size - 2 back to 0x55 */
    ASSERT_EQ_UINT(buf_read_byte(&st, (size_t)target_size - 2), 0x55);
    ASSERT_EQ_UINT(st.patch_count, 2);

    ASSERT_TRUE(buf_redo(&st)); /* Re-applies 0x99 */
    ASSERT_EQ_UINT(buf_read_byte(&st, (size_t)target_size - 2), 0x99);
    ASSERT_EQ_UINT(st.patch_count, 3);

    /* Atomic save streams mmap base + sparse patches and remaps cleanly */
    ASSERT_TRUE(buf_save_atomic(&st));
    ASSERT_TRUE(!st.modified);
    ASSERT_EQ_UINT(st.patch_count, 0);
    ASSERT_EQ_UINT(buf_read_byte(&st, 1), 'X');
    ASSERT_EQ_UINT(buf_read_byte(&st, mid_off), 0xDE);
    ASSERT_EQ_UINT(buf_read_byte(&st, (size_t)target_size - 2), 0x99);

    struct stat sb;
    ASSERT_EQ_INT(stat(tmp_path, &sb), 0);
    ASSERT_EQ_UINT(sb.st_mode & 0777, 0640);
    ASSERT_EQ_UINT(sb.st_size, target_size);

    buf_free(&st);
    unlink(tmp_path);
}


static void test_render_addr_digits(void) {
    /* 32-bit range (<= 4 GB -> 8 hex digits) */
    ASSERT_EQ_INT(render_addr_digits(0), 8);
    ASSERT_EQ_INT(render_addr_digits(512), 8);
    ASSERT_EQ_INT(render_addr_digits((size_t)0xFFFFFFFFUL), 8);

#if SIZE_MAX > 0xFFFFFFFFUL
    /* 48-bit range (> 4 GB up to 256 TB -> 12 hex digits) */
    ASSERT_EQ_INT(render_addr_digits((size_t)0x100000000ULL), 12);
    ASSERT_EQ_INT(render_addr_digits((size_t)(500ULL * 1024ULL * 1024ULL * 1024ULL)), 12); /* 500 GB NVMe */
    ASSERT_EQ_INT(render_addr_digits((size_t)0xFFFFFFFFFFFFULL), 12);

    /* 64-bit range (> 256 TB -> 16 hex digits) */
    ASSERT_EQ_INT(render_addr_digits((size_t)0x1000000000000ULL), 16);
    ASSERT_EQ_INT(render_addr_digits(SIZE_MAX), 16);
#endif
}

static void test_stream_load(void) {
    /* 1. Multi-chunk binary stream exceeding the 64 KB internal read chunk */
    int pfd[2];
    ASSERT_EQ_INT(pipe(pfd), 0);

    /* Stay under Linux's 65,536-byte pipe buffer capacity when writing before reading */
    const size_t stream_len = 32768;
    uint8_t *src = malloc(stream_len);
    ASSERT_TRUE(src != NULL);
    for (size_t i = 0; i < stream_len; i++) {
        src[i] = (uint8_t)((i * 31 + 7) & 0xFF);
    }
    /* Plant ELF magic at offset 0 to verify tagger works on streamed buffers */
    src[0] = 0x7F;
    src[1] = 'E';
    src[2] = 'L';
    src[3] = 'F';

    /* Write in chunks and close write end to signal EOF */
    size_t sent = 0;
    while (sent < stream_len) {
        size_t step = (stream_len - sent > 8192) ? 8192 : (stream_len - sent);
        ssize_t n = write(pfd[1], src + sent, step);
        ASSERT_TRUE(n > 0);
        sent += (size_t)n;
    }
    close(pfd[1]);

    hexed_state_t st;
    ASSERT_TRUE(buf_init(&st));
    ASSERT_TRUE(buf_load_stream(&st, pfd[0]));
    close(pfd[0]);

    ASSERT_EQ_UINT(st.size, stream_len);
    ASSERT_TRUE(st.filename == NULL);
    ASSERT_TRUE(!st.is_mmap);
    ASSERT_TRUE(!st.is_block_dev);
    ASSERT_TRUE(!st.modified);
    ASSERT_EQ_INT(memcmp(st.data, src, stream_len), 0);
    ASSERT_EQ_INT(inspect_tag_byte(&st, 0, NULL), TAG_ELF_HEADER);

    /* Verify editing works on streamed buffer */
    ASSERT_TRUE(buf_write_byte(&st, 4, 0x02));
    ASSERT_TRUE(st.modified);
    ASSERT_EQ_UINT(buf_read_byte(&st, 4), 0x02);

    buf_free(&st);
    free(src);

    /* 2. Empty pipe (immediate EOF -> 0-byte buffer) */
    ASSERT_EQ_INT(pipe(pfd), 0);
    close(pfd[1]);

    ASSERT_TRUE(buf_init(&st));
    ASSERT_TRUE(buf_load_stream(&st, pfd[0]));
    close(pfd[0]);

    ASSERT_EQ_UINT(st.size, 0);
    ASSERT_TRUE(st.filename == NULL);
    ASSERT_TRUE(!st.modified);

    buf_free(&st);
}

int main(void) {
    test_buffer_edits_and_undo_redo();
    test_atomic_save_and_load();
    test_endian_inspector();
    test_signature_tagging();
    test_gpt_signature_tagging();
    test_search_patterns();
    test_mmap_sparse_patching();
    test_render_addr_digits();
    test_stream_load();

    if (tests_failed == 0) {
        printf("PASS: %d/%d assertions passed.\n", tests_run, tests_run);
        return 0;
    }
    fprintf(stderr, "FAILED: %d/%d assertions failed.\n", tests_failed, tests_run);
    return 1;
}