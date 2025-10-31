#pragma once

#include "interfaces/IScheduler.h"
#include "core/TaskConfig.h"

class MockScheduler : public IScheduler {
private:
    SchedulingConfig config_;
    bool initialized_;
    uint64_t current_cycle_;
    uint64_t deadline_ns_;
    int priority_;
    int core_;

public:
    MockScheduler();
    virtual ~MockScheduler() = default;

    // IScheduler interface implementation
    bool initialize(const SchedulingConfig& config) override;
    bool waitNextCycle(double offset_ms = 0.0) override;
    void setDeadline(uint64_t deadline_ns) override;
    void setPriority(int priority) override;
    void setCoreAffinity(int core) override;
    bool isRealtimeCapable() const override;
    uint64_t getCurrentCycle() const override;

    // Test helper methods
    const SchedulingConfig& getConfig() const { return config_; }
    bool isInitialized() const { return initialized_; }
    uint64_t getDeadline() const { return deadline_ns_; }
    int getPriority() const { return priority_; }
    int getCore() const { return core_; }
};