#pragma once

#include "model/Snapshot.hpp"

#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>

namespace lt
{

void write_snapshot_wire(SystemSnapshot const& snapshot, std::ostream& out);
[[nodiscard]] std::string snapshot_wire_text(SystemSnapshot const& snapshot);
[[nodiscard]] std::optional<SystemSnapshot> parse_snapshot_wire(std::string_view input, std::string& error);

} // namespace lt
