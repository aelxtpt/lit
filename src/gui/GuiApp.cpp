#include "gui/GuiApp.hpp"

#include "app/Config.hpp"
#include "platform/linux/LinuxSampler.hpp"
#include "gui/UiKit.hpp"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_vulkan.h"
#include "imgui_stdlib.h"
#include "implot.h"
#include "model/Snapshot.hpp"
#include "platform/linux/Actions.hpp"
#include "platform/linux/DesktopEntries.hpp"
#include "platform/linux/LinuxHelpers.hpp"
#include "platform/linux/Procfs.hpp"
#include "platform/linux/Systemd.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <algorithm>
#include <arpa/inet.h>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <mutex>
#include <netdb.h>
#include <netinet/in.h>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace lt
{
namespace
{

VkAllocationCallbacks* g_allocator = nullptr;
VkInstance g_instance = VK_NULL_HANDLE;
VkPhysicalDevice g_physical_device = VK_NULL_HANDLE;
VkDevice g_device = VK_NULL_HANDLE;
uint32_t g_queue_family = static_cast<uint32_t>(-1);
VkQueue g_queue = VK_NULL_HANDLE;
VkPipelineCache g_pipeline_cache = VK_NULL_HANDLE;
VkDescriptorPool g_descriptor_pool = VK_NULL_HANDLE;
ImGui_ImplVulkanH_Window g_main_window_data;
uint32_t g_min_image_count = 2;
bool g_swap_chain_rebuild = false;
constexpr double kPerformanceHistoryWindowSeconds = 240.0;
constexpr std::size_t kPerformanceHistoryMaxSamples = 1200;

void check_vk_result(VkResult err)
{
    if (err == VK_SUCCESS)
    {
        return;
    }
    std::fprintf(stderr, "[vulkan] VkResult = %d\n", static_cast<int>(err));
    if (err < 0)
    {
        std::abort();
    }
}

bool is_extension_available(ImVector<VkExtensionProperties> const& properties, char const* extension)
{
    for (VkExtensionProperties const& property : properties)
    {
        if (std::strcmp(property.extensionName, extension) == 0)
        {
            return true;
        }
    }
    return false;
}

bool env_enabled(char const* name)
{
    char const* value = std::getenv(name);
    return value != nullptr && std::string_view(value) == "1";
}

float ui_scale_from_env(float fallback)
{
    char const* value = std::getenv("OIT_UI_SCALE");
    if (value == nullptr || value[0] == '\0')
    {
        return fallback;
    }

    char* end = nullptr;
    float const scale = std::strtof(value, &end);
    if (end == value || scale <= 0.0F)
    {
        return fallback;
    }
    return std::clamp(scale, 0.75F, 2.0F);
}

bool running_as_root()
{
    return geteuid() == 0;
}

#ifndef OIT_INSTALL_GUI_PATH
    #define OIT_INSTALL_GUI_PATH "/usr/bin/oit-gui"
#endif

#ifndef OIT_INSTALL_ICON_PATH
    #define OIT_INSTALL_ICON_PATH "/usr/share/icons/hicolor/512x512/apps/io.github.aelxtpt.oit.png"
#endif

#ifndef OIT_SOURCE_ICON_PATH
    #define OIT_SOURCE_ICON_PATH ""
#endif

constexpr const char* kAppName = "OIT";
constexpr char const* kAppFullName = "OIT - OS Internals Toolkit";

std::optional<std::string> current_executable_path()
{
    std::error_code error;
    auto const path = std::filesystem::read_symlink("/proc/self/exe", error);
    if (error)
    {
        return std::nullopt;
    }
    return path.string();
}

std::vector<std::filesystem::path> icon_candidate_paths()
{
    std::vector<std::filesystem::path> paths;
    if (std::string_view(OIT_SOURCE_ICON_PATH).size() > 0)
    {
        paths.emplace_back(OIT_SOURCE_ICON_PATH);
    }
    paths.emplace_back(OIT_INSTALL_ICON_PATH);

    if (auto const executable = current_executable_path())
    {
        auto const bin_dir = std::filesystem::path(*executable).parent_path();
        paths.push_back(bin_dir.parent_path() / "share" / "icons" / "hicolor" / "512x512" / "apps" /
                        "io.github.aelxtpt.oit.png");
    }
    paths.emplace_back("packaging/icons/hicolor/512x512/apps/"
                       "io.github.aelxtpt.oit.png");
    return paths;
}

SDL_Surface* load_oit_window_icon()
{
    for (auto const& path : icon_candidate_paths())
    {
        std::error_code error;
        if (!std::filesystem::exists(path, error))
        {
            continue;
        }
        if (SDL_Surface* surface = SDL_LoadPNG(path.string().c_str()))
        {
            return surface;
        }
    }
    return nullptr;
}

void append_env_assignment(std::vector<std::string>& args, char const* name)
{
    char const* value = std::getenv(name);
    if (value != nullptr && value[0] != '\0')
    {
        args.push_back(std::string(name) + "=" + value);
    }
}

bool matches_installed_gui_path(std::string const& path)
{
    std::filesystem::path const current(path);
    std::filesystem::path const installed(OIT_INSTALL_GUI_PATH);
    std::error_code error;
    if (std::filesystem::equivalent(current, installed, error))
    {
        return true;
    }
    return current == installed;
}

int wait_status_to_exit_code(int status)
{
    if (WIFEXITED(status))
    {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status))
    {
        return 128 + WTERMSIG(status);
    }
    return 1;
}

std::optional<int> relaunch_as_root()
{
    if (running_as_root() || env_enabled("OIT_NO_ELEVATE") || env_enabled("OIT_ELEVATION_ATTEMPTED"))
    {
        return std::nullopt;
    }

    auto const executable = current_executable_path();
    if (!executable)
    {
        std::fprintf(stderr,
                     "OIT: unable to resolve /proc/self/exe; "
                     "continuing unprivileged\n");
        return std::nullopt;
    }

    std::vector<std::string> args = {
            "/usr/bin/pkexec",
    };
    if (matches_installed_gui_path(*executable))
    {
        args.push_back(*executable);
    }
    else
    {
        args.push_back("/usr/bin/env");
        args.push_back("OIT_ELEVATION_ATTEMPTED=1");
        append_env_assignment(args, "DISPLAY");
        append_env_assignment(args, "XAUTHORITY");
        append_env_assignment(args, "WAYLAND_DISPLAY");
        append_env_assignment(args, "XDG_RUNTIME_DIR");
        append_env_assignment(args, "DBUS_SESSION_BUS_ADDRESS");
        args.push_back(*executable);
    }

    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (auto& arg : args)
    {
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);

    pid_t const child = fork();
    if (child == -1)
    {
        std::fprintf(stderr, "OIT: fork for pkexec failed: %s; continuing unprivileged\n", std::strerror(errno));
        return std::nullopt;
    }
    if (child == 0)
    {
        execv(args.front().c_str(), argv.data());
        std::fprintf(stderr, "OIT: exec pkexec failed: %s\n", std::strerror(errno));
        _exit(127);
    }

    int status = 0;
    if (waitpid(child, &status, 0) == -1)
    {
        std::fprintf(stderr, "OIT: waitpid for pkexec failed: %s; continuing unprivileged\n", std::strerror(errno));
        return std::nullopt;
    }

    int const code = wait_status_to_exit_code(status);
    if (code != 0)
    {
        std::fprintf(stderr, "OIT: pkexec exited with %d; continuing unprivileged\n", code);
        return std::nullopt;
    }
    return 0;
}

void setup_vulkan(ImVector<char const*> instance_extensions)
{
    VkResult err = VK_SUCCESS;

    VkInstanceCreateInfo create_info = {};
    create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;

    uint32_t properties_count = 0;
    ImVector<VkExtensionProperties> properties;
    vkEnumerateInstanceExtensionProperties(nullptr, &properties_count, nullptr);
    properties.resize(static_cast<int>(properties_count));
    err = vkEnumerateInstanceExtensionProperties(nullptr, &properties_count, properties.Data);
    check_vk_result(err);

    if (is_extension_available(properties, VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME))
    {
        instance_extensions.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
    }
#ifdef VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME
    if (is_extension_available(properties, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME))
    {
        instance_extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        create_info.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
#endif

    create_info.enabledExtensionCount = static_cast<uint32_t>(instance_extensions.Size);
    create_info.ppEnabledExtensionNames = instance_extensions.Data;
    err = vkCreateInstance(&create_info, g_allocator, &g_instance);
    check_vk_result(err);

    g_physical_device = ImGui_ImplVulkanH_SelectPhysicalDevice(g_instance);
    IM_ASSERT(g_physical_device != VK_NULL_HANDLE);

    g_queue_family = ImGui_ImplVulkanH_SelectQueueFamilyIndex(g_physical_device);
    IM_ASSERT(g_queue_family != static_cast<uint32_t>(-1));

    ImVector<char const*> device_extensions;
    device_extensions.push_back("VK_KHR_swapchain");

    uint32_t device_properties_count = 0;
    ImVector<VkExtensionProperties> device_properties;
    vkEnumerateDeviceExtensionProperties(g_physical_device, nullptr, &device_properties_count, nullptr);
    device_properties.resize(static_cast<int>(device_properties_count));
    vkEnumerateDeviceExtensionProperties(g_physical_device, nullptr, &device_properties_count, device_properties.Data);
#ifdef VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME
    if (is_extension_available(device_properties, VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME))
    {
        device_extensions.push_back(VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME);
    }
#endif

    const float queue_priority[] = {1.0F};
    VkDeviceQueueCreateInfo queue_info = {};
    queue_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue_info.queueFamilyIndex = g_queue_family;
    queue_info.queueCount = 1;
    queue_info.pQueuePriorities = queue_priority;

    VkDeviceCreateInfo device_create_info = {};
    device_create_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    device_create_info.queueCreateInfoCount = 1;
    device_create_info.pQueueCreateInfos = &queue_info;
    device_create_info.enabledExtensionCount = static_cast<uint32_t>(device_extensions.Size);
    device_create_info.ppEnabledExtensionNames = device_extensions.Data;
    err = vkCreateDevice(g_physical_device, &device_create_info, g_allocator, &g_device);
    check_vk_result(err);
    vkGetDeviceQueue(g_device, g_queue_family, 0, &g_queue);

    VkDescriptorPoolSize pool_sizes[] = {
            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE},
            {VK_DESCRIPTOR_TYPE_SAMPLER, IMGUI_IMPL_VULKAN_MINIMUM_SAMPLER_POOL_SIZE},
    };
    VkDescriptorPoolCreateInfo pool_info = {};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pool_info.maxSets = 0;
    for (VkDescriptorPoolSize const& pool_size : pool_sizes)
    {
        pool_info.maxSets += pool_size.descriptorCount;
    }
    pool_info.poolSizeCount = static_cast<uint32_t>(std::size(pool_sizes));
    pool_info.pPoolSizes = pool_sizes;
    err = vkCreateDescriptorPool(g_device, &pool_info, g_allocator, &g_descriptor_pool);
    check_vk_result(err);
}

void setup_vulkan_window(ImGui_ImplVulkanH_Window* window_data, VkSurfaceKHR surface, int width, int height)
{
    VkBool32 supported = VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(g_physical_device, g_queue_family, surface, &supported);
    if (supported != VK_TRUE)
    {
        std::fprintf(stderr, "No Vulkan WSI support on selected physical device\n");
        std::exit(1);
    }

    VkFormat const request_formats[] = {
            VK_FORMAT_B8G8R8A8_UNORM,
            VK_FORMAT_R8G8B8A8_UNORM,
            VK_FORMAT_B8G8R8_UNORM,
            VK_FORMAT_R8G8B8_UNORM,
    };
    VkColorSpaceKHR const color_space = VK_COLORSPACE_SRGB_NONLINEAR_KHR;
    window_data->Surface = surface;
    window_data->SurfaceFormat = ImGui_ImplVulkanH_SelectSurfaceFormat(g_physical_device,
                                                                       window_data->Surface,
                                                                       request_formats,
                                                                       static_cast<int>(std::size(request_formats)),
                                                                       color_space);

    VkPresentModeKHR present_modes[] = {VK_PRESENT_MODE_FIFO_KHR};
    window_data->PresentMode = ImGui_ImplVulkanH_SelectPresentMode(
            g_physical_device, window_data->Surface, present_modes, static_cast<int>(std::size(present_modes)));

    ImGui_ImplVulkanH_CreateOrResizeWindow(g_instance,
                                           g_physical_device,
                                           g_device,
                                           window_data,
                                           g_queue_family,
                                           g_allocator,
                                           width,
                                           height,
                                           g_min_image_count,
                                           0);
}

void cleanup_vulkan_window(ImGui_ImplVulkanH_Window* window_data)
{
    ImGui_ImplVulkanH_DestroyWindow(g_instance, g_device, window_data, g_allocator);
    vkDestroySurfaceKHR(g_instance, window_data->Surface, g_allocator);
}

void cleanup_vulkan()
{
    vkDestroyDescriptorPool(g_device, g_descriptor_pool, g_allocator);
    vkDestroyDevice(g_device, g_allocator);
    vkDestroyInstance(g_instance, g_allocator);
}

void frame_render(ImGui_ImplVulkanH_Window* window_data, ImDrawData* draw_data)
{
    VkSemaphore image_acquired = window_data->FrameSemaphores[window_data->SemaphoreIndex].ImageAcquiredSemaphore;
    VkSemaphore render_complete = window_data->FrameSemaphores[window_data->SemaphoreIndex].RenderCompleteSemaphore;

    VkResult err = vkAcquireNextImageKHR(
            g_device, window_data->Swapchain, UINT64_MAX, image_acquired, VK_NULL_HANDLE, &window_data->FrameIndex);
    if (err == VK_ERROR_OUT_OF_DATE_KHR || err == VK_SUBOPTIMAL_KHR)
    {
        g_swap_chain_rebuild = true;
    }
    if (err == VK_ERROR_OUT_OF_DATE_KHR)
    {
        return;
    }
    if (err != VK_SUBOPTIMAL_KHR)
    {
        check_vk_result(err);
    }

    ImGui_ImplVulkanH_Frame* frame = &window_data->Frames[window_data->FrameIndex];
    err = vkWaitForFences(g_device, 1, &frame->Fence, VK_TRUE, UINT64_MAX);
    check_vk_result(err);
    err = vkResetFences(g_device, 1, &frame->Fence);
    check_vk_result(err);

    err = vkResetCommandPool(g_device, frame->CommandPool, 0);
    check_vk_result(err);

    VkCommandBufferBeginInfo begin_info = {};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags |= VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    err = vkBeginCommandBuffer(frame->CommandBuffer, &begin_info);
    check_vk_result(err);

    VkRenderPassBeginInfo render_pass_info = {};
    render_pass_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    render_pass_info.renderPass = window_data->RenderPass;
    render_pass_info.framebuffer = frame->Framebuffer;
    render_pass_info.renderArea.extent.width = window_data->Width;
    render_pass_info.renderArea.extent.height = window_data->Height;
    render_pass_info.clearValueCount = 1;
    render_pass_info.pClearValues = &window_data->ClearValue;
    vkCmdBeginRenderPass(frame->CommandBuffer, &render_pass_info, VK_SUBPASS_CONTENTS_INLINE);

    ImGui_ImplVulkan_RenderDrawData(draw_data, frame->CommandBuffer);

    vkCmdEndRenderPass(frame->CommandBuffer);

    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit_info = {};
    submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit_info.waitSemaphoreCount = 1;
    submit_info.pWaitSemaphores = &image_acquired;
    submit_info.pWaitDstStageMask = &wait_stage;
    submit_info.commandBufferCount = 1;
    submit_info.pCommandBuffers = &frame->CommandBuffer;
    submit_info.signalSemaphoreCount = 1;
    submit_info.pSignalSemaphores = &render_complete;

    err = vkEndCommandBuffer(frame->CommandBuffer);
    check_vk_result(err);
    err = vkQueueSubmit(g_queue, 1, &submit_info, frame->Fence);
    check_vk_result(err);
}

void frame_present(ImGui_ImplVulkanH_Window* window_data)
{
    if (g_swap_chain_rebuild)
    {
        return;
    }

    VkSemaphore render_complete = window_data->FrameSemaphores[window_data->SemaphoreIndex].RenderCompleteSemaphore;
    VkPresentInfoKHR present_info = {};
    present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present_info.waitSemaphoreCount = 1;
    present_info.pWaitSemaphores = &render_complete;
    present_info.swapchainCount = 1;
    present_info.pSwapchains = &window_data->Swapchain;
    present_info.pImageIndices = &window_data->FrameIndex;

    VkResult err = vkQueuePresentKHR(g_queue, &present_info);
    if (err == VK_ERROR_OUT_OF_DATE_KHR || err == VK_SUBOPTIMAL_KHR)
    {
        g_swap_chain_rebuild = true;
    }
    if (err == VK_ERROR_OUT_OF_DATE_KHR)
    {
        return;
    }
    if (err != VK_SUBOPTIMAL_KHR)
    {
        check_vk_result(err);
    }
    window_data->SemaphoreIndex = (window_data->SemaphoreIndex + 1) % window_data->SemaphoreCount;
}

std::string format_bytes(uint64_t value)
{
    char const* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double scaled = static_cast<double>(value);
    std::size_t unit = 0;
    while (scaled >= 1024.0 && unit + 1 < std::size(units))
    {
        scaled /= 1024.0;
        ++unit;
    }
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(unit == 0 ? 0 : 1);
    out << scaled << ' ' << units[unit];
    return out.str();
}

std::string format_endpoint(SocketInfo const& socket, bool local)
{
    std::ostringstream out;
    if (local)
    {
        out << socket.local_address << ':' << socket.local_port;
    }
    else
    {
        out << socket.remote_address << ':' << socket.remote_port;
    }
    return out.str();
}

std::string endpoint_address(SocketInfo const& socket, bool local)
{
    return local ? socket.local_address : socket.remote_address;
}

uint16_t endpoint_port(SocketInfo const& socket, bool local)
{
    return local ? socket.local_port : socket.remote_port;
}

bool is_wildcard_address(std::string_view address)
{
    return address.empty() || address == "0.0.0.0" || address == "::" ||
           address == "0000:0000:0000:0000:0000:0000:0000:0000";
}

std::string format_rate(double bytes_per_second)
{
    if (bytes_per_second < 0.0)
    {
        bytes_per_second = 0.0;
    }
    return format_bytes(static_cast<uint64_t>(bytes_per_second)) + "/s";
}

std::string format_rate_bytes(uint64_t bytes_per_second)
{
    return format_bytes(bytes_per_second) + "/s";
}

uint64_t total_disk_read_bytes(PerformanceSnapshot const& performance)
{
    uint64_t total = 0;
    for (auto const& disk : performance.disks)
    {
        total += disk.sectors_read * 512ULL;
    }
    return total;
}

uint64_t total_disk_write_bytes(PerformanceSnapshot const& performance)
{
    uint64_t total = 0;
    for (auto const& disk : performance.disks)
    {
        total += disk.sectors_written * 512ULL;
    }
    return total;
}

uint64_t total_network_rx_bytes(PerformanceSnapshot const& performance)
{
    uint64_t total = 0;
    for (auto const& network : performance.networks)
    {
        total += network.rx_bytes;
    }
    return total;
}

uint64_t total_network_tx_bytes(PerformanceSnapshot const& performance)
{
    uint64_t total = 0;
    for (auto const& network : performance.networks)
    {
        total += network.tx_bytes;
    }
    return total;
}

double bytes_rate(uint64_t current, uint64_t previous, std::chrono::duration<double> elapsed)
{
    if (current < previous || elapsed.count() <= 0.0)
    {
        return 0.0;
    }
    return static_cast<double>(current - previous) / elapsed.count();
}

int format_relative_time_axis(double value, char* buffer, int size, void*)
{
    int const seconds_ago = static_cast<int>(std::round(std::max(0.0, -value)));
    if (seconds_ago == 0)
    {
        return std::snprintf(buffer, static_cast<std::size_t>(size), "now");
    }
    return std::snprintf(buffer, static_cast<std::size_t>(size), "-%d:%02d", seconds_ago / 60, seconds_ago % 60);
}

std::string format_relative_time_label(double value)
{
    char buffer[32]{};
    (void)format_relative_time_axis(value, buffer, static_cast<int>(std::size(buffer)), nullptr);
    return buffer;
}

std::vector<double> relative_time_axis(std::vector<double> const& history_time_seconds)
{
    std::vector<double> axis;
    axis.reserve(history_time_seconds.size());
    if (history_time_seconds.empty())
    {
        return axis;
    }

    double const latest = history_time_seconds.back();
    for (auto const time : history_time_seconds)
    {
        axis.push_back(time - latest);
    }
    return axis;
}

std::size_t nearest_history_index(std::vector<double> const& x, double mouse_x)
{
    std::size_t nearest = 0;
    double best_distance = std::numeric_limits<double>::max();
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        double const distance = std::abs(x[i] - mouse_x);
        if (distance < best_distance)
        {
            best_distance = distance;
            nearest = i;
        }
    }
    return nearest;
}

double total_cpu(PerformanceSnapshot const& performance)
{
    if (performance.cpus.empty())
    {
        return 0.0;
    }
    return performance.cpus.front().usage_percent;
}

double memory_used_percent(PerformanceSnapshot const& performance)
{
    auto const total = performance.memory.total_bytes;
    if (total == 0)
    {
        return 0.0;
    }
    auto const used = total > performance.memory.available_bytes ? total - performance.memory.available_bytes : 0;
    return (static_cast<double>(used) / static_cast<double>(total)) * 100.0;
}

ImVec4 severity_color(double score)
{
    return ui::severity_color(score);
}

void push_capped(std::vector<double>& values, double value, std::size_t cap = 240)
{
    values.push_back(value);
    if (values.size() > cap)
    {
        values.erase(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(values.size() - cap));
    }
}

void text_metric(char const* label, std::string const& value)
{
    ImGui::TextDisabled("%s", label);
    ImGui::SameLine();
    ImGui::TextUnformatted(value.c_str());
}

void plot_scaled_line(char const* label, std::vector<double> const& x, std::vector<double> const& y, double divisor)
{
    if (x.empty() || y.empty())
    {
        return;
    }
    std::vector<double> scaled;
    scaled.reserve(y.size());
    for (auto const value : y)
    {
        scaled.push_back(value / divisor);
    }
    ImPlot::PlotLine(label, x.data(), scaled.data(), static_cast<int>(scaled.size()));
}

void draw_percent_plot_tooltip(std::vector<double> const& x,
                               std::vector<double> const& cpu,
                               std::vector<double> const& memory)
{
    if (!ImPlot::IsPlotHovered() || x.empty())
    {
        return;
    }
    ImPlotPoint const mouse = ImPlot::GetPlotMousePos();
    std::size_t const i = nearest_history_index(x, mouse.x);
    bool const cpu_is_closer = std::abs(cpu[i] - mouse.y) <= std::abs(memory[i] - mouse.y);
    char const* nearest = cpu_is_closer ? "CPU %" : "RAM %";
    double const y = cpu_is_closer ? cpu[i] : memory[i];

    ImPlot::Annotation(x[i], y, ImVec4(0.45F, 0.70F, 1.0F, 1.0F), ImVec2(8.0F, -12.0F), true, "%s", nearest);
    ImGui::BeginTooltip();
    ImGui::Text("Time: %s", format_relative_time_label(x[i]).c_str());
    ImGui::Separator();
    ImGui::Text("Nearest: %s", nearest);
    ImGui::Text("CPU: %.1f%%", cpu[i]);
    ImGui::Text("RAM: %.1f%%", memory[i]);
    ImGui::EndTooltip();
}

void draw_io_plot_tooltip(std::vector<double> const& x,
                          std::vector<double> const& disk_read,
                          std::vector<double> const& disk_write,
                          std::vector<double> const& net_rx,
                          std::vector<double> const& net_tx)
{
    if (!ImPlot::IsPlotHovered() || x.empty())
    {
        return;
    }
    constexpr double mib = 1024.0 * 1024.0;
    ImPlotPoint const mouse = ImPlot::GetPlotMousePos();
    std::size_t const i = nearest_history_index(x, mouse.x);

    const struct Series
    {
        char const* label;
        double value_mib;
        double value_bps;
    } series[] = {
            {"Disk read", disk_read[i] / mib, disk_read[i]},
            {"Disk write", disk_write[i] / mib, disk_write[i]},
            {"Net RX", net_rx[i] / mib, net_rx[i]},
            {"Net TX", net_tx[i] / mib, net_tx[i]},
    };

    Series const* nearest = &series[0];
    double best_distance = std::abs(series[0].value_mib - mouse.y);
    for (auto const& item : series)
    {
        double const distance = std::abs(item.value_mib - mouse.y);
        if (distance < best_distance)
        {
            best_distance = distance;
            nearest = &item;
        }
    }

    ImPlot::Annotation(x[i],
                       nearest->value_mib,
                       ImVec4(0.45F, 0.70F, 1.0F, 1.0F),
                       ImVec2(8.0F, -12.0F),
                       true,
                       "%s",
                       nearest->label);
    ImGui::BeginTooltip();
    ImGui::Text("Time: %s", format_relative_time_label(x[i]).c_str());
    ImGui::Separator();
    ImGui::Text("Nearest: %s", nearest->label);
    ImGui::Text("Disk read: %s", format_rate(disk_read[i]).c_str());
    ImGui::Text("Disk write: %s", format_rate(disk_write[i]).c_str());
    ImGui::Text("Net RX: %s", format_rate(net_rx[i]).c_str());
    ImGui::Text("Net TX: %s", format_rate(net_tx[i]).c_str());
    ImGui::EndTooltip();
}

int compare_text(std::string const& lhs, std::string const& rhs)
{
    if (lhs < rhs)
    {
        return -1;
    }
    if (rhs < lhs)
    {
        return 1;
    }
    return 0;
}

char ascii_lower(char value)
{
    return static_cast<char>(std::tolower(static_cast<unsigned char>(value)));
}

bool contains_case_insensitive(std::string_view haystack, std::string_view needle)
{
    if (needle.empty())
    {
        return true;
    }
    return std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(), [](char lhs, char rhs) {
               return ascii_lower(lhs) == ascii_lower(rhs);
           }) != haystack.end();
}

template <typename T> int compare_value(T lhs, T rhs)
{
    if (lhs < rhs)
    {
        return -1;
    }
    if (rhs < lhs)
    {
        return 1;
    }
    return 0;
}

int compare_process_rows(ProcessRow const* lhs, ProcessRow const* rhs, ImGuiTableSortSpecs const* sort_specs)
{
    for (int n = 0; n < sort_specs->SpecsCount; ++n)
    {
        ImGuiTableColumnSortSpecs const& spec = sort_specs->Specs[n];
        int result = 0;
        switch (spec.ColumnIndex)
        {
            case 0:
                result = compare_value(lhs->info.pid, rhs->info.pid);
                break;
            case 1:
                result = compare_text(lhs->info.name, rhs->info.name);
                break;
            case 2:
                result = compare_text(lhs->info.user, rhs->info.user);
                break;
            case 3:
                result = compare_text(lhs->info.state, rhs->info.state);
                break;
            case 4:
                result = compare_value(lhs->metrics.cpu_percent, rhs->metrics.cpu_percent);
                break;
            case 5:
                result = compare_value(lhs->metrics.rss_bytes, rhs->metrics.rss_bytes);
                break;
            case 6:
                result = compare_value(lhs->metrics.read_bytes_per_sec, rhs->metrics.read_bytes_per_sec);
                break;
            case 7:
                result = compare_value(lhs->metrics.write_bytes_per_sec, rhs->metrics.write_bytes_per_sec);
                break;
            case 8:
                result = compare_value(lhs->metrics.rx_bytes_per_sec, rhs->metrics.rx_bytes_per_sec);
                break;
            case 9:
                result = compare_value(lhs->metrics.tx_bytes_per_sec, rhs->metrics.tx_bytes_per_sec);
                break;
            case 10:
                result = compare_value(lhs->info.fd_count, rhs->info.fd_count);
                break;
            default:
                result = compare_value(lhs->info.pid, rhs->info.pid);
                break;
        }

        if (result != 0)
        {
            return spec.SortDirection == ImGuiSortDirection_Descending ? -result : result;
        }
    }
    return compare_value(lhs->info.pid, rhs->info.pid);
}

bool process_matches_filter(ProcessRow const& row, std::string const& filter)
{
    if (filter.empty())
    {
        return true;
    }

    auto const pid = std::to_string(row.info.pid);
    return contains_case_insensitive(pid, filter) || contains_case_insensitive(row.info.name, filter) ||
           contains_case_insensitive(row.info.command, filter) || contains_case_insensitive(row.info.user, filter) ||
           contains_case_insensitive(row.info.state, filter) || contains_case_insensitive(row.info.exe_path, filter);
}

bool process_info_matches_filter(ProcessInfo const& info, std::string const& filter)
{
    if (filter.empty())
    {
        return true;
    }
    auto const pid = std::to_string(info.pid);
    auto const ppid = std::to_string(info.ppid);
    return contains_case_insensitive(pid, filter) || contains_case_insensitive(ppid, filter) ||
           contains_case_insensitive(info.name, filter) || contains_case_insensitive(info.command, filter) ||
           contains_case_insensitive(info.user, filter) || contains_case_insensitive(info.state, filter) ||
           contains_case_insensitive(info.exe_path, filter) || contains_case_insensitive(info.cwd, filter);
}

float process_name_column_width(std::vector<ProcessRow const*> const& rows)
{
    float widest = 0.0F;
    for (auto const* row : rows)
    {
        if (row == nullptr)
        {
            continue;
        }
        widest = std::max(widest, ImGui::CalcTextSize(row->info.name.c_str()).x);
    }

    float const padding = ImGui::GetStyle().CellPadding.x * 2.0F + 32.0F;
    return std::clamp(widest + padding, 260.0F, 520.0F);
}

bool thread_matches_filter(ThreadInfo const& thread, std::string const& filter)
{
    if (filter.empty())
    {
        return true;
    }
    return contains_case_insensitive(std::to_string(thread.tid), filter) ||
           contains_case_insensitive(thread.name, filter) || contains_case_insensitive(thread.state, filter);
}

bool fd_matches_filter(FileDescriptorInfo const& fd, std::string const& filter)
{
    if (filter.empty())
    {
        return true;
    }
    return contains_case_insensitive(std::to_string(fd.fd), filter) || contains_case_insensitive(fd.kind, filter) ||
           contains_case_insensitive(fd.target, filter);
}

bool map_matches_filter(MemoryMapInfo const& map, std::string const& filter)
{
    if (filter.empty())
    {
        return true;
    }
    return contains_case_insensitive(map.permissions, filter) || contains_case_insensitive(map.device, filter) ||
           contains_case_insensitive(std::to_string(map.inode), filter) || contains_case_insensitive(map.path, filter);
}

bool detail_socket_matches_filter(SocketInfo const& socket, std::string const& filter)
{
    if (filter.empty())
    {
        return true;
    }
    return contains_case_insensitive(socket.protocol, filter) ||
           contains_case_insensitive(format_endpoint(socket, true), filter) ||
           contains_case_insensitive(format_endpoint(socket, false), filter) ||
           contains_case_insensitive(socket.state, filter) ||
           contains_case_insensitive(std::to_string(socket.uid), filter) ||
           contains_case_insensitive(std::to_string(socket.inode), filter);
}

