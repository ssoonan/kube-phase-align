#include <gtest/gtest.h>
#include "communicators/UDPCommunicator.h"
#include "core/TaskHeader.h"
#include <thread>
#include <chrono>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

class UDPCommunicationTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Basic communication config for testing
        comm_config_.timeout_ms = 100;
        comm_config_.buffer_size = 1024 * 1024;

        // Add test endpoints
        CommEndpoint output_endpoint;
        output_endpoint.target = "test-receiver";
        output_endpoint.service = "127.0.0.1:15555";
        output_endpoint.payload_size = 1024;
        output_endpoint.protocol = CommunicationProtocol::UDP;
        comm_config_.outputs.push_back(output_endpoint);

        CommEndpoint input_endpoint;
        input_endpoint.target = "test-sender";
        input_endpoint.service = "127.0.0.1:15556";
        input_endpoint.payload_size = 1024;
        input_endpoint.protocol = CommunicationProtocol::UDP;
        comm_config_.inputs.push_back(input_endpoint);
    }

    void TearDown() override {
        // Cleanup
    }

    CommunicationConfig comm_config_;
};

TEST_F(UDPCommunicationTest, BasicInitialization) {
    UDPCommunicator communicator;

    EXPECT_TRUE(communicator.initialize(comm_config_));
    EXPECT_TRUE(communicator.isReady());
    EXPECT_GT(communicator.getMTU(), 0);

    communicator.shutdown();
}

TEST_F(UDPCommunicationTest, NonBlockingBehavior) {
    UDPCommunicator communicator;
    EXPECT_TRUE(communicator.initialize(comm_config_));

    // Test non-blocking poll (should return false immediately when no data)
    auto start_time = std::chrono::steady_clock::now();
    bool has_data = communicator.poll("test-sender", 0); // 0ms timeout = non-blocking
    auto end_time = std::chrono::steady_clock::now();

    EXPECT_FALSE(has_data); // No data should be available

    // Should return quickly (less than 50ms for non-blocking call)
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
    EXPECT_LT(duration.count(), 50);

    communicator.shutdown();
}

TEST_F(UDPCommunicationTest, SendReceiveTaskHeader) {
    // Create sender
    UDPCommunicator sender;
    CommunicationConfig sender_config = comm_config_;
    EXPECT_TRUE(sender.initialize(sender_config));

    // Create receiver with different port
    UDPCommunicator receiver;
    CommunicationConfig receiver_config;
    receiver_config.timeout_ms = 100;
    receiver_config.buffer_size = 1024 * 1024;

    CommEndpoint receive_endpoint;
    receive_endpoint.service = "127.0.0.1:15555"; // Match sender's target
    receiver_config.inputs.push_back(receive_endpoint);

    EXPECT_TRUE(receiver.initialize(receiver_config));

    // Create test data with TaskHeader
    TaskDataBuffer test_buffer;
    TaskHeader header(1, 1, 1, 1000000, 512, 0, ChainType::FULL_CHAIN);
    EXPECT_TRUE(test_buffer.initialize(header, nullptr, 256));

    // Fill payload with test pattern
    uint8_t* payload = static_cast<uint8_t*>(test_buffer.getPayload());
    for (size_t i = 0; i < 256; ++i) {
        payload[i] = static_cast<uint8_t>(i % 256);
    }

    // Send data
    const uint8_t* raw_data = test_buffer.getRawBuffer();
    size_t data_size = test_buffer.getTotalSize();

    EXPECT_TRUE(sender.send("test-receiver", raw_data, data_size));

    // Give some time for transmission
    std::this_thread::sleep_for(std::chrono::milliseconds(10));

    // Check if data is available (non-blocking)
    EXPECT_TRUE(receiver.poll("test-sender", 50)); // 50ms timeout

    // Receive data
    std::vector<uint8_t> receive_buffer(1024);
    size_t received_size = receive_buffer.size();

    EXPECT_TRUE(receiver.receive("test-sender", receive_buffer.data(), received_size));
    EXPECT_EQ(received_size, data_size);

    // Parse received data
    TaskDataBuffer received_buffer_obj;
    EXPECT_TRUE(received_buffer_obj.parseFromRawBuffer(receive_buffer.data(), received_size));

    // Verify received header
    const TaskHeader* received_header = received_buffer_obj.getHeader();
    ASSERT_NE(received_header, nullptr);
    EXPECT_EQ(received_header->current_task_id, 1);
    EXPECT_EQ(received_header->chain_id, 1);
    EXPECT_EQ(received_header->sequence_number, 1);

    sender.shutdown();
    receiver.shutdown();
}

