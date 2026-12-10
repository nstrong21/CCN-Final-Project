#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

// Windows socket types and shared networking helpers.

#include <winsock2.h>
#include <ws2tcpip.h>

using Socket = SOCKET;
constexpr Socket bad_socket = INVALID_SOCKET;

// Release the socket handle after communication has finished.
inline void close_socket(Socket socket) {
    closesocket(socket);
}

// Stop sending and receiving.
inline void stop_socket(Socket socket) {
    shutdown(socket, SD_BOTH);
}

// Windows requires Winsock initialization before sockets can be used.
struct Network {
    Network() {
        WSADATA networkData;

        int result = WSAStartup(MAKEWORD(2, 2),&networkData);

        if (result != 0) {
            throw std::runtime_error("WSAStartup failed");
        }
    }

    // Automatically clean up Winsock when this object leaves scope.
    ~Network() {
        WSACleanup();
    }
};

// Send or receive exactly byteCount bytes on a blocking TCP socket.
inline bool transfer(Socket socket, char* data, int byteCount, bool writing) {
    int bytesRemaining = byteCount;

    while (bytesRemaining > 0) {
        int bytesTransferred;

        if (writing) {
            bytesTransferred = static_cast<int>(send(socket, data, bytesRemaining, 0));
        } else {
            bytesTransferred = static_cast<int>(recv(socket, data, bytesRemaining, 0));
        }

        if (bytesTransferred <= 0) {
            // An interrupted system call can be retried.
            bool interrupted = bytesTransferred < 0 && WSAGetLastError() == WSAEINTR;

            if (interrupted) {
                continue;
            }

            return false;
        }

        // Move past the bytes already handled.
        data += bytesTransferred;
        bytesRemaining -= bytesTransferred;
    }

    return true;
}

// Maximum payload size, including the one-byte message type.
constexpr std::uint32_t max_payload = 4096;

// Send one application message over TCP.
inline bool send_frame(Socket socket,char messageType,const std::string& messageText) {
    if (messageText.size() > max_payload - 1) {
        return false;
    }

    // Start the payload with one character identifying the message type.
    std::string payload(1, messageType);
    payload += messageText;

    // Convert the length to network byte order 
    std::uint32_t networkLength = htonl(static_cast<std::uint32_t>(payload.size()));

    // Send the fixed-size length header.
    if (!transfer(socket,reinterpret_cast<char*>(&networkLength),4,true)) {
        return false;
    }

    // Then send the type byte and message text.
    return transfer(socket, payload.data(),static_cast<int>(payload.size()),true);
}

// Receive one complete application message.
inline bool receive_frame(Socket socket,char& messageType,std::string& messageText) {
    std::uint32_t networkLength;

    // Read exactly four bytes for the length header.
    if (!transfer(socket,reinterpret_cast<char*>(&networkLength),4,false)) {
        return false;
    }

    // Convert network byte order back to this computer's byte order.
    std::uint32_t payloadLength = ntohl(networkLength);

    // Reject oversized payloads before allocating memory.
    if (payloadLength < 1 || payloadLength > max_payload) {
        return false;
    }

    // Allocate enough space to receive the complete payload.
    std::string payload(payloadLength, '\0');

    if (!transfer(socket,payload.data(),static_cast<int>(payloadLength),false)) {
        return false;
    }

    // Separate the first byte from the remaining message text.
    messageType = payload[0];
    messageText = payload.substr(1);

    return true;
}

// Convert port text, such as "5000", into a numeric port.
inline unsigned short parse_port(const std::string& portText) {
    std::size_t charactersUsed;
    int port = std::stoi(portText, &charactersUsed);

    if (charactersUsed != portText.size() ||port < 1 ||port > 65535) {
        throw std::runtime_error("Invalid port");
    }

    return static_cast<unsigned short>(port);
}

// Build an IPv4 socket address
inline sockaddr_in address(const char* ip, unsigned short port) {
    // Zero-initialize the structure before filling in its fields.
    sockaddr_in socketAddress{};

    socketAddress.sin_family = AF_INET;

    // Store the 16-bit port in network byte order.
    socketAddress.sin_port = htons(port);

    // Convert the IPv4 text into its binary address representation.
    int result = inet_pton(AF_INET,ip,&socketAddress.sin_addr);

    if (result != 1) {
        throw std::runtime_error("Use a numeric IPv4 address");
    }

    return socketAddress;
}
