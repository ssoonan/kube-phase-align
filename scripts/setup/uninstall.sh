#!/bin/bash
# Uninstall RTACC real-time systemd service
# Run with sudo: sudo ./uninstall.sh

set -e

SERVICE_NAME="rtacc-realtime"

if [ "$EUID" -ne 0 ]; then
    echo "Please run as root: sudo $0"
    exit 1
fi

echo "Uninstalling RTACC real-time service..."

# Stop service if running
if systemctl is-active --quiet ${SERVICE_NAME}.service 2>/dev/null; then
    systemctl stop ${SERVICE_NAME}.service
    echo "[✓] Stopped ${SERVICE_NAME}.service"
fi

# Disable service
if systemctl is-enabled --quiet ${SERVICE_NAME}.service 2>/dev/null; then
    systemctl disable ${SERVICE_NAME}.service
    echo "[✓] Disabled ${SERVICE_NAME}.service"
fi

# Remove files
if [ -f /etc/systemd/system/${SERVICE_NAME}.service ]; then
    rm /etc/systemd/system/${SERVICE_NAME}.service
    echo "[✓] Removed /etc/systemd/system/${SERVICE_NAME}.service"
fi

if [ -f /usr/local/bin/rtacc-realtime-setup.sh ]; then
    rm /usr/local/bin/rtacc-realtime-setup.sh
    echo "[✓] Removed /usr/local/bin/rtacc-realtime-setup.sh"
fi

# Reload systemd
systemctl daemon-reload
echo "[✓] Reloaded systemd daemon"

echo ""
echo "Uninstallation complete!"
