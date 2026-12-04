# minizip-ng

CPMAddPackage(
    NAME minizip_ng
    VERSION 4.2.2
    GITHUB_REPOSITORY zlib-ng/minizip-ng
    GIT_TAG 4.2.2
    DOWNLOAD_ONLY YES
)

if (NOT minizip_ng_ADDED)
    message(FATAL_ERROR "minizip-ng is requied")
endif ()

# prepare

set(zlib_ng_install_directory ${CMAKE_BINARY_DIR}/install/$<CONFIG>)
set(zlib_ng_library_file ${zlib_ng_install_directory}/lib/${zlib_ng_library_name})

set(minizip_ng_source_directory  ${minizip_ng_SOURCE_DIR})
set(minizip_ng_build_directory   ${CMAKE_BINARY_DIR}/build/minizip_ng/$<CONFIG>)
set(minizip_ng_install_directory ${CMAKE_BINARY_DIR}/install/$<CONFIG>)
set(minizip_ng_library_file      ${minizip_ng_install_directory}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}minizip-ng${CMAKE_STATIC_LIBRARY_SUFFIX})

luastg_cmake_external_build_prepare_directories(include/minizip-ng)

# external cmake build

add_custom_command(
    OUTPUT ${minizip_ng_library_file}
    COMMAND echo ${CMAKE_GENERATOR} ${CMAKE_GENERATOR_PLATFORM} ${CMAKE_GENERATOR_TOOLSET} $<CONFIG>
    COMMAND ${CMAKE_COMMAND}
        # basic
        -S ${minizip_ng_source_directory}
        -B ${minizip_ng_build_directory}
        # generator
        ${LUASTG_CMAKE_EXTERNAL_BUILD_GENERATOR_OPTIONS}
        # msvc runtime library
        # install
        -DCMAKE_INSTALL_PREFIX=${minizip_ng_install_directory}
        # Windows 10 baseline and UTF-8 source files
        # options
        -DMZ_COMPAT=OFF
        -DMZ_BZIP2=OFF
        -DMZ_LZMA=OFF
        -DMZ_PPMD=OFF
        -DMZ_ZSTD=OFF
        -DMZ_FETCH_LIBS=OFF
        -DMZ_ZLIB_FLAVOR=zlib-ng
        -DZLIB-NG_INCLUDE_DIRS=${zlib_ng_install_directory}/include  # stupid mechanism 
        -DZLIB-NG_LIBRARY=${zlib_ng_library_file}                    # stupid mechanism
    COMMAND ${CMAKE_COMMAND}
        --build ${minizip_ng_build_directory}
        --config $<CONFIG>
    COMMAND ${CMAKE_COMMAND}
        --install ${minizip_ng_build_directory}
        --config $<CONFIG>
        --prefix ${minizip_ng_install_directory}
    VERBATIM
)
add_custom_target(minizip_ng_build ALL
    DEPENDS ${minizip_ng_library_file}
)
add_dependencies(minizip_ng_build zlib_ng_build)
set_target_properties(minizip_ng_build PROPERTIES FOLDER external/minizip_ng)

# external cmake build clean

add_custom_target(minizip_ng_clean
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${minizip_ng_build_directory}
    COMMAND ${CMAKE_COMMAND} -E rm -f  ${minizip_ng_library_file}
    VERBATIM
)
set_target_properties(minizip_ng_clean PROPERTIES FOLDER external/minizip_ng)

# import

add_library(minizip_ng STATIC IMPORTED GLOBAL)
target_include_directories(minizip_ng
INTERFACE
    ${minizip_ng_install_directory}/include
    ${minizip_ng_install_directory}/include/minizip-ng
)
set_target_properties(minizip_ng PROPERTIES
    IMPORTED_LOCATION       ${CMAKE_BINARY_DIR}/install/Release/lib/${CMAKE_STATIC_LIBRARY_PREFIX}minizip-ng${CMAKE_STATIC_LIBRARY_SUFFIX}
    IMPORTED_LOCATION_DEBUG ${CMAKE_BINARY_DIR}/install/Debug/lib/${CMAKE_STATIC_LIBRARY_PREFIX}minizip-ng${CMAKE_STATIC_LIBRARY_SUFFIX}
)
target_link_libraries(minizip_ng INTERFACE
    zlib-ng::zlibstatic
    $<$<PLATFORM_ID:Windows>:bcrypt>
)
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(OpenSSL REQUIRED COMPONENTS Crypto)
    target_link_libraries(minizip_ng INTERFACE OpenSSL::Crypto)
endif ()
if (APPLE)
    find_package(Iconv REQUIRED)
    target_link_libraries(minizip_ng INTERFACE compression Iconv::Iconv)
endif ()
add_dependencies(minizip_ng minizip_ng_build)
