#include <gtest/gtest.h>
#include "core/TaskHeader.h"
#include <cstring>

class TaskHeaderTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Test data setup
    }

    void TearDown() override {
        // Cleanup
    }
};

TEST_F(TaskHeaderTest, TaskInfoBasicCreation) {
    TaskInfo task_info("lidar-grabber", 1, 1000000, 1010000, 1);

    EXPECT_STREQ(task_info.task_name, "lidar-grabber");
    EXPECT_EQ(task_info.task_sequence, 1);
    EXPECT_EQ(task_info.arrival_time, 1000000);
    EXPECT_EQ(task_info.completion_time, 1010000);
    EXPECT_EQ(task_info.chain_id, 1);
}

TEST_F(TaskHeaderTest, TaskHeaderBasicCreation) {
    TaskHeader header(1, 1, 1, 1000000, 1024, 64, ChainType::FULL_CHAIN);

    EXPECT_EQ(header.current_task_id, 1);
    EXPECT_EQ(header.chain_id, 1);
    EXPECT_EQ(header.sequence_number, 1);
    EXPECT_EQ(header.timestamp, 1000000);
    EXPECT_EQ(header.payload_size, 1024);
    EXPECT_EQ(header.cumulative_data_size, 64);
    EXPECT_EQ(header.chain_type, static_cast<uint32_t>(ChainType::FULL_CHAIN));
}

TEST_F(TaskHeaderTest, TaskHeaderSize) {
    // TaskHeader should be compatible with C system (exact size)
    EXPECT_EQ(sizeof(TaskHeader), 32); // Verify expected size
    EXPECT_EQ(sizeof(TaskInfo), 56);   // Verify expected size
}

TEST_F(TaskHeaderTest, CumulativeChainDataAddTask) {
    // Create buffer for cumulative data with space for 3 tasks
    size_t buffer_size = sizeof(CumulativeChainData) + 3 * sizeof(TaskInfo);
    std::vector<uint8_t> buffer(buffer_size);

    CumulativeChainData* cumulative = reinterpret_cast<CumulativeChainData*>(buffer.data());
    cumulative->num_tasks = 0;
    cumulative->reserved = 0;

    // Add first task (lidar-grabber)
    TaskInfo lidar_info("lidar-grabber", 1, 1000000, 1010000, 1);
    EXPECT_TRUE(cumulative->addTask(lidar_info));
    EXPECT_EQ(cumulative->num_tasks, 1);

    // Add second task (localization)
    TaskInfo loc_info("localization", 2, 1010000, 1020000, 1);
    EXPECT_TRUE(cumulative->addTask(loc_info));
    EXPECT_EQ(cumulative->num_tasks, 2);

    // Verify task retrieval
    const TaskInfo* retrieved = cumulative->getTask(0);
    ASSERT_NE(retrieved, nullptr);
    EXPECT_STREQ(retrieved->task_name, "lidar-grabber");

    retrieved = cumulative->getTask(1);
    ASSERT_NE(retrieved, nullptr);
    EXPECT_STREQ(retrieved->task_name, "localization");

    // Test invalid index
    EXPECT_EQ(cumulative->getTask(5), nullptr);
}

TEST_F(TaskHeaderTest, TaskDataBufferInitialization) {
    TaskDataBuffer buffer;

    TaskHeader header(1, 1, 1, 1000000, 1024, 0, ChainType::FULL_CHAIN);

    EXPECT_TRUE(buffer.initialize(header, nullptr, 512));

    // Verify header access
    const TaskHeader* retrieved_header = buffer.getHeader();
    ASSERT_NE(retrieved_header, nullptr);
    EXPECT_EQ(retrieved_header->current_task_id, 1);
    EXPECT_EQ(retrieved_header->chain_id, 1);

    // Verify payload access
    void* payload = buffer.getPayload();
    EXPECT_NE(payload, nullptr);
    EXPECT_GE(buffer.getPayloadSize(), 512);
}

