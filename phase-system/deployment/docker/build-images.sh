#!/bin/bash
# Build Docker images for Phase System (NRI Plugin + Phase Daemon)
# Supports multi-platform builds for amd64 and arm64
# Pushes to ghcr.io/snu-rtos by default

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PHASE_SYSTEM_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"

PUSH=true
REGISTRY="ghcr.io/snu-rtos"
PROJECT="rtacc"
ARCH="both"  # amd64, arm64, or both
BUILD_TARGET="all"  # all, nri, daemon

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
        --target)
            BUILD_TARGET="$2"
            if [[ "$BUILD_TARGET" != "all" && "$BUILD_TARGET" != "nri" && "$BUILD_TARGET" != "daemon" ]]; then
                echo "[ERROR] Invalid build target: $BUILD_TARGET"
                echo "Valid options: all, nri, daemon"
                exit 1
            fi
            shift 2
            ;;
        --help|-h)
            echo "Usage: $0 [OPTIONS]"
            echo ""
            echo "Options:"
            echo "  --arch <arch>      Target architecture: amd64, arm64, or both (default: both)"
            echo "  --target <target>  Build target: all, nri, or daemon (default: all)"
            echo "  --no-push          Build only, do not push to registry (default: push enabled)"
            echo "  --help, -h         Show this help message"
            echo ""
            echo "Examples:"
            echo "  $0                                    # Build all, both archs, push to registry"
            echo "  $0 --no-push                          # Build all, both archs, local only"
            echo "  $0 --arch amd64                       # Build all, amd64 only, push"
            echo "  $0 --target nri --arch arm64          # Build NRI plugin, arm64 only, push"
            echo "  $0 --target daemon --no-push          # Build daemon only, both archs, local"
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
echo "  Phase System Docker Image Builder"
echo "=========================================="
echo ""

# Get git commit hash for tagging
GIT_HASH=$(cd "$PHASE_SYSTEM_ROOT" && git rev-parse --short HEAD 2>/dev/null || echo "unknown")

echo "Project root: $PHASE_SYSTEM_ROOT"
echo "Dockerfiles: $SCRIPT_DIR/Dockerfile.nri, $SCRIPT_DIR/Dockerfile.daemon"
echo ""

echo "Build target: $BUILD_TARGET"
echo "Architecture: $ARCH"
if [ "$PUSH" = true ]; then
    echo "Mode: Build + Push"
    echo "Registry: $REGISTRY"
else
    echo "Mode: Build only (use without --no-push to push to registry)"
fi
echo ""

# Check prerequisites
if [ ! -f "$SCRIPT_DIR/Dockerfile.nri" ]; then
    echo "[ERROR] Dockerfile.nri not found: $SCRIPT_DIR/Dockerfile.nri"
    exit 1
fi

if [ ! -f "$SCRIPT_DIR/Dockerfile.daemon" ]; then
    echo "[ERROR] Dockerfile.daemon not found: $SCRIPT_DIR/Dockerfile.daemon"
    exit 1
fi

if [ ! -d "$PHASE_SYSTEM_ROOT" ]; then
    echo "[ERROR] Phase system root not found: $PHASE_SYSTEM_ROOT"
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
BUILDER_NAME="phase-system-builder"
if ! docker buildx inspect "$BUILDER_NAME" &>/dev/null; then
    echo "Creating buildx builder: $BUILDER_NAME"
    docker buildx create --name "$BUILDER_NAME" --use
else
    docker buildx use "$BUILDER_NAME"
fi

# Build NRI Plugin image
if [ "$BUILD_TARGET" = "all" ] || [ "$BUILD_TARGET" = "nri" ]; then
    echo "Step 1: Building NRI Plugin image..."
    NRI_TAG_LATEST="${REGISTRY}/${PROJECT}:nri"
    NRI_TAG_HASH="${REGISTRY}/${PROJECT}:nri-${GIT_HASH}"

    BUILD_ARGS="--platform $PLATFORMS -t $NRI_TAG_LATEST -t $NRI_TAG_HASH -f $SCRIPT_DIR/Dockerfile.nri $PHASE_SYSTEM_ROOT"

    if [ "$PUSH" = true ]; then
        docker buildx build --push $BUILD_ARGS
    else
        # For local build without push, load to docker (only works for single platform)
        if [ "$ARCH" = "both" ]; then
            echo "[WARN] Multi-platform build without push requires --push. Building for current platform only."
            docker build -t "$NRI_TAG_LATEST" -t "$NRI_TAG_HASH" -f "$SCRIPT_DIR/Dockerfile.nri" "$PHASE_SYSTEM_ROOT"
        else
            docker buildx build --load $BUILD_ARGS
        fi
    fi

    if [ $? -ne 0 ]; then
        echo "[ERROR] NRI Plugin build failed"
        exit 1
    fi

    echo "[✓] NRI Plugin build complete"
    echo ""
