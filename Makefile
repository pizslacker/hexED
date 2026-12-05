CC      ?= cc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -D_POSIX_C_SOURCE=200809L
LDFLAGS ?=

TARGET      := hexed
TEST_TARGET := test_hexed
SRCS        := src/main.c src/terminal.c src/buffer.c src/inspector.c src/search.c src/render.c
OBJS        := $(SRCS:.c=.o)
CORE_OBJS   := src/buffer.o src/inspector.o src/search.o src/render.o

PREFIX  ?= /usr/local
BINDIR  := $(PREFIX)/bin
MANDIR   ?= $(PREFIX)/share/man/man1

.PHONY: all debug release sanitize check clean install uninstall

all: release

debug: CFLAGS += -O0 -g3 -DDEBUG
debug: $(TARGET)

release: CFLAGS += -O2 -DNDEBUG
release: LDFLAGS += -s
release: $(TARGET)

sanitize: CFLAGS += -O1 -g3 -fsanitize=address,undefined -fno-omit-frame-pointer
sanitize: LDFLAGS += -fsanitize=address,undefined
sanitize: $(TARGET) $(TEST_TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

$(TEST_TARGET): tests/test_hexed.c $(CORE_OBJS) src/hexed.h
	$(CC) $(CFLAGS) -o $@ tests/test_hexed.c $(CORE_OBJS) $(LDFLAGS) -lm

check: $(TEST_TARGET)
	./$(TEST_TARGET)

src/%.o: src/%.c src/hexed.h
	$(CC) $(CFLAGS) -c -o $@ $<

install: release
	install -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(MANDIR)
	install -m 755 $(TARGET) $(DESTDIR)$(BINDIR)/$(TARGET)
	install -m 644 hexed.1 $(DESTDIR)$(MANDIR)/hexed.1

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(TARGET)

clean:
	rm -f $(TARGET) $(TEST_TARGET) $(OBJS)