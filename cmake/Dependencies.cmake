find_package(Threads REQUIRED)
find_package(PkgConfig)
find_package(SDL3 CONFIG QUIET)
find_package(Vulkan QUIET)

option(OIT_FETCH_SDL3 "Download a pinned SDL3 when no system package is suitable" OFF)
if(OIT_FETCH_SDL3 AND NOT TARGET SDL3::SDL3 AND NOT TARGET PkgConfig::SDL3)
  include(FetchContent)

  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TESTS OFF CACHE BOOL "" FORCE)
  set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(SDL_INSTALL OFF CACHE BOOL "" FORCE)

  FetchContent_Declare(
    SDL3
    URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.10/SDL3-3.4.10.tar.gz
    URL_HASH SHA256=12b34280415ec8418c864408b93d008a20a6530687ee613d60bfbd20411f2785
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    EXCLUDE_FROM_ALL)
  FetchContent_MakeAvailable(SDL3)
endif()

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
