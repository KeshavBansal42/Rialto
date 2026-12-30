#pragma once

#include <chrono>
#include <cstdint>

#include "rialto/net/framing.hpp"

namespace rialto {

int runFixedRateClient(int socket_fd, net::ReceiveBuffer& buffer,
                       std::chrono::microseconds interval, std::uint32_t order_count);

} // namespace rialto
