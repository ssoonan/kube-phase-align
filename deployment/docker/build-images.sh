#!/bin/bash
# Build Docker images for rtacc (Realtime Task Chain Container)
# Builds two images: task-runner (main) and logger (logger-server)
# Pushes to ghcr.io/snu-rtos by default

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"

PUSH=true
REGISTRY="ghcr.io/snu-rtos"
IMAGE_NAME="rtacc"
ARCH="both"  # amd64, arm64, or both

# Parse arguments
while [[ $# -gt 0 ]]; do
    case $1 in
        --no-push)
            PUSH=false
            shift
            ;;
        --arch)
            ARCH="$2"
            if [[ "$ARCH" != "amd64" && "$ARCH" != "arm64" && "$ARCH" != "both" ]]; then
                echo "[ERROR] Invalid architecture: $ARCH"
                echo "Valid options: amd64, arm64, both"
                exit 1
            fi
            shift 2
            ;;
        --help|-h)
            echo "Usage: $0 [OPTIONS]"
            echo ""
            echo "Options:"
            echo "  --arch <arch>   Target architecture: amd64, arm64, or both (default: both)"
            echo "  --no-push       Build only, do not push to registry (default: push enabled)"
            echo "  --help, -h      Show this help message"
            exit 0
            ;;
        *)
            echo "[ERROR] Unknown option: $1"
            echo "Use --help for usage information"
            exit 1
            ;;
    esac
done

echo "=========================================="
echo "  rtacc Docker Image Builder"
echo "=========================================="
echo ""

# Get git commit hash for tagging
GIT_HASH=$(cd "$PROJECT_ROOT" && git rev-parse --short HEAD 2>/dev/null || echo "unknown")

echo "Project root: $PROJECT_ROOT"
echo "Dockerfiles: $SCRIPT_DIR/Dockerfile, $SCRIPT_DIR/Dockerfile.logger"
echo ""

echo "Architecture: $ARCH"
if [ "$PUSH" = true ]; then
    echo "Mode: Build + Push"
    echo "Registry: $REGISTRY"
else
    echo "Mode: Build only (use without --no-push to push to registry)"
fi
echo ""

# Check prerequisites
if [ ! -f "$SCRIPT_DIR/Dockerfile" ]; then
    echo "[ERROR] Dockerfile not found: $SCRIPT_DIR/Dockerfile"
    exit 1
fi

if [ ! -f "$SCRIPT_DIR/Dockerfile.logger" ]; then
    echo "[ERROR] Dockerfile.logger not found: $SCRIPT_DIR/Dockerfile.logger"
    exit 1
fi

if [ ! -d "$PROJECT_ROOT/src" ]; then
    echo "[ERROR] Source directory not found: $PROJECT_ROOT/src"
    exit 1
fi

if [ ! -f "$PROJECT_ROOT/CMakeLists.txt" ]; then
    echo "[ERROR] CMakeLists.txt not found: $PROJECT_ROOT/CMakeLists.txt"
    exit 1
fi

# Set platform based on architecture
case "$ARCH" in
    amd64)
        PLATFORMS="linux/amd64"
        ;;
    arm64)
        PLATFORMS="linux/arm64"
        ;;
    both)
        PLATFORMS="linux/amd64,linux/arm64"
        ;;
esac

# Ensure buildx builder exists
BUILDER_NAME="rtacc-builder"
if ! docker buildx inspect "$BUILDER_NAME" &>/dev/null; then
    echo "Creating buildx builder: $BUILDER_NAME"
    docker buildx create --name "$BUILDER_NAME" --use
else
    docker buildx use "$BUILDER_NAME"
fi

# Build task-runner image
echo "Step 1: Building task-runner image..."
TASK_RUNNER_TAG_LATEST="${REGISTRY}/${IMAGE_NAME}:latest"
TASK_RUNNER_TAG_HASH="${REGISTRY}/${IMAGE_NAME}:${GIT_HASH}"

