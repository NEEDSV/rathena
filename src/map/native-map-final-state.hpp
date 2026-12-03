#pragma once

#include <string>
#include <unordered_map>

// Owned by the map server event loop. Only a final character save carries this ticket.
inline std::unordered_map<uint32, std::string> need_donation_armed;
