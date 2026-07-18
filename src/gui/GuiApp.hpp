#pragma once

#include "gui/GuiTarget.hpp"

namespace lt
{

class GuiApp
{
public:
    explicit GuiApp(GuiTargetConfig target_config = {});

    int run();

private:
    GuiTargetConfig target_config_;
};

} // namespace lt
