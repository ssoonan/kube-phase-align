#!/bin/bash
# Build Docker images for rtacc (Realtime Task Chain Container)
# Builds two images: task-runner (main) and logger (logger-server)
# Optionally pushes to ghcr.io/snu-rtos

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"

PUSH=false
REGISTRY="ghcr.io/snu-rtos"
IMAGE_NAME="rtacc"

# Parse arguments
if [ "$1" == "--push" ]; then
    PUSH=true
fi

echo "=========================================="
echo "  rtacc Docker Image Builder"
echo "=========================================="
echo ""

# Get git commit hash for tagging
GIT_HASH=$(cd "$PROJECT_ROOT" && git rev-parse --short HEAD 2>/dev/null || echo "unknown")

echo "Project root: $PROJECT_ROOT"
echo "Dockerfiles: $SCRIPT_DIR/Dockerfile, $SCRIPT_DIR/Dockerfile.logger"
echo ""

if [ "$PUSH" = true ]; then
    echo "Mode: Build + Push"
    echo "Registry: $REGISTRY"
else
    echo "Mode: Build only (use --push to push to registry)"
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

# Build task-runner image
echo "Step 1: Building task-runner image..."
TASK_RUNNER_TAG_LATEST="${REGISTRY}/${IMAGE_NAME}:latest"
TASK_RUNNER_TAG_HASH="${REGISTRY}/${IMAGE_NAME}:${GIT_HASH}"

docker build \
    -t "$TASK_RUNNER_TAG_LATEST" \
    -t "$TASK_RUNNER_TAG_HASH" \
    -f "$SCRIPT_DIR/Dockerfile" \
    "$PROJECT_ROOT"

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

docker build \
    -t "$LOGGER_TAG_LATEST" \
    -t "$LOGGER_TAG_HASH" \
    -f "$SCRIPT_DIR/Dockerfile.logger" \
    "$PROJECT_ROOT"

if [ $? -ne 0 ]; then
    echo "[ERROR] Logger build failed"
    exit 1
fi

echo "[✓] Logger build complete"
echo ""

# Push if requested
if [ "$PUSH" = true ]; then
    echo "Step 3: Pushing images to registry..."

    if ! command -v docker &> /dev/null; then
        echo "[ERROR] docker command not found"
        exit 1
    fi

    echo "Pushing $TASK_RUNNER_TAG_LATEST..."
    docker push "$TASK_RUNNER_TAG_LATEST"

    echo "Pushing $TASK_RUNNER_TAG_HASH..."
    docker push "$TASK_RUNNER_TAG_HASH"

    echo "Pushing $LOGGER_TAG_LATEST..."
    docker push "$LOGGER_TAG_LATEST"

    echo "Pushing $LOGGER_TAG_HASH..."
    docker push "$LOGGER_TAG_HASH"

    echo "[✓] Push complete"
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
echo "To run Docker Compose:"
echo "  cd $PROJECT_ROOT"
echo "  docker compose -f docker/docker-compose.yml up -d"
echo ""
echo "To push images:"
echo "  $SCRIPT_DIR/build-images.sh --push"
echo ""
