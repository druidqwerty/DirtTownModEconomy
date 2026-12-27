cmake_minimum_required(VERSION 3.20)
project(dirttown_mod_economy LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Static MSVC runtime (/MT) so VERSION.dll has zero VC++ redistributable dependencies.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Enforce strictly KERNEL32.dll-only imports at link time (no user32/shell32/advapi32/ole32).
if(MSVC)
    set(CMAKE_C_STANDARD_LIBRARIES "kernel32.lib" CACHE STRING "" FORCE)
    set(CMAKE_CXX_STANDARD_LIBRARIES "kernel32.lib" CACHE STRING "" FORCE)
endif()

# Third-party: MinHook (static)
if(NOT TARGET minhook)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    add_subdirectory(third_party/minhook)
    if(TARGET minhook AND MSVC)
        target_compile_options(minhook PRIVATE /W0)
    endif()
endif()

# Native VERSION.dll proxy + Dirt Town mod economy hooks
add_library(VERSION SHARED
    src/version_proxy.cpp
    src/logger.cpp
    src/config.cpp
    src/ledger.cpp
    src/profile_store.cpp
    src/sync_codec.cpp
    src/aob.cpp
    src/economy_ui.cpp
    src/economy_features.cpp
    src/hooks.cpp
    src/dllmain.cpp
)
set_target_properties(VERSION PROPERTIES
    PREFIX ""
    OUTPUT_NAME "VERSION"
    SUFFIX ".dll"
)
target_include_directories(VERSION PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_compile_definitions(VERSION PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
)
if(MSVC)
    target_compile_options(VERSION PRIVATE /W4 /WX /utf-8)
endif()
target_link_libraries(VERSION PRIVATE minhook)

# Offline unit + PE/AOB verification test suite
add_executable(test_mod_economy
    tests/test_mod_economy.cpp
    src/logger.cpp
    src/config.cpp
    src/ledger.cpp
    src/profile_store.cpp
    src/sync_codec.cpp
    src/economy_ui.cpp
    src/aob.cpp
)
target_include_directories(test_mod_economy PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_compile_definitions(test_mod_economy PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
)
if(MSVC)
    target_compile_options(test_mod_economy PRIVATE /W4 /WX /utf-8)
endif()

enable_testing()
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/test-temp")
add_test(NAME economy_offline COMMAND test_mod_economy $<TARGET_FILE:VERSION>
    --skip-game-exe "${CMAKE_CURRENT_SOURCE_DIR}/config/mod_shop_prices.toml")
set_tests_properties(economy_offline PROPERTIES ENVIRONMENT
    "TMP=${CMAKE_CURRENT_BINARY_DIR}/test-temp;TEMP=${CMAKE_CURRENT_BINARY_DIR}/test-temp")
