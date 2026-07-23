#include "app/App.hpp"

#include "model/ProcessDetailsWire.hpp"
#include "model/ServiceDetailsWire.hpp"
#include "model/SnapshotWire.hpp"
#include "target/TargetActionProtocol.hpp"
#include "target/TargetFactory.hpp"

#include <chrono>
#include <exception>
#include <iostream>
#include <sstream>
#include <thread>

namespace lt
{
namespace
{

std::string read_stdin_text()
{
    std::ostringstream out;
    out << std::cin.rdbuf();
    return out.str();
}

} // namespace

App::App(int argc, char** argv)
    : options_(parse_command_line(argc, argv))
    , config_(ConfigStore().load())
    , target_(options_.ssh_target ? create_ssh_linux_target_backend(*options_.ssh_target, options_.remote_oitctl)
                                  : create_local_target_backend())
{
    if (options_.process_limit == 30)
    {
        options_.process_limit = config_.process_limit;
    }
    if (options_.show_kernel_processes == true)
    {
        options_.show_kernel_processes = config_.show_kernel_processes;
    }
    if (options_.refresh_ms == 1000)
    {
        options_.refresh_ms = config_.refresh_ms;
    }
}

int App::run()
{
    if (!options_.errors.empty())
    {
        for (auto const& error : options_.errors)
        {
            std::cerr << "error: " << error << "\n";
        }
        std::cerr << "\n" << command_line_help();
        return 2;
    }

    if (options_.help)
    {
        std::cout << command_line_help();
        return 0;
    }

    if (options_.version)
    {
        std::cout << "oitctl 0.1.0\n";
        return 0;
    }

    if (options_.process_details_wire)
    {
        try
        {
            auto const details = target_->read_process_details(options_.process_details_pid);
            write_process_details_wire(details, std::cout);
            return 0;
        }
        catch (std::exception const& error)
        {
            std::cerr << "error: " << error.what() << "\n";
            return 1;
        }
    }

    if (options_.service_details_wire)
    {
        try
        {
            auto const details = target_->read_service_details(options_.service_details_unit,
                                                               options_.service_details_scope,
                                                               options_.service_details_journal_lines);
            write_service_details_wire(details, std::cout);
            return 0;
        }
        catch (std::exception const& error)
        {
            std::cerr << "error: " << error.what() << "\n";
            return 1;
        }
    }

    if (options_.action)
    {
        try
        {
            auto action = *options_.action;
            if (action.kind == TargetActionKind::service_override && action.service_override.content_from_stdin)
            {
                action.service_override.content = read_stdin_text();
            }
            if (action.kind == TargetActionKind::startup && action.startup_content_from_stdin)
            {
                action.startup.content = read_stdin_text();
            }

            auto const result = run_target_action(*target_, action);
            std::cout << result.message << "\n";
            return result.ok ? 0 : 1;
        }
        catch (std::exception const& error)
        {
            std::cerr << "error: " << error.what() << "\n";
            return 1;
        }
    }

    SampleOptions sample_options;
    sample_options.collect_services = options_.include_services;
    sample_options.collect_startup = options_.include_startup;
    sample_options.collect_connections = options_.include_connections;

    if (options_.watch)
    {
        while (true)
        {
            try
            {
                auto const snapshot = target_->sample(sample_options);
                std::cout << "\x1b[2J\x1b[H";
                ui_.render(snapshot, std::cout, options_);
                std::cout.flush();
            }
            catch (std::exception const& error)
            {
                std::cerr << "error: " << error.what() << "\n";
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(options_.refresh_ms));
        }
    }

    SystemSnapshot first;
    try
    {
        first = target_->sample(sample_options);
    }
    catch (std::exception const& error)
    {
        std::cerr << "error: " << error.what() << "\n";
        return 1;
    }

    if (options_.snapshot_wire)
    {
        write_snapshot_wire(first, std::cout);
    }
    else if (options_.json)
    {
        ui_.render_json(first, std::cout, options_);
    }
    else
    {
        ui_.render(first, std::cout, options_);
    }
    return 0;
}

} // namespace lt
