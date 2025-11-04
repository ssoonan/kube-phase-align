#pragma once

#include <cstdint>
#include <vector>
#include <cstring>

/**
 * @brief Fixed-size header for task communication (36 bytes)
 *
 * This header is included within the payload size.
 * Layout: [TaskHeader][AccumulatedChain warray][Actual Data]
 */
struct TaskHeader {
    uint32_t current_task_id;     // Current task identifier
    uint32_t payload_size;         // Total payload size (this struct + chains + data)
    uint64_t sequence_number;      // Current task's sequence number
    uint64_t timestamp;            // Current task start time (microseconds)
    uint32_t num_chains;           // Number of accumulated chains
    uint32_t reserved1;            // Reserved for future use
    uint32_t reserved2;            // Reserved for future use

    TaskHeader() : current_task_id(0), payload_size(0), sequence_number(0),
                   timestamp(0), num_chains(0), reserved1(0), reserved2(0) {}

    TaskHeader(uint32_t task_id, uint32_t size, uint64_t seq_num,
               uint64_t ts, uint32_t chains)
        : current_task_id(task_id), payload_size(size), sequence_number(seq_num),
          timestamp(ts), num_chains(chains), reserved1(0), reserved2(0) {}
} __attribute__((packed));

static_assert(sizeof(TaskHeader) == 36, "TaskHeader must be exactly 36 bytes");

/**
 * @brief Accumulated chain metadata (16 bytes per chain)
 *
 * This structure is included within the payload, following TaskHeader.
 */
struct AccumulatedChain {
    uint32_t chain_id;             // Chain identifier (1, 3, 4, 5)
    uint32_t reserved;             // Reserved for future use
    uint64_t start_time;           // Chain start time (first SOURCE's timestamp)

    AccumulatedChain() : chain_id(0), reserved(0), start_time(0) {}

    AccumulatedChain(uint32_t id, uint64_t start)
        : chain_id(id), reserved(0), start_time(start) {}
} __attribute__((packed));

static_assert(sizeof(AccumulatedChain) == 16, "AccumulatedChain must be exactly 16 bytes");

/**
 * @brief Helper class for managing task data buffers
 *
 * Provides convenient access to TaskHeader, AccumulatedChain array, and payload data.
 * Memory layout: [TaskHeader][AccumulatedChain × N][Payload Data]
 *
 * All components are within the total payload size.
 */
class TaskDataBuffer {
private:
    std::vector<uint8_t> buffer_;

public:
    TaskDataBuffer() = default;

    /**
     * @brief Construct buffer with specified total size
     * @param total_size Total buffer size (TaskHeader + chains + data)
     */
    explicit TaskDataBuffer(size_t total_size) {
        buffer_.resize(total_size, 0);
    }

    /**
     * @brief Initialize buffer for SOURCE task
     *
     * @param task_id Current task ID
     * @param payload_size Total payload size (must fit header + 1 chain + data)
     * @param sequence Task sequence number
     * @param timestamp Task start time (microseconds)
     * @param chain_id Chain ID this SOURCE task starts
     * @return true if initialization successful
     */
    bool initializeSource(uint32_t task_id, size_t payload_size,
                         uint64_t sequence, uint64_t timestamp,
                         uint32_t chain_id) {
        if (payload_size < sizeof(TaskHeader) + sizeof(AccumulatedChain)) {
            return false;
        }

        buffer_.resize(payload_size, 0);

        // 1. TaskHeader
        TaskHeader* header = getHeader();
        header->current_task_id = task_id;
        header->payload_size = payload_size;
        header->sequence_number = sequence;
        header->timestamp = timestamp;
        header->num_chains = 1;  // SOURCE always starts with 1 chain

        // 2. AccumulatedChain
        AccumulatedChain* chain = getChains();
        chain->chain_id = chain_id;
        chain->start_time = timestamp;

        return true;
    }