BUILD_ARGS="--platform $PLATFORMS -t $TASK_RUNNER_TAG_LATEST -t $TASK_RUNNER_TAG_HASH -f $SCRIPT_DIR/Dockerfile $PROJECT_ROOT"

if [ "$PUSH" = true ]; then
    docker buildx build --push $BUILD_ARGS
else
    # For local build without push, load to docker (only works for single platform)
    if [ "$ARCH" = "both" ]; then
        echo "[WARN] Multi-platform build without push requires --push. Building for current platform only."
        docker build -t "$TASK_RUNNER_TAG_LATEST" -t "$TASK_RUNNER_TAG_HASH" -f "$SCRIPT_DIR/Dockerfile" "$PROJECT_ROOT"
    else
        docker buildx build --load $BUILD_ARGS
    fi
fi

if [ $? -ne 0 ]; then
    echo "[ERROR] Task-runner build failed"
    exit 1
fi

echo "[✓] Task-runner build complete"
echo ""

# Build logger image
echo "Step 2: Building logger image..."
LOGGER_TAG_LATEST="${REGISTRY}/${IMAGE_NAME}:logger"
LOGGER_TAG_HASH="${REGISTRY}/${IMAGE_NAME}:logger-${GIT_HASH}"

BUILD_ARGS="--platform $PLATFORMS -t $LOGGER_TAG_LATEST -t $LOGGER_TAG_HASH -f $SCRIPT_DIR/Dockerfile.logger $PROJECT_ROOT"

if [ "$PUSH" = true ]; then
    docker buildx build --push $BUILD_ARGS
else
    if [ "$ARCH" = "both" ]; then
        echo "[WARN] Multi-platform build without push requires --push. Building for current platform only."
        docker build -t "$LOGGER_TAG_LATEST" -t "$LOGGER_TAG_HASH" -f "$SCRIPT_DIR/Dockerfile.logger" "$PROJECT_ROOT"
    else
        docker buildx build --load $BUILD_ARGS
    fi
fi

if [ $? -ne 0 ]; then
    echo "[ERROR] Logger build failed"
    exit 1
fi

echo "[✓] Logger build complete"
echo ""

# Push already done by buildx --push, just show confirmation
if [ "$PUSH" = true ]; then
    echo "[✓] Images pushed to registry"
    echo ""

    # Remove images from k3s to force re-pull on next run
    echo "Step 3: Removing images from k3s (to force re-pull)..."
    echo ""

    # Remove task-runner images
    echo "Removing task-runner images from k3s..."
    sudo k3s ctr images rm "$TASK_RUNNER_TAG_LATEST" 2>/dev/null || true
    sudo k3s ctr images rm "$TASK_RUNNER_TAG_HASH" 2>/dev/null || true

    # Remove logger images
    echo "Removing logger images from k3s..."
    sudo k3s ctr images rm "$LOGGER_TAG_LATEST" 2>/dev/null || true
    sudo k3s ctr images rm "$LOGGER_TAG_HASH" 2>/dev/null || true

    echo "[✓] Images removed from k3s"
    echo ""
fi

echo "=========================================="
echo "  Build Complete"
echo "=========================================="
echo ""
echo "Images created:"
docker images | grep rtacc | head -4
echo ""
echo "Task-runner tags:"
echo "  $TASK_RUNNER_TAG_LATEST"
echo "  $TASK_RUNNER_TAG_HASH"
echo ""
echo "Logger tags:"
echo "  $LOGGER_TAG_LATEST"
echo "  $LOGGER_TAG_HASH"
echo ""
echo "Platform: $PLATFORMS"
echo ""
echo "To run Docker Compose:"
echo "  cd $PROJECT_ROOT"
echo "  docker compose -f docker/docker-compose.yml up -d"
echo ""
echo "To build without pushing:"
echo "  $SCRIPT_DIR/build-images.sh --no-push"
echo ""
echo "To build for specific architecture:"
echo "  $SCRIPT_DIR/build-images.sh --arch amd64"
echo "  $SCRIPT_DIR/build-images.sh --arch arm64"
echo ""