TEST_F(UDPCommunicationTest, ChainDataProgression) {
    // Test scenario: lidar -> localization data transfer

    // Create lidar (sender) and localization (receiver)
    UDPCommunicator lidar_comm, localization_comm;

    // Lidar configuration (sender)
    CommunicationConfig lidar_config;
    CommEndpoint lidar_output;
    lidar_output.target = "localization";
    lidar_output.service = "127.0.0.1:15557";
    lidar_output.payload_size = 24576; // lidar payload size
    lidar_config.outputs.push_back(lidar_output);

    // Localization configuration (receiver)
    CommunicationConfig loc_config;
    CommEndpoint loc_input;
    loc_input.service = "127.0.0.1:15557"; // Receive on same port lidar sends to
    loc_config.inputs.push_back(loc_input);

    EXPECT_TRUE(lidar_comm.initialize(lidar_config));
    EXPECT_TRUE(localization_comm.initialize(loc_config));

    // Create lidar output data
    TaskDataBuffer lidar_output_buffer;
    TaskHeader lidar_header(1, 1, 1, 1000000, 24576, 0, ChainType::FULL_CHAIN);
    EXPECT_TRUE(lidar_output_buffer.initialize(lidar_header, nullptr, 24576));

    // Fill with test lidar data
    uint8_t* lidar_payload = static_cast<uint8_t*>(lidar_output_buffer.getPayload());
    std::memset(lidar_payload, 0xAA, 24576); // Dummy lidar data pattern

    // Lidar sends data to localization
    const uint8_t* lidar_raw_data = lidar_output_buffer.getRawBuffer();
    size_t lidar_data_size = lidar_output_buffer.getTotalSize();

    EXPECT_TRUE(lidar_comm.send("localization", lidar_raw_data, lidar_data_size));

    // Small delay for transmission
    std::this_thread::sleep_for(std::chrono::milliseconds(5));

    // Localization receives data
    EXPECT_TRUE(localization_comm.poll("lidar", 100));

    std::vector<uint8_t> loc_receive_buffer(32768); // Enough for lidar data
    size_t loc_received_size = loc_receive_buffer.size();

    EXPECT_TRUE(localization_comm.receive("lidar", loc_receive_buffer.data(), loc_received_size));

    // Parse received data at localization
    TaskDataBuffer loc_received_buffer_obj;
    EXPECT_TRUE(loc_received_buffer_obj.parseFromRawBuffer(loc_receive_buffer.data(), loc_received_size));

    const TaskHeader* loc_received_header = loc_received_buffer_obj.getHeader();
    ASSERT_NE(loc_received_header, nullptr);

    // Verify lidar chain data
    EXPECT_EQ(loc_received_header->chain_id, 1);
    EXPECT_EQ(loc_received_header->current_task_id, 1); // lidar task ID
    EXPECT_EQ(loc_received_header->chain_type, static_cast<uint32_t>(ChainType::FULL_CHAIN));

    // Verify data integrity
    const uint8_t* received_payload = static_cast<const uint8_t*>(loc_received_buffer_obj.getPayload());
    EXPECT_EQ(received_payload[0], 0xAA); // Check test pattern

    lidar_comm.shutdown();
    localization_comm.shutdown();
}

