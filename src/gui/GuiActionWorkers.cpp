#include "gui/GuiActionWorkers.hpp"

#include <exception>
#include <memory>
#include <utility>

namespace lt
{
namespace
{

TargetProcessAction target_process_action(ProcessAction action)
{
    switch (action)
    {
        case ProcessAction::terminate:
            return TargetProcessAction::terminate;
        case ProcessAction::kill:
            return TargetProcessAction::kill;
        case ProcessAction::terminate_tree:
            return TargetProcessAction::terminate_tree;
        case ProcessAction::kill_tree:
            return TargetProcessAction::kill_tree;
        case ProcessAction::terminate_group:
            return TargetProcessAction::terminate_group;
        case ProcessAction::kill_group:
            return TargetProcessAction::kill_group;
        case ProcessAction::stop:
            return TargetProcessAction::stop;
        case ProcessAction::resume:
            return TargetProcessAction::resume;
        case ProcessAction::freeze_cgroup:
            return TargetProcessAction::freeze_cgroup;
        case ProcessAction::thaw_cgroup:
            return TargetProcessAction::thaw_cgroup;
        case ProcessAction::set_priority:
            return TargetProcessAction::set_priority;
        case ProcessAction::set_affinity:
            return TargetProcessAction::set_affinity;
    }

    return TargetProcessAction::terminate;
}

TargetServiceAction target_service_action(ServiceAction action)
{
    switch (action)
    {
        case ServiceAction::start:
            return TargetServiceAction::start;
        case ServiceAction::stop:
            return TargetServiceAction::stop;
        case ServiceAction::restart:
            return TargetServiceAction::restart;
        case ServiceAction::reload:
            return TargetServiceAction::reload;
        case ServiceAction::enable:
            return TargetServiceAction::enable;
        case ServiceAction::disable:
            return TargetServiceAction::disable;
        case ServiceAction::mask:
            return TargetServiceAction::mask;
        case ServiceAction::unmask:
            return TargetServiceAction::unmask;
        case ServiceAction::preset:
            return TargetServiceAction::preset;
    }

    return TargetServiceAction::start;
}

TargetStartupAction target_startup_action(StartupAction action)
{
    switch (action)
    {
        case StartupAction::enable:
            return TargetStartupAction::enable;
        case StartupAction::disable:
            return TargetStartupAction::disable;
        case StartupAction::save:
            return TargetStartupAction::save;
    }

    return TargetStartupAction::enable;
}

TargetDiskAction target_disk_action(DiskAction action)
{
    switch (action)
    {
        case DiskAction::sync_all:
            return TargetDiskAction::sync_all;
        case DiskAction::trim_ssds:
            return TargetDiskAction::trim_ssds;
        case DiskAction::drop_caches:
            return TargetDiskAction::drop_caches;
    }

    return TargetDiskAction::sync_all;
}

ActionResult run_target_process_action(TargetBackend& target, ProcessActionRequest const& request)
{
    if (request.pid <= 0)
    {
        return {false, "invalid PID"};
    }
    if (request.action == ProcessAction::set_affinity && request.cpus.empty())
    {
        return {false, "select at least one CPU"};
    }

    TargetProcessActionRequest target_request;
    target_request.action = target_process_action(request.action);
    target_request.pid = request.pid;
    target_request.nice = request.nice;
    target_request.cpus = request.cpus;
    return target.run_process_action(target_request);
}

} // namespace

ProcessActionWorker::ProcessActionWorker(TargetBackendFactory target_factory)
    : target_factory_(std::move(target_factory))
{
}

ProcessActionWorker::~ProcessActionWorker()
{
    stop();
}

void ProcessActionWorker::start()
{
    {
        std::lock_guard lock(mutex_);
        if (running_)
        {
            return;
        }

        running_ = true;
    }

    worker_ = std::thread(&ProcessActionWorker::run_loop, this);
}

void ProcessActionWorker::stop()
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

void ProcessActionWorker::request(ProcessActionRequest request)
{
    {
        std::lock_guard lock(mutex_);
        requested_action_ = std::move(request);
    }

    cv_.notify_all();
}

bool ProcessActionWorker::try_consume(ActionResult& out, uint64_t& seen_generation)
{
    std::lock_guard lock(mutex_);
    if (!has_result_ || generation_ == seen_generation)
    {
        return false;
    }

    out = last_result_;
    seen_generation = generation_;
    return true;
}

ProcessActionWorkerStatus ProcessActionWorker::status() const
{
    std::lock_guard lock(mutex_);
    return ProcessActionWorkerStatus{
            executing_, executing_pid_, executing_action_, has_result_, generation_, last_result_};
}

void ProcessActionWorker::run_loop()
{
    auto target = target_factory_();

    while (true)
    {
        ProcessActionRequest request;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this] { return !running_ || requested_action_.has_value(); });
            if (!running_)
            {
                break;
            }

