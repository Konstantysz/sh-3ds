find_package(GTest REQUIRED)
include(GoogleTest)

# sh3ds_add_test(NAME SOURCE MODULE TYPE)
#   MODULE — nazwa modułu: Core, Input, Capture, FSM, Vision, Strategy, Pipeline
#   TYPE   — "unit" lub "integration"
function(sh3ds_add_test test_name test_source module_name test_type)
  add_executable(${test_name} ${test_source})
  target_link_libraries(
    ${test_name}
    PRIVATE
      GTest::gtest
      GTest::gtest_main
  )
  sh3ds_set_warnings(${test_name})

  if(test_type STREQUAL "integration")
    set(_folder "Tests/Integration/${module_name}")
  else()
    set(_folder "Tests/Unit/${module_name}")
  endif()
  sh3ds_configure_visual_studio_target(
    ${test_name}
    "${_folder}"
    BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}"
  )

  gtest_discover_tests(${test_name} PROPERTIES LABELS "${test_type};${module_name}")
endfunction()

# Unit tests per module
add_subdirectory(unit/Core)
add_subdirectory(unit/Input)
add_subdirectory(unit/Capture)
add_subdirectory(unit/FSM)
add_subdirectory(unit/Vision)
add_subdirectory(unit/Strategy)
add_subdirectory(unit/Pipeline)

# Integration tests
add_subdirectory(integration)
