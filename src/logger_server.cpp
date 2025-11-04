/**
 * @file logger_server.cpp
 * @brief UDP Logger Server - Receives log messages and writes to CSV files
 *
 * This server receives LogMessage structs via UDP and writes them to CSV files:
 * - logs/individual_task_{task_name}.csv - Individual task response times
 * - logs/middle_task_{task_name}.csv - Middle task partial response times
 * - logs/e2e_chain_{chain_id}.csv - End-to-end latencies per chain
 *
 * Usage:
 *   logger-server [--port PORT] [--log-path PATH]
 *
 * Environment Variables:
 *   LOGGER_PORT      UDP port to listen on (default: 9999)
 *   LOG_BASE_PATH    Log directory (default: logs/)
 */

#include "loggers/AsyncLogger.h"
#include "core/DebugLog.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <signal.h>
#include <cstring>
#include <cstdio>
#include <map>
#include <string>
#include <atomic>
#include <sys/stat.h>

// Global state
static std::atomic<bool> g_running(true);
static int g_udp_socket = -1;

// File handles (lazy-open, with headers written once)
static std::map<std::string, FILE*> g_individual_files;  // key: task_name
static std::map<std::string, FILE*> g_middle_files;      // key: task_name
static std::map<int, FILE*> g_e2e_files;                 // key: chain_id

// Tracking for CSV headers
static std::map<std::string, bool> g_individual_headers_written;
static std::map<std::string, bool> g_middle_headers_written;
static std::map<int, bool> g_e2e_headers_written;

// Statistics
static uint64_t g_total_received = 0;
static uint64_t g_total_written = 0;
static uint64_t g_total_errors = 0;

// Configuration
static std::string g_log_base_path = "logs/";
static int g_port = 9999;

void signal_handler(int signum) {
    INFO_LOG("Received signal %d, shutting down...", signum);
    g_running = false;
}

void cleanup() {
    // Close all file handles
    for (auto& pair : g_individual_files) {
        if (pair.second) {
            fflush(pair.second);
            fclose(pair.second);
        }
    }
    g_individual_files.clear();

    for (auto& pair : g_middle_files) {
        if (pair.second) {
            fflush(pair.second);
            fclose(pair.second);
        }
    }
    g_middle_files.clear();

    for (auto& pair : g_e2e_files) {
        if (pair.second) {
            fflush(pair.second);
            fclose(pair.second);
        }
    }
    g_e2e_files.clear();

    if (g_udp_socket >= 0) {
        close(g_udp_socket);
        g_udp_socket = -1;
    }

    INFO_LOG("Logger server shutdown complete");
    INFO_LOG("Statistics - Received: %lu, Written: %lu, Errors: %lu",
            g_total_received, g_total_written, g_total_errors);
}

bool create_log_directory() {
    struct stat st;
    if (stat(g_log_base_path.c_str(), &st) != 0) {
        if (mkdir(g_log_base_path.c_str(), 0755) != 0) {
            ERROR_LOG("Failed to create log directory: %s", g_log_base_path.c_str());
            return false;
        }
        INFO_LOG("Created log directory: %s", g_log_base_path.c_str());
    }
    return true;
}

FILE* get_individual_file(const char* task_name) {
    std::string key(task_name);

    auto it = g_individual_files.find(key);
    if (it != g_individual_files.end()) {
        return it->second;
    }

    // Create new file
    char filename[512];
    snprintf(filename, sizeof(filename), "%sindividual_task_%s.csv",
            g_log_base_path.c_str(), task_name);

    FILE* fp = fopen(filename, "w");
    if (!fp) {
        ERROR_LOG("Failed to open %s: %s", filename, strerror(errno));
        return nullptr;
    }

    // Write CSV header
    fprintf(fp, "task_name,chain_id,task_id,arrival_time_us,completion_time_us,response_time_us\n");
    fflush(fp);

    g_individual_files[key] = fp;
    g_individual_headers_written[key] = true;

    INFO_LOG("Opened individual log: %s", filename);
    return fp;
}

FILE* get_middle_file(const char* task_name) {
    std::string key(task_name);

    auto it = g_middle_files.find(key);
    if (it != g_middle_files.end()) {
        return it->second;
    }

    // Create new file
    char filename[512];
    snprintf(filename, sizeof(filename), "%smiddle_task_%s.csv",
            g_log_base_path.c_str(), task_name);

    FILE* fp = fopen(filename, "w");
    if (!fp) {
        ERROR_LOG("Failed to open %s: %s", filename, strerror(errno));
        return nullptr;
    }

    // Write CSV header
    fprintf(fp, "task_name,chain_id,prev_task_id,prev_arrival_time_us,partial_response_time_us\n");
    fflush(fp);

    g_middle_files[key] = fp;
    g_middle_headers_written[key] = true;

    INFO_LOG("Opened middle log: %s", filename);
    return fp;
}

