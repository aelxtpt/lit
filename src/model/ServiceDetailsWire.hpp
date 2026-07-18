#pragma once

#include "model/Types.hpp"

#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>

namespace lt
{

inline constexpr std::string_view service_details_wire_flag = "--service-details-wire-v1";

void write_service_details_wire(ServiceDetails const& details, std::ostream& out);
[[nodiscard]] std::string service_details_wire_text(ServiceDetails const& details);
[[nodiscard]] std::optional<ServiceDetails> parse_service_details_wire(std::string_view input,
                                                                       std::string& error);

} // namespace lt
