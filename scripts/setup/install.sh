#!/bin/bash
# Install RTACC real-time systemd service
# Run with sudo: sudo ./install.sh

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SERVICE_NAME="rtacc-realtime"

if [ "$EUID" -ne 0 ]; then
    echo "Please run as root: sudo $0"
    exit 1
fi

echo "Installing RTACC real-time service..."

# Copy setup script
cp "${SCRIPT_DIR}/rtacc-realtime-setup.sh" /usr/local/bin/
chmod +x /usr/local/bin/rtacc-realtime-setup.sh
echo "[✓] Installed /usr/local/bin/rtacc-realtime-setup.sh"

# Copy systemd service
cp "${SCRIPT_DIR}/rtacc-realtime.service" /etc/systemd/system/
chmod 644 /etc/systemd/system/rtacc-realtime.service
echo "[✓] Installed /etc/systemd/system/rtacc-realtime.service"

# Reload systemd
systemctl daemon-reload
echo "[✓] Reloaded systemd daemon"

# Enable service
systemctl enable ${SERVICE_NAME}.service
echo "[✓] Enabled ${SERVICE_NAME}.service"

# Start service
systemctl start ${SERVICE_NAME}.service
echo "[✓] Started ${SERVICE_NAME}.service"

# Show status
echo ""
echo "Service status:"
systemctl status ${SERVICE_NAME}.service --no-pager

echo ""
echo "Installation complete!"
echo ""
echo "Commands:"
echo "  sudo systemctl status ${SERVICE_NAME}   # Check status"
echo "  sudo systemctl restart ${SERVICE_NAME}  # Restart service"
echo "  sudo systemctl stop ${SERVICE_NAME}     # Stop service"
echo "  journalctl -u ${SERVICE_NAME}           # View logs"
