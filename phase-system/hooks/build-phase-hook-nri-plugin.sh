#!/bin/bash

# Build script for NRI phase hook plugin
# Creates the NRI plugin binary that injects phase alignment hooks

set -e

echo "=== Building NRI Phase Hook Plugin ==="

cd "$(dirname "$0")"

# Build NRI plugin binary
echo "Building NRI plugin..."
go build -o 01-nri-phase-hook main.go


sudo mkdir -p /opt/nri/plugins
sudo systemctl stop k3s
sudo systemctl stop containerd
sudo cp 01-nri-phase-hook /opt/nri/plugins/
sudo systemctl restart k3s
sudo systemctl restart containerd

echo "Building phase hook nri plugin is done"