struct PortFilter
{
    bool valid = true;
    std::vector<std::pair<uint16_t, uint16_t>> ranges;
};

PortFilter parse_port_filter(std::string_view input)
{
    PortFilter filter;
    auto const text = linux_helpers::trim(std::string(input));
    if (text.empty())
    {
        return filter;
    }

    std::size_t start = 0;
    while (start <= text.size())
    {
        auto const comma = text.find(',', start);
        auto const token =
                linux_helpers::trim(text.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
        if (token.empty())
        {
            filter.valid = false;
            return filter;
        }

        auto const dash = token.find('-');
        auto const parse_port = [](std::string_view value) -> std::optional<uint16_t> {
            auto const parsed = linux_helpers::parse_u64(value);
            if (!parsed || *parsed > 65535)
            {
                return std::nullopt;
            }
            return static_cast<uint16_t>(*parsed);
        };

        std::optional<uint16_t> first;
        std::optional<uint16_t> last;
        if (dash == std::string::npos)
        {
            first = parse_port(token);
            last = first;
        }
        else
        {
            first = parse_port(std::string_view(token).substr(0, dash));
            last = parse_port(std::string_view(token).substr(dash + 1));
        }
        if (!first || !last || *first > *last)
        {
            filter.valid = false;
            return filter;
        }
        filter.ranges.push_back({*first, *last});
        if (comma == std::string::npos)
        {
            break;
        }
        start = comma + 1;
    }
    return filter;
}

bool port_in_filter(uint16_t port, PortFilter const& filter)
{
    if (filter.ranges.empty())
    {
        return true;
    }
    return std::any_of(filter.ranges.begin(), filter.ranges.end(), [&](auto const& range) {
        return port >= range.first && port <= range.second;
    });
}

bool socket_matches_port_filter(SocketInfo const& socket, PortFilter const& filter)
{
    return filter.valid && (port_in_filter(socket.local_port, filter) || port_in_filter(socket.remote_port, filter));
}

bool environment_matches_filter(std::string const& key, std::string const& value, std::string const& filter)
{
    return filter.empty() || contains_case_insensitive(key, filter) || contains_case_insensitive(value, filter);
}

std::optional<int> cpu_index_from_id(std::string const& id)
{
    if (!id.starts_with("cpu") || id.size() <= 3)
    {
        return std::nullopt;
    }
    int index = 0;
    char const* begin = id.data() + 3;
    char const* end = id.data() + id.size();
    auto const [ptr, ec] = std::from_chars(begin, end, index);
    if (ec == std::errc{} && ptr == end && index >= 0)
    {
        return index;
    }
    return std::nullopt;
}

std::vector<int> available_cpu_indexes(PerformanceSnapshot const& performance)
{
    std::vector<int> cpus;
    cpus.reserve(performance.cpus.size());
    for (auto const& cpu : performance.cpus)
    {
        if (auto index = cpu_index_from_id(cpu.id))
        {
            cpus.push_back(*index);
        }
    }
    std::sort(cpus.begin(), cpus.end());
    cpus.erase(std::unique(cpus.begin(), cpus.end()), cpus.end());
    return cpus;
}

int compare_socket_rows(SocketInfo const* lhs, SocketInfo const* rhs, ImGuiTableSortSpecs const* sort_specs)
{
    for (int n = 0; n < sort_specs->SpecsCount; ++n)
    {
        ImGuiTableColumnSortSpecs const& spec = sort_specs->Specs[n];
        int result = 0;
        switch (spec.ColumnIndex)
        {
            case 0:
                result = compare_text(lhs->protocol, rhs->protocol);
                break;
            case 1:
                result = compare_text(format_endpoint(*lhs, true), format_endpoint(*rhs, true));
                break;
            case 2:
                result = compare_text(format_endpoint(*lhs, false), format_endpoint(*rhs, false));
                break;
            case 3:
                result = compare_text(lhs->state, rhs->state);
                break;
            case 4:
                result = compare_value(lhs->pid.value_or(0), rhs->pid.value_or(0));
                break;
            case 5:
                result = compare_text(lhs->process_name, rhs->process_name);
                break;
            case 6:
                result = compare_value(lhs->rx_bytes_per_sec, rhs->rx_bytes_per_sec);
                break;
            case 7:
                result = compare_value(lhs->tx_bytes_per_sec, rhs->tx_bytes_per_sec);
                break;
            case 8:
                result = compare_value(lhs->inode, rhs->inode);
                break;
            default:
                result = compare_value(lhs->local_port, rhs->local_port);
                break;
        }
        if (result != 0)
        {
            return spec.SortDirection == ImGuiSortDirection_Descending ? -result : result;
        }
    }
    return compare_value(lhs->inode, rhs->inode);
}

bool socket_matches_filter(SocketInfo const& socket, std::string const& filter)
{
    if (filter.empty())
    {
        return true;
    }

    auto const local = format_endpoint(socket, true);
    auto const remote = format_endpoint(socket, false);
    auto const inode = std::to_string(socket.inode);
    auto const pid = socket.pid ? std::to_string(*socket.pid) : std::string{};
    return contains_case_insensitive(local, filter) || contains_case_insensitive(remote, filter) ||
           contains_case_insensitive(socket.process_name, filter) || contains_case_insensitive(socket.state, filter) ||
           contains_case_insensitive(socket.protocol, filter) || contains_case_insensitive(inode, filter) ||
           contains_case_insensitive(pid, filter);
}

std::string disk_kind_text(DiskSample const& disk)
{
    if (disk.partition)
    {
        return "Partition";
    }
    if (disk.removable)
    {
        return "Removable";
    }
    return disk.rotational ? "HDD" : "SSD/NVMe";
}

double disk_total_iops(DiskSample const& disk)
{
    return disk.read_iops + disk.write_iops;
}

double disk_await_ms(DiskSample const& disk)
{
    if (disk.avg_read_latency_ms <= 0.0)
    {
        return disk.avg_write_latency_ms;
    }
    if (disk.avg_write_latency_ms <= 0.0)
    {
        return disk.avg_read_latency_ms;
    }
    return std::max(disk.avg_read_latency_ms, disk.avg_write_latency_ms);
}

bool disk_matches_filter(DiskSample const& disk, std::string const& filter)
{
    if (filter.empty())
    {
        return true;
    }
    auto const major_minor = std::to_string(disk.major) + ":" + std::to_string(disk.minor);
    return contains_case_insensitive(disk.name, filter) || contains_case_insensitive(disk_kind_text(disk), filter) ||
           contains_case_insensitive(disk.model, filter) || contains_case_insensitive(disk.vendor, filter) ||
           contains_case_insensitive(disk.scheduler, filter) || contains_case_insensitive(major_minor, filter);
}

bool mount_matches_filter(MountSample const& mount, std::string const& filter)
{
    if (filter.empty())
    {
        return true;
    }
    return contains_case_insensitive(mount.mount_point, filter) || contains_case_insensitive(mount.source, filter) ||
           contains_case_insensitive(mount.filesystem, filter) || contains_case_insensitive(mount.options, filter);
}

int compare_disk_rows(DiskSample const* lhs, DiskSample const* rhs, ImGuiTableSortSpecs const* sort_specs)
{
    for (int n = 0; n < sort_specs->SpecsCount; ++n)
    {
        ImGuiTableColumnSortSpecs const& spec = sort_specs->Specs[n];
        int result = 0;
        switch (spec.ColumnIndex)
        {
            case 0:
                result = compare_text(lhs->name, rhs->name);
                break;
            case 1:
                result = compare_text(disk_kind_text(*lhs), disk_kind_text(*rhs));
                break;
            case 2:
                result = compare_value(lhs->size_bytes, rhs->size_bytes);
                break;
            case 3:
                result = compare_value(lhs->read_bytes_per_sec, rhs->read_bytes_per_sec);
                break;
            case 4:
                result = compare_value(lhs->write_bytes_per_sec, rhs->write_bytes_per_sec);
                break;
            case 5:
                result = compare_value(disk_total_iops(*lhs), disk_total_iops(*rhs));
                break;
            case 6:
                result = compare_value(lhs->utilization_percent, rhs->utilization_percent);
                break;
            case 7:
                result = compare_value(disk_await_ms(*lhs), disk_await_ms(*rhs));
                break;
            case 8:
                result = compare_value(lhs->avg_queue_depth, rhs->avg_queue_depth);
                break;
            case 9:
                result = compare_value(lhs->in_flight, rhs->in_flight);
                break;
            case 10:
                result = compare_text(lhs->scheduler, rhs->scheduler);
                break;
            default:
                result = compare_text(lhs->name, rhs->name);
                break;
        }
        if (result != 0)
        {
            return spec.SortDirection == ImGuiSortDirection_Descending ? -result : result;
        }
    }
    return compare_text(lhs->name, rhs->name);
}

int compare_mount_rows(MountSample const* lhs, MountSample const* rhs, ImGuiTableSortSpecs const* sort_specs)
{
    for (int n = 0; n < sort_specs->SpecsCount; ++n)
    {
        ImGuiTableColumnSortSpecs const& spec = sort_specs->Specs[n];
        int result = 0;
        switch (spec.ColumnIndex)
        {
            case 0:
                result = compare_text(lhs->mount_point, rhs->mount_point);
                break;
            case 1:
                result = compare_text(lhs->source, rhs->source);
                break;
            case 2:
                result = compare_text(lhs->filesystem, rhs->filesystem);
                break;
            case 3:
                result = compare_value(lhs->used_percent, rhs->used_percent);
                break;
            case 4:
                result = compare_value(lhs->used_bytes, rhs->used_bytes);
                break;
            case 5:
                result = compare_value(lhs->available_bytes, rhs->available_bytes);
                break;
            case 6:
                result = compare_value(lhs->total_bytes, rhs->total_bytes);
                break;
            default:
                result = compare_text(lhs->mount_point, rhs->mount_point);
                break;
        }
        if (result != 0)
        {
            return spec.SortDirection == ImGuiSortDirection_Descending ? -result : result;
        }
    }
    return compare_text(lhs->mount_point, rhs->mount_point);
}

int compare_service_rows(ServiceUnit const* lhs, ServiceUnit const* rhs, ImGuiTableSortSpecs const* sort_specs)
{
    for (int n = 0; n < sort_specs->SpecsCount; ++n)
    {
        ImGuiTableColumnSortSpecs const& spec = sort_specs->Specs[n];
        int result = 0;
        switch (spec.ColumnIndex)
        {
            case 0:
                result = compare_text(lhs->name, rhs->name);
                break;
            case 1:
                result = compare_text(lhs->scope, rhs->scope);
                break;
            case 2:
                result = compare_text(lhs->kind, rhs->kind);
                break;
            case 3:
                result = compare_text(lhs->load_state, rhs->load_state);
                break;
            case 4:
                result = compare_text(lhs->active_state + "/" + lhs->sub_state,
                                      rhs->active_state + "/" + rhs->sub_state);
                break;
            case 5:
                result = compare_text(lhs->description, rhs->description);
                break;
            default:
                result = compare_text(lhs->name, rhs->name);
                break;
        }
        if (result != 0)
        {
            return spec.SortDirection == ImGuiSortDirection_Descending ? -result : result;
        }
    }
    return compare_text(lhs->name, rhs->name);
}

int compare_startup_rows(StartupEntry const* lhs, StartupEntry const* rhs, ImGuiTableSortSpecs const* sort_specs)
{
    for (int n = 0; n < sort_specs->SpecsCount; ++n)
    {
        ImGuiTableColumnSortSpecs const& spec = sort_specs->Specs[n];
        int result = 0;
        switch (spec.ColumnIndex)
        {
            case 0:
                result = compare_value(lhs->enabled, rhs->enabled);
                break;
            case 1:
                result = compare_text(lhs->name, rhs->name);
                break;
            case 2:
                result = compare_text(lhs->kind, rhs->kind);
                break;
            case 3:
                result = compare_text(lhs->source, rhs->source);
                break;
            case 4:
                result = compare_text((lhs->hidden ? "hidden " : "") + std::string(lhs->duplicate ? "duplicate" : ""),
                                      (rhs->hidden ? "hidden " : "") + std::string(rhs->duplicate ? "duplicate" : ""));
                break;
            case 5:
                result = compare_text(lhs->command, rhs->command);
                break;
            default:
                result = compare_text(lhs->name, rhs->name);
                break;
        }
        if (result != 0)
        {
            return spec.SortDirection == ImGuiSortDirection_Descending ? -result : result;
        }
    }
    return compare_text(lhs->name, rhs->name);
}

std::string startup_entry_key(StartupEntry const& entry)
{
    return entry.source + "\n" + entry.kind + "\n" + entry.path + "\n" + entry.name + "\n" + entry.command;
}

std::string startup_flags_text(StartupEntry const& entry)
{
    std::string flags;
    if (entry.hidden)
    {
        flags += "hidden";
    }
    if (entry.duplicate)
    {
        if (!flags.empty())
        {
            flags += ", ";
        }
        flags += "duplicate";
    }
    return flags.empty() ? "-" : flags;
}

std::string startup_systemd_scope(StartupEntry const& entry)
{
    return entry.source == "systemd-user" ? "user" : "system";
}

std::string service_unit_label(std::string_view scope, std::string_view name)
{
    return std::string(scope) + " unit " + std::string(name);
}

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

struct EventLogEntry
{
    std::chrono::system_clock::time_point at;
    std::string kind;
    std::string message;
    bool ok = true;
};

std::string format_event_time(std::chrono::system_clock::time_point at, char const* format)
{
    auto const time = std::chrono::system_clock::to_time_t(at);
    std::tm local_time{};
    localtime_r(&time, &local_time);
    char buffer[32]{};
    std::strftime(buffer, sizeof(buffer), format, &local_time);
    return buffer;
}

bool event_matches_filter(EventLogEntry const& event, std::string const& filter, bool errors_only)
{
    if (errors_only && event.ok)
    {
        return false;
    }
    if (filter.empty())
    {
        return true;
    }
    auto const result = event.ok ? std::string("ok") : std::string("error");
    return contains_case_insensitive(event.kind, filter) || contains_case_insensitive(result, filter) ||
           contains_case_insensitive(event.message, filter);
}

std::string event_log_text_newest_first(std::vector<EventLogEntry const*> const& events)
{
    std::ostringstream out;
    for (auto it = events.rbegin(); it != events.rend(); ++it)
    {
        auto const& event = **it;
        out << format_event_time(event.at, "%F %T") << " [" << event.kind << "] " << (event.ok ? "ok" : "error") << " "
            << event.message << "\n";
    }
    return out.str();
}

std::filesystem::path event_export_path(ConfigStore const& config_store)
{
    auto const parent = config_store.path().parent_path();
    if (!parent.empty())
    {
        return parent / "events.log";
    }
    return "oit-events.log";
}

std::string process_event_message(ProcessEvent const& event)
{
    std::ostringstream out;
    out << event.kind << " pid " << event.pid;
    if (event.ppid > 0)
    {
        out << " ppid " << event.ppid;
    }
    if (event.kind == "exit")
    {
        out << " code " << event.exit_code;
    }
    if (!event.command.empty())
    {
        out << " " << event.command;
    }
    return out.str();
}

std::filesystem::path process_details_export_path(ConfigStore const& config_store, Pid pid)
{
    auto const parent = config_store.path().parent_path();
    auto const file = "process-" + std::to_string(pid) + ".txt";
    if (!parent.empty())
    {
        return parent / file;
    }
    return file;
}

std::string process_info_line(ProcessInfo const& info)
{
    std::ostringstream out;
    out << "PID " << info.pid << " | PPID " << info.ppid << " | " << info.name << " | user " << info.user << " | state "
        << info.state;
    return out.str();
}

std::string process_details_text(ProcessDetails const& details)
{
    std::ostringstream out;
    out << process_info_line(details.info) << "\n";
    out << "Command: " << details.info.command << "\n";
    out << "Executable: " << details.info.exe_path << "\n";
    out << "CWD: " << details.info.cwd << "\n";
    out << "Threads: " << details.info.thread_count << "\n";
    out << "Priority/Nice: " << details.info.priority << " / " << details.info.nice << "\n";
    out << "RSS: " << format_bytes(details.info.rss_bytes) << "\n";
    out << "VMS: " << format_bytes(details.info.vms_bytes) << "\n";
    out << "Swap: " << format_bytes(details.info.swap_bytes) << "\n";
    out << "Read bytes: " << format_bytes(details.info.read_bytes) << "\n";
    out << "Write bytes: " << format_bytes(details.info.write_bytes) << "\n\n";

    out << "Parent\n";
    if (details.parent)
    {
        out << process_info_line(*details.parent) << "\n";
    }
    else
    {
        out << "-\n";
    }

    out << "\nChildren (" << details.children.size() << ")\n";
    for (auto const& child : details.children)
    {
        out << process_info_line(child) << "\n";
    }

    out << "\nThreads (" << details.threads.size() << ")\n";
    for (auto const& thread : details.threads)
    {
        out << thread.tid << "\t" << thread.name << "\t" << thread.state << "\tpriority " << thread.priority
            << "\tnice " << thread.nice << "\n";
    }

    out << "\nFile descriptors (" << details.fds.size() << ")\n";
    for (auto const& fd : details.fds)
    {
        out << fd.fd << "\t" << fd.kind << "\t" << fd.target << "\n";
    }

    out << "\nSockets (" << details.sockets.size() << ")\n";
    for (auto const& socket : details.sockets)
    {
        out << socket.protocol << "\t" << format_endpoint(socket, true) << "\t" << format_endpoint(socket, false)
            << "\t" << socket.state << "\tinode " << socket.inode << "\n";
    }

    out << "\nMemory maps (" << details.maps.size() << ")\n";
    for (auto const& map : details.maps)
    {
        out << "0x" << std::hex << map.start << "-0x" << map.end << std::dec << "\t" << map.permissions << "\t"
            << map.inode << "\t" << map.path << "\n";
    }

    out << "\nEnvironment (" << details.environment.size() << ")\n";
    for (auto const& [key, value] : details.environment)
    {
        out << key << "=" << value << "\n";
    }

    out << "\nSecurity\n";
    out << "UID: real " << details.credentials.real_uid << " effective " << details.credentials.effective_uid
        << " saved " << details.credentials.saved_uid << " fs " << details.credentials.fs_uid << "\n";
    out << "GID: real " << details.credentials.real_gid << " effective " << details.credentials.effective_gid
        << " saved " << details.credentials.saved_gid << " fs " << details.credentials.fs_gid << "\n";
    out << "CapEff: " << details.credentials.capabilities_effective << "\n";
    out << "CapPrm: " << details.credentials.capabilities_permitted << "\n";
    out << "Seccomp: " << details.credentials.seccomp << "\n";
    out << "NoNewPrivs: " << details.credentials.no_new_privs << "\n";

    out << "\nNamespaces\n";
    for (auto const& [name, link] : details.namespaces.links)
    {
        out << name << ": " << link << "\n";
    }

    out << "\nCgroups\n";
    for (auto const& entry : details.cgroup.entries)
    {
        out << entry << "\n";
    }
    return out.str();
}

bool bpf_collector_loaded(BpfRuntimeStatus const& status, std::string_view collector)
{
    std::string const loaded = std::string(collector) + ": loaded";
    return std::any_of(status.collectors.begin(), status.collectors.end(), [&](std::string const& item) {
        return item == loaded;
    });
}

void help_marker(char const* text)
{
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
    {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0F);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void table_header_tooltip(char const* text)
{
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
    {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0F);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

char const* process_action_label(ProcessAction action)
{
    switch (action)
    {
        case ProcessAction::terminate:
            return "terminate";
        case ProcessAction::kill:
            return "kill";
        case ProcessAction::terminate_tree:
            return "terminate tree";
        case ProcessAction::kill_tree:
            return "kill tree";
        case ProcessAction::terminate_group:
            return "terminate group";
        case ProcessAction::kill_group:
            return "kill group";
        case ProcessAction::stop:
            return "suspend";
        case ProcessAction::resume:
            return "resume";
        case ProcessAction::freeze_cgroup:
            return "freeze cgroup";
        case ProcessAction::thaw_cgroup:
            return "thaw cgroup";
        case ProcessAction::set_priority:
            return "set priority";
        case ProcessAction::set_affinity:
            return "set affinity";
    }
    return "action";
}

ActionResult run_process_action(ProcessController const& controller, ProcessActionRequest const& request)
{
    if (request.pid <= 0)
    {
        return {false, "invalid PID"};
    }

    switch (request.action)
    {
        case ProcessAction::terminate:
            return controller.terminate(request.pid);
        case ProcessAction::kill:
            return controller.kill(request.pid);
        case ProcessAction::terminate_tree:
            return controller.terminate_tree(request.pid);
        case ProcessAction::kill_tree:
            return controller.kill_tree(request.pid);
        case ProcessAction::terminate_group:
            return controller.terminate_group(request.pid);
        case ProcessAction::kill_group:
            return controller.kill_group(request.pid);
        case ProcessAction::stop:
            return controller.stop(request.pid);
        case ProcessAction::resume:
            return controller.resume(request.pid);
        case ProcessAction::freeze_cgroup:
            return controller.freeze_cgroup(request.pid);
        case ProcessAction::thaw_cgroup:
            return controller.thaw_cgroup(request.pid);
        case ProcessAction::set_priority:
            return controller.set_priority(request.pid, request.nice);
        case ProcessAction::set_affinity:
            if (request.cpus.empty())
            {
                return {false, "select at least one CPU"};
            }
            return controller.set_affinity(request.pid, request.cpus);
    }
    return {false, "unknown process action"};
}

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

char const* service_action_label(ServiceAction action)
{
    switch (action)
    {
        case ServiceAction::start:
            return "start";
        case ServiceAction::stop:
            return "stop";
        case ServiceAction::restart:
            return "restart";
        case ServiceAction::reload:
            return "reload";
        case ServiceAction::enable:
            return "enable";
        case ServiceAction::disable:
            return "disable";
        case ServiceAction::mask:
            return "mask";
        case ServiceAction::unmask:
            return "unmask";
        case ServiceAction::preset:
            return "preset";
    }
    return "action";
}

ActionResult
run_service_action(SystemdProvider const& systemd, ServiceAction action, UnitName const& unit, std::string const& scope)
{
    switch (action)
    {
        case ServiceAction::start:
            return systemd.start(unit, scope);
        case ServiceAction::stop:
            return systemd.stop(unit, scope);
        case ServiceAction::restart:
            return systemd.restart(unit, scope);
        case ServiceAction::reload:
            return systemd.reload(unit, scope);
        case ServiceAction::enable:
            return systemd.enable(unit, scope);
        case ServiceAction::disable:
            return systemd.disable(unit, scope);
        case ServiceAction::mask:
            return systemd.mask(unit, scope);
        case ServiceAction::unmask:
            return systemd.unmask(unit, scope);
        case ServiceAction::preset:
            return systemd.preset(unit, scope);
    }
    return {false, "unknown service action"};
}

struct SnapshotWorkerStatus
{
    bool sampling = false;
    bool has_snapshot = false;
    uint64_t generation = 0;
    std::string last_error;
};

class SnapshotWorker
{
public:
    ~SnapshotWorker() { stop(); }

    void start()
    {
        {
            std::lock_guard lock(mutex_);
            if (running_)
            {
                return;
            }
            running_ = true;
            refresh_requested_ = true;
        }
        worker_ = std::thread(&SnapshotWorker::run_loop, this);
    }

    void stop()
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

    void set_refresh_ms(int refresh_ms)
    {
        {
            std::lock_guard lock(mutex_);
            refresh_ms_ = std::clamp(refresh_ms, 250, 5000);
        }
        cv_.notify_all();
    }

    void set_periodic_enabled(bool enabled)
    {
        {
            std::lock_guard lock(mutex_);
            periodic_enabled_ = enabled;
        }
        cv_.notify_all();
    }

    void request_refresh()
    {
        {
            std::lock_guard lock(mutex_);
            refresh_requested_ = true;
        }
        cv_.notify_all();
    }

    [[nodiscard]] bool try_consume(SystemSnapshot& out, uint64_t& seen_generation)
    {
        std::lock_guard lock(mutex_);
        if (!has_snapshot_ || generation_ == seen_generation)
        {
            return false;
        }
        out = latest_;
        seen_generation = generation_;
        return true;
    }

    [[nodiscard]] SnapshotWorkerStatus status() const
    {
        std::lock_guard lock(mutex_);
        return SnapshotWorkerStatus{sampling_, has_snapshot_, generation_, last_error_};
    }

private:
    void run_loop()
    {
        LinuxSampler sampler;
        std::vector<ServiceUnit> cached_services;
        std::vector<StartupEntry> cached_startup;
        std::vector<SocketInfo> cached_connections;
        auto last_static = std::chrono::steady_clock::time_point::min();
        auto last_connections = std::chrono::steady_clock::time_point::min();

        while (true)
        {
            bool force_full = false;
            {
                std::unique_lock lock(mutex_);
                if (!running_)
                {
                    break;
                }
                if (!refresh_requested_ && !periodic_enabled_)
                {
                    cv_.wait(lock, [this] { return !running_ || refresh_requested_ || periodic_enabled_; });
                }
                else if (!refresh_requested_)
                {
                    cv_.wait_for(lock, std::chrono::milliseconds(refresh_ms_), [this] {
                        return !running_ || refresh_requested_ || !periodic_enabled_;
                    });
                }
                if (!running_)
                {
                    break;
                }
                if (!refresh_requested_ && !periodic_enabled_)
                {
                    continue;
                }
                force_full = refresh_requested_;
                refresh_requested_ = false;
                sampling_ = true;
            }

            try
            {
                auto const now = std::chrono::steady_clock::now();
                bool const collect_static = force_full || last_static == std::chrono::steady_clock::time_point::min() ||
                                            now - last_static >= std::chrono::seconds(15);
                bool const collect_connections = force_full ||
                                                 last_connections == std::chrono::steady_clock::time_point::min() ||
                                                 now - last_connections >= std::chrono::seconds(2);

                sampler.set_collect_services(collect_static);
                sampler.set_collect_startup(collect_static);
                sampler.set_collect_connections(collect_connections);

                auto snapshot = sampler.sample();
                if (collect_static)
                {
                    cached_services = snapshot.services;
                    cached_startup = snapshot.startup_entries;
                    last_static = now;
                }
                else
                {
                    snapshot.services = cached_services;
                    snapshot.startup_entries = cached_startup;
                }

                if (collect_connections)
                {
                    cached_connections = snapshot.connections;
                    last_connections = now;
                }
                else
                {
                    snapshot.connections = cached_connections;
                }

                {
                    std::lock_guard lock(mutex_);
                    latest_ = std::move(snapshot);
                    has_snapshot_ = true;
                    sampling_ = false;
                    ++generation_;
                    last_error_.clear();
                }
            }
            catch (std::exception const& error)
            {
                std::lock_guard lock(mutex_);
                sampling_ = false;
                last_error_ = error.what();
            }
            catch (...)
            {
                std::lock_guard lock(mutex_);
                sampling_ = false;
                last_error_ = "unknown sampler error";
            }
        }
    }

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    SystemSnapshot latest_;
    uint64_t generation_ = 0;
    int refresh_ms_ = 1000;
    bool running_ = false;
    bool periodic_enabled_ = true;
    bool refresh_requested_ = false;
    bool sampling_ = false;
    bool has_snapshot_ = false;
    std::string last_error_;
};

struct ProcessDetailsWorkerStatus
{
    bool loading = false;
    std::optional<Pid> loading_pid;
    bool has_details = false;
    uint64_t generation = 0;
    std::string last_error;
};

class ProcessDetailsWorker
{
public:
    ~ProcessDetailsWorker() { stop(); }

    void start()
    {
        {
            std::lock_guard lock(mutex_);
            if (running_)
            {
                return;
            }
            running_ = true;
        }
        worker_ = std::thread(&ProcessDetailsWorker::run_loop, this);
    }

    void stop()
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

    void request(Pid pid)
    {
        {
            std::lock_guard lock(mutex_);
            requested_pid_ = pid;
            last_error_.clear();
        }
        cv_.notify_all();
    }

    [[nodiscard]] bool try_consume(ProcessDetails& out, uint64_t& seen_generation)
    {
        std::lock_guard lock(mutex_);
        if (!has_details_ || generation_ == seen_generation)
        {
            return false;
        }
        out = latest_;
        seen_generation = generation_;
        return true;
    }

    [[nodiscard]] ProcessDetailsWorkerStatus status() const
    {
        std::lock_guard lock(mutex_);
        return ProcessDetailsWorkerStatus{loading_, loading_pid_, has_details_, generation_, last_error_};
    }

private:
    void run_loop()
    {
        ProcfsProvider procfs;
        while (true)
        {
            Pid pid = 0;
            {
                std::unique_lock lock(mutex_);
                cv_.wait(lock, [this] { return !running_ || requested_pid_.has_value(); });
                if (!running_)
                {
                    break;
                }
                pid = *requested_pid_;
                requested_pid_.reset();
                loading_ = true;
                loading_pid_ = pid;
            }

            try
            {
                auto details = procfs.read_process_details(pid);
                {
                    std::lock_guard lock(mutex_);
                    latest_ = std::move(details);
                    has_details_ = true;
                    loading_ = false;
                    loading_pid_.reset();
                    ++generation_;
                    last_error_.clear();
                }
            }
            catch (std::exception const& error)
            {
                std::lock_guard lock(mutex_);
                loading_ = false;
                loading_pid_.reset();
                last_error_ = error.what();
            }
            catch (...)
            {
                std::lock_guard lock(mutex_);
                loading_ = false;
                loading_pid_.reset();
                last_error_ = "unknown process details error";
            }
        }
    }

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    std::optional<Pid> requested_pid_;
    std::optional<Pid> loading_pid_;
    ProcessDetails latest_;
    uint64_t generation_ = 0;
    bool running_ = false;
    bool loading_ = false;
    bool has_details_ = false;
    std::string last_error_;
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
    ~ProcessActionWorker() { stop(); }

    void start()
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

    void stop()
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

    void request(ProcessActionRequest request)
    {
        {
            std::lock_guard lock(mutex_);
            requested_action_ = std::move(request);
        }
        cv_.notify_all();
    }

    [[nodiscard]] bool try_consume(ActionResult& out, uint64_t& seen_generation)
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

    [[nodiscard]] ProcessActionWorkerStatus status() const
    {
        std::lock_guard lock(mutex_);
        return ProcessActionWorkerStatus{
                executing_, executing_pid_, executing_action_, has_result_, generation_, last_result_};
    }

private:
    void run_loop()
    {
        ProcessController controller;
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
                result = run_process_action(controller, request);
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

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    std::optional<ProcessActionRequest> requested_action_;
    std::optional<ProcessAction> executing_action_;
    std::optional<Pid> executing_pid_;
    ActionResult last_result_;
    uint64_t generation_ = 0;
    bool running_ = false;
    bool executing_ = false;
    bool has_result_ = false;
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

enum class StartupAction
{
    enable_desktop,
    disable_desktop,
    save_desktop,
};

struct StartupActionRequest
{
    StartupAction action = StartupAction::enable_desktop;
    std::string path;
    std::string content;
};

enum class DiskAction
{
    sync_all,
    trim_ssds,
    drop_caches,
};

char const* disk_action_label(DiskAction action)
{
    switch (action)
    {
        case DiskAction::sync_all:
            return "sync all filesystems";
        case DiskAction::trim_ssds:
            return "trim SSDs";
        case DiskAction::drop_caches:
            return "drop filesystem caches";
    }
    return "disk action";
}

ActionResult disk_command_result(int rc, std::string success, std::string failure)
{
    if (rc == 0)
    {
        return {true, std::move(success)};
    }
    if (rc == -1)
    {
        return {false, failure + ": " + std::strerror(errno)};
    }
    if (WIFEXITED(rc))
    {
        int const code = WEXITSTATUS(rc);
        if (code == 126 || code == 127)
        {
            return {false, failure + ": command unavailable or authorization failed"};
        }
        return {false, failure + " (exit " + std::to_string(code) + ")"};
    }
    if (WIFSIGNALED(rc))
    {
        return {false, failure + " (signal " + std::to_string(WTERMSIG(rc)) + ")"};
    }
    return {false, std::move(failure)};
}

std::string shell_quote(std::string_view value)
{
    std::string quoted = "'";
    for (char const c : value)
    {
        if (c == '\'')
        {
            quoted += "'\\''";
        }
        else
        {
            quoted += c;
        }
    }
    quoted += "'";
    return quoted;
}

ActionResult run_disk_shell(std::string command, std::string success, std::string failure)
{
    command += " >/dev/null 2>&1";
    return disk_command_result(std::system(command.c_str()), std::move(success), std::move(failure));
}

ActionResult run_disk_action(DiskAction action)
{
    switch (action)
    {
        case DiskAction::sync_all:
            return run_disk_shell("/usr/bin/env sync", "filesystem sync completed", "filesystem sync failed");
        case DiskAction::trim_ssds:
            if (running_as_root())
            {
                return run_disk_shell("/usr/bin/env fstrim -av", "SSD trim completed", "SSD trim failed");
            }
            return run_disk_shell(
                    "/usr/bin/pkexec /usr/bin/env fstrim -av", "SSD trim completed with pkexec", "SSD trim failed");
        case DiskAction::drop_caches:
        {
            auto const inner = "sync; echo 3 > /proc/sys/vm/drop_caches";
            if (running_as_root())
            {
                return run_disk_shell(
                        "/usr/bin/sh -c " + shell_quote(inner), "filesystem caches dropped", "drop caches failed");
            }
            return run_disk_shell("/usr/bin/pkexec /usr/bin/sh -c " + shell_quote(inner),
                                  "filesystem caches dropped with pkexec",
                                  "drop caches failed");
        }
    }
    return {false, "unknown disk action"};
}

class ServiceActionWorker
{
public:
    ~ServiceActionWorker() { stop(); }

    void start()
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

    void stop()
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

    void request(ServiceAction action, UnitName unit, std::string scope)
    {
        {
            std::lock_guard lock(mutex_);
            requested_action_ = action;
            requested_unit_ = std::move(unit);
            requested_scope_ = std::move(scope);
        }
        cv_.notify_all();
    }

    [[nodiscard]] bool try_consume(ActionResult& out, uint64_t& seen_generation)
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

    [[nodiscard]] ServiceActionWorkerStatus status() const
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

private:
    void run_loop()
    {
        SystemdProvider systemd;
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
                result = run_service_action(systemd, action, unit, scope);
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

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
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

struct ServiceOverrideWorkerStatus
{
    bool running = false;
    std::optional<UnitName> unit;
    std::optional<std::string> scope;
    bool has_result = false;
    uint64_t generation = 0;
    ActionResult last_result;
};

class ServiceOverrideWorker
{
public:
    ~ServiceOverrideWorker() { stop(); }

    void start()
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

    void stop()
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

    void request(ServiceOverrideRequest request)
    {
        {
            std::lock_guard lock(mutex_);
            requested_ = std::move(request);
        }
        cv_.notify_all();
    }

    [[nodiscard]] bool try_consume(ActionResult& out, uint64_t& seen_generation)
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

    [[nodiscard]] ServiceOverrideWorkerStatus status() const
    {
        std::lock_guard lock(mutex_);
        return ServiceOverrideWorkerStatus{
                executing_, executing_unit_, executing_scope_, has_result_, generation_, last_result_};
    }

private:
    void run_loop()
    {
        SystemdProvider systemd;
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
                result = systemd.write_override(request.unit, request.scope, request.content);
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

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    std::optional<ServiceOverrideRequest> requested_;
    std::optional<UnitName> executing_unit_;
    std::optional<std::string> executing_scope_;
    ActionResult last_result_;
    uint64_t generation_ = 0;
    bool running_ = false;
    bool executing_ = false;
    bool has_result_ = false;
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
    ~StartupActionWorker() { stop(); }

    void start()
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

    void stop()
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

    void request(StartupActionRequest request)
    {
        {
            std::lock_guard lock(mutex_);
            requested_ = std::move(request);
        }
        cv_.notify_all();
    }

    [[nodiscard]] bool try_consume(ActionResult& out, uint64_t& seen_generation)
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

    [[nodiscard]] StartupActionWorkerStatus status() const
    {
        std::lock_guard lock(mutex_);
        return StartupActionWorkerStatus{executing_, executing_path_, has_result_, generation_, last_result_};
    }

private:
    void run_loop()
    {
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
                if (request.action == StartupAction::enable_desktop)
                {
                    result = set_desktop_entry_hidden(request.path, false);
                }
                else if (request.action == StartupAction::disable_desktop)
                {
                    result = set_desktop_entry_hidden(request.path, true);
                }
                else
                {
                    result = write_desktop_entry_file(request.path, request.content);
                }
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

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    std::optional<StartupActionRequest> requested_;
    std::optional<std::string> executing_path_;
    ActionResult last_result_;
    uint64_t generation_ = 0;
    bool running_ = false;
    bool executing_ = false;
    bool has_result_ = false;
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
    ~DiskActionWorker() { stop(); }

    void start()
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

    void stop()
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

    void request(DiskAction action)
    {
        {
            std::lock_guard lock(mutex_);
            requested_action_ = action;
        }
        cv_.notify_all();
    }

    [[nodiscard]] bool try_consume(ActionResult& out, uint64_t& seen_generation)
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

    [[nodiscard]] DiskActionWorkerStatus status() const
    {
        std::lock_guard lock(mutex_);
        return DiskActionWorkerStatus{executing_, executing_action_, has_result_, generation_, last_result_};
    }

private:
    void run_loop()
    {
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
                result = run_disk_action(action);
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

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    std::optional<DiskAction> requested_action_;
    std::optional<DiskAction> executing_action_;
    ActionResult last_result_;
    uint64_t generation_ = 0;
    bool running_ = false;
    bool executing_ = false;
    bool has_result_ = false;
};

struct DiskUsageNode
{
    std::string name;
    std::string path;
    uint64_t bytes = 0;
    uint64_t file_count = 0;
    uint64_t dir_count = 0;
    std::size_t hidden_children = 0;
    bool directory = false;
    bool unreadable = false;
    bool truncated = false;
    std::vector<DiskUsageNode> children;
};

struct DiskUsageItem
{
    std::string path;
    uint64_t bytes = 0;
    uint64_t file_count = 0;
    uint64_t dir_count = 0;
    bool directory = false;
};

struct DiskUsageResult
{
    std::string mount_point;
    DiskUsageNode root;
    std::vector<DiskUsageItem> top_items;
    uint64_t scanned_entries = 0;
    uint64_t skipped_entries = 0;
    uint64_t unreadable_entries = 0;
    double elapsed_seconds = 0.0;
    bool ok = false;
    bool cancelled = false;
    std::string message;
};

struct DiskUsageWorkerStatus
{
    bool running = false;
    std::optional<std::string> mount_point;
    bool has_result = false;
    uint64_t generation = 0;
    uint64_t scanned_entries = 0;
    std::string last_error;
};

constexpr std::size_t kDiskUsageTopItemLimit = 500;
constexpr std::size_t kDiskUsageMaxChildrenPerDirectory = 160;
constexpr int kDiskUsageMaxDepth = 64;

std::string path_display_name(std::filesystem::path const& path)
{
    if (path == path.root_path())
    {
        return path.string();
    }
    auto const filename = path.filename().string();
    return filename.empty() ? path.string() : filename;
}

uint64_t allocated_bytes(const struct stat& status)
{
    if (status.st_blocks > 0)
    {
        return static_cast<uint64_t>(status.st_blocks) * 512ULL;
    }
    return static_cast<uint64_t>(std::max<off_t>(status.st_size, 0));
}

std::string inode_key(const struct stat& status)
{
    return std::to_string(static_cast<unsigned long long>(status.st_dev)) + ":" +
           std::to_string(static_cast<unsigned long long>(status.st_ino));
}

bool compare_usage_items(DiskUsageItem const& lhs, DiskUsageItem const& rhs)
{
    if (lhs.bytes != rhs.bytes)
    {
        return lhs.bytes > rhs.bytes;
    }
    return lhs.path < rhs.path;
}

void trim_top_usage_items(std::vector<DiskUsageItem>& items)
{
    if (items.size() <= kDiskUsageTopItemLimit)
    {
        return;
    }
    std::nth_element(items.begin(),
                     items.begin() + static_cast<std::ptrdiff_t>(kDiskUsageTopItemLimit),
                     items.end(),
                     compare_usage_items);
    items.resize(kDiskUsageTopItemLimit);
}

struct DiskUsageScanContext
{
    DiskUsageResult& result;
    dev_t root_device = 0;
    std::atomic_bool* cancel = nullptr;
    std::unordered_set<std::string> seen_hardlinks;
    std::chrono::steady_clock::time_point last_progress{};
    uint64_t progress_entries = 0;
};

void record_usage_item(DiskUsageScanContext& context, DiskUsageNode const& node, int depth)
{
    if (depth == 0 || node.bytes == 0)
    {
        return;
    }
    context.result.top_items.push_back(
            DiskUsageItem{node.path, node.bytes, node.file_count, node.dir_count, node.directory});
    if (context.result.top_items.size() > kDiskUsageTopItemLimit * 4)
    {
        trim_top_usage_items(context.result.top_items);
    }
}

bool scan_cancelled(DiskUsageScanContext const& context)
{
    return context.cancel != nullptr && context.cancel->load();
}

std::optional<DiskUsageNode>
scan_usage_node(std::filesystem::path const& path, DiskUsageScanContext& context, int depth)
{
    if (scan_cancelled(context))
    {
        context.result.cancelled = true;
        return std::nullopt;
    }
    if (depth > kDiskUsageMaxDepth)
    {
        ++context.result.skipped_entries;
        return std::nullopt;
    }

    struct stat status{};
    if (lstat(path.c_str(), &status) != 0)
    {
        ++context.result.unreadable_entries;
        DiskUsageNode node;
        node.name = path_display_name(path);
        node.path = path.string();
        node.unreadable = true;
        return node;
    }

    if (status.st_dev != context.root_device)
    {
        ++context.result.skipped_entries;
        return std::nullopt;
    }

    ++context.result.scanned_entries;
    ++context.progress_entries;

    DiskUsageNode node;
    node.name = path_display_name(path);
    node.path = path.string();
    node.directory = S_ISDIR(status.st_mode) && !S_ISLNK(status.st_mode);
    node.bytes = allocated_bytes(status);
    node.file_count = node.directory ? 0 : 1;
    node.dir_count = node.directory ? 1 : 0;

    if (!node.directory)
    {
        if (S_ISREG(status.st_mode) && status.st_nlink > 1)
        {
            auto const insert_result = context.seen_hardlinks.insert(inode_key(status));
            if (!insert_result.second)
            {
                node.bytes = 0;
            }
        }
        record_usage_item(context, node, depth);
        return node;
    }

    if (depth >= kDiskUsageMaxDepth)
    {
        node.truncated = true;
        ++context.result.skipped_entries;
        record_usage_item(context, node, depth);
        return node;
    }

    std::error_code error;
    std::vector<DiskUsageNode> children;
    for (std::filesystem::directory_iterator it(
                 path, std::filesystem::directory_options::skip_permission_denied, error);
         !error && it != std::filesystem::directory_iterator();
         it.increment(error))
    {
        if (scan_cancelled(context))
        {
            context.result.cancelled = true;
            break;
        }
        if (auto child = scan_usage_node(it->path(), context, depth + 1))
        {
            node.bytes += child->bytes;
            node.file_count += child->file_count;
            node.dir_count += child->dir_count;
            if (child->bytes > 0 || child->unreadable)
            {
                children.push_back(std::move(*child));
            }
        }
    }
    if (error)
    {
        node.unreadable = true;
        ++context.result.unreadable_entries;
    }

    std::stable_sort(children.begin(), children.end(), [](auto const& lhs, auto const& rhs) {
        if (lhs.bytes != rhs.bytes)
        {
            return lhs.bytes > rhs.bytes;
        }
        return lhs.name < rhs.name;
    });
    if (children.size() > kDiskUsageMaxChildrenPerDirectory)
    {
        node.hidden_children = children.size() - kDiskUsageMaxChildrenPerDirectory;
        children.resize(kDiskUsageMaxChildrenPerDirectory);
        node.truncated = true;
    }
    node.children = std::move(children);
    record_usage_item(context, node, depth);
    return node;
}

DiskUsageResult scan_disk_usage(std::string const& mount_point, std::atomic_bool* cancel)
{
    DiskUsageResult result;
    result.mount_point = mount_point;
    auto const started = std::chrono::steady_clock::now();

    std::filesystem::path const root_path(mount_point);
    struct stat root_status{};
    if (lstat(root_path.c_str(), &root_status) != 0 || !S_ISDIR(root_status.st_mode))
    {
        result.ok = false;
        result.message = "mount path is not readable: " + mount_point;
        return result;
    }

    DiskUsageScanContext context{result, root_status.st_dev, cancel, {}, {}, 0};
    if (auto root = scan_usage_node(root_path, context, 0))
    {
        result.root = std::move(*root);
    }
    trim_top_usage_items(result.top_items);
    std::stable_sort(result.top_items.begin(), result.top_items.end(), compare_usage_items);
    result.elapsed_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    result.ok = !result.root.path.empty() && !result.cancelled;
    if (result.cancelled)
    {
        result.message = "analysis cancelled for " + mount_point;
    }
    else if (result.ok)
    {
        result.message = "analysis completed for " + mount_point;
    }
    else if (result.message.empty())
    {
        result.message = "analysis failed for " + mount_point;
    }
    return result;
}

class DiskUsageWorker
{
public:
    ~DiskUsageWorker() { stop(); }

    void start()
    {
        {
            std::lock_guard lock(mutex_);
            if (running_)
            {
                return;
            }
            running_ = true;
            cancel_.store(false);
        }
        worker_ = std::thread(&DiskUsageWorker::run_loop, this);
    }

    void stop()
    {
        {
            std::lock_guard lock(mutex_);
            if (!running_)
            {
                return;
            }
            running_ = false;
            cancel_.store(true);
        }
        cv_.notify_all();
        if (worker_.joinable())
        {
            worker_.join();
        }
    }

    void request(std::string mount_point)
    {
        {
            std::lock_guard lock(mutex_);
            requested_mount_ = std::move(mount_point);
            last_error_.clear();
        }
        cv_.notify_all();
    }

    [[nodiscard]] bool try_consume(DiskUsageResult& out, uint64_t& seen_generation)
    {
        std::lock_guard lock(mutex_);
        if (!has_result_ || generation_ == seen_generation)
        {
            return false;
        }
        out = latest_;
        seen_generation = generation_;
        return true;
    }

    [[nodiscard]] DiskUsageWorkerStatus status() const
    {
        std::lock_guard lock(mutex_);
        return DiskUsageWorkerStatus{
                scanning_, scanning_mount_, has_result_, generation_, progress_entries_, last_error_};
    }

private:
    void run_loop()
    {
        while (true)
        {
            std::string mount_point;
            {
                std::unique_lock lock(mutex_);
                cv_.wait(lock, [this] { return !running_ || requested_mount_.has_value(); });
                if (!running_)
                {
                    break;
                }
                mount_point = std::move(*requested_mount_);
                requested_mount_.reset();
                scanning_ = true;
                scanning_mount_ = mount_point;
                progress_entries_ = 0;
                cancel_.store(false);
            }

            DiskUsageResult result;
            try
            {
                result = scan_disk_usage(mount_point, &cancel_);
            }
            catch (std::exception const& error)
            {
                result.mount_point = mount_point;
                result.ok = false;
                result.message = error.what();
            }
            catch (...)
            {
                result.mount_point = mount_point;
                result.ok = false;
                result.message = "unknown disk usage analysis error";
            }

            {
                std::lock_guard lock(mutex_);
                latest_ = std::move(result);
                progress_entries_ = latest_.scanned_entries;
                last_error_ = latest_.ok ? std::string{} : latest_.message;
                has_result_ = true;
                scanning_ = false;
                scanning_mount_.reset();
                ++generation_;
            }
        }
    }

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    std::optional<std::string> requested_mount_;
    std::optional<std::string> scanning_mount_;
    DiskUsageResult latest_;
    std::atomic_bool cancel_{false};
    uint64_t generation_ = 0;
    uint64_t progress_entries_ = 0;
    bool running_ = false;
    bool scanning_ = false;
    bool has_result_ = false;
    std::string last_error_;
};

struct ServiceDetailsWorkerStatus
{
    bool loading = false;
    std::optional<UnitName> loading_unit;
    std::optional<std::string> loading_scope;
    bool has_details = false;
    uint64_t generation = 0;
    std::string last_error;
};

class ServiceDetailsWorker
{
public:
    ~ServiceDetailsWorker() { stop(); }

    void start()
    {
        {
            std::lock_guard lock(mutex_);
            if (running_)
            {
                return;
            }
            running_ = true;
        }
        worker_ = std::thread(&ServiceDetailsWorker::run_loop, this);
    }

    void stop()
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

    void request(UnitName unit, std::string scope)
    {
        {
            std::lock_guard lock(mutex_);
            requested_unit_ = std::move(unit);
            requested_scope_ = std::move(scope);
            last_error_.clear();
        }
        cv_.notify_all();
    }

    [[nodiscard]] bool try_consume(ServiceDetails& out, uint64_t& seen_generation)
    {
        std::lock_guard lock(mutex_);
        if (!has_details_ || generation_ == seen_generation)
        {
            return false;
        }
        out = latest_;
        seen_generation = generation_;
        return true;
    }

    [[nodiscard]] ServiceDetailsWorkerStatus status() const
    {
        std::lock_guard lock(mutex_);
        return ServiceDetailsWorkerStatus{
                loading_, loading_unit_, loading_scope_, has_details_, generation_, last_error_};
    }

private:
    void run_loop()
    {
        SystemdProvider systemd;
        while (true)
        {
            UnitName unit;
            std::string scope = "system";
            {
                std::unique_lock lock(mutex_);
                cv_.wait(lock, [this] { return !running_ || requested_unit_.has_value(); });
                if (!running_)
                {
                    break;
                }
                unit = std::move(*requested_unit_);
                scope = std::move(requested_scope_);
                requested_unit_.reset();
                loading_ = true;
                loading_unit_ = unit;
                loading_scope_ = scope;
            }

            try
            {
                auto details = systemd.read_details(unit, scope);
                {
                    std::lock_guard lock(mutex_);
                    latest_ = std::move(details);
                    has_details_ = true;
                    loading_ = false;
                    loading_unit_.reset();
                    loading_scope_.reset();
                    ++generation_;
                    last_error_.clear();
                }
            }
            catch (std::exception const& error)
            {
                std::lock_guard lock(mutex_);
                loading_ = false;
                loading_unit_.reset();
                loading_scope_.reset();
                last_error_ = error.what();
            }
            catch (...)
            {
                std::lock_guard lock(mutex_);
                loading_ = false;
                loading_unit_.reset();
                loading_scope_.reset();
                last_error_ = "unknown service details error";
            }
        }
    }

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    std::optional<UnitName> requested_unit_;
    std::string requested_scope_ = "system";
    std::optional<UnitName> loading_unit_;
    std::optional<std::string> loading_scope_;
    ServiceDetails latest_;
    uint64_t generation_ = 0;
    bool running_ = false;
    bool loading_ = false;
    bool has_details_ = false;
    std::string last_error_;
};

std::optional<std::string> reverse_lookup_address(std::string const& address)
{
    if (is_wildcard_address(address))
    {
        return std::nullopt;
    }

    sockaddr_storage storage{};
    socklen_t length = 0;
    if (sockaddr_in addr4{}; inet_pton(AF_INET, address.c_str(), &addr4.sin_addr) == 1)
    {
        addr4.sin_family = AF_INET;
        std::memcpy(&storage, &addr4, sizeof(addr4));
        length = sizeof(addr4);
    }
    else if (sockaddr_in6 addr6{}; inet_pton(AF_INET6, address.c_str(), &addr6.sin6_addr) == 1)
    {
        addr6.sin6_family = AF_INET6;
        std::memcpy(&storage, &addr6, sizeof(addr6));
        length = sizeof(addr6);
    }
    else
    {
        return std::nullopt;
    }

    char host[NI_MAXHOST]{};
    int const rc = getnameinfo(
            reinterpret_cast<sockaddr const*>(&storage), length, host, sizeof(host), nullptr, 0, NI_NAMEREQD);
    if (rc != 0 || host[0] == '\0' || address == host)
    {
        return std::nullopt;
    }
    return std::string(host);
}

class HostnameResolver
{
public:
    ~HostnameResolver() { stop(); }

    void start()
    {
        {
            std::lock_guard lock(mutex_);
            if (running_)
            {
                return;
            }
            running_ = true;
        }
        worker_ = std::thread(&HostnameResolver::run_loop, this);
    }

    void stop()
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

    void request(std::vector<std::string> const& addresses)
    {
        bool added = false;
        {
            std::lock_guard lock(mutex_);
            for (auto const& address : addresses)
            {
                if (is_wildcard_address(address) || cache_.contains(address) || pending_.contains(address))
                {
                    continue;
                }
                pending_.insert(address);
                requested_.push_back(address);
                added = true;
            }
        }
        if (added)
        {
            cv_.notify_all();
        }
    }

    [[nodiscard]] std::optional<std::string> host_for(std::string const& address) const
    {
        std::lock_guard lock(mutex_);
        auto const it = cache_.find(address);
        if (it == cache_.end() || it->second.empty())
        {
            return std::nullopt;
        }
        return it->second;
    }

private:
    void run_loop()
    {
        while (true)
        {
            std::vector<std::string> addresses;
            {
                std::unique_lock lock(mutex_);
                cv_.wait(lock, [this] { return !running_ || !requested_.empty(); });
                if (!running_)
                {
                    break;
                }
                addresses.swap(requested_);
            }

            for (auto const& address : addresses)
            {
                auto const host = reverse_lookup_address(address).value_or("");
                std::lock_guard lock(mutex_);
                cache_[address] = host;
                pending_.erase(address);
            }
        }
    }

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    std::unordered_map<std::string, std::string> cache_;
    std::unordered_set<std::string> pending_;
    std::vector<std::string> requested_;
    bool running_ = false;
};

class GuiState
{
public:
    int run();

private:
    enum class ProcessViewMode
    {
        table,
        tree,
    };

    enum class ConnectionQuickFilter
    {
        all,
        listening,
        established,
        tcp,
        udp,
        owned,
    };

    enum class ConnectionViewMode
    {
        table,
        process,
        listening,
    };

    enum class StartupViewMode
    {
        table,
        source,
    };

    enum class ServiceScopeFilter
    {
        all,
        system,
        user,
    };

    enum class ActiveTab
    {
        processes,
        performance,
        disks,
        services,
        startup,
        connections,
        information,
        events,
        settings,
    };

    void poll_worker();
    void record_history();
    void load_config();
    void save_config();
    void add_event(std::string kind, std::string message, bool ok = true);
    [[nodiscard]] AppConfig current_config() const;
    void handle_shortcuts();
    void draw();
    void draw_top_bar();
    void draw_processes();
    void draw_process_list(std::vector<ProcessRow const*> const& matching_rows, ImVec2 size);
    void draw_process_tree_node(ProcessRow const* row,
                                std::unordered_map<Pid, std::vector<ProcessRow const*>> const& children,
                                std::unordered_set<Pid> const& visible_pids,
                                std::unordered_set<Pid>& recursion_guard);
    void draw_process_metric_cells(ProcessRow const& row);
    void draw_selected_process_panel(ImVec2 size);
    void draw_performance();
    void draw_disks();
    void draw_disk_list(std::vector<DiskSample const*>& visible_disks, ImVec2 size);
    void draw_mount_list(std::vector<MountSample const*>& visible_mounts, ImVec2 size);
    void draw_disk_processes(std::vector<ProcessRow const*>& visible_processes, ImVec2 size);
    void draw_disk_usage_analysis(ImVec2 size);
    void draw_disk_usage_tree_node(DiskUsageNode const& node, uint64_t root_bytes);
    void draw_selected_disk_panel(ImVec2 size);
    void draw_services();
    void draw_service_list(std::vector<ServiceUnit const*>& visible_units, ImVec2 size);
    void draw_selected_service_panel(ImVec2 size);
    void draw_startup();
    void draw_startup_list(std::vector<StartupEntry const*>& visible_entries, ImVec2 size);
    void draw_startup_groups(std::vector<StartupEntry const*> const& visible_entries, ImVec2 size);
    void draw_selected_startup_panel(ImVec2 size);
    void draw_connections();
    void draw_connection_list(std::vector<SocketInfo const*>& visible_sockets, ImVec2 size);
    void draw_connection_groups(std::vector<SocketInfo const*> const& visible_sockets, ImVec2 size);
    void draw_listening_ports(std::vector<SocketInfo const*> const& visible_sockets, ImVec2 size);
    void draw_selected_connection_panel(ImVec2 size);
    [[nodiscard]] std::string connection_endpoint_text(SocketInfo const& socket, bool local) const;
    void request_hostname_resolution(std::vector<SocketInfo const*> const& visible_sockets);
    void draw_events();
    void draw_information();
    void draw_settings();
    void draw_action_modal();
    void draw_startup_edit_modal();
    void draw_service_action_modal();
    void draw_service_override_modal();
    void draw_priority_modal();
    void draw_affinity_modal();
    void draw_process_properties_modal();
    void request_action(ProcessAction action);
    void request_service_action(ServiceAction action);
    void open_startup_edit_modal();
    void open_service_override_modal();
    void open_priority_modal();
    void open_affinity_modal();
    void open_process_properties(Pid pid);
    void request_disk_action(DiskAction action);
    void request_disk_usage_analysis();
    ProcessRow const* selected_process() const;
    DiskSample const* selected_disk() const;
    MountSample const* selected_mount() const;
    SocketInfo const* selected_connection() const;
    StartupEntry const* selected_startup_entry() const;

    SnapshotWorker snapshot_worker_;
    ProcessDetailsWorker process_details_worker_;
    ProcessActionWorker process_action_worker_;
    ServiceActionWorker service_action_worker_;
    ServiceOverrideWorker service_override_worker_;
    StartupActionWorker startup_action_worker_;
    DiskActionWorker disk_action_worker_;
    DiskUsageWorker disk_usage_worker_;
    ServiceDetailsWorker service_details_worker_;
    HostnameResolver hostname_resolver_;
    SystemSnapshot snapshot_;
    ProcessDetails process_details_;
    ServiceDetails service_details_;
    uint64_t seen_snapshot_generation_ = 0;
    uint64_t seen_process_details_generation_ = 0;
    uint64_t seen_process_action_generation_ = 0;
    uint64_t seen_service_action_generation_ = 0;
    uint64_t seen_service_override_generation_ = 0;
    uint64_t seen_startup_action_generation_ = 0;
    uint64_t seen_disk_action_generation_ = 0;
    uint64_t seen_disk_usage_generation_ = 0;
    uint64_t seen_service_details_generation_ = 0;
    bool have_snapshot_ = false;
    bool show_process_properties_ = false;
    bool show_ui_scale_restart_notice_ = false;
    bool auto_refresh_ = true;
    int refresh_ms_ = 1000;
    float ui_scale_ = 1.15F;
    std::chrono::steady_clock::time_point last_refresh_{};
    ConfigStore config_store_;
    std::string imgui_ini_path_;
    ActiveTab active_tab_ = ActiveTab::processes;
    bool apply_saved_active_tab_ = false;
    int window_width_ = 1400;
    int window_height_ = 900;
    Pid selected_pid_ = 0;
    std::optional<UnitName> selected_service_;
    std::string selected_service_scope_ = "system";
    ServiceScopeFilter service_scope_filter_ = ServiceScopeFilter::all;
    ProcessViewMode process_view_mode_ = ProcessViewMode::table;
    std::string process_filter_;
    std::string process_details_filter_;
    std::string disk_filter_;
    std::string mount_filter_;
    std::string service_filter_;
    std::string startup_filter_;
    std::string connection_filter_;
    std::string connection_port_filter_;
    StartupViewMode startup_view_mode_ = StartupViewMode::table;
    std::string selected_startup_key_;
    ConnectionQuickFilter connection_quick_filter_ = ConnectionQuickFilter::all;
    ConnectionViewMode connection_view_mode_ = ConnectionViewMode::table;
    bool resolve_hostnames_ = false;
    uint64_t selected_connection_inode_ = 0;
    std::string selected_disk_;
    std::string selected_mount_path_;
    std::optional<ProcessAction> pending_action_;
    Pid pending_action_pid_ = 0;
    std::optional<ServiceAction> pending_service_action_;
    UnitName pending_service_unit_;
    std::string pending_service_scope_ = "system";
    bool open_action_popup_ = false;
    bool open_service_action_popup_ = false;
    bool open_priority_popup_ = false;
    bool open_affinity_popup_ = false;
    ActionResult last_action_;
    ActionResult last_service_action_;
    ActionResult last_service_override_;
    ActionResult last_startup_action_;
    ActionResult last_disk_action_;
    DiskUsageResult disk_usage_result_;
    int requested_nice_ = 0;
    std::string requested_override_text_;
    std::string requested_startup_edit_path_;
    std::string requested_startup_edit_text_;
    bool open_service_override_popup_ = false;
    bool open_startup_edit_popup_ = false;
    std::vector<char> requested_affinity_;
    std::vector<double> history_time_seconds_;
    std::vector<double> cpu_history_;
    std::vector<double> mem_history_;
    std::vector<double> load_history_;
    std::vector<double> disk_read_history_;
    std::vector<double> disk_write_history_;
    std::vector<double> net_rx_history_;
    std::vector<double> net_tx_history_;
    std::chrono::steady_clock::time_point previous_perf_at_{};
    uint64_t previous_disk_read_bytes_ = 0;
    uint64_t previous_disk_write_bytes_ = 0;
    uint64_t previous_net_rx_bytes_ = 0;
    uint64_t previous_net_tx_bytes_ = 0;
    double current_disk_read_bps_ = 0.0;
    double current_disk_write_bps_ = 0.0;
    double current_net_rx_bps_ = 0.0;
    double current_net_tx_bps_ = 0.0;
    std::vector<EventLogEntry> event_log_;
    std::string event_filter_;
    bool event_errors_only_ = false;
};

void GuiState::poll_worker()
{
    snapshot_worker_.set_refresh_ms(refresh_ms_);
    snapshot_worker_.set_periodic_enabled(auto_refresh_);

    if (snapshot_worker_.try_consume(snapshot_, seen_snapshot_generation_))
    {
        have_snapshot_ = true;
        last_refresh_ = std::chrono::steady_clock::now();
        record_history();
        for (auto const& event : snapshot_.process_events)
        {
            add_event("proc-events", process_event_message(event), true);
        }
    }

    (void)process_details_worker_.try_consume(process_details_, seen_process_details_generation_);

    if (process_action_worker_.try_consume(last_action_, seen_process_action_generation_))
    {
        add_event("process", last_action_.message, last_action_.ok);
        snapshot_worker_.request_refresh();
    }

    if (service_action_worker_.try_consume(last_service_action_, seen_service_action_generation_))
    {
        add_event("systemd", last_service_action_.message, last_service_action_.ok);
        snapshot_worker_.request_refresh();
        if (selected_service_)
        {
            service_details_worker_.request(*selected_service_, selected_service_scope_);
        }
    }

    if (service_override_worker_.try_consume(last_service_override_, seen_service_override_generation_))
    {
        add_event("systemd", last_service_override_.message, last_service_override_.ok);
        snapshot_worker_.request_refresh();
        if (selected_service_)
        {
            service_details_worker_.request(*selected_service_, selected_service_scope_);
        }
    }

    if (startup_action_worker_.try_consume(last_startup_action_, seen_startup_action_generation_))
    {
        add_event("startup", last_startup_action_.message, last_startup_action_.ok);
        snapshot_worker_.request_refresh();
    }

    if (disk_action_worker_.try_consume(last_disk_action_, seen_disk_action_generation_))
    {
        add_event("disk", last_disk_action_.message, last_disk_action_.ok);
        snapshot_worker_.request_refresh();
    }

    if (disk_usage_worker_.try_consume(disk_usage_result_, seen_disk_usage_generation_))
    {
        add_event("disk-analysis", disk_usage_result_.message, disk_usage_result_.ok);
    }

    (void)service_details_worker_.try_consume(service_details_, seen_service_details_generation_);
}

void GuiState::record_history()
{
    double const sample_time = std::chrono::duration<double>(snapshot_.at.time_since_epoch()).count();
    auto const disk_read = total_disk_read_bytes(snapshot_.performance);
    auto const disk_write = total_disk_write_bytes(snapshot_.performance);
    auto const net_rx = total_network_rx_bytes(snapshot_.performance);
    auto const net_tx = total_network_tx_bytes(snapshot_.performance);

    if (previous_perf_at_.time_since_epoch().count() != 0)
    {
        auto const elapsed = std::chrono::duration<double>(snapshot_.at - previous_perf_at_);
        current_disk_read_bps_ = bytes_rate(disk_read, previous_disk_read_bytes_, elapsed);
        current_disk_write_bps_ = bytes_rate(disk_write, previous_disk_write_bytes_, elapsed);
        current_net_rx_bps_ = bytes_rate(net_rx, previous_net_rx_bytes_, elapsed);
        current_net_tx_bps_ = bytes_rate(net_tx, previous_net_tx_bytes_, elapsed);
    }

    previous_perf_at_ = snapshot_.at;
    previous_disk_read_bytes_ = disk_read;
    previous_disk_write_bytes_ = disk_write;
    previous_net_rx_bytes_ = net_rx;
    previous_net_tx_bytes_ = net_tx;

    push_capped(history_time_seconds_, sample_time, kPerformanceHistoryMaxSamples);
    push_capped(cpu_history_, total_cpu(snapshot_.performance), kPerformanceHistoryMaxSamples);
    push_capped(mem_history_, memory_used_percent(snapshot_.performance), kPerformanceHistoryMaxSamples);
    push_capped(load_history_, snapshot_.performance.load1, kPerformanceHistoryMaxSamples);
    push_capped(disk_read_history_, current_disk_read_bps_, kPerformanceHistoryMaxSamples);
    push_capped(disk_write_history_, current_disk_write_bps_, kPerformanceHistoryMaxSamples);
    push_capped(net_rx_history_, current_net_rx_bps_, kPerformanceHistoryMaxSamples);
    push_capped(net_tx_history_, current_net_tx_bps_, kPerformanceHistoryMaxSamples);

    auto drop_front = [](std::vector<double>& values) {
        if (!values.empty())
        {
            values.erase(values.begin());
        }
    };
    while (history_time_seconds_.size() > 1 &&
           sample_time - history_time_seconds_.front() > kPerformanceHistoryWindowSeconds)
    {
        drop_front(history_time_seconds_);
        drop_front(cpu_history_);
        drop_front(mem_history_);
        drop_front(load_history_);
        drop_front(disk_read_history_);
        drop_front(disk_write_history_);
        drop_front(net_rx_history_);
        drop_front(net_tx_history_);
    }
}

void GuiState::add_event(std::string kind, std::string message, bool ok)
{
    event_log_.push_back(EventLogEntry{std::chrono::system_clock::now(), std::move(kind), std::move(message), ok});
    constexpr std::size_t max_events = 500;
    if (event_log_.size() > max_events)
    {
        event_log_.erase(event_log_.begin(),
                         event_log_.begin() + static_cast<std::ptrdiff_t>(event_log_.size() - max_events));
    }
}

AppConfig GuiState::current_config() const
{
    AppConfig config;
    config.auto_refresh = auto_refresh_;
    config.refresh_ms = refresh_ms_;
    config.ui_scale = ui_scale_;
    config.window_width = window_width_;
    config.window_height = window_height_;
    config.active_tab = [&] {
        switch (active_tab_)
        {
            case ActiveTab::processes:
                return std::string("processes");
            case ActiveTab::performance:
                return std::string("performance");
            case ActiveTab::disks:
                return std::string("disks");
            case ActiveTab::services:
                return std::string("services");
            case ActiveTab::startup:
                return std::string("startup");
            case ActiveTab::connections:
                return std::string("connections");
            case ActiveTab::information:
                return std::string("information");
            case ActiveTab::events:
                return std::string("events");
            case ActiveTab::settings:
                return std::string("settings");
        }
        return std::string("processes");
    }();
    config.process_view_mode = process_view_mode_ == ProcessViewMode::tree ? "tree" : "table";
    config.startup_view_mode = startup_view_mode_ == StartupViewMode::source ? "source" : "table";
    switch (connection_view_mode_)
    {
        case ConnectionViewMode::table:
            config.connection_view_mode = "table";
            break;
        case ConnectionViewMode::process:
            config.connection_view_mode = "process";
            break;
        case ConnectionViewMode::listening:
            config.connection_view_mode = "listening";
            break;
    }
    config.resolve_hostnames = resolve_hostnames_;
    return config;
}

void GuiState::load_config()
{
    auto const config = config_store_.load();
    auto_refresh_ = config.auto_refresh;
    refresh_ms_ = std::clamp(config.refresh_ms, 250, 5000);
    ui_scale_ = std::clamp(config.ui_scale, 0.75F, 2.0F);
    window_width_ = std::clamp(config.window_width, 900, 3840);
    window_height_ = std::clamp(config.window_height, 620, 2400);

    if (config.active_tab == "performance")
    {
        active_tab_ = ActiveTab::performance;
    }
    else if (config.active_tab == "disks")
    {
        active_tab_ = ActiveTab::disks;
    }
    else if (config.active_tab == "services")
    {
        active_tab_ = ActiveTab::services;
    }
    else if (config.active_tab == "startup")
    {
        active_tab_ = ActiveTab::startup;
    }
    else if (config.active_tab == "connections")
    {
        active_tab_ = ActiveTab::connections;
    }
    else if (config.active_tab == "information")
    {
        active_tab_ = ActiveTab::information;
    }
    else if (config.active_tab == "events")
    {
        active_tab_ = ActiveTab::events;
    }
    else if (config.active_tab == "settings")
    {
        active_tab_ = ActiveTab::settings;
    }
    else
    {
        active_tab_ = ActiveTab::processes;
    }
    process_view_mode_ = config.process_view_mode == "tree" ? ProcessViewMode::tree : ProcessViewMode::table;
    startup_view_mode_ = config.startup_view_mode == "source" ? StartupViewMode::source : StartupViewMode::table;
    if (config.connection_view_mode == "process")
    {
        connection_view_mode_ = ConnectionViewMode::process;
    }
    else if (config.connection_view_mode == "listening")
    {
        connection_view_mode_ = ConnectionViewMode::listening;
    }
    else
    {
        connection_view_mode_ = ConnectionViewMode::table;
    }
    resolve_hostnames_ = config.resolve_hostnames;
    apply_saved_active_tab_ = true;
    add_event("config", "loaded " + config_store_.path().string(), true);
}

void GuiState::save_config()
{
    try
    {
        config_store_.save(current_config());
        add_event("config", "saved " + config_store_.path().string(), true);
    }
    catch (std::exception const& error)
    {
        add_event("config", error.what(), false);
    }
    catch (...)
    {
        add_event("config", "unknown config save error", false);
    }
}

void GuiState::handle_shortcuts()
{
    ImGuiIO const& io = ImGui::GetIO();
    if (io.WantTextInput || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
    {
        return;
    }

    if (ImGui::Shortcut(ImGuiKey_F5) || ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_R))
    {
        snapshot_worker_.request_refresh();
        add_event("refresh", "manual refresh requested", true);
    }

    if (active_tab_ == ActiveTab::processes && selected_process() != nullptr)
    {
        if (ImGui::Shortcut(ImGuiMod_Shift | ImGuiKey_Delete))
        {
            request_action(ProcessAction::kill);
        }
        else if (ImGui::Shortcut(ImGuiKey_Delete))
        {
            request_action(ProcessAction::terminate);
        }
        if (ImGui::Shortcut(ImGuiKey_Enter))
        {
            open_process_properties(selected_pid_);
        }
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C))
        {
            auto const pid = std::to_string(selected_pid_);
            ImGui::SetClipboardText(pid.c_str());
        }
    }

    if (active_tab_ == ActiveTab::connections)
    {
        if (auto const* socket = selected_connection())
        {
            if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C))
            {
                auto const endpoint = format_endpoint(*socket, true);
                ImGui::SetClipboardText(endpoint.c_str());
            }
            if (socket->pid && ImGui::Shortcut(ImGuiKey_Enter))
            {
                open_process_properties(*socket->pid);
            }
        }
    }

    if (active_tab_ == ActiveTab::disks)
    {
        if (auto const* disk = selected_disk())
        {
            if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C))
            {
                ImGui::SetClipboardText(disk->name.c_str());
            }
        }
    }

    if (active_tab_ == ActiveTab::startup)
    {
        if (auto const* entry = selected_startup_entry())
        {
            if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C))
            {
                ImGui::SetClipboardText(entry->command.c_str());
            }
            if (entry->kind == "systemd-unit" && ImGui::Shortcut(ImGuiKey_Enter))
            {
                selected_service_ = entry->name;
                selected_service_scope_ = startup_systemd_scope(*entry);
                service_details_worker_.request(entry->name, selected_service_scope_);
            }
        }
    }

    if (active_tab_ == ActiveTab::services && selected_service_)
    {
        if (ImGui::Shortcut(ImGuiKey_Enter))
        {
            service_details_worker_.request(*selected_service_, selected_service_scope_);
        }
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C))
        {
            ImGui::SetClipboardText(selected_service_->c_str());
        }
    }
}

