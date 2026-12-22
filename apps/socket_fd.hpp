#pragma once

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

    int get() const noexcept {
        return fd_;
    }

private:
    int fd_;
};

} // namespace rialto
