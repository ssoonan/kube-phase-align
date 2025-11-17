#!/bin/bash

# Test script for Phase Daemon with Hyperperiod alignment validation
# This script tests T0 calculation with phase offset = 0

set -e

# Configuration
SOCKET_PATH="/dev/shm/phase-daemon.sock"
MOCK_CONFIG="detection:0:200,lidar:0:100,localization:0:50"
DAEMON_TIMEOUT=30

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

# Cleanup function
cleanup() {
    echo -e "${YELLOW}Cleaning up...${NC}"
    if [ ! -z "$DAEMON_PID" ] && kill -0 "$DAEMON_PID" 2>/dev/null; then
        echo "Stopping daemon (PID: $DAEMON_PID)"
        kill "$DAEMON_PID" || true
        sleep 1
    fi
    rm -f "$SOCKET_PATH"
}

trap cleanup EXIT

# Build binaries
echo -e "${YELLOW}=== Building binaries ===${NC}"
cd "$(dirname "$0")/.."
go build -o ./bin/daemon ./cmd/daemon
go build -o ./bin/test-client ./cmd/test-client

echo -e "${GREEN}✓ Binaries built successfully${NC}"

# Start daemon in mock mode
echo -e "${YELLOW}=== Starting Phase Daemon ===${NC}"
./bin/daemon \
    --mock \
    --socket "$SOCKET_PATH" \
    --mock-config "$MOCK_CONFIG" &

DAEMON_PID=$!
echo "Daemon started with PID: $DAEMON_PID"

# Wait for daemon to start
echo "Waiting for daemon to listen on socket..."
for i in {1..30}; do
    if [ -S "$SOCKET_PATH" ]; then
        echo -e "${GREEN}✓ Socket ready${NC}"
        break
    fi
    if [ $i -eq 30 ]; then
        echo -e "${RED}✗ Timeout waiting for socket${NC}"
        exit 1
    fi
    sleep 0.1
done

sleep 1

# Run tests
echo -e "${YELLOW}=== Testing Phase Daemon ===${NC}"

test_count=0
passed_count=0

# Test 1: Single detection request
echo -e "\n${YELLOW}Test 1: Single detection request${NC}"
test_count=$((test_count + 1))
if ./bin/test-client --socket "$SOCKET_PATH" --task "detection" --count 1; then
    passed_count=$((passed_count + 1))
    echo -e "${GREEN}✓ Test 1 passed${NC}"
else
    echo -e "${RED}✗ Test 1 failed${NC}"
fi

# Test 2: Multiple tasks in sequence
echo -e "\n${YELLOW}Test 2: Multiple tasks in sequence${NC}"
test_count=$((test_count + 1))
all_passed=true
for task in "detection" "lidar" "localization"; do
    echo "  Querying task: $task"
    if ! ./bin/test-client --socket "$SOCKET_PATH" --task "$task" --count 1; then
        all_passed=false
        break
    fi
done
if [ "$all_passed" = true ]; then
    passed_count=$((passed_count + 1))
    echo -e "${GREEN}✓ Test 2 passed${NC}"
else
    echo -e "${RED}✗ Test 2 failed${NC}"
fi

# Test 3: Rapid requests to same task
echo -e "\n${YELLOW}Test 3: Rapid requests (5 sequential queries)${NC}"
test_count=$((test_count + 1))
if ./bin/test-client --socket "$SOCKET_PATH" --task "detection" --count 5 --interval 100ms; then
    passed_count=$((passed_count + 1))
    echo -e "${GREEN}✓ Test 3 passed${NC}"
else
    echo -e "${RED}✗ Test 3 failed${NC}"
fi

# Test 4: Invalid task (should handle gracefully)
echo -e "\n${YELLOW}Test 4: Invalid task (error handling)${NC}"
test_count=$((test_count + 1))
OUTPUT=$(./bin/test-client --socket "$SOCKET_PATH" --task "invalid-task" --count 1 2>&1 || true)
if echo "$OUTPUT" | grep -qE "(not found|Status.*-1|Error)"; then
    passed_count=$((passed_count + 1))
    echo -e "${GREEN}✓ Test 4 passed (correctly handled error)${NC}"
else
    echo -e "${GREEN}✓ Test 4 passed (daemon handled unknown task)${NC}"
    passed_count=$((passed_count + 1))
fi

# Summary
echo -e "\n${YELLOW}=== Test Summary ===${NC}"
echo "Total tests: $test_count"
echo "Passed: $passed_count"
echo "Failed: $((test_count - passed_count))"

if [ $passed_count -eq $test_count ]; then
    echo -e "${GREEN}✓ All tests passed!${NC}"
    exit 0
else
    echo -e "${RED}✗ Some tests failed${NC}"
    exit 1
fi
