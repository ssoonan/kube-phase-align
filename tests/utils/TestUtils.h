#pragma once

#include <vector>
#include <memory>
#include <string>
#include <iostream>
#include <cstdint>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#include <chrono>

#include "core/TaskHeader.h"

namespace TestUtils {

/**
 * @brief Get current time in microseconds since epoch
 * @return Current time in microseconds
 */
uint64_t getCurrentTimeMicroseconds();

/**
 * @brief Simulate execution delay for testing
 * @param milliseconds Delay in milliseconds
 */
void simulateDelay(int milliseconds);

/**
 * @brief Generate test payload with specified pattern
 * @param size Payload size in bytes
 * @param pattern Byte pattern to fill (default 0xAA)
 * @return Test payload vector
 */
std::vector<uint8_t> generateTestPayload(size_t size, uint8_t pattern = 0xAA);

/**
 * @brief Generate random payload for testing
 * @param size Payload size in bytes
 * @return Random payload vector
 */
std::vector<uint8_t> generateRandomPayload(size_t size);

/**
 * @brief Compare two payloads for equality
 * @param payload1 First payload
 * @param payload2 Second payload
 * @return true if payloads are identical
 */
bool comparePayloads(const std::vector<uint8_t>& payload1, const std::vector<uint8_t>& payload2);

/**
 * @brief Create test TaskHeader with specified parameters
 * @param task_id Task identifier
 * @param chain_id Chain identifier
 * @param sequence Sequence number
 * @param timestamp Timestamp in microseconds
 * @param payload_size Payload size
 * @param chain_type Chain type (FULL_CHAIN or PARTIAL_CHAIN)
 * @return TaskHeader instance
 */
TaskHeader createTestTaskHeader(uint32_t task_id, uint32_t chain_id, uint64_t sequence,
                               uint64_t timestamp, uint32_t payload_size,
                               ChainType chain_type = ChainType::FULL_CHAIN);

/**
 * @brief Create test TaskInfo with specified parameters
 * @param name Task name
 * @param sequence Sequence number
 * @param arrival Arrival time
 * @param completion Completion time
 * @param chain_id Chain identifier
 * @return TaskInfo instance
 */
TaskInfo createTestTaskInfo(const std::string& name, uint64_t sequence,
                           uint64_t arrival, uint64_t completion, uint32_t chain_id);

/**
 * @brief Create test CumulativeChainData with specified tasks
 * @param tasks Vector of TaskInfo objects
 * @return Unique pointer to CumulativeChainData
 */
std::unique_ptr<CumulativeChainData> createTestCumulativeData(
        const std::vector<TaskInfo>& tasks);

/**
 * @brief Calculate latency between two timestamps
 * @param start_time_us Start time in microseconds
 * @param end_time_us End time in microseconds
 * @return Latency in microseconds
 */
double calculateLatency(uint64_t start_time_us, uint64_t end_time_us);

/**
 * @brief Check if latency is within reasonable bounds
 * @param latency_us Measured latency in microseconds
 * @param expected_us Expected latency in microseconds
 * @param tolerance_percent Tolerance percentage (default 20%)
 * @return true if latency is reasonable
 */
bool isLatencyReasonable(double latency_us, double expected_us, double tolerance_percent = 20.0);

/**
 * @brief Print timing statistics for a vector of latencies
 * @param latencies Vector of latency measurements
 * @param description Description of the measurement
 */
void printTimingStatistics(const std::vector<double>& latencies, const std::string& description);

/**
 * @brief Simple UDP test server for testing communication
 */
class UDPTestServer {
private:
    int port_;
    int socket_;
    bool running_;
    std::vector<std::vector<uint8_t>> received_data_;

public:
    explicit UDPTestServer(int port);
    ~UDPTestServer();

    /**
     * @brief Start the UDP server
     * @return true if started successfully
     */
    bool start();

    /**
     * @brief Stop the UDP server
     */
    void stop();

    /**
     * @brief Receive data from clients
     * @param data Output buffer for received data
     * @param timeout_ms Timeout in milliseconds
     * @return true if data received
     */
    bool receiveData(std::vector<uint8_t>& data, int timeout_ms = 1000);

    /**
     * @brief Get count of received messages
     * @return Number of received messages
     */
    size_t getReceivedCount() const;

    /**
     * @brief Get all received data
     * @return Vector of all received data buffers
     */
    const std::vector<std::vector<uint8_t>>& getAllReceivedData() const;

    /**
     * @brief Check if server is running
     * @return true if running
     */
    bool isRunning() const { return running_; }
};

} // namespace TestUtils