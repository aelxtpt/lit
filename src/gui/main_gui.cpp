#include "gui/GuiApp.hpp"

#include "gui/GuiTarget.hpp"

#include <iostream>

int main(int argc, char** argv)
{
    auto target_config = lt::parse_gui_target_args(argc, argv);
    if (!target_config.errors.empty())
    {
        for (auto const& error : target_config.errors)
        {
            std::cerr << "error: " << error << "\n";
        }
        std::cerr << "\n" << lt::gui_target_help();
        return 2;
    }
    if (target_config.help)
    {
        std::cout << lt::gui_target_help();
        return 0;
    }

    lt::GuiApp app(std::move(target_config));
    return app.run();
}
