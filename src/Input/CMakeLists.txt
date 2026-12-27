add_library(sh3ds_input STATIC MockInputAdapter.cpp Luma3DSInputAdapter.cpp)
add_library(SH3DS::Input ALIAS sh3ds_input)

target_include_directories(
  sh3ds_input
  PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
)

target_link_libraries(sh3ds_input PUBLIC Kappa SH3DS::Core)

if(WIN32)
    target_link_libraries(sh3ds_input PRIVATE Ws2_32)
endif()

sh3ds_set_warnings(sh3ds_input)
sh3ds_configure_visual_studio_target(
  sh3ds_input
  "Libraries"
  BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}"
)
