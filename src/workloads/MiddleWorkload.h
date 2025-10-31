#pragma once

#include "interfaces/IWorkload.h"
#include "interfaces/ICommunicator.h"
#include "interfaces/ILogger.h"
#include "core/TaskConfig.h"
#include "core/TaskHeader.h"
#include <memory>
#include <vector>

/**
 * @brief Middle workload implementation for INPUT-OUTPUT tasks
 *
 * Handles tasks that receive input, process it, and send output (localization, ekf).
 * Implements the pattern: receive -> parse TaskHeader -> simulate work -> forward data.
 */
class MiddleWorkload : public IWorkload {
private:
    // Configuration
    TaskConfig config_;
    std::shared_ptr<ICommunicator> communicator_;
    std::shared_ptr<ILogger> logger_;

    // Runtime state
    uint64_t task_sequence_;
    bool data_ready_;

    // Data buffers
    std::unique_ptr<TaskDataBuffer> input_buffer_;
    std::unique_ptr<TaskDataBuffer> output_buffer_;

    // Input tracking
    struct InputData {
        std::string source;
        bool has_data;
        TaskDataBuffer buffer;
        struct timespec last_receive_time;
    };
    std::vector<InputData> input_sources_;

public:
    MiddleWorkload();
    virtual ~MiddleWorkload() = default;

    // IWorkload interface implementation
    bool initialize(const TaskConfig& config) override;
    void execute() override;
    TaskType getType() const override { return TaskType::MIDDLE; }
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
     * @brief Check for and receive input data
     * @return true if new data received
     */
    bool receiveInputData();

    /**
     * @brief Process received input data
     *
     * Parses TaskHeader and CumulativeChainData, updates chain information,
     * and prepares for execution simulation.
     */
    void processInputData();

    /**
     * @brief Execute simulation phases
     *
     * Runs through all configured execution phases using delay_cycles.
     */
    void executeSimulationPhases();

    /**
     * @brief Create updated TaskHeader for output
     * @param input_header Original TaskHeader from input
     * @return Updated TaskHeader for output
     */
    TaskHeader createUpdatedTaskHeader(const TaskHeader& input_header);

    /**
     * @brief Update cumulative chain data
     * @param input_cumulative Input cumulative data
     * @param completion_time Task completion time
     * @return Updated cumulative chain data
     */
    std::unique_ptr<CumulativeChainData> updateCumulativeData(
        const CumulativeChainData* input_cumulative,
        const struct timespec& completion_time);

    /**
     * @brief Send output data to all configured targets
     * @return true if all sends successful
     */
    bool sendOutputData();

    /**
     * @brief Log individual task execution
     * @param input_header Input TaskHeader
     * @param completion_time Completion timespec
     */
    void logIndividualExecution(const TaskHeader& input_header,
                               const struct timespec& completion_time);

    /**
     * @brief Log middle task partial response time
     * @param input_header Input TaskHeader
     * @param completion_time Completion timespec
     */
    void logMiddleExecution(const TaskHeader& input_header,
                           const struct timespec& completion_time);

    /**
     * @brief Copy and transform payload data
     * @param input_payload Input payload data
     * @param input_size Input payload size
     */
    void transformPayloadData(const void* input_payload, size_t input_size);

    /**
     * @brief Initialize input sources from configuration
     */
    void initializeInputSources();

    /**
     * @brief Check if all required inputs are ready
     * @return true if ready to execute
     */
    bool checkInputsReady();
};