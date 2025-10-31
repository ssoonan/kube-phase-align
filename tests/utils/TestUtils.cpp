#include "TestUtils.h"
#include <chrono>
#include <thread>
#include <random>

namespace TestUtils {

uint64_t getCurrentTimeMicroseconds() {
    auto now = std::chrono::steady_clock::now();
    auto epoch = now.time_since_epoch();
    return std::chrono::duration_cast<std::chrono::microseconds>(epoch).count();
}

void simulateDelay(int milliseconds) {
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

std::vector<uint8_t> generateTestPayload(size_t size, uint8_t pattern) {
    std::vector<uint8_t> payload(size);
    std::fill(payload.begin(), payload.end(), pattern);
    return payload;
}

std::vector<uint8_t> generateRandomPayload(size_t size) {
    std::vector<uint8_t> payload(size);
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dis(0, 255);

    for (size_t i = 0; i < size; ++i) {
        payload[i] = static_cast<uint8_t>(dis(gen));
    }

    return payload;
}

bool comparePayloads(const std::vector<uint8_t>& payload1, const std::vector<uint8_t>& payload2) {
    if (payload1.size() != payload2.size()) {
        return false;
    }

    return std::equal(payload1.begin(), payload1.end(), payload2.begin());
}

TaskHeader createTestTaskHeader(uint32_t task_id, uint32_t chain_id, uint64_t sequence,
                               uint64_t timestamp, uint32_t payload_size,
                               ChainType chain_type) {
    return TaskHeader(task_id, chain_id, sequence, timestamp, payload_size, 0, chain_type);
}

TaskInfo createTestTaskInfo(const std::string& name, uint64_t sequence,
                           uint64_t arrival, uint64_t completion, uint32_t chain_id) {
    return TaskInfo(name, sequence, arrival, completion, chain_id);
}

std::unique_ptr<CumulativeChainData> createTestCumulativeData(
        const std::vector<TaskInfo>& tasks) {
    size_t total_size = sizeof(CumulativeChainData) + tasks.size() * sizeof(TaskInfo);
    std::vector<uint8_t> buffer(total_size);

    CumulativeChainData* cumulative = reinterpret_cast<CumulativeChainData*>(buffer.data());
    cumulative->num_tasks = 0;
    cumulative->reserved = 0;

    for (const auto& task : tasks) {
        if (!cumulative->addTask(task)) {
            return nullptr;
        }
    }

    // Create a copy to return
    auto result = std::make_unique<CumulativeChainData>();
    std::memcpy(result.get(), cumulative, total_size);
    return result;
}

double calculateLatency(uint64_t start_time_us, uint64_t end_time_us) {
    return static_cast<double>(end_time_us - start_time_us);
}

bool isLatencyReasonable(double latency_us, double expected_us, double tolerance_percent) {
    double tolerance = expected_us * (tolerance_percent / 100.0);
    return (latency_us >= expected_us - tolerance) && (latency_us <= expected_us + tolerance);
}

void printTimingStatistics(const std::vector<double>& latencies, const std::string& description) {
    if (latencies.empty()) {
        std::cout << description << ": No data" << std::endl;
        return;
    }

    double sum = 0.0;
    double min_val = latencies[0];
    double max_val = latencies[0];

    for (double latency : latencies) {
        sum += latency;
        min_val = std::min(min_val, latency);
        max_val = std::max(max_val, latency);
    }

    double avg = sum / latencies.size();
    double jitter = max_val - min_val;

    std::cout << description << " statistics:" << std::endl;
    std::cout << "  Count: " << latencies.size() << std::endl;
    std::cout << "  Average: " << avg << " µs" << std::endl;
    std::cout << "  Min: " << min_val << " µs" << std::endl;
    std::cout << "  Max: " << max_val << " µs" << std::endl;
    std::cout << "  Jitter: " << jitter << " µs" << std::endl;
}

UDPTestServer::UDPTestServer(int port) : port_(port), socket_(-1), running_(false) {}

UDPTestServer::~UDPTestServer() {
    stop();
}

bool UDPTestServer::start() {
    socket_ = socket(AF_INET, SOCK_DGRAM, 0);
    if (socket_ < 0) {
        return false;
    }

    struct sockaddr_in server_addr{};
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(port_);

    if (bind(socket_, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        close(socket_);
        socket_ = -1;
        return false;
    }

    // Set non-blocking mode
    int flags = fcntl(socket_, F_GETFL, 0);
    fcntl(socket_, F_SETFL, flags | O_NONBLOCK);

    running_ = true;
    return true;
}

void UDPTestServer::stop() {
    running_ = false;
    if (socket_ >= 0) {
        close(socket_);
        socket_ = -1;
    }
    received_data_.clear();
}

bool UDPTestServer::receiveData(std::vector<uint8_t>& data, int timeout_ms) {
    if (!running_ || socket_ < 0) {
        return false;
    }

    auto start_time = std::chrono::steady_clock::now();

    while (running_) {
        struct sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);

        std::vector<uint8_t> buffer(65536); // Max UDP packet size
        ssize_t bytes_received = recvfrom(socket_, buffer.data(), buffer.size(),
                                        0, (struct sockaddr*)&client_addr, &client_len);

        if (bytes_received > 0) {
            data.resize(bytes_received);
            std::copy(buffer.begin(), buffer.begin() + bytes_received, data.begin());
            received_data_.push_back(data);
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

size_t UDPTestServer::getReceivedCount() const {
    return received_data_.size();
}

const std::vector<std::vector<uint8_t>>& UDPTestServer::getAllReceivedData() const {
    return received_data_;
}

} // namespace TestUtils