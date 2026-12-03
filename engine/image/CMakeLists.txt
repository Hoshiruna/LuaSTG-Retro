# Image

set(lib_name "Core.Image")

file(GLOB_RECURSE
    lib_src
    RELATIVE ${CMAKE_CURRENT_LIST_DIR}
    core/*.hpp
    core/*.cpp
    backend/*.hpp
    backend/*.cpp
)
if (NOT WIN32)
    list(REMOVE_ITEM lib_src
        backend/WicImage.cpp backend/WicImage.hpp
        backend/WicImageFactory.cpp backend/WicImageFactory.hpp
    )
endif ()
source_group(TREE ${CMAKE_CURRENT_LIST_DIR} FILES ${lib_src})

add_library(${lib_name})
luastg_target_common_options(${lib_name})
luastg_target_more_warning(${lib_name})
target_include_directories(${lib_name} PUBLIC .)
target_sources(${lib_name} PRIVATE ${lib_src})
target_link_libraries(${lib_name} PUBLIC
    Core.ReferenceCounted
    Core.Logging
    Core.FileSystem
    Core.Math
    libqoi
)
if (NOT WIN32)
    target_link_libraries(${lib_name} PRIVATE luastg_directxmath_headers)
endif ()
if (LUASTG_IMAGE_JPEG_ENABLE)
    target_compile_definitions(${lib_name} PUBLIC LUASTG_IMAGE_JPEG_ENABLE)
    target_link_libraries(${lib_name} PUBLIC libjpeg-turbo::turbojpeg-static)
endif ()
if (LUASTG_IMAGE_PNG_ENABLE)
    target_compile_definitions(${lib_name} PUBLIC LUASTG_IMAGE_PNG_ENABLE)
    target_link_libraries(${lib_name} PUBLIC PNG::png_static)
endif ()
if (LUASTG_IMAGE_WEBP_ENABLE)
    target_compile_definitions(${lib_name} PUBLIC LUASTG_IMAGE_WEBP_ENABLE)
    target_link_libraries(${lib_name} PUBLIC WebP::webp)
endif ()
if (LUASTG_IMAGE_STB_ENABLE)
    target_compile_definitions(${lib_name} PUBLIC LUASTG_IMAGE_STB_ENABLE)
    target_link_libraries(${lib_name} PUBLIC nothings_stb)
endif ()
if (WIN32 AND LUASTG_IMAGE_WINDOWS_IMAGING_COMPONENT_ENABLE)
    target_compile_definitions(${lib_name} PUBLIC LUASTG_IMAGE_WINDOWS_IMAGING_COMPONENT_ENABLE)
    target_link_libraries(${lib_name} PUBLIC win32 windowscodecs.lib)
endif ()

set_target_properties(${lib_name} PROPERTIES FOLDER engine)

# Image Test

if (LUASTG_BUILD_TESTS)
    set(test_name "Core.Image.Test")

    add_executable(${test_name})
    luastg_target_common_options(${test_name})
    luastg_target_more_warning(${test_name})
    target_compile_features(${test_name} PRIVATE cxx_std_23)
    target_sources(${test_name} PRIVATE test/test.cpp)
    target_link_libraries(${test_name} PRIVATE ${lib_name} GTest::gtest_main)
    if (NOT WIN32)
        target_link_libraries(${test_name} PRIVATE luastg_directxmath_headers)
    endif ()

    set_target_properties(${test_name} PROPERTIES FOLDER engine/test)
endif ()
