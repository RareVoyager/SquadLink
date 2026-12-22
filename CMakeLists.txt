# ============================================================================
# SquadLink（开黑链）- CMake 主构建配置
# ============================================================================
cmake_minimum_required(VERSION 3.21)

project(SquadLink
    VERSION 1.4.0
    DESCRIPTION "轻量级好友 Steam 异地联机客户端（C++20 / Qt 6 / WireGuardNT）"
    LANGUAGES CXX
)

set(SQUADLINK_UI_SOURCES src/ui/HostDialog.cpp src/ui/HostSync.cpp src/ui/HostSync.h src/ui/Window.cpp src/ui/Window.h
    src/ui/RoomService.h src/ui/RoomService.cpp src/ui/RoomAdmin.cpp
    src/ui/MemberDialog.cpp src/ui/MemberDialog.h src/ui/Banner.h src/ui/WindowLink.h
    src/core/Games.h src/core/LobbyCode.cpp src/core/LobbyCode.h src/ui/GamePanel.cpp src/ui/GamePanel.h)

if(UNIX)
    set(CMAKE_CXX_EXTENSIONS OFF)
    include(cmake/Desktop.cmake)
    return()
endif()

# Windows 版依赖 WireGuardNT 驱动桥接与 x64 第三方预编译库。
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "SquadLink 目前仅支持 Windows x64 构建，请确认已选用 64 位编译器工具链。")
endif()

if(NOT MSVC)
    message(FATAL_ERROR "SquadLink 依赖 MSVC v143 编译的 Qt6 与 3rdparty/libsodium，请在 IDE 中选择 Visual Studio (MSVC x64) 工具链，或在 x64 Native Tools 终端中构建。")
endif()

# 构建选项：编译完成后是否自动部署 Qt 运行库、wireguard.dll 与许可证文件到输出目录
option(SQUADLINK_DEPLOY_RUNTIME "自动部署 Qt6 运行库、wireguard.dll 及许可证到输出目录" ON)

# 全局 C++ 标准设定
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 统一所有可执行文件与动态库的输出路径，确保 SquadLink.exe 与 SquadTunnel.dll 始终位于同目录
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# ----------------------------------------------------------------------------
# 1. 查找 Qt 6（可通过 CMAKE_PREFIX_PATH 或 CMakePresets.json 指定安装目录）
# ----------------------------------------------------------------------------
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
# CMake 3.31 can decode UTF-8 output from Simplified Chinese cl.exe as CP936.
# Repair only the misdetected /showIncludes marker, leaving other locales alone.
if(MSVC AND CMAKE_GENERATOR MATCHES "Ninja")
    string(HEX "${CMAKE_CL_SHOWINCLUDES_PREFIX}" _includes_hex)
    if(_includes_hex MATCHES "^e5a889e384a6e589b03a20")
        set(CMAKE_CL_SHOWINCLUDES_PREFIX "注意: 包含文件:  ")
        set(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "${CMAKE_CL_SHOWINCLUDES_PREFIX}")
    endif()
endif()

include(CTest)
add_subdirectory(server)

