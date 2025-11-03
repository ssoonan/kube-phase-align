#include "communicators/SHMCommunicator.h"
#include "core/DebugLog.h"
#include "core/Utils.h"
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <cerrno>
#include <iostream>
#include <algorithm>
#include <cctype>

// Debug print macro (similar to C implementation)
#define SHM_DEBUG 1
#if SHM_DEBUG
#define SHM_PRINT(fmt, ...) fprintf(stdout, "[SHM] " fmt, ##__VA_ARGS__)
#else
#define SHM_PRINT(fmt, ...) do {} while(0)
#endif

SHMCommunicator::SHMCommunicator()
    : task_name_(""),
      shm_base_path_("/dev/shm/waters2019") {
}

SHMCommunicator::~SHMCommunicator() {
    shutdown();
}

bool SHMCommunicator::initialize(const CommunicationConfig& config) {
    // Get SHM base path from environment variable
    shm_base_path_ = Utils::getEnvironmentVariable("SHARED_MEMORY_PATH", "/dev/shm/waters2019");

    // Create base directory
    if (!createDirectory(shm_base_path_)) {
        DEBUG_LOG_CERR << "[SHM] Failed to create base directory: " << shm_base_path_ << std::endl;
        return false;
    }

    // Initialize producer (if output_size > 0)
    if (config.output_size > 0) {
        if (!initProducer(config.output_size)) {
            DEBUG_LOG_CERR << "[SHM] Failed to initialize producer" << std::endl;
            return false;
        }
    }

    // Initialize consumer (if inputs exist)
    if (!config.inputs.empty()) {
        if (!initConsumer(config.inputs)) {
            DEBUG_LOG_CERR << "[SHM] Failed to initialize consumer" << std::endl;
            return false;
        }
    }

    return true;
}

bool SHMCommunicator::send(const std::string& /* target */, const void* data, size_t size) {
    if (!producer_ || !producer_->initialized) {
        DEBUG_LOG_CERR << "[SHM] Producer not initialized" << std::endl;
        return false;
    }

    if (size > producer_->shm_buf->buffer_size) {
        DEBUG_LOG_CERR << "[SHM] Data size " << size << " exceeds buffer size "
                  << producer_->shm_buf->buffer_size << std::endl;
        return false;
    }

    // 1. Read current index (buffer reader is using)
    int current = producer_->shm_buf->current_idx.load(std::memory_order_relaxed);

    // 2. Write to opposite buffer (0 -> 1, 1 -> 0)
    int write_idx = 1 - current;
    char* write_buffer = producer_->shm_buf->data +
                        (write_idx * producer_->shm_buf->buffer_size);

    // 3. Copy data
    std::memcpy(write_buffer, data, size);

    // 4. Memory barrier (ensure write completion)
    std::atomic_thread_fence(std::memory_order_release);

    // 5. Switch current_idx (reader will see new data)
    producer_->shm_buf->current_idx.store(write_idx, std::memory_order_release);

    return true;
}

bool SHMCommunicator::receive(const std::string& source, void* buffer, size_t& size) {
    if (!consumer_ || !consumer_->initialized) {
        return false;
    }

    // Find input index by source name
    int input_idx = -1;
    for (size_t i = 0; i < input_source_tasks_.size(); i++) {
        if (input_source_tasks_[i] == source) {
            input_idx = static_cast<int>(i);
            break;
        }
    }

    if (input_idx < 0 || input_idx >= static_cast<int>(consumer_->inputs.size())) {
        return false;
    }

    const uint8_t* data = getInputData(input_idx);
    if (!data) {
        return false;
    }

    // Copy data to buffer
    size_t copy_size = std::min(size, consumer_->inputs[input_idx].shm_buf->buffer_size);
    std::memcpy(buffer, data, copy_size);
    size = copy_size;

    return true;
}

bool SHMCommunicator::poll(const std::string& /* source */, int /* timeout_ms */) {
    // Shared memory always has data ready (no polling needed)
    return consumer_ && consumer_->initialized;
}

bool SHMCommunicator::isReady() const {
    bool producer_ready = !producer_ || producer_->initialized;
    bool consumer_ready = !consumer_ || consumer_->initialized;
    return producer_ready && consumer_ready;
}

size_t SHMCommunicator::getMTU() const {
    if (producer_ && producer_->initialized) {
        return producer_->shm_buf->buffer_size;
    }
    return 0;
}

void SHMCommunicator::shutdown() {
    producer_.reset();
    consumer_.reset();
}

const uint8_t* SHMCommunicator::getInputData(int input_index) {
    if (!consumer_ || !consumer_->initialized) {
        return nullptr;
    }

    if (input_index < 0 || input_index >= static_cast<int>(consumer_->inputs.size())) {
        return nullptr;
    }

    auto& input = consumer_->inputs[input_index];
    if (!input.shm_buf) {
        return nullptr;
    }

    // 1. Read current index (buffer producer last wrote)
    int current = input.shm_buf->current_idx.load(std::memory_order_acquire);

    // 2. Memory barrier (ensure read completion - pairs with producer's release)
    std::atomic_thread_fence(std::memory_order_acquire);

    // 3. Return pointer to current buffer
    char* read_buffer = input.shm_buf->data +
                       (current * input.shm_buf->buffer_size);

    return reinterpret_cast<uint8_t*>(read_buffer);
}

