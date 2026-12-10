#include "net.hpp"

#include <functional>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

// Check the drawing portion of a D message.
bool valid_segment(const std::string& text) {
    if (text.size() > 80) {
        return false;
    }

    std::istringstream input(text);

    int x1, y1, x2, y2;
    int red, green, blue;
    int width;

    // A drawing segment must contain all eight integer values.
    if (!(input >> x1 >> y1 >> x2 >> y2>> red >> green >> blue >> width)) {
        return false;
    }

    // Skip any remaining whitespace and check for extra data.
    input >> std::ws;

    if (!input.eof()) {
        return false;
    }

    // Require the exact format used by our clients
    std::ostringstream expectedFormat;
    expectedFormat << x1 << ' ' << y1 << ' '<< x2 << ' ' << y2 << ' ' << red << ' ' << green << ' ' << blue << ' '<< width;

    if (text != expectedFormat.str()) {
        return false;
    }

    // The whiteboard is 1000 pixels wide and 700 pixels tall.
    if (x1 < 0 || x1 >= 1000 || x2 < 0 || x2 >= 1000) {
        return false;
    }

    if (y1 < 0 || y1 >= 700 || y2 < 0 || y2 >= 700) {
        return false;
    }

    // RGB color components range from 0 to 255.
    if (red < 0 || red > 255 || green < 0 || green > 255 || blue < 0 || blue > 255) {
        return false;
    }

    if (width < 1 || width > 30) {
        return false;
    }

    return true;
}

// Information stored for each connected TCP client.
struct Client {
    std::string name;
    unsigned id = 0;

    // Use the IP address from the client's TCP connection.
    sockaddr_in udpAddress{};
    bool udpReady = false;
};

// Shared server state.
struct Room {
    std::mutex mutex;

    // Each TCP socket identifies one connected client.
    std::map<Socket, Client> clients;

    Socket udpSocket = bad_socket;
    unsigned nextId = 1;

    unsigned long long canvas = 1;
    std::string mode = "TCP";

    // Store accepted drawing payloads for clients that join later.
    std::vector<std::string> drawing;

    // Send a TCP message to every client that has completed joining.
    void broadcast(char messageType, const std::string& messageText) {
        for (const auto& [clientSocket, client] : clients) {
            if (client.name.empty()) {
                continue;
            }

            if (!send_frame(clientSocket, messageType, messageText)) {
                // Wake the client's receiver thread so it can clean up.
                stop_socket(clientSocket);
            }
        }
    }

    // State messages contain the canvas ID and current drawing mode.
    std::string state() const {
        return std::to_string(canvas) + " " + mode;
    }

    void reset() {
        // A new ID makes delayed packets from the previous canvas invalid.
        ++canvas;
        drawing.clear();

        // Clients receive the new canvas state reliably over TCP.
        broadcast('M', state());
    }

    void draw(const std::string& payload, Socket senderSocket) {
        // Full drawing payload
        std::istringstream input(payload);

        unsigned long long packetCanvas;
        unsigned long long senderId;
        unsigned long long sequence;

        if (!(input >> packetCanvas >> senderId >> sequence)) {
            return;
        }

        // Ignore drawing packets from an old canvas.
        if (packetCanvas != canvas) {
            return;
        }

        // A client can only submit drawings under its assigned ID.
        if (senderId != clients.at(senderSocket).id) {
            return;
        }

        if (sequence < 1 || sequence > 100000) {
            return;
        }

        // Read the remaining drawing values, including the leading space.
        std::string segment;
        std::getline(input, segment);

        if (segment.empty() || segment[0] != ' ') {
            return;
        }

        if (!valid_segment(segment.substr(1))) {
            return;
        }

        // Limit the amount of drawing history held in memory.
        if (drawing.size() >= 100000) {
            bool sent = send_frame(senderSocket,'S',"Canvas full. Clear it to keep drawing.");
            if (!sent) {
                stop_socket(senderSocket);
            }
            return;
        }

        drawing.push_back(payload);

        // Include the sender in the broadcast.
        if (mode == "TCP") {
            broadcast('D', payload);
            return;
        }

        // UDP messages contain a type character followed by the payload.
        const std::string packet = "D" + payload;

        for (const auto& [clientSocket, client] : clients) {
            if (!client.udpReady) {
                continue;
            }

            // Send once: this application does not retry lost UDP drawings.
            int result = sendto(udpSocket,packet.data(),static_cast<int>(packet.size()),0,reinterpret_cast<const sockaddr*>(&client.udpAddress),sizeof(sockaddr_in));

            if (result < 0) {
                std::cerr << "UDP send failed for " << client.name << '\n';
            }
        }
    }
};