ProcessRow const* GuiState::selected_process() const
{
    for (auto const& row : snapshot_.processes)
    {
        if (row.info.pid == selected_pid_)
        {
            return &row;
        }
    }
    return nullptr;
}

DiskSample const* GuiState::selected_disk() const
{
    if (selected_disk_.empty())
    {
        return nullptr;
    }
    for (auto const& disk : snapshot_.performance.disks)
    {
        if (disk.name == selected_disk_)
        {
            return &disk;
        }
    }
    return nullptr;
}

MountSample const* GuiState::selected_mount() const
{
    if (selected_mount_path_.empty())
    {
        return nullptr;
    }
    for (auto const& mount : snapshot_.performance.mounts)
    {
        if (mount.mount_point == selected_mount_path_)
        {
            return &mount;
        }
    }
    return nullptr;
}

SocketInfo const* GuiState::selected_connection() const
{
    if (selected_connection_inode_ == 0)
    {
        return nullptr;
    }
    for (auto const& socket : snapshot_.connections)
    {
        if (socket.inode == selected_connection_inode_)
        {
            return &socket;
        }
    }
    return nullptr;
}

StartupEntry const* GuiState::selected_startup_entry() const
{
    if (selected_startup_key_.empty())
    {
        return nullptr;
    }
    for (auto const& entry : snapshot_.startup_entries)
    {
        if (startup_entry_key(entry) == selected_startup_key_)
        {
            return &entry;
        }
    }
    return nullptr;
}

