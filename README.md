# TaskRunner - Real-time Task Chain System

A modern C++ implementation of the real-time task chain system for ADAS applications, designed to replace the existing C-based system with improved extensibility, maintainability, and container support.

## Overview

This project implements a real-time task execution system that supports:

- **Plugin-based architecture** for schedulers, workloads, communicators, and loggers
- **Configuration-driven task definition** using YAML and JSON files
- **Container 1:1 mapping** (one task per container)
- **Real-time scheduling** with SCHED_FIFO and microsecond precision
- **Asynchronous UDP logging** for minimal real-time impact
- **Kubernetes native deployment** with CRD integration

## Architecture

### Core Components

1. **TaskRunner**: Main execution engine that orchestrates all components
2. **IScheduler**: Real-time scheduling interface (FIFO, DEADLINE)
3. **IWorkload**: Task execution interface (SOURCE, MIDDLE, SINK)
4. **ICommunicator**: Inter-task communication interface (UDP, shared memory)
5. **ILogger**: Logging interface (async UDP, file-based)

### Task Types

- **SOURCE Tasks**: Output-only (detection, sfm, lane, lidar-grabber)
- **MIDDLE Tasks**: Input-output (localization, ekf)
- **SINK Tasks**: Input-only (planner)

### Data Flow

```
SOURCE → MIDDLE → SINK
   ↓       ↓       ↓
 [TaskHeader + CumulativeChainData + Payload]
```

## Project Structure

```
task-runner/
├── CMakeLists.txt              # Build configuration
├── build.sh                   # Build script
├── docker-compose.yml         # Multi-container setup
├── src/
│   ├── main.cpp               # Application entry point
│   ├── interfaces/            # Plugin interfaces
│   │   ├── IScheduler.h
│   │   ├── IWorkload.h
│   │   ├── ICommunicator.h
│   │   └── ILogger.h
│   ├── core/                  # Core framework
│   │   ├── TaskRunner.h
│   │   ├── TaskConfig.h
│   │   ├── TaskFactory.h
│   │   ├── TaskHeader.h
│   │   └── Utils.h
│   ├── schedulers/            # Scheduler implementations
│   │   └── FIFOScheduler.h
│   ├── workloads/            # Workload implementations
│   │   ├── SourceWorkload.h
│   │   ├── MiddleWorkload.h
│   │   └── SinkWorkload.h
│   ├── communicators/        # Communication implementations
│   │   └── UDPCommunicator.h
│   └── loggers/              # Logger implementations
│       └── AsyncLogger.h
├── config/                   # Configuration files
│   ├── global.json          # System-wide configuration
│   └── tasks/               # Task-specific configurations
│       ├── detection.yaml
│       ├── planner.yaml
│       └── localization.yaml
└── docker/
    └── Dockerfile           # Container build definition
```

## Quick Start

### 1. Install Dependencies

```bash
# Ubuntu/Debian
./build.sh deps

# Or manually:
sudo apt-get install build-essential cmake pkg-config \
    libyaml-cpp-dev nlohmann-json3-dev libspdlog-dev
```

### 2. Build the Project

```bash
# Build native binary and Docker image
./build.sh

# Or build individually
./build.sh native    # Native binary only
./build.sh docker    # Docker image only
```

### 3. Run Individual Task

```bash
# Native execution
./build/task-runner --config config/tasks/detection.yaml --global config/global.json

# Docker execution
docker run --rm \
  -v $(pwd)/config:/app/config:ro \
  -e TASK_TYPE=detection \
  -e LOGGER_IP=127.0.0.1 \
  task-runner:latest
```

### 4. Run Complete System

```bash
# Using Docker Compose
docker-compose up

# Check logs
docker-compose logs -f planner
```

## Configuration

### Global Configuration (global.json)

```json
{
  "hyperPeriodMs": 6600,
  "chains": [
    {
      "id": 1,
      "name": "LiDAR_Chain",
      "type": "FULL_CHAIN",
      "tasks": ["lidar-grabber", "localization", "ekf", "planner"]
    }
  ],
  "logging": {
    "async": true,
    "logger_service": "logger:9999"
  }
}
```

### Task Configuration (task.yaml)

