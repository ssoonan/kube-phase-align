# Makefile for Phase Hook System
#
# Builds two approaches for phase alignment:
#   1. phase-wrapper   - NRI wrapper approach (argument injection)
#   2. libphase_hook.so - LD_PRELOAD approach (transparent hooking)
#
# Usage:
#   make              - Build all targets
#   make wrapper      - Build phase-wrapper only
#   make hook         - Build libphase_hook.so only
#   make install      - Install to /opt/nri/hooks/ (requires sudo)
#   make clean        - Remove build artifacts

CC = gcc
CFLAGS = -O2 -Wall -Wextra -std=c11 -D_GNU_SOURCE

# Wrapper binary (static linking for portability)
WRAPPER = phase-wrapper
WRAPPER_SRC = phase-wrapper.c
WRAPPER_LDFLAGS = -static

# LD_PRELOAD hook library (shared library)
HOOK_LIB = libphase_hook.so
HOOK_SRC = libphase_hook.c phase_client.c
HOOK_OBJS = libphase_hook.o phase_client.o
HOOK_LDFLAGS = -shared -ldl -lpthread

# Installation directory
INSTALL_DIR = /opt/nri/hooks

# Default target: build all
all: $(WRAPPER) $(HOOK_LIB)

# Wrapper binary
wrapper: $(WRAPPER)

$(WRAPPER): $(WRAPPER_SRC)
	@echo "Building $(WRAPPER)..."
	$(CC) $(CFLAGS) -o $(WRAPPER) $(WRAPPER_SRC) $(WRAPPER_LDFLAGS)
	@echo "Build complete: $(WRAPPER)"
	@ls -lh $(WRAPPER)

# LD_PRELOAD hook library
hook: $(HOOK_LIB)

$(HOOK_LIB): $(HOOK_OBJS)
	@echo "Linking $(HOOK_LIB)..."
	$(CC) $(HOOK_LDFLAGS) -o $(HOOK_LIB) $(HOOK_OBJS)
	@echo "Build complete: $(HOOK_LIB)"
	@ls -lh $(HOOK_LIB)

libphase_hook.o: libphase_hook.c phase_client.h
	@echo "Compiling libphase_hook.c..."
	$(CC) $(CFLAGS) -fPIC -c libphase_hook.c

phase_client.o: phase_client.c phase_client.h
	@echo "Compiling phase_client.c..."
	$(CC) $(CFLAGS) -fPIC -c phase_client.c

# Clean build artifacts
clean:
	@echo "Cleaning build artifacts..."
	rm -f $(WRAPPER) $(HOOK_LIB) *.o

# Install both wrapper and hook library
install: $(WRAPPER) $(HOOK_LIB)
	@echo "Installing to $(INSTALL_DIR)..."
	mkdir -p $(INSTALL_DIR)
	install -m 755 $(WRAPPER) $(INSTALL_DIR)/$(WRAPPER)
	install -m 755 $(HOOK_LIB) $(INSTALL_DIR)/$(HOOK_LIB)
	@echo "Installation complete:"
	@ls -lh $(INSTALL_DIR)/$(WRAPPER) $(INSTALL_DIR)/$(HOOK_LIB)

# Uninstall
uninstall:
	@echo "Removing installed files..."
	rm -f $(INSTALL_DIR)/$(WRAPPER) $(INSTALL_DIR)/$(HOOK_LIB)

.PHONY: all wrapper hook clean install uninstall
