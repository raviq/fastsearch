# ─────────────────────────────────────────────────────────────
# FastSearch Makefile
# ─────────────────────────────────────────────────────────────

CC        := gcc
CFLAGS    := -O3 -march=native -Wall -Wextra -std=c99 -D_GNU_SOURCE
TARGET    := fastsearch

# macOS doesn't have librt (clock_gettime is in libc)
UNAME_S   := $(shell uname -s)
ifeq ($(UNAME_S),Linux)
    LDFLAGS := -lrt -lm
else
    LDFLAGS :=
endif
SRC       := fastsearch.c
PREFIX    := /usr/local
BINDIR    := $(PREFIX)/bin

# ─── Targets ────────────────────────────────────────────────

.PHONY: all clean install uninstall test help debug release

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)
	@echo ""
	@echo "  Build complete: ./$(TARGET)"
	@echo "  Run './$(TARGET) help' for usage."
	@echo ""

# Debug build with sanitizers and symbols
debug: CFLAGS := -g -O0 -Wall -Wextra -std=c99 -D_GNU_SOURCE -fsanitize=address,undefined
debug: LDFLAGS := -lrt -fsanitize=address,undefined
debug: $(SRC)
	$(CC) $(CFLAGS) -o $(TARGET) $< $(LDFLAGS)
	@echo "  Debug build complete (AddressSanitizer + UBSan enabled)"

# Explicit release (same as default)
release: all

# ─── Install / Uninstall ───────────────────────────────────

install: $(TARGET)
	@echo "Installing $(TARGET) to $(BINDIR)..."
	install -d $(BINDIR)
	install -m 755 $(TARGET) $(BINDIR)/$(TARGET)
	@echo "  Installed: $(BINDIR)/$(TARGET)"

uninstall:
	@echo "Removing $(BINDIR)/$(TARGET)..."
	rm -f $(BINDIR)/$(TARGET)
	@echo "  Uninstalled."

# ─── Test ──────────────────────────────────────────────────

test: $(TARGET)
	@echo ""
	@echo "Running test suite..."
	@echo ""
	@bash test/run_tests.sh
	@echo ""

# ─── Clean ─────────────────────────────────────────────────

clean:
	rm -f $(TARGET) .fastsearch.idx
	@echo "  Cleaned."

# ─── Help ──────────────────────────────────────────────────

help:
	@echo ""
	@echo "  FastSearch Makefile"
	@echo "  ─────────────────────────────────────"
	@echo "  make              Build optimized binary"
	@echo "  make debug        Build with sanitizers + debug symbols"
	@echo "  make test         Run the full test suite"
	@echo "  make install      Install to $(BINDIR)"
	@echo "  make uninstall    Remove from $(BINDIR)"
	@echo "  make clean        Remove build artifacts"
	@echo "  make help         Show this message"
	@echo ""
