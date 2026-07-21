# Multi-stage Docker build for rtacc (Realtime Task Chain Container)
# Task runner image - runs main binary with config files
#
# Usage: docker run -v ./benchmark/config:/app/config ghcr.io/snu-rtos/rtacc:latest /app/config/tasks/detection.yaml

# Build stage
FROM ubuntu:22.04 AS builder

# Install build dependencies
RUN apt-get update && apt-get install -y \
    build-essential \
    cmake \
    pkg-config \
    git \
    libssl-dev \
    libyaml-cpp-dev \
    nlohmann-json3-dev \
    libspdlog-dev \
    libgtest-dev \
    && rm -rf /var/lib/apt/lists/*

# Set working directory
WORKDIR /build

# Copy source code
COPY benchmark/src/ src/
COPY benchmark/CMakeLists.txt .

# Build the application
RUN mkdir build && cd build && \
    cmake .. -DCMAKE_BUILD_TYPE=Production && \
    make -j$(nproc)

# Runtime stage
FROM ubuntu:22.04

# Install runtime dependencies
RUN apt-get update && apt-get install -y \
    libyaml-cpp0.7 \
    libspdlog1 \
    && rm -rf /var/lib/apt/lists/*

# Create app directory
WORKDIR /app

# Copy built main binary
COPY --from=builder /build/build/main /app/

# Create required directories
RUN mkdir -p /app/logs /dev/shm/rtacc && \
    chmod 777 /app/logs /dev/shm/rtacc

CMD ["/app/main"]
