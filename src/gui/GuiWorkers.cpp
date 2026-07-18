#include "gui/GuiWorkers.hpp"

#include <algorithm>
#include <exception>
#include <memory>
#include <utility>
#include <vector>

namespace lt
{

SnapshotWorker::SnapshotWorker(TargetBackendFactory target_factory)
    : target_factory_(std::move(target_factory))
{
}

SnapshotWorker::~SnapshotWorker()
{
    stop();
}

void SnapshotWorker::start()
{
    {
        std::lock_guard lock(mutex_);
        if (running_)
        {
            return;
        }

        running_ = true;
        refresh_requested_ = true;
    }

    worker_ = std::thread(&SnapshotWorker::run_loop, this);
}

void SnapshotWorker::stop()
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

void SnapshotWorker::set_refresh_ms(int refresh_ms)
{
    {
        std::lock_guard lock(mutex_);
        refresh_ms_ = std::clamp(refresh_ms, 250, 5000);
    }

    cv_.notify_all();
}

void SnapshotWorker::set_periodic_enabled(bool enabled)
{
    {
        std::lock_guard lock(mutex_);
        periodic_enabled_ = enabled;
    }

    cv_.notify_all();
}

void SnapshotWorker::request_refresh()
{
    {
        std::lock_guard lock(mutex_);
        refresh_requested_ = true;
    }

    cv_.notify_all();
}

bool SnapshotWorker::try_consume(SystemSnapshot& out, uint64_t& seen_generation)
{
    std::lock_guard lock(mutex_);
    if (!has_snapshot_ || generation_ == seen_generation)
    {
        return false;
    }

    out = latest_;
    seen_generation = generation_;
    return true;
}

SnapshotWorkerStatus SnapshotWorker::status() const
{
    std::lock_guard lock(mutex_);
    return SnapshotWorkerStatus{sampling_, has_snapshot_, generation_, last_error_};
}

void SnapshotWorker::run_loop()
{
    auto target = target_factory_();
    std::vector<ServiceUnit> cached_services;
    std::vector<StartupEntry> cached_startup;
    std::vector<SocketInfo> cached_connections;
    auto last_static = std::chrono::steady_clock::time_point::min();
    auto last_connections = std::chrono::steady_clock::time_point::min();

    while (true)
    {
        bool force_full = false;
        {
            std::unique_lock lock(mutex_);
            if (!running_)
            {
                break;
            }

            if (!refresh_requested_ && !periodic_enabled_)
            {
                cv_.wait(lock, [this] { return !running_ || refresh_requested_ || periodic_enabled_; });
            }
            else if (!refresh_requested_)
            {
                cv_.wait_for(lock, std::chrono::milliseconds(refresh_ms_), [this] {
                    return !running_ || refresh_requested_ || !periodic_enabled_;
                });
            }

            if (!running_)
            {
                break;
            }
            if (!refresh_requested_ && !periodic_enabled_)
            {
                continue;
            }

            force_full = refresh_requested_;
            refresh_requested_ = false;
            sampling_ = true;
        }

        try
        {
            auto const now = std::chrono::steady_clock::now();
            bool const collect_static = force_full || last_static == std::chrono::steady_clock::time_point::min() ||
                                        now - last_static >= std::chrono::seconds(15);
            bool const collect_connections = force_full ||
                                             last_connections == std::chrono::steady_clock::time_point::min() ||
                                             now - last_connections >= std::chrono::seconds(2);

            SampleOptions options;
            options.collect_services = collect_static;
            options.collect_startup = collect_static;
            options.collect_connections = collect_connections;

            auto snapshot = target->sample(options);
            if (collect_static)
            {
                cached_services = snapshot.services;
                cached_startup = snapshot.startup_entries;
                last_static = now;
            }
            else
            {
                snapshot.services = cached_services;
                snapshot.startup_entries = cached_startup;
            }

            if (collect_connections)
            {
                cached_connections = snapshot.connections;
                last_connections = now;
            }
            else
            {
                snapshot.connections = cached_connections;
            }

            {
                std::lock_guard lock(mutex_);
                latest_ = std::move(snapshot);
                has_snapshot_ = true;
                sampling_ = false;
                ++generation_;
                last_error_.clear();
            }
        }
        catch (std::exception const& error)
        {
            std::lock_guard lock(mutex_);
            sampling_ = false;
            last_error_ = error.what();
        }
        catch (...)
        {
            std::lock_guard lock(mutex_);
            sampling_ = false;
            last_error_ = "unknown sampler error";
        }
    }
}

ProcessDetailsWorker::ProcessDetailsWorker(TargetBackendFactory target_factory)
    : target_factory_(std::move(target_factory))
{
}

ProcessDetailsWorker::~ProcessDetailsWorker()
{
    stop();
}

void ProcessDetailsWorker::start()
{
    {
        std::lock_guard lock(mutex_);
        if (running_)
        {
            return;
        }

        running_ = true;
    }

    worker_ = std::thread(&ProcessDetailsWorker::run_loop, this);
}

void ProcessDetailsWorker::stop()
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

void ProcessDetailsWorker::request(Pid pid)
{
    {
        std::lock_guard lock(mutex_);
        requested_pid_ = pid;
        last_error_.clear();
    }

    cv_.notify_all();
}

bool ProcessDetailsWorker::try_consume(ProcessDetails& out, uint64_t& seen_generation)
{
    std::lock_guard lock(mutex_);
    if (!has_details_ || generation_ == seen_generation)
    {
        return false;
    }

    out = latest_;
    seen_generation = generation_;
    return true;
}

ProcessDetailsWorkerStatus ProcessDetailsWorker::status() const
{
    std::lock_guard lock(mutex_);
    return ProcessDetailsWorkerStatus{loading_, loading_pid_, has_details_, generation_, last_error_};
}

void ProcessDetailsWorker::run_loop()
{
    auto target = target_factory_();

    while (true)
    {
        Pid pid = 0;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this] { return !running_ || requested_pid_.has_value(); });
            if (!running_)
            {
                break;
            }

