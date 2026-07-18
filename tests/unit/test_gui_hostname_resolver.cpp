#include "Test.hpp"
#include "gui/GuiHostnameResolver.hpp"

namespace lt::test
{
namespace
{

void wildcard_detection_handles_empty_and_unspecified_addresses()
{
    require(is_wildcard_address(""), "empty address should be wildcard");
    require(is_wildcard_address("0.0.0.0"), "IPv4 unspecified address should be wildcard");
    require(is_wildcard_address("::"), "IPv6 unspecified address should be wildcard");
    require(is_wildcard_address("0000:0000:0000:0000:0000:0000:0000:0000"),
            "expanded IPv6 unspecified address should be wildcard");
    require(!is_wildcard_address("127.0.0.1"), "loopback should not be wildcard");
}

void reverse_lookup_rejects_invalid_or_wildcard_addresses()
{
    require(!reverse_lookup_address("not-an-address"), "invalid address should not resolve");
    require(!reverse_lookup_address("0.0.0.0"), "wildcard address should not resolve");
}

} // namespace

void gui_hostname_resolver_tests(std::vector<Case>& cases)
{
    cases.push_back({"gui hostname resolver detects wildcards", wildcard_detection_handles_empty_and_unspecified_addresses});
    cases.push_back({"gui hostname resolver rejects invalid addresses", reverse_lookup_rejects_invalid_or_wildcard_addresses});
}

} // namespace lt::test
