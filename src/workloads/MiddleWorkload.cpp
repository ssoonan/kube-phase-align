#include "workloads/MiddleWorkload.h"
#include "core/Utils.h"
#include <cstring>
#include <iostream>
#include <ctime>

MiddleWorkload::MiddleWorkload()
    : task_sequence_(0), first_task_recorded_(false) {
    std::memset(&first_task_start_, 0, sizeof(first_task_start_));
}

bool MiddleWorkload::initialize(const TaskConfig& config) {
    config_ = config;
    if (!config_.isMiddle()) {
        std::cerr << "[MiddleWorkload] Task type must be MIDDLE" << std::endl;
        return false;
    }
    if (config_.communication.output_size == 0 || config_.communication.inputs.empty()) {
        std::cerr << "[MiddleWorkload] Invalid config" << std::endl;
        return false;
    }
    output_buffer_ = std::make_unique<TaskDataBuffer>(config_.communication.output_size);
    std::cout << "[MiddleWorkload] Initialized: " << config_.name << std::endl;
    return true;
}

void MiddleWorkload::execute() {
    uint64_t arrival_time_us = calculateArrivalTime();
    std::cout << "[" << config_.name << "] Task " << (task_sequence_ + 1) << " started" << std::endl;

    std::vector<AccumulatedChain> all_chains = collectAccumulatedChains();
    std::cout << "[" << config_.name << "] Collected " << all_chains.size() << " chains" << std::endl;

    executeSimulationPhases();

    uint32_t task_id = Utils::calculateTaskId(config_.name);
    output_buffer_->resize(config_.communication.output_size);

    TaskHeader* header = output_buffer_->getHeader();
    header->current_task_id = task_id;
    header->payload_size = config_.communication.output_size;
    header->sequence_number = task_sequence_;
    header->timestamp = arrival_time_us;
    header->num_chains = all_chains.size();

    AccumulatedChain* chains = output_buffer_->getChains();
    for (size_t i = 0; i < all_chains.size(); i++) {
        chains[i] = all_chains[i];
    }

    fillOutputPayload();

    if (communicator_) {
        communicator_->send("", output_buffer_->data(), output_buffer_->size());
    }

    struct timespec completion_time;
    clock_gettime(CLOCK_MONOTONIC, &completion_time);
    logIndividualExecution(arrival_time_us, completion_time);
    logMiddleExecution(arrival_time_us, completion_time);

    task_sequence_++;
}

void MiddleWorkload::shutdown() {
    std::cout << "[MiddleWorkload] Shutdown: " << config_.name << std::endl;
    if (communicator_) communicator_->shutdown();
    output_buffer_.reset();
}

void MiddleWorkload::setCommunicator(std::shared_ptr<ICommunicator> communicator) {
    communicator_ = communicator;
}

void MiddleWorkload::setLogger(std::shared_ptr<ILogger> logger) {
    logger_ = logger;
}

std::vector<AccumulatedChain> MiddleWorkload::collectAccumulatedChains() {
    std::vector<AccumulatedChain> all_chains;
    if (!communicator_) return all_chains;

    for (size_t i = 0; i < config_.communication.inputs.size(); i++) {
        const uint8_t* input_data = communicator_->getInputData(i);
        if (!input_data) continue;

        const TaskHeader* input_header = reinterpret_cast<const TaskHeader*>(input_data);
        const AccumulatedChain* input_chains = reinterpret_cast<const AccumulatedChain*>(
            input_data + sizeof(TaskHeader));

        for (uint32_t j = 0; j < input_header->num_chains; j++) {
            all_chains.push_back(input_chains[j]);
        }
    }
    return all_chains;
}

void MiddleWorkload::executeSimulationPhases() {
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
    std::cout << "[" << config_.name << "] Individual - ID:" << task_sequence_ << ", RT:" << response_time_us << "us" << std::endl;
}

void MiddleWorkload::logMiddleExecution(uint64_t arrival_time_us, const struct timespec& completion_time) {
    uint64_t completion_us = Utils::timespecToMicroseconds(completion_time);
    double partial_rt = static_cast<double>(completion_us) - static_cast<double>(arrival_time_us);
    std::cout << "[" << config_.name << "] Middle - Partial RT:" << partial_rt << "us" << std::endl;
}

void MiddleWorkload::fillOutputPayload() {
    void* payload = output_buffer_->getPayload();
    size_t payload_size = output_buffer_->getPayloadSize();
    std::memset(payload, 0xAB, payload_size);
}