void GuiState::request_action(ProcessAction action)
{
    if (selected_pid_ <= 0)
    {
        return;
    }
    pending_action_ = action;
    pending_action_pid_ = selected_pid_;
    open_action_popup_ = true;
}

void GuiState::request_disk_action(DiskAction action)
{
    if (disk_action_worker_.status().running)
    {
        return;
    }
    disk_action_worker_.request(action);
    add_event("disk", std::string("queued ") + disk_action_label(action), true);
}

void GuiState::request_disk_usage_analysis()
{
    auto const* mount = selected_mount();
    if (mount == nullptr || disk_usage_worker_.status().running)
    {
        return;
    }
    disk_usage_worker_.request(mount->mount_point);
    add_event("disk-analysis", "queued analysis for " + mount->mount_point, true);
}

void GuiState::open_priority_modal()
{
    auto const* selected = selected_process();
    if (selected == nullptr)
    {
        return;
    }
    requested_nice_ = selected->info.nice;
    open_priority_popup_ = true;
}

void GuiState::open_affinity_modal()
{
    auto const* selected = selected_process();
    if (selected == nullptr)
    {
        return;
    }
    auto const cpus = available_cpu_indexes(snapshot_.performance);
    requested_affinity_.assign(cpus.size(), 1);
    open_affinity_popup_ = true;
}

void GuiState::request_service_action(ServiceAction action)
{
    if (!selected_service_)
    {
        return;
    }
    pending_service_action_ = action;
    pending_service_unit_ = *selected_service_;
    pending_service_scope_ = selected_service_scope_;
    open_service_action_popup_ = true;
}

void GuiState::open_startup_edit_modal()
{
    auto const* entry = selected_startup_entry();
    if (entry == nullptr || entry->kind != "desktop" || entry->path.empty())
    {
        return;
    }
    auto const text = linux_helpers::read_text_file(entry->path);
    if (!text)
    {
        last_startup_action_ = {false, "desktop entry not found: " + entry->path};
        add_event("startup", last_startup_action_.message, false);
        return;
    }
    requested_startup_edit_path_ = entry->path;
    requested_startup_edit_text_ = *text;
    open_startup_edit_popup_ = true;
}

void GuiState::open_service_override_modal()
{
    if (!selected_service_)
    {
        return;
    }
    requested_override_text_ = "# " + service_unit_label(selected_service_scope_, *selected_service_) +
                               "\n"
                               "# Drop-in override created by OIT.\n"
                               "# Add only the settings you want to override.\n"
                               "\n[Service]\n";
    open_service_override_popup_ = true;
}

void GuiState::open_process_properties(Pid pid)
{
    if (pid <= 0)
    {
        return;
    }
    selected_pid_ = pid;
    show_process_properties_ = true;
    process_details_worker_.request(pid);
}

void GuiState::draw_action_modal()
{
    if (open_action_popup_)
    {
        ImGui::OpenPopup("Confirm process action");
        open_action_popup_ = false;
    }

    if (ImGui::BeginPopupModal("Confirm process action", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        char const* action_name = "action";
        if (pending_action_)
        {
            action_name = process_action_label(*pending_action_);
        }

        ImGui::Text("Confirm %s for PID %d?", action_name, pending_action_pid_);
        ImGui::Separator();
        if (ImGui::Button("Confirm", ImVec2(120.0F, 0.0F)) && pending_action_)
        {
            process_action_worker_.request(ProcessActionRequest{*pending_action_, pending_action_pid_, 0, {}});
            pending_action_.reset();
            pending_action_pid_ = 0;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0F, 0.0F)))
        {
            pending_action_.reset();
            pending_action_pid_ = 0;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void GuiState::draw_service_action_modal()
{
    if (open_service_action_popup_)
    {
        ImGui::OpenPopup("Confirm service action");
        open_service_action_popup_ = false;
    }

    if (ImGui::BeginPopupModal("Confirm service action", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        char const* action_name = pending_service_action_ ? service_action_label(*pending_service_action_) : "action";
        ImGui::Text("Confirm %s for %s?",
                    action_name,
                    service_unit_label(pending_service_scope_, pending_service_unit_).c_str());
        ImGui::Separator();
        if (ImGui::Button("Confirm", ImVec2(120.0F, 0.0F)) && pending_service_action_)
        {
            service_action_worker_.request(*pending_service_action_, pending_service_unit_, pending_service_scope_);
            pending_service_action_.reset();
            pending_service_unit_.clear();
            pending_service_scope_ = "system";
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0F, 0.0F)))
        {
            pending_service_action_.reset();
            pending_service_unit_.clear();
            pending_service_scope_ = "system";
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void GuiState::draw_startup_edit_modal()
{
    if (open_startup_edit_popup_)
    {
        ImGui::OpenPopup("Edit desktop entry");
        open_startup_edit_popup_ = false;
    }

    if (ImGui::BeginPopupModal("Edit desktop entry", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        if (requested_startup_edit_path_.empty())
        {
            ImGui::TextDisabled("Selected desktop entry is no longer available.");
            if (ImGui::Button("Close", ImVec2(120.0F, 0.0F)))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
            return;
        }

        ImGui::TextWrapped("%s", requested_startup_edit_path_.c_str());
        ImGui::Separator();
        ImGui::InputTextMultiline("##desktop-entry-content",
                                  &requested_startup_edit_text_,
                                  ImVec2(780.0F, 420.0F),
                                  ImGuiInputTextFlags_AllowTabInput);
        ImGui::Separator();

        auto const status = startup_action_worker_.status();
        bool const busy = status.running;
        ImGui::BeginDisabled(busy || linux_helpers::trim(requested_startup_edit_text_).empty());
        if (ImGui::Button("Save File", ImVec2(140.0F, 0.0F)))
        {
            startup_action_worker_.request(StartupActionRequest{
                    StartupAction::save_desktop, requested_startup_edit_path_, requested_startup_edit_text_});
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0F, 0.0F)))
        {
            ImGui::CloseCurrentPopup();
        }
        if (busy)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("saving...");
        }
        ImGui::EndPopup();
    }
}

void GuiState::draw_service_override_modal()
{
    if (open_service_override_popup_)
    {
        ImGui::OpenPopup("Create systemd override");
        open_service_override_popup_ = false;
    }

    if (ImGui::BeginPopupModal("Create systemd override", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        if (!selected_service_)
        {
            ImGui::TextDisabled("Selected unit is no longer available.");
            if (ImGui::Button("Close", ImVec2(120.0F, 0.0F)))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
            return;
        }

        ImGui::Text("Override for %s", service_unit_label(selected_service_scope_, *selected_service_).c_str());
        ImGui::TextDisabled("Saved with systemctl edit --stdin, then daemon-reload.");
        ImGui::Separator();
        ImGui::InputTextMultiline("##override-content",
                                  &requested_override_text_,
                                  ImVec2(720.0F, 360.0F),
                                  ImGuiInputTextFlags_AllowTabInput);
        ImGui::Separator();

        auto const override_status = service_override_worker_.status();
        bool const busy = override_status.running;
        ImGui::BeginDisabled(busy || linux_helpers::trim(requested_override_text_).empty());
        if (ImGui::Button("Save Override", ImVec2(140.0F, 0.0F)))
        {
            service_override_worker_.request(
                    ServiceOverrideRequest{*selected_service_, selected_service_scope_, requested_override_text_});
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0F, 0.0F)))
        {
            ImGui::CloseCurrentPopup();
        }
        if (busy)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("saving...");
        }
        ImGui::EndPopup();
    }
}

