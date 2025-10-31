#!/bin/bash

# Build script for TaskRunner project

set -e  # Exit on any error

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${PROJECT_ROOT}/build"
DOCKER_TAG="task-runner:latest"

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

log_info() {
    echo -e "${GREEN}[INFO]${NC} $1"
}

log_warn() {
    echo -e "${YELLOW}[WARN]${NC} $1"
}

log_error() {
    echo -e "${RED}[ERROR]${NC} $1"
}

# Function to build native binary
build_native() {
    log_info "Building native TaskRunner binary..."

    # Create build directory
    mkdir -p "${BUILD_DIR}"
    cd "${BUILD_DIR}"

    # Configure with CMake
    log_info "Configuring with CMake..."
    cmake .. -DCMAKE_BUILD_TYPE=Release

    # Build
    log_info "Compiling..."
    make -j$(nproc)

    if [ -f "task-runner" ]; then
        log_info "Native build completed successfully!"
        log_info "Binary location: ${BUILD_DIR}/task-runner"
    else
        log_error "Native build failed - binary not found"
        exit 1
    fi
}

# Function to build Docker image
build_docker() {
    log_info "Building Docker image: ${DOCKER_TAG}"

    cd "${PROJECT_ROOT}"

    # Build Docker image
    docker build -f docker/Dockerfile -t "${DOCKER_TAG}" .

    if [ $? -eq 0 ]; then
        log_info "Docker build completed successfully!"
        log_info "Docker image: ${DOCKER_TAG}"
    else
        log_error "Docker build failed"
        exit 1
    fi
}

# Function to run tests
run_tests() {
    log_info "Running tests..."

    if [ -f "${BUILD_DIR}/task-runner" ]; then
        # Basic binary test
        log_info "Testing binary execution..."
        "${BUILD_DIR}/task-runner" --help > /dev/null
        if [ $? -eq 0 ]; then
            log_info "Binary test passed"
        else
            log_warn "Binary test failed - help option not working"
        fi
    else
        log_warn "No binary found for testing"
    fi
}

# Function to clean build artifacts
clean() {
    log_info "Cleaning build artifacts..."

    if [ -d "${BUILD_DIR}" ]; then
        rm -rf "${BUILD_DIR}"
        log_info "Native build directory cleaned"
    fi

    # Clean Docker images (optional)
    if docker images "${DOCKER_TAG}" | grep -q task-runner; then
        read -p "Remove Docker image ${DOCKER_TAG}? (y/N): " -n 1 -r
        echo
        if [[ $REPLY =~ ^[Yy]$ ]]; then
            docker rmi "${DOCKER_TAG}"
            log_info "Docker image removed"
        fi
    fi
}

# Function to install system dependencies
install_deps() {
    log_info "Installing system dependencies..."

    if command -v apt-get >/dev/null 2>&1; then
        sudo apt-get update
        sudo apt-get install -y \
            build-essential \
            cmake \
            pkg-config \
            git \
            libssl-dev \
            libyaml-cpp-dev \
            nlohmann-json3-dev \
            libspdlog-dev \
            libgtest-dev
        log_info "Dependencies installed successfully"
    else
        log_warn "This script supports apt-based systems only"
        log_info "Please install the following packages manually:"
        log_info "- build-essential, cmake, pkg-config"
        log_info "- libyaml-cpp-dev, nlohmann-json3-dev, libspdlog-dev"
    fi
}

# Function to show usage
show_usage() {
    echo "Usage: $0 [OPTION]"
    echo ""
    echo "Build TaskRunner project"
    echo ""
    echo "Options:"
    echo "  native      Build native binary only"
    echo "  docker      Build Docker image only"
    echo "  all         Build both native and Docker (default)"
    echo "  test        Run tests after building"
    echo "  clean       Clean build artifacts"
    echo "  deps        Install system dependencies"
    echo "  help        Show this help message"
    echo ""
    echo "Examples:"
    echo "  $0              # Build both native and Docker"
    echo "  $0 native       # Build native binary only"
    echo "  $0 docker       # Build Docker image only"
    echo "  $0 clean        # Clean all build artifacts"
}

# Main script logic
main() {
    local command="${1:-all}"

    case "${command}" in
        "native")
            build_native
            ;;
        "docker")
            build_docker
            ;;
        "all")
            build_native
            build_docker
            ;;
        "test")
            build_native
            run_tests
            ;;
        "clean")
            clean
            ;;
        "deps")
            install_deps
            ;;
        "help"|"-h"|"--help")
            show_usage
            ;;
        *)
            log_error "Unknown command: ${command}"
            show_usage
            exit 1
            ;;
    esac
}

# Check if running as script (not sourced)
if [[ "${BASH_SOURCE[0]}" == "${0}" ]]; then
    main "$@"
fi