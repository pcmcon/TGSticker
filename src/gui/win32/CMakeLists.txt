if(MINGW AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
    execute_process(COMMAND "${CMAKE_C_COMPILER}" -dumpspecs OUTPUT_VARIABLE gcc_specs)
    if(gcc_specs MATCHES "default-manifest[.]o")
        # 部分 MinGW GCC 自动插入清单。仅在本目标的链接搜索路径中提供自定义版本。
        set(manifest_dir "${CMAKE_CURRENT_BINARY_DIR}/manifest")
        file(MAKE_DIRECTORY "${manifest_dir}")
        add_custom_command(OUTPUT "${manifest_dir}/default-manifest.o"
            COMMAND "${CMAKE_RC_COMPILER}" -I "${CMAKE_CURRENT_SOURCE_DIR}"
                -i "${CMAKE_CURRENT_SOURCE_DIR}/resource.rc" -O coff
                -o "${manifest_dir}/default-manifest.o"
            DEPENDS resource.rc tgsticker.manifest VERBATIM)
        add_custom_target(gui_manifest DEPENDS "${manifest_dir}/default-manifest.o")
        set_property(TARGET gui_manifest PROPERTY MANIFEST_DIR "${manifest_dir}")
    endif()
endif()

# 调用方用额外参数传入正式入口或测试入口，两者复用相同的窗口、控件和线程实现。
function(add_sticker_window target)
    set(gui "${PROJECT_SOURCE_DIR}/src/gui/win32")
    add_executable(${target} ${ARGN} "${gui}/window.c" "${gui}/controls.c" "${gui}/worker.c"
        "${gui}/preview.c")
    if(TARGET gui_manifest)
        get_property(dir TARGET gui_manifest PROPERTY MANIFEST_DIR)
        add_dependencies(${target} gui_manifest)
        target_link_options(${target} PRIVATE "-B${dir}/")
        set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${dir}/default-manifest.o")
    else()
        target_sources(${target} PRIVATE "${gui}/resource.rc")
    endif()
    target_compile_definitions(${target} PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN
        COBJMACROS _WIN32_WINNT=0x0A00 WINVER=0x0A00)
    target_include_directories(${target} PRIVATE "${gui}" "${WEBP_INCLUDE_DIR}")
    target_link_libraries(${target} PRIVATE sticker_core comctl32 comdlg32 ole32
        shell32 uuid windowscodecs "${WEBP_LIBRARY}")
    if(MSVC)
        target_link_options(${target} PRIVATE /MANIFEST:NO)
    endif()
endfunction()

add_sticker_window(tgsticker-gui main.c)
set_target_properties(tgsticker-gui PROPERTIES WIN32_EXECUTABLE TRUE
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
if(MINGW)
    target_link_options(tgsticker-gui PRIVATE -municode)
endif()
install(TARGETS tgsticker-gui RUNTIME DESTINATION .)
