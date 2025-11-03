#include "workloads/MiddleWorkload.h"
#include "schedulers/FIFOScheduler.h"
#include "core/Utils.h"
#include "core/DebugLog.h"
#include <cstring>
#include <iostream>
#include <ctime>
#include <cstdlib>
#include <cstdio>
#include <string>

MiddleWorkload::MiddleWorkload()
    : task_sequence_(0), first_task_recorded_(false),
      should_stop_(false), iteration_count_(0),
      enable_latency_debug_(false) {
    std::memset(&first_task_start_, 0, sizeof(first_task_start_));
    std::memset(&latency_breakdown_, 0, sizeof(latency_breakdown_));
}

bool MiddleWorkload::initialize(const TaskConfig& config) {
    config_ = config;
    if (!config_.isMiddle()) {
        DEBUG_LOG_CERR << "[MiddleWorkload] Task type must be MIDDLE" << std::endl;
        return false;
    }
    if (config_.communication.output_size == 0 || config_.communication.inputs.empty()) {
        DEBUG_LOG_CERR << "[MiddleWorkload] Invalid config" << std::endl;
        return false;
    }
    output_buffer_ = std::make_unique<TaskDataBuffer>(config_.communication.output_size);

    // Check for latency debugging flag
    const char* debug_env = std::getenv("ENABLE_LATENCY_DEBUG");
    enable_latency_debug_ = (debug_env != nullptr && std::string(debug_env) == "1");

    DEBUG_LOG_COUT << "[MiddleWorkload] Initialized: " << config_.name
              << (enable_latency_debug_ ? " [LATENCY_DEBUG ENABLED]" : "") << std::endl;
    return true;
}

void MiddleWorkload::execute() {
    if (!enable_latency_debug_) {
        // Fast path without debugging
        uint64_t arrival_time_us = calculateArrivalTime();
        DEBUG_LOG_COUT << "[" << config_.name << "] Task " << (task_sequence_ + 1) << " started" << std::endl;

        // ✅ Optimized: No vector allocation, direct pointer + count
        AccumulatedChain* all_chains = nullptr;
        uint32_t num_chains = collectAccumulatedChains(all_chains);
        DEBUG_LOG_COUT << "[" << config_.name << "] Collected " << num_chains << " chains" << std::endl;

        executeSimulationPhases();

        uint32_t task_id = Utils::calculateTaskId(config_.name);
        // output_buffer_->resize(config_.communication.output_size);  // ✅ Removed: buffer already sized

        TaskHeader* header = output_buffer_->getHeader();
        header->current_task_id = task_id;
        header->payload_size = config_.communication.output_size;
        header->sequence_number = task_sequence_;
        header->timestamp = arrival_time_us;
        header->num_chains = num_chains;

        // ✅ No need to copy chains again - already in buffer from collectAccumulatedChains()

        fillOutputPayload();

        if (communicator_) {
            communicator_->send("", output_buffer_->data(), output_buffer_->size());
        }

        struct timespec completion_time;
        clock_gettime(CLOCK_MONOTONIC, &completion_time);
        logIndividualExecution(arrival_time_us, completion_time);
        logMiddleExecution(arrival_time_us, completion_time);

        task_sequence_++;
    } else {
        // Debug path with latency breakdown
        latency_breakdown_.arrival_time_us = getCurrentTimeMicroseconds();
        DEBUG_LOG_COUT << "[" << config_.name << "] Task " << (task_sequence_ + 1) << " started" << std::endl;

        // ✅ Optimized: No vector allocation, direct pointer + count
        AccumulatedChain* all_chains = nullptr;
        uint32_t num_chains = collectAccumulatedChains(all_chains);
        DEBUG_LOG_COUT << "[" << config_.name << "] Collected " << num_chains << " chains" << std::endl;
        latency_breakdown_.collection_end_us = getCurrentTimeMicroseconds();

        executeSimulationPhases();
        latency_breakdown_.simulation_end_us = getCurrentTimeMicroseconds();

        uint32_t task_id = Utils::calculateTaskId(config_.name);
        // output_buffer_->resize(config_.communication.output_size);  // ✅ Removed: buffer already sized

        TaskHeader* header = output_buffer_->getHeader();
        header->current_task_id = task_id;
        header->payload_size = config_.communication.output_size;
        header->sequence_number = task_sequence_;
        header->timestamp = latency_breakdown_.arrival_time_us;
        header->num_chains = num_chains;

        // ✅ No need to copy chains again - already in buffer from collectAccumulatedChains()
        latency_breakdown_.buffer_init_end_us = getCurrentTimeMicroseconds();

        fillOutputPayload();
        latency_breakdown_.payload_fill_end_us = getCurrentTimeMicroseconds();

        if (communicator_) {
            communicator_->send("", output_buffer_->data(), output_buffer_->size());
        }
        latency_breakdown_.send_end_us = getCurrentTimeMicroseconds();

        struct timespec completion_time;
        clock_gettime(CLOCK_MONOTONIC, &completion_time);
        latency_breakdown_.completion_time_us = getCurrentTimeMicroseconds();

        logIndividualExecution(latency_breakdown_.arrival_time_us, completion_time);
        logMiddleExecution(latency_breakdown_.arrival_time_us, completion_time);

        printLatencyBreakdown();

        task_sequence_++;
    }
}

