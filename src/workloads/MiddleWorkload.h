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
 */
struct LatencyBreakdownMiddle {
    uint64_t arrival_time_us;
    uint64_t collection_end_us;
    uint64_t simulation_end_us;
    uint64_t buffer_init_end_us;
    uint64_t payload_fill_end_us;
    uint64_t send_end_us;
    uint64_t completion_time_us;

    double collection_time_us;
    double simulation_time_us;
    double buffer_init_time_us;
    double payload_fill_time_us;
    double send_time_us;
    double logging_time_us;
    double total_time_us;
};

class MiddleWorkload : public IWorkload {
private:
    TaskConfig config_;
    std::shared_ptr<ICommunicator> communicator_;
    std::shared_ptr<ILogger> logger_;
    std::shared_ptr<IScheduler> scheduler_;
    uint64_t task_sequence_;
    struct timespec first_task_start_;
    bool first_task_recorded_;
    std::atomic<bool> should_stop_;
    uint64_t iteration_count_;
    std::unique_ptr<TaskDataBuffer> output_buffer_;

    // Debugging: latency breakdown
    bool enable_latency_debug_;
    LatencyBreakdownMiddle latency_breakdown_;

public:
    MiddleWorkload();
    virtual ~MiddleWorkload() = default;

    bool initialize(const TaskConfig& config) override;
    void execute() override;
    TaskType getType() const override { return TaskType::MIDDLE; }
    std::string getName() const override { return config_.name; }
    std::vector<int> getChainIds() const override { return config_.chain_ids; }
    bool isReady() const override { return true; }
    void shutdown() override;

    void run(uint64_t max_iterations = 0);
    void stop();

    void setCommunicator(std::shared_ptr<ICommunicator> communicator);
    void setLogger(std::shared_ptr<ILogger> logger);

private:
    // Collects accumulated chains into output buffer, returns count (optimized for performance)
    uint32_t collectAccumulatedChains(AccumulatedChain*& out_chains);
    void executeSimulationPhases();
    uint64_t calculateArrivalTime();
    bool sendOutputData();
    void logIndividualExecution(uint64_t arrival_time_us, const struct timespec& completion_time);
    void logMiddleExecution(uint64_t arrival_time_us, const struct timespec& completion_time);
    void fillOutputPayload();

    uint64_t getCurrentTimeMicroseconds();
    void printLatencyBreakdown();
};