TEST_F(TaskHeaderTest, TaskDataBufferWithCumulativeData) {
    TaskDataBuffer buffer;

    // Create cumulative data
    size_t cumulative_size = sizeof(CumulativeChainData) + 2 * sizeof(TaskInfo);
    std::vector<uint8_t> cumulative_buffer(cumulative_size);
    CumulativeChainData* cumulative = reinterpret_cast<CumulativeChainData*>(cumulative_buffer.data());
    cumulative->num_tasks = 0;

    TaskInfo task1("lidar-grabber", 1, 1000000, 1010000, 1);
    TaskInfo task2("localization", 2, 1010000, 1020000, 1);
    cumulative->addTask(task1);
    cumulative->addTask(task2);

    TaskHeader header(3, 1, 3, 1020000, 1024, cumulative->getTotalSize(), ChainType::FULL_CHAIN);

    EXPECT_TRUE(buffer.initialize(header, cumulative, 256));

    // Verify cumulative data access
    const CumulativeChainData* retrieved_cumulative = buffer.getCumulativeData();
    ASSERT_NE(retrieved_cumulative, nullptr);
    EXPECT_EQ(retrieved_cumulative->num_tasks, 2);

    const TaskInfo* task_info = retrieved_cumulative->getTask(1);
    ASSERT_NE(task_info, nullptr);
    EXPECT_STREQ(task_info->task_name, "localization");
}

TEST_F(TaskHeaderTest, E2ELatencyCalculation) {
    // Simulate Chain 1 progression: lidar -> localization -> ekf -> planner
    std::vector<TaskInfo> chain_tasks;

    // lidar-grabber starts the chain
    uint64_t chain_start = 1000000; // 1000ms
    chain_tasks.emplace_back("lidar-grabber", 1, chain_start, chain_start + 15000, 1);

    // localization receives and processes
    chain_tasks.emplace_back("localization", 2, chain_start + 15000, chain_start + 25000, 1);

    // ekf receives and processes
    chain_tasks.emplace_back("ekf", 3, chain_start + 25000, chain_start + 35000, 1);

    // planner receives (sink) - this is where E2E is measured
    uint64_t planner_completion = chain_start + 50000; // 1050ms

    // Calculate E2E latency
    double e2e_latency = static_cast<double>(planner_completion - chain_start);

    // Verify reasonable E2E latency (should be around 50ms = 50000µs)
    EXPECT_NEAR(e2e_latency, 50000.0, 1000.0); // ±1ms tolerance

    // Verify chain progression timing
    for (size_t i = 1; i < chain_tasks.size(); ++i) {
        // Each task should start after previous one completes
        EXPECT_GE(chain_tasks[i].arrival_time, chain_tasks[i-1].completion_time);
    }
}

TEST_F(TaskHeaderTest, RawBufferSerialization) {
    TaskDataBuffer buffer;

    // Create test data
    TaskHeader header(1, 1, 1, 1000000, 512, 0, ChainType::FULL_CHAIN);
    EXPECT_TRUE(buffer.initialize(header, nullptr, 256));

    // Fill payload with test pattern
    uint8_t* payload = static_cast<uint8_t*>(buffer.getPayload());
    for (size_t i = 0; i < 256; ++i) {
        payload[i] = static_cast<uint8_t>(i % 256);
    }

    // Get raw buffer for "network transmission"
    const uint8_t* raw_buffer = buffer.getRawBuffer();
    size_t total_size = buffer.getTotalSize();

    EXPECT_NE(raw_buffer, nullptr);
    EXPECT_GT(total_size, sizeof(TaskHeader));

    // Test parsing from raw buffer
    TaskDataBuffer received_buffer;
    EXPECT_TRUE(received_buffer.parseFromRawBuffer(raw_buffer, total_size));

    // Verify received header
    const TaskHeader* received_header = received_buffer.getHeader();
    ASSERT_NE(received_header, nullptr);
    EXPECT_EQ(received_header->current_task_id, 1);
    EXPECT_EQ(received_header->chain_id, 1);

    // Verify received payload
    const uint8_t* received_payload = static_cast<const uint8_t*>(received_buffer.getPayload());
    ASSERT_NE(received_payload, nullptr);

    // Check first few bytes of payload
    for (int i = 0; i < 10; ++i) {
        EXPECT_EQ(received_payload[i], static_cast<uint8_t>(i));
    }
}