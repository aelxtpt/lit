#include "app/App.hpp"

#include <chrono>
#include <iostream>
#include <thread>

namespace lt
{

App::App(int argc, char** argv) : options_(parse_command_line(argc, argv)), config_(ConfigStore().load())
{
    if (options_.process_limit == 30)
    {
        options_.process_limit = config_.process_limit;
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
        std::cout << "litctl 0.1.0\n";
        return 0;
    }

    sampler_.set_collect_services(options_.include_services);
    sampler_.set_collect_startup(options_.include_startup);
    sampler_.set_collect_connections(options_.include_connections);

    if (options_.watch)
    {
        while (true)
        {
            auto const snapshot = sampler_.sample();
            std::cout << "\x1b[2J\x1b[H";
            ui_.render(snapshot, std::cout, options_);
            std::cout.flush();
            std::this_thread::sleep_for(std::chrono::milliseconds(options_.refresh_ms));
        }
    }

    auto const first = sampler_.sample();
    if (options_.json)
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
