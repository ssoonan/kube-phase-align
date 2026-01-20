# Makefile for Phase Hook System
#
# Builds both deployment modes for phase alignment:
#   1. libphase_hook.so         - LD_PRELOAD library (clock_nanosleep hooking)
#   2. phase-alignment-hook     - OCI startContainer hook (standalone binary)
#
# Usage:
#   make              - Build all targets
#   make hook         - Build libphase_hook.so only
#   make oci-hook     - Build phase-alignment-hook only
#   make install      - Install to /opt/nri/hooks/ (requires sudo)
#   make clean        - Remove build artifacts

CC = gcc
CFLAGS = -O2 -Wall -Wextra -std=c11 -D_GNU_SOURCE

# Core logic (shared between both modes)
CORE_SRC = phase_core.c
CORE_HDR = phase_core.h
CORE_OBJ = phase_core.o

# LD_PRELOAD hook library (shared library)
HOOK_LIB = libphase_hook.so
HOOK_SRC = libphase_hook.c
HOOK_OBJ = libphase_hook.o
HOOK_LDFLAGS = -shared -ldl -lpthread

# OCI Hook binary (standalone executable)
OCI_HOOK_BIN = phase-alignment-hook
OCI_HOOK_SRC = oci_hook_main.c
OCI_HOOK_OBJ = oci_hook_main.o
OCI_HOOK_LDFLAGS = -lpthread

# Installation directory
INSTALL_DIR = /opt/nri/hooks

# Default target: build all
all: $(HOOK_LIB) $(OCI_HOOK_BIN)

# Core object (shared by both targets)
$(CORE_OBJ): $(CORE_SRC) $(CORE_HDR)
	@echo "Compiling $(CORE_SRC)..."
	$(CC) $(CFLAGS) -fPIC -c $(CORE_SRC) -o $(CORE_OBJ)

# LD_PRELOAD hook library
hook: $(HOOK_LIB)

$(HOOK_LIB): $(CORE_OBJ) $(HOOK_OBJ)
	@echo "Linking $(HOOK_LIB)..."
	$(CC) $(HOOK_LDFLAGS) -o $(HOOK_LIB) $(CORE_OBJ) $(HOOK_OBJ)
	@echo "Build complete: $(HOOK_LIB)"
	@ls -lh $(HOOK_LIB)

$(HOOK_OBJ): $(HOOK_SRC) $(CORE_HDR)
	@echo "Compiling $(HOOK_SRC)..."
	$(CC) $(CFLAGS) -fPIC -c $(HOOK_SRC) -o $(HOOK_OBJ)

# OCI Hook binary
oci-hook: $(OCI_HOOK_BIN)

$(OCI_HOOK_BIN): $(CORE_OBJ) $(OCI_HOOK_OBJ)
	@echo "Linking $(OCI_HOOK_BIN)..."
	$(CC) $(OCI_HOOK_LDFLAGS) -o $(OCI_HOOK_BIN) $(CORE_OBJ) $(OCI_HOOK_OBJ)
	@echo "Build complete: $(OCI_HOOK_BIN)"
	@ls -lh $(OCI_HOOK_BIN)

$(OCI_HOOK_OBJ): $(OCI_HOOK_SRC) $(CORE_HDR)
	@echo "Compiling $(OCI_HOOK_SRC)..."
	$(CC) $(CFLAGS) -c $(OCI_HOOK_SRC) -o $(OCI_HOOK_OBJ)

# Clean build artifacts
clean:
	@echo "Cleaning build artifacts..."
	rm -f $(HOOK_LIB) $(OCI_HOOK_BIN) *.o

# Install all targets
install: install-hook install-oci-hook

# Install LD_PRELOAD hook only
install-hook: $(HOOK_LIB)
	@echo "Installing $(HOOK_LIB) to $(INSTALL_DIR)..."
	mkdir -p $(INSTALL_DIR)
	install -m 755 $(HOOK_LIB) $(INSTALL_DIR)/$(HOOK_LIB)
	@echo "Installation complete:"
	@ls -lh $(INSTALL_DIR)/$(HOOK_LIB)

# Install OCI hook only
install-oci-hook: $(OCI_HOOK_BIN)
	@echo "Installing $(OCI_HOOK_BIN) to $(INSTALL_DIR)..."
	mkdir -p $(INSTALL_DIR)
	install -m 755 $(OCI_HOOK_BIN) $(INSTALL_DIR)/$(OCI_HOOK_BIN)
	@echo "Installation complete:"
	@ls -lh $(INSTALL_DIR)/$(OCI_HOOK_BIN)

# Uninstall all
uninstall: uninstall-hook uninstall-oci-hook

# Uninstall LD_PRELOAD hook only
uninstall-hook:
	@echo "Removing $(HOOK_LIB)..."
	rm -f $(INSTALL_DIR)/$(HOOK_LIB)

# Uninstall OCI hook only
uninstall-oci-hook:
	@echo "Removing $(OCI_HOOK_BIN)..."
	rm -f $(INSTALL_DIR)/$(OCI_HOOK_BIN)

.PHONY: all hook oci-hook clean install install-hook install-oci-hook uninstall uninstall-hook uninstall-oci-hook
