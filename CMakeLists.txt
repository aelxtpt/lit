cmake_minimum_required(VERSION 3.24)

project(LIT
  VERSION 0.1.0
  DESCRIPTION "Linux Internals Toolkit"
  LANGUAGES CXX)

include(GNUInstallDirs)
include(cmake/CompilerOptions.cmake)
include(cmake/Dependencies.cmake)

set(CMAKE_INSTALL_REMOVE_ENVIRONMENT_RPATH TRUE)

set(LIT_APP_ID "io.github.aelxtpt.lit")
set(LIT_HOMEPAGE_URL "https://github.com/aelxtpt/lit")

find_program(LIT_BPF_CLANG NAMES clang)
find_program(LIT_BPFTOOL NAMES bpftool)

set(LIT_BPF_TARGET_ARCH "")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
  set(LIT_BPF_TARGET_ARCH "__TARGET_ARCH_x86")
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
  set(LIT_BPF_TARGET_ARCH "__TARGET_ARCH_arm64")
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(riscv64)$")
  set(LIT_BPF_TARGET_ARCH "__TARGET_ARCH_riscv")
endif()

set(LIT_BPF_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/bpf")
set(LIT_CAN_BUILD_BPF_SKELETONS OFF)
if(TARGET PkgConfig::LIBBPF
    AND LIT_BPF_CLANG
    AND LIT_BPFTOOL
    AND LIT_BPF_TARGET_ARCH
    AND EXISTS "/sys/kernel/btf/vmlinux")
  set(LIT_CAN_BUILD_BPF_SKELETONS ON)
  set(LIT_VMLINUX_H "${LIT_BPF_GENERATED_DIR}/vmlinux.h")
  set(LIT_PROC_EVENTS_BPF_O
      "${LIT_BPF_GENERATED_DIR}/proc_events.bpf.o")
  set(LIT_PROC_EVENTS_SKEL_H
      "${LIT_BPF_GENERATED_DIR}/proc_events.skel.h")
  set(LIT_NET_IO_BPF_O
      "${LIT_BPF_GENERATED_DIR}/net_io.bpf.o")
  set(LIT_NET_IO_SKEL_H
      "${LIT_BPF_GENERATED_DIR}/net_io.skel.h")
  set(LIT_DISK_IO_BPF_O
      "${LIT_BPF_GENERATED_DIR}/disk_io.bpf.o")
  set(LIT_DISK_IO_SKEL_H
      "${LIT_BPF_GENERATED_DIR}/disk_io.skel.h")

  add_custom_command(
    OUTPUT "${LIT_VMLINUX_H}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${LIT_BPF_GENERATED_DIR}"
    COMMAND /bin/sh -c "${LIT_BPFTOOL} btf dump file /sys/kernel/btf/vmlinux format c > ${LIT_VMLINUX_H}"
    VERBATIM)

  add_custom_command(
    OUTPUT "${LIT_PROC_EVENTS_BPF_O}"
    COMMAND "${LIT_BPF_CLANG}" -g -O2 -target bpf
            -Wno-missing-declarations
            -D${LIT_BPF_TARGET_ARCH}
            -I${LIT_BPF_GENERATED_DIR}
            -I${CMAKE_CURRENT_SOURCE_DIR}/src/bpf
            -c "${CMAKE_CURRENT_SOURCE_DIR}/src/bpf/proc_events.bpf.c"
            -o "${LIT_PROC_EVENTS_BPF_O}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/bpf/proc_events.bpf.c"
            "${LIT_VMLINUX_H}"
    VERBATIM)

  add_custom_command(
    OUTPUT "${LIT_PROC_EVENTS_SKEL_H}"
    COMMAND /bin/sh -c "${LIT_BPFTOOL} gen skeleton ${LIT_PROC_EVENTS_BPF_O} > ${LIT_PROC_EVENTS_SKEL_H}"
    DEPENDS "${LIT_PROC_EVENTS_BPF_O}"
    VERBATIM)

  add_custom_command(
    OUTPUT "${LIT_NET_IO_BPF_O}"
    COMMAND "${LIT_BPF_CLANG}" -g -O2 -target bpf
            -Wno-missing-declarations
            -D${LIT_BPF_TARGET_ARCH}
            -I${LIT_BPF_GENERATED_DIR}
            -I${CMAKE_CURRENT_SOURCE_DIR}/src/bpf
            -c "${CMAKE_CURRENT_SOURCE_DIR}/src/bpf/net_io.bpf.c"
            -o "${LIT_NET_IO_BPF_O}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/bpf/net_io.bpf.c"
            "${LIT_VMLINUX_H}"
    VERBATIM)

  add_custom_command(
    OUTPUT "${LIT_NET_IO_SKEL_H}"
    COMMAND /bin/sh -c "${LIT_BPFTOOL} gen skeleton ${LIT_NET_IO_BPF_O} > ${LIT_NET_IO_SKEL_H}"
    DEPENDS "${LIT_NET_IO_BPF_O}"
    VERBATIM)

  add_custom_command(
    OUTPUT "${LIT_DISK_IO_BPF_O}"
    COMMAND "${LIT_BPF_CLANG}" -g -O2 -target bpf
            -Wno-missing-declarations
            -D${LIT_BPF_TARGET_ARCH}
            -I${LIT_BPF_GENERATED_DIR}
            -I${CMAKE_CURRENT_SOURCE_DIR}/src/bpf
            -c "${CMAKE_CURRENT_SOURCE_DIR}/src/bpf/disk_io.bpf.c"
            -o "${LIT_DISK_IO_BPF_O}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/bpf/disk_io.bpf.c"
            "${LIT_VMLINUX_H}"
    VERBATIM)

  add_custom_command(
    OUTPUT "${LIT_DISK_IO_SKEL_H}"
    COMMAND /bin/sh -c "${LIT_BPFTOOL} gen skeleton ${LIT_DISK_IO_BPF_O} > ${LIT_DISK_IO_SKEL_H}"
    DEPENDS "${LIT_DISK_IO_BPF_O}"
    VERBATIM)

  add_custom_target(lit_bpf_skeletons
    DEPENDS
      "${LIT_PROC_EVENTS_SKEL_H}"
      "${LIT_NET_IO_SKEL_H}"
      "${LIT_DISK_IO_SKEL_H}")
else()
  message(STATUS "BPF skeleton generation disabled: clang, bpftool, libbpf, BTF, or target arch missing.")
endif()

add_library(lit_core
  src/app/App.cpp
  src/app/Command.cpp
  src/app/Config.cpp
  src/core/Sampler.cpp
  src/core/Severity.cpp
  src/model/Columns.cpp
  src/platform/linux/Actions.cpp
  src/platform/linux/BpfManager.cpp
  src/platform/linux/DesktopEntries.cpp
  src/platform/linux/Gpu.cpp
  src/platform/linux/Netlink.cpp
  src/platform/linux/Procfs.cpp
  src/platform/linux/Sensors.cpp
  src/platform/linux/Startup.cpp
  src/platform/linux/Sysfs.cpp
  src/platform/linux/Systemd.cpp
  src/ui/Theme.cpp
  src/ui/UiRoot.cpp)

target_include_directories(lit_core PUBLIC src)
target_compile_features(lit_core PUBLIC cxx_std_23)
lit_apply_warnings(lit_core)

target_link_libraries(lit_core PUBLIC Threads::Threads)

if(TARGET PkgConfig::SYSTEMD)
  target_link_libraries(lit_core PUBLIC PkgConfig::SYSTEMD)
endif()

if(TARGET PkgConfig::LIBUDEV)
  target_link_libraries(lit_core PUBLIC PkgConfig::LIBUDEV)
endif()

if(TARGET PkgConfig::LIBBPF)
  target_link_libraries(lit_core PUBLIC PkgConfig::LIBBPF)
  target_compile_definitions(lit_core PUBLIC LIT_HAVE_LIBBPF=1)
endif()

if(LIT_CAN_BUILD_BPF_SKELETONS)
  add_dependencies(lit_core lit_bpf_skeletons)
  target_include_directories(lit_core SYSTEM PRIVATE
    "${LIT_BPF_GENERATED_DIR}")
  target_compile_definitions(lit_core PUBLIC
    LIT_HAVE_BPF_SKELETONS=1)
endif()

add_executable(litctl src/main.cpp)
target_link_libraries(litctl PRIVATE lit_core)
lit_apply_warnings(litctl)

option(LIT_BUILD_GUI "Build Dear ImGui SDL3/Vulkan GUI" ON)
set(LIT_GUI_TARGET_BUILT OFF)
if(LIT_BUILD_GUI
    AND TARGET PkgConfig::SDL3
    AND TARGET PkgConfig::VULKAN
    AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/imgui.h"
    AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/implot/implot.h")
  add_library(imgui_vendor STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/misc/cpp/imgui_stdlib.cpp
    third_party/imgui/backends/imgui_impl_sdl3.cpp
    third_party/imgui/backends/imgui_impl_vulkan.cpp
    third_party/implot/implot.cpp
    third_party/implot/implot_items.cpp)
  target_include_directories(imgui_vendor SYSTEM PUBLIC
    third_party/imgui
    third_party/imgui/backends
    third_party/imgui/misc/cpp
    third_party/implot)
  target_compile_features(imgui_vendor PUBLIC cxx_std_23)
  target_compile_options(imgui_vendor PRIVATE -w)
  target_link_libraries(imgui_vendor PUBLIC PkgConfig::SDL3 PkgConfig::VULKAN)

  add_executable(lit-gui
    src/gui/main_gui.cpp
    src/gui/GuiApp.cpp
    src/gui/UiKit.cpp)
  target_link_libraries(lit-gui PRIVATE lit_core imgui_vendor)
  target_compile_definitions(lit-gui PRIVATE
    LIT_INSTALL_GUI_PATH="${CMAKE_INSTALL_FULL_BINDIR}/lit-gui"
    LIT_INSTALL_ICON_PATH="${CMAKE_INSTALL_FULL_DATADIR}/icons/hicolor/512x512/apps/${LIT_APP_ID}.png"
    LIT_SOURCE_ICON_PATH="${CMAKE_CURRENT_SOURCE_DIR}/packaging/icons/hicolor/512x512/apps/${LIT_APP_ID}.png")
  lit_apply_warnings(lit-gui)
  install(TARGETS lit-gui RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
  set(LIT_GUI_TARGET_BUILT ON)
else()
  message(STATUS "GUI build disabled or missing SDL3/Vulkan/Dear ImGui/ImPlot dependencies.")
endif()

option(LIT_BUILD_TESTS "Build unit tests" ON)
if(LIT_BUILD_TESTS)
  enable_testing()
  add_executable(lit-tests
    tests/unit/test_main.cpp
    tests/unit/test_actions.cpp
    tests/unit/test_bpf.cpp
    tests/unit/test_config.cpp
    tests/unit/test_desktop_entries.cpp
    tests/unit/test_procfs.cpp
    tests/unit/test_severity.cpp
    tests/unit/test_startup.cpp
    tests/unit/test_systemd.cpp)
  target_link_libraries(lit-tests PRIVATE lit_core)
  lit_apply_warnings(lit-tests)
  add_test(NAME lit-tests COMMAND lit-tests)
  add_test(NAME lit-cli-help COMMAND litctl --help)
  set_tests_properties(lit-cli-help PROPERTIES
    PASS_REGULAR_EXPRESSION "Usage:")
  add_test(NAME lit-cli-json-smoke
           COMMAND litctl --once --json --processes 3 --no-services
                   --no-startup --no-connections)
  set_tests_properties(lit-cli-json-smoke PROPERTIES
    PASS_REGULAR_EXPRESSION "\"processes\"")
endif()

install(TARGETS litctl RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

set(LIT_DESKTOP_FILE
    "${CMAKE_CURRENT_BINARY_DIR}/${LIT_APP_ID}.desktop")
set(LIT_POLICY_FILE
    "${CMAKE_CURRENT_BINARY_DIR}/${LIT_APP_ID}.policy")

configure_file(
  packaging/${LIT_APP_ID}.desktop.in
  "${LIT_DESKTOP_FILE}"
  @ONLY)
configure_file(
  packaging/${LIT_APP_ID}.policy.in
  "${LIT_POLICY_FILE}"
  @ONLY)

install(FILES "${LIT_DESKTOP_FILE}"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES packaging/${LIT_APP_ID}.metainfo.xml
        DESTINATION "${CMAKE_INSTALL_DATADIR}/metainfo")
install(DIRECTORY packaging/icons/hicolor/
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor"
        FILES_MATCHING PATTERN "*.png")
install(FILES "${LIT_POLICY_FILE}"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/polkit-1/actions")
install(FILES README.md docs/FEATURES.md
        DESTINATION "${CMAKE_INSTALL_DOCDIR}")

if(LIT_BUILD_TESTS)
  find_program(LIT_DESKTOP_FILE_VALIDATE desktop-file-validate)
  if(LIT_DESKTOP_FILE_VALIDATE)
    add_test(NAME lit-desktop-metadata
             COMMAND "${LIT_DESKTOP_FILE_VALIDATE}"
                     "${LIT_DESKTOP_FILE}")
  endif()

  find_program(LIT_XMLLINT xmllint)
  if(LIT_XMLLINT)
    add_test(NAME lit-package-xml
             COMMAND "${LIT_XMLLINT}" --noout
                     "${LIT_POLICY_FILE}"
                     "${CMAKE_CURRENT_SOURCE_DIR}/packaging/${LIT_APP_ID}.metainfo.xml")
  endif()

  find_program(LIT_APPSTREAMCLI appstreamcli)
  if(LIT_APPSTREAMCLI)
    add_test(NAME lit-appstream-metadata
             COMMAND "${LIT_APPSTREAMCLI}" validate --no-net
                     "${CMAKE_CURRENT_SOURCE_DIR}/packaging/${LIT_APP_ID}.metainfo.xml")
  endif()
endif()

find_program(LIT_CLANG_FORMAT clang-format)
if(LIT_CLANG_FORMAT)
  set(LIT_FORMAT_SOURCES
    src/app/App.cpp
    src/app/App.hpp
    src/app/Command.cpp
    src/app/Command.hpp
    src/app/Config.cpp
    src/app/Config.hpp
    src/bpf/disk_io.bpf.c
    src/bpf/net_io.bpf.c
    src/bpf/proc_events.bpf.c
    src/core/RingBuffer.hpp
    src/core/Sampler.cpp
    src/core/Sampler.hpp
    src/core/Severity.cpp
    src/core/Severity.hpp
    src/gui/GuiApp.cpp
    src/gui/GuiApp.hpp
    src/gui/main_gui.cpp
    src/gui/UiKit.cpp
    src/gui/UiKit.hpp
    src/main.cpp
    src/model/Columns.cpp
    src/model/Columns.hpp
    src/model/Snapshot.hpp
    src/model/Types.hpp
    src/platform/linux/Actions.cpp
    src/platform/linux/Actions.hpp
    src/platform/linux/BpfManager.cpp
    src/platform/linux/BpfManager.hpp
    src/platform/linux/DesktopEntries.cpp
    src/platform/linux/DesktopEntries.hpp
    src/platform/linux/Gpu.cpp
    src/platform/linux/Gpu.hpp
    src/platform/linux/LinuxHelpers.hpp
    src/platform/linux/Netlink.cpp
    src/platform/linux/Netlink.hpp
    src/platform/linux/Procfs.cpp
    src/platform/linux/Procfs.hpp
    src/platform/linux/Sensors.cpp
    src/platform/linux/Sensors.hpp
    src/platform/linux/Startup.cpp
    src/platform/linux/Startup.hpp
    src/platform/linux/Sysfs.cpp
    src/platform/linux/Sysfs.hpp
    src/platform/linux/Systemd.cpp
    src/platform/linux/Systemd.hpp
    src/ui/Icons.hpp
    src/ui/Tables.hpp
    src/ui/Theme.cpp
    src/ui/Theme.hpp
    src/ui/UiRoot.cpp
    src/ui/UiRoot.hpp
    src/ui/Widgets.hpp
    tests/unit/Test.hpp
    tests/unit/test_actions.cpp
    tests/unit/test_bpf.cpp
    tests/unit/test_config.cpp
    tests/unit/test_desktop_entries.cpp
    tests/unit/test_main.cpp
    tests/unit/test_procfs.cpp
    tests/unit/test_severity.cpp
    tests/unit/test_startup.cpp
    tests/unit/test_systemd.cpp)

  add_custom_target(format
    COMMAND "${LIT_CLANG_FORMAT}" -i ${LIT_FORMAT_SOURCES}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Formatting LIT C and C++ sources")

  add_custom_target(format-check
    COMMAND "${LIT_CLANG_FORMAT}" --dry-run --Werror ${LIT_FORMAT_SOURCES}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Checking LIT C and C++ formatting")
endif()

set(CPACK_PACKAGE_NAME "lit")
set(CPACK_PACKAGE_VENDOR "LIT")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_PACKAGE_HOMEPAGE_URL "${LIT_HOMEPAGE_URL}")
set(CPACK_PACKAGE_CONTACT "Alexsander Soares")
set(CPACK_GENERATOR "TGZ")

set(CPACK_DEBIAN_PACKAGE_MAINTAINER "${CPACK_PACKAGE_CONTACT}")
set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)

set(CPACK_RPM_PACKAGE_LICENSE "MIT")
set(CPACK_RPM_PACKAGE_GROUP "Applications/System")
set(CPACK_RPM_PACKAGE_REQUIRES "polkit")

include(CPack)