void MiddleWorkload::shutdown() {
    DEBUG_LOG_COUT << "[MiddleWorkload] Shutdown: " << config_.name << std::endl;
    if (communicator_) communicator_->shutdown();
    output_buffer_.reset();
}

void MiddleWorkload::setCommunicator(std::shared_ptr<ICommunicator> communicator) {
    communicator_ = communicator;
}

void MiddleWorkload::setLogger(std::shared_ptr<ILogger> logger) {
    logger_ = logger;
}

// ✅ Optimized: No vector allocation, direct pointer + count return
uint32_t MiddleWorkload::collectAccumulatedChains(AccumulatedChain*& out_chains) {
    if (!communicator_) {
        out_chains = nullptr;
        return 0;
    }

    uint32_t total_chains = 0;
    AccumulatedChain* output_chains = output_buffer_->getChains();

    for (size_t i = 0; i < config_.communication.inputs.size(); i++) {
        const uint8_t* input_data = communicator_->getInputData(i);
        if (!input_data) continue;

        const TaskHeader* input_header = reinterpret_cast<const TaskHeader*>(input_data);
        const AccumulatedChain* input_chains = reinterpret_cast<const AccumulatedChain*>(
            input_data + sizeof(TaskHeader));

        // Copy chains directly into output buffer
        for (uint32_t j = 0; j < input_header->num_chains; j++) {
            output_chains[total_chains++] = input_chains[j];
        }
    }

    out_chains = output_chains;
    return total_chains;
}

void MiddleWorkload::executeSimulationPhases() {
    HardwareSpec hw_spec = Utils::getOrLoadHardwareSpec(config_.arch);  // ✅ Cached version
    for (const auto& phase : config_.runtime.execution_phases) {
        uint64_t ticks = phase.getTicksForArch(config_.arch);
        if (ticks == 0) continue;
        if (phase.type == "CPU") {
            Utils::delay_cycles(ticks);
        } else if (phase.type == "GPU") {
            Utils::delay_gpu(ticks, hw_spec.gpu_frequency_hz);
        }
    }
}

uint64_t MiddleWorkload::calculateArrivalTime() {
    struct timespec current_time;
    clock_gettime(CLOCK_MONOTONIC, &current_time);
    if (!first_task_recorded_) {
        first_task_start_ = current_time;
        first_task_recorded_ = true;
    }
    return Utils::calculateDeterministicArrivalTime(
        Utils::timespecToMicroseconds(first_task_start_),
        task_sequence_ + 1,
        config_.period_ms);
}

bool MiddleWorkload::sendOutputData() {
    return communicator_ && communicator_->send("", output_buffer_->data(), output_buffer_->size());
}

void MiddleWorkload::logIndividualExecution(uint64_t arrival_time_us, const struct timespec& completion_time) {
    uint64_t completion_us = Utils::timespecToMicroseconds(completion_time);
    double response_time_us = static_cast<double>(completion_us) - static_cast<double>(arrival_time_us);
    DEBUG_LOG_COUT << "[" << config_.name << "] Individual - ID:" << task_sequence_ << ", RT:" << response_time_us << "us" << std::endl;

    // Log via async logger
    if (logger_) {
        TaskData data;
        data.task_name = config_.name;
        data.chain_id = 0;
        data.task_id = task_sequence_;
        data.arrival_time_us = arrival_time_us;
        data.completion_time_us = completion_us;
        data.response_time_us = response_time_us;
        logger_->logIndividual(data);
    }
}

