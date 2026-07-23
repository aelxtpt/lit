#include "gui/GuiApp.hpp"

#include "app/Config.hpp"
#include "core/FileIO.hpp"
#include "core/Process.hpp"
#include "core/Text.hpp"
#include "gui/GuiActionWorkers.hpp"
#include "gui/GuiConnectionSelection.hpp"
#include "gui/GuiDiskUsage.hpp"
#include "gui/GuiHostnameResolver.hpp"
#include "gui/GuiPrivileges.hpp"
#include "gui/GuiTarget.hpp"
#include "gui/GuiWorkers.hpp"
#include "gui/UiKit.hpp"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_vulkan.h"
#include "imgui_stdlib.h"
#include "implot.h"
#include "model/Snapshot.hpp"
#if defined(OIT_PLATFORM_MACOS)
    #include "platform/macos/MacApplication.hpp"
    #include "platform/macos/MacMenuBar.hpp"
#endif

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <algorithm>
#include <atomic>
#include <cctype>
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
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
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

#ifndef OIT_INSTALL_ICON_PATH
    #define OIT_INSTALL_ICON_PATH "/usr/share/icons/hicolor/512x512/apps/io.github.aelxtpt.oit.png"
#endif

#ifndef OIT_SOURCE_ICON_PATH
    #define OIT_SOURCE_ICON_PATH ""
#endif

#ifndef OIT_INSTALL_FONT_PATH
    #define OIT_INSTALL_FONT_PATH "/usr/share/oit/fonts/JetBrainsMono-Regular.ttf"
#endif

#ifndef OIT_SOURCE_FONT_PATH
    #define OIT_SOURCE_FONT_PATH ""
#endif

constexpr const char* kAppName = "OIT";
constexpr char const* kAppFullName = "OIT - OS Internals Toolkit";

std::vector<std::filesystem::path> icon_candidate_paths()
{
    std::vector<std::filesystem::path> paths;
    if (std::string_view(OIT_SOURCE_ICON_PATH).size() > 0)
    {
        paths.emplace_back(OIT_SOURCE_ICON_PATH);
    }
    paths.emplace_back(OIT_INSTALL_ICON_PATH);

    if (auto const executable = process::executable_path())
    {
        auto const bin_dir = executable->parent_path();
#if defined(OIT_PLATFORM_MACOS)
        paths.push_back(bin_dir.parent_path() / "Resources" / "icons" / "io.github.aelxtpt.oit.png");
#else
        paths.push_back(bin_dir.parent_path() / "share" / "icons" / "hicolor" / "512x512" / "apps" /
                        "io.github.aelxtpt.oit.png");
#endif
    }
    paths.emplace_back("packaging/icons/hicolor/512x512/apps/"
                       "io.github.aelxtpt.oit.png");
    return paths;
}

std::optional<std::filesystem::path> oit_icon_path()
{
    for (auto const& path : icon_candidate_paths())
    {
        std::error_code error;
        if (!std::filesystem::exists(path, error))
        {
            continue;
        }
        return path;
    }

    return std::nullopt;
}

std::vector<std::filesystem::path> font_candidate_paths()
{
    std::vector<std::filesystem::path> paths;
    if (std::string_view(OIT_SOURCE_FONT_PATH).size() > 0)
    {
        paths.emplace_back(OIT_SOURCE_FONT_PATH);
    }
    paths.emplace_back(OIT_INSTALL_FONT_PATH);

    if (auto const executable = process::executable_path())
    {
        auto const bin_dir = executable->parent_path();
#if defined(OIT_PLATFORM_MACOS)
        paths.push_back(bin_dir.parent_path() / "Resources" / "fonts" / "JetBrainsMono-Regular.ttf");
#else
        paths.push_back(bin_dir.parent_path() / "share" / "oit" / "fonts" / "JetBrainsMono-Regular.ttf");
#endif
    }

    paths.insert(paths.end(), {
            "/usr/share/fonts/jetbrains-mono-nerd-fonts/JetBrainsMonoNerdFont-Regular.ttf",
            "/usr/share/fonts/TTF/JetBrainsMonoNerdFont-Regular.ttf",
            "/usr/share/fonts/truetype/jetbrains-mono/JetBrainsMono-Regular.ttf",
    });

#if defined(OIT_PLATFORM_MACOS)
    paths.emplace_back("/System/Library/Fonts/SFNSMono.ttf");
    paths.emplace_back("/System/Library/Fonts/Monaco.ttf");
#endif

    return paths;
}

