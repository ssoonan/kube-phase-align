#include <gtest/gtest.h>
#include "loggers/AsyncLogger.h"
#include <thread>
#include <chrono>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

class AsyncLoggingTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Setup logging configuration
        log_config_.individual = true;
        log_config_.middle = true;
        log_config_.e2e = true;
        log_config_.async = true;
        log_config_.logger_ip = "127.0.0.1";
        log_config_.logger_port = 19999; // Different port for testing

        // Create mock UDP logger server
        setupMockLoggerServer();
    }

    void TearDown() override {
        stopMockLoggerServer();
    }

    void setupMockLoggerServer() {
        server_socket_ = socket(AF_INET, SOCK_DGRAM, 0);
        ASSERT_GE(server_socket_, 0);

        struct sockaddr_in server_addr{};
        server_addr.sin_family = AF_INET;
        server_addr.sin_addr.s_addr = INADDR_ANY;
        server_addr.sin_port = htons(log_config_.logger_port);

        int result = bind(server_socket_, (struct sockaddr*)&server_addr, sizeof(server_addr));
        ASSERT_EQ(result, 0);

        // Set non-blocking mode
        int flags = fcntl(server_socket_, F_GETFL, 0);
        fcntl(server_socket_, F_SETFL, flags | O_NONBLOCK);

        server_running_ = true;
        received_messages_.clear();
    }

    void stopMockLoggerServer() {
        server_running_ = false;
        if (server_socket_ >= 0) {
            close(server_socket_);
            server_socket_ = -1;
        }
    }

    bool receiveLogMessage(LogMessage& message, int timeout_ms = 100) {
        auto start_time = std::chrono::steady_clock::now();

        while (server_running_) {
            struct sockaddr_in client_addr{};
            socklen_t client_len = sizeof(client_addr);

            ssize_t bytes_received = recvfrom(server_socket_, &message, sizeof(LogMessage),
                                            0, (struct sockaddr*)&client_addr, &client_len);

            if (bytes_received == sizeof(LogMessage)) {
                if (message.magic == LogMessage::MAGIC_NUMBER) {
                    received_messages_.push_back(message);
                    return true;
                }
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

    LoggingConfig log_config_;
    int server_socket_ = -1;
    bool server_running_ = false;
    std::vector<LogMessage> received_messages_;
};

TEST_F(AsyncLoggingTest, BasicInitialization) {
    AsyncLogger logger;

    EXPECT_TRUE(logger.initialize(log_config_));
    EXPECT_TRUE(logger.isReady());

    logger.shutdown();
}

TEST_F(AsyncLoggingTest, IndividualTaskLogging) {
    AsyncLogger logger;
    EXPECT_TRUE(logger.initialize(log_config_));

    // Create individual task log data
    TaskData task_data;
    task_data.task_name = "lidar-grabber";
    task_data.chain_id = 1;
    task_data.task_id = 1;
    task_data.arrival_time_us = 1000000.0; // 1000ms
    task_data.completion_time_us = 1015000.0; // 1015ms
    task_data.response_time_us = 15000.0; // 15ms

    // Log the data
    logger.logIndividual(task_data);
    logger.flush();

    // Receive the log message
    LogMessage received_msg;
    EXPECT_TRUE(receiveLogMessage(received_msg, 200));

    // Verify message content
    EXPECT_EQ(received_msg.magic, LogMessage::MAGIC_NUMBER);
    EXPECT_EQ(received_msg.type, LogMessageType::INDIVIDUAL);
    EXPECT_STREQ(received_msg.data.individual.task_name, "lidar-grabber");
    EXPECT_EQ(received_msg.data.individual.chain_id, 1);
    EXPECT_EQ(received_msg.data.individual.task_id, 1);
    EXPECT_DOUBLE_EQ(received_msg.data.individual.arrival_time_us, 1000000.0);
    EXPECT_DOUBLE_EQ(received_msg.data.individual.completion_time_us, 1015000.0);
    EXPECT_DOUBLE_EQ(received_msg.data.individual.response_time_us, 15000.0);

    logger.shutdown();
}

TEST_F(AsyncLoggingTest, MiddleTaskLogging) {
    AsyncLogger logger;
    EXPECT_TRUE(logger.initialize(log_config_));

    // Create middle task log data
    MiddleTaskData middle_data;
    middle_data.task_name = "localization";
    middle_data.chain_id = 1;
    middle_data.prev_task_id = 1; // From lidar-grabber
    middle_data.prev_arrival_time_us = 1000000.0;
    middle_data.partial_response_time_us = 25000.0; // 25ms from chain start

    // Log the data
    logger.logMiddle(middle_data);
    logger.flush();

    // Receive the log message
    LogMessage received_msg;
    EXPECT_TRUE(receiveLogMessage(received_msg, 200));

    // Verify message content
    EXPECT_EQ(received_msg.magic, LogMessage::MAGIC_NUMBER);
    EXPECT_EQ(received_msg.type, LogMessageType::MIDDLE);
    EXPECT_STREQ(received_msg.data.middle.task_name, "localization");
    EXPECT_EQ(received_msg.data.middle.chain_id, 1);
    EXPECT_EQ(received_msg.data.middle.prev_task_id, 1);
    EXPECT_DOUBLE_EQ(received_msg.data.middle.prev_arrival_time_us, 1000000.0);
    EXPECT_DOUBLE_EQ(received_msg.data.middle.partial_response_time_us, 25000.0);

    logger.shutdown();
}

TEST_F(AsyncLoggingTest, E2ELogging) {
    AsyncLogger logger;
    EXPECT_TRUE(logger.initialize(log_config_));

    // Create E2E log data
    E2EData e2e_data;
    e2e_data.task_name = "planner";
    e2e_data.chain_id = 1;
    e2e_data.chain_type = "FULL";
    e2e_data.chain_start_id = 1; // Started with lidar-grabber
    e2e_data.arrival_time_us = 1000000.0; // Chain start time
    e2e_data.completion_time_us = 1055000.0; // Planner completion
    e2e_data.e2e_response_time_us = 55000.0; // 55ms E2E

    // Log the data
    logger.logE2E(e2e_data);
    logger.flush();

    // Receive the log message
    LogMessage received_msg;
    EXPECT_TRUE(receiveLogMessage(received_msg, 200));

    // Verify message content
    EXPECT_EQ(received_msg.magic, LogMessage::MAGIC_NUMBER);
    EXPECT_EQ(received_msg.type, LogMessageType::E2E);
    EXPECT_STREQ(received_msg.data.e2e.task_name, "planner");
    EXPECT_EQ(received_msg.data.e2e.chain_id, 1);
    EXPECT_STREQ(received_msg.data.e2e.chain_type, "FULL");
    EXPECT_EQ(received_msg.data.e2e.chain_start_id, 1);
    EXPECT_DOUBLE_EQ(received_msg.data.e2e.arrival_time_us, 1000000.0);
    EXPECT_DOUBLE_EQ(received_msg.data.e2e.completion_time_us, 1055000.0);
    EXPECT_DOUBLE_EQ(received_msg.data.e2e.e2e_response_time_us, 55000.0);

    logger.shutdown();
}

TEST_F(AsyncLoggingTest, Chain1CompleteScenario) {
    AsyncLogger logger;
    EXPECT_TRUE(logger.initialize(log_config_));

    uint64_t chain_start_time = 1000000; // 1000ms
    uint32_t chain_id = 1;

    // 1. Lidar-grabber individual logging
    TaskData lidar_data;
    lidar_data.task_name = "lidar-grabber";
    lidar_data.chain_id = chain_id;
    lidar_data.task_id = 1;
    lidar_data.arrival_time_us = chain_start_time;
    lidar_data.completion_time_us = chain_start_time + 15000; // 15ms execution
    lidar_data.response_time_us = 15000;

    logger.logIndividual(lidar_data);

    // 2. Localization individual + middle logging
    TaskData loc_individual_data;
    loc_individual_data.task_name = "localization";
    loc_individual_data.chain_id = chain_id;
    loc_individual_data.task_id = 2;
    loc_individual_data.arrival_time_us = chain_start_time + 15000;
    loc_individual_data.completion_time_us = chain_start_time + 25000; // 10ms execution
    loc_individual_data.response_time_us = 10000;

    logger.logIndividual(loc_individual_data);

    MiddleTaskData loc_middle_data;
    loc_middle_data.task_name = "localization";
    loc_middle_data.chain_id = chain_id;
    loc_middle_data.prev_task_id = 1;
    loc_middle_data.prev_arrival_time_us = chain_start_time;
    loc_middle_data.partial_response_time_us = 25000; // 25ms from chain start

    logger.logMiddle(loc_middle_data);

    // 3. EKF individual + middle logging
    TaskData ekf_individual_data;
    ekf_individual_data.task_name = "ekf";
    ekf_individual_data.chain_id = chain_id;
    ekf_individual_data.task_id = 3;
    ekf_individual_data.arrival_time_us = chain_start_time + 25000;
    ekf_individual_data.completion_time_us = chain_start_time + 35000; // 10ms execution
    ekf_individual_data.response_time_us = 10000;

    logger.logIndividual(ekf_individual_data);

    MiddleTaskData ekf_middle_data;
    ekf_middle_data.task_name = "ekf";
    ekf_middle_data.chain_id = chain_id;
    ekf_middle_data.prev_task_id = 2;
    ekf_middle_data.prev_arrival_time_us = chain_start_time;
    ekf_middle_data.partial_response_time_us = 35000; // 35ms from chain start

    logger.logMiddle(ekf_middle_data);

    // 4. Planner individual + E2E logging
    TaskData planner_individual_data;
    planner_individual_data.task_name = "planner";
    planner_individual_data.chain_id = chain_id;
    planner_individual_data.task_id = 4;
    planner_individual_data.arrival_time_us = chain_start_time + 35000;
    planner_individual_data.completion_time_us = chain_start_time + 55000; // 20ms execution
    planner_individual_data.response_time_us = 20000;

    logger.logIndividual(planner_individual_data);

    E2EData e2e_data;
    e2e_data.task_name = "planner";
    e2e_data.chain_id = chain_id;
    e2e_data.chain_type = "FULL";
    e2e_data.chain_start_id = 1;
    e2e_data.arrival_time_us = chain_start_time;
    e2e_data.completion_time_us = chain_start_time + 55000;
    e2e_data.e2e_response_time_us = 55000; // 55ms E2E

    logger.logE2E(e2e_data);

    logger.flush();

    // Receive all log messages
    std::vector<LogMessage> all_messages;
    LogMessage msg;

    // Should receive 7 messages total:
    // 4 individual + 2 middle + 1 E2E
    for (int i = 0; i < 7; ++i) {
        EXPECT_TRUE(receiveLogMessage(msg, 300)) << "Failed to receive message " << (i + 1);
        all_messages.push_back(msg);
    }

    // Verify message types and counts
    int individual_count = 0, middle_count = 0, e2e_count = 0;

    for (const auto& message : all_messages) {
        switch (message.type) {
            case LogMessageType::INDIVIDUAL:
                individual_count++;
                break;
            case LogMessageType::MIDDLE:
                middle_count++;
                break;
            case LogMessageType::E2E:
                e2e_count++;
                break;
        }
    }

    EXPECT_EQ(individual_count, 4); // lidar, localization, ekf, planner
    EXPECT_EQ(middle_count, 2);     // localization, ekf
    EXPECT_EQ(e2e_count, 1);        // planner

    logger.shutdown();
}

TEST_F(AsyncLoggingTest, MessageSequenceNumbers) {
    AsyncLogger logger;
    EXPECT_TRUE(logger.initialize(log_config_));

    // Send multiple messages and verify sequence numbers
    const int num_messages = 5;
    std::vector<uint32_t> sent_sequences;

    for (int i = 0; i < num_messages; ++i) {
        TaskData task_data;
        task_data.task_name = "test-task";
        task_data.chain_id = 1;
        task_data.task_id = i + 1;
        task_data.arrival_time_us = 1000000.0 + i * 1000;
        task_data.completion_time_us = task_data.arrival_time_us + 100;
        task_data.response_time_us = 100;

        logger.logIndividual(task_data);
    }

    logger.flush();

    // Receive all messages
    std::vector<uint32_t> received_sequences;
    LogMessage msg;

    for (int i = 0; i < num_messages; ++i) {
        EXPECT_TRUE(receiveLogMessage(msg, 200));
        received_sequences.push_back(msg.sequence);
    }

    // Verify sequences are incremental
    for (size_t i = 1; i < received_sequences.size(); ++i) {
        EXPECT_GT(received_sequences[i], received_sequences[i-1])
            << "Sequence numbers should be increasing";
    }

    logger.shutdown();
}

TEST_F(AsyncLoggingTest, LoggingPerformance) {
    AsyncLogger logger;
    EXPECT_TRUE(logger.initialize(log_config_));

    // Measure logging performance
    const int num_logs = 100;
    std::vector<double> log_times;

    for (int i = 0; i < num_logs; ++i) {
        TaskData task_data;
        task_data.task_name = "perf-test";
        task_data.chain_id = 1;
        task_data.task_id = i + 1;
        task_data.arrival_time_us = 1000000.0;
        task_data.completion_time_us = 1000100.0;
        task_data.response_time_us = 100.0;

        auto start_time = std::chrono::high_resolution_clock::now();
        logger.logIndividual(task_data);
        auto end_time = std::chrono::high_resolution_clock::now();

        auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(end_time - start_time);
        log_times.push_back(static_cast<double>(duration.count()));
    }

    // Calculate average logging time
    double avg_time = 0.0;
    for (double time : log_times) {
        avg_time += time;
    }
    avg_time /= log_times.size();

    std::cout << "Average async logging time: " << (avg_time / 1000.0) << " µs" << std::endl;

    // Verify logging is fast (should be under 100µs for async)
    EXPECT_LT(avg_time, 100000.0); // Less than 100µs on average

    logger.shutdown();
}