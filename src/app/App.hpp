#pragma once

#include "app/Command.hpp"
#include "app/Config.hpp"
#include "target/TargetBackend.hpp"
#include "ui/UiRoot.hpp"

#include <memory>

namespace lt
{

class App
{
public:
    App(int argc, char** argv);
    int run();

private:
    CommandLineOptions options_;
    AppConfig config_;
    std::unique_ptr<TargetBackend> target_;
    UiRoot ui_;
};

} // namespace lt
