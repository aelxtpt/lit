find_package(Threads REQUIRED)
find_package(PkgConfig)

if(PkgConfig_FOUND)
  pkg_check_modules(SYSTEMD IMPORTED_TARGET systemd)
  pkg_check_modules(LIBUDEV IMPORTED_TARGET libudev)
  pkg_check_modules(VULKAN IMPORTED_TARGET vulkan)
  pkg_check_modules(SDL3 IMPORTED_TARGET sdl3)
  pkg_check_modules(LIBBPF IMPORTED_TARGET libbpf)
endif()

if(NOT TARGET PkgConfig::SDL3)
  message(STATUS "SDL3 was not found. The current build uses the console UI shell.")
endif()

if(NOT TARGET PkgConfig::LIBBPF)
  message(STATUS "libbpf was not found. eBPF collectors will use graceful fallbacks.")
endif()
