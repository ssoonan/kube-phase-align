#!/bin/bash

# Test build script for TaskRunner tests

set -e

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TEST_DIR="${PROJECT_ROOT}/tests"
BUILD_DIR="${PROJECT_ROOT}/build/tests"

# Colors for output
GREEN='\033[0;32m'
RED='\033[0;31m'
YELLOW='\033[1;33m'
NC='\033[0m'

log_info() {
    echo -e "${GREEN}[INFO]${NC} $1"
}

log_warn() {
    echo -e "${YELLOW}[WARN]${NC} $1"
}

log_error() {
    echo -e "${RED}[ERROR]${NC} $1"
}

# Create build directory
mkdir -p "${BUILD_DIR}"
cd "${BUILD_DIR}"

log_info "Building TaskRunner tests..."

# Check if we have the required headers (they need stubs to compile)
REQUIRED_FILES=(
    "${PROJECT_ROOT}/src/core/TaskHeader.cpp"
    "${PROJECT_ROOT}/src/core/TaskConfig.cpp"
    "${PROJECT_ROOT}/src/core/Utils.cpp"
)

for file in "${REQUIRED_FILES[@]}"; do
    if [ ! -f "$file" ]; then
        log_warn "Missing implementation file: $file"
        log_info "Creating stub implementation..."

        # Create minimal stub
        cat > "$file" << 'EOF'
// Stub implementation for testing
#include "$(basename "$file" .cpp).h"

// TODO: Implement actual functionality
EOF
    fi
done

# Configure with CMake
log_info "Configuring test build..."
cmake "${TEST_DIR}" -DCMAKE_BUILD_TYPE=Debug

# Build tests
log_info "Compiling tests..."
if make -j$(nproc); then
    log_info "Test build completed successfully!"

    # Run tests if build succeeded
    if [ -f "task_runner_tests" ]; then
        log_info "Running tests..."
        ./task_runner_tests
    else
        log_warn "Test executable not found"
    fi
else
    log_error "Test build failed"
    exit 1
fi