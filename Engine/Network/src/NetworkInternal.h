#pragma once
#include "Nexora/Network/SocketProvider.h"
namespace nexora::network::detail {
std::optional<SocketEndpoint> NormalizeEndpoint(const SocketEndpoint &endpoint);
}
