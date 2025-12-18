#include "workloads/SourceWorkload.h"
#include "schedulers/FIFOScheduler.h"
#include "core/Utils.h"
#include "core/DebugLog.h"
#include <cstring>
#include <iostream>
#include <ctime>
#include <cstdlib>
#include <cstdio>
#include <string>

SourceWorkload::SourceWorkload()
    : task_sequence_(0),
      first_task_recorded_(false) {
    std::memset(&first_task_start_, 0, sizeof(first_task_start_));
}

bool SourceWorkload::initialize(const TaskConfig& config) {
    config_ = config;

    // Validate SOURCE task configuration
    if (!config_.isSource()) {
        DEBUG_LOG_CERR << "[SourceWorkload] Task type must be SOURCE" << std::endl;
        return false;
    }

    if (config_.communication.output_size == 0) {
        DEBUG_LOG_CERR << "[SourceWorkload] Output size must be > 0" << std::endl;
        return false;
    }

    if (config_.chain_ids.empty()) {
        DEBUG_LOG_CERR << "[SourceWorkload] Chain IDs must be specified" << std::endl;
        return false;
    }

    // Allocate output buffer
    output_buffer_ = std::make_unique<TaskDataBuffer>(config_.communication.output_size);

    DEBUG_LOG_COUT << "[SourceWorkload] Initialized: " << config_.name
              << " (period=" << config_.period_ms << "ms, "
              << "output=" << config_.communication.output_size << " bytes, "
              << "chain=" << config_.chain_ids[0] << ")" << std::endl;

    return true;
}

void SourceWorkload::recordArrivalTime() {
    // Record first task start time immediately (before any deferred init)
    if (!first_task_recorded_) {
        clock_gettime(CLOCK_MONOTONIC, &first_task_start_);
        first_task_recorded_ = true;
        DEBUG_LOG_COUT << "[" << config_.name << "] First arrival time recorded: "
                  << (Utils::timespecToMicroseconds(first_task_start_) / 1000.0) << " ms" << std::endl;
    }
}

void SourceWorkload::execute() {
    // 1. Calculate deterministic arrival time
    uint64_t arrival_time_us = calculateArrivalTime();

    DEBUG_LOG_COUT << "[" << config_.name << "] Task " << (task_sequence_ + 1)
              << " started at " << (arrival_time_us / 1000.0) << " ms" << std::endl;

    // 2. Execute simulation phases
    executeSimulationPhases();

    // 3. Create output buffer with TaskHeader + AccumulatedChain
    uint32_t task_id = Utils::calculateTaskId(config_.name);
    bool success = output_buffer_->initializeSource(
        task_id,
        config_.communication.output_size,
        task_sequence_,
        arrival_time_us,
        config_.chain_ids[0]  // SOURCE always has 1 chain
    );

    if (!success) {
        DEBUG_LOG_CERR << "[SourceWorkload] Failed to initialize output buffer" << std::endl;
        return;
    }

    // 4. Fill payload with dummy data
    fillOutputPayload();

    // 5. Send data via communicator
    if (communicator_) {
        bool sent = communicator_->send("", output_buffer_->data(), output_buffer_->size());
        if (!sent) {
            DEBUG_LOG_CERR << "[SourceWorkload] Failed to send data" << std::endl;
        }
    }

    // 6. Log completion
    struct timespec completion_time;
    clock_gettime(CLOCK_MONOTONIC, &completion_time);
    logIndividualExecution(arrival_time_us, completion_time);

    // 7. Increment sequence
    task_sequence_++;
}

void SourceWorkload::shutdown() {
    DEBUG_LOG_COUT << "[SourceWorkload] Shutting down: " << config_.name
              << " (executed " << task_sequence_ << " iterations)" << std::endl;

    if (communicator_) {
        communicator_->shutdown();
    }

    output_buffer_.reset();
}

void SourceWorkload::setCommunicator(std::shared_ptr<ICommunicator> communicator) {
    communicator_ = communicator;
}

void SourceWorkload::setLogger(std::shared_ptr<ILogger> logger) {
    logger_ = logger;
}

// Private methods

void SourceWorkload::executeSimulationPhases() {
    // Get hardware spec from environment (arch is already loaded in config)
    HardwareSpec hw_spec = Utils::getOrLoadHardwareSpec(config_.arch);  // ✅ Cached version

    for (const auto& phase : config_.runtime.execution_phases) {
        // Get ticks for current architecture
        uint64_t ticks = phase.getTicksForArch(config_.arch);
        if (ticks == 0) {
            // No ticks configured for this arch, skip
            continue;
        }

        if (phase.type == "CPU") {
            // CPU busy loop simulation
            Utils::delay_cycles(ticks);
        } else if (phase.type == "GPU") {
            // GPU sleep simulation
            Utils::delay_gpu(ticks, hw_spec.gpu_frequency_hz);
        }
    }
}

uint64_t SourceWorkload::calculateArrivalTime() {
    // first_task_start_ should already be set by recordArrivalTime() in first job
    // For subsequent jobs, just calculate based on the recorded base time

    // Calculate deterministic arrival time: base + (id - 1) * period
    return Utils::calculateDeterministicArrivalTime(
        Utils::timespecToMicroseconds(first_task_start_),
        task_sequence_ + 1,  // task_id starts from 1
        config_.period_ms
    );
}

void SourceWorkload::logIndividualExecution(uint64_t arrival_time_us,
                                            const struct timespec& completion_time) {
    uint64_t completion_time_us = Utils::timespecToMicroseconds(completion_time);
    double response_time_us = completion_time_us - arrival_time_us;

    DEBUG_LOG_COUT << "[" << config_.name << "] Individual - "
              << "Chain:" << config_.chain_ids[0] << ", "
              << "ID:" << task_sequence_ << ", "
              << "RT:" << response_time_us << "us" << std::endl;

    // Log via async logger
    if (logger_) {
        TaskData data;
        data.task_name = config_.name;
        data.chain_id = config_.chain_ids[0];
        data.task_id = task_sequence_;
        data.arrival_time_us = arrival_time_us;
        data.completion_time_us = completion_time_us;
        data.response_time_us = response_time_us;
        logger_->logIndividual(data);
    }
}

void SourceWorkload::fillOutputPayload() {
    // Get payload pointer (after TaskHeader + AccumulatedChain)
    void* payload = output_buffer_->getPayload();
    size_t payload_size = output_buffer_->getPayloadSize();

    // Fill with pattern data using optimized memset (matching C implementation)
    // This is much faster than byte-by-byte loop for large buffers
    std::memset(payload, 0xAA, payload_size);
}
