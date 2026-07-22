# Phase alignment hook build
#
# Default/active target:
#   libphase_hook.so       LD_PRELOAD clock_nanosleep interposer
#
# Legacy comparison target:
#   phase-alignment-hook   OCI startContainer hook used as the paper's
#                          container-level comparison configuration

CC := gcc
CFLAGS := -O2 -Wall -Wextra -std=c11 -I.

CLIENT_SRC := phase_daemon_client.c
CLIENT_HDR := phase_daemon_client.h
CLIENT_OBJ := phase_daemon_client.o

HOOK_LIB := libphase_hook.so
HOOK_SRC := libphase_hook.c
HOOK_OBJ := libphase_hook.o
HOOK_LDFLAGS := -shared -ldl -lpthread

LEGACY_OCI_BIN := phase-alignment-hook
LEGACY_OCI_SRC := legacy/oci_hook_main.c
LEGACY_OCI_OBJ := legacy_oci_hook_main.o
LEGACY_OCI_LDFLAGS := -lpthread

INSTALL_DIR := /opt/nri/hooks

# Production default: build only the proposed clock_nanosleep interposer.
all: hook

hook: $(HOOK_LIB)

$(CLIENT_OBJ): $(CLIENT_SRC) $(CLIENT_HDR)
	$(CC) $(CFLAGS) -fPIC -c $(CLIENT_SRC) -o $(CLIENT_OBJ)

$(HOOK_OBJ): $(HOOK_SRC) $(CLIENT_HDR)
	$(CC) $(CFLAGS) -fPIC -c $(HOOK_SRC) -o $(HOOK_OBJ)

$(HOOK_LIB): $(CLIENT_OBJ) $(HOOK_OBJ)
	$(CC) $(HOOK_LDFLAGS) -o $(HOOK_LIB) $(CLIENT_OBJ) $(HOOK_OBJ)

# Explicit legacy target, retained for comparison-experiment reproducibility.
legacy: legacy-oci-hook

legacy-oci-hook: $(LEGACY_OCI_BIN)

oci-hook: legacy-oci-hook

$(LEGACY_OCI_OBJ): $(LEGACY_OCI_SRC) $(CLIENT_HDR)
	$(CC) $(CFLAGS) -c $(LEGACY_OCI_SRC) -o $(LEGACY_OCI_OBJ)

$(LEGACY_OCI_BIN): $(CLIENT_OBJ) $(LEGACY_OCI_OBJ)
	$(CC) $(LEGACY_OCI_LDFLAGS) -o $(LEGACY_OCI_BIN) $(CLIENT_OBJ) $(LEGACY_OCI_OBJ)

clean:
	rm -f $(HOOK_LIB) $(LEGACY_OCI_BIN) *.o

install: install-hook

install-hook: $(HOOK_LIB)
	mkdir -p $(INSTALL_DIR)
	install -m 755 $(HOOK_LIB) $(INSTALL_DIR)/$(HOOK_LIB)

install-legacy-oci: $(LEGACY_OCI_BIN)
	mkdir -p $(INSTALL_DIR)
	install -m 755 $(LEGACY_OCI_BIN) $(INSTALL_DIR)/$(LEGACY_OCI_BIN)

uninstall: uninstall-hook uninstall-legacy-oci

uninstall-hook:
	rm -f $(INSTALL_DIR)/$(HOOK_LIB)

uninstall-legacy-oci:
	rm -f $(INSTALL_DIR)/$(LEGACY_OCI_BIN)

.PHONY: all hook legacy legacy-oci-hook oci-hook clean install install-hook \
	install-legacy-oci uninstall uninstall-hook uninstall-legacy-oci
