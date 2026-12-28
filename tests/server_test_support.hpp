#pragma once

#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include "socket_fd.hpp"

namespace rialto::test {

class ServerProcess {
public:
    explicit ServerProcess(const char* path, bool capture_stderr = false,
                           std::initializer_list<const char*> arguments = {})
        : output_(std::tmpfile()), errors_(capture_stderr ? std::tmpfile() : nullptr) {
        if (!output_ || (capture_stderr && !errors_)) {
            std::perror("tmpfile");
            return;
        }

        std::vector<char*> argv{const_cast<char*>(path)};
        for (const auto* argument : arguments) {
            argv.push_back(const_cast<char*>(argument));
        }
        argv.push_back(nullptr);

        pid_ = ::fork();
        if (pid_ == -1) {
            std::perror("fork");
        } else if (pid_ == 0) {
            const int output_fd = ::fileno(output_);
            const int error_fd = errors_ ? ::fileno(errors_) : -1;
            if (::dup2(output_fd, STDOUT_FILENO) != -1 &&
                (!errors_ || ::dup2(error_fd, STDERR_FILENO) != -1)) {
                if (output_fd > STDERR_FILENO) {
                    ::close(output_fd);
                }
                if (error_fd > STDERR_FILENO) {
                    ::close(error_fd);
                }
                ::execv(path, argv.data());
                std::perror("execv rialto_server");
            } else {
                std::perror("dup2");
            }
            ::_exit(1);
        }
    }

    ServerProcess(const ServerProcess&) = delete;
    ServerProcess& operator=(const ServerProcess&) = delete;

    ~ServerProcess() {
        if (pid_ > 0) {
            ::kill(pid_, SIGKILL);
            while (::waitpid(pid_, nullptr, 0) == -1 && errno == EINTR) {
            }
        }
        if (output_) {
            std::fclose(output_);
        }
        if (errors_) {
            std::fclose(errors_);
        }
    }

    std::string readOutput() const {
        return readLog(output_);
    }

    std::string readErrors() const {
        return readLog(errors_);
    }

    bool waitForStartup() {
        using namespace std::chrono_literals;
        const auto deadline = std::chrono::steady_clock::now() + 2s;
        while (pid_ > 0 && std::chrono::steady_clock::now() < deadline) {
            if (readOutput().starts_with("Listening on 127.0.0.1:9000\n")) {
                return true;
            }
            pollExit();
            std::this_thread::sleep_for(10ms);
        }
        return false;
    }

    bool interrupt() const {
        return pid_ > 0 && ::kill(pid_, SIGINT) == 0;
    }

    bool waitForSuccessfulExit() {
        return waitForExitWithStatus(0);
    }

    bool waitForExitWithStatus(int code) {
        using namespace std::chrono_literals;
        const auto deadline = std::chrono::steady_clock::now() + 3s;
        while (pid_ > 0 && std::chrono::steady_clock::now() < deadline) {
            pollExit();
            if (pid_ > 0) {
                std::this_thread::sleep_for(10ms);
            }
        }
        return status_ && WIFEXITED(*status_) && WEXITSTATUS(*status_) == code;
    }

private:
    static std::string readLog(std::FILE* log) {
        std::string output;
        if (!log) {
            return output;
        }

        std::array<char, 4096> chunk;
        off_t offset = 0;
        while (true) {
            const auto count = ::pread(::fileno(log), chunk.data(), chunk.size(), offset);
            if (count == -1 && errno == EINTR) {
                continue;
            }
            if (count <= 0) {
                return output;
            }
            output.append(chunk.data(), static_cast<std::size_t>(count));
            offset += count;
        }
    }

    void pollExit() {
        int status = 0;
        const auto exited = ::waitpid(pid_, &status, WNOHANG);
        if (exited == pid_) {
            pid_ = -1;
            status_ = status;
        } else if (exited == -1 && errno == ECHILD) {
            pid_ = -1;
        }
    }

    std::FILE* output_;
    std::FILE* errors_;
    pid_t pid_ = -1;
    std::optional<int> status_;
};

inline SocketFd connectClient(std::optional<int> receive_buffer = std::nullopt) {
    SocketFd client(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (client.get() == -1) {
        std::perror("socket");
        return client;
    }
    if (receive_buffer && ::setsockopt(client.get(), SOL_SOCKET, SO_RCVBUF,
                                       &*receive_buffer, sizeof(*receive_buffer)) == -1) {
        std::perror("setsockopt SO_RCVBUF");
        return SocketFd(-1);
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(9000);
    if (::connect(client.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == -1) {
        std::perror("connect");
        return SocketFd(-1);
    }
    return client;
}

inline bool waitForInput(int fd) {
    pollfd watched{fd, POLLIN, 0};
    int ready;
    do {
        ready = ::poll(&watched, 1, 2000);
    } while (ready == -1 && errno == EINTR);
    return ready == 1;
}

inline bool readBytes(int fd, std::span<std::uint8_t> bytes) {
    while (!bytes.empty()) {
        if (!waitForInput(fd)) {
            return false;
        }
        const auto count = ::read(fd, bytes.data(), bytes.size());
        if (count == -1 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            return false;
        }
        bytes = bytes.subspan(static_cast<std::size_t>(count));
    }
    return true;
}

template <std::size_t Size>
bool expectBytes(int fd, const std::array<std::uint8_t, Size>& expected) {
    std::array<std::uint8_t, Size> actual;
    return readBytes(fd, actual) && actual == expected;
}

inline bool expectEof(int fd) {
    char extra;
    return waitForInput(fd) && ::read(fd, &extra, 1) == 0;
}

} // namespace rialto::test
