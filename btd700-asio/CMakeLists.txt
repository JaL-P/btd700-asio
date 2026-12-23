cmake_minimum_required(VERSION 3.24)
project(btd700_asio LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(sdk "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/asiosdk/ASIOSDK")
if(NOT EXISTS "${sdk}")
  set(sdk "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/asiosdk/ASIOSDK")
endif()
set(ASIOSDK_DIR "${sdk}" CACHE PATH "Steinberg ASIO SDK root")
if(NOT EXISTS "${ASIOSDK_DIR}/common/iasiodrv.h")
  message(FATAL_ERROR "ASIO SDK headers not found. Set ASIOSDK_DIR to the SDK root.")
endif()

add_library(btdcore STATIC
  src/config.cpp src/log.cpp src/endpoints.cpp src/wasapi.cpp
  src/engine.cpp src/worker.cpp src/driver.cpp src/panel.cpp src/dongle.cpp src/status.cpp)
target_include_directories(btdcore PUBLIC src)
target_include_directories(btdcore SYSTEM PUBLIC "${ASIOSDK_DIR}/common")
target_compile_definitions(btdcore PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
target_compile_options(btdcore PUBLIC $<$<COMPILE_LANGUAGE:CXX>:/W4 /permissive- /utf-8 /EHsc>)
target_link_libraries(btdcore PUBLIC ole32 avrt winmm advapi32 user32 shell32 uuid mincore hid setupapi comctl32 uxtheme version windowscodecs)

add_library(btd700_asio SHARED src/dllmain.cpp src/btd700_asio.def src/panel.rc)
# The logo is used straight from the SDK.
target_include_directories(btd700_asio PRIVATE "${ASIOSDK_DIR}/Steinberg ASIO Logo Artwork")
target_link_libraries(btd700_asio PRIVATE btdcore)

add_executable(btd700_panel WIN32 src/panel_app.cpp)
target_include_directories(btd700_panel PRIVATE src)
target_include_directories(btd700_panel SYSTEM PRIVATE "${ASIOSDK_DIR}/common")
target_compile_definitions(btd700_panel PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
target_compile_options(btd700_panel PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4 /permissive- /utf-8 /EHsc>)
target_link_libraries(btd700_panel PRIVATE ole32 user32)

add_executable(asio_test_host test/asio_test_host.cpp)
target_link_libraries(asio_test_host PRIVATE btdcore)

add_executable(unit test/unit.cpp)
target_link_libraries(unit PRIVATE btdcore)
enable_testing()
add_test(NAME unit COMMAND unit)
