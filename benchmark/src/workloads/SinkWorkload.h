#pragma once

#include "interfaces/IWorkload.h"
#include "interfaces/ICommunicator.h"
#include "interfaces/ILogger.h"
#include "core/TaskConfig.h"
#include "core/TaskHeader.h"
#include <memory>
#include <vector>

class SinkWorkload : public IWorkload {
private:
    TaskConfig config_;
    std::shared_ptr<ICommunicator> communicator_;
    std::shared_ptr<ILogger> logger_;
    uint64_t task_sequence_;

public:
    SinkWorkload();
    virtual ~SinkWorkload() = default;

    bool initialize(const TaskConfig& config) override;
    void execute(uint64_t arrival_time_us) override;
    TaskType getType() const override { return TaskType::SINK; }
    std::string getName() const override { return config_.name; }
    std::vector<int> getChainIds() const override { return config_.chain_ids; }
    bool isReady() const override { return true; }
    void shutdown() override;

    void setCommunicator(std::shared_ptr<ICommunicator> communicator);
    void setLogger(std::shared_ptr<ILogger> logger);

private:
    // Collects accumulated chains, returns count (optimized for performance)
    uint32_t collectAccumulatedChains(AccumulatedChain*& out_chains);
    void executeSimulationPhases();
    void logIndividualExecution(uint64_t arrival_time_us, const struct timespec& completion_time);
    void logE2ELatencies(uint32_t num_chains, const AccumulatedChain* chains, const struct timespec& completion_time);

    uint64_t getCurrentTimeMicroseconds();
    void printLatencyBreakdown();
};