TEST_F(UDPCommunicationTest, MultipleTargetsSend) {
    // Test planner receiving from multiple sources (sfm, lane, detection, ekf)

    UDPCommunicator planner_comm;

    // Planner configuration (multiple inputs)
    CommunicationConfig planner_config;
    planner_config.timeout_ms = 100;

    // Add multiple input sources
    std::vector<std::string> source_names = {"sfm", "lane", "detection", "ekf"};
    std::vector<int> source_ports = {15560, 15561, 15562, 15563};
    std::vector<int> chain_ids = {3, 4, 5, 1};

    for (size_t i = 0; i < source_names.size(); ++i) {
        CommEndpoint input;
        input.target = source_names[i];
        input.service = "127.0.0.1:" + std::to_string(source_ports[i]);
        input.chain_id = chain_ids[i];
        planner_config.inputs.push_back(input);
    }

    EXPECT_TRUE(planner_comm.initialize(planner_config));

    // Create mock senders for each source
    std::vector<UDPCommunicator> source_comms(source_names.size());
    std::vector<CommunicationConfig> source_configs(source_names.size());

    for (size_t i = 0; i < source_names.size(); ++i) {
        CommEndpoint output;
        output.target = "planner";
        output.service = "127.0.0.1:" + std::to_string(source_ports[i]);
        source_configs[i].outputs.push_back(output);

        EXPECT_TRUE(source_comms[i].initialize(source_configs[i]));
    }

    // Send data from each source
    for (size_t i = 0; i < source_names.size(); ++i) {
        TaskDataBuffer source_buffer;
        TaskHeader source_header(static_cast<uint32_t>(i + 10), chain_ids[i], 1,
                                1000000 + i * 1000, 1024, 0, ChainType::FULL_CHAIN);

        EXPECT_TRUE(source_buffer.initialize(source_header, nullptr, 512));

        const uint8_t* source_data = source_buffer.getRawBuffer();
        size_t source_size = source_buffer.getTotalSize();

        EXPECT_TRUE(source_comms[i].send("planner", source_data, source_size));
    }

    // Small delay for all transmissions
    std::this_thread::sleep_for(std::chrono::milliseconds(20));

    // Planner receives from all sources
    std::vector<bool> received_from_source(source_names.size(), false);

    for (size_t attempt = 0; attempt < source_names.size() * 2; ++attempt) {
        for (size_t i = 0; i < source_names.size(); ++i) {
            if (received_from_source[i]) continue;

            if (planner_comm.poll(source_names[i], 10)) { // Short timeout
                std::vector<uint8_t> receive_buffer(2048);
                size_t received_size = receive_buffer.size();

                if (planner_comm.receive(source_names[i], receive_buffer.data(), received_size)) {
                    TaskDataBuffer received_buffer_obj;
                    if (received_buffer_obj.parseFromRawBuffer(receive_buffer.data(), received_size)) {
                        const TaskHeader* header = received_buffer_obj.getHeader();
                        if (header && header->chain_id == chain_ids[i]) {
                            received_from_source[i] = true;
                        }
                    }
                }
            }
        }
    }

    // Verify we received from all sources
    for (size_t i = 0; i < source_names.size(); ++i) {
        EXPECT_TRUE(received_from_source[i]) << "Failed to receive from " << source_names[i];
    }

    // Cleanup
    planner_comm.shutdown();
    for (auto& comm : source_comms) {
        comm.shutdown();
    }
}

TEST_F(UDPCommunicationTest, CommunicationLatencyMeasurement) {
    UDPCommunicator sender, receiver;

    EXPECT_TRUE(sender.initialize(comm_config_));

    CommunicationConfig receiver_config;
    receiver_config.timeout_ms = 1000;
    CommEndpoint receive_endpoint;
    receive_endpoint.service = "127.0.0.1:15555";
    receiver_config.inputs.push_back(receive_endpoint);

    EXPECT_TRUE(receiver.initialize(receiver_config));

    // Measure communication latency
    const int num_tests = 10;
    std::vector<double> latencies;

    for (int i = 0; i < num_tests; ++i) {
        TaskDataBuffer test_buffer;
        TaskHeader header(1, 1, i+1, 1000000, 256, 0, ChainType::FULL_CHAIN);
        test_buffer.initialize(header, nullptr, 128);

        auto send_time = std::chrono::high_resolution_clock::now();

        // Send
        EXPECT_TRUE(sender.send("test-receiver", test_buffer.getRawBuffer(), test_buffer.getTotalSize()));

        // Receive
        std::this_thread::sleep_for(std::chrono::microseconds(100)); // Small delay
        EXPECT_TRUE(receiver.poll("test-sender", 100));

        std::vector<uint8_t> recv_buffer(512);
        size_t recv_size = recv_buffer.size();
        EXPECT_TRUE(receiver.receive("test-sender", recv_buffer.data(), recv_size));

        auto recv_time = std::chrono::high_resolution_clock::now();

        // Calculate latency
        auto latency = std::chrono::duration_cast<std::chrono::microseconds>(recv_time - send_time);
        latencies.push_back(static_cast<double>(latency.count()));
    }

    // Verify reasonable latency (should be under 10ms for localhost)
    for (double latency : latencies) {
        EXPECT_LT(latency, 10000.0); // Less than 10ms
        EXPECT_GT(latency, 0.0);     // Positive latency
    }

    // Calculate average latency
    double avg_latency = 0.0;
    for (double lat : latencies) {
        avg_latency += lat;
    }
    avg_latency /= latencies.size();

    std::cout << "Average UDP communication latency: " << avg_latency << " µs" << std::endl;

    sender.shutdown();
    receiver.shutdown();
}