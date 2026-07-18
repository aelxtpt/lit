#include "gui/GuiHostnameResolver.hpp"

#include <arpa/inet.h>
#include <cstring>
#include <netdb.h>
#include <netinet/in.h>

namespace lt
{

bool is_wildcard_address(std::string_view address)
{
    return address.empty() || address == "0.0.0.0" || address == "::" ||
           address == "0000:0000:0000:0000:0000:0000:0000:0000";
}

std::optional<std::string> reverse_lookup_address(std::string const& address)
{
    if (is_wildcard_address(address))
    {
        return std::nullopt;
    }

    sockaddr_storage storage{};
    socklen_t length = 0;
    if (sockaddr_in addr4{}; inet_pton(AF_INET, address.c_str(), &addr4.sin_addr) == 1)
    {
        addr4.sin_family = AF_INET;
        std::memcpy(&storage, &addr4, sizeof(addr4));
        length = sizeof(addr4);
    }
    else if (sockaddr_in6 addr6{}; inet_pton(AF_INET6, address.c_str(), &addr6.sin6_addr) == 1)
    {
        addr6.sin6_family = AF_INET6;
        std::memcpy(&storage, &addr6, sizeof(addr6));
        length = sizeof(addr6);
    }
    else
    {
        return std::nullopt;
    }

    char host[NI_MAXHOST]{};
    int const rc = getnameinfo(
            reinterpret_cast<sockaddr const*>(&storage), length, host, sizeof(host), nullptr, 0, NI_NAMEREQD);
    if (rc != 0 || host[0] == '\0' || address == host)
    {
        return std::nullopt;
    }

    return std::string(host);
}

HostnameResolver::~HostnameResolver()
{
    stop();
}

void HostnameResolver::start()
{
    {
        std::lock_guard lock(mutex_);
        if (running_)
        {
            return;
        }

        running_ = true;
    }

    worker_ = std::thread(&HostnameResolver::run_loop, this);
}

void HostnameResolver::stop()
{
    {
        std::lock_guard lock(mutex_);
        if (!running_)
        {
            return;
        }

        running_ = false;
    }

    cv_.notify_all();
    if (worker_.joinable())
    {
        worker_.join();
    }
}

void HostnameResolver::request(std::vector<std::string> const& addresses)
{
    bool added = false;
    {
        std::lock_guard lock(mutex_);
        for (auto const& address : addresses)
        {
            if (is_wildcard_address(address) || cache_.contains(address) || pending_.contains(address))
            {
                continue;
            }

            pending_.insert(address);
            requested_.push_back(address);
            added = true;
        }
    }

    if (added)
    {
        cv_.notify_all();
    }
}

std::optional<std::string> HostnameResolver::host_for(std::string const& address) const
{
    std::lock_guard lock(mutex_);
    auto const it = cache_.find(address);
    if (it == cache_.end() || it->second.empty())
    {
        return std::nullopt;
    }

    return it->second;
}

void HostnameResolver::run_loop()
{
    while (true)
    {
        std::vector<std::string> addresses;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this] { return !running_ || !requested_.empty(); });
            if (!running_)
            {
                break;
            }

            addresses.swap(requested_);
        }

        for (auto const& address : addresses)
        {
            auto const host = reverse_lookup_address(address).value_or("");
            std::lock_guard lock(mutex_);
            cache_[address] = host;
            pending_.erase(address);
        }
    }
}

} // namespace lt
