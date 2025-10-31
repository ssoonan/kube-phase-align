#include <gtest/gtest.h>
#include "core/TaskHeader.h"
#include "communicators/UDPCommunicator.h"
#include "loggers/AsyncLogger.h"
#include <thread>
#include <chrono>
#include <vector>
#include <memory>

// Simplified task simulator for testing
class TaskSimulator {
public:
    TaskSimulator(const std::string& name, uint32_t task_id, int chain_id,
                 int period_ms, int execution_ms)
        : name_(name), task_id_(task_id), chain_id_(chain_id),
          period_ms_(period_ms), execution_ms_(execution_ms),
          sequence_counter_(1) {}

    virtual ~TaskSimulator() = default;

    struct SimulationResult {
        uint64_t arrival_time_us;
        uint64_t completion_time_us;
        double response_time_us;
        std::unique_ptr<TaskDataBuffer> output_data;
        bool success;
    };

    virtual SimulationResult simulate(const TaskDataBuffer* input_data = nullptr) = 0;

    const std::string& getName() const { return name_; }
    uint32_t getTaskId() const { return task_id_; }
    int getChainId() const { return chain_id_; }

protected:
    std::string name_;
    uint32_t task_id_;
    int chain_id_;
    int period_ms_;
    int execution_ms_;
    uint64_t sequence_counter_;

    uint64_t getCurrentTimeMicroseconds() {
        auto now = std::chrono::steady_clock::now();
        auto epoch = now.time_since_epoch();
        return std::chrono::duration_cast<std::chrono::microseconds>(epoch).count();
    }

    void simulateExecution() {
        std::this_thread::sleep_for(std::chrono::milliseconds(execution_ms_));
    }
};

// SOURCE task simulator (lidar-grabber)
class SourceTaskSimulator : public TaskSimulator {
public:
    SourceTaskSimulator(const std::string& name, uint32_t task_id, int chain_id,
                       int period_ms, int execution_ms, size_t payload_size)
        : TaskSimulator(name, task_id, chain_id, period_ms, execution_ms),
          payload_size_(payload_size) {}

    SimulationResult simulate(const TaskDataBuffer* input_data = nullptr) override {
        SimulationResult result;
        result.arrival_time_us = getCurrentTimeMicroseconds();

        // Simulate execution
        simulateExecution();

        result.completion_time_us = getCurrentTimeMicroseconds();
        result.response_time_us = static_cast<double>(result.completion_time_us - result.arrival_time_us);

        // Create output data
        result.output_data = std::make_unique<TaskDataBuffer>();
        TaskHeader header(task_id_, chain_id_, sequence_counter_++, result.arrival_time_us,
                         payload_size_, 0, ChainType::FULL_CHAIN);

        result.success = result.output_data->initialize(header, nullptr, payload_size_);

        // Fill with dummy data
        if (result.success) {
            uint8_t* payload = static_cast<uint8_t*>(result.output_data->getPayload());
            std::memset(payload, static_cast<int>(task_id_), payload_size_);
        }

        return result;
    }

private:
    size_t payload_size_;
};

// MIDDLE task simulator (localization, ekf)
class MiddleTaskSimulator : public TaskSimulator {
public:
    MiddleTaskSimulator(const std::string& name, uint32_t task_id, int chain_id,
                       int period_ms, int execution_ms, size_t output_payload_size)
        : TaskSimulator(name, task_id, chain_id, period_ms, execution_ms),
          output_payload_size_(output_payload_size) {}

    SimulationResult simulate(const TaskDataBuffer* input_data = nullptr) override {
        SimulationResult result;

        if (!input_data) {
            result.success = false;
            return result;
        }

        result.arrival_time_us = getCurrentTimeMicroseconds();

        // Simulate execution
        simulateExecution();

        result.completion_time_us = getCurrentTimeMicroseconds();
        result.response_time_us = static_cast<double>(result.completion_time_us - result.arrival_time_us);

        // Process input and create output
        const TaskHeader* input_header = input_data->getHeader();
        if (!input_header) {
            result.success = false;
            return result;
        }

        // Create cumulative data from input
        const CumulativeChainData* input_cumulative = input_data->getCumulativeData();
        std::unique_ptr<CumulativeChainData> output_cumulative;

        size_t cumulative_size = sizeof(CumulativeChainData);
        if (input_cumulative) {
            cumulative_size += (input_cumulative->num_tasks + 1) * sizeof(TaskInfo);
        } else {
            cumulative_size += 2 * sizeof(TaskInfo); // Previous + current task
        }

        std::vector<uint8_t> cumulative_buffer(cumulative_size);
        output_cumulative.reset(reinterpret_cast<CumulativeChainData*>(cumulative_buffer.data()));
        output_cumulative->num_tasks = 0;

        // Copy existing tasks
        if (input_cumulative) {
            for (uint32_t i = 0; i < input_cumulative->num_tasks; ++i) {
                const TaskInfo* task = input_cumulative->getTask(i);
                if (task) {
                    output_cumulative->addTask(*task);
                }
            }
        }

        // Add current task
        TaskInfo current_task(name_, sequence_counter_++, input_header->timestamp,
                             result.completion_time_us, chain_id_);
        output_cumulative->addTask(current_task);

        // Create output buffer
        result.output_data = std::make_unique<TaskDataBuffer>();
        TaskHeader output_header(task_id_, chain_id_, current_task.task_sequence,
                               input_header->timestamp, output_payload_size_,
                               output_cumulative->getTotalSize(), ChainType::FULL_CHAIN);

        result.success = result.output_data->initialize(output_header, output_cumulative.get(), output_payload_size_);

        return result;
    }

private:
    size_t output_payload_size_;
};

