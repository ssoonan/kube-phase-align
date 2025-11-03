#include "workloads/SinkWorkload.h"
#include "schedulers/FIFOScheduler.h"
#include "core/Utils.h"
#include <cstring>
#include <iostream>
#include <ctime>

SinkWorkload::SinkWorkload()
    : task_sequence_(0), first_task_recorded_(false),
      should_stop_(false), iteration_count_(0) {
    std::memset(&first_task_start_, 0, sizeof(first_task_start_));
}

bool SinkWorkload::initialize(const TaskConfig& config) {
    config_ = config;
    if (!config_.isSink()) {
        std::cerr << "[SinkWorkload] Task type must be SINK" << std::endl;
        return false;
    }
    if (config_.communication.inputs.empty()) {
        std::cerr << "[SinkWorkload] SINK must have inputs" << std::endl;
        return false;
    }
    std::cout << "[SinkWorkload] Initialized: " << config_.name << std::endl;
    return true;
}

void SinkWorkload::execute() {
    uint64_t arrival_time_us = calculateArrivalTime();
    std::cout << "[" << config_.name << "] Task " << (task_sequence_ + 1) << " started" << std::endl;

    std::vector<AccumulatedChain> all_chains = collectAccumulatedChains();
    std::cout << "[" << config_.name << "] Collected " << all_chains.size() << " chains" << std::endl;

    executeSimulationPhases();

    struct timespec completion_time;
    clock_gettime(CLOCK_MONOTONIC, &completion_time);
    logIndividualExecution(arrival_time_us, completion_time);
    logE2ELatencies(all_chains, completion_time);

    task_sequence_++;
}

void SinkWorkload::shutdown() {
    std::cout << "[SinkWorkload] Shutdown: " << config_.name << std::endl;
    if (communicator_) communicator_->shutdown();
}

void SinkWorkload::setCommunicator(std::shared_ptr<ICommunicator> communicator) {
    communicator_ = communicator;
}

void SinkWorkload::setLogger(std::shared_ptr<ILogger> logger) {
    logger_ = logger;
}

std::vector<AccumulatedChain> SinkWorkload::collectAccumulatedChains() {
    std::vector<AccumulatedChain> all_chains;
    if (!communicator_) return all_chains;

    for (size_t i = 0; i < config_.communication.inputs.size(); i++) {
        const uint8_t* input_data = communicator_->getInputData(i);
        if (!input_data) {
            std::cerr << "[SinkWorkload] No data from input " << i << std::endl;
            continue;
        }

        const TaskHeader* input_header = reinterpret_cast<const TaskHeader*>(input_data);
        const AccumulatedChain* input_chains = reinterpret_cast<const AccumulatedChain*>(
            input_data + sizeof(TaskHeader));

        for (uint32_t j = 0; j < input_header->num_chains; j++) {
            all_chains.push_back(input_chains[j]);
            std::cout << "[" << config_.name << "] Chain " << input_chains[j].chain_id
                      << " start=" << (input_chains[j].start_time / 1000.0) << "ms" << std::endl;
        }
    }
    return all_chains;
}

void SinkWorkload::executeSimulationPhases() {
    HardwareSpec hw_spec = Utils::loadHardwareSpec(config_.arch);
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
    std::cout << "[" << config_.name << "] Individual - ID:" << task_sequence_ << ", RT:" << response_time_us << "us" << std::endl;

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

void SinkWorkload::logE2ELatencies(const std::vector<AccumulatedChain>& chains, const struct timespec& completion_time) {
    uint64_t completion_us = Utils::timespecToMicroseconds(completion_time);
    std::cout << "[" << config_.name << "] === E2E Latencies ===" << std::endl;

    for (const auto& chain : chains) {
        double e2e_latency_us = static_cast<double>(completion_us) - static_cast<double>(chain.start_time);
        std::cout << "[" << config_.name << "] E2E - Chain:" << chain.chain_id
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
    std::cout << "[" << config_.name << "] =====================" << std::endl;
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
        std::cerr << "[" << config_.name << "] Failed to initialize scheduler" << std::endl;
        return;
    }

    std::cout << "[" << config_.name << "] Starting periodic execution loop..." << std::endl;

    iteration_count_ = 0;
    should_stop_ = false;

    while (!should_stop_) {
        if (!scheduler_->waitNextCycle()) {
            std::cerr << "[" << config_.name << "] Scheduler wait failed" << std::endl;
            break;
        }

        execute();
        iteration_count_++;

        if (max_iterations > 0 && iteration_count_ >= max_iterations) {
            std::cout << "[" << config_.name << "] Reached max iterations (" 
                      << max_iterations << ")" << std::endl;
            break;
        }
    }

    std::cout << "[" << config_.name << "] Stopped after " 
              << iteration_count_ << " iterations" << std::endl;
}

void SinkWorkload::stop() {
    should_stop_ = true;
}
