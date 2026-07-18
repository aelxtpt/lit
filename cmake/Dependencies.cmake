find_package(Threads REQUIRED)
find_package(PkgConfig)
find_package(SDL3 CONFIG QUIET)
find_package(Vulkan QUIET)

if(PkgConfig_FOUND)
  pkg_check_modules(SYSTEMD IMPORTED_TARGET systemd)
  pkg_check_modules(LIBUDEV IMPORTED_TARGET libudev)
  pkg_check_modules(VULKAN IMPORTED_TARGET vulkan)
  pkg_check_modules(SDL3 IMPORTED_TARGET sdl3)
  pkg_check_modules(LIBBPF IMPORTED_TARGET libbpf)
endif()

if(NOT TARGET PkgConfig::SDL3 AND NOT TARGET SDL3::SDL3)
  message(STATUS "SDL3 was not found. The current build uses the console UI shell.")
endif()

if(NOT TARGET PkgConfig::VULKAN AND NOT TARGET Vulkan::Vulkan)
  message(STATUS "Vulkan was not found. The GUI target will not be built.")
endif()

if(NOT TARGET PkgConfig::LIBBPF)
  message(STATUS "libbpf was not found. eBPF collectors will use graceful fallbacks.")
endif()
