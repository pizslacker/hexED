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

#include <string.h>

static uint16_t read_u16(const uint8_t *p, endian_t endian) {
    if (endian == ENDIAN_LITTLE) {
        return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
    }
    return ((uint16_t)p[0] << 8) | (uint16_t)p[1];
}

static uint32_t read_u32(const uint8_t *p, endian_t endian) {
    if (endian == ENDIAN_LITTLE) {
        return (uint32_t)p[0]
             | ((uint32_t)p[1] << 8)
             | ((uint32_t)p[2] << 16)
             | ((uint32_t)p[3] << 24);
    }
    return ((uint32_t)p[0] << 24)
         | ((uint32_t)p[1] << 16)
         | ((uint32_t)p[2] << 8)
         | (uint32_t)p[3];
}

static uint64_t read_u64(const uint8_t *p, endian_t endian) {
    if (endian == ENDIAN_LITTLE) {
        return (uint64_t)p[0]
             | ((uint64_t)p[1] << 8)
             | ((uint64_t)p[2] << 16)
             | ((uint64_t)p[3] << 24)
             | ((uint64_t)p[4] << 32)
             | ((uint64_t)p[5] << 40)
             | ((uint64_t)p[6] << 48)
             | ((uint64_t)p[7] << 56);
    }
    return ((uint64_t)p[0] << 56)
         | ((uint64_t)p[1] << 48)
         | ((uint64_t)p[2] << 40)
         | ((uint64_t)p[3] << 32)
         | ((uint64_t)p[4] << 24)
         | ((uint64_t)p[5] << 16)
         | ((uint64_t)p[6] << 8)
         | (uint64_t)p[7];
}

void inspect_at(const hexed_state_t *st, size_t offset, inspector_values_t *out) {
    memset(out, 0, sizeof(*out));
    if (!st->data || offset >= st->size) {
        strcpy(out->bits, "--------");
        return;
    }

    size_t avail = st->size - offset;
    out->avail = avail;
    uint8_t p[8] = {0};
size_t to_read = (avail < 8) ? avail : 8;
buf_read_slice(st, offset, p, to_read);

    out->u8 = p[0];
    memcpy(&out->i8, &out->u8, sizeof(int8_t));

    for (int i = 0; i < 8; i++) {
        out->bits[i] = (out->u8 & (1u << (7 - i))) ? '1' : '0';
    }
    out->bits[8] = '\0';

    if (avail >= 2) {
        out->u16 = read_u16(p, st->endian);
        memcpy(&out->i16, &out->u16, sizeof(int16_t));
    }
    if (avail >= 4) {
        out->u32 = read_u32(p, st->endian);
        memcpy(&out->i32, &out->u32, sizeof(int32_t));
        memcpy(&out->f32, &out->u32, sizeof(float));
    }
    if (avail >= 8) {
        out->u64 = read_u64(p, st->endian);
        memcpy(&out->i64, &out->u64, sizeof(int64_t));
        memcpy(&out->f64, &out->u64, sizeof(double));
    }
}

byte_tag_t inspect_tag_byte(const hexed_state_t *st, size_t offset, const char **desc_out) {
    const char *dummy = NULL;
    if (!desc_out) desc_out = &dummy;
    *desc_out = NULL;

    if (!st->data || st->size == 0) return TAG_NONE;

    /* 1. ELF Header detection (\x7fELF) */
    if (st->size >= 52 && memcmp(st->data, "\x7f" "ELF", 4) == 0) {
        bool is_64 = (st->data[4] == 2);
        size_t ehdr_size = is_64 ? 64 : 52;
        if (offset < ehdr_size) {
            if (offset < 4)  *desc_out = "ELF: Magic (0x7F 'ELF')";
            else if (offset == 4) *desc_out = is_64 ? "ELF: Class (64-bit)" : "ELF: Class (32-bit)";
            else if (offset == 5) *desc_out = (st->data[5] == 1) ? "ELF: Little-Endian" : "ELF: Big-Endian";
            else if (offset >= 16 && offset < 18) *desc_out = "ELF: e_type (Object/Exec/Dyn)";
            else if (offset >= 18 && offset < 20) *desc_out = "ELF: e_machine (Arch)";
            else if (is_64 && offset >= 24 && offset < 32) *desc_out = "ELF: e_entry (Entry Point)";
            else if (!is_64 && offset >= 24 && offset < 28) *desc_out = "ELF: e_entry (Entry Point)";
            else *desc_out = "ELF: Header Field";
            return TAG_ELF_HEADER;
        }
    }

    /* 2. MBR / 512-byte x86 Boot Sector detection (0x55AA at 0x1FE) */
    if (st->size >= 512 && st->data[510] == 0x55 && st->data[511] == 0xAA) {
        if (offset < 446) {
            *desc_out = "MBR: Bootstrap Code (0x7C00)";
            return TAG_MBR_CODE;
        }
        if (offset >= 446 && offset < 510) {
            size_t part = (offset - 446) / 16;
            static const char *part_labels[4] = {
                "MBR: Partition Entry #1",
                "MBR: Partition Entry #2",
                "MBR: Partition Entry #3",
                "MBR: Partition Entry #4"
            };
            *desc_out = part_labels[part];
            return TAG_MBR_PARTITION;
        }
        if (offset == 510 || offset == 511) {
            *desc_out = "MBR: Boot Signature (0x55AA)";
            return TAG_MBR_SIG;
        }
    }

    /* 3. Amiga ProTracker .MOD detection ("M.K." / "4CHN" / "8CHN" at 0x438) */
    if (st->size >= 1084 &&
        (memcmp(st->data + 1080, "M.K.", 4) == 0 ||
         memcmp(st->data + 1080, "4CHN", 4) == 0 ||
         memcmp(st->data + 1080, "8CHN", 4) == 0)) {
        if (offset < 20) {
            *desc_out = "MOD: Song Title";
            return TAG_MOD_TITLE;
        }
        if (offset >= 1080 && offset < 1084) {
            *desc_out = "MOD: ProTracker Signature";
            return TAG_MOD_MAGIC;
        }
    }

    return TAG_NONE;
}