// One thread receives UDP drawing packets from all clients.
void receive_udp(Room& room) {
    while (true) {
        char buffer[512];
        sockaddr_in senderAddress{};

        // Winsock uses an int for the address length.
        int addressSize = sizeof(senderAddress);

        int bytesReceived = recvfrom(room.udpSocket,buffer,sizeof(buffer),0, reinterpret_cast<sockaddr*>(&senderAddress),&addressSize);

        // Require a type character and payload.
        if (bytesReceived < 2 || bytesReceived >= static_cast<int>(sizeof(buffer))) {
            continue;
        }

        if (buffer[0] != 'D') {
            continue;
        }

        std::lock_guard<std::mutex> lock(room.mutex);

        if (room.mode != "UDP") {
            continue;
        }

        // Match the sender's IP and port against a registered client.
        for (const auto& [clientSocket, client] : room.clients) {
            bool sameIP = client.udpAddress.sin_addr.s_addr == senderAddress.sin_addr.s_addr;

            bool samePort = client.udpAddress.sin_port == senderAddress.sin_port;

            if (client.udpReady && sameIP && samePort) {
                // Remove the initial D character before processing.
                std::string payload(buffer + 1, bytesReceived - 1);
                room.draw(payload, clientSocket);
                break;
            }
        }
    }
}

// Each connected TCP client runs this function in its own thread.
void serve(Room& room, Socket clientSocket, unsigned clientId) {
    char messageType;
    std::string messageText;
    std::string displayName;

    // The first TCP message must be a valid join request.
    bool receivedJoin = receive_frame(clientSocket, messageType, messageText);

    bool validJoin = receivedJoin && messageType == 'J' && !messageText.empty() && messageText.size() <= 24 && messageText.find_first_of("\r\n\t") == std::string::npos;

    if (validJoin) {
        // IDs distinguish clients that choose the same username.
        displayName = messageText + "#" + std::to_string(clientId);

        {
            std::lock_guard<std::mutex> lock(room.mutex);

            room.clients.at(clientSocket).name = displayName;

            // Send the assigned ID and current canvas state.
            bool sent = send_frame(clientSocket, 'I', std::to_string(clientId));

            if (sent) {
                sent = send_frame(clientSocket, 'M', room.state());
            }

            // History always uses TCP, even when live drawing uses UDP.
            for (const std::string& segment : room.drawing) {
                if (!sent) {
                    break;
                }

                sent = send_frame(clientSocket, 'H', segment);
            }

            if (!sent) {
                stop_socket(clientSocket);
            }

            room.broadcast('S', displayName + " joined");
        }

        // Wait for complete TCP messages from this client.
        while (receive_frame(clientSocket, messageType, messageText)) {
            std::lock_guard<std::mutex> lock(room.mutex);

            if (messageType == 'C') {
                // Chat must be nonempty, at most 2000 bytes, and contain no newline characters.
                if (messageText.empty() || messageText.size() > 2000 || messageText.find_first_of("\r\n") != std::string::npos) {
                    break;
                }

                room.broadcast('C', displayName + ": " + messageText);
            } else if (messageType == 'U') {
                // Register the UDP port reliably over TCP.
                unsigned short udpPort;

                try {
                    udpPort = parse_port(messageText);
                } catch (...) {
                    break;
                }

                Client& client = room.clients.at(clientSocket);
                bool duplicatePort = false;

                // Two clients on the same IP cannot register the same UDP endpoint
                for (const auto& [otherSocket, otherClient] : room.clients) {
                    bool sameIP = otherClient.udpAddress.sin_addr.s_addr == client.udpAddress.sin_addr.s_addr;

                    bool samePort = otherClient.udpAddress.sin_port == htons(udpPort);

                    if (otherSocket != clientSocket && otherClient.udpReady && sameIP && samePort) {
                        duplicatePort = true;
                        break;
                    }
                }

                if (duplicatePort) {
                    break;
                }

                // Socket addresses store ports in network byte order.
                client.udpAddress.sin_port = htons(udpPort);
                client.udpReady = true;

                if (!send_frame(clientSocket, 'R', "")) {
                    break;
                }
            } else if (messageType == 'W') {
                // The sender reports its total drawing count over TCP.
                std::istringstream report(messageText);

                unsigned long long packetCanvas;
                unsigned long long totalUpdates;

                if (!(report >> packetCanvas >> totalUpdates)) {
                    break;
                }

                if (totalUpdates > 100000) {
                    break;
                }

                report >> std::ws;

                if (!report.eof()) {
                    break;
                }

                if (packetCanvas == room.canvas) {
                    // Preserve the original canvas field and add the server-assigned sender ID to the report.
                    std::string canvasField = messageText.substr(0, messageText.find(' '));
                    std::string totalsMessage = canvasField + " " + std::to_string(clientId) + " " + std::to_string(totalUpdates);
                    room.broadcast('W', totalsMessage);
                }
            } else if (messageType == 'M') {
                if (messageText != "TCP" && messageText != "UDP") {
                    break;
                }

                if (messageText != room.mode) {
                    room.mode = messageText;
                    room.reset();

                    room.broadcast('S', displayName + " selected " + messageText + "; canvas cleared");
                }
            } else if (messageType == 'X') {
                // Clear requests must have an empty payload.
                if (!messageText.empty()) {
                    break;
                }

                room.reset();
            } else if (messageType == 'D') {
                // TCP drawing packets are only accepted in TCP mode.
                if (room.mode == "TCP") {
                    room.draw(messageText, clientSocket);
                }
            } else {
                // Disconnect clients that send unsupported message types.
                break;
            }
        }
    }

    // Remove this client while holding the lock so another threadcannot broadcast to its socket during cleanup.
    std::lock_guard<std::mutex> lock(room.mutex);

    room.clients.erase(clientSocket);
    close_socket(clientSocket);

    if (!displayName.empty()) {
        room.broadcast('S', displayName + " left");
    }
}

