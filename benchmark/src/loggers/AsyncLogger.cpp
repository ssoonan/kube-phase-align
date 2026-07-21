#include "loggers/AsyncLogger.h"
#include "core/DebugLog.h"
#include <cstring>
#include <unistd.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <errno.h>

AsyncLogger::AsyncLogger()
    : udp_socket_(-1),
      sequence_counter_(0),
      initialized_(false),
      async_mode_(false),
      log_directory_("logs/") {
    std::memset(&server_addr_, 0, sizeof(server_addr_));
}

AsyncLogger::~AsyncLogger() {
    shutdown();
}

bool AsyncLogger::initialize(const LoggingConfig& config) {
    config_ = config;
    log_directory_ = config.log_base_path;

    // Ensure log directory ends with '/'
    if (!log_directory_.empty() && log_directory_.back() != '/') {
        log_directory_ += '/';
    }

    // Create log directory if it doesn't exist
    struct stat st;
    if (stat(log_directory_.c_str(), &st) != 0) {
        DEBUG_LOG("Creating log directory: %s", log_directory_.c_str());
        if (mkdir(log_directory_.c_str(), 0755) != 0 && errno != EEXIST) {
            ERROR_LOG("Failed to create log directory %s: %s",
                     log_directory_.c_str(), strerror(errno));
            return false;
        }
    }

    // Initialize based on async mode
    if (config.enable_async) {
        if (initializeUDPClient()) {
            async_mode_ = true;
            INFO_LOG("AsyncLogger initialized in UDP mode (server: %s:%d)",
                    config.logger_ip.c_str(), config.logger_port);
        } else {
            WARN_LOG("UDP initialization failed, falling back to file logging");
            async_mode_ = false;
            if (!initializeFileLogging()) {
                return false;
            }
        }
    } else {
        async_mode_ = false;
        if (!initializeFileLogging()) {
            return false;
        }
        INFO_LOG("AsyncLogger initialized in file mode (dir: %s)", log_directory_.c_str());
    }

    initialized_ = true;
    return true;
}

bool AsyncLogger::initializeUDPClient() {
    // Create UDP socket
    udp_socket_ = socket(AF_INET, SOCK_DGRAM, 0);
    if (udp_socket_ < 0) {
        ERROR_LOG("Failed to create UDP socket: %s", strerror(errno));
        return false;
    }

    // Resolve server address
    if (!resolveServerAddress(config_.logger_ip, config_.logger_port)) {
        close(udp_socket_);
        udp_socket_ = -1;
        return false;
    }

    return true;
}

bool AsyncLogger::resolveServerAddress(const std::string& ip, int port) {
    struct addrinfo hints, *result;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);

    int ret = getaddrinfo(ip.c_str(), port_str, &hints, &result);
    if (ret != 0) {
        ERROR_LOG("Failed to resolve %s:%d - %s", ip.c_str(), port, gai_strerror(ret));
        return false;
    }

    std::memcpy(&server_addr_, result->ai_addr, sizeof(struct sockaddr_in));
    freeaddrinfo(result);

    DEBUG_LOG("Resolved logger server: %s:%d", ip.c_str(), port);
    return true;
}

bool AsyncLogger::initializeFileLogging() {
    // File handles will be created on-demand in getXXXLogFile() methods
    DEBUG_LOG("File logging initialized (lazy file creation)");
    return true;
}

void AsyncLogger::logIndividual(const TaskData& data) {
    if (!initialized_) return;

    if (async_mode_) {
        LogMessage msg = createIndividualMessage(data);
        if (!sendLogMessage(msg)) {
            // Fallback to file logging on UDP failure
            fallbackLogIndividual(data);
        }
    } else {
        fallbackLogIndividual(data);
    }
}

void AsyncLogger::logMiddle(const MiddleTaskData& data) {
    if (!initialized_) return;

    if (async_mode_) {
        LogMessage msg = createMiddleMessage(data);
        if (!sendLogMessage(msg)) {
            fallbackLogMiddle(data);
        }
    } else {
        fallbackLogMiddle(data);
    }
}

