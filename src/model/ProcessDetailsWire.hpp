#pragma once

#include "model/Types.hpp"

#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>

namespace lt
{

inline constexpr std::string_view process_details_wire_flag = "--process-details-wire-v1";

void write_process_details_wire(ProcessDetails const& details, std::ostream& out);
[[nodiscard]] std::string process_details_wire_text(ProcessDetails const& details);
[[nodiscard]] std::optional<ProcessDetails> parse_process_details_wire(std::string_view input,
                                                                        std::string& error);

} // namespace lt