// Private methods

bool SHMCommunicator::initProducer(size_t output_size) {
    if (task_name_.empty()) {
        DEBUG_LOG_CERR << "[SHM] Task name not set" << std::endl;
        return false;
    }

    producer_ = std::make_unique<ProducerState>();

    // Build SHM path
    producer_->shm_path = buildSHMPath(task_name_);

    // Calculate total size: header + buffer_A + buffer_B
    size_t header_size = sizeof(std::atomic<int>) + sizeof(size_t);
    producer_->total_size = header_size + (output_size * 2);

    // Create/open SHM file
    producer_->fd = ensureSHMFileExists(producer_->shm_path, producer_->total_size, O_RDWR);
    if (producer_->fd < 0) {
        return false;
    }

    // mmap memory
    producer_->mapped_addr = mmap(nullptr, producer_->total_size,
                                  PROT_READ | PROT_WRITE, MAP_SHARED,
                                  producer_->fd, 0);
    if (producer_->mapped_addr == MAP_FAILED) {
        DEBUG_LOG_CERR << "[SHM] Failed to mmap " << producer_->shm_path
                  << ": " << std::strerror(errno) << std::endl;
        close(producer_->fd);
        return false;
    }

    // Set structure pointer
    producer_->shm_buf = static_cast<SHMBuffer*>(producer_->mapped_addr);

    // Initialize: current_idx = 0, buffer_size
    producer_->shm_buf->current_idx.store(0, std::memory_order_relaxed);
    producer_->shm_buf->buffer_size = output_size;

    producer_->initialized = true;

    SHM_PRINT("Producer initialized: %s (buffer_size=%zu, total=%zu)\n",
              producer_->shm_path.c_str(), output_size, producer_->total_size);

    return true;
}

bool SHMCommunicator::initConsumer(const std::vector<CommEndpoint>& inputs) {
    consumer_ = std::make_unique<ConsumerState>();
    consumer_->inputs.resize(inputs.size());

    for (size_t i = 0; i < inputs.size(); i++) {
        const auto& endpoint = inputs[i];
        auto& input = consumer_->inputs[i];

        // Store source task name for lookup
        input_source_tasks_.push_back(endpoint.source_task);

        // Build SHM path
        input.shm_path = buildSHMPath(endpoint.source_task);

        // Calculate total size
        size_t header_size = sizeof(std::atomic<int>) + sizeof(size_t);
        input.total_size = header_size + (endpoint.size * 2);

        // Open SHM file with retry mechanism
        // Consumer can create file if Producer hasn't started yet (with O_CREAT)
        input.fd = ensureSHMFileExistsWithRetry(input.shm_path, input.total_size);
        if (input.fd < 0) {
            DEBUG_LOG_CERR << "[SHM] Failed to open/create " << input.shm_path << std::endl;
            input.fd = -1;
            continue;
        }

        // mmap memory (read-only)
        input.mapped_addr = mmap(nullptr, input.total_size,
                                PROT_READ, MAP_SHARED,
                                input.fd, 0);
        if (input.mapped_addr == MAP_FAILED) {
            DEBUG_LOG_CERR << "[SHM] Failed to mmap " << input.shm_path
                      << ": " << std::strerror(errno) << std::endl;
            close(input.fd);
            input.fd = -1;
            input.mapped_addr = nullptr;
            continue;
        }

        // Set structure pointer
        input.shm_buf = static_cast<SHMBuffer*>(input.mapped_addr);

        SHM_PRINT("Consumer mapped: %s (size=%zu)\n",
                  input.shm_path.c_str(), input.total_size);
    }

    consumer_->initialized = true;
    return true;
}

std::string SHMCommunicator::buildSHMPath(const std::string& task_name) const {
    std::string task_lower = toLowercase(task_name);
    return shm_base_path_ + "/" + task_lower;
}

int SHMCommunicator::ensureSHMFileExists(const std::string& path, size_t size, int flags) {
    // 1. Try to open existing file
    int fd = open(path.c_str(), flags, 0666);

    if (fd < 0 && errno == ENOENT) {
        // 2. File doesn't exist -> create it (O_CREAT | O_EXCL for race condition prevention)
        fd = open(path.c_str(), O_RDWR | O_CREAT | O_EXCL, 0666);

        if (fd >= 0) {
            // Created by me -> resize with ftruncate
            if (ftruncate(fd, size) < 0) {
                DEBUG_LOG_CERR << "[SHM] Failed to resize " << path
                          << ": " << std::strerror(errno) << std::endl;
                close(fd);
                return -1;
            }
            SHM_PRINT("Created new file: %s (%zu bytes)\n", path.c_str(), size);
        } else if (errno == EEXIST) {
            // 3. Another process created it simultaneously -> reopen
            fd = open(path.c_str(), flags, 0666);
            if (fd >= 0) {
                SHM_PRINT("Opened existing file: %s\n", path.c_str());
            }
        }
    }

    if (fd < 0) {
        DEBUG_LOG_CERR << "[SHM] Failed to open " << path
                  << ": " << std::strerror(errno) << std::endl;
    }

    return fd;
}

