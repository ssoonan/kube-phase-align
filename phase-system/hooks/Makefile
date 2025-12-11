# Makefile for Phase Wrapper
#
# This wrapper is injected into container process.args by NRI plugin.
# It performs phase alignment before executing the original process.
#
# Usage:
#   make          - Build phase-wrapper
#   make install  - Install to /opt/nri/hooks/ (requires sudo)
#   make clean    - Remove build artifacts

CC = gcc
CFLAGS = -O2 -Wall -Wextra -std=c11 -D_GNU_SOURCE
LDFLAGS = -static  # Static linking for portability across containers

TARGET = phase-wrapper
SRC = phase-wrapper.c
INSTALL_DIR = /opt/nri/hooks

all: $(TARGET)

$(TARGET): $(SRC)
	@echo "Building $(TARGET)..."
	$(CC) $(CFLAGS) -o $(TARGET) $(SRC) $(LDFLAGS)
	@echo "Build complete: $(TARGET)"
	@ls -lh $(TARGET)

clean:
	@echo "Cleaning build artifacts..."
	rm -f $(TARGET)

install: $(TARGET)
	@echo "Installing $(TARGET) to $(INSTALL_DIR)..."
	mkdir -p $(INSTALL_DIR)
	install -m 755 $(TARGET) $(INSTALL_DIR)/$(TARGET)
	@echo "Installation complete:"
	@ls -lh $(INSTALL_DIR)/$(TARGET)

uninstall:
	@echo "Removing $(INSTALL_DIR)/$(TARGET)..."
	rm -f $(INSTALL_DIR)/$(TARGET)

.PHONY: all clean install uninstall