```yaml
task:
  name: "detection"
  type: "SOURCE"
  period: 200
  ticks: 174000000
  chainId: 5

scheduling:
  policy: "FIFO"
  priority: 99
  core: 18

communication:
  outputs:
    - target: "planner"
      service: "planner-service:5558"
      payload_size: 768000

logging:
  individual: true
  e2e: false
```

## Environment Variables

- `TASK_TYPE`: Task type for default configuration
- `CONFIG_PATH`: Path to task configuration file
- `GLOBAL_CONFIG_PATH`: Path to global configuration file
- `OFFSET_FOR_PHASE_MS`: Phase offset in milliseconds
- `LOGGER_IP`: Logger service IP address

## Container Deployment

### Docker Compose

The system supports running all tasks as separate containers:

```bash
docker-compose up
```

This starts:
- Logger service (UDP port 9999)
- All task containers with proper dependencies
- Shared network for inter-task communication

### Kubernetes

Deploy to Kubernetes using the provided manifests:

```bash
# Apply configurations
kubectl apply -f k8s/

# Check status
kubectl get pods -n waters2019-tasks
```

## Real-time Performance

### System Requirements

- Linux with real-time kernel (recommended)
- Root privileges or appropriate capabilities
- Dedicated CPU cores for real-time tasks

### Optimization Features

- **Assembly serialization**: Prevents out-of-order execution
- **DCE prevention**: Volatile sinks prevent compiler optimization
- **CPU affinity**: Individual core assignment
- **SCHED_FIFO**: Real-time scheduling policy
- **Non-blocking I/O**: UDP communication without blocking

### Timing Accuracy

- **Hyper-period synchronization**: 6600ms boundary alignment
- **Deterministic arrival times**: `base_time + (id-1) * period`
- **Microsecond precision**: Phase offset control
- **Jitter minimization**: ±1μs target accuracy

## Logging System

### Three Logging Types

1. **Individual Task Logging**: All tasks log execution times
2. **Middle Task Logging**: Partial response times for chain tasks
3. **E2E Logging**: End-to-end latency for complete chains

### Asynchronous UDP Logging

- **Non-blocking**: No impact on real-time performance
- **Container-friendly**: UDP-based, no shared filesystem required
- **Fallback support**: Automatic file logging if UDP fails

### Log File Structure

```
logs/
├── individual_response_chain_1.txt
├── middle_response_chain_1.txt
├── e2e_response_chain_1.txt
└── ...
```

## Development

### Adding New Task Types

1. Create task configuration YAML file
2. Add to global.json chains definition
3. No code changes required!

### Plugin Development

Implement the appropriate interface:

```cpp
class CustomScheduler : public IScheduler {
    // Implement interface methods
};

// Register with factory
TaskFactory::registerScheduler("CUSTOM",
    [](const SchedulingConfig& config) {
        return std::make_unique<CustomScheduler>();
    });
```

### Testing

```bash
# Run build tests
./build.sh test

# Container smoke test
docker run --rm task-runner:latest --help
```

## Migration from C System

### Compatibility

- **Same timing behavior**: Identical scheduling and phase control
- **Same data format**: Compatible TaskHeader and protocol
- **Same logging format**: Identical log file structure
- **Same performance**: Optimized for real-time execution

### Migration Path

1. **Phase 1**: Deploy alongside existing C system
2. **Phase 2**: Migrate individual tasks one by one
3. **Phase 3**: Full replacement with extended features

## Troubleshooting

### Common Issues

**Permission denied for real-time scheduling:**
```bash
# Run with capabilities
docker run --cap-add SYS_NICE task-runner:latest

# Or set limits
echo "* - rtprio 99" | sudo tee -a /etc/security/limits.conf
```

**Container networking issues:**
```bash
# Check service resolution
docker exec waters-detection nslookup planner-service

# Check UDP connectivity
docker exec waters-detection nc -u planner-service 5558
```

**Build failures:**
```bash
# Install missing dependencies
./build.sh deps

# Clean and rebuild
./build.sh clean
./build.sh native
```

## Contributing

1. Follow the plugin architecture for new features
2. Maintain compatibility with existing configurations
3. Add tests for new components
4. Update documentation

## License

This project implements the WATERS2019 benchmark system with modern C++ practices for improved maintainability and container deployment capabilities.