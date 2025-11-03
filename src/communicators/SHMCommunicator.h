#pragma once

#include "interfaces/ICommunicator.h"
#include "core/TaskConfig.h"
#include <string>
#include <vector>
#include <memory>
#include <atomic>
#include <cstdint>

/**
 * @brief Shared Memory Communicator (Double Buffering)
 *
 * Implements lock-free communication via /dev/shm with double buffering.
 * Based on the C implementation in ../src/common.c (lines 1393-1680).
 *
 * Memory layout:
 * [atomic_int current_idx][size_t buffer_size][buffer_A][buffer_B]
 */
class SHMCommunicator : public ICommunicator {
private:
    /**
     * @brief Shared memory buffer structure (matches C implementation)
     */
    struct SHMBuffer {
        std::atomic<int> current_idx;  // 0 or 1
        size_t buffer_size;            // Size of each buffer
        char data[];                   // Flexible array: [buffer_A][buffer_B]
    };

    /**
     * @brief Producer state (for SOURCE/MIDDLE tasks)
     */
    struct ProducerState {
        std::string shm_path;          // e.g., /dev/shm/waters2019/detection
        int fd = -1;
        void* mapped_addr = nullptr;
        size_t total_size = 0;
        SHMBuffer* shm_buf = nullptr;
        bool initialized = false;

        ~ProducerState() {
            cleanup();
        }

        void cleanup();
    };

    /**
     * @brief Consumer state (for MIDDLE/SINK tasks)
     */
    struct ConsumerState {
        struct Input {
            std::string shm_path;      // Input source SHM path
            int fd = -1;
            void* mapped_addr = nullptr;
            size_t total_size = 0;
            SHMBuffer* shm_buf = nullptr;

            void cleanup(size_t size);
        };

        std::vector<Input> inputs;
        bool initialized = false;

        ~ConsumerState() {
            cleanup();
        }

        void cleanup();
    };

    std::unique_ptr<ProducerState> producer_;
    std::unique_ptr<ConsumerState> consumer_;

    std::string task_name_;
    std::string shm_base_path_;        // From env var SHARED_MEMORY_PATH

    // For tracking inputs (MIDDLE/SINK tasks)
    std::vector<std::string> input_source_tasks_;

public:
    SHMCommunicator();
    ~SHMCommunicator() override;

    // ICommunicator interface
    bool initialize(const CommunicationConfig& config) override;
    bool send(const std::string& target, const void* data, size_t size) override;
    bool receive(const std::string& source, void* buffer, size_t& size) override;
    bool poll(const std::string& source, int timeout_ms = 0) override;
    bool isReady() const override;
    size_t getMTU() const override;
    void shutdown() override;

    /**
     * @brief Get input data pointer (zero-copy)
     *
     * @param input_index Input index (0-based)
     * @return Pointer to current buffer, nullptr if invalid
     */
    const uint8_t* getInputData(int input_index) override;

    /**
     * @brief Get number of inputs
     * @return Number of configured inputs
     */
    int getInputCount() const {
        return consumer_ ? consumer_->inputs.size() : 0;
    }

    /**
     * @brief Set task name (required before initialize)
     * @param name Task name
     */
    void setTaskName(const std::string& name) {
        task_name_ = name;
    }

private:
    /**
     * @brief Initialize producer (for SOURCE/MIDDLE tasks)
     *
     * @param output_size Output buffer size
     * @return true if successful
     */
    bool initProducer(size_t output_size);

    /**
     * @brief Initialize consumer (for MIDDLE/SINK tasks)
     *
     * @param inputs Input configurations
     * @return true if successful
     */
    bool initConsumer(const std::vector<CommEndpoint>& inputs);

    /**
     * @brief Build SHM path for task
     *
     * @param task_name Task name
     * @return SHM path (e.g., /dev/shm/waters2019/detection)
     */
    std::string buildSHMPath(const std::string& task_name) const;

    /**
     * @brief Ensure SHM file exists (create if needed)
     *
     * @param path SHM file path
     * @param size File size
     * @param flags open() flags (O_RDONLY or O_RDWR)
     * @return File descriptor, or -1 on error
     */
    int ensureSHMFileExists(const std::string& path, size_t size, int flags);

    /**
     * @brief Ensure SHM file exists with retry mechanism (for Consumer)
     *
     * Consumer can create file if Producer hasn't started yet.
     * Retries up to MAX_RETRIES with delay between attempts.
     *
     * @param path SHM file path
     * @param size File size
     * @return File descriptor, or -1 on error
     */
    int ensureSHMFileExistsWithRetry(const std::string& path, size_t size);

    /**
     * @brief Create directory recursively
     * @param path Directory path
     * @return true if successful
     */
    bool createDirectory(const std::string& path);

    /**
     * @brief Convert task name to lowercase
     * @param name Task name
     * @return Lowercase task name
     */
    std::string toLowercase(const std::string& name) const;
};
