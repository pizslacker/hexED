CC      ?= cc
CFLAGS  ?= -std=c99 -Wall -Wextra -pedantic -D_POSIX_C_SOURCE=200809L
LDFLAGS ?=

TARGET  := hexed
SRCS    := src/main.c src/terminal.c src/buffer.c src/inspector.c src/search.c src/render.c
OBJS    := $(SRCS:.c=.o)

PREFIX  ?= /usr/local
BINDIR  := $(PREFIX)/bin

.PHONY: all debug release sanitize clean install uninstall

all: release

debug: CFLAGS += -O0 -g3 -DDEBUG
debug: $(TARGET)

release: CFLAGS += -O2 -DNDEBUG
release: LDFLAGS += -s
release: $(TARGET)

sanitize: CFLAGS += -O1 -g3 -fsanitize=address,undefined -fno-omit-frame-pointer
sanitize: LDFLAGS += -fsanitize=address,undefined
sanitize: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

src/%.o: src/%.c src/hexed.h
	$(CC) $(CFLAGS) -c -o $@ $<

install: release
	install -d $(DESTDIR)$(BINDIR)
	install -m 755 $(TARGET) $(DESTDIR)$(BINDIR)/$(TARGET)

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(TARGET)

clean:
	rm -f $(TARGET) $(OBJS)