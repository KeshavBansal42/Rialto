#pragma once

#include "rialto/net/framing.hpp"

namespace rialto {

int runInteractiveClient(int socket_fd, net::ReceiveBuffer& buffer);

} // namespace rialto
