# hexED

```text
_                 ______ _____  
| |               |  ____|  __ \ 
| |__   _____  __ | |__  | |  | |
| '_ \ / _ \ \/ / |  __| | |  | |
| | | |  __/>  <  | |____| |__| |
|_| |_|\___/_/\_\ |______|_____/ 

hexED v1.0.0 -- zero-dependency C99 hex editor
```

![hexed-FAT-disk](images/hexed-FAT-disk.png)

A fast, zero-dependency terminal hex editor written in strict C99 (`-Wall -Wextra -pedantic`). Built for inspecting and patching raw binary files, boot sectors, ELF executables, and tracker modules directly in the terminal.

![hexed-EFI-GPT-disk](images/hexed-EFI-GPT-disk.png)

## Features

- **Zero External Dependencies:** Pure C99 and POSIX `termios`—no `ncurses` or external libraries required.
- **Flicker-Free Rendering:** Alternate screen buffer with single-write heap-buffered frame output and dynamic column scaling (`16` or `8` bytes per row).
- **Live Data Inspector:** Real-time decoding at the cursor offset for `u8`/`i8`, `u16`/`i16`, `u32`/`i32`, `u64`/`i64`, `f32`, and raw binary bits with instant Little-Endian / Big-Endian toggling (`Ctrl+E`).
- **Magic-Byte Structure Highlighting:** Automatically detects and colorizes:
  - **ELF Headers** (`\x7fELF` magic, 32/64-bit class, endianness, `e_type`, `e_machine`, `e_entry`)
  - **MBR / x86 Boot Sectors** (446-byte bootstrap code, 4 partition table entries, `0x55AA` boot signature)
  - **Amiga ProTracker Modules** (`M.K.`, `4CHN`, `8CHN` signatures and song title header)
- **Overwrite & Insert Modes:** Nibble-level hex editing and direct ASCII gutter editing with full undo/redo history (`Ctrl+Z` / `Ctrl+R`).
- **Crash-Safe Atomic Saves:** Writes to a temporary file (`mkstemp`), flushes with `fsync`, preserves file permissions, and atomically replaces the target via `rename`.
- **Search & Navigation:** Wrap-around ASCII or `hex:` byte-pattern search, direct hex/decimal offset jumping (`Ctrl+G` or## Building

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

### Usage
```bash
hexed [OPTIONS] <file> [+OFFSET]
```

### Examples
```bash
# Open a binary at byte offset 0
hexed firmware.bin

# Jump straight to the MBR boot signature at 0x1FE
hexed boot.bin +0x1FE

# Open a system binary in read-only mode
hexed -r /bin/ls
```