# ----------------------------------------------------------------------------
# 2. 封装 3rdparty/ 下的第三方依赖为标准 IMPORTED Target
# ----------------------------------------------------------------------------
set(SQUADLINK_3RDPARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty")

# 2.1 libsodium（MSVC v143 x64 静态库，ISC 协议）
add_library(SquadLink::libsodium STATIC IMPORTED)
set_target_properties(SquadLink::libsodium PROPERTIES
    IMPORTED_LOCATION             "${SQUADLINK_3RDPARTY_DIR}/libsodium/lib/x64/libsodium.lib"
    INTERFACE_INCLUDE_DIRECTORIES "${SQUADLINK_3RDPARTY_DIR}/libsodium/include"
    INTERFACE_COMPILE_DEFINITIONS "SODIUM_STATIC"
)

# 2.2 WireGuardNT（仅提供头文件接口，wireguard.dll 由运行时按 SHA-256 校验后动态加载）
add_library(SquadLink::wireguard_nt INTERFACE IMPORTED)
set_target_properties(SquadLink::wireguard_nt PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${SQUADLINK_3RDPARTY_DIR}/wireguard-nt/include"
)

# ----------------------------------------------------------------------------
# 3. 目标 1：SquadTunnel（原生 WireGuardNT 隧道桥接库 -> SquadTunnel.dll）
# ----------------------------------------------------------------------------
add_library(SquadTunnel SHARED
    src/tunnel/Tunnel.cpp
)

target_link_libraries(SquadTunnel PRIVATE
    SquadLink::libsodium
    SquadLink::wireguard_nt
    advapi32
    bcrypt
)

# 固定使用静态 Release CRT (/MT)，与 3rdparty 里的静态 libsodium.lib 匹配；
# 因 SquadTunnel 仅暴露纯 C ABI 接口，可被 Debug (/MDd) 或 Release (/MD) 的主程序安全加载。
set_target_properties(SquadTunnel PROPERTIES
    MSVC_RUNTIME_LIBRARY "MultiThreaded"
)

if(MSVC)
    target_compile_options(SquadTunnel PRIVATE
        /utf-8
        /W3
        /GS
        /guard:cf
    )
    target_link_options(SquadTunnel PRIVATE
        /GUARD:CF
        /DYNAMICBASE
        /NXCOMPAT
    )
endif()

# ----------------------------------------------------------------------------
# 4. 构建期自动计算 SquadTunnel.dll 的 SHA-256，生成 Digest.h 供前端校验
# ----------------------------------------------------------------------------
set(SQUADLINK_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(SQUADLINK_DIGEST_HEADER "${SQUADLINK_GENERATED_DIR}/Digest.h")

add_custom_command(
    OUTPUT  "${SQUADLINK_DIGEST_HEADER}"
    COMMAND "${CMAKE_COMMAND}"
            "-DINPUT_FILE=$<TARGET_FILE:SquadTunnel>"
            "-DOUTPUT_FILE=${SQUADLINK_DIGEST_HEADER}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenDigest.cmake"
    DEPENDS SquadTunnel
            "$<TARGET_FILE:SquadTunnel>"
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenDigest.cmake"
    COMMENT "计算 SquadTunnel.dll 的 SHA-256 摘要并生成 Digest.h"
    VERBATIM
)

# ----------------------------------------------------------------------------
# 5. 目标 2：SquadLink（Qt 6 Widgets 桌面主程序 -> SquadLink.exe）
# ----------------------------------------------------------------------------
add_library(SquadCore STATIC
    src/core/Native.cpp src/core/Native.h
    src/core/Model.cpp src/core/Model.h
    src/core/MemberNetwork.cpp src/core/MemberNetwork.h
    src/core/Connection.cpp src/core/Connection.h
    "${SQUADLINK_DIGEST_HEADER}"
)
# The runtime refuses to load a DLL if this digest is stale. Keep a direct build edge.
set_property(SOURCE src/core/Native.cpp APPEND PROPERTY OBJECT_DEPENDS "${SQUADLINK_DIGEST_HEADER}")
set_target_properties(SquadCore PROPERTIES AUTOMOC ON)
target_include_directories(SquadCore PUBLIC src/core server PRIVATE "${SQUADLINK_GENERATED_DIR}")
target_link_libraries(SquadCore PUBLIC Qt6::Core PRIVATE crypt32 bcrypt iphlpapi ws2_32)
target_compile_definitions(SquadCore PUBLIC UNICODE _UNICODE)
target_compile_options(SquadCore PUBLIC /utf-8 /permissive- /Zc:__cplusplus /W4)

add_library(SquadUi STATIC ${SQUADLINK_UI_SOURCES} src/ui/WindowsLink.cpp)
target_include_directories(SquadUi PUBLIC src/ui)
target_link_libraries(SquadUi PUBLIC SquadCore Qt6::Widgets PRIVATE shell32 advapi32)

add_executable(SquadLink WIN32
    src/ui/Main.cpp
    resources/resources.qrc
    resources/app.rc
)
set_target_properties(SquadLink PROPERTIES AUTOMOC ON AUTORCC ON)
target_link_libraries(SquadLink PRIVATE SquadUi)
target_link_options(SquadLink PRIVATE $<$<CONFIG:Release>:/OPT:REF;/OPT:ICF>)

# ----------------------------------------------------------------------------
# 6. 构建后自动部署运行所需 DLL、Qt 插件与许可证文件
# ----------------------------------------------------------------------------
if(SQUADLINK_DEPLOY_RUNTIME)
    get_target_property(_qt6_qmake_exe Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt6_bin_dir "${_qt6_qmake_exe}" DIRECTORY)
    find_program(SQUADLINK_WINDEPLOYQT NAMES windeployqt HINTS "${_qt6_bin_dir}" REQUIRED)

    add_custom_command(TARGET SquadLink POST_BUILD
        COMMAND "${CMAKE_COMMAND}"
                "-DTARGET_EXE=$<TARGET_FILE:SquadLink>"
                "-DOUTPUT_DIR=$<TARGET_FILE_DIR:SquadLink>"
                "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
                "-DWINDEPLOYQT=${SQUADLINK_WINDEPLOYQT}"
                "-DBUILD_CONFIG=$<CONFIG>"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/DeployRuntime.cmake"
        COMMENT "部署 wireguard.dll、Qt6 运行库与许可证文件到输出目录"
        VERBATIM
    )
endif()

if(BUILD_TESTING)
    add_executable(TunnelTests tests/TunnelTests.cpp src/tunnel/Tunnel.cpp)
    target_include_directories(TunnelTests PRIVATE src/tunnel)
    target_compile_definitions(TunnelTests PRIVATE SQUADLINK_TESTING)
    target_compile_options(TunnelTests PRIVATE /utf-8 /W4)
    set_target_properties(TunnelTests PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded")
    target_link_libraries(TunnelTests PRIVATE SquadLink::libsodium SquadLink::wireguard_nt advapi32 bcrypt)
    add_test(NAME adapterRollback COMMAND TunnelTests)
    add_executable(PortableContract tests/PortableContract.cpp)
    target_include_directories(PortableContract PRIVATE src/portable server)
    target_link_libraries(PortableContract PRIVATE SquadLink::libsodium)
    target_compile_options(PortableContract PRIVATE /utf-8 /W4)
    set_target_properties(PortableContract PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded")
    add_executable(SquadTests tests/Tests.cpp resources/resources.qrc)
    set_target_properties(SquadTests PROPERTIES AUTORCC ON)
    target_link_libraries(SquadTests PRIVATE SquadUi)
    add_dependencies(SquadTests SquadLink squadctl PortableContract)
    foreach(test syncServer syncUi identity invitations membership routes server lifecycle retries ui hostUi adminCli roster memberTraffic membersUi rosterAccess nativeOffline portableInvite portableConfig portableHost
                 gameCatalog lobbyCodes gamePanel roomJoin roomApproval)
        add_test(NAME ${test} COMMAND SquadTests ${test})
        set_tests_properties(${test} PROPERTIES TIMEOUT 20
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::Core>/../plugins")
    endforeach()
endif()

include(cmake/Packaging.cmake)