// SINK task simulator (planner)
class SinkTaskSimulator : public TaskSimulator {
public:
    SinkTaskSimulator(const std::string& name, uint32_t task_id, int chain_id,
                     int period_ms, int execution_ms)
        : TaskSimulator(name, task_id, chain_id, period_ms, execution_ms) {}

    SimulationResult simulate(const TaskDataBuffer* input_data = nullptr) override {
        SimulationResult result;

        if (!input_data) {
            result.success = false;
            return result;
        }

        result.arrival_time_us = getCurrentTimeMicroseconds();

        // Simulate execution
        simulateExecution();

        result.completion_time_us = getCurrentTimeMicroseconds();
        result.response_time_us = static_cast<double>(result.completion_time_us - result.arrival_time_us);

        // No output data for SINK tasks
        result.output_data = nullptr;
        result.success = true;

        return result;
    }
};

class Chain1ScenarioTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Create task simulators for Chain 1: lidar -> localization -> ekf -> planner
        lidar_sim_ = std::make_unique<SourceTaskSimulator>("lidar-grabber", 1, 1, 33, 15, 24576);
        localization_sim_ = std::make_unique<MiddleTaskSimulator>("localization", 2, 1, 33, 10, 32768);
        ekf_sim_ = std::make_unique<MiddleTaskSimulator>("ekf", 3, 1, 33, 10, 5120);
        planner_sim_ = std::make_unique<SinkTaskSimulator>("planner", 4, 1, 15, 20);

        // Setup logging (we'll create a mock server)
        setupMockLoggerServer();
    }

    void TearDown() override {
        stopMockLoggerServer();
    }

    void setupMockLoggerServer() {
        logger_socket_ = socket(AF_INET, SOCK_DGRAM, 0);
        ASSERT_GE(logger_socket_, 0);

        struct sockaddr_in server_addr{};
        server_addr.sin_family = AF_INET;
        server_addr.sin_addr.s_addr = INADDR_ANY;
        server_addr.sin_port = htons(29999);

        int result = bind(logger_socket_, (struct sockaddr*)&server_addr, sizeof(server_addr));
        ASSERT_EQ(result, 0);

        int flags = fcntl(logger_socket_, F_GETFL, 0);
        fcntl(logger_socket_, F_SETFL, flags | O_NONBLOCK);

        logger_running_ = true;
    }

    void stopMockLoggerServer() {
        logger_running_ = false;
        if (logger_socket_ >= 0) {
            close(logger_socket_);
            logger_socket_ = -1;
        }
    }

    bool receiveLogMessage(LogMessage& message, int timeout_ms = 100) {
        auto start_time = std::chrono::steady_clock::now();

        while (logger_running_) {
            struct sockaddr_in client_addr{};
            socklen_t client_len = sizeof(client_addr);

            ssize_t bytes_received = recvfrom(logger_socket_, &message, sizeof(LogMessage),
                                            0, (struct sockaddr*)&client_addr, &client_len);

            if (bytes_received == sizeof(LogMessage) && message.magic == LogMessage::MAGIC_NUMBER) {
                return true;
            }

            auto now = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time);
            if (elapsed.count() >= timeout_ms) {
                break;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }

        return false;
    }

    std::unique_ptr<SourceTaskSimulator> lidar_sim_;
    std::unique_ptr<MiddleTaskSimulator> localization_sim_;
    std::unique_ptr<MiddleTaskSimulator> ekf_sim_;
    std::unique_ptr<SinkTaskSimulator> planner_sim_;

    int logger_socket_ = -1;
    bool logger_running_ = false;
};

