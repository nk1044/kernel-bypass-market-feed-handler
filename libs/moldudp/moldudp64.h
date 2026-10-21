#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace moldudp {

constexpr std::size_t HEADER_SIZE = 20;
constexpr std::size_t SESSION_SIZE = 10;
constexpr std::size_t MAX_PACKET_SIZE = 1452;
constexpr uint16_t HEARTBEAT_COUNT = 0;
constexpr uint16_t END_OF_SESSION_COUNT = 0xFFFF;

std::vector<uint8_t> buildMoldPacket(
    const std::string& session,
    uint64_t sequenceNumber,
    const std::vector<std::vector<uint8_t>>& messages
);

}