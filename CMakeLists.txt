cmake_minimum_required(VERSION 3.16)
project(Backrooms LANGUAGES C CXX)

set(deps_dir "${CMAKE_CURRENT_BINARY_DIR}/dependencies")
file(MAKE_DIRECTORY "${deps_dir}")

foreach(archive IN ITEMS glad glfw-3.4 glm-0.9.8.5)
    set(archive_path "${CMAKE_CURRENT_SOURCE_DIR}/${archive}.zip")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${archive_path}")
    file(SHA256 "${archive_path}" archive_hash)
    set(extract_dir "${deps_dir}/${archive}-${archive_hash}")
    if(NOT EXISTS "${extract_dir}/.complete")
        file(MAKE_DIRECTORY "${extract_dir}")
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E tar xf "${archive_path}"
            WORKING_DIRECTORY "${extract_dir}"
            RESULT_VARIABLE extract_result
        )
        if(NOT extract_result STREQUAL "0")
            message(FATAL_ERROR "Could not extract ${archive}.zip")
        endif()
        file(WRITE "${extract_dir}/.complete" "")
    endif()
    set("${archive}_dir" "${extract_dir}")
endforeach()

set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "Build GLFW examples")
set(GLFW_BUILD_TESTS OFF CACHE BOOL "Build GLFW tests")
set(GLFW_BUILD_DOCS OFF CACHE BOOL "Build GLFW documentation")
set(GLFW_INSTALL OFF CACHE BOOL "Install GLFW")
add_subdirectory("${glfw-3.4_dir}/glfw-3.4" "${deps_dir}/glfw-build")

add_library(glad STATIC "${glad_dir}/src/glad.c")
target_include_directories(glad PUBLIC "${glad_dir}/include")

add_executable(Backrooms main.cpp)
target_compile_features(Backrooms PRIVATE cxx_std_17)
target_include_directories(Backrooms PRIVATE
    "${glm-0.9.8.5_dir}/glm"
    "${CMAKE_CURRENT_SOURCE_DIR}/头文件"
)
target_link_libraries(Backrooms PRIVATE glad glfw)
set_target_properties(Backrooms PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/bin>"
)
foreach(shader IN ITEMS layout.vert layout.frag)
    configure_file("shaders/${shader}" "bin/shaders/${shader}" COPYONLY)
endforeach()