FILE* get_e2e_file(int chain_id) {
    auto it = g_e2e_files.find(chain_id);
    if (it != g_e2e_files.end()) {
        return it->second;
    }

    // Create new file
    char filename[512];
    snprintf(filename, sizeof(filename), "%se2e_chain_%d.csv",
            g_log_base_path.c_str(), chain_id);

    FILE* fp = fopen(filename, "w");
    if (!fp) {
        ERROR_LOG("Failed to open %s: %s", filename, strerror(errno));
        return nullptr;
    }

    // Write CSV header
    fprintf(fp, "task_name,chain_id,chain_type,chain_start_id,arrival_time_us,completion_time_us,e2e_latency_us\n");
    fflush(fp);

    g_e2e_files[chain_id] = fp;
    g_e2e_headers_written[chain_id] = true;

    INFO_LOG("Opened E2E log: %s", filename);
    return fp;
}

void process_individual_log(const LogMessage& msg) {
    FILE* fp = get_individual_file(msg.data.individual.task_name);
    if (!fp) {
        g_total_errors++;
        return;
    }

    fprintf(fp, "%s,%u,%lu,%.2f,%.2f,%.2f\n",
            msg.data.individual.task_name,
            msg.data.individual.chain_id,
            msg.data.individual.task_id,
            msg.data.individual.arrival_time_us,
            msg.data.individual.completion_time_us,
            msg.data.individual.response_time_us);

    fflush(fp);
    g_total_written++;
}

void process_middle_log(const LogMessage& msg) {
    FILE* fp = get_middle_file(msg.data.middle.task_name);
    if (!fp) {
        g_total_errors++;
        return;
    }

    fprintf(fp, "%s,%u,%lu,%.2f,%.2f\n",
            msg.data.middle.task_name,
            msg.data.middle.chain_id,
            msg.data.middle.prev_task_id,
            msg.data.middle.prev_arrival_time_us,
            msg.data.middle.partial_response_time_us);

    fflush(fp);
    g_total_written++;
}

void process_e2e_log(const LogMessage& msg) {
    FILE* fp = get_e2e_file(msg.data.e2e.chain_id);
    if (!fp) {
        g_total_errors++;
        return;
    }

    fprintf(fp, "%s,%u,%s,%lu,%.2f,%.2f,%.2f\n",
            msg.data.e2e.task_name,
            msg.data.e2e.chain_id,
            msg.data.e2e.chain_type,
            msg.data.e2e.chain_start_id,
            msg.data.e2e.arrival_time_us,
            msg.data.e2e.completion_time_us,
            msg.data.e2e.e2e_response_time_us);

    fflush(fp);
    g_total_written++;
}

// Debug print for E2E message (if --debug flag passed)
static bool g_debug_mode = false;

void set_debug_mode(bool enabled) {
    g_debug_mode = enabled;
}

void print_log_message(const LogMessage& msg) {
    if (!g_debug_mode) return;

    switch (msg.type) {
        case LogMessageType::INDIVIDUAL:
            printf("[DEBUG E2E] INDIVIDUAL - Task: %s, Chain: %u, ID: %lu\n",
                   msg.data.individual.task_name,
                   msg.data.individual.chain_id,
                   msg.data.individual.task_id);
            break;
        case LogMessageType::MIDDLE:
            printf("[DEBUG E2E] MIDDLE - Task: %s, Chain: %u, PrevID: %lu\n",
                   msg.data.middle.task_name,
                   msg.data.middle.chain_id,
                   msg.data.middle.prev_task_id);
            break;
        case LogMessageType::E2E:
            printf("[DEBUG E2E] E2E - Task: %s, Chain: %u, Type: %s, LatencyUS: %.2f\n",
                   msg.data.e2e.task_name,
                   msg.data.e2e.chain_id,
                   msg.data.e2e.chain_type,
                   msg.data.e2e.e2e_response_time_us);
            break;
        default:
            printf("[DEBUG E2E] UNKNOWN type: %u\n", static_cast<uint32_t>(msg.type));
            break;
    }
}

