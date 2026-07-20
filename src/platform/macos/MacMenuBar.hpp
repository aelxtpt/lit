#pragma once

#include "gui/MenuBarMetrics.hpp"

#include <memory>
#include <string>

namespace lt
{

struct MacMenuBarSettings
{
    bool cpu = false;
    bool memory = false;
    bool gpu = false;
    bool network = false;
};

enum class MacMenuBarCommand
{
    none,
    open,
    settings,
    refresh,
    quit,
};

class MacMenuBar
{
public:
    MacMenuBar();
    ~MacMenuBar();

    MacMenuBar(MacMenuBar const&) = delete;
    MacMenuBar& operator=(MacMenuBar const&) = delete;

    void apply_settings(MacMenuBarSettings settings);
    void update(MenuBarMetrics const& metrics);
    void update_health(bool paused, int refresh_ms, std::string error);

    [[nodiscard]] bool has_visible_items() const;
    [[nodiscard]] MacMenuBarCommand take_command();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lt
