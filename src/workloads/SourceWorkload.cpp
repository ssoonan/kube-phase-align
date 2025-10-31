#include "workloads/SourceWorkload.h"
#include "core/Utils.h"
#include <cstring>
#include <iostream>
#include <ctime>

SourceWorkload::SourceWorkload()
    : task_sequence_(0),
      first_task_recorded_(false) {
    std::memset(&first_task_start_, 0, sizeof(first_task_start_));
}

bool SourceWorkload::initialize(const TaskConfig& config) {
    config_ = config;

    // Validate SOURCE task configuration
    if (!config_.isSource()) {
        std::cerr << "[SourceWorkload] Task type must be SOURCE" << std::endl;
        return false;
    }

    if (config_.communication.output_size == 0) {
        std::cerr << "[SourceWorkload] Output size must be > 0" << std::endl;
        return false;
    }

    if (config_.chain_ids.empty()) {
        std::cerr << "[SourceWorkload] Chain IDs must be specified" << std::endl;
        return false;
    }

    // Allocate output buffer
    output_buffer_ = std::make_unique<TaskDataBuffer>(config_.communication.output_size);

    std::cout << "[SourceWorkload] Initialized: " << config_.name
              << " (period=" << config_.period_ms << "ms, "
              << "output=" << config_.communication.output_size << " bytes, "
              << "chain=" << config_.chain_ids[0] << ")" << std::endl;

    return true;
}

void SourceWorkload::execute() {
    // 1. Calculate deterministic arrival time
    uint64_t arrival_time_us = calculateArrivalTime();

    std::cout << "[" << config_.name << "] Task " << (task_sequence_ + 1)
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
        std::cerr << "[SourceWorkload] Failed to initialize output buffer" << std::endl;
        return;
    }

    // 4. Fill payload with dummy data
    fillOutputPayload();

    // 5. Send data via communicator
    if (communicator_) {
        bool sent = communicator_->send("", output_buffer_->data(), output_buffer_->size());
        if (!sent) {
            std::cerr << "[SourceWorkload] Failed to send data" << std::endl;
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
    std::cout << "[SourceWorkload] Shutting down: " << config_.name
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
    HardwareSpec hw_spec = Utils::loadHardwareSpec(config_.arch);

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
    struct timespec current_time;
    clock_gettime(CLOCK_MONOTONIC, &current_time);

    // Record first task start time
    if (!first_task_recorded_) {
        first_task_start_ = current_time;
        first_task_recorded_ = true;
    }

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

    std::cout << "[" << config_.name << "] Individual - "
              << "Chain:" << config_.chain_ids[0] << ", "
              << "ID:" << task_sequence_ << ", "
              << "RT:" << response_time_us << "us" << std::endl;

    // TODO: Use async logger if available
    if (logger_) {
        // logger_->logIndividual(...);
    }
}

void SourceWorkload::fillOutputPayload() {
    // Get payload pointer (after TaskHeader + AccumulatedChain)
    void* payload = output_buffer_->getPayload();
    size_t payload_size = output_buffer_->getPayloadSize();

    // Fill with pattern data (for testing/debugging)
    // In real implementation, this would be actual sensor/processing data
    uint8_t* data = static_cast<uint8_t*>(payload);
    for (size_t i = 0; i < payload_size; i++) {
        data[i] = static_cast<uint8_t>((i + task_sequence_) % 256);
    }
}
