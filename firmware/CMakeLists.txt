cmake_minimum_required(VERSION 3.16)
set(IDF_TARGET "esp32s3" CACHE STRING "ES3C28P / ES3N28P")
if(NOT IDF_TARGET STREQUAL "esp32s3")
    message(FATAL_ERROR "This PCB requires ESP32-S3")
endif()
if(NOT PYTHON)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(PYTHON "${Python3_EXECUTABLE}")
endif()
execute_process(
    COMMAND "${PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/../tools/firmware-build/firmware_version.py"
    OUTPUT_VARIABLE PROJECT_VER OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE version_result)
if(NOT version_result EQUAL 0)
    message(FATAL_ERROR "Cannot resolve firmware version. Set MLX_VERSION=X.Y.Z")
endif()
if(NOT EXTRA_COMPONENT_DIRS)
    set(EXTRA_COMPONENT_DIRS "src")
endif()
set(COMPONENTS src)
# PlatformIO generates this component to discover the C, C++ and ASM build flags.
if(EXISTS "$ENV{IDF_PATH}/components/__pio_env/CMakeLists.txt")
    list(APPEND COMPONENTS __pio_env)
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(mlx90642_es3x28p)

# Use lwIP's per-connection hook because the IDF menu caps the pbuf limit at 12.
idf_component_get_property(lwip_lib lwip COMPONENT_LIB)
target_compile_options(${lwip_lib} PRIVATE "-include${CMAKE_CURRENT_SOURCE_DIR}/src/lwip_limits.h")
