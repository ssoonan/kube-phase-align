# Makefile for Phase Hook System
#
# Builds multiple approaches for phase alignment:
#   1. libphase_hook.so         - LD_PRELOAD approach (clock_nanosleep hooking)
#   2. libphase_hook_sched.so   - LD_PRELOAD approach (sched_setscheduler hooking)
#   3. libphase_hook_main.so    - LD_PRELOAD approach (main function hooking) [RECOMMENDED]
#
# Usage:
#   make              - Build all targets
#   make hook         - Build libphase_hook.so only
#   make hook-sched   - Build libphase_hook_sched.so only
#   make hook-main    - Build libphase_hook_main.so only (RECOMMENDED)
#   make install      - Install to /opt/nri/hooks/ (requires sudo)
#   make clean        - Remove build artifacts

CC = gcc
CFLAGS = -O2 -Wall -Wextra -std=c11 -D_GNU_SOURCE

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

# LD_PRELOAD hook library - main function hooking version (shared library) [RECOMMENDED]
HOOK_MAIN_LIB = libphase_hook_main.so
HOOK_MAIN_SRC = libphase_hook_main.c phase_client.c
HOOK_MAIN_OBJS = libphase_hook_main.o phase_client_main.o
HOOK_MAIN_LDFLAGS = -shared -ldl -lpthread

# Installation directory
INSTALL_DIR = /opt/nri/hooks

# Default target: build all
all: $(HOOK_LIB) $(HOOK_SCHED_LIB) $(HOOK_MAIN_LIB)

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

# LD_PRELOAD hook library - main function hooking version [RECOMMENDED]
hook-main: $(HOOK_MAIN_LIB)

$(HOOK_MAIN_LIB): $(HOOK_MAIN_OBJS)
	@echo "Linking $(HOOK_MAIN_LIB)..."
	$(CC) $(HOOK_MAIN_LDFLAGS) -o $(HOOK_MAIN_LIB) $(HOOK_MAIN_OBJS)
	@echo "Build complete: $(HOOK_MAIN_LIB)"
	@ls -lh $(HOOK_MAIN_LIB)

libphase_hook_main.o: libphase_hook_main.c phase_client.h
	@echo "Compiling libphase_hook_main.c..."
	$(CC) $(CFLAGS) -fPIC -c libphase_hook_main.c

phase_client_main.o: phase_client.c phase_client.h
	@echo "Compiling phase_client.c (for main hook)..."
	$(CC) $(CFLAGS) -fPIC -c phase_client.c -o phase_client_main.o

# Clean build artifacts
clean:
	@echo "Cleaning build artifacts..."
	rm -f $(HOOK_LIB) $(HOOK_SCHED_LIB) $(HOOK_MAIN_LIB) *.o

# Install all targets
install: install-hook install-hook-sched install-hook-main

# Install clock_nanosleep hook only
install-hook: $(HOOK_LIB)
	@echo "Installing $(HOOK_LIB) to $(INSTALL_DIR)..."
	mkdir -p $(INSTALL_DIR)
	install -m 755 $(HOOK_LIB) $(INSTALL_DIR)/$(HOOK_LIB)
	@echo "Installation complete:"
	@ls -lh $(INSTALL_DIR)/$(HOOK_LIB)

# Install sched_setscheduler hook only
install-hook-sched: $(HOOK_SCHED_LIB)
	@echo "Installing $(HOOK_SCHED_LIB) to $(INSTALL_DIR)..."
	mkdir -p $(INSTALL_DIR)
	install -m 755 $(HOOK_SCHED_LIB) $(INSTALL_DIR)/$(HOOK_SCHED_LIB)
	@echo "Installation complete:"
	@ls -lh $(INSTALL_DIR)/$(HOOK_SCHED_LIB)

# Install main hook only [RECOMMENDED]
install-hook-main: $(HOOK_MAIN_LIB)
	@echo "Installing $(HOOK_MAIN_LIB) to $(INSTALL_DIR)..."
	mkdir -p $(INSTALL_DIR)
	install -m 755 $(HOOK_MAIN_LIB) $(INSTALL_DIR)/$(HOOK_MAIN_LIB)
	@echo "Installation complete:"
	@ls -lh $(INSTALL_DIR)/$(HOOK_MAIN_LIB)

# Uninstall all
uninstall: uninstall-hook uninstall-hook-sched uninstall-hook-main

# Uninstall clock_nanosleep hook only
uninstall-hook:
	@echo "Removing $(HOOK_LIB)..."
	rm -f $(INSTALL_DIR)/$(HOOK_LIB)

# Uninstall sched_setscheduler hook only
uninstall-hook-sched:
	@echo "Removing $(HOOK_SCHED_LIB)..."
	rm -f $(INSTALL_DIR)/$(HOOK_SCHED_LIB)

# Uninstall main hook only
uninstall-hook-main:
	@echo "Removing $(HOOK_MAIN_LIB)..."
	rm -f $(INSTALL_DIR)/$(HOOK_MAIN_LIB)

.PHONY: all hook hook-sched hook-main clean install install-hook install-hook-sched install-hook-main uninstall uninstall-hook uninstall-hook-sched uninstall-hook-main