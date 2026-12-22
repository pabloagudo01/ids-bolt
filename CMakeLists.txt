cmake_minimum_required(VERSION 3.16)
project(idsbolt VERSION 1.1.0 LANGUAGES CXX)

# IDS-Bolt native CLI: C++17, zero third-party dependencies, compatible with MSVC, GCC and Clang.
add_executable(idsbolt src/main.cpp)
target_include_directories(idsbolt PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(idsbolt PRIVATE cxx_std_17)
set_target_properties(idsbolt PROPERTIES
  CXX_EXTENSIONS OFF
  OUTPUT_NAME "idsbolt"
)
if(MSVC)
  target_compile_options(idsbolt PRIVATE /O2 /W3 /EHsc)
  target_compile_definitions(idsbolt PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
  target_compile_options(idsbolt PRIVATE -O3 -Wall -Wextra)
endif()

include(GNUInstallDirs)
install(TARGETS idsbolt RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

enable_testing()
add_test(NAME idsbolt_version COMMAND idsbolt version)
