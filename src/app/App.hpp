#pragma once

#include "app/Command.hpp"
#include "app/Config.hpp"
#include "core/Sampler.hpp"
#include "ui/UiRoot.hpp"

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
    Sampler sampler_;
    UiRoot ui_;
};

} // namespace lt
