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
      first_task_recorded_(false),
      should_stop_(false),
      iteration_count_(0),
      enable_latency_debug_(false) {
    std::memset(&first_task_start_, 0, sizeof(first_task_start_));
    std::memset(&latency_breakdown_, 0, sizeof(latency_breakdown_));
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

    // Check for latency debugging flag
    const char* debug_env = std::getenv("ENABLE_LATENCY_DEBUG");
    enable_latency_debug_ = (debug_env != nullptr && std::string(debug_env) == "1");

    DEBUG_LOG_COUT << "[SourceWorkload] Initialized: " << config_.name
              << " (period=" << config_.period_ms << "ms, "
              << "output=" << config_.communication.output_size << " bytes, "
              << "chain=" << config_.chain_ids[0] << ")"
              << (enable_latency_debug_ ? " [LATENCY_DEBUG ENABLED]" : "") << std::endl;

    return true;
}

void SourceWorkload::execute() {
    if (!enable_latency_debug_) {
        // Original fast path without timing overhead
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
    } else {
        // Debug path with latency breakdown
        latency_breakdown_.arrival_time_us = getCurrentTimeMicroseconds();

        DEBUG_LOG_COUT << "[" << config_.name << "] Task " << (task_sequence_ + 1)
                  << " started at " << (latency_breakdown_.arrival_time_us / 1000.0) << " ms" << std::endl;

        // 1. Execute simulation phases
        executeSimulationPhases();
        latency_breakdown_.simulation_end_us = getCurrentTimeMicroseconds();

        // 2. Create output buffer with TaskHeader + AccumulatedChain
        uint32_t task_id = Utils::calculateTaskId(config_.name);
        bool success = output_buffer_->initializeSource(
            task_id,
            config_.communication.output_size,
            task_sequence_,
            latency_breakdown_.arrival_time_us,
            config_.chain_ids[0]  // SOURCE always has 1 chain
        );

        if (!success) {
            DEBUG_LOG_CERR << "[SourceWorkload] Failed to initialize output buffer" << std::endl;
            return;
        }
        latency_breakdown_.buffer_init_end_us = getCurrentTimeMicroseconds();

        // 3. Fill payload with dummy data
        fillOutputPayload();
        latency_breakdown_.payload_fill_end_us = getCurrentTimeMicroseconds();

        // 4. Send data via communicator
        if (communicator_) {
            bool sent = communicator_->send("", output_buffer_->data(), output_buffer_->size());
            if (!sent) {
                DEBUG_LOG_CERR << "[SourceWorkload] Failed to send data" << std::endl;
            }
        }
        latency_breakdown_.send_end_us = getCurrentTimeMicroseconds();

        // 5. Log completion
        struct timespec completion_time;
        clock_gettime(CLOCK_MONOTONIC, &completion_time);
        latency_breakdown_.completion_time_us = getCurrentTimeMicroseconds();

        logIndividualExecution(latency_breakdown_.arrival_time_us, completion_time);

        // 6. Print latency breakdown
        printLatencyBreakdown();

        // 7. Increment sequence
        task_sequence_++;
    }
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

uint64_t SourceWorkload::getCurrentTimeMicroseconds() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
}

void SourceWorkload::printLatencyBreakdown() {
    // Calculate individual phase times
    latency_breakdown_.simulation_time_us =
        (double)(latency_breakdown_.simulation_end_us - latency_breakdown_.arrival_time_us);

    latency_breakdown_.buffer_init_time_us =
        (double)(latency_breakdown_.buffer_init_end_us - latency_breakdown_.simulation_end_us);

    latency_breakdown_.payload_fill_time_us =
        (double)(latency_breakdown_.payload_fill_end_us - latency_breakdown_.buffer_init_end_us);

    latency_breakdown_.send_time_us =
        (double)(latency_breakdown_.send_end_us - latency_breakdown_.payload_fill_end_us);

    latency_breakdown_.logging_time_us =
        (double)(latency_breakdown_.completion_time_us - latency_breakdown_.send_end_us);

    latency_breakdown_.total_time_us =
        (double)(latency_breakdown_.completion_time_us - latency_breakdown_.arrival_time_us);

    // Print breakdown
    DEBUG_LOG_COUT << "\n╔════════════════════════════════════════════════════════════╗\n"
              << "║  LATENCY BREAKDOWN for " << config_.name << " (Task #" << task_sequence_ << ")\n"
              << "╠════════════════════════════════════════════════════════════╣\n"
              << "║  Phase                          Time (μs)      % of Total\n"
              << "║────────────────────────────────────────────────────────────\n";

    // Print each phase
    printf("║  1. Simulation Phases           %10.2f μs      %6.2f%%\n",
           latency_breakdown_.simulation_time_us,
           (latency_breakdown_.simulation_time_us / latency_breakdown_.total_time_us) * 100.0);

    printf("║  2. Buffer Initialization       %10.2f μs      %6.2f%%\n",
           latency_breakdown_.buffer_init_time_us,
           (latency_breakdown_.buffer_init_time_us / latency_breakdown_.total_time_us) * 100.0);

    printf("║  3. Payload Filling             %10.2f μs      %6.2f%%\n",
           latency_breakdown_.payload_fill_time_us,
           (latency_breakdown_.payload_fill_time_us / latency_breakdown_.total_time_us) * 100.0);

    printf("║  4. Send (Communicator)         %10.2f μs      %6.2f%%\n",
           latency_breakdown_.send_time_us,
           (latency_breakdown_.send_time_us / latency_breakdown_.total_time_us) * 100.0);

    printf("║  5. Logging                     %10.2f μs      %6.2f%%\n",
           latency_breakdown_.logging_time_us,
           (latency_breakdown_.logging_time_us / latency_breakdown_.total_time_us) * 100.0);

    printf("║────────────────────────────────────────────────────────────\n");
    printf("║  TOTAL                          %10.2f μs     100.00%%\n",
           latency_breakdown_.total_time_us);

    DEBUG_LOG_COUT << "╚════════════════════════════════════════════════════════════╝\n" << std::endl;
}

void SourceWorkload::run(uint64_t max_iterations) {
    // Create and initialize scheduler
    scheduler_ = std::make_shared<FIFOScheduler>();

    SchedulingConfig sched_config;
    sched_config.period_ms = config_.period_ms;
    sched_config.priority = 99;
    sched_config.offset_for_phase_ms = config_.offset_for_phase_ms;
    sched_config.hyper_period_ms = config_.hyper_period_ms;
    sched_config.sched_type = config_.sched_type;

    if (!scheduler_->initialize(sched_config)) {
        DEBUG_LOG_CERR << "[" << config_.name << "] Failed to initialize scheduler" << std::endl;
        return;
    }

    DEBUG_LOG_COUT << "[" << config_.name << "] Starting periodic execution loop..." << std::endl;

    iteration_count_ = 0;
    should_stop_ = false;

    while (!should_stop_) {
        // Wait for next period
        if (!scheduler_->waitNextCycle()) {
            DEBUG_LOG_CERR << "[" << config_.name << "] Scheduler wait failed" << std::endl;
            break;
        }

        // Execute one iteration
        execute();

        iteration_count_++;

        // Check max iterations
        if (max_iterations > 0 && iteration_count_ >= max_iterations) {
            DEBUG_LOG_COUT << "[" << config_.name << "] Reached max iterations (" 
                      << max_iterations << ")" << std::endl;
            break;
        }
    }

    DEBUG_LOG_COUT << "[" << config_.name << "] Stopped after " 
              << iteration_count_ << " iterations" << std::endl;
}

void SourceWorkload::stop() {
    should_stop_ = true;
}
