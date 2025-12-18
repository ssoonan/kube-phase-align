#!/bin/bash

# Build script for phase-alignment-hook binary
# This creates a static binary that can run in any environment

set -e

echo "=== Building phase-alignment-hook ==="

cd "$(dirname "$0")"

# Build static binary (no CGO dependencies)
echo "Building static binary..."
CGO_ENABLED=0 go build -o phase-alignment-hook \
    -ldflags="-s -w" \
    phase-alignment-hook.go

sudo mkdir -p /opt/nri/hooks
sudo cp phase-alignment-hook /opt/nri/hooks/
sudo chmod +x /opt/nri/hooks/phase-alignment-hook
echo "Building phase oci hooks is completed"
