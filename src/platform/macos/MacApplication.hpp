#pragma once
#include <filesystem>
#include <functional>
#include <sys/types.h>

namespace lt
{

void configure_macos_application();
void set_macos_application_background_mode(bool background);
using MacDockReopenCallback = std::function<void()>;
void set_macos_dock_reopen_handler(MacDockReopenCallback handler);

[[nodiscard]] bool set_macos_application_icon(std::filesystem::path const& path);
[[nodiscard]] int wait_for_macos_elevated_gui(pid_t authorization_process);
void stop_macos_application();

} // namespace lt
