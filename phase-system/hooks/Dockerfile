# Stage 1: C Hook Builder
FROM gcc:12 AS c-builder
WORKDIR /build

# Copy C source files
COPY hooks/phase_client.c hooks/phase_client.h hooks/libphase_hook.c ./

# Build hook library (clock_nanosleep version only)
# Use same flags as Makefile
RUN gcc -O2 -Wall -Wextra -std=c11 -D_GNU_SOURCE -fPIC -c phase_client.c -o phase_client.o && \
    gcc -O2 -Wall -Wextra -std=c11 -D_GNU_SOURCE -fPIC -c libphase_hook.c && \
    gcc -shared -ldl -lpthread -o libphase_hook.so libphase_hook.o phase_client.o && \
    chmod 644 libphase_hook.so

# Stage 2: Go NRI Plugin Builder
FROM golang:1.24 AS go-builder
WORKDIR /build

# Copy Go modules
COPY go.mod go.sum ./
RUN go mod download

# Copy NRI plugin source
COPY hooks/main.go ./

# Build NRI plugin
RUN CGO_ENABLED=0 GOOS=linux go build -o 01-nri-phase-hook main.go

# Stage 3: Runtime Image
FROM alpine:3.18

# Install runtime dependencies
RUN apk add --no-cache bash ca-certificates

# Create directories
RUN mkdir -p /opt/nri/hooks /opt/nri/plugins

# Copy artifacts from builders
COPY --from=c-builder /build/libphase_hook.so /opt/nri/hooks/
COPY --from=go-builder /build/01-nri-phase-hook /opt/nri/plugins/

# Set permissions
RUN chmod 644 /opt/nri/hooks/libphase_hook.so && \
    chmod 755 /opt/nri/plugins/01-nri-phase-hook

# Run NRI plugin directly (no entrypoint script)
CMD ["/opt/nri/plugins/01-nri-phase-hook"]
