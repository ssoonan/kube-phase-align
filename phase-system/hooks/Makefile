# Makefile for Phase Hook System
#
# Builds multiple approaches for phase alignment:
#   1. phase-wrapper            - NRI wrapper approach (argument injection)
#   2. libphase_hook.so         - LD_PRELOAD approach (clock_nanosleep hooking)
#   3. libphase_hook_sched.so   - LD_PRELOAD approach (sched_setscheduler hooking)
#
# Usage:
#   make              - Build all targets
#   make wrapper      - Build phase-wrapper only
#   make hook         - Build libphase_hook.so only
#   make hook-sched   - Build libphase_hook_sched.so only
#   make install      - Install to /opt/nri/hooks/ (requires sudo)
#   make clean        - Remove build artifacts

CC = gcc
CFLAGS = -O2 -Wall -Wextra -std=c11 -D_GNU_SOURCE

# Wrapper binary (static linking for portability)
WRAPPER = phase-wrapper
WRAPPER_SRC = phase-wrapper.c
WRAPPER_LDFLAGS = -static

# LD_PRELOAD hook library - clock_nanosleep version (shared library)
HOOK_LIB = libphase_hook.so
HOOK_SRC = libphase_hook.c phase_client.c
HOOK_OBJS = libphase_hook.o phase_client.o
HOOK_LDFLAGS = -shared -ldl -lpthread

# LD_PRELOAD hook library - sched_setscheduler version (shared library)
HOOK_SCHED_LIB = libphase_hook_sched.so
HOOK_SCHED_SRC = libphase_hook_sched.c phase_client.c
HOOK_SCHED_OBJS = libphase_hook_sched.o phase_client_sched.o
HOOK_SCHED_LDFLAGS = -shared -ldl -lpthread

# Installation directory
INSTALL_DIR = /opt/nri/hooks

# Default target: build all
all: $(WRAPPER) $(HOOK_LIB) $(HOOK_SCHED_LIB)

# Wrapper binary
wrapper: $(WRAPPER)

$(WRAPPER): $(WRAPPER_SRC)
	@echo "Building $(WRAPPER)..."
	$(CC) $(CFLAGS) -o $(WRAPPER) $(WRAPPER_SRC) $(WRAPPER_LDFLAGS)
	@echo "Build complete: $(WRAPPER)"
	@ls -lh $(WRAPPER)

# LD_PRELOAD hook library - clock_nanosleep version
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
	@echo "Compiling phase_client.c (for clock_nanosleep hook)..."
	$(CC) $(CFLAGS) -fPIC -c phase_client.c -o phase_client.o

# LD_PRELOAD hook library - sched_setscheduler version
hook-sched: $(HOOK_SCHED_LIB)

$(HOOK_SCHED_LIB): $(HOOK_SCHED_OBJS)
	@echo "Linking $(HOOK_SCHED_LIB)..."
	$(CC) $(HOOK_SCHED_LDFLAGS) -o $(HOOK_SCHED_LIB) $(HOOK_SCHED_OBJS)
	@echo "Build complete: $(HOOK_SCHED_LIB)"
	@ls -lh $(HOOK_SCHED_LIB)

libphase_hook_sched.o: libphase_hook_sched.c phase_client.h
	@echo "Compiling libphase_hook_sched.c..."
	$(CC) $(CFLAGS) -fPIC -c libphase_hook_sched.c

phase_client_sched.o: phase_client.c phase_client.h
	@echo "Compiling phase_client.c (for sched_setscheduler hook)..."
	$(CC) $(CFLAGS) -fPIC -c phase_client.c -o phase_client_sched.o

# Clean build artifacts
clean:
	@echo "Cleaning build artifacts..."
	rm -f $(WRAPPER) $(HOOK_LIB) $(HOOK_SCHED_LIB) *.o

# Install all targets
install: $(WRAPPER) $(HOOK_LIB) $(HOOK_SCHED_LIB)
	@echo "Installing to $(INSTALL_DIR)..."
	mkdir -p $(INSTALL_DIR)
	install -m 755 $(WRAPPER) $(INSTALL_DIR)/$(WRAPPER)
	install -m 755 $(HOOK_LIB) $(INSTALL_DIR)/$(HOOK_LIB)
	install -m 755 $(HOOK_SCHED_LIB) $(INSTALL_DIR)/$(HOOK_SCHED_LIB)
	@echo "Installation complete:"
	@ls -lh $(INSTALL_DIR)/$(WRAPPER) $(INSTALL_DIR)/$(HOOK_LIB) $(INSTALL_DIR)/$(HOOK_SCHED_LIB)

# Uninstall
uninstall:
	@echo "Removing installed files..."
	rm -f $(INSTALL_DIR)/$(WRAPPER) $(INSTALL_DIR)/$(HOOK_LIB)

.PHONY: all wrapper hook clean install uninstall
