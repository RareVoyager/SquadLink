# ============================================================================
# 构建后部署脚本：复制 wireguard.dll、许可证文件，并调用 windeployqt 部署 Qt6
# ============================================================================
foreach(_var TARGET_EXE OUTPUT_DIR SOURCE_DIR WINDEPLOYQT BUILD_CONFIG)
    if(NOT DEFINED ${_var})
        message(FATAL_ERROR "DeployRuntime.cmake 缺少必需参数: ${_var}")
    endif()
endforeach()

# 1. 复制 WireGuardNT 驱动桥接 DLL 与完整许可证清单
file(COPY_FILE
    "${SOURCE_DIR}/3rdparty/wireguard-nt/bin/x64/wireguard.dll"
    "${OUTPUT_DIR}/wireguard.dll"
    ONLY_IF_DIFFERENT
)
file(COPY_FILE
    "${SOURCE_DIR}/3rdparty/wireguard-nt/LICENSE.txt"
    "${OUTPUT_DIR}/WireGuard-LICENSE.txt"
    ONLY_IF_DIFFERENT
)
file(COPY_FILE
    "${SOURCE_DIR}/3rdparty/libsodium/LICENSE"
    "${OUTPUT_DIR}/libsodium-LICENSE.txt"
    ONLY_IF_DIFFERENT
)
file(COPY_FILE
    "${SOURCE_DIR}/LICENSE"
    "${OUTPUT_DIR}/LICENSE"
    ONLY_IF_DIFFERENT
)
foreach(_notice Qt-NOTICE.txt Qt-LGPL-3.0.txt Qt-GPL-3.0.txt)
    file(COPY_FILE
        "${SOURCE_DIR}/packaging/${_notice}"
        "${OUTPUT_DIR}/${_notice}"
        ONLY_IF_DIFFERENT
    )
endforeach()

# 2. 按当前构建配置（Debug / Release）调用 windeployqt 裁剪部署 Qt6 运行库
if("${BUILD_CONFIG}" STREQUAL "Debug")
    set(_qt_mode "--debug")
else()
    set(_qt_mode "--release")
endif()

execute_process(
    COMMAND "${WINDEPLOYQT}"
            ${_qt_mode}
            --no-compiler-runtime
            --no-translations
            --no-opengl-sw
            --no-system-d3d-compiler
            --no-system-dxc-compiler
            --no-ffmpeg
            --skip-plugin-types generic,networkinformation,tls,iconengines
            --exclude-plugins qgif,qjpeg,qsvg
            --no-patchqt
            "${TARGET_EXE}"
    RESULT_VARIABLE _deploy_rc
)
if(NOT _deploy_rc EQUAL 0)
    message(FATAL_ERROR "windeployqt 执行失败，退出码: ${_deploy_rc}")
endif()

# 3. 写入 qt.conf，确保 Qt 优先从可执行文件同目录加载插件
set(_qt_conf_content "[Paths]\nPrefix=.\n")
set(_qt_conf_path "${OUTPUT_DIR}/qt.conf")
set(_write_conf TRUE)
if(EXISTS "${_qt_conf_path}")
    file(READ "${_qt_conf_path}" _old_conf)
    if("${_old_conf}" STREQUAL "${_qt_conf_content}")
        set(_write_conf FALSE)
    endif()
endif()
if(_write_conf)
    file(WRITE "${_qt_conf_path}" "${_qt_conf_content}")
endif()