TEST_F(Chain1ScenarioTest, CompleteChainExecution) {
    // 1. Execute lidar-grabber (SOURCE)
    auto lidar_result = lidar_sim_->simulate();
    EXPECT_TRUE(lidar_result.success);
    EXPECT_NE(lidar_result.output_data, nullptr);
    EXPECT_GT(lidar_result.response_time_us, 0);

    std::cout << "Lidar execution: " << lidar_result.response_time_us << " µs" << std::endl;

    // 2. Execute localization (MIDDLE) with lidar output
    auto loc_result = localization_sim_->simulate(lidar_result.output_data.get());
    EXPECT_TRUE(loc_result.success);
    EXPECT_NE(loc_result.output_data, nullptr);

    std::cout << "Localization execution: " << loc_result.response_time_us << " µs" << std::endl;

    // Verify cumulative data progression
    const CumulativeChainData* loc_cumulative = loc_result.output_data->getCumulativeData();
    ASSERT_NE(loc_cumulative, nullptr);
    EXPECT_EQ(loc_cumulative->num_tasks, 2); // lidar + localization

    // 3. Execute EKF (MIDDLE) with localization output
    auto ekf_result = ekf_sim_->simulate(loc_result.output_data.get());
    EXPECT_TRUE(ekf_result.success);
    EXPECT_NE(ekf_result.output_data, nullptr);

    std::cout << "EKF execution: " << ekf_result.response_time_us << " µs" << std::endl;

    // Verify cumulative data progression
    const CumulativeChainData* ekf_cumulative = ekf_result.output_data->getCumulativeData();
    ASSERT_NE(ekf_cumulative, nullptr);
    EXPECT_EQ(ekf_cumulative->num_tasks, 3); // lidar + localization + ekf

    // 4. Execute planner (SINK) with EKF output
    auto planner_result = planner_sim_->simulate(ekf_result.output_data.get());
    EXPECT_TRUE(planner_result.success);

    std::cout << "Planner execution: " << planner_result.response_time_us << " µs" << std::endl;

    // 5. Calculate E2E latency
    const TaskHeader* ekf_header = ekf_result.output_data->getHeader();
    ASSERT_NE(ekf_header, nullptr);

    double e2e_latency = static_cast<double>(planner_result.completion_time_us - ekf_header->timestamp);

    std::cout << "E2E latency: " << e2e_latency << " µs" << std::endl;

    // Verify reasonable E2E latency (should be sum of execution times + overhead)
    // Expected: ~55ms (15+10+10+20) plus small overhead
    EXPECT_GT(e2e_latency, 50000.0); // At least 50ms
    EXPECT_LT(e2e_latency, 100000.0); // Less than 100ms

    // 6. Verify chain data integrity
    const TaskInfo* first_task = ekf_cumulative->getTask(0);
    ASSERT_NE(first_task, nullptr);
    EXPECT_STREQ(first_task->task_name, "lidar-grabber");

    const TaskInfo* second_task = ekf_cumulative->getTask(1);
    ASSERT_NE(second_task, nullptr);
    EXPECT_STREQ(second_task->task_name, "localization");

    const TaskInfo* third_task = ekf_cumulative->getTask(2);
    ASSERT_NE(third_task, nullptr);
    EXPECT_STREQ(third_task->task_name, "ekf");
}