void AsyncLogger::logE2E(const E2EData& data) {
    if (!initialized_) return;

    if (async_mode_) {
        LogMessage msg = createE2EMessage(data);
        if (!sendLogMessage(msg)) {
            fallbackLogE2E(data);
        }
    } else {
        fallbackLogE2E(data);
    }
}

LogMessage AsyncLogger::createIndividualMessage(const TaskData& data) {
    LogMessage msg;
    std::memset(&msg, 0, sizeof(msg));

    msg.magic = LogMessage::MAGIC_NUMBER;
    msg.sequence = getNextSequence();
    msg.type = LogMessageType::INDIVIDUAL;

    strncpy(msg.data.individual.task_name, data.task_name.c_str(), 31);
    msg.data.individual.chain_id = data.chain_id;
    msg.data.individual.task_id = data.task_id;
    msg.data.individual.arrival_time_us = static_cast<double>(data.arrival_time_us);
    msg.data.individual.completion_time_us = static_cast<double>(data.completion_time_us);
    msg.data.individual.response_time_us = data.response_time_us;

    return msg;
}

LogMessage AsyncLogger::createMiddleMessage(const MiddleTaskData& data) {
    LogMessage msg;
    std::memset(&msg, 0, sizeof(msg));

    msg.magic = LogMessage::MAGIC_NUMBER;
    msg.sequence = getNextSequence();
    msg.type = LogMessageType::MIDDLE;

    strncpy(msg.data.middle.task_name, data.task_name.c_str(), 31);
    msg.data.middle.chain_id = data.chain_id;
    msg.data.middle.prev_task_id = data.prev_task_id;
    msg.data.middle.prev_arrival_time_us = static_cast<double>(data.prev_arrival_time_us);
    msg.data.middle.partial_response_time_us = data.partial_response_time_us;

    return msg;
}

LogMessage AsyncLogger::createE2EMessage(const E2EData& data) {
    LogMessage msg;
    std::memset(&msg, 0, sizeof(msg));

    msg.magic = LogMessage::MAGIC_NUMBER;
    msg.sequence = getNextSequence();
    msg.type = LogMessageType::E2E;

    strncpy(msg.data.e2e.task_name, data.task_name.c_str(), 31);
    msg.data.e2e.chain_id = data.chain_id;
    strncpy(msg.data.e2e.chain_type, data.chain_type.c_str(), 15);
    msg.data.e2e.chain_start_id = data.producer_task_id;
    msg.data.e2e.arrival_time_us = static_cast<double>(data.arrival_time_us);
    msg.data.e2e.completion_time_us = static_cast<double>(data.completion_time_us);
    msg.data.e2e.e2e_response_time_us = data.e2e_latency_us;

    return msg;
}

bool AsyncLogger::sendLogMessage(const LogMessage& message) {
    if (udp_socket_ < 0) return false;

    ssize_t sent = sendto(udp_socket_, &message, sizeof(message), 0,
                         (struct sockaddr*)&server_addr_, sizeof(server_addr_));
    // TODO: 이런 에러는 production에서도 보이게 하기
    if (sent != sizeof(message)) {
        DEBUG_LOG("UDP send failed: %s (sent %zd/%zu bytes)",
                 strerror(errno), sent, sizeof(message));
        return false;
    }

    return true;
}

void AsyncLogger::fallbackLogIndividual(const TaskData& data) {
    FILE* fp = getIndividualLogFile(data.chain_id);
    if (!fp) return;

    fprintf(fp, "%s,chain_id=%d,id=%lu,arrival_time_us=%.2f,end_time_us=%.2f,response_time_us=%.2f\n",
            data.task_name.c_str(),
            data.chain_id,
            data.task_id,
            static_cast<double>(data.arrival_time_us),
            static_cast<double>(data.completion_time_us),
            data.response_time_us);
    fflush(fp);
}

void AsyncLogger::fallbackLogMiddle(const MiddleTaskData& data) {
    FILE* fp = getMiddleLogFile(data.chain_id);
    if (!fp) return;

    fprintf(fp, "%s,prev_task_id=%lu,prev_arrival_time_us=%.2f,partial_response_time_us=%.2f\n",
            data.task_name.c_str(),
            data.prev_task_id,
            static_cast<double>(data.prev_arrival_time_us),
            data.partial_response_time_us);
    fflush(fp);
}

