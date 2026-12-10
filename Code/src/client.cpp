#include "net.hpp"

#include <atomic>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

int main(int argc, char** argv) {
    // Username not provided error throw
    if (argc < 2) {
        std::cerr << "Usage: chat_client USERNAME [IPv4=127.0.0.1] [PORT=5000]\n";
        return 1;
    }

    try {
        // Initialize networking
        Network network;

        // Read and validate the username
        std::string username = argv[1];

        if (username.empty() || username.size() > 24 || username.find_first_of("\r\n\t") != std::string::npos) {
            throw std::runtime_error("Username must be 1-24 bytes without tabs/newlines");
        }

        // Default to a server running on this computer at port 5000.
        const char* serverIP = "127.0.0.1";
        const char* serverPort = "5000";

        // If server given 
        if (argc > 2) { serverIP = argv[2];}

        // If port given
        if (argc > 3) { serverPort = argv[3];}

        auto serverAddress = address(serverIP, parse_port(serverPort));

        // IPv4 TCP socket
        Socket clientSocket = socket(AF_INET, SOCK_STREAM, 0);

        if (clientSocket == bad_socket) {
            throw std::runtime_error("socket failed");
        }

        // Connect to the server.
        if (connect(clientSocket,reinterpret_cast<sockaddr*>(&serverAddress),sizeof(serverAddress)) != 0) {
            close_socket(clientSocket);
            throw std::runtime_error("Cannot connect; start server and check IP/port");
        }

        // 'J' identifies a join message containing username.
        if (!send_frame(clientSocket, 'J', username)) {
            close_socket(clientSocket);
            throw std::runtime_error("Could not send join message");
        }

        std::atomic<bool> connected{true};

        std::cout << "Connected. Enter messages; /quit exits.\n";

        // Receive messages in a separate thread so incoming messages can appear while the main thread waits for keyboard input.
        std::thread receiver([&] {
            char messageType;
            std::string messageText;

            while (receive_frame(clientSocket, messageType, messageText)) {
                if (messageType == 'C') {
                    // Chat message.
                    std::cout << messageText << std::endl;
                } else if (messageType == 'S') {
                    // Server notification.
                    std::cout << "[system] " << messageText << std::endl;
                }
            }

            connected = false;

            std::cout << "Disconnected. Press Enter to exit.\n"<< std::flush;
        });

        // Read keyboard input and send chat messages.
        std::string message;

        while (connected) {
            if (!std::getline(std::cin, message)) {
                break;
            }

            if (!connected || message == "/quit") {
                break;
            }

            if (message.empty()) {
                continue;
            }

            if (message.size() > 2000) {
                std::cout << "Maximum message: 2000 bytes\n";
                continue;
            }

            // 'C' identifies a chat message.
            if (!send_frame(clientSocket, 'C', message)) {
                break;
            }
        }

        stop_socket(clientSocket);

        // Wait for the receiver to finish before closing the socket.
        receiver.join();
        close_socket(clientSocket);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }

    return 0;
}
