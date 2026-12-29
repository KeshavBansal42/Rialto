#pragma once

#include <cstdint>
#include <optional>

#include "rialto/net/framing.hpp"

namespace rialto {

int runInteractiveClient(int socket_fd, net::ReceiveBuffer& buffer, std::optional<std::uint32_t> tick_size_cents);

} // namespace rialto
