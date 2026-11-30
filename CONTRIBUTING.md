# Contributing to hexED

Thank you for your interest in contributing to **hexED**! Whether you are reporting a bug, adding a new binary header signature tagger, or improving terminal rendering, please review the guidelines below.

## Core Design Principles

1. **Zero External Dependencies:** `hexED` relies strictly on standard C99 (`-std=c99`) and POSIX APIs (`termios`, `mmap`, `ioctl`). Do not introduce external libraries such as `ncurses`, `glib`, or third-party parsers.
2. **Strict Warning Hygiene:** All code must compile cleanly with zero warnings under both GCC and Clang with:
   ```sh
   -std=c99 -Wall -Wextra -pedantic -D_POSIX_C_SOURCE=200809L
