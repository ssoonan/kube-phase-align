#pragma once

#include <string>
#include <cstddef>
#include <memory>

// Forward declarations
struct CommunicationConfig;

/**
 * @brief Interface for inter-task communication
 *
 * Supports different communication protocols (UDP, shared memory, etc.)
 */
class ICommunicator {
public:
    virtual ~ICommunicator() = default;

    /**
     * @brief Initialize the communicator with given configuration
     * @param config Communication configuration parameters
     * @return true if initialization successful, false otherwise
     */
    virtual bool initialize(const CommunicationConfig& config) = 0;

    /**
     * @brief Send data to target task
     * @param target Target task name or address
     * @param data Pointer to data buffer
     * @param size Size of data in bytes
     * @return true if send successful, false otherwise
     */
    virtual bool send(const std::string& target, const void* data, size_t size) = 0;

    /**
     * @brief Receive data from source task
     * @param source Source task name or address
     * @param buffer Buffer to store received data
     * @param size Input: buffer size, Output: actual received size
     * @return true if receive successful, false otherwise
     */
    virtual bool receive(const std::string& source, void* buffer, size_t& size) = 0;

    /**
     * @brief Poll for incoming data (non-blocking)
     * @param source Source task name or address
     * @param timeout_ms Timeout in milliseconds (0 = non-blocking)
     * @return true if data available, false otherwise
     */
    virtual bool poll(const std::string& source, int timeout_ms = 0) = 0;

    /**
     * @brief Check if communicator is ready for operation
     * @return true if ready, false otherwise
     */
    virtual bool isReady() const = 0;

    /**
     * @brief Get maximum transmission unit (MTU)
     * @return Maximum data size per transmission
     */
    virtual size_t getMTU() const = 0;

    /**
     * @brief Get input data pointer for zero-copy access (MIDDLE/SINK tasks)
     * @param input_index Index of input source (0-based)
     * @return Pointer to input data, or nullptr if not available
     */
    virtual const uint8_t* getInputData(int input_index) = 0;

    /**
     * @brief Shutdown and cleanup communication resources
     */
    virtual void shutdown() = 0;
};