TEST_F(Chain1ScenarioTest, AsyncLoggingIntegration) {
    // Setup async logger
    LoggingConfig log_config;
    log_config.individual = true;
    log_config.middle = true;
    log_config.e2e = true;
    log_config.async = true;
    log_config.logger_ip = "127.0.0.1";
    log_config.logger_port = 29999;

    AsyncLogger logger;
    EXPECT_TRUE(logger.initialize(log_config));

    // Execute full chain with logging
    auto lidar_result = lidar_sim_->simulate();
    EXPECT_TRUE(lidar_result.success);

    // Log lidar individual
    TaskData lidar_data;
    lidar_data.task_name = lidar_sim_->getName();
    lidar_data.chain_id = lidar_sim_->getChainId();
    lidar_data.task_id = lidar_sim_->getTaskId();
    lidar_data.arrival_time_us = static_cast<double>(lidar_result.arrival_time_us);
    lidar_data.completion_time_us = static_cast<double>(lidar_result.completion_time_us);
    lidar_data.response_time_us = lidar_result.response_time_us;

    logger.logIndividual(lidar_data);

    auto loc_result = localization_sim_->simulate(lidar_result.output_data.get());
    EXPECT_TRUE(loc_result.success);

    // Log localization individual + middle
    TaskData loc_data;
    loc_data.task_name = localization_sim_->getName();
    loc_data.chain_id = localization_sim_->getChainId();
    loc_data.task_id = localization_sim_->getTaskId();
    loc_data.arrival_time_us = static_cast<double>(loc_result.arrival_time_us);
    loc_data.completion_time_us = static_cast<double>(loc_result.completion_time_us);
    loc_data.response_time_us = loc_result.response_time_us;

    logger.logIndividual(loc_data);

    MiddleTaskData loc_middle_data;
    loc_middle_data.task_name = localization_sim_->getName();
    loc_middle_data.chain_id = localization_sim_->getChainId();
    loc_middle_data.prev_task_id = lidar_sim_->getTaskId();
    loc_middle_data.prev_arrival_time_us = static_cast<double>(lidar_result.arrival_time_us);
    loc_middle_data.partial_response_time_us = static_cast<double>(loc_result.completion_time_us - lidar_result.arrival_time_us);

    logger.logMiddle(loc_middle_data);

    auto ekf_result = ekf_sim_->simulate(loc_result.output_data.get());
    EXPECT_TRUE(ekf_result.success);

    // Log EKF individual + middle
    TaskData ekf_data;
    ekf_data.task_name = ekf_sim_->getName();
    ekf_data.chain_id = ekf_sim_->getChainId();
    ekf_data.task_id = ekf_sim_->getTaskId();
    ekf_data.arrival_time_us = static_cast<double>(ekf_result.arrival_time_us);
    ekf_data.completion_time_us = static_cast<double>(ekf_result.completion_time_us);
    ekf_data.response_time_us = ekf_result.response_time_us;

    logger.logIndividual(ekf_data);

    MiddleTaskData ekf_middle_data;
    ekf_middle_data.task_name = ekf_sim_->getName();
    ekf_middle_data.chain_id = ekf_sim_->getChainId();
    ekf_middle_data.prev_task_id = localization_sim_->getTaskId();
    ekf_middle_data.prev_arrival_time_us = static_cast<double>(lidar_result.arrival_time_us);
    ekf_middle_data.partial_response_time_us = static_cast<double>(ekf_result.completion_time_us - lidar_result.arrival_time_us);

    logger.logMiddle(ekf_middle_data);

    auto planner_result = planner_sim_->simulate(ekf_result.output_data.get());
    EXPECT_TRUE(planner_result.success);

    // Log planner individual + E2E
    TaskData planner_data;
    planner_data.task_name = planner_sim_->getName();
    planner_data.chain_id = planner_sim_->getChainId();
    planner_data.task_id = planner_sim_->getTaskId();
    planner_data.arrival_time_us = static_cast<double>(planner_result.arrival_time_us);
    planner_data.completion_time_us = static_cast<double>(planner_result.completion_time_us);
    planner_data.response_time_us = planner_result.response_time_us;

    logger.logIndividual(planner_data);

    E2EData e2e_data;
    e2e_data.task_name = planner_sim_->getName();
    e2e_data.chain_id = planner_sim_->getChainId();
    e2e_data.chain_type = "FULL";
    e2e_data.chain_start_id = lidar_sim_->getTaskId();
    e2e_data.arrival_time_us = static_cast<double>(lidar_result.arrival_time_us);
    e2e_data.completion_time_us = static_cast<double>(planner_result.completion_time_us);
    e2e_data.e2e_response_time_us = static_cast<double>(planner_result.completion_time_us - lidar_result.arrival_time_us);

    logger.logE2E(e2e_data);

    logger.flush();

    // Verify we receive all log messages
    std::vector<LogMessage> received_messages;
    LogMessage msg;

    // Should receive 7 messages: 4 individual + 2 middle + 1 E2E
    for (int i = 0; i < 7; ++i) {
        EXPECT_TRUE(receiveLogMessage(msg, 500)) << "Failed to receive log message " << (i + 1);
        received_messages.push_back(msg);
    }

    // Count message types
    int individual_count = 0, middle_count = 0, e2e_count = 0;
    for (const auto& message : received_messages) {
        switch (message.type) {
            case LogMessageType::INDIVIDUAL: individual_count++; break;
            case LogMessageType::MIDDLE: middle_count++; break;
            case LogMessageType::E2E: e2e_count++; break;
        }
    }

    EXPECT_EQ(individual_count, 4);
    EXPECT_EQ(middle_count, 2);
    EXPECT_EQ(e2e_count, 1);

    logger.shutdown();
}

