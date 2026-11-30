# Contributing to hexED

Thank you for your interest in contributing to **hexED**! Whether you are reporting a bug, adding a new binary header signature tagger, or improving terminal rendering, please review the guidelines below.

## Core Design Principles

1. **Zero External Dependencies:** `hexED` relies strictly on standard C99 (`-std=c99`) and POSIX APIs (`termios`, `mmap`, `ioctl`). Do not introduce external libraries such as `ncurses`, `glib`, or third-party parsers.
2. **Strict Warning Hygiene:** All code must compile cleanly with zero warnings under both GCC and Clang with:
   ```sh
   -std=c99 -Wall -Wextra -pedantic -D_POSIX_C_SOURCE=200809L
   ```
3. **Hybrid Memory Safety:** Any feature reading or inspecting buffer contents must use `buf_read_byte()`, `buf_read_slice()`, and `buf_is_dirty()` rather than indexing `st->data` or `st->dirty_map` directly, ensuring compatibility with both heap-backed files (< 64 MB) and zero-copy mmap files / block devices (`>= 64 MB`).

4. **Strict Aliasing & Endian Safety:** Decode multi-byte integers and floating-point values using explicit byte shifts and memcpy rather than pointer casts.

### Development Setup & Verification

Before opening a pull request, verify that your changes pass all build targets and sanitizers:
```bash
# 1. Build the release binary
make clean && make release

# 2. Run the unit test suite
make clean && make check

# 3. Build and run under AddressSanitizer & UndefinedBehaviorSanitizer
make clean && make sanitize && ./test_hexed
```

### Pull Request Checklist

[ ] Code follows existing C99 formatting (4-space indentation, `snake_case` functions/variables, `_t` typedefs).

[ ] New functionality (such as new file-header taggers in `src/inspector.c` or search helpers in `src/search.c`) includes unit tests in `tests/test_hexed.c`.

[ ] `make check` and `make sanitize` pass with zero errors, warnings, or memory leaks.

[ ] CLI flags or keybinding changes are documented in `README.md` and `hexed.1`.

### Reporting Issues

When reporting a bug, please include:
- Your OS, terminal emulator, and compiler version (`gcc --version` or `clang --version`).
- Steps or a minimal binary sample to reproduce the issue.
- Output from a `make sanitize` build if reporting a crash or memory issue.

### License

By contributing to hexED, you agree that your contributions will be licensed under the GNU General Public License v3.0 (GPLv3).
