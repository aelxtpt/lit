#pragma once

#include "gui/GuiTarget.hpp"
#include "target/TargetBackend.hpp"

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace lt
{

enum class ProcessAction
{
    terminate,
    kill,
    terminate_tree,
    kill_tree,
    terminate_group,
    kill_group,
    stop,
    resume,
    freeze_cgroup,
    thaw_cgroup,
    set_priority,
    set_affinity,
};

struct ProcessActionRequest
{
    ProcessAction action = ProcessAction::terminate;
    Pid pid = 0;
    int nice = 0;
    std::vector<int> cpus;
};

struct ProcessActionWorkerStatus
{
    bool running = false;
    std::optional<Pid> pid;
    std::optional<ProcessAction> action;
    bool has_result = false;
    uint64_t generation = 0;
    ActionResult last_result;
};

class ProcessActionWorker
{
public:
    explicit ProcessActionWorker(TargetBackendFactory target_factory = make_target_backend_factory(GuiTargetConfig{}));
    ~ProcessActionWorker();

    void start();
    void stop();
    void request(ProcessActionRequest request);

    [[nodiscard]] bool try_consume(ActionResult& out, uint64_t& seen_generation);
    [[nodiscard]] ProcessActionWorkerStatus status() const;

private:
    void run_loop();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    TargetBackendFactory target_factory_;
    std::optional<ProcessActionRequest> requested_action_;
    std::optional<ProcessAction> executing_action_;
    std::optional<Pid> executing_pid_;
    ActionResult last_result_;
    uint64_t generation_ = 0;
    bool running_ = false;
    bool executing_ = false;
    bool has_result_ = false;
};

enum class ServiceAction
{
    start,
    stop,
    restart,
    reload,
    enable,
    disable,
    mask,
    unmask,
    preset,
};

struct ServiceActionWorkerStatus
{
    bool running = false;
    std::optional<UnitName> unit;
    std::optional<std::string> scope;
    std::optional<ServiceAction> action;
    bool has_result = false;
    uint64_t generation = 0;
    ActionResult last_result;
};

struct ServiceOverrideRequest
{
    UnitName unit;
    std::string scope = "system";
    std::string content;
};

struct ServiceOverrideWorkerStatus
{
    bool running = false;
    std::optional<UnitName> unit;
    std::optional<std::string> scope;
    bool has_result = false;
    uint64_t generation = 0;
    ActionResult last_result;
};

class ServiceActionWorker
{
public:
    explicit ServiceActionWorker(TargetBackendFactory target_factory = make_target_backend_factory(GuiTargetConfig{}));
    ~ServiceActionWorker();

    void start();
    void stop();
    void request(ServiceAction action, UnitName unit, std::string scope);

    [[nodiscard]] bool try_consume(ActionResult& out, uint64_t& seen_generation);
    [[nodiscard]] ServiceActionWorkerStatus status() const;

private:
    void run_loop();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    TargetBackendFactory target_factory_;
    std::optional<ServiceAction> requested_action_;
    UnitName requested_unit_;
    std::string requested_scope_ = "system";
    std::optional<ServiceAction> executing_action_;
    std::optional<UnitName> executing_unit_;
    std::optional<std::string> executing_scope_;
    ActionResult last_result_;
    uint64_t generation_ = 0;
    bool running_ = false;
    bool executing_ = false;
    bool has_result_ = false;
};

class ServiceOverrideWorker
{
public:
    explicit ServiceOverrideWorker(TargetBackendFactory target_factory = make_target_backend_factory(GuiTargetConfig{}));
    ~ServiceOverrideWorker();

    void start();
    void stop();
    void request(ServiceOverrideRequest request);

    [[nodiscard]] bool try_consume(ActionResult& out, uint64_t& seen_generation);
    [[nodiscard]] ServiceOverrideWorkerStatus status() const;

private:
    void run_loop();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    TargetBackendFactory target_factory_;
    std::optional<ServiceOverrideRequest> requested_;
    std::optional<UnitName> executing_unit_;
    std::optional<std::string> executing_scope_;
    ActionResult last_result_;
    uint64_t generation_ = 0;
    bool running_ = false;
    bool executing_ = false;
    bool has_result_ = false;
};

enum class StartupAction
{
    enable,
    disable,
    save,
};

struct StartupActionRequest
{
    StartupAction action = StartupAction::enable;
    std::string path;
    std::string content;
};

struct StartupActionWorkerStatus
{
    bool running = false;
    std::optional<std::string> path;
    bool has_result = false;
    uint64_t generation = 0;
    ActionResult last_result;
};

class StartupActionWorker
{
public:
    explicit StartupActionWorker(TargetBackendFactory target_factory = make_target_backend_factory(GuiTargetConfig{}));
    ~StartupActionWorker();

    void start();
    void stop();
    void request(StartupActionRequest request);

    [[nodiscard]] bool try_consume(ActionResult& out, uint64_t& seen_generation);
    [[nodiscard]] StartupActionWorkerStatus status() const;

private:
    void run_loop();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    TargetBackendFactory target_factory_;
    std::optional<StartupActionRequest> requested_;
    std::optional<std::string> executing_path_;
    ActionResult last_result_;
    uint64_t generation_ = 0;
    bool running_ = false;
    bool executing_ = false;
    bool has_result_ = false;
};

enum class DiskAction
{
    sync_all,
    trim_ssds,
    drop_caches,
};

struct DiskActionWorkerStatus
{
    bool running = false;
    std::optional<DiskAction> action;
    bool has_result = false;
    uint64_t generation = 0;
    ActionResult last_result;
};

class DiskActionWorker
{
public:
    explicit DiskActionWorker(TargetBackendFactory target_factory = make_target_backend_factory(GuiTargetConfig{}));
    ~DiskActionWorker();

    void start();
    void stop();
    void request(DiskAction action);

    [[nodiscard]] bool try_consume(ActionResult& out, uint64_t& seen_generation);
    [[nodiscard]] DiskActionWorkerStatus status() const;

private:
    void run_loop();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    TargetBackendFactory target_factory_;
    std::optional<DiskAction> requested_action_;
    std::optional<DiskAction> executing_action_;
    ActionResult last_result_;
    uint64_t generation_ = 0;
    bool running_ = false;
    bool executing_ = false;
    bool has_result_ = false;
};

} // namespace lt
