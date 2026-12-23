cmake_minimum_required(VERSION 3.20)
project(TGSticker VERSION 0.6.2 LANGUAGES C)

option(TG_BUILD_GUI "Build the Win32 GUI" OFF)
option(TG_ENABLE_ANIMATION "Enable animation conversion" OFF)
option(TG_ENABLE_TGS "Enable isolated TGS rendering (requires animation)" OFF)
include(CTest)
if(TG_ENABLE_TGS AND NOT TG_ENABLE_ANIMATION)
    message(FATAL_ERROR "TG_ENABLE_TGS requires TG_ENABLE_ANIMATION=ON")
endif()

if(TG_BUILD_GUI AND NOT WIN32)
    message(FATAL_ERROR "TG_BUILD_GUI requires Windows. Build the CLI with TG_BUILD_GUI=OFF.")
endif()

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:C>:/W4> $<$<COMPILE_LANGUAGE:C>:/utf-8>)
else()
    add_compile_options("$<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra;-Wpedantic>")
endif()

if(WIN32)
    list(PREPEND CMAKE_PREFIX_PATH "${PROJECT_SOURCE_DIR}/build-deps/prefix")
    # Windows 下 zlib 1.4 的静态库名带 s，旧版 FindZLIB 不认识它。
    find_library(ZLIB_LIBRARY NAMES zs libzs PATHS "${PROJECT_SOURCE_DIR}/build-deps/prefix/lib" NO_DEFAULT_PATH)
endif()
find_package(CURL 7.62 REQUIRED)
find_path(CJSON_INCLUDE_DIR cJSON.h PATH_SUFFIXES cjson REQUIRED)
find_library(CJSON_LIBRARY NAMES cjson REQUIRED)
find_package(PNG 1.6 REQUIRED)
find_path(WEBP_INCLUDE_DIR webp/decode.h REQUIRED)
find_library(WEBP_LIBRARY NAMES webpdecoder webp REQUIRED)

# 先把业务代码编成静态库。CLI、GUI 和核心测试分别链接它，无需互相启动。
add_library(sticker_core STATIC src/core/link.c src/core/selection.c
    src/core/config.c src/core/http.c src/core/telegram.c src/core/download.c
    src/core/convert.c src/core/png.c src/platform/files.c)
if(TG_ENABLE_ANIMATION)
    target_sources(sticker_core PRIVATE src/core/webm.c src/platform/process.c)
    target_compile_definitions(sticker_core PUBLIC TG_ENABLE_ANIMATION=1)
endif()
if(TG_ENABLE_TGS)
    # 只有静态渲染器需要 C++ 链接器，项目自有源文件仍以 C17 编译。
    # 只有渲染器要链接 rlottie 的 C++ 运行库。关闭 TGS 时不探测 C++ 编译器。
    enable_language(CXX)
    find_package(ZLIB REQUIRED)
    set(TG_RLOTTIE_ROOT "${PROJECT_SOURCE_DIR}/build-deps/rlottie-prefix" CACHE PATH
        "Static rlottie prepared with cmake -P cmake/rlottie.cmake")
    find_path(TG_RLOTTIE_INCLUDE rlottie_capi.h PATHS "${TG_RLOTTIE_ROOT}/include" NO_DEFAULT_PATH REQUIRED)
    find_library(TG_RLOTTIE_LIB rlottie PATHS "${TG_RLOTTIE_ROOT}/lib" NO_DEFAULT_PATH REQUIRED)
    add_executable(tg-render src/render/main.c)
    set_target_properties(tg-render PROPERTIES LINKER_LANGUAGE CXX)
    target_include_directories(tg-render SYSTEM PRIVATE "${TG_RLOTTIE_INCLUDE}")
    target_link_libraries(tg-render PRIVATE "${TG_RLOTTIE_LIB}")
    if(WIN32)
        target_link_libraries(tg-render PRIVATE shlwapi)
    endif()
    if(MINGW)
        target_link_options(tg-render PRIVATE -static)
    endif()
    target_sources(sticker_core PRIVATE src/core/tgs.c)
    target_compile_definitions(sticker_core PUBLIC TG_ENABLE_TGS=1)
    target_link_libraries(sticker_core PRIVATE ZLIB::ZLIB)
    add_dependencies(sticker_core tg-render)
    install(TARGETS tg-render RUNTIME DESTINATION .)
    # 明确列出发行材料，防止旧缓存缺少 MPL 对应源码时仍生成看似完整的包。
    set(rlottie_notices "${TG_RLOTTIE_ROOT}/licenses/rlottie")
    foreach(notice AUTHORS COPYING COPYING.MIT COPYING.FTL COPYING.MPL COPYING.PIX
                   COPYING.RPD COPYING.SKIA COPYING.STB)
        install(FILES "${rlottie_notices}/${notice}" DESTINATION licenses/rlottie)
    endforeach()
    install(FILES "${rlottie_notices}/src/vector/vinterpolator.cpp"
                  "${rlottie_notices}/src/vector/vinterpolator.h"
            DESTINATION licenses/rlottie/src/vector)
    install(FILES licenses/miniz.txt licenses/zip-unlicense.txt DESTINATION licenses/rlottie)
endif()
# PUBLIC 让链接核心库的目标也能找到公共头文件。下方 PRIVATE 路径只供库内部编译使用。
target_include_directories(sticker_core PUBLIC include)
target_include_directories(sticker_core PRIVATE "${CJSON_INCLUDE_DIR}" "${WEBP_INCLUDE_DIR}")
target_link_libraries(sticker_core PRIVATE CURL::libcurl "${CJSON_LIBRARY}" PNG::PNG "${WEBP_LIBRARY}")
if(NOT WIN32)
    target_link_libraries(sticker_core PRIVATE m)
endif()

# 复用同一组入口源码创建正式 CLI 和回环测试程序，测试专用设置留在 tests 目录。
function(add_cli target)
    add_executable(${target} "${PROJECT_SOURCE_DIR}/src/cli/main.c"
        "${PROJECT_SOURCE_DIR}/src/cli/args.c")
    target_link_libraries(${target} PRIVATE sticker_core)
    target_compile_definitions(${target} PRIVATE TG_VERSION="${PROJECT_VERSION}-dev")
    if(WIN32)
        target_sources(${target} PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/windows.c")
        if(MINGW)
            target_link_options(${target} PRIVATE -municode)
        endif()
    endif()
endfunction()
add_cli(tgsticker)

if(TG_BUILD_GUI)
    enable_language(RC)
    add_subdirectory(src/gui/win32)
endif()

install(TARGETS tgsticker RUNTIME DESTINATION .)
install(FILES config.example.json README.md LICENSE THIRD_PARTY_NOTICES.md DESTINATION .)
if(WIN32 AND EXISTS "${PROJECT_SOURCE_DIR}/build-deps/prefix")
    foreach(notice curl cJSON libpng zlib libwebp libwebp-patents)
        install(FILES "build-deps/prefix/licenses/${notice}.txt" DESTINATION licenses)
    endforeach()
endif()
if(MINGW)
    install(FILES licenses/mingw-w64-runtime.txt licenses/winpthreads.txt
                  licenses/gcc-exception.txt licenses/gpl-3.0.txt DESTINATION licenses)
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
