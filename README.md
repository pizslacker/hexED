# hexed

![hexed](images/hexed.png)

## A Zero-Dependency Terminal Hex Editor

- **The Core**: Dual-pane view (offset, hex bytes, ASCII dump), live editing with overwrite/insert modes, byte-pattern search, and a live data-inspector footer showing the byte under the cursor decoded as `uint8/16/32/64`, little/big endian, float, and binary bits.

- **The Twist**: Add a mini-disassembler pane (even a lightweight custom x86_64 or AArch64 instruction decoder table) or a file-header parser that automatically highlights ELF headers, MBR boot sectors (`0x55AA`), or `.mod/.xm` tracker headers in color.