int main(int argc, char** argv) {
    try {
        Network network;

        // Command-line format:chat_server [PORT=5000] [IPv4=127.0.0.1]
        const char* portText = "5000";
        const char* bindIP = "127.0.0.1";

        if (argc > 1) {
            portText = argv[1];
        }

        if (argc > 2) {
            bindIP = argv[2];
        }

        unsigned short port = parse_port(portText);
        sockaddr_in serverAddress = address(bindIP, port);

        // Create the TCP listening socket.
        Socket listener = socket(AF_INET, SOCK_STREAM, 0);

        if (listener == bad_socket) {
            throw std::runtime_error("TCP socket failed");
        }

        // Bind selects the local IP and port.
        if (bind(listener, reinterpret_cast<sockaddr*>(&serverAddress), sizeof(serverAddress)) != 0) {
            throw std::runtime_error("Cannot listen on TCP; stop the old server " "or choose another port");
        }

        if (listen(listener, 16) != 0) {
            throw std::runtime_error("Cannot listen on TCP; stop the old server " "or choose another port");
        }

        Room room;

        // TCP and UDP can use the same numeric port because they are separate transport protocols.
        room.udpSocket = socket(AF_INET, SOCK_DGRAM, 0);

        if (room.udpSocket == bad_socket) {
            throw std::runtime_error("Cannot bind UDP port");
        }

        if (bind(room.udpSocket,reinterpret_cast<sockaddr*>(&serverAddress),sizeof(serverAddress)) != 0) {
            throw std::runtime_error("Cannot bind UDP port");
        }

        // Run the UDP receiver independently of the TCP accept loop.
        std::thread(receive_udp, std::ref(room)).detach();

        std::cout << "TCP and UDP listening on "  << bindIP << ':' << port << std::endl;

        while (true) {
            sockaddr_in clientAddress{};

            int addressSize = sizeof(clientAddress);

            // Wait for a new TCP connection.
            Socket clientSocket = accept(listener,reinterpret_cast<sockaddr*>(&clientAddress),&addressSize);

            if (clientSocket == bad_socket) {
                continue;
            }

            std::lock_guard<std::mutex> lock(room.mutex);

            // Limit the server to 32 connected clients.
            if (room.clients.size() >= 32) {
                close_socket(clientSocket);
                continue;
            }

            // Save the TCP peer's IP address. Its UDP port will be replaced when the client sends a U message.
            Client& client = room.clients[clientSocket];
            client.udpAddress = clientAddress;
            client.id = room.nextId;

            try {
                unsigned assignedId = room.nextId++;

                // A separate thread handles this client's TCP messages.
                std::thread(serve,std::ref(room),clientSocket,assignedId).detach();
            } catch (...) {
                // If a thread cannot be started, discard the connection.
                room.clients.erase(clientSocket);
                close_socket(clientSocket);
            }
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