void MiddleWorkload::logMiddleExecution(uint64_t arrival_time_us, const struct timespec& completion_time) {
    uint64_t completion_us = Utils::timespecToMicroseconds(completion_time);
    double partial_rt = static_cast<double>(completion_us) - static_cast<double>(arrival_time_us);
    DEBUG_LOG_COUT << "[" << config_.name << "] Middle - Partial RT:" << partial_rt << "us" << std::endl;

    // Log via async logger (middle task partial response time)
    if (logger_) {
        MiddleTaskData data;
        data.task_name = config_.name;
        data.chain_id = 0;
        data.prev_task_id = 0;  // Would be extracted from collected chains in full implementation
        data.prev_arrival_time_us = arrival_time_us;
        data.partial_response_time_us = partial_rt;
        logger_->logMiddle(data);
    }
}

void MiddleWorkload::fillOutputPayload() {
    void* payload = output_buffer_->getPayload();
    size_t payload_size = output_buffer_->getPayloadSize();
    std::memset(payload, 0xAB, payload_size);
}

uint64_t MiddleWorkload::getCurrentTimeMicroseconds() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
}

void MiddleWorkload::printLatencyBreakdown() {
    latency_breakdown_.collection_time_us =
        (double)(latency_breakdown_.collection_end_us - latency_breakdown_.arrival_time_us);
    latency_breakdown_.simulation_time_us =
        (double)(latency_breakdown_.simulation_end_us - latency_breakdown_.collection_end_us);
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

    DEBUG_LOG_COUT << "\n╔════════════════════════════════════════════════════════════╗\n"
              << "║  LATENCY BREAKDOWN for " << config_.name << " (Task #" << task_sequence_ << ")\n"
              << "╠════════════════════════════════════════════════════════════╣\n"
              << "║  Phase                          Time (μs)      % of Total\n"
              << "║────────────────────────────────────────────────────────────\n";

    printf("║  1. Data Collection             %10.2f μs      %6.2f%%\n",
           latency_breakdown_.collection_time_us,
           (latency_breakdown_.collection_time_us / latency_breakdown_.total_time_us) * 100.0);

    printf("║  2. Simulation Phases           %10.2f μs      %6.2f%%\n",
           latency_breakdown_.simulation_time_us,
           (latency_breakdown_.simulation_time_us / latency_breakdown_.total_time_us) * 100.0);

    printf("║  3. Buffer Initialization       %10.2f μs      %6.2f%%\n",
           latency_breakdown_.buffer_init_time_us,
           (latency_breakdown_.buffer_init_time_us / latency_breakdown_.total_time_us) * 100.0);

    printf("║  4. Payload Filling             %10.2f μs      %6.2f%%\n",
           latency_breakdown_.payload_fill_time_us,
           (latency_breakdown_.payload_fill_time_us / latency_breakdown_.total_time_us) * 100.0);

    printf("║  5. Send (Communicator)         %10.2f μs      %6.2f%%\n",
           latency_breakdown_.send_time_us,
           (latency_breakdown_.send_time_us / latency_breakdown_.total_time_us) * 100.0);

    printf("║  6. Logging                     %10.2f μs      %6.2f%%\n",
           latency_breakdown_.logging_time_us,
           (latency_breakdown_.logging_time_us / latency_breakdown_.total_time_us) * 100.0);

    printf("║────────────────────────────────────────────────────────────\n");
    printf("║  TOTAL                          %10.2f μs     100.00%%\n",
           latency_breakdown_.total_time_us);

    DEBUG_LOG_COUT << "╚════════════════════════════════════════════════════════════╝\n" << std::endl;
}

void MiddleWorkload::run(uint64_t max_iterations) {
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
        if (!scheduler_->waitNextCycle()) {
            DEBUG_LOG_CERR << "[" << config_.name << "] Scheduler wait failed" << std::endl;
            break;
        }

        execute();
        iteration_count_++;

        if (max_iterations > 0 && iteration_count_ >= max_iterations) {
            DEBUG_LOG_COUT << "[" << config_.name << "] Reached max iterations (" 
                      << max_iterations << ")" << std::endl;
            break;
        }
    }

    DEBUG_LOG_COUT << "[" << config_.name << "] Stopped after " 
              << iteration_count_ << " iterations" << std::endl;
}

void MiddleWorkload::stop() {
    should_stop_ = true;
}
