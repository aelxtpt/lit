#include "core/Process.hpp"

#if defined(OIT_PLATFORM_MACOS)
    #include <mach-o/dyld.h>
#endif

#include <system_error>
#include <unistd.h>
#include <vector>

namespace lt::process
{

std::optional<std::filesystem::path> executable_path()
{
#if defined(OIT_PLATFORM_MACOS)
    uint32_t size = 1024;
    std::vector<char> buffer(size);
    if (_NSGetExecutablePath(buffer.data(), &size) != 0)
    {
        buffer.assign(size, '\0');
    }
    if (buffer.empty() || _NSGetExecutablePath(buffer.data(), &size) != 0)
    {
        return std::nullopt;
    }

    std::error_code error;
    auto const canonical = std::filesystem::weakly_canonical(buffer.data(), error);
    if (!error)
    {
        return canonical;
    }

    return std::filesystem::path(buffer.data());
#elif defined(OIT_PLATFORM_LINUX)
    std::error_code error;
    auto const path = std::filesystem::read_symlink("/proc/self/exe", error);
    if (error)
    {
        return std::nullopt;
    }

    return path;
#else
    return std::nullopt;
#endif
}

bool has_administrator_privileges()
{
    return geteuid() == 0;
}

} // namespace lt::process