void process_log_message(const LogMessage& msg) {
    // Validate magic number
    if (msg.magic != LogMessage::MAGIC_NUMBER) {
        WARN_LOG("Invalid magic number: 0x%08X", msg.magic);
        g_total_errors++;
        return;
    }

    g_total_received++;

    // Debug print before processing
    print_log_message(msg);

    switch (msg.type) {
        case LogMessageType::INDIVIDUAL:
            process_individual_log(msg);
            break;

        case LogMessageType::MIDDLE:
            process_middle_log(msg);
            break;

        case LogMessageType::E2E:
            process_e2e_log(msg);
            break;

        default:
            WARN_LOG("Unknown log message type: %u", static_cast<uint32_t>(msg.type));
            g_total_errors++;
            break;
    }
}

bool init_udp_server() {
    // Create UDP socket
    g_udp_socket = socket(AF_INET, SOCK_DGRAM, 0);
    if (g_udp_socket < 0) {
        ERROR_LOG("Failed to create UDP socket: %s", strerror(errno));
        return false;
    }

    // Set socket options
    int optval = 1;
    setsockopt(g_udp_socket, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));

    // Bind to port
    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(g_port);

    if (bind(g_udp_socket, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        ERROR_LOG("Failed to bind to port %d: %s", g_port, strerror(errno));
        close(g_udp_socket);
        g_udp_socket = -1;
        return false;
    }

    INFO_LOG("UDP server listening on port %d", g_port);
    return true;
}

void run_server() {
    LogMessage msg;
    struct sockaddr_in client_addr;
    socklen_t client_len = sizeof(client_addr);

    INFO_LOG("Logger server started (Ctrl+C to stop)");

    while (g_running) {
        ssize_t received = recvfrom(g_udp_socket, &msg, sizeof(msg), 0,
                                    (struct sockaddr*)&client_addr, &client_len);

        if (received < 0) {
            if (errno == EINTR) continue;  // Interrupted by signal
            ERROR_LOG("recvfrom error: %s", strerror(errno));
            break;
        }

        if (received != sizeof(LogMessage)) {
            WARN_LOG("Received incomplete message: %zd bytes (expected %zu)",
                    received, sizeof(LogMessage));
            g_total_errors++;
            continue;
        }

        // Process message
        process_log_message(msg);

        // Periodic statistics (every 100 messages)
        if (g_total_received % 100 == 0) {
            DEBUG_LOG("Stats - Received: %lu, Written: %lu, Errors: %lu",
                     g_total_received, g_total_written, g_total_errors);
        }
    }
}

void print_usage(const char* program_name) {
    printf("Usage: %s [options]\n\n", program_name);
    printf("Options:\n");
    printf("  --port PORT          UDP port to listen on (default: 9999)\n");
    printf("  --log-path PATH      Log directory (default: logs/)\n");
    printf("  --debug              Enable debug output for all message types\n");
    printf("  -h, --help           Show this help message\n");
    printf("\n");
    printf("Environment Variables:\n");
    printf("  LOGGER_PORT          UDP port (same as --port)\n");
    printf("  LOG_BASE_PATH        Log directory (same as --log-path)\n");
}

int main(int argc, char* argv[]) {
    // Parse command line arguments
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            g_port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--log-path") == 0 && i + 1 < argc) {
            g_log_base_path = argv[++i];
        } else if (strcmp(argv[i], "--debug") == 0) {
            set_debug_mode(true);
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    // Override with environment variables if present
    const char* env_port = getenv("LOGGER_PORT");
    if (env_port) {
        g_port = atoi(env_port);
    }

    const char* env_log_path = getenv("LOG_BASE_PATH");
    if (env_log_path) {
        g_log_base_path = env_log_path;
    }

    // Ensure log path ends with '/'
    if (!g_log_base_path.empty() && g_log_base_path.back() != '/') {
        g_log_base_path += '/';
    }

    // Print banner
#ifdef BUILD_TYPE_DEBUG
    printf("=== Logger Server (DEBUG MODE) ===\n");
#else
    printf("=== Logger Server (PRODUCTION MODE) ===\n");
#endif
    printf("Port: %d\n", g_port);
    printf("Log Path: %s\n", g_log_base_path.c_str());
    printf("\n");

    // Setup signal handlers
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    // Create log directory
    if (!create_log_directory()) {
        return 1;
    }

    // Initialize UDP server
    if (!init_udp_server()) {
        return 1;
    }

    // Run server loop
    run_server();

    // Cleanup
    cleanup();

    return 0;
}
