# 手动准备可选的 TGS 静态依赖。普通配置和关闭动画的构建均不访问网络。
cmake_minimum_required(VERSION 3.20)
set(rev ea06d2f29ba01b8d06c00a838d107f5e484ae59b)
set(hash a89e071a3455ccbf8f61af67aad0657259ae9aabdf3afe3a0670954370cdd37a)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/../build-deps" ABSOLUTE)
set(src "${root}/rlottie-${rev}")
set(archive "${src}.tar.gz")
set(prefix "${root}/rlottie-prefix")
set(build "${root}/rlottie-build")
file(MAKE_DIRECTORY "${root}")
if(NOT EXISTS "${archive}")
    file(DOWNLOAD "https://codeload.github.com/Samsung/rlottie/tar.gz/${rev}"
        "${archive}" EXPECTED_HASH SHA256=${hash} TLS_VERIFY ON)
endif()
file(SHA256 "${archive}" actual)
if(NOT actual STREQUAL hash)
    message(FATAL_ERROR "rlottie archive checksum mismatch: ${archive}")
endif()
file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${root}")

# 只修改从固定压缩包解出的构建副本。静态链接无需导入导出符号或 MSVC /MT。
# 替换前先检查原文。若更新上游后匹配失败，就停止构建，避免悄悄漏掉适配。
function(replace_text path old new)
    file(READ "${src}/${path}" content)
    string(FIND "${content}" "${old}" pos)
    if(pos EQUAL -1)
        message(FATAL_ERROR "rlottie source changed: ${path}")
    endif()
    string(REPLACE "${old}" "${new}" content "${content}")
    file(WRITE "${src}/${path}" "${content}")
endfunction()
replace_text(CMakeLists.txt "VERSION 3.3 " "VERSION 3.10 ")
replace_text(CMakeLists.txt "if (WIN32 AND NOT BUILD_SHARED_LIBS)" "if(FALSE)")
replace_text(CMakeLists.txt "Shlwapi.lib" "shlwapi")
replace_text(CMakeLists.txt "add_subdirectory(example)" "")
foreach(path inc/rlottie.h inc/rlottiecommon.h)
    replace_text(${path} "__declspec(dllimport)" "")
endforeach()
# Telegram 矢量贴纸无需图像资源。禁止渲染器读取文件或解码内嵌图片。
replace_text(src/vector/CMakeLists.txt "add_subdirectory(stb)" "")
replace_text(src/vector/CMakeLists.txt [["${CMAKE_CURRENT_LIST_DIR}/vimageloader.cpp"]] "")
replace_text(src/lottie/lottiemodel.cpp "mBitmap = VImageLoader::instance().load(path.c_str());" "return;")
replace_text(src/lottie/lottiemodel.cpp "mBitmap = VImageLoader::instance().load(data.c_str(), data.length());" "return;")

execute_process(COMMAND "${CMAKE_COMMAND}" -S "${src}" -B "${build}" -G Ninja
    -DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=${prefix}" -DLIB_INSTALL_DIR=lib
    -DBUILD_SHARED_LIBS=OFF -DLOTTIE_MODULE=OFF -DLOTTIE_THREAD=OFF -DLOTTIE_CACHE=OFF
    -DCMAKE_EXPORT_NO_PACKAGE_REGISTRY=ON COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${build}" -j 6 COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_COMMAND}" --install "${build}" COMMAND_ERROR_IS_FATAL ANY)
file(COPY "${src}/licenses/" "${src}/COPYING" DESTINATION "${prefix}/licenses/rlottie")
# MIT 声明引用 AUTHORS。插值实现受 MPL 2.0 约束，交付同一构建副本的源文件。
file(COPY "${src}/AUTHORS" DESTINATION "${prefix}/licenses/rlottie")
file(COPY "${src}/src/vector/vinterpolator.cpp" "${src}/src/vector/vinterpolator.h"
     DESTINATION "${prefix}/licenses/rlottie/src/vector")
