#pragma once

#include <cerrno>
#include <optional>

#include <sys/eventfd.h>

namespace rialto::net {

inline bool signalEventFd(int fd) noexcept {
    int status;
    do {
        status = ::eventfd_write(fd, 1);
    } while (status == -1 && errno == EINTR);

    // A saturated nonblocking counter already has a notification pending.
    return status == 0 || errno == EAGAIN;
}

inline std::optional<eventfd_t> readEventFd(int fd) noexcept {
    eventfd_t notifications;
    int status;
    do {
        status = ::eventfd_read(fd, &notifications);
    } while (status == -1 && errno == EINTR);

    if (status == -1) {
        return std::nullopt;
    }
    return notifications;
}

} // namespace rialto::net