            request = std::move(*requested_action_);
            requested_action_.reset();
            executing_ = true;
            executing_action_ = request.action;
            executing_pid_ = request.pid;
        }

        ActionResult result;
        try
        {
            result = run_target_process_action(*target, request);
        }
        catch (std::exception const& error)
        {
            result = {false, error.what()};
        }
        catch (...)
        {
            result = {false, "unknown process action error"};
        }

        {
            std::lock_guard lock(mutex_);
            last_result_ = std::move(result);
            has_result_ = true;
            executing_ = false;
            executing_action_.reset();
            executing_pid_.reset();
            ++generation_;
        }
    }
}

ServiceActionWorker::ServiceActionWorker(TargetBackendFactory target_factory)
    : target_factory_(std::move(target_factory))
{
}

ServiceActionWorker::~ServiceActionWorker()
{
    stop();
}

void ServiceActionWorker::start()
{
    {
        std::lock_guard lock(mutex_);
        if (running_)
        {
            return;
        }

        running_ = true;
    }

    worker_ = std::thread(&ServiceActionWorker::run_loop, this);
}

void ServiceActionWorker::stop()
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

void ServiceActionWorker::request(ServiceAction action, UnitName unit, std::string scope)
{
    {
        std::lock_guard lock(mutex_);
        requested_action_ = action;
        requested_unit_ = std::move(unit);
        requested_scope_ = std::move(scope);
    }

    cv_.notify_all();
}

bool ServiceActionWorker::try_consume(ActionResult& out, uint64_t& seen_generation)
{
    std::lock_guard lock(mutex_);
    if (!has_result_ || generation_ == seen_generation)
    {
        return false;
    }

    out = last_result_;
    seen_generation = generation_;
    return true;
}

ServiceActionWorkerStatus ServiceActionWorker::status() const
{
    std::lock_guard lock(mutex_);
    return ServiceActionWorkerStatus{executing_,
                                     executing_unit_,
                                     executing_scope_,
                                     executing_action_,
                                     has_result_,
                                     generation_,
                                     last_result_};
}

void ServiceActionWorker::run_loop()
{
    auto target = target_factory_();

    while (true)
    {
        ServiceAction action = ServiceAction::start;
        UnitName unit;
        std::string scope = "system";
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this] { return !running_ || requested_action_.has_value(); });
            if (!running_)
            {
                break;
            }

            action = *requested_action_;
            unit = std::move(requested_unit_);
            scope = std::move(requested_scope_);
            requested_action_.reset();
            executing_ = true;
            executing_action_ = action;
            executing_unit_ = unit;
            executing_scope_ = scope;
        }

        ActionResult result;
        try
        {
            result = target->run_service_action(TargetServiceActionRequest{target_service_action(action), unit, scope});
        }
        catch (std::exception const& error)
        {
            result = {false, error.what()};
        }
        catch (...)
        {
            result = {false, "unknown service action error"};
        }

        {
            std::lock_guard lock(mutex_);
            last_result_ = std::move(result);
            has_result_ = true;
            executing_ = false;
            executing_action_.reset();
            executing_unit_.reset();
            executing_scope_.reset();
            ++generation_;
        }
    }
}

ServiceOverrideWorker::ServiceOverrideWorker(TargetBackendFactory target_factory)
    : target_factory_(std::move(target_factory))
{
}

ServiceOverrideWorker::~ServiceOverrideWorker()
{
    stop();
}

void ServiceOverrideWorker::start()
{
    {
        std::lock_guard lock(mutex_);
        if (running_)
        {
            return;
        }

        running_ = true;
    }

    worker_ = std::thread(&ServiceOverrideWorker::run_loop, this);
}

void ServiceOverrideWorker::stop()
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

void ServiceOverrideWorker::request(ServiceOverrideRequest request)
{
    {
        std::lock_guard lock(mutex_);
        requested_ = std::move(request);
    }

    cv_.notify_all();
}

bool ServiceOverrideWorker::try_consume(ActionResult& out, uint64_t& seen_generation)
{
    std::lock_guard lock(mutex_);
    if (!has_result_ || generation_ == seen_generation)
    {
        return false;
    }

    out = last_result_;
    seen_generation = generation_;
    return true;
}

ServiceOverrideWorkerStatus ServiceOverrideWorker::status() const
{
    std::lock_guard lock(mutex_);
    return ServiceOverrideWorkerStatus{
            executing_, executing_unit_, executing_scope_, has_result_, generation_, last_result_};
}

