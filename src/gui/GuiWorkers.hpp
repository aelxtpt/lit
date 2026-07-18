#pragma once

#include "gui/GuiTarget.hpp"
#include "model/Snapshot.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace lt
{

struct SnapshotWorkerStatus
{
    bool sampling = false;
    bool has_snapshot = false;
    uint64_t generation = 0;
    std::string last_error;
};

class SnapshotWorker
{
public:
    explicit SnapshotWorker(TargetBackendFactory target_factory = make_target_backend_factory(GuiTargetConfig{}));
    ~SnapshotWorker();

    void start();
    void stop();
    void set_refresh_ms(int refresh_ms);
    void set_periodic_enabled(bool enabled);
    void request_refresh();

    [[nodiscard]] bool try_consume(SystemSnapshot& out, uint64_t& seen_generation);
    [[nodiscard]] SnapshotWorkerStatus status() const;

private:
    void run_loop();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    TargetBackendFactory target_factory_;
    SystemSnapshot latest_;
    uint64_t generation_ = 0;
    int refresh_ms_ = 1000;
    bool running_ = false;
    bool periodic_enabled_ = true;
    bool refresh_requested_ = false;
    bool sampling_ = false;
    bool has_snapshot_ = false;
    std::string last_error_;
};

struct ProcessDetailsWorkerStatus
{
    bool loading = false;
    std::optional<Pid> loading_pid;
    bool has_details = false;
    uint64_t generation = 0;
    std::string last_error;
};

class ProcessDetailsWorker
{
public:
    explicit ProcessDetailsWorker(TargetBackendFactory target_factory = make_target_backend_factory(GuiTargetConfig{}));
    ~ProcessDetailsWorker();

    void start();
    void stop();
    void request(Pid pid);

    [[nodiscard]] bool try_consume(ProcessDetails& out, uint64_t& seen_generation);
    [[nodiscard]] ProcessDetailsWorkerStatus status() const;

private:
    void run_loop();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    TargetBackendFactory target_factory_;
    std::optional<Pid> requested_pid_;
    std::optional<Pid> loading_pid_;
    ProcessDetails latest_;
    uint64_t generation_ = 0;
    bool running_ = false;
    bool loading_ = false;
    bool has_details_ = false;
    std::string last_error_;
};

struct ServiceDetailsWorkerStatus
{
    bool loading = false;
    std::optional<UnitName> loading_unit;
    std::optional<std::string> loading_scope;
    bool has_details = false;
    uint64_t generation = 0;
    std::string last_error;
};

class ServiceDetailsWorker
{
public:
    explicit ServiceDetailsWorker(TargetBackendFactory target_factory = make_target_backend_factory(GuiTargetConfig{}));
    ~ServiceDetailsWorker();

    void start();
    void stop();
    void request(UnitName unit, std::string scope);

    [[nodiscard]] bool try_consume(ServiceDetails& out, uint64_t& seen_generation);
    [[nodiscard]] ServiceDetailsWorkerStatus status() const;

private:
    void run_loop();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    TargetBackendFactory target_factory_;
    std::optional<UnitName> requested_unit_;
    std::string requested_scope_ = "system";
    std::optional<UnitName> loading_unit_;
    std::optional<std::string> loading_scope_;
    ServiceDetails latest_;
    uint64_t generation_ = 0;
    bool running_ = false;
    bool loading_ = false;
    bool has_details_ = false;
    std::string last_error_;
};

} // namespace lt
