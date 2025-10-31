#pragma once

#include "interfaces/ICommunicator.h"
#include "core/TaskConfig.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <map>
#include <string>

/**
 * @brief UDP-based non-blocking communication implementation
 *
 * Provides non-blocking UDP communication for real-time task data exchange,
 * compatible with the original C system's producer-consumer pattern.
 */
class UDPCommunicator : public ICommunicator {
private:
    // Configuration
    CommunicationConfig config_;

    // Socket management
    int send_socket_;
    int receive_socket_;
    std::map<std::string, struct sockaddr_in> target_addresses_;
    struct sockaddr_in local_address_;

    // State
    bool initialized_;
    size_t mtu_;

    // Address resolution cache
    std::map<std::string, std::pair<std::string, int>> service_cache_;

public:
    UDPCommunicator();
    virtual ~UDPCommunicator();

    // ICommunicator interface implementation
    bool initialize(const CommunicationConfig& config) override;
    bool send(const std::string& target, const void* data, size_t size) override;
    bool receive(const std::string& source, void* buffer, size_t& size) override;
    bool poll(const std::string& source, int timeout_ms = 0) override;
    bool isReady() const override;
    size_t getMTU() const override;
    void shutdown() override;

private:
    /**
     * @brief Create and configure UDP socket
     * @param is_sender true for send socket, false for receive socket
     * @return Socket file descriptor, -1 on error
     */
    int createUDPSocket(bool is_sender);

    /**
     * @brief Resolve service address to host:port
     * @param service Service string (e.g., "planner-service:5558")
     * @param host Output host string
     * @param port Output port number
     * @return true if resolution successful
     */
    bool resolveServiceAddress(const std::string& service, std::string& host, int& port);

    /**
     * @brief Create sockaddr_in from host and port
     * @param host Host string (IP or hostname)
     * @param port Port number
     * @param addr Output sockaddr_in structure
     * @return true if creation successful
     */
    bool createSockAddr(const std::string& host, int port, struct sockaddr_in& addr);

    /**
     * @brief Setup socket options for real-time performance
     * @param socket_fd Socket file descriptor
     * @return true on success
     */
    bool setupSocketOptions(int socket_fd);

    /**
     * @brief Bind receive socket to local address
     * @return true on success
     */
    bool bindReceiveSocket();

    /**
     * @brief Register all target addresses from configuration
     * @return true if all targets registered successfully
     */
    bool registerTargetAddresses();

    /**
     * @brief Get target address for service name
     * @param target Target service name
     * @return Pointer to sockaddr_in, nullptr if not found
     */
    const struct sockaddr_in* getTargetAddress(const std::string& target);

    /**
     * @brief Set socket to non-blocking mode
     * @param socket_fd Socket file descriptor
     * @return true on success
     */
    bool setNonBlocking(int socket_fd);

    /**
     * @brief Optimize UDP buffer sizes
     * @param socket_fd Socket file descriptor
     * @return true on success
     */
    bool optimizeBufferSizes(int socket_fd);
};