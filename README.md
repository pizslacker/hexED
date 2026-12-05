# hexED

```text
    _                 ______ _____  
    | |               |  ____|  __ \ 
    | |__   _____  __ | |__  | |  | |
    | '_ \ / _ \ \/ / |  __| | |  | |
    | | | |  __/>  <  | |____| |__| |
    |_| |_|\___/_/\_\ |______|_____/ 

hexED v1.1.0 -- zero-dependency C99 hex editor
```

A fast, zero-dependency terminal (`CLI`) hex editor written in strict C99 (`-Wall -Wextra -pedantic`).

Built for inspecting and patching raw binary files, boot sectors, ELF executables, and tracker modules directly in the terminal.

## Usage
```bash
hexed [OPTIONS] [<file_or_device> [+OFFSET]]
```

![hexed-FAT-disk](images/hexed-FAT-disk.png)
*Figure 1: hexED reading a FAT block device.*

## Features

- **Zero External Dependencies:** Pure C99 (`-Wall -Wextra -pedantic`) and POSIX `termios`—no `ncurses` or external libraries required.
- **Hybrid Memory & `mmap` Backing:** Loads files under 64 MB into RAM for full overwrite/insert/delete editing, and switches automatically to zero-copy `mmap` with a binary-searched sparse patch overlay for multi-gigabyte disk images and ISOs.
- **Piped `stdin` Streaming:** Pipe binary streams directly from command pipelines (e.g., `dd`, `xxd -r`, `objcopy`, or `curl`) into `hexED`; standard input is drained into RAM before reopening `/dev/tty` for interactive keyboard/mouse inspection and `Save as:` export.
- **Raw Block Device Inspection:** Detects Linux block devices (`/dev/sdX`, `/dev/nvme0n1`, `/dev/loop0`) via `S_ISBLK` and queries exact capacity with `BLKGETSIZE64` for safe inspection and in-place sector patching.
- **Auto-Scaling Address Widths:** Dynamically scales offset columns between 8 digits (`<= 4 GB`), 12 digits (`> 4 GB` up to `256 TB`), and 16 digits (`> 256 TB`), adjusting row byte density (`16` or `8` bytes per row) to fit terminal width.
- **Live Data Inspector:** Real-time decoding at the cursor offset for `u8`/`i8`, `u16`/`i16`, `u32`/`i32`, `u64`/`i64`, `f32`, and raw binary bits with instant Little-Endian / Big-Endian toggling (`Ctrl+E`).
- **Magic-Byte Structure Highlighting:** Automatically detects, colorizes, and labels:
  - **GUID Partition Tables (GPT):** `"EFI PART"` header fields at LBA 1 (`0x200`–`0x25B`), Protective MBR guard entry (`0xEE`), and GPT Partition Entry #1 (`0x400`–`0x47F`)
  - **MBR / x86 Boot Sectors:** 446-byte bootstrap code, 4 partition table entries (`0x1BE`–`0x1FD`), and `0x55AA` boot signature
  - **ELF Headers:** `\x7fELF` magic, 32/64-bit class, endianness, `e_type`, `e_machine`, and `e_entry`
  - **Amiga ProTracker Modules:** `M.K.`, `4CHN`, `8CHN` signatures and song title header
- **Centered Splash Screen & New Buffers:** Launching `hexED` with no arguments displays a centered ASCII banner; press `Insert` to create a binary buffer from scratch and `Ctrl+S` to save with an interactive `Save as:` prompt.
- **Overwrite & Insert Modes:** Nibble-level hex editing and direct ASCII gutter editing with full undo/redo history (`Ctrl+Z` / `Ctrl+R`).
- **Crash-Safe Atomic Saves:** Writes regular files to a temporary file (`mkstemp`), flushes with `fsync`, preserves permissions, and atomically replaces the target via `rename`.
- **Search & Navigation:** Wrap-around ASCII or `hex:` byte-pattern search (`/` and `n`), direct hex/decimal offset jumping (`Ctrl+G` or `+OFFSET` CLI flag), and SGR mouse click support.

![hexed-EFI-GPT-disk](images/hexed-EFI-GPT-disk.png)
*Figure 2: hexED reading a GPT/EFI block device.*

### Building
```bash
# Release build (-O2 -s)
make

# Debug build (-O0 -g3)
make debug

# AddressSanitizer + UndefinedBehaviorSanitizer build
make sanitize

# Run unit test suite
make check

# Install to /usr/local/bin
sudo make install
```

### Examples
```bash
# Launch with the centered splash screen (press Insert to start a new buffer)
hexed

# Open a binary at byte offset 0
hexed firmware.bin

# Jump straight to the MBR boot signature at 0x1FE
hexed boot.bin +0x1FE

# Inspect a GPT partition table on a raw block device in read-only mode
sudo hexed -r /dev/nvme0n1 +0x200

# Pipe a binary stream from stdin and jump to offset 0x40
head -c 4096 /dev/urandom | hexed +0x40

# Inspect the first 512 bytes (MBR sector) of a drive via dd
sudo dd if=/dev/nvme0n1 bs=512 count=1 status=none | hexed
```

### Project structure
```text
hexed/
├── .github/
│   └── workflows/
│       └── main.yml         # GCC/Clang matrix builds, unit tests & ASan/UBSan checks
├── src/
│   ├── hexed.h              # Core state struct, enums, keycodes & module declarations
│   ├── main.c               # CLI parsing, event loop, SGR mouse & keyboard input
│   ├── buffer.c             # Hybrid heap/mmap engine, sparse patch overlay & atomic I/O
│   ├── render.c             # ANSI escape framebuffer, auto-scaling offsets & hexED splash
│   ├── inspector.c          # Live LE/BE data decoder & GPT/MBR/ELF/MOD tagger
│   ├── search.c             # Wrap-around ASCII & hex byte-pattern scanner
│   └── terminal.c           # Raw POSIX termios setup, SIGWINCH & interactive prompts
├── tests/
│   └── test_hexed.c         # Headless unit test suite (edits, mmap, GPT, search, scaling)
├── Makefile                 # Builds release, debug, check (tests), sanitize & install targets
├── hexed.1                  # Groff manpage documentation
├── README.md                # Project overview, features, usage examples & keybindings
├── CONTRIBUTING.md          # C99 coding standards, sanitizer rules & PR checklist
└── LICENSE                  # GNU General Public License v3.0 (GPLv3)
```

### License

This project is open-source software licensed under the GNU General Public License v3.0 (GPLv3). See the [LICENSE](LICENSE) file for terms and conditions.

Copyright (C) k!M/pizslacker 2026
