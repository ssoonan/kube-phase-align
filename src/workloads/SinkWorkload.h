#pragma once

#include "interfaces/IWorkload.h"
#include "interfaces/ICommunicator.h"
#include "interfaces/ILogger.h"
#include "core/TaskConfig.h"
#include "core/TaskHeader.h"
#include <memory>
#include <vector>
#include <map>

/**
 * @brief Sink workload implementation for INPUT-only tasks
 *
 * Handles tasks that receive input from multiple sources and perform final processing (planner).
 * Implements the pattern: receive from multiple sources -> simulate work -> E2E logging.
 */
class SinkWorkload : public IWorkload {
private:
    // Configuration
    TaskConfig config_;
    std::shared_ptr<ICommunicator> communicator_;
    std::shared_ptr<ILogger> logger_;

    // Runtime state
    uint64_t task_sequence_;
    bool data_ready_;

    // Input source management
    struct InputSource {
        std::string name;
        std::string service;
        int chain_id;
        size_t payload_size;
        bool has_new_data;
        TaskDataBuffer buffer;
        struct timespec last_receive_time;
    };
    std::vector<InputSource> input_sources_;

    // E2E tracking
    struct E2ETracker {
        TaskHeader header;
        std::unique_ptr<CumulativeChainData> cumulative_data;
        bool ready_for_logging;
    };
    std::map<int, E2ETracker> e2e_trackers_; // keyed by chain_id

public:
    SinkWorkload();
    virtual ~SinkWorkload() = default;

    // IWorkload interface implementation
    bool initialize(const TaskConfig& config) override;
    void execute() override;
    TaskType getType() const override { return TaskType::SINK; }
    std::string getName() const override { return config_.name; }
    std::vector<int> getChainIds() const override { return config_.chain_ids; }
    bool isReady() const override { return data_ready_; }
    void shutdown() override;

    /**
     * @brief Set communicator instance
     * @param communicator Shared pointer to communicator
     */
    void setCommunicator(std::shared_ptr<ICommunicator> communicator);

    /**
     * @brief Set logger instance
     * @param logger Shared pointer to logger
     */
    void setLogger(std::shared_ptr<ILogger> logger);

private:
    /**
     * @brief Poll and receive data from all input sources
     * @return true if any new data received
     */
    bool pollAndReceiveInputs();

    /**
     * @brief Process received data from all sources
     *
     * Parses TaskHeaders and CumulativeChainData from each input source,
     * updates E2E tracking information, and determines readiness for execution.
     */
    void processInputData();

    /**
     * @brief Execute simulation phases
     *
     * Runs through all configured execution phases using delay_cycles.
     */
    void executeSimulationPhases();

    /**
     * @brief Log individual task execution for all received chains
     * @param completion_time Task completion time
     */
    void logIndividualExecutions(const struct timespec& completion_time);

    /**
     * @brief Log E2E latency for all complete chains
     * @param completion_time Task completion time
     */
    void logE2ELatencies(const struct timespec& completion_time);

    /**
     * @brief Initialize input sources from configuration
     */
    void initializeInputSources();

    /**
     * @brief Check if sufficient input data is available for execution
     * @return true if ready to execute
     */
    bool checkInputsReady();

    /**
     * @brief Update E2E tracker for specific chain
     * @param chain_id Chain ID to update
     * @param header TaskHeader from input
     * @param cumulative Cumulative chain data
     */
    void updateE2ETracker(int chain_id, const TaskHeader& header,
                         const CumulativeChainData* cumulative);

    /**
     * @brief Determine chain type (FULL_CHAIN or PARTIAL_CHAIN)
     * @param chain_id Chain ID
     * @param cumulative Cumulative chain data
     * @return ChainType enum value
     */
    ChainType determineChainType(int chain_id, const CumulativeChainData* cumulative);

    /**
     * @brief Calculate E2E latency for a chain
     * @param chain_id Chain ID
     * @param completion_time Sink completion time
     * @return E2E latency in microseconds
     */
    double calculateE2ELatency(int chain_id, const struct timespec& completion_time);

    /**
     * @brief Check if chain should be logged to file (FULL_CHAIN only)
     * @param chain_type Chain type
     * @return true if should log to file
     */
    bool shouldLogToFile(ChainType chain_type);

    /**
     * @brief Get chain start time from cumulative data
     * @param cumulative Cumulative chain data
     * @return Start time in microseconds, 0 if no data
     */
    uint64_t getChainStartTime(const CumulativeChainData* cumulative);

    /**
     * @brief Reset input source data ready flags
     */
    void resetInputFlags();
};