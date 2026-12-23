cmake_minimum_required(VERSION 3.20)
if(NOT WIN32)
    message(FATAL_ERROR "Use system libcurl, cJSON, WebP, PNG and zlib development packages on Unix.")
endif()

set(root "${CMAKE_CURRENT_LIST_DIR}/../build-deps")
file(MAKE_DIRECTORY "${root}")
# 本地缓存也必须核对摘要。文件同名并不保证它来自预期版本或已下载完整。
function(unpack archive url sha256)
    set(path "${root}/${archive}")
    if(NOT EXISTS "${path}")
        file(DOWNLOAD "${url}" "${path}" TLS_VERIFY ON EXPECTED_HASH SHA256=${sha256} SHOW_PROGRESS)
    endif()
    file(SHA256 "${path}" actual)
    if(NOT actual STREQUAL sha256)
        message(FATAL_ERROR "Unexpected SHA-256: ${archive}")
    endif()
    file(ARCHIVE_EXTRACT INPUT "${path}" DESTINATION "${root}")
endfunction()

unpack(curl-8.24.0.tar.xz https://curl.se/download/curl-8.24.0.tar.xz
    fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174)
unpack(cJSON-1.7.19.tar.gz https://codeload.github.com/DaveGamble/cJSON/tar.gz/refs/tags/v1.7.19
    7fa616e3046edfa7a28a32d5f9eacfd23f92900fe1f8ccd988c1662f30454562)
unpack(zlib-1.4.tar.gz https://codeload.github.com/madler/zlib/tar.gz/refs/tags/v1.4
    4331355048e286908260fdbeaa0b8cf75ceaf2907c75855a093a6487c7032aaa)
unpack(libpng-1.6.59.tar.gz https://codeload.github.com/pnggroup/libpng/tar.gz/refs/tags/v1.6.59
    2540302a1844ad2b2b501977abecfa850f265f97b78f065a712ab4074a89f5b5)
unpack(libwebp-1.6.0.tar.gz https://codeload.github.com/webmproject/libwebp/tar.gz/refs/tags/v1.6.0
    93a852c2b3efafee3723efd4636de855b46f9fe1efddd607e1f42f60fc8f2136)

# 每个依赖有独立的构建目录，共享安装前缀。顶层项目只需查找安装后的头文件和库。
function(build_dependency name)
    execute_process(COMMAND "${CMAKE_COMMAND}" -S "${root}/${name}" -B "${root}/${name}-build"
        -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=${root}/prefix"
        -DBUILD_SHARED_LIBS=OFF ${ARGN} COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${root}/${name}-build" --parallel 8
        --target install COMMAND_ERROR_IS_FATAL ANY)
endfunction()

set(protocols)
foreach(protocol IN ITEMS DICT FILE FTP GOPHER IMAP IPFS LDAP MQTT POP3 RTSP SMTP TELNET TFTP WEBSOCKETS)
    list(APPEND protocols "-DCURL_DISABLE_${protocol}=ON")
endforeach()
build_dependency(curl-8.24.0 ${protocols}
    -DBUILD_TESTING=OFF -DBUILD_CURL_EXE=OFF -DBUILD_LIBCURL_DOCS=OFF -DENABLE_CURL_MANUAL=OFF
    -DBUILD_STATIC_LIBS=ON -DCURL_USE_SCHANNEL=ON -DCURL_USE_OPENSSL=OFF
    -DCURL_USE_LIBSSH2=OFF -DCURL_USE_LIBPSL=OFF -DUSE_NGHTTP2=OFF
    -DCURL_ZLIB=OFF -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF)
build_dependency(cJSON-1.7.19 -DCMAKE_POLICY_VERSION_MINIMUM=3.5
    -DENABLE_CJSON_TEST=OFF -DENABLE_CUSTOM_COMPILER_FLAGS=OFF)
build_dependency(zlib-1.4 -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_TESTING=OFF)
find_file(zlib_archive NAMES libzs.a libzs.lib PATHS "${root}/prefix/lib" NO_DEFAULT_PATH REQUIRED)
build_dependency(libpng-1.6.59 "-DZLIB_ROOT=${root}/prefix"
    "-DZLIB_LIBRARY=${zlib_archive}" -DPNG_SHARED=OFF -DPNG_TESTS=OFF -DPNG_TOOLS=OFF)
set(webp_options)
foreach(tool IN ITEMS ANIM_UTILS CWEBP DWEBP GIF2WEBP IMG2WEBP VWEBP WEBPINFO LIBWEBPMUX WEBPMUX EXTRAS)
    list(APPEND webp_options "-DWEBP_BUILD_${tool}=OFF")
endforeach()
build_dependency(libwebp-1.6.0 ${webp_options} -DWEBP_USE_THREAD=OFF)
file(MAKE_DIRECTORY "${root}/prefix/licenses")
configure_file("${root}/curl-8.24.0/COPYING" "${root}/prefix/licenses/curl.txt" COPYONLY)
configure_file("${root}/cJSON-1.7.19/LICENSE" "${root}/prefix/licenses/cJSON.txt" COPYONLY)
configure_file("${root}/zlib-1.4/LICENSE" "${root}/prefix/licenses/zlib.txt" COPYONLY)
configure_file("${root}/libpng-1.6.59/LICENSE" "${root}/prefix/licenses/libpng.txt" COPYONLY)
configure_file("${root}/libwebp-1.6.0/COPYING" "${root}/prefix/licenses/libwebp.txt" COPYONLY)
configure_file("${root}/libwebp-1.6.0/PATENTS" "${root}/prefix/licenses/libwebp-patents.txt" COPYONLY)
