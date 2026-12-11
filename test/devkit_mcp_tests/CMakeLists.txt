add_renodx_runtime_executable(devkit_mcp_tests tests.cpp)
add_dependencies(renodx_test_suites devkit_mcp_tests)
target_include_directories(devkit_mcp_tests SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/external/json/include)

add_test(NAME devkit_mcp_tests COMMAND devkit_mcp_tests)
set_tests_properties(devkit_mcp_tests PROPERTIES
  LABELS "devkit;mcp;unit"
  TIMEOUT 30
)
