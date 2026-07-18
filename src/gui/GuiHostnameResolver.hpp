#pragma once

#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace lt
{

[[nodiscard]] bool is_wildcard_address(std::string_view address);
[[nodiscard]] std::optional<std::string> reverse_lookup_address(std::string const& address);

class HostnameResolver
{
public:
    ~HostnameResolver();

    void start();
    void stop();
    void request(std::vector<std::string> const& addresses);

    [[nodiscard]] std::optional<std::string> host_for(std::string const& address) const;

private:
    void run_loop();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    std::unordered_map<std::string, std::string> cache_;
    std::unordered_set<std::string> pending_;
    std::vector<std::string> requested_;
    bool running_ = false;
};

} // namespace lt
