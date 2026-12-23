#pragma once

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <span>

#include <sys/socket.h>

namespace rialto::net {

inline bool sendAll(int socket_fd, std::span<const std::uint8_t> bytes) {
    std::size_t sent_bytes = 0;
    while (sent_bytes < bytes.size()) {
        const auto sent = ::send(socket_fd, bytes.data() + sent_bytes, bytes.size() - sent_bytes,
                                 MSG_NOSIGNAL);
        if (sent == -1) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("send");
            return false;
        }
        if (sent == 0) {
            std::cerr << "send made no progress\n";
            return false;
        }
        sent_bytes += static_cast<std::size_t>(sent);
    }
    return true;
}

} // namespace rialto::net