            pid = *requested_pid_;
            requested_pid_.reset();
            loading_ = true;
            loading_pid_ = pid;
        }

        try
        {
            auto details = target->read_process_details(pid);
            {
                std::lock_guard lock(mutex_);
                latest_ = std::move(details);
                has_details_ = true;
                loading_ = false;
                loading_pid_.reset();
                ++generation_;
                last_error_.clear();
            }
        }
        catch (std::exception const& error)
        {
            std::lock_guard lock(mutex_);
            loading_ = false;
            loading_pid_.reset();
            last_error_ = error.what();
        }
        catch (...)
        {
            std::lock_guard lock(mutex_);
            loading_ = false;
            loading_pid_.reset();
            last_error_ = "unknown process details error";
        }
    }
}

ServiceDetailsWorker::ServiceDetailsWorker(TargetBackendFactory target_factory)
    : target_factory_(std::move(target_factory))
{
}

ServiceDetailsWorker::~ServiceDetailsWorker()
{
    stop();
}

void ServiceDetailsWorker::start()
{
    {
        std::lock_guard lock(mutex_);
        if (running_)
        {
            return;
        }

        running_ = true;
    }

    worker_ = std::thread(&ServiceDetailsWorker::run_loop, this);
}

void ServiceDetailsWorker::stop()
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

void ServiceDetailsWorker::request(UnitName unit, std::string scope)
{
    {
        std::lock_guard lock(mutex_);
        requested_unit_ = std::move(unit);
        requested_scope_ = std::move(scope);
        last_error_.clear();
    }

    cv_.notify_all();
}

bool ServiceDetailsWorker::try_consume(ServiceDetails& out, uint64_t& seen_generation)
{
    std::lock_guard lock(mutex_);
    if (!has_details_ || generation_ == seen_generation)
    {
        return false;
    }

    out = latest_;
    seen_generation = generation_;
    return true;
}

ServiceDetailsWorkerStatus ServiceDetailsWorker::status() const
{
    std::lock_guard lock(mutex_);
    return ServiceDetailsWorkerStatus{
            loading_, loading_unit_, loading_scope_, has_details_, generation_, last_error_};
}

void ServiceDetailsWorker::run_loop()
{
    auto target = target_factory_();

    while (true)
    {
        UnitName unit;
        std::string scope = "system";
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this] { return !running_ || requested_unit_.has_value(); });
            if (!running_)
            {
                break;
            }

            unit = std::move(*requested_unit_);
            scope = std::move(requested_scope_);
            requested_unit_.reset();
            loading_ = true;
            loading_unit_ = unit;
            loading_scope_ = scope;
        }

        try
        {
            auto details = target->read_service_details(unit, scope);
            {
                std::lock_guard lock(mutex_);
                latest_ = std::move(details);
                has_details_ = true;
                loading_ = false;
                loading_unit_.reset();
                loading_scope_.reset();
                ++generation_;
                last_error_.clear();
            }
        }
        catch (std::exception const& error)
        {
            std::lock_guard lock(mutex_);
            loading_ = false;
            loading_unit_.reset();
            loading_scope_.reset();
            last_error_ = error.what();
        }
        catch (...)
        {
            std::lock_guard lock(mutex_);
            loading_ = false;
            loading_unit_.reset();
            loading_scope_.reset();
            last_error_ = "unknown service details error";
        }
    }
}

} // namespace lt
