cmake_minimum_required(VERSION 3.15)
project(MOHextech LANGUAGES CXX)

add_library(hex_core STATIC
    src/hex/catalog/Catalog.cpp
    src/hex/core/CardSession.cpp
    src/hex/acquisition/Acquisition.cpp
    src/hex/draft/Draft.cpp
    src/hex/effects/Effects.cpp
    src/hex/save/SaveCodec.cpp
    src/hex/world/FactsTracker.cpp)
target_include_directories(hex_core PUBLIC src)
target_compile_features(hex_core PUBLIC cxx_std_17)
set_target_properties(hex_core PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(hex_core PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(hex_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(hex_tests tests/hex/SessionTests.cpp)
    target_link_libraries(hex_tests PRIVATE hex_core)
    if(MSVC)
        target_compile_options(hex_tests PRIVATE /W4 /permissive- /utf-8)
    endif()
    configure_file(config/HEXCore.ini HEXCore.ini COPYONLY)
    foreach(suite catalog timeline draft effects general draftops worldfacts save replay integration runtime panel display)
        add_test(NAME hex_${suite} COMMAND hex_tests ${suite} HEXCore.ini)
    endforeach()
endif()
