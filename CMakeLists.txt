cmake_minimum_required(VERSION 3.16)
project(se_lab3 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# 第三方：SQLite amalgamation（公有领域，见 third_party/sqlite3）。
add_library(sqlite3 STATIC third_party/sqlite3/sqlite3.c)
target_include_directories(sqlite3 PUBLIC third_party/sqlite3)
if(MSVC)
  target_compile_options(sqlite3 PRIVATE /W0)
else()
  target_compile_options(sqlite3 PRIVATE -w)
endif()

# 业务静态库：domain / core / repo / services / app。
file(GLOB_RECURSE SE_SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_library(se_core STATIC ${SE_SOURCES})
target_include_directories(se_core PUBLIC include)
target_link_libraries(se_core PUBLIC sqlite3)
if(MSVC)
  target_compile_options(se_core PRIVATE /W4 /utf-8)
else()
  target_compile_options(se_core PRIVATE -Wall -Wextra)
endif()

# 命令行客户端（表现层）。
add_executable(se_cli cli/main.cpp)
target_link_libraries(se_cli PRIVATE se_core)

# 单元/集成测试（自研轻量断言框架，无外部依赖）。
enable_testing()
add_executable(se_tests tests/test_main.cpp)
target_link_libraries(se_tests PRIVATE se_core)
add_test(NAME unit_tests COMMAND se_tests)