void GuiState::draw_priority_modal()
{
    if (open_priority_popup_)
    {
        ImGui::OpenPopup("Change process priority");
        open_priority_popup_ = false;
    }

    if (ImGui::BeginPopupModal("Change process priority", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        auto const* selected = selected_process();
        if (selected == nullptr)
        {
            ImGui::TextDisabled("Selected process is no longer available.");
            if (ImGui::Button("Close", ImVec2(120.0F, 0.0F)))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
            return;
        }

        ImGui::Text("%s", selected->info.name.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("PID %d", selected->info.pid);
        ImGui::SetNextItemWidth(260.0F);
        ImGui::SliderInt("Nice", &requested_nice_, -20, 19);
        ImGui::Separator();
        if (ImGui::Button("Confirm", ImVec2(120.0F, 0.0F)))
        {
            process_action_worker_.request(
                    ProcessActionRequest{ProcessAction::set_priority, selected->info.pid, requested_nice_, {}});
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0F, 0.0F)))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void GuiState::draw_affinity_modal()
{
    if (open_affinity_popup_)
    {
        ImGui::OpenPopup("Change CPU affinity");
        open_affinity_popup_ = false;
    }

    if (ImGui::BeginPopupModal("Change CPU affinity", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        auto const* selected = selected_process();
        auto const cpus = available_cpu_indexes(snapshot_.performance);
        if (selected == nullptr)
        {
            ImGui::TextDisabled("Selected process is no longer available.");
            if (ImGui::Button("Close", ImVec2(120.0F, 0.0F)))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
            return;
        }
        if (requested_affinity_.size() != cpus.size())
        {
            requested_affinity_.assign(cpus.size(), 1);
        }

        ImGui::Text("%s", selected->info.name.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("PID %d", selected->info.pid);

        if (cpus.empty())
        {
            ImGui::TextDisabled("No per-core CPU entries are available yet.");
        }
        else
        {
            if (ImGui::Button("All"))
            {
                std::fill(requested_affinity_.begin(), requested_affinity_.end(), 1);
            }
            ImGui::SameLine();
            if (ImGui::Button("None"))
            {
                std::fill(requested_affinity_.begin(), requested_affinity_.end(), 0);
            }

            float const width = ImGui::GetContentRegionAvail().x;
            int const columns = width >= 520.0F ? 4 : (width >= 360.0F ? 3 : 2);
            if (ImGui::BeginTable("affinity-cpu-grid", columns, ImGuiTableFlags_SizingStretchSame))
            {
                for (std::size_t i = 0; i < cpus.size(); ++i)
                {
                    ImGui::TableNextColumn();
                    bool checked = requested_affinity_[i] != 0;
                    auto const label = "CPU " + std::to_string(cpus[i]);
                    if (ImGui::Checkbox(label.c_str(), &checked))
                    {
                        requested_affinity_[i] = checked ? 1 : 0;
                    }
                }
                ImGui::EndTable();
            }
        }

        std::vector<int> selected_cpus;
        selected_cpus.reserve(cpus.size());
        for (std::size_t i = 0; i < cpus.size(); ++i)
        {
            if (requested_affinity_[i] != 0)
            {
                selected_cpus.push_back(cpus[i]);
            }
        }

        ImGui::Separator();
        ImGui::BeginDisabled(selected_cpus.empty());
        if (ImGui::Button("Confirm", ImVec2(120.0F, 0.0F)))
        {
            process_action_worker_.request(
                    ProcessActionRequest{ProcessAction::set_affinity, selected->info.pid, 0, selected_cpus});
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0F, 0.0F)))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void GuiState::draw_process_properties_modal()
{
    if (!show_process_properties_)
    {
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(900.0F, 650.0F), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Process Properties", &show_process_properties_))
    {
        ImGui::End();
        return;
    }

    auto const status = process_details_worker_.status();
    bool const details_match = process_details_.info.pid == selected_pid_;

    if (status.loading)
    {
        if (status.loading_pid)
        {
            ImGui::TextDisabled("Loading PID %d...", *status.loading_pid);
        }
        else
        {
            ImGui::TextDisabled("Loading...");
        }
    }
    if (!status.last_error.empty())
    {
        ImGui::TextColored(ui::status_color(false), "%s", status.last_error.c_str());
    }

    if (!details_match)
    {
        ImGui::TextDisabled("Waiting for process details.");
        ImGui::End();
        return;
    }

    auto const& details = process_details_;
    ImGui::Text("%s", details.info.name.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("PID %d | PPID %d | user %s", details.info.pid, details.info.ppid, details.info.user.c_str());
    ImGui::Separator();

    if (ImGui::Button("Refresh"))
    {
        process_details_worker_.request(details.info.pid);
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy Details"))
    {
        auto const text = process_details_text(details);
        ImGui::SetClipboardText(text.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Export"))
    {
        auto const path = process_details_export_path(config_store_, details.info.pid);
        try
        {
            if (!path.parent_path().empty())
            {
                std::filesystem::create_directories(path.parent_path());
            }
            std::ofstream file(path, std::ios::trunc);
            file << process_details_text(details);
            if (!file)
            {
                throw std::runtime_error("could not write " + path.string());
            }
            add_event("process", "exported " + path.string(), true);
        }
        catch (std::exception const& error)
        {
            add_event("process", std::string("export failed: ") + error.what(), false);
        }
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(260.0F);
    ImGui::InputTextWithHint("##process-details-filter", "Filter details", &process_details_filter_);

    if (ImGui::BeginTabBar("process-properties-tabs",
                           ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll))
    {
        if (ImGui::BeginTabItem("Summary"))
        {
            ImGui::Text("State: %s", details.info.state.c_str());
            ImGui::Text("Threads: %d", details.info.thread_count);
            ImGui::Text("Priority/Nice: %d / %d", details.info.priority, details.info.nice);
            ImGui::Text("Last CPU: %d", details.info.last_cpu);
            ImGui::Text("RSS: %s", format_bytes(details.info.rss_bytes).c_str());
            ImGui::Text("VMS: %s", format_bytes(details.info.vms_bytes).c_str());
            ImGui::Text("Swap: %s", format_bytes(details.info.swap_bytes).c_str());
            ImGui::Text("Read bytes: %s", format_bytes(details.info.read_bytes).c_str());
            ImGui::Text("Write bytes: %s", format_bytes(details.info.write_bytes).c_str());
            ImGui::SeparatorText("Paths");
            ImGui::TextWrapped("Executable: %s", details.info.exe_path.c_str());
            ImGui::TextWrapped("CWD: %s", details.info.cwd.c_str());
            ImGui::TextWrapped("Command: %s", details.info.command.c_str());
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Relations"))
        {
            ImGui::SeparatorText("Parent");
            if (details.parent && process_info_matches_filter(*details.parent, process_details_filter_))
            {
                ImGui::TextWrapped("%s", process_info_line(*details.parent).c_str());
                if (ImGui::Button("Open Parent"))
                {
                    open_process_properties(details.parent->pid);
                }
            }
            else
            {
                ImGui::TextDisabled("-");
            }

            ImGui::SeparatorText("Children");
            std::vector<ProcessInfo const*> visible_children;
            visible_children.reserve(details.children.size());
            for (auto const& child : details.children)
            {
                if (process_info_matches_filter(child, process_details_filter_))
                {
                    visible_children.push_back(&child);
                }
            }
            if (ImGui::BeginTable("details-children",
                                  5,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                          ImGuiTableFlags_Resizable,
                                  ImVec2(0.0F, 0.0F)))
            {
                ImGui::TableSetupColumn("PID", ImGuiTableColumnFlags_WidthFixed, 80.0F);
                ImGui::TableSetupColumn("Name");
                ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 80.0F);
                ImGui::TableSetupColumn("User", ImGuiTableColumnFlags_WidthFixed, 120.0F);
                ImGui::TableSetupColumn("Command");
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(visible_children.size()));
                while (clipper.Step())
                {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        auto const& child = *visible_children[static_cast<std::size_t>(i)];
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::PushID(child.pid);
                        if (ImGui::Selectable(
                                    std::to_string(child.pid).c_str(), false, ImGuiSelectableFlags_SpanAllColumns))
                        {
                            open_process_properties(child.pid);
                        }
                        ImGui::PopID();
                        ImGui::TableSetColumnIndex(1);
                        ImGui::TextUnformatted(child.name.c_str());
                        ImGui::TableSetColumnIndex(2);
                        ImGui::TextUnformatted(child.state.c_str());
                        ImGui::TableSetColumnIndex(3);
                        ImGui::TextUnformatted(child.user.c_str());
                        ImGui::TableSetColumnIndex(4);
                        ImGui::TextUnformatted(child.command.c_str());
                    }
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Threads"))
        {
            std::vector<ThreadInfo const*> visible_threads;
            visible_threads.reserve(details.threads.size());
            for (auto const& thread : details.threads)
            {
                if (thread_matches_filter(thread, process_details_filter_))
                {
                    visible_threads.push_back(&thread);
                }
            }
            if (ImGui::BeginTable("details-threads",
                                  5,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                          ImGuiTableFlags_Resizable,
                                  ImVec2(0.0F, 0.0F)))
            {
                ImGui::TableSetupColumn("TID");
                ImGui::TableSetupColumn("Name");
                ImGui::TableSetupColumn("State");
                ImGui::TableSetupColumn("Priority");
                ImGui::TableSetupColumn("Nice");
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(visible_threads.size()));
                while (clipper.Step())
                {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        auto const& thread = *visible_threads[static_cast<std::size_t>(i)];
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::Text("%d", thread.tid);
                        ImGui::TableSetColumnIndex(1);
                        ImGui::TextUnformatted(thread.name.c_str());
                        ImGui::TableSetColumnIndex(2);
                        ImGui::TextUnformatted(thread.state.c_str());
                        ImGui::TableSetColumnIndex(3);
                        ImGui::Text("%d", thread.priority);
                        ImGui::TableSetColumnIndex(4);
                        ImGui::Text("%d", thread.nice);
                    }
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Files"))
        {
            std::vector<FileDescriptorInfo const*> visible_fds;
            visible_fds.reserve(details.fds.size());
            for (auto const& fd : details.fds)
            {
                if (fd_matches_filter(fd, process_details_filter_))
                {
                    visible_fds.push_back(&fd);
                }
            }
            if (ImGui::BeginTable("details-fds",
                                  4,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                          ImGuiTableFlags_Resizable,
                                  ImVec2(0.0F, 0.0F)))
            {
                ImGui::TableSetupColumn("FD", ImGuiTableColumnFlags_WidthFixed, 70.0F);
                ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 120.0F);
                ImGui::TableSetupColumn("Target");
                ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 90.0F);
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(visible_fds.size()));
                while (clipper.Step())
                {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        auto const& fd = *visible_fds[static_cast<std::size_t>(i)];
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::Text("%d", fd.fd);
                        ImGui::TableSetColumnIndex(1);
                        ImGui::TextUnformatted(fd.kind.c_str());
                        ImGui::TableSetColumnIndex(2);
                        ImGui::TextUnformatted(fd.target.c_str());
                        ImGui::TableSetColumnIndex(3);
                        ImGui::PushID(fd.fd);
                        if (ImGui::Button("Copy"))
                        {
                            ImGui::SetClipboardText(fd.target.c_str());
                        }
                        ImGui::PopID();
                    }
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Sockets"))
        {
            std::vector<SocketInfo const*> visible_sockets;
            visible_sockets.reserve(details.sockets.size());
            for (auto const& socket : details.sockets)
            {
                if (detail_socket_matches_filter(socket, process_details_filter_))
                {
                    visible_sockets.push_back(&socket);
                }
            }
            if (ImGui::BeginTable("details-sockets",
                                  7,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                          ImGuiTableFlags_Resizable,
                                  ImVec2(0.0F, 0.0F)))
            {
                ImGui::TableSetupColumn("Proto");
                ImGui::TableSetupColumn("Local");
                ImGui::TableSetupColumn("Remote");
                ImGui::TableSetupColumn("State");
                ImGui::TableSetupColumn("UID");
                ImGui::TableSetupColumn("Inode");
                ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 100.0F);
                ImGui::TableHeadersRow();
                for (auto const* socket_ptr : visible_sockets)
                {
                    auto const& socket = *socket_ptr;
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(socket.protocol.c_str());
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextUnformatted(format_endpoint(socket, true).c_str());
                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextUnformatted(format_endpoint(socket, false).c_str());
                    ImGui::TableSetColumnIndex(3);
                    ImGui::TextUnformatted(socket.state.c_str());
                    ImGui::TableSetColumnIndex(4);
                    ImGui::Text("%u", socket.uid);
                    ImGui::TableSetColumnIndex(5);
                    ImGui::Text("%lu", static_cast<unsigned long>(socket.inode));
                    ImGui::TableSetColumnIndex(6);
                    auto const socket_id = std::to_string(socket.inode);
                    ImGui::PushID(socket_id.c_str());
                    if (ImGui::Button("Focus"))
                    {
                        selected_connection_inode_ = socket.inode;
                        active_tab_ = ActiveTab::connections;
                        show_process_properties_ = false;
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Maps"))
        {
            std::vector<MemoryMapInfo const*> visible_maps;
            visible_maps.reserve(details.maps.size());
            for (auto const& map : details.maps)
            {
                if (map_matches_filter(map, process_details_filter_))
                {
                    visible_maps.push_back(&map);
                }
            }
            if (ImGui::BeginTable("details-maps",
                                  7,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                          ImGuiTableFlags_Resizable,
                                  ImVec2(0.0F, 0.0F)))
            {
                ImGui::TableSetupColumn("Start");
                ImGui::TableSetupColumn("End");
                ImGui::TableSetupColumn("Perms");
                ImGui::TableSetupColumn("Offset");
                ImGui::TableSetupColumn("Inode");
                ImGui::TableSetupColumn("Path");
                ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 90.0F);
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(visible_maps.size()));
                while (clipper.Step())
                {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        auto const& map = *visible_maps[static_cast<std::size_t>(i)];
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::Text("0x%lx", static_cast<unsigned long>(map.start));
                        ImGui::TableSetColumnIndex(1);
                        ImGui::Text("0x%lx", static_cast<unsigned long>(map.end));
                        ImGui::TableSetColumnIndex(2);
                        ImGui::TextUnformatted(map.permissions.c_str());
                        ImGui::TableSetColumnIndex(3);
                        ImGui::Text("0x%lx", static_cast<unsigned long>(map.offset));
                        ImGui::TableSetColumnIndex(4);
                        ImGui::Text("%lu", static_cast<unsigned long>(map.inode));
                        ImGui::TableSetColumnIndex(5);
                        ImGui::TextUnformatted(map.path.c_str());
                        ImGui::TableSetColumnIndex(6);
                        auto const map_id = std::to_string(map.start);
                        ImGui::PushID(map_id.c_str());
                        ImGui::BeginDisabled(map.path.empty());
                        if (ImGui::Button("Copy"))
                        {
                            ImGui::SetClipboardText(map.path.c_str());
                        }
                        ImGui::EndDisabled();
                        ImGui::PopID();
                    }
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Environment"))
        {
            std::vector<std::pair<std::string const*, std::string const*>> visible_environment;
            visible_environment.reserve(details.environment.size());
            for (auto const& [key, value] : details.environment)
            {
                if (environment_matches_filter(key, value, process_details_filter_))
                {
                    visible_environment.push_back({&key, &value});
                }
            }
            if (ImGui::BeginTable("details-env",
                                  3,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                          ImGuiTableFlags_Resizable,
                                  ImVec2(0.0F, 0.0F)))
            {
                ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, 240.0F);
                ImGui::TableSetupColumn("Value");
                ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 90.0F);
                ImGui::TableHeadersRow();
                for (auto const& [key, value] : visible_environment)
                {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(key->c_str());
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextWrapped("%s", value->c_str());
                    ImGui::TableSetColumnIndex(2);
                    ImGui::PushID(key->c_str());
                    if (ImGui::Button("Copy"))
                    {
                        auto const item = *key + "=" + *value;
                        ImGui::SetClipboardText(item.c_str());
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Security"))
        {
            auto const& credentials = details.credentials;
            ImGui::Text("UID: real %u effective %u saved %u fs %u",
                        credentials.real_uid,
                        credentials.effective_uid,
                        credentials.saved_uid,
                        credentials.fs_uid);
            ImGui::Text("GID: real %u effective %u saved %u fs %u",
                        credentials.real_gid,
                        credentials.effective_gid,
                        credentials.saved_gid,
                        credentials.fs_gid);
            ImGui::Text("CapEff: %s", credentials.capabilities_effective.c_str());
            ImGui::Text("CapPrm: %s", credentials.capabilities_permitted.c_str());
            ImGui::Text("Seccomp: %s", credentials.seccomp.c_str());
            ImGui::Text("NoNewPrivs: %s", credentials.no_new_privs.c_str());
            ImGui::SeparatorText("Namespaces");
            for (auto const& [name, link] : details.namespaces.links)
            {
                if (!process_details_filter_.empty() && !contains_case_insensitive(name, process_details_filter_) &&
                    !contains_case_insensitive(link, process_details_filter_))
                {
                    continue;
                }
                ImGui::Text("%s: %s", name.c_str(), link.c_str());
            }
            ImGui::SeparatorText("Cgroups");
            for (auto const& entry : details.cgroup.entries)
            {
                if (!contains_case_insensitive(entry, process_details_filter_))
                {
                    continue;
                }
                ImGui::TextWrapped("%s", entry.c_str());
            }
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    ImGui::End();
}

void GuiState::draw_top_bar()
{
    auto const worker_status = snapshot_worker_.status();
    auto const process_status = process_action_worker_.status();
    auto const service_status = service_action_worker_.status();
    auto const override_status = service_override_worker_.status();
    auto const disk_status = disk_action_worker_.status();
    auto const disk_usage_status = disk_usage_worker_.status();

    if (!have_snapshot_)
    {
        ImGui::TextDisabled("%s", worker_status.sampling ? "collecting first snapshot..." : "waiting");
        if (!worker_status.last_error.empty())
        {
            ImGui::TextColored(ui::status_color(false), "%s", worker_status.last_error.c_str());
        }
        return;
    }

    auto const& perf = snapshot_.performance;
    uint64_t const used = perf.memory.total_bytes > perf.memory.available_bytes
                                  ? perf.memory.total_bytes - perf.memory.available_bytes
                                  : 0;
    float const content_width = ImGui::GetContentRegionAvail().x;
    bool const compact_header = content_width < 900.0F;

    ImGui::TextDisabled("%s | kernel %s | %s",
                        perf.distro.c_str(),
                        perf.kernel_release.c_str(),
                        running_as_root() ? "root" : "unprivileged");
    ImGui::Separator();

    if (ui::button("Refresh", ui::Tone::accent))
    {
        snapshot_worker_.request_refresh();
        add_event("refresh", "manual refresh requested", true);
    }
    if (!compact_header)
    {
        ImGui::SameLine();
    }
    ImGui::Checkbox("Auto", &auto_refresh_);
    if (!compact_header)
    {
        ImGui::SameLine();
    }
    ImGui::SetNextItemWidth(160.0F);
    ImGui::SliderInt("Refresh ms", &refresh_ms_, 250, 5000);
    if (!compact_header)
    {
        ImGui::SameLine();
    }
    ImGui::Text("Load %.2f %.2f %.2f", perf.load1, perf.load5, perf.load15);
    if (!compact_header)
    {
        ImGui::SameLine();
    }
    ImGui::TextDisabled(worker_status.sampling ? "sampling..." : "idle");
    if (process_status.running && process_status.pid && process_status.action)
    {
        if (!compact_header)
        {
            ImGui::SameLine();
        }
        ImGui::TextDisabled("process: %s PID %d", process_action_label(*process_status.action), *process_status.pid);
    }
    if (service_status.running && service_status.unit && service_status.scope && service_status.action)
    {
        if (!compact_header)
        {
            ImGui::SameLine();
        }
        ImGui::TextDisabled("systemd: %s %s",
                            service_action_label(*service_status.action),
                            service_unit_label(*service_status.scope, *service_status.unit).c_str());
    }
    if (override_status.running && override_status.unit && override_status.scope)
    {
        if (!compact_header)
        {
            ImGui::SameLine();
        }
        ImGui::TextDisabled("systemd: override %s",
                            service_unit_label(*override_status.scope, *override_status.unit).c_str());
    }
    if (disk_status.running && disk_status.action)
    {
        if (!compact_header)
        {
            ImGui::SameLine();
        }
        ImGui::TextDisabled("disk: %s", disk_action_label(*disk_status.action));
    }
    if (disk_usage_status.running && disk_usage_status.mount_point)
    {
        if (!compact_header)
        {
            ImGui::SameLine();
        }
        ImGui::TextDisabled("analysis: %s", disk_usage_status.mount_point->c_str());
    }

    int const metric_columns = content_width >= 1100.0F ? 5 : (content_width >= 720.0F ? 3 : 1);
    if (ImGui::BeginTable("metrics-grid", metric_columns, ImGuiTableFlags_SizingStretchSame))
    {
        ImGui::TableNextColumn();
        text_metric("CPU", std::to_string(static_cast<int>(std::round(total_cpu(perf)))) + "%");
        ImGui::TableNextColumn();
        text_metric("RAM", format_bytes(used) + " / " + format_bytes(perf.memory.total_bytes));
        ImGui::TableNextColumn();
        text_metric("Processes", std::to_string(snapshot_.processes.size()));
        ImGui::TableNextColumn();
        text_metric("Connections", std::to_string(snapshot_.connections.size()));
        ImGui::TableNextColumn();
        text_metric("GPUs/Sensors", std::to_string(perf.gpus.size()) + " / " + std::to_string(perf.sensors.size()));
        ImGui::EndTable();
    }

    if (!last_action_.message.empty())
    {
        ImGui::Separator();
        ImGui::TextColored(ui::status_color(last_action_.ok), "%s", last_action_.message.c_str());
    }
    if (!last_service_action_.message.empty())
    {
        ImGui::Separator();
        ImGui::TextColored(ui::status_color(last_service_action_.ok), "%s", last_service_action_.message.c_str());
    }
    if (!last_service_override_.message.empty())
    {
        ImGui::Separator();
        ImGui::TextColored(ui::status_color(last_service_override_.ok), "%s", last_service_override_.message.c_str());
    }
    if (!last_startup_action_.message.empty())
    {
        ImGui::Separator();
        ImGui::TextColored(ui::status_color(last_startup_action_.ok), "%s", last_startup_action_.message.c_str());
    }
    if (!last_disk_action_.message.empty())
    {
        ImGui::Separator();
        ImGui::TextColored(ui::status_color(last_disk_action_.ok), "%s", last_disk_action_.message.c_str());
    }
}

void GuiState::draw_process_metric_cells(ProcessRow const& row)
{
    ImGui::TableSetColumnIndex(2);
    ImGui::TextUnformatted(row.info.user.c_str());
    ImGui::TableSetColumnIndex(3);
    ImGui::TextUnformatted(row.info.state.c_str());
    ImGui::TableSetColumnIndex(4);
    ImGui::Text("%.1f", row.metrics.cpu_percent);
    ImGui::TableSetColumnIndex(5);
    ImGui::TextUnformatted(format_bytes(row.metrics.rss_bytes).c_str());
    ImGui::TableSetColumnIndex(6);
    ImGui::TextUnformatted(format_bytes(row.metrics.read_bytes_per_sec).c_str());
    ImGui::TableSetColumnIndex(7);
    ImGui::TextUnformatted(format_bytes(row.metrics.write_bytes_per_sec).c_str());
    ImGui::TableSetColumnIndex(8);
    ImGui::TextUnformatted(format_bytes(row.metrics.rx_bytes_per_sec).c_str());
    ImGui::TableSetColumnIndex(9);
    ImGui::TextUnformatted(format_bytes(row.metrics.tx_bytes_per_sec).c_str());
    ImGui::TableSetColumnIndex(10);
    ImGui::Text("%lu", static_cast<unsigned long>(row.info.fd_count));
}

void GuiState::draw_process_tree_node(ProcessRow const* row,
                                      std::unordered_map<Pid, std::vector<ProcessRow const*>> const& children,
                                      std::unordered_set<Pid> const& visible_pids,
                                      std::unordered_set<Pid>& recursion_guard)
{
    if (row == nullptr || !visible_pids.contains(row->info.pid) || recursion_guard.contains(row->info.pid))
    {
        return;
    }

    auto const child_it = children.find(row->info.pid);
    bool const has_visible_children =
            child_it != children.end() &&
            std::any_of(child_it->second.begin(), child_it->second.end(), [&](ProcessRow const* child) {
                return child->info.pid != row->info.pid && visible_pids.contains(child->info.pid);
            });
    bool const selected = selected_pid_ == row->info.pid;
    ImGuiTreeNodeFlags flags =
            ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_DefaultOpen;
    if (!has_visible_children)
    {
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    }
    if (selected)
    {
        flags |= ImGuiTreeNodeFlags_Selected;
    }

    recursion_guard.insert(row->info.pid);
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::Text("%d", row->info.pid);
    ImGui::TableSetColumnIndex(1);
    ImGui::PushID(row->info.pid);
    bool const open = ImGui::TreeNodeEx("##process-tree-node", flags, "%s", row->info.name.c_str());
    if (ImGui::IsItemClicked())
    {
        selected_pid_ = row->info.pid;
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
    {
        open_process_properties(row->info.pid);
    }
    draw_process_metric_cells(*row);

    if (open && has_visible_children && child_it != children.end())
    {
        for (auto const* child : child_it->second)
        {
            if (child->info.pid != row->info.pid)
            {
                draw_process_tree_node(child, children, visible_pids, recursion_guard);
            }
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
    recursion_guard.erase(row->info.pid);
}

void GuiState::draw_process_list(std::vector<ProcessRow const*> const& matching_rows, ImVec2 size)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_Resizable | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter |
                                      ImGuiTableFlags_BordersV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX |
                                      ImGuiTableFlags_Sortable | ImGuiTableFlags_Reorderable |
                                      ImGuiTableFlags_SizingFixedFit;
    if (!ImGui::BeginTable("process-table-v2", 11, flags, size))
    {
        return;
    }

    ImGui::TableSetupColumn("PID", ImGuiTableColumnFlags_WidthFixed, 72.0F);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, process_name_column_width(matching_rows));
    ImGui::TableSetupColumn("User", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 54.0F);
    ImGui::TableSetupColumn("CPU", ImGuiTableColumnFlags_WidthFixed, 64.0F);
    ImGui::TableSetupColumn("Memory", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("Read/s", ImGuiTableColumnFlags_WidthFixed, 92.0F);
    ImGui::TableSetupColumn("Write/s", ImGuiTableColumnFlags_WidthFixed, 92.0F);
    ImGui::TableSetupColumn("Net RX/s", ImGuiTableColumnFlags_WidthFixed, 92.0F);
    ImGui::TableSetupColumn("Net TX/s", ImGuiTableColumnFlags_WidthFixed, 92.0F);
    ImGui::TableSetupColumn("FDs", ImGuiTableColumnFlags_WidthFixed, 60.0F);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();
    ImGui::TableSetColumnIndex(6);
    table_header_tooltip("Per-process disk read rate. With disk_io eBPF loaded, "
                         "this is block-device I/O; tmpfs and cache-only activity "
                         "may stay at 0 B.");
    ImGui::TableSetColumnIndex(7);
    table_header_tooltip("Per-process disk write rate. With disk_io eBPF loaded, "
                         "write to a real filesystem and keep the process alive "
                         "until the next refresh to see movement.");
    ImGui::TableSetColumnIndex(8);
    table_header_tooltip("Per-process network receive rate from the net_io eBPF "
                         "collector when loaded.");
    ImGui::TableSetColumnIndex(9);
    table_header_tooltip("Per-process network transmit rate from the net_io eBPF "
                         "collector when loaded.");

    ImGuiTableSortSpecs* sort_specs = ImGui::TableGetSortSpecs();
    auto sort_process_rows = [sort_specs](std::vector<ProcessRow const*>& rows) {
        if (sort_specs != nullptr && sort_specs->SpecsCount > 0)
        {
            std::stable_sort(rows.begin(), rows.end(), [sort_specs](ProcessRow const* lhs, ProcessRow const* rhs) {
                return compare_process_rows(lhs, rhs, sort_specs) < 0;
            });
        }
        else
        {
            std::stable_sort(rows.begin(), rows.end(), [](ProcessRow const* lhs, ProcessRow const* rhs) {
                return lhs->info.pid < rhs->info.pid;
            });
        }
    };

    if (process_view_mode_ == ProcessViewMode::table)
    {
        auto visible_rows = matching_rows;
        sort_process_rows(visible_rows);

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(visible_rows.size()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                auto const& row = *visible_rows[static_cast<std::size_t>(i)];
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                bool const selected = selected_pid_ == row.info.pid;
                if (ImGui::Selectable(
                            std::to_string(row.info.pid).c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
                {
                    selected_pid_ = row.info.pid;
                }
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                {
                    open_process_properties(row.info.pid);
                }
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(row.info.name.c_str());
                draw_process_metric_cells(row);
            }
        }
        ImGui::EndTable();
        return;
    }

    std::unordered_map<Pid, ProcessRow const*> by_pid;
    std::unordered_map<Pid, std::vector<ProcessRow const*>> children;
    by_pid.reserve(snapshot_.processes.size());
    children.reserve(snapshot_.processes.size());
    for (auto const& row : snapshot_.processes)
    {
        by_pid[row.info.pid] = &row;
        children[row.info.ppid].push_back(&row);
    }

    std::unordered_set<Pid> visible_pids;
    visible_pids.reserve(snapshot_.processes.size());
    if (process_filter_.empty())
    {
        for (auto const& row : snapshot_.processes)
        {
            visible_pids.insert(row.info.pid);
        }
    }
    else
    {
        for (auto const* row : matching_rows)
        {
            ProcessRow const* cursor = row;
            std::unordered_set<Pid> guard;
            while (cursor != nullptr && !guard.contains(cursor->info.pid))
            {
                visible_pids.insert(cursor->info.pid);
                guard.insert(cursor->info.pid);
                auto const parent = by_pid.find(cursor->info.ppid);
                cursor = parent == by_pid.end() ? nullptr : parent->second;
            }
        }
    }

    for (auto& [_, rows] : children)
    {
        sort_process_rows(rows);
    }

    std::vector<ProcessRow const*> roots;
    roots.reserve(visible_pids.size());
    for (auto const& row : snapshot_.processes)
    {
        if (!visible_pids.contains(row.info.pid))
        {
            continue;
        }
        bool const parent_visible = visible_pids.contains(row.info.ppid);
        if (row.info.ppid == row.info.pid || !parent_visible)
        {
            roots.push_back(&row);
        }
    }
    sort_process_rows(roots);

    std::unordered_set<Pid> recursion_guard;
    for (auto const* root : roots)
    {
        draw_process_tree_node(root, children, visible_pids, recursion_guard);
    }
    ImGui::EndTable();
}

void GuiState::draw_selected_process_panel(ImVec2 size)
{
    if (!ui::begin_panel("selected-process-panel", size))
    {
        ui::end_panel();
        return;
    }

    ImGui::SeparatorText("Selected process");
    auto const* selected = selected_process();
    if (selected == nullptr)
    {
        ImGui::TextDisabled("Select a process to inspect and control it.");
        ui::end_panel();
        return;
    }

    ImGui::Text("%s", selected->info.name.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("PID %d", selected->info.pid);

    if (ImGui::Button("Properties"))
    {
        open_process_properties(selected->info.pid);
    }
    ImGui::SameLine();
    if (ImGui::Button("Priority"))
    {
        open_priority_modal();
    }
    ImGui::SameLine();
    if (ImGui::Button("Affinity"))
    {
        open_affinity_modal();
    }
    ImGui::SameLine();
    auto const pid_text = std::to_string(selected->info.pid);
    if (ImGui::Button("Copy PID"))
    {
        ImGui::SetClipboardText(pid_text.c_str());
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(selected->info.command.empty());
    if (ImGui::Button("Copy Command"))
    {
        ImGui::SetClipboardText(selected->info.command.c_str());
    }
    ImGui::EndDisabled();

    ImGui::SeparatorText("Actions");
    if (ImGui::BeginTable("selected-process-actions", 4, ImGuiTableFlags_SizingStretchSame))
    {
        ImGui::TableNextColumn();
        if (ui::button("Terminate", ui::Tone::warning, ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::terminate);
        }
        ImGui::TableNextColumn();
        if (ui::button("Kill", ui::Tone::danger, ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::kill);
        }
        ImGui::TableNextColumn();
        if (ImGui::Button("Suspend", ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::stop);
        }
        ImGui::TableNextColumn();
        if (ui::button("Resume", ui::Tone::success, ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::resume);
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (ui::button("Term Tree", ui::Tone::warning, ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::terminate_tree);
        }
        ImGui::TableNextColumn();
        if (ui::button("Kill Tree", ui::Tone::danger, ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::kill_tree);
        }
        ImGui::TableNextColumn();
        if (ui::button("Term Group", ui::Tone::warning, ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::terminate_group);
        }
        ImGui::TableNextColumn();
        if (ui::button("Kill Group", ui::Tone::danger, ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::kill_group);
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (ImGui::Button("Freeze", ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::freeze_cgroup);
        }
        ImGui::TableNextColumn();
        if (ImGui::Button("Thaw", ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::thaw_cgroup);
        }
        ImGui::EndTable();
    }

    if (ImGui::BeginTable("selected-process-summary", 2, ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableNextColumn();
        text_metric("PPID", std::to_string(selected->info.ppid));
        ImGui::TableNextColumn();
        text_metric("User", selected->info.user);
        ImGui::TableNextColumn();
        text_metric("State", selected->info.state);
        ImGui::TableNextColumn();
        text_metric("Threads", std::to_string(selected->info.thread_count));
        ImGui::TableNextColumn();
        text_metric("Nice", std::to_string(selected->info.nice));
        ImGui::TableNextColumn();
        text_metric("Last CPU", std::to_string(selected->info.last_cpu));
        ImGui::TableNextColumn();
        text_metric("RSS", format_bytes(selected->metrics.rss_bytes));
        ImGui::TableNextColumn();
        text_metric("VMS", format_bytes(selected->metrics.vms_bytes));
        ImGui::TableNextColumn();
        text_metric("Read/s", format_rate(static_cast<double>(selected->metrics.read_bytes_per_sec)));
        ImGui::TableNextColumn();
        text_metric("Write/s", format_rate(static_cast<double>(selected->metrics.write_bytes_per_sec)));
        ImGui::TableNextColumn();
        text_metric("Net RX/s", format_rate(static_cast<double>(selected->metrics.rx_bytes_per_sec)));
        ImGui::TableNextColumn();
        text_metric("Net TX/s", format_rate(static_cast<double>(selected->metrics.tx_bytes_per_sec)));
        ImGui::EndTable();
    }

    ImGui::TextColored(
            severity_color(selected->metrics.severity_score), "Severity %.2f", selected->metrics.severity_score);
    bool const disk_bpf = bpf_collector_loaded(snapshot_.bpf, "disk_io");
    bool const net_bpf = bpf_collector_loaded(snapshot_.bpf, "net_io");
    ImGui::TextDisabled("I/O source: disk %s, network %s",
                        disk_bpf ? "eBPF block layer" : "/proc fallback",
                        net_bpf ? "eBPF socket probes" : "unavailable");
    if (disk_bpf)
    {
        ImGui::SameLine();
        help_marker("Read/s and Write/s are block-device I/O observed by eBPF. "
                    "tmpfs, page-cache-only writes, and very short commands may "
                    "show 0 B; write to a real filesystem and keep the process "
                    "alive long enough for a refresh.");
    }
    ImGui::TextWrapped("Executable: %s", selected->info.exe_path.c_str());
    ImGui::TextWrapped("CWD: %s", selected->info.cwd.c_str());
    ImGui::TextWrapped("Command: %s", selected->info.command.c_str());
    ui::end_panel();
}

void GuiState::draw_processes()
{
    ImGui::SetNextItemWidth(320.0F);
    ImGui::InputTextWithHint("##process-filter", "Filter processes", &process_filter_);
    ImGui::SameLine();
    if (ImGui::Button("Clear"))
    {
        process_filter_.clear();
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Table", process_view_mode_ == ProcessViewMode::table))
    {
        process_view_mode_ = ProcessViewMode::table;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Tree", process_view_mode_ == ProcessViewMode::tree))
    {
        process_view_mode_ = ProcessViewMode::tree;
    }

    std::vector<ProcessRow const*> matching_rows;
    matching_rows.reserve(snapshot_.processes.size());
    for (auto const& row : snapshot_.processes)
    {
        if (process_matches_filter(row, process_filter_))
        {
            matching_rows.push_back(&row);
        }
    }

    bool const has_selection = selected_process() != nullptr;
    ImGui::BeginDisabled(!has_selection);
    if (ImGui::Button("Properties"))
    {
        open_process_properties(selected_pid_);
    }
    ImGui::SameLine();
    if (ImGui::Button("Priority"))
    {
        open_priority_modal();
    }
    ImGui::SameLine();
    if (ImGui::Button("Affinity"))
    {
        open_affinity_modal();
    }
    ImGui::SameLine();
    if (ui::button("Terminate", ui::Tone::warning))
    {
        request_action(ProcessAction::terminate);
    }
    ImGui::SameLine();
    if (ui::button("Kill", ui::Tone::danger))
    {
        request_action(ProcessAction::kill);
    }
    ImGui::SameLine();
    if (ImGui::Button("Suspend"))
    {
        request_action(ProcessAction::stop);
    }
    ImGui::SameLine();
    if (ui::button("Resume", ui::Tone::success))
    {
        request_action(ProcessAction::resume);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("Showing %zu of %zu processes", matching_rows.size(), snapshot_.processes.size());
    ImGui::SameLine();
    ImGui::TextDisabled("eBPF: disk %s, net %s",
                        bpf_collector_loaded(snapshot_.bpf, "disk_io") ? "on" : "off",
                        bpf_collector_loaded(snapshot_.bpf, "net_io") ? "on" : "off");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
    {
        ImGui::BeginTooltip();
        for (auto const& collector : snapshot_.bpf.collectors)
        {
            ImGui::TextUnformatted(collector.c_str());
        }
        ImGui::Separator();
        ImGui::TextWrapped("%s", snapshot_.bpf.status.c_str());
        ImGui::EndTooltip();
    }

    float const width = ImGui::GetContentRegionAvail().x;
    float const height = ImGui::GetContentRegionAvail().y;
    bool const side_by_side = width >= 1180.0F && height >= 420.0F;
    if (side_by_side)
    {
        if (ImGui::BeginTable("process-workspace", 2, ImGuiTableFlags_SizingStretchProp, ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("List", ImGuiTableColumnFlags_WidthStretch, 0.68F);
            ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.32F);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            draw_process_list(matching_rows, ImVec2(0.0F, 0.0F));
            ImGui::TableSetColumnIndex(1);
            draw_selected_process_panel(ImVec2(0.0F, 0.0F));
            ImGui::EndTable();
        }
    }
    else
    {
        float const panel_height = std::clamp(height * 0.34F, 160.0F, 280.0F);
        float const list_height = std::max(220.0F, height - panel_height - ImGui::GetStyle().ItemSpacing.y);
        draw_process_list(matching_rows, ImVec2(0.0F, list_height));
        draw_selected_process_panel(ImVec2(0.0F, panel_height));
    }
}

void GuiState::draw_performance()
{
    auto const& performance = snapshot_.performance;
    auto const& memory = performance.memory;
    uint64_t const memory_used =
            memory.total_bytes > memory.available_bytes ? memory.total_bytes - memory.available_bytes : 0;
    uint64_t const swap_used =
            memory.swap_total_bytes > memory.swap_free_bytes ? memory.swap_total_bytes - memory.swap_free_bytes : 0;
    float const width = ImGui::GetContentRegionAvail().x;
    int const summary_columns = width >= 1200.0F ? 6 : (width >= 760.0F ? 3 : 1);

    if (ImGui::BeginTable("perf-summary", summary_columns, ImGuiTableFlags_SizingStretchSame))
    {
        ImGui::TableNextColumn();
        text_metric("CPU", std::to_string(static_cast<int>(std::round(total_cpu(performance)))) + "%");
        ImGui::TableNextColumn();
        text_metric("RAM", format_bytes(memory_used) + " / " + format_bytes(memory.total_bytes));
        ImGui::TableNextColumn();
        text_metric("Load", std::to_string(performance.load1));
        ImGui::TableNextColumn();
        text_metric("Disk R/W", format_rate(current_disk_read_bps_) + " / " + format_rate(current_disk_write_bps_));
        ImGui::TableNextColumn();
        text_metric("Net R/T", format_rate(current_net_rx_bps_) + " / " + format_rate(current_net_tx_bps_));
        ImGui::TableNextColumn();
        text_metric("GPU/Sensors",
                    std::to_string(performance.gpus.size()) + " / " + std::to_string(performance.sensors.size()));
        ImGui::EndTable();
    }

    ImGui::Separator();
    if (!ImGui::BeginTabBar("performance-tabs", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll))
    {
        return;
    }

    if (ImGui::BeginTabItem("Overview"))
    {
        auto const relative_x = relative_time_axis(history_time_seconds_);
        float const plot_height = std::max(180.0F, ImGui::GetContentRegionAvail().y * 0.42F);
        if (ImPlot::BeginPlot(
                    "CPU and memory", ImVec2(-1.0F, plot_height), ImPlotFlags_NoMouseText | ImPlotFlags_NoTitle))
        {
            ImPlot::SetupAxes("last 4 minutes", "percent", 0, ImPlotAxisFlags_AutoFit);
            ImPlot::SetupAxisLimits(ImAxis_X1, -kPerformanceHistoryWindowSeconds, 0.0, ImGuiCond_Always);
            ImPlot::SetupAxisLimits(ImAxis_Y1, 0.0, 100.0, ImGuiCond_Always);
            ImPlot::SetupAxisFormat(ImAxis_X1, format_relative_time_axis);
            if (!relative_x.empty())
            {
                ImPlot::PlotLine("CPU %", relative_x.data(), cpu_history_.data(), static_cast<int>(relative_x.size()));
                ImPlot::PlotLine("RAM %", relative_x.data(), mem_history_.data(), static_cast<int>(relative_x.size()));
                draw_percent_plot_tooltip(relative_x, cpu_history_, mem_history_);
            }
            ImPlot::EndPlot();
        }

        if (ImPlot::BeginPlot("I/O rates", ImVec2(-1.0F, plot_height), ImPlotFlags_NoMouseText | ImPlotFlags_NoTitle))
        {
            ImPlot::SetupAxes("last 4 minutes", "MiB/s", 0, ImPlotAxisFlags_AutoFit);
            ImPlot::SetupAxisLimits(ImAxis_X1, -kPerformanceHistoryWindowSeconds, 0.0, ImGuiCond_Always);
            ImPlot::SetupAxisFormat(ImAxis_X1, format_relative_time_axis);
            constexpr double mib = 1024.0 * 1024.0;
            plot_scaled_line("Disk read", relative_x, disk_read_history_, mib);
            plot_scaled_line("Disk write", relative_x, disk_write_history_, mib);
            plot_scaled_line("Net RX", relative_x, net_rx_history_, mib);
            plot_scaled_line("Net TX", relative_x, net_tx_history_, mib);
            draw_io_plot_tooltip(relative_x, disk_read_history_, disk_write_history_, net_rx_history_, net_tx_history_);
            ImPlot::EndPlot();
        }
        ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("CPU"))
    {
        if (ImGui::BeginTable("cpu-table",
                              3,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_Resizable |
                                      ImGuiTableFlags_ScrollY,
                              ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("CPU", ImGuiTableColumnFlags_WidthFixed, 100.0F);
            ImGui::TableSetupColumn("Usage", ImGuiTableColumnFlags_WidthFixed, 110.0F);
            ImGui::TableSetupColumn("Bar");
            ImGui::TableHeadersRow();
            for (auto const& cpu : performance.cpus)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(cpu.id.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%.1f%%", cpu.usage_percent);
                ImGui::TableSetColumnIndex(2);
                ImGui::ProgressBar(static_cast<float>(std::clamp(cpu.usage_percent / 100.0, 0.0, 1.0)),
                                   ImVec2(-1.0F, 0.0F));
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Memory"))
    {
        float const memory_ratio = memory.total_bytes == 0
                                           ? 0.0F
                                           : static_cast<float>(static_cast<double>(memory_used) /
                                                                static_cast<double>(memory.total_bytes));
        float const swap_ratio = memory.swap_total_bytes == 0
                                         ? 0.0F
                                         : static_cast<float>(static_cast<double>(swap_used) /
                                                              static_cast<double>(memory.swap_total_bytes));
        ImGui::Text("Memory");
        ImGui::ProgressBar(memory_ratio,
                           ImVec2(-1.0F, 0.0F),
                           (format_bytes(memory_used) + " / " + format_bytes(memory.total_bytes)).c_str());
        ImGui::Text("Swap");
        ImGui::ProgressBar(swap_ratio,
                           ImVec2(-1.0F, 0.0F),
                           (format_bytes(swap_used) + " / " + format_bytes(memory.swap_total_bytes)).c_str());
        ImGui::SeparatorText("Breakdown");
        ImGui::Text("Available: %s", format_bytes(memory.available_bytes).c_str());
        ImGui::Text("Free: %s", format_bytes(memory.free_bytes).c_str());
        ImGui::Text("Buffers: %s", format_bytes(memory.buffers_bytes).c_str());
        ImGui::Text("Cached: %s", format_bytes(memory.cached_bytes).c_str());
        ImGui::SeparatorText("Pressure");
        ImGui::Text("PSI some avg10: %.2f", memory.pressure_some_avg10);
        ImGui::Text("PSI full avg10: %.2f", memory.pressure_full_avg10);
        ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Disks"))
    {
        text_metric("Aggregate read", format_rate(current_disk_read_bps_));
        ImGui::SameLine();
        text_metric("Aggregate write", format_rate(current_disk_write_bps_));
        if (ImGui::BeginTable("disk-table",
                              6,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_Resizable |
                                      ImGuiTableFlags_ScrollY,
                              ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Device");
            ImGui::TableSetupColumn("Reads");
            ImGui::TableSetupColumn("Writes");
            ImGui::TableSetupColumn("Read bytes");
            ImGui::TableSetupColumn("Written bytes");
            ImGui::TableSetupColumn("I/O ms");
            ImGui::TableHeadersRow();
            for (auto const& disk : performance.disks)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(disk.name.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%lu", static_cast<unsigned long>(disk.reads_completed));
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%lu", static_cast<unsigned long>(disk.writes_completed));
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(format_bytes(disk.sectors_read * 512ULL).c_str());
                ImGui::TableSetColumnIndex(4);
                ImGui::TextUnformatted(format_bytes(disk.sectors_written * 512ULL).c_str());
                ImGui::TableSetColumnIndex(5);
                ImGui::Text("%lu", static_cast<unsigned long>(disk.io_ms));
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Network"))
    {
        text_metric("Aggregate RX", format_rate(current_net_rx_bps_));
        ImGui::SameLine();
        text_metric("Aggregate TX", format_rate(current_net_tx_bps_));
        if (ImGui::BeginTable("network-table",
                              6,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_Resizable |
                                      ImGuiTableFlags_ScrollY,
                              ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Interface");
            ImGui::TableSetupColumn("State");
            ImGui::TableSetupColumn("RX bytes");
            ImGui::TableSetupColumn("TX bytes");
            ImGui::TableSetupColumn("RX packets");
            ImGui::TableSetupColumn("TX packets");
            ImGui::TableHeadersRow();
            for (auto const& network : performance.networks)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(network.name.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(network.up ? "up" : "down");
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(format_bytes(network.rx_bytes).c_str());
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(format_bytes(network.tx_bytes).c_str());
                ImGui::TableSetColumnIndex(4);
                ImGui::Text("%lu", static_cast<unsigned long>(network.rx_packets));
                ImGui::TableSetColumnIndex(5);
                ImGui::Text("%lu", static_cast<unsigned long>(network.tx_packets));
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("GPUs"))
    {
        if (ImGui::BeginTable("gpu-table",
                              6,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_Resizable |
                                      ImGuiTableFlags_ScrollY,
                              ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Card");
            ImGui::TableSetupColumn("Vendor");
            ImGui::TableSetupColumn("Device");
            ImGui::TableSetupColumn("Driver");
            ImGui::TableSetupColumn("VRAM");
            ImGui::TableSetupColumn("Bar");
            ImGui::TableHeadersRow();
            for (auto const& gpu : performance.gpus)
            {
                float const vram_ratio = gpu.vram_total_bytes == 0
                                                 ? 0.0F
                                                 : static_cast<float>(static_cast<double>(gpu.vram_used_bytes) /
                                                                      static_cast<double>(gpu.vram_total_bytes));
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(gpu.card.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(gpu.vendor.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(gpu.device.c_str());
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(gpu.driver.c_str());
                ImGui::TableSetColumnIndex(4);
                ImGui::Text("%s / %s",
                            format_bytes(gpu.vram_used_bytes).c_str(),
                            format_bytes(gpu.vram_total_bytes).c_str());
                ImGui::TableSetColumnIndex(5);
                ImGui::ProgressBar(vram_ratio, ImVec2(-1.0F, 0.0F));
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Sensors"))
    {
        if (ImGui::BeginTable("sensor-table",
                              4,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_Resizable |
                                      ImGuiTableFlags_ScrollY,
                              ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Chip");
            ImGui::TableSetupColumn("Label");
            ImGui::TableSetupColumn("Value");
            ImGui::TableSetupColumn("Unit");
            ImGui::TableHeadersRow();
            for (auto const& sensor : performance.sensors)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(sensor.chip.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(sensor.label.c_str());
                ImGui::TableSetColumnIndex(2);
                if (sensor.unit == "C" && sensor.value >= 80.0)
                {
                    ImGui::TextColored(ui::status_color(false), "%.1f", sensor.value);
                }
                else
                {
                    ImGui::Text("%.1f", sensor.value);
                }
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(sensor.unit.c_str());
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }

    ImGui::EndTabBar();
}

void GuiState::draw_disk_list(std::vector<DiskSample const*>& visible_disks, ImVec2 size)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Sortable |
                                      ImGuiTableFlags_Reorderable;
    if (!ImGui::BeginTable("disk-devices-table", 11, flags, size))
    {
        return;
    }
    ImGui::TableSetupColumn("Device", ImGuiTableColumnFlags_WidthFixed, 110.0F);
    ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 90.0F);
    ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 95.0F);
    ImGui::TableSetupColumn("Read/s", ImGuiTableColumnFlags_WidthFixed, 105.0F);
    ImGui::TableSetupColumn("Write/s", ImGuiTableColumnFlags_WidthFixed, 105.0F);
    ImGui::TableSetupColumn("IOPS", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Busy", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Await", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Queue", ImGuiTableColumnFlags_WidthFixed, 75.0F);
    ImGui::TableSetupColumn("In flight", ImGuiTableColumnFlags_WidthFixed, 75.0F);
    ImGui::TableSetupColumn("Scheduler", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    if (ImGuiTableSortSpecs* sort_specs = ImGui::TableGetSortSpecs())
    {
        if (sort_specs->SpecsCount > 0)
        {
            std::stable_sort(visible_disks.begin(),
                             visible_disks.end(),
                             [sort_specs](DiskSample const* lhs, DiskSample const* rhs) {
                                 return compare_disk_rows(lhs, rhs, sort_specs) < 0;
                             });
        }
    }

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(visible_disks.size()));
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
        {
            auto const& disk = *visible_disks[static_cast<std::size_t>(i)];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(disk.name.c_str());
            bool const selected = selected_disk_ == disk.name;
            if (ImGui::Selectable(disk.name.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
            {
                selected_disk_ = disk.name;
            }
            ImGui::PopID();
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(disk_kind_text(disk).c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(format_bytes(disk.size_bytes).c_str());
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(format_rate_bytes(disk.read_bytes_per_sec).c_str());
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(format_rate_bytes(disk.write_bytes_per_sec).c_str());
            ImGui::TableSetColumnIndex(5);
            ImGui::Text("%.1f", disk_total_iops(disk));
            ImGui::TableSetColumnIndex(6);
            auto const busy_color = disk.utilization_percent >= 80.0
                                            ? ui::status_color(false)
                                            : ui::severity_color(disk.utilization_percent / 100.0);
            ImGui::TextColored(busy_color, "%.1f%%", disk.utilization_percent);
            ImGui::TableSetColumnIndex(7);
            ImGui::Text("%.1f ms", disk_await_ms(disk));
            ImGui::TableSetColumnIndex(8);
            ImGui::Text("%.2f", disk.avg_queue_depth);
            ImGui::TableSetColumnIndex(9);
            ImGui::Text("%lu", static_cast<unsigned long>(disk.in_flight));
            ImGui::TableSetColumnIndex(10);
            ImGui::TextUnformatted(disk.scheduler.empty() ? "-" : disk.scheduler.c_str());
            if (ImGui::IsItemHovered() && !disk.scheduler.empty())
            {
                ImGui::SetTooltip("%s", disk.scheduler.c_str());
            }
        }
    }
    ImGui::EndTable();
}

void GuiState::draw_mount_list(std::vector<MountSample const*>& visible_mounts, ImVec2 size)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Sortable |
                                      ImGuiTableFlags_Reorderable;
    if (!ImGui::BeginTable("disk-mounts-table", 7, flags, size))
    {
        return;
    }
    ImGui::TableSetupColumn("Mount", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("FS", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("Used", ImGuiTableColumnFlags_WidthFixed, 150.0F);
    ImGui::TableSetupColumn("Used bytes", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("Available", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("Total", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    if (ImGuiTableSortSpecs* sort_specs = ImGui::TableGetSortSpecs())
    {
        if (sort_specs->SpecsCount > 0)
        {
            std::stable_sort(visible_mounts.begin(),
                             visible_mounts.end(),
                             [sort_specs](MountSample const* lhs, MountSample const* rhs) {
                                 return compare_mount_rows(lhs, rhs, sort_specs) < 0;
                             });
        }
    }

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(visible_mounts.size()));
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
        {
            auto const& mount = *visible_mounts[static_cast<std::size_t>(i)];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(mount.mount_point.c_str());
            bool const selected = selected_mount_path_ == mount.mount_point;
            if (ImGui::Selectable(mount.mount_point.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
            {
                selected_mount_path_ = mount.mount_point;
            }
            ImGui::PopID();
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", mount.options.c_str());
            }
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(mount.source.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(mount.filesystem.c_str());
            ImGui::TableSetColumnIndex(3);
            float const ratio = static_cast<float>(std::clamp(mount.used_percent / 100.0, 0.0, 1.0));
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram,
                                  mount.used_percent >= 90.0 ? ui::palette().danger
                                                             : (mount.used_percent >= 80.0 ? ui::palette().warning
                                                                                           : ui::palette().accent));
            char overlay[32]{};
            std::snprintf(overlay, sizeof(overlay), "%.1f%%", mount.used_percent);
            ImGui::ProgressBar(ratio, ImVec2(-1.0F, 0.0F), overlay);
            ImGui::PopStyleColor();
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(format_bytes(mount.used_bytes).c_str());
            ImGui::TableSetColumnIndex(5);
            ImGui::TextUnformatted(format_bytes(mount.available_bytes).c_str());
            ImGui::TableSetColumnIndex(6);
            ImGui::TextUnformatted(format_bytes(mount.total_bytes).c_str());
        }
    }
    ImGui::EndTable();
}

void GuiState::draw_disk_processes(std::vector<ProcessRow const*>& visible_processes, ImVec2 size)
{
    std::stable_sort(
            visible_processes.begin(), visible_processes.end(), [](ProcessRow const* lhs, ProcessRow const* rhs) {
                auto const lhs_total = lhs->metrics.read_bytes_per_sec + lhs->metrics.write_bytes_per_sec;
                auto const rhs_total = rhs->metrics.read_bytes_per_sec + rhs->metrics.write_bytes_per_sec;
                if (lhs_total != rhs_total)
                {
                    return lhs_total > rhs_total;
                }
                return lhs->info.pid < rhs->info.pid;
            });

    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Reorderable;
    if (!ImGui::BeginTable("disk-processes-table", 7, flags, size))
    {
        return;
    }
    ImGui::TableSetupColumn("PID", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("User", ImGuiTableColumnFlags_WidthFixed, 110.0F);
    ImGui::TableSetupColumn("Read/s", ImGuiTableColumnFlags_WidthFixed, 110.0F);
    ImGui::TableSetupColumn("Write/s", ImGuiTableColumnFlags_WidthFixed, 110.0F);
    ImGui::TableSetupColumn("FDs", ImGuiTableColumnFlags_WidthFixed, 70.0F);
    ImGui::TableSetupColumn("Command", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(visible_processes.size()));
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
        {
            auto const& row = *visible_processes[static_cast<std::size_t>(i)];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(row.info.pid);
            bool const selected = selected_pid_ == row.info.pid;
            if (ImGui::Selectable(std::to_string(row.info.pid).c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
            {
                selected_pid_ = row.info.pid;
            }
            ImGui::PopID();
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(row.info.name.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(row.info.user.c_str());
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(format_rate_bytes(row.metrics.read_bytes_per_sec).c_str());
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(format_rate_bytes(row.metrics.write_bytes_per_sec).c_str());
            ImGui::TableSetColumnIndex(5);
            ImGui::Text("%zu", row.info.fd_count);
            ImGui::TableSetColumnIndex(6);
            ImGui::TextUnformatted(row.info.command.c_str());
            if (ImGui::IsItemHovered() && !row.info.command.empty())
            {
                ImGui::SetTooltip("%s", row.info.command.c_str());
            }
        }
    }
    ImGui::EndTable();
}

void GuiState::draw_disk_usage_tree_node(DiskUsageNode const& node, uint64_t root_bytes)
{
    double const percent =
            root_bytes == 0 ? 0.0 : (static_cast<double>(node.bytes) / static_cast<double>(root_bytes)) * 100.0;
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow;
    if (node.children.empty())
    {
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    }
    if (node.path == disk_usage_result_.root.path)
    {
        flags |= ImGuiTreeNodeFlags_DefaultOpen;
    }

    ImGui::PushID(node.path.c_str());
    bool const open = ImGui::TreeNodeEx(
            "##usage-node", flags, "%s  %s  %.1f%%", node.name.c_str(), format_bytes(node.bytes).c_str(), percent);
    if (ImGui::BeginPopupContextItem("usage-node-menu"))
    {
        if (ImGui::MenuItem("Copy Path"))
        {
            ImGui::SetClipboardText(node.path.c_str());
        }
        if (ImGui::MenuItem("Copy Size"))
        {
            auto const size = format_bytes(node.bytes);
            ImGui::SetClipboardText(size.c_str());
        }
        ImGui::EndPopup();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
    {
        ImGui::BeginTooltip();
        ImGui::TextUnformatted(node.path.c_str());
        ImGui::Text("Size: %s", format_bytes(node.bytes).c_str());
        ImGui::Text("Files: %lu", static_cast<unsigned long>(node.file_count));
        ImGui::Text("Dirs: %lu", static_cast<unsigned long>(node.dir_count));
        if (node.unreadable)
        {
            ImGui::TextColored(ui::palette().warning, "unreadable entries");
        }
        if (node.truncated)
        {
            ImGui::TextColored(ui::palette().warning, "children list truncated");
        }
        ImGui::EndTooltip();
    }

    if (open && !node.children.empty())
    {
        for (auto const& child : node.children)
        {
            draw_disk_usage_tree_node(child, root_bytes);
        }
        if (node.hidden_children > 0)
        {
            ImGui::TextDisabled("... %zu smaller items hidden", node.hidden_children);
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void GuiState::draw_disk_usage_analysis(ImVec2 size)
{
    if (!ui::begin_panel("disk-usage-analysis-panel", size))
    {
        ui::end_panel();
        return;
    }

    auto const* mount = selected_mount();
    auto const status = disk_usage_worker_.status();
    bool const running = status.running;
    ImGui::SeparatorText("Usage analysis");
    if (mount != nullptr)
    {
        ImGui::Text("Selected: %s", mount->mount_point.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("%s | %s used", mount->filesystem.c_str(), format_bytes(mount->used_bytes).c_str());
        if (mount->filesystem == "btrfs")
        {
            ImGui::TextDisabled("Scope: selected subvolume only; Btrfs usage is reported for the "
                                "whole filesystem.");
        }
    }
    else
    {
        ImGui::TextDisabled("Select a mount to analyze.");
    }

    ImGui::BeginDisabled(mount == nullptr || running);
    if (ui::button("Analyze", ui::Tone::accent))
    {
        request_disk_usage_analysis();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(mount == nullptr);
    if (ImGui::Button("Copy Mount"))
    {
        ImGui::SetClipboardText(mount->mount_point.c_str());
    }
    ImGui::EndDisabled();
    if (running && status.mount_point)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("scanning %s...", status.mount_point->c_str());
    }

    bool const has_result = !disk_usage_result_.mount_point.empty();
    if (!has_result)
    {
        ImGui::Separator();
        ImGui::TextDisabled("No analysis result yet.");
        ui::end_panel();
        return;
    }

    if (!disk_usage_result_.ok)
    {
        ImGui::Separator();
        ImGui::TextColored(ui::status_color(false), "%s", disk_usage_result_.message.c_str());
        ui::end_panel();
        return;
    }

    ImGui::Separator();
    auto const& result = disk_usage_result_;
    MountSample const* result_mount = nullptr;
    for (auto const& candidate : snapshot_.performance.mounts)
    {
        if (candidate.mount_point == result.mount_point)
        {
            result_mount = &candidate;
            break;
        }
    }
    uint64_t const filesystem_used = result_mount == nullptr ? 0 : result_mount->used_bytes;
    uint64_t const not_in_scope = filesystem_used > result.root.bytes ? filesystem_used - result.root.bytes : 0;
    int const columns = ImGui::GetContentRegionAvail().x >= 1020.0F ? 6 : 2;
    if (ImGui::BeginTable("usage-analysis-summary", columns, ImGuiTableFlags_SizingStretchSame))
    {
        ImGui::TableNextColumn();
        text_metric("Root", result.mount_point);
        ImGui::TableNextColumn();
        text_metric("Allocated", format_bytes(result.root.bytes));
        ImGui::TableNextColumn();
        text_metric("Filesystem used", filesystem_used == 0 ? "-" : format_bytes(filesystem_used));
        ImGui::TableNextColumn();
        text_metric("Outside scope", filesystem_used == 0 ? "-" : format_bytes(not_in_scope));
        ImGui::TableNextColumn();
        text_metric("Files", std::to_string(result.root.file_count));
        ImGui::TableNextColumn();
        text_metric("Dirs", std::to_string(result.root.dir_count));
        ImGui::EndTable();
    }
    ImGui::TextDisabled("Finished in %.2fs | %lu entries scanned",
                        result.elapsed_seconds,
                        static_cast<unsigned long>(result.scanned_entries));
    if (result_mount != nullptr && result_mount->filesystem == "btrfs" && not_in_scope > 1024ULL * 1024ULL * 1024ULL)
    {
        ImGui::TextColored(ui::palette().warning,
                           "Btrfs reports filesystem-wide usage; this analysis excludes other "
                           "subvolumes/mountpoints and shared metadata.");
    }
    if (result.skipped_entries + result.unreadable_entries > 0)
    {
        ImGui::TextDisabled("Skipped/unreadable entries: %lu",
                            static_cast<unsigned long>(result.skipped_entries + result.unreadable_entries));
    }

    auto draw_top_items = [&] {
        constexpr ImGuiTableFlags table_flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter |
                                                ImGuiTableFlags_BordersV | ImGuiTableFlags_Resizable |
                                                ImGuiTableFlags_ScrollY | ImGuiTableFlags_Reorderable;
        if (!ImGui::BeginTable("usage-top-items", 6, table_flags, ImVec2(0.0F, 0.0F)))
        {
            return;
        }
        ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 105.0F);
        ImGui::TableSetupColumn("%", ImGuiTableColumnFlags_WidthFixed, 60.0F);
        ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 80.0F);
        ImGui::TableSetupColumn("Files", ImGuiTableColumnFlags_WidthFixed, 80.0F);
        ImGui::TableSetupColumn("Path", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 70.0F);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(result.top_items.size()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                auto const& item = result.top_items[static_cast<std::size_t>(i)];
                double const percent =
                        result.root.bytes == 0
                                ? 0.0
                                : (static_cast<double>(item.bytes) / static_cast<double>(result.root.bytes)) * 100.0;
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(format_bytes(item.bytes).c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%.1f%%", percent);
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(item.directory ? "dir" : "file");
                ImGui::TableSetColumnIndex(3);
                if (item.directory)
                {
                    ImGui::Text("%lu", static_cast<unsigned long>(item.file_count));
                }
                else
                {
                    ImGui::TextDisabled("-");
                }
                ImGui::TableSetColumnIndex(4);
                ImGui::TextUnformatted(item.path.c_str());
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                {
                    ImGui::SetTooltip("%s", item.path.c_str());
                }
                ImGui::TableSetColumnIndex(5);
                ImGui::PushID(item.path.c_str());
                if (ImGui::SmallButton("Copy"))
                {
                    ImGui::SetClipboardText(item.path.c_str());
                }
                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    };

    auto draw_tree = [&] {
        if (ImGui::BeginChild("usage-tree-child",
                              ImVec2(0.0F, 0.0F),
                              ImGuiChildFlags_Borders,
                              ImGuiWindowFlags_HorizontalScrollbar))
        {
            draw_disk_usage_tree_node(result.root, result.root.bytes);
        }
        ImGui::EndChild();
    };

    float const width = ImGui::GetContentRegionAvail().x;
    float const height = ImGui::GetContentRegionAvail().y;
    bool const side_by_side = width >= 1120.0F && height >= 320.0F;
    if (side_by_side)
    {
        if (ImGui::BeginTable("usage-analysis-workspace", 2, ImGuiTableFlags_SizingStretchProp, ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Largest", ImGuiTableColumnFlags_WidthStretch, 0.56F);
            ImGui::TableSetupColumn("Tree", ImGuiTableColumnFlags_WidthStretch, 0.44F);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::SeparatorText("Largest items");
            draw_top_items();
            ImGui::TableSetColumnIndex(1);
            ImGui::SeparatorText("Tree");
            draw_tree();
            ImGui::EndTable();
        }
    }
    else
    {
        float const top_height = std::max(180.0F, height * 0.48F);
        ImGui::SeparatorText("Largest items");
        if (ImGui::BeginChild("usage-top-child", ImVec2(0.0F, top_height), ImGuiChildFlags_None))
        {
            draw_top_items();
        }
        ImGui::EndChild();
        ImGui::SeparatorText("Tree");
        draw_tree();
    }

    ui::end_panel();
}

void GuiState::draw_selected_disk_panel(ImVec2 size)
{
    if (!ui::begin_panel("selected-disk-panel", size))
    {
        ui::end_panel();
        return;
    }

    ImGui::SeparatorText("Selected disk");
    auto const* disk = selected_disk();
    if (disk == nullptr)
    {
        ImGui::TextDisabled("Select a device to inspect rates, topology and health signals.");
        ui::end_panel();
        return;
    }

    ImGui::Text("%s", disk->name.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%s %d:%d", disk_kind_text(*disk).c_str(), disk->major, disk->minor);
    if (ImGui::Button("Copy Device"))
    {
        ImGui::SetClipboardText(disk->name.c_str());
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(disk->scheduler.empty());
    if (ImGui::Button("Copy Scheduler"))
    {
        ImGui::SetClipboardText(disk->scheduler.c_str());
    }
    ImGui::EndDisabled();

    if (ImGui::BeginTable("selected-disk-summary", 2, ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableNextColumn();
        text_metric("Model", disk->model.empty() ? "-" : disk->model);
        ImGui::TableNextColumn();
        text_metric("Vendor", disk->vendor.empty() ? "-" : disk->vendor);
        ImGui::TableNextColumn();
        text_metric("Size", format_bytes(disk->size_bytes));
        ImGui::TableNextColumn();
        text_metric("Scheduler", disk->scheduler.empty() ? "-" : disk->scheduler);
        ImGui::TableNextColumn();
        text_metric("Logical block", format_bytes(disk->logical_block_size));
        ImGui::TableNextColumn();
        text_metric("Physical block", format_bytes(disk->physical_block_size));
        ImGui::TableNextColumn();
        text_metric("Reads", std::to_string(disk->reads_completed));
        ImGui::TableNextColumn();
        text_metric("Writes", std::to_string(disk->writes_completed));
        ImGui::TableNextColumn();
        text_metric("Merged R/W", std::to_string(disk->reads_merged) + " / " + std::to_string(disk->writes_merged));
        ImGui::TableNextColumn();
        text_metric("In flight", std::to_string(disk->in_flight));
        ImGui::EndTable();
    }

    ImGui::SeparatorText("Live I/O");
    ImGui::Text("Read %s | Write %s",
                format_rate_bytes(disk->read_bytes_per_sec).c_str(),
                format_rate_bytes(disk->write_bytes_per_sec).c_str());
    ImGui::Text("IOPS %.1f | Await %.1f ms | Queue %.2f",
                disk_total_iops(*disk),
                disk_await_ms(*disk),
                disk->avg_queue_depth);
    float const busy_ratio = static_cast<float>(std::clamp(disk->utilization_percent / 100.0, 0.0, 1.0));
    char busy_overlay[32]{};
    std::snprintf(busy_overlay, sizeof(busy_overlay), "%.1f%% busy", disk->utilization_percent);
    ImGui::ProgressBar(busy_ratio, ImVec2(-1.0F, 0.0F), busy_overlay);

    ImGui::SeparatorText("Signals");
    if (disk->utilization_percent >= 80.0)
    {
        ImGui::TextColored(ui::palette().warning, "Device is saturated. Inspect top writers and queue depth.");
    }
    else
    {
        ImGui::TextColored(ui::palette().success, "Device is not saturated.");
    }
    if (disk_await_ms(*disk) >= 20.0)
    {
        ImGui::TextColored(ui::palette().warning, "Latency is elevated. Look for sustained random I/O.");
    }
    if (!disk->rotational && !disk->partition)
    {
        ImGui::TextDisabled("Trim is available from the toolbar for SSD/NVMe devices.");
    }
    if (disk->rotational && disk->avg_queue_depth > 2.0)
    {
        ImGui::TextColored(ui::palette().warning,
                           "Rotational disk has queue pressure; large writers may "
                           "hurt interactivity.");
    }

    ui::end_panel();
}

void GuiState::draw_disks()
{
    if (!selected_disk_.empty() && selected_disk() == nullptr)
    {
        selected_disk_.clear();
    }
    if (!selected_mount_path_.empty() && selected_mount() == nullptr)
    {
        selected_mount_path_.clear();
    }

    std::vector<DiskSample const*> visible_disks;
    visible_disks.reserve(snapshot_.performance.disks.size());
    for (auto const& disk : snapshot_.performance.disks)
    {
        if (disk_matches_filter(disk, disk_filter_))
        {
            visible_disks.push_back(&disk);
        }
    }
    if (selected_disk_.empty() && !visible_disks.empty())
    {
        selected_disk_ = visible_disks.front()->name;
    }

    std::vector<MountSample const*> visible_mounts;
    visible_mounts.reserve(snapshot_.performance.mounts.size());
    for (auto const& mount : snapshot_.performance.mounts)
    {
        if (mount_matches_filter(mount, mount_filter_))
        {
            visible_mounts.push_back(&mount);
        }
    }
    if (selected_mount_path_.empty() && !visible_mounts.empty())
    {
        selected_mount_path_ = visible_mounts.front()->mount_point;
    }

    std::vector<ProcessRow const*> disk_processes;
    disk_processes.reserve(snapshot_.processes.size());
    for (auto const& row : snapshot_.processes)
    {
        auto const total = row.metrics.read_bytes_per_sec + row.metrics.write_bytes_per_sec;
        if (total > 0 || (!disk_filter_.empty() && process_matches_filter(row, disk_filter_)))
        {
            disk_processes.push_back(&row);
        }
    }

    uint64_t read_rate = 0;
    uint64_t write_rate = 0;
    uint64_t total_device_size = 0;
    std::size_t busy_devices = 0;
    for (auto const& disk : snapshot_.performance.disks)
    {
        read_rate += disk.read_bytes_per_sec;
        write_rate += disk.write_bytes_per_sec;
        if (!disk.partition)
        {
            total_device_size += disk.size_bytes;
        }
        if (disk.utilization_percent >= 80.0)
        {
            ++busy_devices;
        }
    }
    std::size_t high_mounts = 0;
    for (auto const& mount : snapshot_.performance.mounts)
    {
        if (mount.total_bytes > 0 && mount.used_percent >= 80.0)
        {
            ++high_mounts;
        }
    }

    ImGui::SetNextItemWidth(300.0F);
    ImGui::InputTextWithHint("##disk-filter", "Filter devices/processes", &disk_filter_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(260.0F);
    ImGui::InputTextWithHint("##mount-filter", "Filter mounts", &mount_filter_);
    ImGui::SameLine();
    if (ImGui::Button("Clear"))
    {
        disk_filter_.clear();
        mount_filter_.clear();
    }

    auto const disk_status = disk_action_worker_.status();
    bool const disk_busy = disk_status.running;
    ImGui::BeginDisabled(disk_busy);
    ImGui::SameLine();
    if (ui::button("Sync", ui::Tone::accent))
    {
        request_disk_action(DiskAction::sync_all);
    }
    ImGui::SameLine();
    if (ui::button("Trim SSDs", ui::Tone::success))
    {
        request_disk_action(DiskAction::trim_ssds);
    }
    ImGui::SameLine();
    if (ui::button("Drop Caches", ui::Tone::warning))
    {
        request_disk_action(DiskAction::drop_caches);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(selected_mount() == nullptr || disk_usage_worker_.status().running);
    if (ui::button("Analyze Mount", ui::Tone::accent))
    {
        request_disk_usage_analysis();
    }
    ImGui::EndDisabled();
    if (disk_busy && disk_status.action)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("running %s...", disk_action_label(*disk_status.action));
    }

    float const width = ImGui::GetContentRegionAvail().x;
    int const summary_columns = width >= 1180.0F ? 6 : (width >= 760.0F ? 3 : 1);
    if (ImGui::BeginTable("disk-summary", summary_columns, ImGuiTableFlags_SizingStretchSame))
    {
        ImGui::TableNextColumn();
        text_metric("Devices", std::to_string(snapshot_.performance.disks.size()));
        ImGui::TableNextColumn();
        text_metric("Capacity", format_bytes(total_device_size));
        ImGui::TableNextColumn();
        text_metric("Read/s", format_rate_bytes(read_rate));
        ImGui::TableNextColumn();
        text_metric("Write/s", format_rate_bytes(write_rate));
        ImGui::TableNextColumn();
        text_metric("Busy", std::to_string(busy_devices));
        ImGui::TableNextColumn();
        text_metric("High mounts", std::to_string(high_mounts));
        ImGui::EndTable();
    }

    ImGui::Separator();
    float const height = ImGui::GetContentRegionAvail().y;
    bool const side_by_side = width >= 1280.0F && height >= 440.0F;
    auto draw_tables = [&](ImVec2 table_size) {
        if (ImGui::BeginTabBar("disk-data-tabs", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll))
        {
            if (ImGui::BeginTabItem("Devices"))
            {
                draw_disk_list(visible_disks, table_size);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Mounts"))
            {
                draw_mount_list(visible_mounts, table_size);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Usage Analysis"))
            {
                draw_disk_usage_analysis(table_size);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Top I/O"))
            {
                draw_disk_processes(disk_processes, table_size);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    };

    if (side_by_side)
    {
        if (ImGui::BeginTable("disk-workspace", 2, ImGuiTableFlags_SizingStretchProp, ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Disk data", ImGuiTableColumnFlags_WidthStretch, 0.68F);
            ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.32F);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            draw_tables(ImVec2(0.0F, 0.0F));
            ImGui::TableSetColumnIndex(1);
            draw_selected_disk_panel(ImVec2(0.0F, 0.0F));
            ImGui::EndTable();
        }
    }
    else
    {
        float const panel_height = std::clamp(height * 0.36F, 190.0F, 340.0F);
        float const table_height = std::max(220.0F, height - panel_height - ImGui::GetStyle().ItemSpacing.y);
        draw_tables(ImVec2(0.0F, table_height));
        draw_selected_disk_panel(ImVec2(0.0F, panel_height));
    }
}

void GuiState::draw_service_list(std::vector<ServiceUnit const*>& visible_units, ImVec2 size)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Reorderable;
    if (ImGui::BeginTable("services-table", 6, flags, size))
    {
        ImGui::TableSetupColumn("Unit", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Scope", ImGuiTableColumnFlags_WidthFixed, 80.0F);
        ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 90.0F);
        ImGui::TableSetupColumn("Load", ImGuiTableColumnFlags_WidthFixed, 90.0F);
        ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 150.0F);
        ImGui::TableSetupColumn("Description", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        if (ImGuiTableSortSpecs* sort_specs = ImGui::TableGetSortSpecs())
        {
            if (sort_specs->SpecsCount > 0)
            {
                std::stable_sort(visible_units.begin(),
                                 visible_units.end(),
                                 [sort_specs](ServiceUnit const* lhs, ServiceUnit const* rhs) {
                                     return compare_service_rows(lhs, rhs, sort_specs) < 0;
                                 });
            }
        }

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(visible_units.size()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                auto const& unit = *visible_units[static_cast<std::size_t>(i)];
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                bool const selected =
                        selected_service_ && *selected_service_ == unit.name && selected_service_scope_ == unit.scope;
                ImGui::PushID((unit.scope + "\n" + unit.name).c_str());
                if (ImGui::Selectable(unit.name.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
                {
                    selected_service_ = unit.name;
                    selected_service_scope_ = unit.scope;
                    service_details_worker_.request(unit.name, unit.scope);
                }
                ImGui::PopID();
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(unit.scope.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(unit.kind.c_str());
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(unit.load_state.c_str());
                ImGui::TableSetColumnIndex(4);
                ImGui::Text("%s/%s", unit.active_state.c_str(), unit.sub_state.c_str());
                ImGui::TableSetColumnIndex(5);
                ImGui::TextUnformatted(unit.description.c_str());
            }
        }
        ImGui::EndTable();
    }
}

void GuiState::draw_selected_service_panel(ImVec2 size)
{
    if (!ui::begin_panel("selected-service-panel", size))
    {
        ui::end_panel();
        return;
    }

    ImGui::SeparatorText("Selected unit");
    if (!selected_service_)
    {
        ImGui::TextDisabled("Select a unit to inspect status, dependencies and logs.");
        ui::end_panel();
        return;
    }

    auto const status = service_details_worker_.status();
    bool const details_match =
            service_details_.name == *selected_service_ && service_details_.scope == selected_service_scope_;
    ImGui::Text("%s", selected_service_->c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("[%s]", selected_service_scope_.c_str());
    if (status.loading)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("loading...");
    }
    if (ImGui::Button("Refresh Details"))
    {
        service_details_worker_.request(*selected_service_, selected_service_scope_);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(service_override_worker_.status().running);
    if (ImGui::Button("Create Override"))
    {
        open_service_override_modal();
    }
    ImGui::EndDisabled();
    if (!status.last_error.empty())
    {
        ImGui::TextColored(ui::status_color(false), "%s", status.last_error.c_str());
    }

    if (!details_match)
    {
        ImGui::TextDisabled("Waiting for unit details.");
        ImGui::EndChild();
        return;
    }

    auto const& details = service_details_;
    if (ImGui::BeginTabBar("service-details-tabs", ImGuiTabBarFlags_FittingPolicyScroll))
    {
        if (ImGui::BeginTabItem("Summary"))
        {
            if (ImGui::BeginTable("service-summary", 2, ImGuiTableFlags_SizingStretchProp))
            {
                ImGui::TableNextColumn();
                text_metric("Scope", details.scope);
                ImGui::TableNextColumn();
                text_metric("Description", details.description);
                ImGui::TableNextColumn();
                text_metric("State", details.active_state + "/" + details.sub_state);
                ImGui::TableNextColumn();
                text_metric("Load", details.load_state);
                ImGui::TableNextColumn();
                text_metric("Unit file", details.unit_file_state);
                ImGui::TableNextColumn();
                text_metric("Main PID", details.main_pid);
                ImGui::TableNextColumn();
                text_metric("Exit status", details.exec_main_status);
                ImGui::TableNextColumn();
                text_metric("Memory", details.memory_current);
                ImGui::TableNextColumn();
                text_metric("CPU ns", details.cpu_usage_nsec);
                ImGui::EndTable();
            }
            ImGui::TextWrapped("Fragment: %s", details.fragment_path.c_str());
            ImGui::TextWrapped("Invocation: %s", details.invocation_id.c_str());
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Files"))
        {
            ImGui::SeparatorText("Unit files");
            ImGui::TextWrapped("Fragment: %s", details.fragment_path.empty() ? "-" : details.fragment_path.c_str());
            if (!details.fragment_path.empty())
            {
                ImGui::SameLine();
                if (ImGui::Button("Copy Fragment Path"))
                {
                    ImGui::SetClipboardText(details.fragment_path.c_str());
                }
            }
            ImGui::TextWrapped("Source: %s", details.source_path.empty() ? "-" : details.source_path.c_str());
            if (!details.source_path.empty())
            {
                ImGui::SameLine();
                if (ImGui::Button("Copy Source Path"))
                {
                    ImGui::SetClipboardText(details.source_path.c_str());
                }
            }
            ImGui::SeparatorText("Drop-ins");
            if (details.drop_in_paths.empty())
            {
                ImGui::TextDisabled("-");
            }
            else
            {
                for (auto const& path : linux_helpers::split_ws(details.drop_in_paths))
                {
                    ImGui::BulletText("%s", path.c_str());
                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
                    {
                        ImGui::SetClipboardText(path.c_str());
                    }
                }
                if (ImGui::Button("Copy Drop-ins"))
                {
                    ImGui::SetClipboardText(details.drop_in_paths.c_str());
                }
            }
            ImGui::EndTabItem();
        }

        auto draw_words = [](char const* label, std::vector<std::string> const& items) {
            ImGui::SeparatorText(label);
            if (items.empty())
            {
                ImGui::TextDisabled("-");
                return;
            }
            for (auto const& item : items)
            {
                ImGui::TextWrapped("%s", item.c_str());
            }
        };

        if (ImGui::BeginTabItem("Dependencies"))
        {
            draw_words("Wants", details.wants);
            draw_words("Requires", details.requires_units);
            draw_words("After", details.after);
            draw_words("Before", details.before);
            ImGui::EndTabItem();
        }

        auto draw_lines = [](char const* table_id, std::vector<std::string> const& lines) {
            if (ImGui::BeginTable(table_id,
                                  1,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY,
                                  ImVec2(0.0F, 0.0F)))
            {
                ImGui::TableSetupColumn("Line");
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(lines.size()));
                while (clipper.Step())
                {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::TextWrapped("%s", lines[static_cast<std::size_t>(i)].c_str());
                    }
                }
                ImGui::EndTable();
            }
        };

        if (ImGui::BeginTabItem("Status"))
        {
            draw_lines("service-status-lines", details.status_lines);
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Unit File"))
        {
            if (ImGui::Button("Copy Unit File"))
            {
                std::ostringstream out;
                for (auto const& line : details.unit_file_lines)
                {
                    out << line << "\n";
                }
                auto const text = out.str();
                ImGui::SetClipboardText(text.c_str());
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%zu lines", details.unit_file_lines.size());
            if (ImGui::BeginChild("service-unit-file-scroll",
                                  ImVec2(0.0F, 0.0F),
                                  ImGuiChildFlags_Borders,
                                  ImGuiWindowFlags_HorizontalScrollbar))
            {
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(details.unit_file_lines.size()));
                while (clipper.Step())
                {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        ImGui::TextUnformatted(details.unit_file_lines[static_cast<std::size_t>(i)].c_str());
                    }
                }
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Logs"))
        {
            draw_lines("service-journal-lines", details.journal_lines);
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }
    ui::end_panel();
}

void GuiState::draw_services()
{
    if (selected_service_ &&
        std::none_of(snapshot_.services.begin(), snapshot_.services.end(), [this](ServiceUnit const& unit) {
            return unit.name == *selected_service_ && unit.scope == selected_service_scope_;
        }))
    {
        selected_service_.reset();
        selected_service_scope_ = "system";
    }

    ImGui::SetNextItemWidth(320.0F);
    ImGui::InputTextWithHint("##service-filter", "Filter systemd units", &service_filter_);
    ImGui::SameLine();
    if (ImGui::Button("Clear"))
    {
        service_filter_.clear();
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("All", service_scope_filter_ == ServiceScopeFilter::all))
    {
        service_scope_filter_ = ServiceScopeFilter::all;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("System", service_scope_filter_ == ServiceScopeFilter::system))
    {
        service_scope_filter_ = ServiceScopeFilter::system;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("User", service_scope_filter_ == ServiceScopeFilter::user))
    {
        service_scope_filter_ = ServiceScopeFilter::user;
    }

    std::vector<ServiceUnit const*> visible_units;
    visible_units.reserve(snapshot_.services.size());
    for (auto const& unit : snapshot_.services)
    {
        if ((service_scope_filter_ == ServiceScopeFilter::system && unit.scope != "system") ||
            (service_scope_filter_ == ServiceScopeFilter::user && unit.scope != "user"))
        {
            continue;
        }
        if (!service_filter_.empty() && !contains_case_insensitive(unit.name, service_filter_) &&
            !contains_case_insensitive(unit.scope, service_filter_) &&
            !contains_case_insensitive(unit.description, service_filter_) &&
            !contains_case_insensitive(unit.kind, service_filter_) &&
            !contains_case_insensitive(unit.active_state, service_filter_) &&
            !contains_case_insensitive(unit.sub_state, service_filter_))
        {
            continue;
        }
        visible_units.push_back(&unit);
    }

    auto const service_status = service_action_worker_.status();
    bool const can_act = selected_service_.has_value() && !service_status.running;
    ImGui::BeginDisabled(!can_act);
    if (ImGui::Button("Start"))
    {
        request_service_action(ServiceAction::start);
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop"))
    {
        request_service_action(ServiceAction::stop);
    }
    ImGui::SameLine();
    if (ImGui::Button("Restart"))
    {
        request_service_action(ServiceAction::restart);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload"))
    {
        request_service_action(ServiceAction::reload);
    }
    ImGui::SameLine();
    if (ImGui::Button("Enable"))
    {
        request_service_action(ServiceAction::enable);
    }
    ImGui::SameLine();
    if (ImGui::Button("Disable"))
    {
        request_service_action(ServiceAction::disable);
    }
    ImGui::SameLine();
    if (ImGui::Button("Mask"))
    {
        request_service_action(ServiceAction::mask);
    }
    ImGui::SameLine();
    if (ImGui::Button("Unmask"))
    {
        request_service_action(ServiceAction::unmask);
    }
    ImGui::SameLine();
    if (ImGui::Button("Preset"))
    {
        request_service_action(ServiceAction::preset);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (selected_service_)
    {
        ImGui::TextDisabled("Selected: %s", service_unit_label(selected_service_scope_, *selected_service_).c_str());
    }
    else
    {
        ImGui::TextDisabled("Select a unit to control it");
    }
    ImGui::TextDisabled("Showing %zu of %zu units", visible_units.size(), snapshot_.services.size());

    float const width = ImGui::GetContentRegionAvail().x;
    float const height = ImGui::GetContentRegionAvail().y;
    bool const side_by_side = width >= 1180.0F && height >= 420.0F;
    if (side_by_side)
    {
        if (ImGui::BeginTable("services-workspace", 2, ImGuiTableFlags_SizingStretchProp, ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Units", ImGuiTableColumnFlags_WidthStretch, 0.62F);
            ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.38F);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            draw_service_list(visible_units, ImVec2(0.0F, 0.0F));
            ImGui::TableSetColumnIndex(1);
            draw_selected_service_panel(ImVec2(0.0F, 0.0F));
            ImGui::EndTable();
        }
    }
    else
    {
        float const panel_height = std::clamp(height * 0.42F, 220.0F, 380.0F);
        float const list_height = std::max(220.0F, height - panel_height - ImGui::GetStyle().ItemSpacing.y);
        draw_service_list(visible_units, ImVec2(0.0F, list_height));
        draw_selected_service_panel(ImVec2(0.0F, panel_height));
    }
}

void GuiState::draw_startup_list(std::vector<StartupEntry const*>& visible_entries, ImVec2 size)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Reorderable;
    if (ImGui::BeginTable("startup-table", 6, flags, size))
    {
        ImGui::TableSetupColumn("Enabled", ImGuiTableColumnFlags_WidthFixed, 90.0F);
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 110.0F);
        ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthFixed, 150.0F);
        ImGui::TableSetupColumn("Flags", ImGuiTableColumnFlags_WidthFixed, 140.0F);
        ImGui::TableSetupColumn("Command", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        if (ImGuiTableSortSpecs* sort_specs = ImGui::TableGetSortSpecs())
        {
            if (sort_specs->SpecsCount > 0)
            {
                std::stable_sort(visible_entries.begin(),
                                 visible_entries.end(),
                                 [sort_specs](StartupEntry const* lhs, StartupEntry const* rhs) {
                                     return compare_startup_rows(lhs, rhs, sort_specs) < 0;
                                 });
            }
        }

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(visible_entries.size()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                auto const& entry = *visible_entries[static_cast<std::size_t>(i)];
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                bool const selected = selected_startup_key_ == startup_entry_key(entry);
                ImGui::PushID(startup_entry_key(entry).c_str());
                if (ImGui::Selectable(entry.enabled ? "yes" : "no", selected, ImGuiSelectableFlags_SpanAllColumns))
                {
                    selected_startup_key_ = startup_entry_key(entry);
                }
                ImGui::PopID();
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(entry.name.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(entry.kind.c_str());
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(entry.source.c_str());
                ImGui::TableSetColumnIndex(4);
                auto const flags_text = startup_flags_text(entry);
                ImGui::TextUnformatted(flags_text.c_str());
                ImGui::TableSetColumnIndex(5);
                ImGui::TextUnformatted(entry.command.c_str());
                if (ImGui::IsItemHovered() && !entry.command.empty())
                {
                    ImGui::SetTooltip("%s", entry.command.c_str());
                }
            }
        }
        ImGui::EndTable();
    }
}

void GuiState::draw_startup_groups(std::vector<StartupEntry const*> const& visible_entries, ImVec2 size)
{
    struct Group
    {
        std::string source;
        std::string kind;
        std::vector<StartupEntry const*> entries;
    };

    std::vector<Group> groups;
    for (auto const* entry : visible_entries)
    {
        auto it = std::find_if(groups.begin(), groups.end(), [&](Group const& group) {
            return group.source == entry->source && group.kind == entry->kind;
        });
        if (it == groups.end())
        {
            groups.push_back(Group{entry->source, entry->kind, {}});
            it = std::prev(groups.end());
        }
        it->entries.push_back(entry);
    }

    std::stable_sort(groups.begin(), groups.end(), [](Group const& lhs, Group const& rhs) {
        if (lhs.source != rhs.source)
        {
            return lhs.source < rhs.source;
        }
        return lhs.kind < rhs.kind;
    });
    for (auto& group : groups)
    {
        std::stable_sort(group.entries.begin(),
                         group.entries.end(),
                         [](StartupEntry const* lhs, StartupEntry const* rhs) { return lhs->name < rhs->name; });
    }

    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY;
    if (!ImGui::BeginTable("startup-groups-table", 5, flags, size))
    {
        return;
    }
    ImGui::TableSetupColumn("Entry", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Enabled", ImGuiTableColumnFlags_WidthFixed, 90.0F);
    ImGui::TableSetupColumn("Flags", ImGuiTableColumnFlags_WidthFixed, 140.0F);
    ImGui::TableSetupColumn("Path", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Command", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    for (auto const& group : groups)
    {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::PushID((group.source + group.kind).c_str());
        auto const label = group.source + " / " + group.kind + " (" + std::to_string(group.entries.size()) + ")";
        bool const open = ImGui::TreeNodeEx("##startup-group",
                                            ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAllColumns |
                                                    ImGuiTreeNodeFlags_OpenOnArrow,
                                            "%s",
                                            label.c_str());
        ImGui::PopID();
        if (!open)
        {
            continue;
        }

        for (auto const* entry : group.entries)
        {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(entry);
            bool const selected = selected_startup_key_ == startup_entry_key(*entry);
            if (ImGui::Selectable(entry->name.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
            {
                selected_startup_key_ = startup_entry_key(*entry);
            }
            ImGui::PopID();
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(entry->enabled ? "yes" : "no");
            ImGui::TableSetColumnIndex(2);
            auto const flags_text = startup_flags_text(*entry);
            ImGui::TextUnformatted(flags_text.c_str());
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(entry->path.c_str());
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(entry->command.c_str());
        }
        ImGui::TreePop();
    }
    ImGui::EndTable();
}

void GuiState::draw_selected_startup_panel(ImVec2 size)
{
    if (!ui::begin_panel("selected-startup-panel", size))
    {
        ui::end_panel();
        return;
    }

    ImGui::SeparatorText("Selected startup entry");
    auto const* entry = selected_startup_entry();
    if (entry == nullptr)
    {
        ImGui::TextDisabled("Select a startup entry to inspect its source and command.");
        ui::end_panel();
        return;
    }

    ImGui::Text("%s", entry->name.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%s / %s", entry->source.c_str(), entry->kind.c_str());

    if (ImGui::Button("Copy Command"))
    {
        ImGui::SetClipboardText(entry->command.c_str());
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(entry->path.empty());
    if (ImGui::Button("Copy Path"))
    {
        ImGui::SetClipboardText(entry->path.c_str());
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(entry->kind != "desktop" || startup_action_worker_.status().running);
    if (entry->enabled)
    {
        if (ImGui::Button("Disable"))
        {
            startup_action_worker_.request(StartupActionRequest{StartupAction::disable_desktop, entry->path, ""});
        }
    }
    else
    {
        if (ImGui::Button("Enable"))
        {
            startup_action_worker_.request(StartupActionRequest{StartupAction::enable_desktop, entry->path, ""});
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(entry->kind != "desktop" || startup_action_worker_.status().running);
    if (ImGui::Button("Edit File"))
    {
        open_startup_edit_modal();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(entry->kind != "systemd-unit");
    if (ImGui::Button("Inspect Unit"))
    {
        selected_service_ = entry->name;
        selected_service_scope_ = startup_systemd_scope(*entry);
        service_details_worker_.request(entry->name, selected_service_scope_);
    }
    ImGui::EndDisabled();

    if (ImGui::BeginTable("startup-summary", 2, ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableNextColumn();
        text_metric("Enabled", entry->enabled ? "yes" : "no");
        ImGui::TableNextColumn();
        text_metric("Kind", entry->kind);
        ImGui::TableNextColumn();
        text_metric("Hidden", entry->hidden ? "yes" : "no");
        ImGui::TableNextColumn();
        text_metric("Duplicate", entry->duplicate ? "yes" : "no");
        ImGui::TableNextColumn();
        text_metric("Source", entry->source);
        ImGui::TableNextColumn();
        text_metric("Path", entry->path.empty() ? "-" : entry->path);
        ImGui::EndTable();
    }

    ImGui::TextWrapped("Command: %s", entry->command.c_str());
    if (!entry->icon.empty())
    {
        ImGui::TextWrapped("Icon: %s", entry->icon.c_str());
    }
    if (entry->duplicate)
    {
        ImGui::SeparatorText("Duplicates");
        for (auto const& path : entry->duplicate_paths)
        {
            ImGui::BulletText("%s", path.c_str());
        }
    }

    if (entry->kind == "systemd-unit")
    {
        ImGui::SeparatorText("Systemd");
        ImGui::TextDisabled("Use Inspect Unit to load this unit in the Services detail panel.");
        ImGui::BeginDisabled(service_action_worker_.status().running);
        if (ImGui::Button("Disable Unit"))
        {
            selected_service_ = entry->name;
            selected_service_scope_ = startup_systemd_scope(*entry);
            request_service_action(ServiceAction::disable);
        }
        ImGui::EndDisabled();
    }
    else if (entry->kind == "desktop")
    {
        ImGui::SeparatorText("Desktop autostart");
        ImGui::TextDisabled("Enable/Disable toggles Hidden=true in the desktop file.");
    }
    else if (entry->kind == "cron")
    {
        ImGui::SeparatorText("Cron");
        ImGui::TextDisabled("Cron @reboot entries are currently inspect-only.");
    }

    ui::end_panel();
}

void GuiState::draw_startup()
{
    if (!selected_startup_key_.empty() && selected_startup_entry() == nullptr)
    {
        selected_startup_key_.clear();
    }

    ImGui::SetNextItemWidth(320.0F);
    ImGui::InputTextWithHint("##startup-filter", "Filter startup entries", &startup_filter_);
    ImGui::SameLine();
    if (ImGui::Button("Clear"))
    {
        startup_filter_.clear();
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Table", startup_view_mode_ == StartupViewMode::table))
    {
        startup_view_mode_ = StartupViewMode::table;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("By Source", startup_view_mode_ == StartupViewMode::source))
    {
        startup_view_mode_ = StartupViewMode::source;
    }

    std::vector<StartupEntry const*> visible_entries;
    visible_entries.reserve(snapshot_.startup_entries.size());
    for (auto const& entry : snapshot_.startup_entries)
    {
        auto const flags_text = startup_flags_text(entry);
        if (!startup_filter_.empty() && !contains_case_insensitive(entry.name, startup_filter_) &&
            !contains_case_insensitive(entry.command, startup_filter_) &&
            !contains_case_insensitive(entry.source, startup_filter_) &&
            !contains_case_insensitive(entry.kind, startup_filter_) &&
            !contains_case_insensitive(flags_text, startup_filter_) &&
            !contains_case_insensitive(entry.path, startup_filter_))
        {
            continue;
        }
        visible_entries.push_back(&entry);
    }

    std::size_t desktop_count = 0;
    std::size_t systemd_count = 0;
    std::size_t cron_count = 0;
    std::size_t hidden_count = 0;
    std::size_t duplicate_count = 0;
    for (auto const& entry : snapshot_.startup_entries)
    {
        if (entry.kind == "desktop")
        {
            ++desktop_count;
        }
        else if (entry.kind == "systemd-unit")
        {
            ++systemd_count;
        }
        else if (entry.kind == "cron")
        {
            ++cron_count;
        }
        if (entry.hidden)
        {
            ++hidden_count;
        }
        if (entry.duplicate)
        {
            ++duplicate_count;
        }
    }
    ImGui::TextDisabled("Showing %zu of %zu startup entries | desktop %zu | "
                        "systemd %zu | cron %zu | hidden %zu | duplicate %zu",
                        visible_entries.size(),
                        snapshot_.startup_entries.size(),
                        desktop_count,
                        systemd_count,
                        cron_count,
                        hidden_count,
                        duplicate_count);

    float const width = ImGui::GetContentRegionAvail().x;
    float const height = ImGui::GetContentRegionAvail().y;
    bool const side_by_side = width >= 1180.0F && height >= 420.0F;
    if (side_by_side)
    {
        if (ImGui::BeginTable("startup-workspace", 2, ImGuiTableFlags_SizingStretchProp, ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Entries", ImGuiTableColumnFlags_WidthStretch, 0.64F);
            ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.36F);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            if (startup_view_mode_ == StartupViewMode::table)
            {
                draw_startup_list(visible_entries, ImVec2(0.0F, 0.0F));
            }
            else
            {
                draw_startup_groups(visible_entries, ImVec2(0.0F, 0.0F));
            }
            ImGui::TableSetColumnIndex(1);
            draw_selected_startup_panel(ImVec2(0.0F, 0.0F));
            ImGui::EndTable();
        }
    }
    else
    {
        float const panel_height = std::clamp(height * 0.38F, 190.0F, 340.0F);
        float const list_height = std::max(220.0F, height - panel_height - ImGui::GetStyle().ItemSpacing.y);
        if (startup_view_mode_ == StartupViewMode::table)
        {
            draw_startup_list(visible_entries, ImVec2(0.0F, list_height));
        }
        else
        {
            draw_startup_groups(visible_entries, ImVec2(0.0F, list_height));
        }
        draw_selected_startup_panel(ImVec2(0.0F, panel_height));
    }
}

std::string GuiState::connection_endpoint_text(SocketInfo const& socket, bool local) const
{
    auto const address = endpoint_address(socket, local);
    auto const port = endpoint_port(socket, local);
    if (resolve_hostnames_)
    {
        if (auto const host = hostname_resolver_.host_for(address))
        {
            return *host + ":" + std::to_string(port);
        }
    }
    return format_endpoint(socket, local);
}

void GuiState::request_hostname_resolution(std::vector<SocketInfo const*> const& visible_sockets)
{
    if (!resolve_hostnames_)
    {
        return;
    }
    std::vector<std::string> addresses;
    addresses.reserve(visible_sockets.size() * 2);
    for (auto const* socket : visible_sockets)
    {
        if (!is_wildcard_address(socket->local_address))
        {
            addresses.push_back(socket->local_address);
        }
        if (!is_wildcard_address(socket->remote_address))
        {
            addresses.push_back(socket->remote_address);
        }
    }
    std::sort(addresses.begin(), addresses.end());
    addresses.erase(std::unique(addresses.begin(), addresses.end()), addresses.end());
    hostname_resolver_.request(addresses);
}

void GuiState::draw_connection_list(std::vector<SocketInfo const*>& visible_sockets, ImVec2 size)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Sortable |
                                      ImGuiTableFlags_Reorderable;
    if (ImGui::BeginTable("connections-table", 9, flags, size))
    {
        ImGui::TableSetupColumn("Proto", ImGuiTableColumnFlags_WidthFixed, 80.0F);
        ImGui::TableSetupColumn("Local", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Remote", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 130.0F);
        ImGui::TableSetupColumn("PID", ImGuiTableColumnFlags_WidthFixed, 80.0F);
        ImGui::TableSetupColumn("Process", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("RX/s", ImGuiTableColumnFlags_WidthFixed, 100.0F);
        ImGui::TableSetupColumn("TX/s", ImGuiTableColumnFlags_WidthFixed, 100.0F);
        ImGui::TableSetupColumn("Inode", ImGuiTableColumnFlags_WidthFixed, 110.0F);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        if (ImGuiTableSortSpecs* sort_specs = ImGui::TableGetSortSpecs())
        {
            if (sort_specs->SpecsCount > 0)
            {
                std::stable_sort(visible_sockets.begin(),
                                 visible_sockets.end(),
                                 [sort_specs](SocketInfo const* lhs, SocketInfo const* rhs) {
                                     return compare_socket_rows(lhs, rhs, sort_specs) < 0;
                                 });
            }
        }

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(visible_sockets.size()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                auto const& socket = *visible_sockets[static_cast<std::size_t>(i)];
                auto const local = connection_endpoint_text(socket, true);
                auto const remote = connection_endpoint_text(socket, false);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::PushID(&socket);
                bool const selected = selected_connection_inode_ == socket.inode;
                if (ImGui::Selectable(socket.protocol.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
                {
                    selected_connection_inode_ = socket.inode;
                }
                ImGui::PopID();
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(local.c_str());
                if (resolve_hostnames_ && ImGui::IsItemHovered() && local != format_endpoint(socket, true))
                {
                    ImGui::SetTooltip("%s", format_endpoint(socket, true).c_str());
                }
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(remote.c_str());
                if (resolve_hostnames_ && ImGui::IsItemHovered() && remote != format_endpoint(socket, false))
                {
                    ImGui::SetTooltip("%s", format_endpoint(socket, false).c_str());
                }
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(socket.state.c_str());
                ImGui::TableSetColumnIndex(4);
                if (socket.pid)
                {
                    ImGui::Text("%d", *socket.pid);
                }
                else
                {
                    ImGui::TextDisabled("-");
                }
                ImGui::TableSetColumnIndex(5);
                ImGui::TextUnformatted(socket.process_name.c_str());
                ImGui::TableSetColumnIndex(6);
                ImGui::TextUnformatted(format_rate_bytes(socket.rx_bytes_per_sec).c_str());
                ImGui::TableSetColumnIndex(7);
                ImGui::TextUnformatted(format_rate_bytes(socket.tx_bytes_per_sec).c_str());
                ImGui::TableSetColumnIndex(8);
                ImGui::Text("%lu", static_cast<unsigned long>(socket.inode));
            }
        }
        ImGui::EndTable();
    }
}

void GuiState::draw_connection_groups(std::vector<SocketInfo const*> const& visible_sockets, ImVec2 size)
{
    struct Group
    {
        Pid pid = 0;
        std::string process;
        std::vector<SocketInfo const*> sockets;
    };

    std::vector<Group> groups;
    for (auto const* socket : visible_sockets)
    {
        Pid const pid = socket->pid.value_or(0);
        std::string const process = socket->process_name.empty() ? "(unknown)" : socket->process_name;
        auto it = std::find_if(groups.begin(), groups.end(), [&](Group const& group) {
            return group.pid == pid && group.process == process;
        });
        if (it == groups.end())
        {
            groups.push_back(Group{pid, process, {}});
            it = std::prev(groups.end());
        }
        it->sockets.push_back(socket);
    }

    std::stable_sort(groups.begin(), groups.end(), [](Group const& lhs, Group const& rhs) {
        if (lhs.process != rhs.process)
        {
            return lhs.process < rhs.process;
        }
        return lhs.pid < rhs.pid;
    });
    for (auto& group : groups)
    {
        std::stable_sort(group.sockets.begin(), group.sockets.end(), [](SocketInfo const* lhs, SocketInfo const* rhs) {
            if (lhs->protocol != rhs->protocol)
            {
                return lhs->protocol < rhs->protocol;
            }
            if (lhs->local_port != rhs->local_port)
            {
                return lhs->local_port < rhs->local_port;
            }
            return lhs->inode < rhs->inode;
        });
    }

    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY;
    if (!ImGui::BeginTable("connection-groups-table", 8, flags, size))
    {
        return;
    }
    ImGui::TableSetupColumn("Process", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("PID", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Proto", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Local", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Remote", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 130.0F);
    ImGui::TableSetupColumn("RX/s", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("TX/s", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    for (auto const& group : groups)
    {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::PushID(group.pid);
        auto const label = group.process + " (" + std::to_string(group.sockets.size()) + ")";
        bool const open = ImGui::TreeNodeEx("##connection-group",
                                            ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAllColumns |
                                                    ImGuiTreeNodeFlags_OpenOnArrow,
                                            "%s",
                                            label.c_str());
        ImGui::PopID();
        ImGui::TableSetColumnIndex(1);
        if (group.pid > 0)
        {
            ImGui::Text("%d", group.pid);
        }
        else
        {
            ImGui::TextDisabled("-");
        }
        uint64_t group_rx = 0;
        uint64_t group_tx = 0;
        for (auto const* socket : group.sockets)
        {
            group_rx = std::max(group_rx, socket->rx_bytes_per_sec);
            group_tx = std::max(group_tx, socket->tx_bytes_per_sec);
        }
        ImGui::TableSetColumnIndex(6);
        ImGui::TextUnformatted(format_rate_bytes(group_rx).c_str());
        ImGui::TableSetColumnIndex(7);
        ImGui::TextUnformatted(format_rate_bytes(group_tx).c_str());

        if (!open)
        {
            continue;
        }

        for (auto const* socket : group.sockets)
        {
            auto const local = connection_endpoint_text(*socket, true);
            auto const remote = connection_endpoint_text(*socket, false);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(socket);
            bool const selected = selected_connection_inode_ == socket->inode;
            auto const item_label = "inode " + std::to_string(socket->inode);
            if (ImGui::Selectable(item_label.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
            {
                selected_connection_inode_ = socket->inode;
            }
            ImGui::PopID();
            ImGui::TableSetColumnIndex(1);
            if (socket->pid)
            {
                ImGui::Text("%d", *socket->pid);
            }
            else
            {
                ImGui::TextDisabled("-");
            }
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(socket->protocol.c_str());
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(local.c_str());
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(remote.c_str());
            ImGui::TableSetColumnIndex(5);
            ImGui::TextUnformatted(socket->state.c_str());
            ImGui::TableSetColumnIndex(6);
            ImGui::TextUnformatted(format_rate_bytes(socket->rx_bytes_per_sec).c_str());
            ImGui::TableSetColumnIndex(7);
            ImGui::TextUnformatted(format_rate_bytes(socket->tx_bytes_per_sec).c_str());
        }
        ImGui::TreePop();
    }
    ImGui::EndTable();
}

void GuiState::draw_listening_ports(std::vector<SocketInfo const*> const& visible_sockets, ImVec2 size)
{
    std::vector<SocketInfo const*> listening;
    listening.reserve(visible_sockets.size());
    for (auto const* socket : visible_sockets)
    {
        if (socket->state == "LISTEN" || socket->state == "LISTENING")
        {
            listening.push_back(socket);
        }
    }
    std::stable_sort(listening.begin(), listening.end(), [](SocketInfo const* lhs, SocketInfo const* rhs) {
        if (lhs->local_port != rhs->local_port)
        {
            return lhs->local_port < rhs->local_port;
        }
        if (lhs->protocol != rhs->protocol)
        {
            return lhs->protocol < rhs->protocol;
        }
        return lhs->inode < rhs->inode;
    });

    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Reorderable;
    if (!ImGui::BeginTable("listening-ports-table", 9, flags, size))
    {
        return;
    }
    ImGui::TableSetupColumn("Port", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Proto", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Address", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("PID", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Process", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("RX/s", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("TX/s", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("UID", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Inode", ImGuiTableColumnFlags_WidthFixed, 110.0F);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(listening.size()));
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
        {
            auto const& socket = *listening[static_cast<std::size_t>(i)];
            auto const address = connection_endpoint_text(socket, true);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(&socket);
            bool const selected = selected_connection_inode_ == socket.inode;
            if (ImGui::Selectable(
                        std::to_string(socket.local_port).c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
            {
                selected_connection_inode_ = socket.inode;
            }
            ImGui::PopID();
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(socket.protocol.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(address.c_str());
            if (resolve_hostnames_ && ImGui::IsItemHovered() && address != format_endpoint(socket, true))
            {
                ImGui::SetTooltip("%s", format_endpoint(socket, true).c_str());
            }
            ImGui::TableSetColumnIndex(3);
            if (socket.pid)
            {
                ImGui::Text("%d", *socket.pid);
            }
            else
            {
                ImGui::TextDisabled("-");
            }
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(socket.process_name.c_str());
            ImGui::TableSetColumnIndex(5);
            ImGui::TextUnformatted(format_rate_bytes(socket.rx_bytes_per_sec).c_str());
            ImGui::TableSetColumnIndex(6);
            ImGui::TextUnformatted(format_rate_bytes(socket.tx_bytes_per_sec).c_str());
            ImGui::TableSetColumnIndex(7);
            ImGui::Text("%u", socket.uid);
            ImGui::TableSetColumnIndex(8);
            ImGui::Text("%lu", static_cast<unsigned long>(socket.inode));
        }
    }
    ImGui::EndTable();
}

void GuiState::draw_selected_connection_panel(ImVec2 size)
{
    if (!ui::begin_panel("selected-connection-panel", size))
    {
        ui::end_panel();
        return;
    }

    ImGui::SeparatorText("Selected connection");
    auto const* socket = selected_connection();
    if (socket == nullptr)
    {
        ImGui::TextDisabled("Select a socket to inspect ownership and endpoints.");
        ui::end_panel();
        return;
    }

    auto const local = connection_endpoint_text(*socket, true);
    auto const remote = connection_endpoint_text(*socket, false);
    auto const local_numeric = format_endpoint(*socket, true);
    auto const remote_numeric = format_endpoint(*socket, false);
    ImGui::Text("%s", socket->protocol.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("inode %lu", static_cast<unsigned long>(socket->inode));

    if (ImGui::Button("Copy Local"))
    {
        ImGui::SetClipboardText(local_numeric.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy Remote"))
    {
        ImGui::SetClipboardText(remote_numeric.c_str());
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!socket->pid);
    if (ImGui::Button("Copy PID") && socket->pid)
    {
        auto const pid = std::to_string(*socket->pid);
        ImGui::SetClipboardText(pid.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Open Process") && socket->pid)
    {
        open_process_properties(*socket->pid);
    }
    ImGui::SameLine();
    if (ui::button("Terminate", ui::Tone::warning) && socket->pid)
    {
        selected_pid_ = *socket->pid;
        request_action(ProcessAction::terminate);
    }
    ImGui::SameLine();
    if (ui::button("Kill", ui::Tone::danger) && socket->pid)
    {
        selected_pid_ = *socket->pid;
        request_action(ProcessAction::kill);
    }
    ImGui::EndDisabled();

    if (ImGui::BeginTable("selected-connection-summary", 2, ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableNextColumn();
        text_metric("Local", local);
        ImGui::TableNextColumn();
        text_metric("Remote", remote);
        ImGui::TableNextColumn();
        text_metric("State", socket->state);
        ImGui::TableNextColumn();
        text_metric("UID", std::to_string(socket->uid));
        ImGui::TableNextColumn();
        text_metric("PID", socket->pid ? std::to_string(*socket->pid) : "-");
        ImGui::TableNextColumn();
        text_metric("Process", socket->process_name.empty() ? "-" : socket->process_name);
        ImGui::TableNextColumn();
        text_metric("RX/s", format_rate_bytes(socket->rx_bytes_per_sec));
        ImGui::TableNextColumn();
        text_metric("TX/s", format_rate_bytes(socket->tx_bytes_per_sec));
        if (resolve_hostnames_)
        {
            ImGui::TableNextColumn();
            text_metric("Local numeric", local_numeric);
            ImGui::TableNextColumn();
            text_metric("Remote numeric", remote_numeric);
        }
        ImGui::EndTable();
    }

    if (socket->pid)
    {
        ProcessRow const* owner = nullptr;
        for (auto const& row : snapshot_.processes)
        {
            if (row.info.pid == *socket->pid)
            {
                owner = &row;
                break;
            }
        }
        if (owner != nullptr)
        {
            ImGui::SeparatorText("Owner process");
            if (ImGui::Button("Select Process"))
            {
                selected_pid_ = owner->info.pid;
            }
            ImGui::Text("PID %d | user %s | state %s",
                        owner->info.pid,
                        owner->info.user.c_str(),
                        owner->info.state.c_str());
            ImGui::Text(
                    "CPU %.1f%% | RSS %s", owner->metrics.cpu_percent, format_bytes(owner->metrics.rss_bytes).c_str());
            ImGui::Text("Net RX %s | Net TX %s",
                        format_rate_bytes(owner->metrics.rx_bytes_per_sec).c_str(),
                        format_rate_bytes(owner->metrics.tx_bytes_per_sec).c_str());
            ImGui::TextWrapped("Command: %s", owner->info.command.c_str());
        }
    }

    ui::end_panel();
}

void GuiState::draw_connections()
{
    if (selected_connection_inode_ != 0 && selected_connection() == nullptr)
    {
        selected_connection_inode_ = 0;
    }

    ImGui::SetNextItemWidth(320.0F);
    ImGui::InputTextWithHint("##connection-filter", "Filter connections", &connection_filter_);
    ImGui::SameLine();
    if (ImGui::Button("Clear"))
    {
        connection_filter_.clear();
        connection_port_filter_.clear();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(180.0F);
    ImGui::InputTextWithHint("##connection-port-filter", "Port/range", &connection_port_filter_);
    ImGui::SameLine();
    ImGui::Checkbox("Resolve names", &resolve_hostnames_);

    if (ImGui::RadioButton("Table", connection_view_mode_ == ConnectionViewMode::table))
    {
        connection_view_mode_ = ConnectionViewMode::table;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("By Process", connection_view_mode_ == ConnectionViewMode::process))
    {
        connection_view_mode_ = ConnectionViewMode::process;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Listening Ports", connection_view_mode_ == ConnectionViewMode::listening))
    {
        connection_view_mode_ = ConnectionViewMode::listening;
        connection_quick_filter_ = ConnectionQuickFilter::listening;
    }

    auto quick_radio = [this](char const* label, ConnectionQuickFilter filter) {
        if (ImGui::RadioButton(label, connection_quick_filter_ == filter))
        {
            connection_quick_filter_ = filter;
        }
    };
    quick_radio("All", ConnectionQuickFilter::all);
    ImGui::SameLine();
    quick_radio("Listening", ConnectionQuickFilter::listening);
    ImGui::SameLine();
    quick_radio("Established", ConnectionQuickFilter::established);
    ImGui::SameLine();
    quick_radio("TCP", ConnectionQuickFilter::tcp);
    ImGui::SameLine();
    quick_radio("UDP", ConnectionQuickFilter::udp);
    ImGui::SameLine();
    quick_radio("Owned", ConnectionQuickFilter::owned);

    auto matches_quick_filter = [this](SocketInfo const& socket) {
        switch (connection_quick_filter_)
        {
            case ConnectionQuickFilter::all:
                return true;
            case ConnectionQuickFilter::listening:
                return socket.state == "LISTEN" || socket.state == "LISTENING";
            case ConnectionQuickFilter::established:
                return socket.state == "ESTABLISHED";
            case ConnectionQuickFilter::tcp:
                return socket.protocol.find("tcp") != std::string::npos;
            case ConnectionQuickFilter::udp:
                return socket.protocol.find("udp") != std::string::npos;
            case ConnectionQuickFilter::owned:
                return socket.pid.has_value();
        }
        return true;
    };

    auto const port_filter = parse_port_filter(connection_port_filter_);
    std::vector<SocketInfo const*> visible_sockets;
    visible_sockets.reserve(snapshot_.connections.size());
    for (auto const& socket : snapshot_.connections)
    {
        if (matches_quick_filter(socket) && socket_matches_port_filter(socket, port_filter) &&
            socket_matches_filter(socket, connection_filter_))
        {
            visible_sockets.push_back(&socket);
        }
    }
    request_hostname_resolution(visible_sockets);

    std::size_t listening_count = 0;
    std::size_t established_count = 0;
    std::size_t owned_count = 0;
    std::size_t tcp_count = 0;
    std::size_t udp_count = 0;
    for (auto const& socket : snapshot_.connections)
    {
        if (socket.state == "LISTEN" || socket.state == "LISTENING")
        {
            ++listening_count;
        }
        if (socket.state == "ESTABLISHED")
        {
            ++established_count;
        }
        if (socket.pid)
        {
            ++owned_count;
        }
        if (socket.protocol.find("tcp") != std::string::npos)
        {
            ++tcp_count;
        }
        if (socket.protocol.find("udp") != std::string::npos)
        {
            ++udp_count;
        }
    }
    ImGui::TextDisabled("Showing %zu of %zu sockets | listening %zu | "
                        "established %zu | tcp %zu | udp %zu | owned %zu",
                        visible_sockets.size(),
                        snapshot_.connections.size(),
                        listening_count,
                        established_count,
                        tcp_count,
                        udp_count,
                        owned_count);
    if (!port_filter.valid)
    {
        ImGui::SameLine();
        ImGui::TextColored(ui::status_color(false), "invalid port filter");
    }

    float const width = ImGui::GetContentRegionAvail().x;
    float const height = ImGui::GetContentRegionAvail().y;
    bool const side_by_side = width >= 1180.0F && height >= 420.0F;
    if (side_by_side)
    {
        if (ImGui::BeginTable("connections-workspace", 2, ImGuiTableFlags_SizingStretchProp, ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Sockets", ImGuiTableColumnFlags_WidthStretch, 0.66F);
            ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.34F);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            if (connection_view_mode_ == ConnectionViewMode::table)
            {
                draw_connection_list(visible_sockets, ImVec2(0.0F, 0.0F));
            }
            else if (connection_view_mode_ == ConnectionViewMode::process)
            {
                draw_connection_groups(visible_sockets, ImVec2(0.0F, 0.0F));
            }
            else
            {
                draw_listening_ports(visible_sockets, ImVec2(0.0F, 0.0F));
            }
            ImGui::TableSetColumnIndex(1);
            draw_selected_connection_panel(ImVec2(0.0F, 0.0F));
            ImGui::EndTable();
        }
    }
    else
    {
        float const panel_height = std::clamp(height * 0.36F, 190.0F, 320.0F);
        float const list_height = std::max(220.0F, height - panel_height - ImGui::GetStyle().ItemSpacing.y);
        if (connection_view_mode_ == ConnectionViewMode::table)
        {
            draw_connection_list(visible_sockets, ImVec2(0.0F, list_height));
        }
        else if (connection_view_mode_ == ConnectionViewMode::process)
        {
            draw_connection_groups(visible_sockets, ImVec2(0.0F, list_height));
        }
        else
        {
            draw_listening_ports(visible_sockets, ImVec2(0.0F, list_height));
        }
        draw_selected_connection_panel(ImVec2(0.0F, panel_height));
    }
}

void GuiState::draw_information()
{
    auto const& perf = snapshot_.performance;
    ImGui::SeparatorText("System");
    ImGui::Text("Distro: %s", perf.distro.c_str());
    ImGui::Text("Kernel: %s", perf.kernel_release.c_str());
    ImGui::Text("Uptime: %lld seconds", static_cast<long long>(perf.uptime.count()));
    ImGui::Text("CPU entries: %zu", perf.cpus.size());
    ImGui::Text("Disk entries: %zu", perf.disks.size());
    ImGui::Text("Network interfaces: %zu", perf.networks.size());
    ImGui::Text("eBPF: %s", snapshot_.bpf.status.c_str());
    if (!snapshot_.bpf.collectors.empty())
    {
        ImGui::SeparatorText("eBPF collectors");
        for (auto const& collector : snapshot_.bpf.collectors)
        {
            ImGui::BulletText("%s", collector.c_str());
        }
    }

    ImGui::SeparatorText("Network interfaces");
    for (auto const& net : perf.networks)
    {
        ImGui::Text("%s %s RX %s TX %s",
                    net.name.c_str(),
                    net.up ? "up" : "down",
                    format_bytes(net.rx_bytes).c_str(),
                    format_bytes(net.tx_bytes).c_str());
    }

    ImGui::SeparatorText("Disks");
    for (auto const& disk : perf.disks)
    {
        ImGui::Text("%s read sectors %lu write sectors %lu",
                    disk.name.c_str(),
                    static_cast<unsigned long>(disk.sectors_read),
                    static_cast<unsigned long>(disk.sectors_written));
    }
}

void GuiState::draw_events()
{
    if (ImGui::Button("Clear Events"))
    {
        event_log_.clear();
    }
    ImGui::SameLine();

    ImGui::SetNextItemWidth(std::min(360.0F, ImGui::GetContentRegionAvail().x));
    ImGui::InputTextWithHint("##events-filter", "Filter events", &event_filter_);
    ImGui::SameLine();
    ImGui::Checkbox("Errors only", &event_errors_only_);

    auto visible_events = [&] {
        std::vector<EventLogEntry const*> events;
        events.reserve(event_log_.size());
        for (auto const& event : event_log_)
        {
            if (event_matches_filter(event, event_filter_, event_errors_only_))
            {
                events.push_back(&event);
            }
        }
        return events;
    }();

    if (ImGui::Button("Copy Visible"))
    {
        auto const text = event_log_text_newest_first(visible_events);
        ImGui::SetClipboardText(text.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Export Visible"))
    {
        auto const path = event_export_path(config_store_);
        try
        {
            auto const parent = path.parent_path();
            if (!parent.empty())
            {
                std::filesystem::create_directories(parent);
            }
            std::ofstream out(path);
            out << event_log_text_newest_first(visible_events);
            if (!out)
            {
                throw std::runtime_error("could not write " + path.string());
            }
            add_event("events", "exported " + path.string(), true);
            visible_events = [&] {
                std::vector<EventLogEntry const*> events;
                events.reserve(event_log_.size());
                for (auto const& event : event_log_)
                {
                    if (event_matches_filter(event, event_filter_, event_errors_only_))
                    {
                        events.push_back(&event);
                    }
                }
                return events;
            }();
        }
        catch (std::exception const& error)
        {
            add_event("events", std::string("export failed: ") + error.what(), false);
            visible_events = [&] {
                std::vector<EventLogEntry const*> events;
                events.reserve(event_log_.size());
                for (auto const& event : event_log_)
                {
                    if (event_matches_filter(event, event_filter_, event_errors_only_))
                    {
                        events.push_back(&event);
                    }
                }
                return events;
            }();
        }
    }

    ImGui::TextDisabled("%zu visible / %zu events", visible_events.size(), event_log_.size());

    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY;
    if (ImGui::BeginTable("events-table", 4, flags, ImVec2(0.0F, 0.0F)))
    {
        ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthFixed, 160.0F);
        ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 100.0F);
        ImGui::TableSetupColumn("Result", ImGuiTableColumnFlags_WidthFixed, 80.0F);
        ImGui::TableSetupColumn("Message", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(visible_events.size()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                auto const event_index = visible_events.size() - 1U - static_cast<std::size_t>(i);
                auto const& event = *visible_events[event_index];
                auto const short_time = format_event_time(event.at, "%H:%M:%S");
                auto const full_time = format_event_time(event.at, "%F %T");

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(short_time.c_str());
                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip("%s", full_time.c_str());
                }
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(event.kind.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextColored(ui::status_color(event.ok), "%s", event.ok ? "ok" : "error");
                ImGui::TableSetColumnIndex(3);
                ImGui::TextWrapped("%s", event.message.c_str());
            }
        }
        ImGui::EndTable();
    }
}

void GuiState::draw_settings()
{
    ImGui::Checkbox("Auto refresh", &auto_refresh_);
    ImGui::SliderInt("Refresh interval", &refresh_ms_, 250, 5000);
    ImGui::SliderFloat("UI scale", &ui_scale_, 0.75F, 2.0F, "%.2f");
    ImGui::TextDisabled("Restart OIT to apply UI scale changes.");
    if (ImGui::Button("Save Preferences"))
    {
        save_config();
        show_ui_scale_restart_notice_ = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload Preferences"))
    {
        load_config();
    }
    if (show_ui_scale_restart_notice_)
    {
        ImGui::OpenPopup("UI scale restart required");
        show_ui_scale_restart_notice_ = false;
    }
    if (ImGui::BeginPopupModal("UI scale restart required", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted("Restart OIT to apply saved UI scale changes.");
        ImGui::Separator();
        if (ImGui::Button("OK", ImVec2(90.0F, 0.0F)))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::TextDisabled("Config: %s", config_store_.path().string().c_str());
    ImGui::TextDisabled("GUI backend: Dear ImGui + SDL3 + Vulkan");
    ImGui::TextDisabled("eBPF: %s", snapshot_.bpf.status.c_str());
    if (!snapshot_.bpf.collectors.empty())
    {
        ImGui::SeparatorText("eBPF collectors");
        for (auto const& collector : snapshot_.bpf.collectors)
        {
            ImGui::BulletText("%s", collector.c_str());
        }
    }
}

void GuiState::draw()
{
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);

    constexpr ImGuiWindowFlags root_flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                                            ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                            ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;

    ImGui::Begin("OIT##root", nullptr, root_flags);
    handle_shortcuts();
    draw_top_bar();

    if (!have_snapshot_)
    {
        ImGui::Separator();
        ImGui::TextDisabled("Collecting the first background snapshot.");
        ImGui::TextDisabled("The render thread is active while the sampler runs separately.");
        ImGui::SeparatorText("Settings");
        draw_settings();
        ImGui::End();
        return;
    }

    ImGui::Separator();
    if (ImGui::BeginTabBar("main-tabs", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll))
    {
        auto const tab_flags = [this](ActiveTab tab) {
            return apply_saved_active_tab_ && active_tab_ == tab ? ImGuiTabItemFlags_SetSelected
                                                                 : ImGuiTabItemFlags_None;
        };

        if (ImGui::BeginTabItem("Processes", nullptr, tab_flags(ActiveTab::processes)))
        {
            active_tab_ = ActiveTab::processes;
            draw_processes();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Performance", nullptr, tab_flags(ActiveTab::performance)))
        {
            active_tab_ = ActiveTab::performance;
            draw_performance();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Disks", nullptr, tab_flags(ActiveTab::disks)))
        {
            active_tab_ = ActiveTab::disks;
            draw_disks();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Services", nullptr, tab_flags(ActiveTab::services)))
        {
            active_tab_ = ActiveTab::services;
            draw_services();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Startup", nullptr, tab_flags(ActiveTab::startup)))
        {
            active_tab_ = ActiveTab::startup;
            draw_startup();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Connections", nullptr, tab_flags(ActiveTab::connections)))
        {
            active_tab_ = ActiveTab::connections;
            draw_connections();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Information", nullptr, tab_flags(ActiveTab::information)))
        {
            active_tab_ = ActiveTab::information;
            draw_information();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Events", nullptr, tab_flags(ActiveTab::events)))
        {
            active_tab_ = ActiveTab::events;
            draw_events();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Settings", nullptr, tab_flags(ActiveTab::settings)))
        {
            active_tab_ = ActiveTab::settings;
            draw_settings();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
        apply_saved_active_tab_ = false;
    }

    draw_action_modal();
    draw_priority_modal();
    draw_affinity_modal();
    draw_startup_edit_modal();
    draw_service_action_modal();
    draw_service_override_modal();
    draw_process_properties_modal();
    ImGui::End();
}

int GuiState::run()
{
    if (auto const elevated_exit = relaunch_as_root())
    {
        return *elevated_exit;
    }
    load_config();

    auto const config_parent = config_store_.path().parent_path();
    if (!config_parent.empty())
    {
        std::error_code error;
        std::filesystem::create_directories(config_parent, error);
        imgui_ini_path_ = (config_parent / "imgui.ini").string();
    }
    else
    {
        imgui_ini_path_ = "oit-imgui.ini";
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
    {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    float const ui_scale = ui_scale_from_env(ui_scale_);

    SDL_WindowFlags window_flags =
            SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    SDL_Window* window = SDL_CreateWindow(kAppFullName, window_width_, window_height_, window_flags);
    if (window == nullptr)
    {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_Surface* window_icon = load_oit_window_icon();
    if (window_icon != nullptr)
    {
        (void)SDL_SetWindowIcon(window, window_icon);
    }

    ImVector<char const*> extensions;
    uint32_t sdl_extensions_count = 0;
    char const* const* sdl_extensions = SDL_Vulkan_GetInstanceExtensions(&sdl_extensions_count);
    for (uint32_t i = 0; i < sdl_extensions_count; ++i)
    {
        extensions.push_back(sdl_extensions[i]);
    }
    setup_vulkan(extensions);

    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (!SDL_Vulkan_CreateSurface(window, g_instance, g_allocator, &surface))
    {
        std::fprintf(stderr, "SDL_Vulkan_CreateSurface failed: %s\n", SDL_GetError());
        SDL_DestroySurface(window_icon);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(window, &width, &height);
    ImGui_ImplVulkanH_Window* window_data = &g_main_window_data;
    setup_vulkan_window(window_data, surface, width, height);
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_ShowWindow(window);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.IniFilename = imgui_ini_path_.c_str();

    ui::apply_binary_ninja_theme(ui_scale);
    io.ConfigDpiScaleFonts = false;
    io.ConfigDpiScaleViewports = false;

    io.Fonts->AddFontFromFileTTF("/usr/share/fonts/jetbrains-mono-nerd-fonts/"
                                 "JetBrainsMonoNerdFont-Regular.ttf",
                                 15.0F * ui_scale);
    if (io.Fonts->Fonts.empty())
    {
        io.Fonts->AddFontDefault();
    }

    ImGui_ImplSDL3_InitForVulkan(window);
    ImGui_ImplVulkan_InitInfo init_info = {};
    init_info.Instance = g_instance;
    init_info.PhysicalDevice = g_physical_device;
    init_info.Device = g_device;
    init_info.QueueFamily = g_queue_family;
    init_info.Queue = g_queue;
    init_info.PipelineCache = g_pipeline_cache;
    init_info.DescriptorPool = g_descriptor_pool;
    init_info.MinImageCount = g_min_image_count;
    init_info.ImageCount = window_data->ImageCount;
    init_info.Allocator = g_allocator;
    init_info.PipelineInfoMain.RenderPass = window_data->RenderPass;
    init_info.PipelineInfoMain.Subpass = 0;
    init_info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    init_info.CheckVkResultFn = check_vk_result;
    ImGui_ImplVulkan_Init(&init_info);

    snapshot_worker_.start();
    process_details_worker_.start();
    process_action_worker_.start();
    service_action_worker_.start();
    service_override_worker_.start();
    startup_action_worker_.start();
    disk_action_worker_.start();
    disk_usage_worker_.start();
    service_details_worker_.start();
    hostname_resolver_.start();
    snapshot_worker_.request_refresh();

    ImVec4 clear_color = ui::palette().bg;
    bool done = false;
    while (!done)
    {
        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT)
            {
                done = true;
            }
            if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == SDL_GetWindowID(window))
            {
                done = true;
            }
        }

        poll_worker();

        if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)
        {
            SDL_Delay(10);
            continue;
        }

        int framebuffer_width = 0;
        int framebuffer_height = 0;
        SDL_GetWindowSizeInPixels(window, &framebuffer_width, &framebuffer_height);
        if (framebuffer_width > 0 && framebuffer_height > 0 &&
            (g_swap_chain_rebuild || g_main_window_data.Width != framebuffer_width ||
             g_main_window_data.Height != framebuffer_height))
        {
            ImGui_ImplVulkan_SetMinImageCount(g_min_image_count);
            ImGui_ImplVulkanH_CreateOrResizeWindow(g_instance,
                                                   g_physical_device,
                                                   g_device,
                                                   window_data,
                                                   g_queue_family,
                                                   g_allocator,
                                                   framebuffer_width,
                                                   framebuffer_height,
                                                   g_min_image_count,
                                                   0);
            g_main_window_data.FrameIndex = 0;
            g_swap_chain_rebuild = false;
        }

        ImGui_ImplVulkan_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        draw();

        ImGui::Render();
        ImDrawData* draw_data = ImGui::GetDrawData();
        bool const minimized = draw_data->DisplaySize.x <= 0.0F || draw_data->DisplaySize.y <= 0.0F;
        window_data->ClearValue.color.float32[0] = clear_color.x * clear_color.w;
        window_data->ClearValue.color.float32[1] = clear_color.y * clear_color.w;
        window_data->ClearValue.color.float32[2] = clear_color.z * clear_color.w;
        window_data->ClearValue.color.float32[3] = clear_color.w;
        if (!minimized)
        {
            frame_render(window_data, draw_data);
            frame_present(window_data);
        }
    }

    VkResult err = vkDeviceWaitIdle(g_device);
    check_vk_result(err);
    SDL_GetWindowSize(window, &window_width_, &window_height_);
    save_config();
    snapshot_worker_.stop();
    process_details_worker_.stop();
    process_action_worker_.stop();
    service_action_worker_.stop();
    service_override_worker_.stop();
    startup_action_worker_.stop();
    disk_action_worker_.stop();
    disk_usage_worker_.stop();
    service_details_worker_.stop();
    hostname_resolver_.stop();
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    cleanup_vulkan_window(&g_main_window_data);
    cleanup_vulkan();
    SDL_DestroySurface(window_icon);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

} // namespace

int GuiApp::run()
{
    GuiState state;
    return state.run();
}

} // namespace lt
