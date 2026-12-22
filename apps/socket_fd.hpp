#pragma once

#include <utility>

#include <unistd.h>

namespace rialto {

class SocketFd {
public:
    explicit SocketFd(int fd) noexcept : fd_(fd) {}

    ~SocketFd() noexcept {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }

    SocketFd(const SocketFd&) = delete;
    SocketFd& operator=(const SocketFd&) = delete;

    SocketFd(SocketFd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}

    SocketFd& operator=(SocketFd&& other) noexcept {
        if (this == &other) {
            return *this;
        }
        if (fd_ >= 0) {
            ::close(fd_);
        }
        fd_ = std::exchange(other.fd_, -1);
        return *this;
    }

    int get() const noexcept {
        return fd_;
    }

private:
    int fd_;
};

} // namespace rialto