fi

# Build Phase Daemon image
if [ "$BUILD_TARGET" = "all" ] || [ "$BUILD_TARGET" = "daemon" ]; then
    echo "Step 2: Building Phase Daemon image..."
    DAEMON_TAG_LATEST="${REGISTRY}/${PROJECT}:phase-daemon"
    DAEMON_TAG_HASH="${REGISTRY}/${PROJECT}:phase-daemon-${GIT_HASH}"

    BUILD_ARGS="--platform $PLATFORMS -t $DAEMON_TAG_LATEST -t $DAEMON_TAG_HASH -f $SCRIPT_DIR/Dockerfile.daemon $PHASE_SYSTEM_ROOT"

    if [ "$PUSH" = true ]; then
        docker buildx build --push $BUILD_ARGS
    else
        if [ "$ARCH" = "both" ]; then
            echo "[WARN] Multi-platform build without push requires --push. Building for current platform only."
            docker build -t "$DAEMON_TAG_LATEST" -t "$DAEMON_TAG_HASH" -f "$SCRIPT_DIR/Dockerfile.daemon" "$PHASE_SYSTEM_ROOT"
        else
            docker buildx build --load $BUILD_ARGS
        fi
    fi

    if [ $? -ne 0 ]; then
        echo "[ERROR] Phase Daemon build failed"
        exit 1
    fi

    echo "[✓] Phase Daemon build complete"
    echo ""
fi

# Push already done by buildx --push, just show confirmation
if [ "$PUSH" = true ]; then
    echo "[✓] Images pushed to registry"
    echo ""

    # Remove images from k3s to force re-pull on next run
    echo "Step 3: Removing images from k3s (to force re-pull)..."
    echo ""

    if [ "$BUILD_TARGET" = "all" ] || [ "$BUILD_TARGET" = "nri" ]; then
        echo "Removing NRI plugin images from k3s..."
        sudo k3s ctr images rm "$NRI_TAG_LATEST" 2>/dev/null || true
        sudo k3s ctr images rm "$NRI_TAG_HASH" 2>/dev/null || true
    fi

    if [ "$BUILD_TARGET" = "all" ] || [ "$BUILD_TARGET" = "daemon" ]; then
        echo "Removing Phase Daemon images from k3s..."
        sudo k3s ctr images rm "$DAEMON_TAG_LATEST" 2>/dev/null || true
        sudo k3s ctr images rm "$DAEMON_TAG_HASH" 2>/dev/null || true
    fi

    echo "[✓] Images removed from k3s"
    echo ""
fi

echo "=========================================="
echo "  Build Complete"
echo "=========================================="
echo ""
echo "Images created:"
docker images | grep "${PROJECT}" | grep -E "(nri|phase-daemon)" | head -4
echo ""

if [ "$BUILD_TARGET" = "all" ] || [ "$BUILD_TARGET" = "nri" ]; then
    echo "NRI Plugin tags:"
    echo "  $NRI_TAG_LATEST"
    echo "  $NRI_TAG_HASH"
    echo ""
fi

if [ "$BUILD_TARGET" = "all" ] || [ "$BUILD_TARGET" = "daemon" ]; then
    echo "Phase Daemon tags:"
    echo "  $DAEMON_TAG_LATEST"
    echo "  $DAEMON_TAG_HASH"
    echo ""
fi

echo "Platform: $PLATFORMS"
echo ""
echo "Examples for next build:"
echo "  # Build only without pushing:"
echo "  $0 --no-push"
echo ""
echo "  # Build for specific architecture:"
echo "  $0 --arch amd64"
echo "  $0 --arch arm64"
echo ""
echo "  # Build only one component:"
echo "  $0 --target nri"
echo "  $0 --target daemon"
echo ""
echo "  # Combined example:"
echo "  $0 --target daemon --arch arm64 --no-push"
echo ""
