#!/bin/bash
set -e

echo "Installing RTACC MCP Server as systemd service..."

# Check if running as root
if [ "$EUID" -ne 0 ]; then
    echo "This script must be run with sudo"
    exit 1
fi

# Get the directory where this script is located
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SERVICE_FILE="$SCRIPT_DIR/rtacc-mcp.service"

if [ ! -f "$SERVICE_FILE" ]; then
    echo "Error: Service file not found: $SERVICE_FILE"
    exit 1
fi

# 1. Copy service file
echo "Copying service file to /etc/systemd/system/..."
cp "$SERVICE_FILE" /etc/systemd/system/

# 2. Reload systemd
echo "Reloading systemd daemon..."
systemctl daemon-reload

# 3. Enable service (auto-start on boot)
echo "Enabling service..."
systemctl enable rtacc-mcp.service

# 4. Start service
echo "Starting service..."
systemctl start rtacc-mcp.service

# 5. Wait a moment for service to start
sleep 2

# 6. Check status
echo ""
echo "Installation complete!"
echo ""
echo "Service status:"
systemctl status rtacc-mcp.service --no-pager -l

echo ""
echo "======================================"
echo "Useful commands:"
echo "  sudo systemctl status rtacc-mcp    # Check status"
echo "  sudo systemctl restart rtacc-mcp   # Restart service"
echo "  sudo systemctl stop rtacc-mcp      # Stop service"
echo "  sudo journalctl -u rtacc-mcp -f    # View logs"
echo "======================================"