TEST_F(Chain1ScenarioTest, TimingAccuracy) {
    // Test timing accuracy across the chain
    const int num_iterations = 10;
    std::vector<double> e2e_latencies;

    for (int i = 0; i < num_iterations; ++i) {
        auto lidar_result = lidar_sim_->simulate();
        auto loc_result = localization_sim_->simulate(lidar_result.output_data.get());
        auto ekf_result = ekf_sim_->simulate(loc_result.output_data.get());
        auto planner_result = planner_sim_->simulate(ekf_result.output_data.get());

        double e2e_latency = static_cast<double>(planner_result.completion_time_us - lidar_result.arrival_time_us);
        e2e_latencies.push_back(e2e_latency);

        // Small delay between iterations
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    // Calculate statistics
    double total = 0.0, min_latency = e2e_latencies[0], max_latency = e2e_latencies[0];
    for (double latency : e2e_latencies) {
        total += latency;
        min_latency = std::min(min_latency, latency);
        max_latency = std::max(max_latency, latency);
    }

    double avg_latency = total / e2e_latencies.size();
    double jitter = max_latency - min_latency;

    std::cout << "Timing statistics over " << num_iterations << " iterations:" << std::endl;
    std::cout << "Average E2E latency: " << avg_latency << " µs" << std::endl;
    std::cout << "Min latency: " << min_latency << " µs" << std::endl;
    std::cout << "Max latency: " << max_latency << " µs" << std::endl;
    std::cout << "Jitter: " << jitter << " µs" << std::endl;

    // Verify reasonable timing characteristics
    EXPECT_GT(avg_latency, 50000.0); // At least 50ms (sum of execution times)
    EXPECT_LT(avg_latency, 100000.0); // Less than 100ms (reasonable overhead)
    EXPECT_LT(jitter, 20000.0); // Jitter less than 20ms (test environment tolerant)

    // Verify all executions completed successfully
    for (double latency : e2e_latencies) {
        EXPECT_GT(latency, 0.0);
    }
}

TEST_F(Chain1ScenarioTest, DataIntegrityThroughChain) {
    // Test data integrity preservation through the chain

    auto lidar_result = lidar_sim_->simulate();
    EXPECT_TRUE(lidar_result.success);

    // Verify lidar output
    const TaskHeader* lidar_header = lidar_result.output_data->getHeader();
    ASSERT_NE(lidar_header, nullptr);
    EXPECT_EQ(lidar_header->current_task_id, 1);
    EXPECT_EQ(lidar_header->chain_id, 1);
    EXPECT_EQ(lidar_header->chain_type, static_cast<uint32_t>(ChainType::FULL_CHAIN));

    auto loc_result = localization_sim_->simulate(lidar_result.output_data.get());
    EXPECT_TRUE(loc_result.success);

    // Verify localization preserves chain info and adds cumulative data
    const TaskHeader* loc_header = loc_result.output_data->getHeader();
    ASSERT_NE(loc_header, nullptr);
    EXPECT_EQ(loc_header->chain_id, 1); // Chain ID preserved
    EXPECT_GT(loc_header->cumulative_data_size, 0); // Cumulative data added

    const CumulativeChainData* loc_cumulative = loc_result.output_data->getCumulativeData();
    ASSERT_NE(loc_cumulative, nullptr);
    EXPECT_EQ(loc_cumulative->num_tasks, 2);

    auto ekf_result = ekf_sim_->simulate(loc_result.output_data.get());
    EXPECT_TRUE(ekf_result.success);

    // Verify EKF preserves and extends cumulative data
    const TaskHeader* ekf_header = ekf_result.output_data->getHeader();
    ASSERT_NE(ekf_header, nullptr);
    EXPECT_EQ(ekf_header->chain_id, 1); // Chain ID preserved

    const CumulativeChainData* ekf_cumulative = ekf_result.output_data->getCumulativeData();
    ASSERT_NE(ekf_cumulative, nullptr);
    EXPECT_EQ(ekf_cumulative->num_tasks, 3);

    // Verify task sequence in cumulative data
    const TaskInfo* task1 = ekf_cumulative->getTask(0);
    const TaskInfo* task2 = ekf_cumulative->getTask(1);
    const TaskInfo* task3 = ekf_cumulative->getTask(2);

    ASSERT_NE(task1, nullptr);
    ASSERT_NE(task2, nullptr);
    ASSERT_NE(task3, nullptr);

    EXPECT_STREQ(task1->task_name, "lidar-grabber");
    EXPECT_STREQ(task2->task_name, "localization");
    EXPECT_STREQ(task3->task_name, "ekf");

    // Verify timing progression
    EXPECT_LE(task1->completion_time, task2->arrival_time);
    EXPECT_LE(task2->completion_time, task3->arrival_time);
}