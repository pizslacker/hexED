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
    size_t to_read = (avail < sizeof(p)) ? avail : sizeof(p);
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

    /* Read first 1152 bytes (0x480) through buf_read_slice so mmap patches are respected */
    uint8_t hdr[1152] = {0};
    size_t hdr_len = (st->size < sizeof(hdr)) ? st->size : sizeof(hdr);
    buf_read_slice(st, 0, hdr, hdr_len);

    /* 1. ELF Header detection (\x7fELF) */
    if (hdr_len >= 52 && memcmp(hdr, "\x7f" "ELF", 4) == 0) {
        bool is_64 = (hdr[4] == 2);
        size_t ehdr_size = is_64 ? 64 : 52;
        if (offset < ehdr_size) {
            if (offset < 4)  *desc_out = "ELF: Magic (0x7F 'ELF')";
            else if (offset == 4) *desc_out = is_64 ? "ELF: Class (64-bit)" : "ELF: Class (32-bit)";
            else if (offset == 5) *desc_out = (hdr[5] == 1) ? "ELF: Little-Endian" : "ELF: Big-Endian";
            else if (offset >= 16 && offset < 18) *desc_out = "ELF: e_type (Object/Exec/Dyn)";
            else if (offset >= 18 && offset < 20) *desc_out = "ELF: e_machine (Arch)";
            else if (is_64 && offset >= 24 && offset < 32) *desc_out = "ELF: e_entry (Entry Point)";
            else if (!is_64 && offset >= 24 && offset < 28) *desc_out = "ELF: e_entry (Entry Point)";
            else *desc_out = "ELF: Header Field";
            return TAG_ELF_HEADER;
        }
    }

    /* 2. GUID Partition Table (GPT) detection ("EFI PART" at LBA 1 / 0x200) */
    bool has_gpt = (hdr_len >= 0x25C && memcmp(hdr + 0x200, "EFI PART", 8) == 0);
    if (has_gpt) {
        if (offset >= 0x200 && offset < 0x25C) {
            size_t rel = offset - 0x200;
            if (rel < 0x08)      *desc_out = "GPT: Signature ('EFI PART')";
            else if (rel < 0x0C) *desc_out = "GPT: Revision (1.0)";
            else if (rel < 0x10) *desc_out = "GPT: Header Size (92 bytes)";
            else if (rel < 0x14) *desc_out = "GPT: Header CRC32";
            else if (rel < 0x18) *desc_out = "GPT: Reserved (Zero)";
            else if (rel < 0x20) *desc_out = "GPT: Current LBA (Header Location)";
            else if (rel < 0x28) *desc_out = "GPT: Backup LBA";
            else if (rel < 0x30) *desc_out = "GPT: First Usable LBA";
            else if (rel < 0x38) *desc_out = "GPT: Last Usable LBA";
            else if (rel < 0x48) *desc_out = "GPT: Disk GUID";
            else if (rel < 0x50) *desc_out = "GPT: Partition Entries Start LBA";
            else if (rel < 0x54) *desc_out = "GPT: Number of Partition Entries";
            else if (rel < 0x58) *desc_out = "GPT: Partition Entry Size (128 bytes)";
            else                 *desc_out = "GPT: Partition Array CRC32";
            return TAG_GPT_HEADER;
        }
        /* Highlight LBA 2 (0x400..0x47F) as first 128-byte GPT Partition Entry when present */
        if (hdr_len >= 0x480 && offset >= 0x400 && offset < 0x480) {
            size_t rel = offset - 0x400;
            if (rel < 0x10)      *desc_out = "GPT Entry #1: Partition Type GUID";
            else if (rel < 0x20) *desc_out = "GPT Entry #1: Unique Partition GUID";
            else if (rel < 0x28) *desc_out = "GPT Entry #1: Starting LBA";
            else if (rel < 0x30) *desc_out = "GPT Entry #1: Ending LBA";
            else if (rel < 0x38) *desc_out = "GPT Entry #1: Attribute Flags";
            else                 *desc_out = "GPT Entry #1: Partition Name (UTF-16LE)";
            return TAG_GPT_ENTRY;
        }
    }

    /* 3. MBR / Protective MBR at LBA 0 (0x55AA at 0x1FE) */
    if (hdr_len >= 512 && hdr[510] == 0x55 && hdr[511] == 0xAA) {
        if (offset < 446) {
            *desc_out = has_gpt ? "Protective MBR: Boot Code" : "MBR: Bootstrap Code (0x7C00)";
            return TAG_MBR_CODE;
        }
        if (offset >= 446 && offset < 510) {
            size_t part = (offset - 446) / 16;
            static const char *mbr_labels[4] = {
                "MBR: Partition Entry #1",
                "MBR: Partition Entry #2",
                "MBR: Partition Entry #3",
                "MBR: Partition Entry #4"
            };
            static const char *pmbr_labels[4] = {
                "Protective MBR: GPT Guard Entry (0xEE)",
                "Protective MBR: Unused Entry #2",
                "Protective MBR: Unused Entry #3",
                "Protective MBR: Unused Entry #4"
            };
            *desc_out = has_gpt ? pmbr_labels[part] : mbr_labels[part];
            return TAG_MBR_PARTITION;
        }
        if (offset == 510 || offset == 511) {
            *desc_out = "MBR: Boot Signature (0x55AA)";
            return TAG_MBR_SIG;
        }
    }

    /* 4. Amiga ProTracker .MOD detection ("M.K." / "4CHN" / "8CHN" at 0x438) */
    if (hdr_len >= 1084 &&
        (memcmp(hdr + 1080, "M.K.", 4) == 0 ||
         memcmp(hdr + 1080, "4CHN", 4) == 0 ||
         memcmp(hdr + 1080, "8CHN", 4) == 0)) {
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