void load_ui_font(ImGuiIO& io, float ui_scale)
{
    for (auto const& path : font_candidate_paths())
    {
        std::error_code error;
        if (!std::filesystem::exists(path, error))
        {
            continue;
        }

        io.Fonts->AddFontFromFileTTF(path.string().c_str(), 15.0F * ui_scale);
        return;
    }

    io.Fonts->AddFontDefault();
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
    auto const text = text::trim(std::string(input));
    if (text.empty())
    {
        return filter;
    }

    std::size_t start = 0;
    while (start <= text.size())
    {
        auto const comma = text.find(',', start);
        auto const token =
                text::trim(text.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
        if (token.empty())
        {
            filter.valid = false;
            return filter;
        }

        auto const dash = token.find('-');
        auto const parse_port = [](std::string_view value) -> std::optional<uint16_t> {
            auto const parsed = text::parse_u64(value);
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

class GuiState
{
public:
    explicit GuiState(GuiTargetConfig target_config);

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
#if defined(OIT_PLATFORM_MACOS)
    void apply_macos_menu_bar_settings();
    void handle_macos_menu_bar(SDL_Window* window, bool& done);
#endif
    void add_event(std::string kind, std::string message, bool ok = true);
    [[nodiscard]] AppConfig current_config() const;
    void handle_shortcuts();
    void draw();
    void draw_application_menu();
    void draw_privilege_modal();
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

    GuiTargetConfig target_config_;
    TargetBackendFactory target_factory_;
    std::string target_label_;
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
    bool open_privilege_popup_ = false;
    bool elevation_requested_ = false;
    bool auto_refresh_ = true;
    int refresh_ms_ = 1000;
    float ui_scale_ = 1.15F;
#if defined(OIT_PLATFORM_MACOS)
    bool menubar_cpu_ = false;
    bool menubar_memory_ = false;
    bool menubar_gpu_ = false;
    bool menubar_network_ = false;
    bool keep_running_in_menubar_ = true;
    MenuBarMetricsTracker menu_bar_metrics_tracker_;
    std::unique_ptr<MacMenuBar> mac_menu_bar_;
#endif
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
    std::optional<ConnectionSelectionKey> selected_connection_key_;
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

GuiState::GuiState(GuiTargetConfig target_config)
    : target_config_(std::move(target_config))
    , target_factory_(make_target_backend_factory(target_config_))
    , target_label_(gui_target_label(target_config_))
    , snapshot_worker_(target_factory_)
    , process_details_worker_(target_factory_)
    , process_action_worker_(target_factory_)
    , service_action_worker_(target_factory_)
    , service_override_worker_(target_factory_)
    , startup_action_worker_(target_factory_)
    , disk_action_worker_(target_factory_)
    , service_details_worker_(target_factory_)
#if defined(OIT_PLATFORM_MACOS)
    , menu_bar_metrics_tracker_(target_config_.ssh_target.has_value())
#endif
{
}

void GuiState::poll_worker()
{
    snapshot_worker_.set_refresh_ms(refresh_ms_);
    snapshot_worker_.set_periodic_enabled(auto_refresh_);

    if (snapshot_worker_.try_consume(snapshot_, seen_snapshot_generation_))
    {
        have_snapshot_ = true;
        last_refresh_ = std::chrono::steady_clock::now();
        record_history();
#if defined(OIT_PLATFORM_MACOS)
        auto const& menu_bar_metrics = menu_bar_metrics_tracker_.update(snapshot_, target_label_, last_refresh_);
        if (mac_menu_bar_)
        {
            mac_menu_bar_->update(menu_bar_metrics);
        }
#endif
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
#if defined(OIT_PLATFORM_MACOS)
    config.menubar_cpu = menubar_cpu_;
    config.menubar_memory = menubar_memory_;
    config.menubar_gpu = menubar_gpu_;
    config.menubar_network = menubar_network_;
    config.keep_running_in_menubar = keep_running_in_menubar_;
#endif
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
#if defined(OIT_PLATFORM_MACOS)
    menubar_cpu_ = config.menubar_cpu;
    menubar_memory_ = config.menubar_memory;
    menubar_gpu_ = config.menubar_gpu;
    menubar_network_ = config.menubar_network;
    keep_running_in_menubar_ = config.keep_running_in_menubar;
    apply_macos_menu_bar_settings();
#endif
    apply_saved_active_tab_ = true;
    add_event("config", "loaded " + config_store_.path().string(), true);
}

#if defined(OIT_PLATFORM_MACOS)
void GuiState::apply_macos_menu_bar_settings()
{
    if (!mac_menu_bar_)
    {
        return;
    }

    mac_menu_bar_->apply_settings(MacMenuBarSettings{
            menubar_cpu_, menubar_memory_, menubar_gpu_, menubar_network_});
}

void GuiState::handle_macos_menu_bar(SDL_Window* window, bool& done)
{
    if (!mac_menu_bar_)
    {
        return;
    }

    auto const worker_status = snapshot_worker_.status();
    mac_menu_bar_->update_health(!auto_refresh_, refresh_ms_, worker_status.last_error);

    MacMenuBarCommand const command = mac_menu_bar_->take_command();
    if (command == MacMenuBarCommand::none)
    {
        return;
    }
    if (command == MacMenuBarCommand::refresh)
    {
        snapshot_worker_.request_refresh();
        add_event("refresh", "menu bar refresh requested", true);
        return;
    }
    if (command == MacMenuBarCommand::quit)
    {
        done = true;
        return;
    }
    if (command == MacMenuBarCommand::settings)
    {
        active_tab_ = ActiveTab::settings;
        apply_saved_active_tab_ = true;
    }

    set_macos_application_background_mode(false);
    SDL_RestoreWindow(window);
    SDL_ShowWindow(window);
    SDL_RaiseWindow(window);
}
#endif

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
    if (!selected_connection_key_)
    {
        return nullptr;
    }
    for (auto const& socket : snapshot_.connections)
    {
        if (connection_selection_key(socket) == *selected_connection_key_)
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
    auto const text = file_io::read_text_file(entry->path);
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

#include "gui/sections/GuiStateModals.inc"
#include "gui/sections/GuiStateProcesses.inc"
#include "gui/sections/GuiStateDisks.inc"
#include "gui/sections/GuiStateServicesStartup.inc"
#include "gui/sections/GuiStateConnectionsInfoSettings.inc"

void GuiState::draw()
{
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);

    constexpr ImGuiWindowFlags root_flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                                            ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                            ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
                                            ImGuiWindowFlags_MenuBar;

    ImGui::Begin("OIT##root", nullptr, root_flags);
    handle_shortcuts();
    draw_application_menu();
    draw_privilege_modal();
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
        ActiveTab const requested_tab = active_tab_;
        bool const select_requested_tab = apply_saved_active_tab_;
        auto const tab_flags = [requested_tab, select_requested_tab](ActiveTab tab) {
            return select_requested_tab && requested_tab == tab ? ImGuiTabItemFlags_SetSelected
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
        if (select_requested_tab && active_tab_ != requested_tab)
        {
            active_tab_ = requested_tab;
        }
        else
        {
            apply_saved_active_tab_ = false;
        }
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
#if defined(OIT_PLATFORM_MACOS)
    configure_macos_application();
    mac_menu_bar_ = std::make_unique<MacMenuBar>();
    apply_macos_menu_bar_settings();
#endif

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
    auto const window_icon_path = oit_icon_path();
    SDL_Surface* window_icon = window_icon_path ? SDL_LoadPNG(window_icon_path->string().c_str()) : nullptr;
    if (window_icon != nullptr)
    {
        (void)SDL_SetWindowIcon(window, window_icon);
    }
#if defined(OIT_PLATFORM_MACOS)
    if (window_icon_path)
    {
        (void)set_macos_application_icon(*window_icon_path);
    }
#endif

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

#if defined(OIT_PLATFORM_MACOS)
    set_macos_dock_reopen_handler([window] {
        set_macos_application_background_mode(false);
        SDL_RestoreWindow(window);
        SDL_ShowWindow(window);
        SDL_RaiseWindow(window);
    });
#endif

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

    load_ui_font(io, ui_scale);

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
#if defined(OIT_PLATFORM_MACOS)
        bool quit_requested = false;
        bool hidden_for_menu_bar = false;
#endif
        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT)
            {
#if defined(OIT_PLATFORM_MACOS)
                quit_requested = true;
#else
                done = true;
#endif
            }
            if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == SDL_GetWindowID(window))
            {
#if defined(OIT_PLATFORM_MACOS)
                if (keep_running_in_menubar_ && mac_menu_bar_ && mac_menu_bar_->has_visible_items())
                {
                    SDL_HideWindow(window);
                    set_macos_application_background_mode(true);
                    hidden_for_menu_bar = true;
                }
                else
                {
                    done = true;
                }
#else
                done = true;
#endif
            }
        }

#if defined(OIT_PLATFORM_MACOS)
        if (quit_requested && !hidden_for_menu_bar)
        {
            done = true;
        }
#endif
        poll_worker();
#if defined(OIT_PLATFORM_MACOS)
        handle_macos_menu_bar(window, done);
#endif

        if (done)
        {
            continue;
        }

        if (SDL_GetWindowFlags(window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN))
        {
            SDL_Delay(50);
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
        if (elevation_requested_)
        {
            done = true;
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
#if defined(OIT_PLATFORM_MACOS)
    mac_menu_bar_.reset();
    set_macos_dock_reopen_handler(nullptr);
#endif
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    cleanup_vulkan_window(&g_main_window_data);
    cleanup_vulkan();
    SDL_DestroySurface(window_icon);
    SDL_DestroyWindow(window);
    SDL_Quit();

#if defined(OIT_PLATFORM_MACOS)
    stop_macos_application();
#endif

    if (elevation_requested_)
    {
        return relaunch_gui_as_administrator();
    }

    return 0;
}

} // namespace

GuiApp::GuiApp(GuiTargetConfig target_config)
    : target_config_(std::move(target_config))
{
}

int GuiApp::run()
{
    GuiState state(target_config_);
    return state.run();
}

} // namespace lt
