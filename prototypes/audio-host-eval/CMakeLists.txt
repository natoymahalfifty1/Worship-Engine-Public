cmake_minimum_required(VERSION 3.20)
project(InPraiseAudioHostPrototype LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(prototype_audio_bridge STATIC
    src/cpp/PrototypeAudioBridge.cpp
)

target_include_directories(prototype_audio_bridge PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/cpp
)

enable_testing()

add_executable(prototype_bridge_tests
    tests/PrototypeAudioBridgeTests.cpp
)

target_link_libraries(prototype_bridge_tests PRIVATE
    prototype_audio_bridge
)

add_test(NAME prototype_bridge_tests COMMAND prototype_bridge_tests)