    /**
     * @brief Initialize buffer for MIDDLE/SINK task
     *
     * @param task_id Current task ID
     * @param payload_size Total payload size
     * @param sequence Task sequence number
     * @param timestamp Task start time (microseconds)
     * @param chains Vector of accumulated chains from inputs
     * @return true if initialization successful
     */
    bool initializeMiddleSink(uint32_t task_id, size_t payload_size,
                              uint64_t sequence, uint64_t timestamp,
                              const std::vector<AccumulatedChain>& chains) {
        size_t required_size = sizeof(TaskHeader) +
                              chains.size() * sizeof(AccumulatedChain);
        if (payload_size < required_size) {
            return false;
        }

        buffer_.resize(payload_size, 0);

        // 1. TaskHeader
        TaskHeader* header = getHeader();
        header->current_task_id = task_id;
        header->payload_size = payload_size;
        header->sequence_number = sequence;
        header->timestamp = timestamp;
        header->num_chains = chains.size();

        // 2. AccumulatedChain array
        AccumulatedChain* chain_array = getChains();
        for (size_t i = 0; i < chains.size(); i++) {
            chain_array[i] = chains[i];
        }

        return true;
    }

    /**
     * @brief Parse buffer received from SHM/network
     *
     * @param data Raw buffer data
     * @param size Buffer size
     * @return true if parsing successful
     */
    bool parseFromRawBuffer(const uint8_t* data, size_t size) {
        if (size < sizeof(TaskHeader)) {
            return false;
        }

        buffer_.assign(data, data + size);

        // Validate header
        const TaskHeader* header = getHeader();
        if (header->payload_size != size) {
            return false;
        }

        size_t expected_size = sizeof(TaskHeader) +
                              header->num_chains * sizeof(AccumulatedChain);
        if (size < expected_size) {
            return false;
        }

        return true;
    }

    /**
     * @brief Get pointer to TaskHeader
     * @return TaskHeader pointer
     */
    TaskHeader* getHeader() {
        return reinterpret_cast<TaskHeader*>(buffer_.data());
    }

    const TaskHeader* getHeader() const {
        return reinterpret_cast<const TaskHeader*>(buffer_.data());
    }

    /**
     * @brief Get pointer to AccumulatedChain array
     * @return AccumulatedChain array pointer
     */
    AccumulatedChain* getChains() {
        return reinterpret_cast<AccumulatedChain*>(
            buffer_.data() + sizeof(TaskHeader)
        );
    }

    const AccumulatedChain* getChains() const {
        return reinterpret_cast<const AccumulatedChain*>(
            buffer_.data() + sizeof(TaskHeader)
        );
    }

    /**
     * @brief Get vector of accumulated chains (for easier manipulation)
     * @return Vector of AccumulatedChain objects
     */
    std::vector<AccumulatedChain> getChainsVector() const {
        const TaskHeader* header = getHeader();
        const AccumulatedChain* chains = getChains();

        std::vector<AccumulatedChain> result;
        for (uint32_t i = 0; i < header->num_chains; i++) {
            result.push_back(chains[i]);
        }
        return result;
    }

    /**
     * @brief Get pointer to payload data section
     *
     * @return Payload data pointer (after header + chains)
     */
    void* getPayload() {
        const TaskHeader* header = getHeader();
        size_t offset = sizeof(TaskHeader) +
                       header->num_chains * sizeof(AccumulatedChain);
        return buffer_.data() + offset;
    }

    const void* getPayload() const {
        const TaskHeader* header = getHeader();
        size_t offset = sizeof(TaskHeader) +
                       header->num_chains * sizeof(AccumulatedChain);
        return buffer_.data() + offset;
    }

    /**
     * @brief Get available payload data size
     *
     * @return Payload size (total - header - chains)
     */
    size_t getPayloadSize() const {
        if (buffer_.empty()) {
            return 0;
        }

        const TaskHeader* header = getHeader();
        size_t metadata_size = sizeof(TaskHeader) +
                              header->num_chains * sizeof(AccumulatedChain);

        if (buffer_.size() < metadata_size) {
            return 0;
        }

        return buffer_.size() - metadata_size;
    }

    /**
     * @brief Get raw buffer pointer for SHM/network transmission
     * @return Raw buffer pointer
     */
    const uint8_t* data() const { return buffer_.data(); }
    uint8_t* data() { return buffer_.data(); }

    /**
     * @brief Get total buffer size
     * @return Buffer size in bytes
     */
    size_t size() const { return buffer_.size(); }

    /**
     * @brief Check if buffer is empty
     * @return true if empty
     */
    bool empty() const { return buffer_.empty(); }

    /**
     * @brief Clear buffer
     */
    void clear() { buffer_.clear(); }

    /**
     * @brief Resize buffer
     * @param new_size New size in bytes
     */
    void resize(size_t new_size) { buffer_.resize(new_size, 0); }
};