int SHMCommunicator::ensureSHMFileExistsWithRetry(const std::string& path, size_t size) {
    /**
     * @brief Consumer-specific file open with retry and creation capability
     *
     * Strategy:
     * 1. Try to open existing file (O_RDONLY)
     * 2. If not found, create it (O_RDWR | O_CREAT | O_EXCL)
     * 3. If another process created it simultaneously, open it
     * 4. Retry mechanism for eventual consistency
     *
     * This allows Consumer to start before Producer, providing sync without
     * explicit synchronization primitives.
     */

    const int MAX_RETRIES = 50;              // 50 attempts
    const int RETRY_DELAY_US = 10000;        // 10ms between retries

    int fd = -1;

    for (int attempt = 0; attempt < MAX_RETRIES; attempt++) {
        // 1. Try to open existing file (read-write for potential creation)
        fd = open(path.c_str(), O_RDWR, 0666);

        if (fd >= 0) {
            SHM_PRINT("Consumer opened existing file: %s (attempt %d)\n",
                      path.c_str(), attempt);
            return fd;
        }

        if (errno != ENOENT) {
            // Some other error occurred (permission denied, etc)
            DEBUG_LOG_CERR << "[SHM] Failed to open " << path
                      << ": " << std::strerror(errno) << std::endl;
            return -1;
        }

        // 2. File doesn't exist -> try to create it
        fd = open(path.c_str(), O_RDWR | O_CREAT | O_EXCL, 0666);

        if (fd >= 0) {
            // I created it -> initialize with double buffering structure
            if (ftruncate(fd, size) < 0) {
                DEBUG_LOG_CERR << "[SHM] Failed to resize " << path
                          << ": " << std::strerror(errno) << std::endl;
                close(fd);
                return -1;
            }

            // Initialize atomic index to 0
            void* mapped = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                               MAP_SHARED, fd, 0);
            if (mapped != MAP_FAILED) {
                SHMBuffer* buf = static_cast<SHMBuffer*>(mapped);
                buf->current_idx.store(0, std::memory_order_relaxed);
                buf->buffer_size = size - (sizeof(std::atomic<int>) + sizeof(size_t));
                munmap(mapped, size);
            }

            SHM_PRINT("Consumer created file: %s (%zu bytes, attempt %d)\n",
                      path.c_str(), size, attempt);
            return fd;
        }

        if (errno == EEXIST) {
            // Another process created it -> retry open
            SHM_PRINT("Another process created %s, retrying... (attempt %d)\n",
                      path.c_str(), attempt);
            usleep(RETRY_DELAY_US);
            continue;
        }

        // Other errors (permission denied, etc)
        DEBUG_LOG_CERR << "[SHM] Failed to create " << path
                  << ": " << std::strerror(errno) << std::endl;
        return -1;
    }

    DEBUG_LOG_CERR << "[SHM] Max retries exceeded for " << path << std::endl;
    return -1;
}

bool SHMCommunicator::createDirectory(const std::string& path) {
    struct stat st;
    if (stat(path.c_str(), &st) == 0) {
        return S_ISDIR(st.st_mode);
    }

    // Create directory
    if (mkdir(path.c_str(), 0755) < 0) {
        if (errno != EEXIST) {
            DEBUG_LOG_CERR << "[SHM] Failed to create directory " << path
                      << ": " << std::strerror(errno) << std::endl;
            return false;
        }
    }

    return true;
}

std::string SHMCommunicator::toLowercase(const std::string& name) const {
    std::string result = name;
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return result;
}

// ProducerState cleanup
void SHMCommunicator::ProducerState::cleanup() {
    if (!initialized) {
        return;
    }

    if (mapped_addr && mapped_addr != MAP_FAILED) {
        munmap(mapped_addr, total_size);
        mapped_addr = nullptr;
    }

    if (fd >= 0) {
        close(fd);
        fd = -1;
    }

    // Remove SHM file
    if (!shm_path.empty()) {
        unlink(shm_path.c_str());
        SHM_PRINT("Cleaned up producer: %s\n", shm_path.c_str());
    }

    initialized = false;
}

// ConsumerState::Input cleanup
void SHMCommunicator::ConsumerState::Input::cleanup(size_t size) {
    if (mapped_addr && mapped_addr != MAP_FAILED) {
        munmap(mapped_addr, size);
        mapped_addr = nullptr;
    }

    if (fd >= 0) {
        close(fd);
        fd = -1;
    }
}

// ConsumerState cleanup
void SHMCommunicator::ConsumerState::cleanup() {
    if (!initialized) {
        return;
    }

    for (auto& input : inputs) {
        input.cleanup(input.total_size);
    }

    inputs.clear();
    initialized = false;
}
