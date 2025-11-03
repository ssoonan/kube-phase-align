#include "workloads/SinkWorkload.h"
#include "schedulers/FIFOScheduler.h"
#include "core/Utils.h"
#include "core/DebugLog.h"
#include <cstring>
#include <iostream>
#include <ctime>
#include <cstdlib>
#include <cstdio>
#include <string>

SinkWorkload::SinkWorkload()
    : task_sequence_(0), first_task_recorded_(false),
      should_stop_(false), iteration_count_(0),
      enable_latency_debug_(false) {
    std::memset(&first_task_start_, 0, sizeof(first_task_start_));
    std::memset(&latency_breakdown_, 0, sizeof(latency_breakdown_));
}

bool SinkWorkload::initialize(const TaskConfig& config) {
    config_ = config;
    if (!config_.isSink()) {
        DEBUG_LOG_CERR << "[SinkWorkload] Task type must be SINK" << std::endl;
        return false;
    }
    if (config_.communication.inputs.empty()) {
        DEBUG_LOG_CERR << "[SinkWorkload] SINK must have inputs" << std::endl;
        return false;
    }

    // Check for latency debugging flag
    const char* debug_env = std::getenv("ENABLE_LATENCY_DEBUG");
    enable_latency_debug_ = (debug_env != nullptr && std::string(debug_env) == "1");

    DEBUG_LOG_COUT << "[SinkWorkload] Initialized: " << config_.name
              << (enable_latency_debug_ ? " [LATENCY_DEBUG ENABLED]" : "") << std::endl;
    return true;
}

void SinkWorkload::execute() {
    if (!enable_latency_debug_) {
        // Fast path without debugging
        uint64_t arrival_time_us = calculateArrivalTime();
        DEBUG_LOG_COUT << "[" << config_.name << "] Task " << (task_sequence_ + 1) << " started" << std::endl;

        // ✅ Optimized: No vector allocation, direct pointer + count
        AccumulatedChain* all_chains = nullptr;
        uint32_t num_chains = collectAccumulatedChains(all_chains);
        DEBUG_LOG_COUT << "[" << config_.name << "] Collected " << num_chains << " chains" << std::endl;

        executeSimulationPhases();

        struct timespec completion_time;
        clock_gettime(CLOCK_MONOTONIC, &completion_time);
        logIndividualExecution(arrival_time_us, completion_time);
        logE2ELatencies(num_chains, all_chains, completion_time);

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

        struct timespec completion_time;
        clock_gettime(CLOCK_MONOTONIC, &completion_time);
        latency_breakdown_.completion_time_us = getCurrentTimeMicroseconds();

        logIndividualExecution(latency_breakdown_.arrival_time_us, completion_time);
        logE2ELatencies(num_chains, all_chains, completion_time);

        printLatencyBreakdown();

        task_sequence_++;
    }
}

void SinkWorkload::shutdown() {
    DEBUG_LOG_COUT << "[SinkWorkload] Shutdown: " << config_.name << std::endl;
    if (communicator_) communicator_->shutdown();
}

void SinkWorkload::setCommunicator(std::shared_ptr<ICommunicator> communicator) {
    communicator_ = communicator;
}

void SinkWorkload::setLogger(std::shared_ptr<ILogger> logger) {
    logger_ = logger;
}

// ✅ Optimized: No vector allocation, return count + pointer to stack-allocated buffer
uint32_t SinkWorkload::collectAccumulatedChains(AccumulatedChain*& out_chains) {
    if (!communicator_) {
        out_chains = nullptr;
        return 0;
    }

    // Note: Sink doesn't need to store chains like Middle does (no output buffer)
    // We just collect them for E2E logging
    // For simplicity, store in a temporary static buffer (bounded by max inputs)
    static AccumulatedChain temp_chains[256];  // Max 256 chains
    uint32_t total_chains = 0;

    for (size_t i = 0; i < config_.communication.inputs.size(); i++) {
        const uint8_t* input_data = communicator_->getInputData(i);
        if (!input_data) {
            DEBUG_LOG_CERR << "[SinkWorkload] No data from input " << i << std::endl;
            continue;
        }

        const TaskHeader* input_header = reinterpret_cast<const TaskHeader*>(input_data);
        const AccumulatedChain* input_chains = reinterpret_cast<const AccumulatedChain*>(
            input_data + sizeof(TaskHeader));

        for (uint32_t j = 0; j < input_header->num_chains && total_chains < 256; j++) {
            temp_chains[total_chains] = input_chains[j];
            DEBUG_LOG_COUT << "[" << config_.name << "] Chain " << input_chains[j].chain_id
                      << " start=" << (input_chains[j].start_time / 1000.0) << "ms" << std::endl;
            total_chains++;
        }
    }

    out_chains = temp_chains;
    return total_chains;
}

void SinkWorkload::executeSimulationPhases() {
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

uint64_t SinkWorkload::calculateArrivalTime() {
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

void SinkWorkload::logIndividualExecution(uint64_t arrival_time_us, const struct timespec& completion_time) {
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

// ✅ Optimized: Pointer-based iteration instead of vector
void SinkWorkload::logE2ELatencies(uint32_t num_chains, const AccumulatedChain* chains, const struct timespec& completion_time) {
    uint64_t completion_us = Utils::timespecToMicroseconds(completion_time);
    DEBUG_LOG_COUT << "[" << config_.name << "] === E2E Latencies ===" << std::endl;

    if (chains != nullptr) {
        for (uint32_t i = 0; i < num_chains; i++) {
            const AccumulatedChain& chain = chains[i];
            double e2e_latency_us = static_cast<double>(completion_us) - static_cast<double>(chain.start_time);
            DEBUG_LOG_COUT << "[" << config_.name << "] E2E - Chain:" << chain.chain_id
                      << ", Latency:" << e2e_latency_us << "us" << std::endl;

            // Log via async logger
            if (logger_) {
                E2EData data;
                data.task_name = config_.name;
                data.chain_id = chain.chain_id;
                data.chain_type = "FULL";
                data.producer_task_id = 1;  // Would be extracted from chain data in full implementation
                data.planner_task_id = task_sequence_;
                data.arrival_time_us = chain.start_time;
                data.completion_time_us = completion_us;
                data.e2e_latency_us = e2e_latency_us;
                logger_->logE2E(data);
            }
        }
    }
    DEBUG_LOG_COUT << "[" << config_.name << "] =====================" << std::endl;
}

uint64_t SinkWorkload::getCurrentTimeMicroseconds() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
}

void SinkWorkload::printLatencyBreakdown() {
    latency_breakdown_.collection_time_us =
        (double)(latency_breakdown_.collection_end_us - latency_breakdown_.arrival_time_us);
    latency_breakdown_.simulation_time_us =
        (double)(latency_breakdown_.simulation_end_us - latency_breakdown_.collection_end_us);
    latency_breakdown_.logging_time_us =
        (double)(latency_breakdown_.completion_time_us - latency_breakdown_.simulation_end_us);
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

    printf("║  3. Logging & Completion        %10.2f μs      %6.2f%%\n",
           latency_breakdown_.logging_time_us,
           (latency_breakdown_.logging_time_us / latency_breakdown_.total_time_us) * 100.0);

    printf("║────────────────────────────────────────────────────────────\n");
    printf("║  TOTAL                          %10.2f μs     100.00%%\n",
           latency_breakdown_.total_time_us);

    DEBUG_LOG_COUT << "╚════════════════════════════════════════════════════════════╝\n" << std::endl;
}

void SinkWorkload::run(uint64_t max_iterations) {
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

void SinkWorkload::stop() {
    should_stop_ = true;
}
