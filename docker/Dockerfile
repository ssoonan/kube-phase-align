# Multi-stage Docker build for task-runner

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
COPY src/ src/
COPY CMakeLists.txt .

# Build the application
RUN mkdir build && cd build && \
    cmake .. -DCMAKE_BUILD_TYPE=Release && \
    make -j$(nproc)

# Runtime stage
FROM ubuntu:22.04 AS runtime

# Install runtime dependencies
RUN apt-get update && apt-get install -y \
    libyaml-cpp0.7 \
    libspdlog1 \
    && rm -rf /var/lib/apt/lists/*

# Create app directory
WORKDIR /app

# Copy built application
COPY --from=builder /build/build/task-runner /app/

# Copy configuration files
COPY config/ /app/config/

# Create logs directory
RUN mkdir -p /app/logs

# Set up real-time capabilities (requires privileged container)
# These will be applied by the runtime environment

# Set default environment variables
ENV TASK_TYPE=""
ENV CONFIG_PATH="/app/config/tasks"
ENV GLOBAL_CONFIG_PATH="/app/config/global.json"
ENV LOGGER_IP="logger"
ENV OFFSET_FOR_PHASE_MS="0.0"

# Expose any ports if needed (application-specific)
# EXPOSE 5555

# Default command
ENTRYPOINT ["/app/task-runner"]
CMD []