void AsyncLogger::fallbackLogE2E(const E2EData& data) {
    FILE* fp = getE2ELogFile(data.chain_id);
    if (!fp) return;

    fprintf(fp, "%s,chain_id=%d,chain_type=%s,producer_task_id=%lu,planner_task_id=%lu,"
               "arrival_time_us=%.2f,end_time_us=%.2f,e2e_response_time_us=%.2f\n",
            data.task_name.c_str(),
            data.chain_id,
            data.chain_type.c_str(),
            data.producer_task_id,
            data.planner_task_id,
            static_cast<double>(data.arrival_time_us),
            static_cast<double>(data.completion_time_us),
            data.e2e_latency_us);
    fflush(fp);
}

FILE* AsyncLogger::getIndividualLogFile(int chain_id) {
    auto it = individual_files_.find(chain_id);
    if (it != individual_files_.end()) {
        return it->second;
    }

    char filename[256];
    snprintf(filename, sizeof(filename), "%sindividual_response_chain_%d.txt",
            log_directory_.c_str(), chain_id);

    FILE* fp = fopen(filename, "a");
    if (!fp) {
        ERROR_LOG("Failed to open %s: %s", filename, strerror(errno));
        return nullptr;
    }

    individual_files_[chain_id] = fp;
    DEBUG_LOG("Opened individual log file: %s", filename);
    return fp;
}

FILE* AsyncLogger::getMiddleLogFile(int chain_id) {
    auto it = middle_files_.find(chain_id);
    if (it != middle_files_.end()) {
        return it->second;
    }

    char filename[256];
    snprintf(filename, sizeof(filename), "%smiddle_response_chain_%d.txt",
            log_directory_.c_str(), chain_id);

    FILE* fp = fopen(filename, "a");
    if (!fp) {
        ERROR_LOG("Failed to open %s: %s", filename, strerror(errno));
        return nullptr;
    }

    middle_files_[chain_id] = fp;
    DEBUG_LOG("Opened middle log file: %s", filename);
    return fp;
}

FILE* AsyncLogger::getE2ELogFile(int chain_id) {
    auto it = e2e_files_.find(chain_id);
    if (it != e2e_files_.end()) {
        return it->second;
    }

    char filename[256];
    snprintf(filename, sizeof(filename), "%se2e_response_chain_%d.txt",
            log_directory_.c_str(), chain_id);

    FILE* fp = fopen(filename, "a");
    if (!fp) {
        ERROR_LOG("Failed to open %s: %s", filename, strerror(errno));
        return nullptr;
    }

    e2e_files_[chain_id] = fp;
    DEBUG_LOG("Opened E2E log file: %s", filename);
    return fp;
}

void AsyncLogger::flush() {
    for (auto& pair : individual_files_) {
        if (pair.second) fflush(pair.second);
    }
    for (auto& pair : middle_files_) {
        if (pair.second) fflush(pair.second);
    }
    for (auto& pair : e2e_files_) {
        if (pair.second) fflush(pair.second);
    }
}

bool AsyncLogger::isReady() const {
    return initialized_;
}

void AsyncLogger::shutdown() {
    if (udp_socket_ >= 0) {
        close(udp_socket_);
        udp_socket_ = -1;
    }

    closeAllFiles();
    initialized_ = false;
    DEBUG_LOG("AsyncLogger shutdown complete");
}

void AsyncLogger::closeAllFiles() {
    for (auto& pair : individual_files_) {
        if (pair.second) {
            fclose(pair.second);
        }
    }
    individual_files_.clear();

    for (auto& pair : middle_files_) {
        if (pair.second) {
            fclose(pair.second);
        }
    }
    middle_files_.clear();

    for (auto& pair : e2e_files_) {
        if (pair.second) {
            fclose(pair.second);
        }
    }
    e2e_files_.clear();
}

uint32_t AsyncLogger::getNextSequence() {
    return sequence_counter_.fetch_add(1, std::memory_order_relaxed);
}