void ServiceOverrideWorker::run_loop()
{
    auto target = target_factory_();

    while (true)
    {
        ServiceOverrideRequest request;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this] { return !running_ || requested_.has_value(); });
            if (!running_)
            {
                break;
            }

            request = std::move(*requested_);
            requested_.reset();
            executing_ = true;
            executing_unit_ = request.unit;
            executing_scope_ = request.scope;
        }

        ActionResult result;
        try
        {
            result = target->write_service_override(request.unit, request.scope, request.content);
        }
        catch (std::exception const& error)
        {
            result = {false, error.what()};
        }
        catch (...)
        {
            result = {false, "unknown service override error"};
        }

        {
            std::lock_guard lock(mutex_);
            last_result_ = std::move(result);
            has_result_ = true;
            executing_ = false;
            executing_unit_.reset();
            executing_scope_.reset();
            ++generation_;
        }
    }
}

StartupActionWorker::StartupActionWorker(TargetBackendFactory target_factory)
    : target_factory_(std::move(target_factory))
{
}

StartupActionWorker::~StartupActionWorker()
{
    stop();
}

void StartupActionWorker::start()
{
    {
        std::lock_guard lock(mutex_);
        if (running_)
        {
            return;
        }

        running_ = true;
    }

    worker_ = std::thread(&StartupActionWorker::run_loop, this);
}

void StartupActionWorker::stop()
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

void StartupActionWorker::request(StartupActionRequest request)
{
    {
        std::lock_guard lock(mutex_);
        requested_ = std::move(request);
    }

    cv_.notify_all();
}

bool StartupActionWorker::try_consume(ActionResult& out, uint64_t& seen_generation)
{
    std::lock_guard lock(mutex_);
    if (!has_result_ || generation_ == seen_generation)
    {
        return false;
    }

    out = last_result_;
    seen_generation = generation_;
    return true;
}

StartupActionWorkerStatus StartupActionWorker::status() const
{
    std::lock_guard lock(mutex_);
    return StartupActionWorkerStatus{executing_, executing_path_, has_result_, generation_, last_result_};
}

void StartupActionWorker::run_loop()
{
    auto target = target_factory_();

    while (true)
    {
        StartupActionRequest request;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this] { return !running_ || requested_.has_value(); });
            if (!running_)
            {
                break;
            }

            request = std::move(*requested_);
            requested_.reset();
            executing_ = true;
            executing_path_ = request.path;
        }

        ActionResult result;
        try
        {
            result = target->run_startup_action(
                    TargetStartupActionRequest{target_startup_action(request.action), request.path, request.content});
        }
        catch (std::exception const& error)
        {
            result = {false, error.what()};
        }
        catch (...)
        {
            result = {false, "unknown startup action error"};
        }

        {
            std::lock_guard lock(mutex_);
            last_result_ = std::move(result);
            has_result_ = true;
            executing_ = false;
            executing_path_.reset();
            ++generation_;
        }
    }
}

DiskActionWorker::DiskActionWorker(TargetBackendFactory target_factory)
    : target_factory_(std::move(target_factory))
{
}

DiskActionWorker::~DiskActionWorker()
{
    stop();
}

void DiskActionWorker::start()
{
    {
        std::lock_guard lock(mutex_);
        if (running_)
        {
            return;
        }

        running_ = true;
    }

    worker_ = std::thread(&DiskActionWorker::run_loop, this);
}

void DiskActionWorker::stop()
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

void DiskActionWorker::request(DiskAction action)
{
    {
        std::lock_guard lock(mutex_);
        requested_action_ = action;
    }

    cv_.notify_all();
}

bool DiskActionWorker::try_consume(ActionResult& out, uint64_t& seen_generation)
{
    std::lock_guard lock(mutex_);
    if (!has_result_ || generation_ == seen_generation)
    {
        return false;
    }

    out = last_result_;
    seen_generation = generation_;
    return true;
}

DiskActionWorkerStatus DiskActionWorker::status() const
{
    std::lock_guard lock(mutex_);
    return DiskActionWorkerStatus{executing_, executing_action_, has_result_, generation_, last_result_};
}

void DiskActionWorker::run_loop()
{
    auto target = target_factory_();

    while (true)
    {
        DiskAction action = DiskAction::sync_all;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this] { return !running_ || requested_action_.has_value(); });
            if (!running_)
            {
                break;
            }

            action = *requested_action_;
            requested_action_.reset();
            executing_ = true;
            executing_action_ = action;
        }

        ActionResult result;
        try
        {
            result = target->run_disk_action(target_disk_action(action));
        }
        catch (std::exception const& error)
        {
            result = {false, error.what()};
        }
        catch (...)
        {
            result = {false, "unknown disk action error"};
        }

        {
            std::lock_guard lock(mutex_);
            last_result_ = std::move(result);
            has_result_ = true;
            executing_ = false;
            executing_action_.reset();
            ++generation_;
        }
    }
}

} // namespace lt
