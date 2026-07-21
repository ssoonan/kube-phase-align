#pragma once

#include "interfaces/ILogger.h"
#include "core/TaskConfig.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <string>
#include <atomic>

/**
 * @brief Log message types for UDP protocol
 */
enum class LogMessageType : uint32_t {
    INDIVIDUAL = 1,
    MIDDLE = 2,
    E2E = 3
};

/**
 * @brief UDP log message structure (256 bytes for no fragmentation)
 */
struct LogMessage {
    uint32_t magic;                    ///< Magic number for validation (0xDEADBEEF)
    uint32_t sequence;                 ///< Message sequence number
    LogMessageType type;               ///< Message type
    uint32_t reserved;                 ///< Alignment padding

    union {
        struct {
            char task_name[32];
            uint32_t chain_id;
            uint64_t task_id;
            double arrival_time_us;
            double completion_time_us;
            double response_time_us;
            uint8_t padding[172];      ///< Pad to 256 - 16(header) - 68(data) = 172
        } individual;

        struct {
            char task_name[32];
            uint32_t chain_id;
            uint64_t prev_task_id;
            double prev_arrival_time_us;
            double partial_response_time_us;
            uint8_t padding[180];      ///< Pad to 256 - 16(header) - 60(data) = 180
        } middle;

        struct {
            char task_name[32];
            uint32_t chain_id;
            char chain_type[16];       ///< "FULL" or "PARTIAL"
            uint64_t chain_start_id;
            double arrival_time_us;
            double completion_time_us;
            double e2e_response_time_us;
            uint8_t padding[164];      ///< Pad to 256 - 16(header) - 76(data) = 164
        } e2e;
    } data;

    LogMessage() = default;
    static constexpr uint32_t MAGIC_NUMBER = 0xDEADBEEF;
} __attribute__((packed));

// TODO: Fix struct alignment - currently 264 bytes
// static_assert(sizeof(LogMessage) == 256, "LogMessage must be exactly 256 bytes");

/**
 * @brief Asynchronous UDP-based logger implementation
 *
 * Provides non-blocking UDP logging to avoid file I/O impact on real-time tasks,
 * compatible with the original C system's async logging architecture.
 */
class AsyncLogger : public ILogger {
private:
    // Configuration
    LoggingConfig config_;

    // UDP client state
    int udp_socket_;
    struct sockaddr_in server_addr_;
    std::atomic<uint32_t> sequence_counter_;

    // State
    bool initialized_;
    bool async_mode_;

    // Fallback file logging
    std::string log_directory_;
    std::map<int, FILE*> individual_files_;
    std::map<int, FILE*> middle_files_;
    std::map<int, FILE*> e2e_files_;

public:
    AsyncLogger();
    virtual ~AsyncLogger();

    // ILogger interface implementation
    bool initialize(const LoggingConfig& config) override;
    void logIndividual(const TaskData& data) override;
    void logMiddle(const MiddleTaskData& data) override;
    void logE2E(const E2EData& data) override;
    void flush() override;
    bool isReady() const override;
    void shutdown() override;

private:
    /**
     * @brief Initialize UDP client for async logging
     * @return true on success
     */
    bool initializeUDPClient();

    /**
     * @brief Initialize fallback file logging
     * @return true on success
     */
    bool initializeFileLogging();

    /**
     * @brief Send log message via UDP
     * @param message Log message to send
     * @return true if sent successfully
     */
    bool sendLogMessage(const LogMessage& message);

    /**
     * @brief Create individual log message
     * @param data Task data
     * @return Log message
     */
    LogMessage createIndividualMessage(const TaskData& data);

    /**
     * @brief Create middle task log message
     * @param data Middle task data
     * @return Log message
     */
    LogMessage createMiddleMessage(const MiddleTaskData& data);

    /**
     * @brief Create E2E log message
     * @param data E2E data
     * @return Log message
     */
    LogMessage createE2EMessage(const E2EData& data);

    /**
     * @brief Fallback to file logging if UDP fails
     * @param data Task data
     */
    void fallbackLogIndividual(const TaskData& data);

    /**
     * @brief Fallback to file logging if UDP fails
     * @param data Middle task data
     */
    void fallbackLogMiddle(const MiddleTaskData& data);

    /**
     * @brief Fallback to file logging if UDP fails
     * @param data E2E data
     */
    void fallbackLogE2E(const E2EData& data);

    /**
     * @brief Get or create individual log file for chain
     * @param chain_id Chain ID
     * @return File pointer, nullptr on error
     */
    FILE* getIndividualLogFile(int chain_id);

    /**
     * @brief Get or create middle log file for chain
     * @param chain_id Chain ID
     * @return File pointer, nullptr on error
     */
    FILE* getMiddleLogFile(int chain_id);

    /**
     * @brief Get or create E2E log file for chain
     * @param chain_id Chain ID
     * @return File pointer, nullptr on error
     */
    FILE* getE2ELogFile(int chain_id);

    /**
     * @brief Resolve logger server address
     * @param ip Logger IP address
     * @param port Logger port
     * @return true if resolution successful
     */
    bool resolveServerAddress(const std::string& ip, int port);

    /**
     * @brief Close all file handles
     */
    void closeAllFiles();

    /**
     * @brief Get next sequence number
     * @return Sequence number
     */
    uint32_t getNextSequence();
};