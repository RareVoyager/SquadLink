# ============================================================================
# 根据编译生成的 SquadTunnel.dll 计算 SHA-256，写出 Digest.h
# 说明：仅在摘要发生变化时才覆写文件，避免触发主程序的无效重编译。
# ============================================================================
if(NOT DEFINED INPUT_FILE OR NOT DEFINED OUTPUT_FILE)
    message(FATAL_ERROR "GenDigest.cmake 需要参数 -DINPUT_FILE=... 与 -DOUTPUT_FILE=...")
endif()

if(NOT EXISTS "${INPUT_FILE}")
    message(FATAL_ERROR "未找到待计算哈希的文件: ${INPUT_FILE}")
endif()

file(SHA256 "${INPUT_FILE}" _digest_hex)
string(TOLOWER "${_digest_hex}" _digest_hex)

set(_new_content "// 由 CMake 构建期自动生成，请勿手动修改\n#pragma once\n#define TUNNEL_HASH \"${_digest_hex}\"\n")

get_filename_component(_out_dir "${OUTPUT_FILE}" DIRECTORY)
file(MAKE_DIRECTORY "${_out_dir}")

set(_need_write TRUE)
if(EXISTS "${OUTPUT_FILE}")
    file(READ "${OUTPUT_FILE}" _old_content)
    if("${_old_content}" STREQUAL "${_new_content}")
        set(_need_write FALSE)
    endif()
endif()

if(_need_write)
    file(WRITE "${OUTPUT_FILE}" "${_new_content}")
    message(STATUS "Updated Digest.h (TUNNEL_HASH=${_digest_hex})")
endif()
