#pragma once

#include "interfaces/IWorkload.h"
#include "interfaces/ICommunicator.h"
#include "interfaces/ILogger.h"
#include "interfaces/IScheduler.h"
#include "core/TaskConfig.h"
#include "core/TaskHeader.h"
#include <memory>
#include <vector>
#include <atomic>

/**
 * @brief Latency breakdown structure for debugging
 *
 * Tracks the time spent in each stage of task execution
 */
struct LatencyBreakdown {
    uint64_t arrival_time_us;           // Task arrival time
    uint64_t simulation_end_us;         // After simulation phases
    uint64_t buffer_init_end_us;        // After buffer initialization
    uint64_t payload_fill_end_us;       // After payload filling
    uint64_t send_end_us;               // After send
    uint64_t completion_time_us;        // After logging

    // Calculations
    double simulation_time_us;
    double buffer_init_time_us;
    double payload_fill_time_us;
    double send_time_us;
    double logging_time_us;
    double total_time_us;
};

/**
 * @brief Source workload implementation for OUTPUT-only tasks
 *
 * Handles tasks that only generate output data (detection, sfm, lane, lidar-grabber).
 * Implements the execution pattern: simulate work -> create TaskHeader -> send data.
 */
class SourceWorkload : public IWorkload {
private:
    // Configuration
    TaskConfig config_;
    std::shared_ptr<ICommunicator> communicator_;
    std::shared_ptr<ILogger> logger_;
    std::shared_ptr<IScheduler> scheduler_;

    // Runtime state
    uint64_t task_sequence_;
    struct timespec first_task_start_;
    bool first_task_recorded_;
    std::atomic<bool> should_stop_;
    uint64_t iteration_count_;

    // Output buffer
    std::unique_ptr<TaskDataBuffer> output_buffer_;

    // Debugging: latency breakdown
    bool enable_latency_debug_;
    LatencyBreakdown latency_breakdown_;

public:
    SourceWorkload();
    virtual ~SourceWorkload() = default;

    // IWorkload interface implementation
    bool initialize(const TaskConfig& config) override;
    void execute() override;  // Single execution (for testing)
    TaskType getType() const override { return TaskType::SOURCE; }
    std::string getName() const override { return config_.name; }
    std::vector<int> getChainIds() const override { return config_.chain_ids; }
    bool isReady() const override { return true; } // Source tasks are always ready
    void shutdown() override;

    /**
     * @brief Run periodic execution loop with scheduler
     * @param max_iterations Maximum iterations (0 = infinite)
     */
    void run(uint64_t max_iterations = 0);

    /**
     * @brief Stop periodic execution
     */
    void stop();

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
     * @brief Execute simulation phases
     *
     * Runs through all configured execution phases (preprocessing, inference, etc.)
     * using delay_cycles for CPU simulation and appropriate delays for GPU simulation.
     */
    void executeSimulationPhases();

    /**
     * @brief Create TaskHeader for current execution
     * @param arrival_time_us Deterministic arrival time in microseconds
     * @return TaskHeader instance
     */
    TaskHeader createTaskHeader(uint64_t arrival_time_us);

    /**
     * @brief Calculate deterministic arrival time
     * @return Arrival time in microseconds
     */
    uint64_t calculateArrivalTime();

    /**
     * @brief Send output data to all configured targets
     * @return true if all sends successful
     */
    bool sendOutputData();

    /**
     * @brief Log individual task execution data
     * @param arrival_time_us Task arrival time
     * @param completion_time Completion timespec
     */
    void logIndividualExecution(uint64_t arrival_time_us, const struct timespec& completion_time);

    /**
     * @brief Fill output buffer with simulation data
     */
    void fillOutputPayload();

    /**
     * @brief Get current time in microseconds
     */
    uint64_t getCurrentTimeMicroseconds();

    /**
     * @brief Print latency breakdown for current iteration
     */
    void printLatencyBreakdown();
};