cmake_minimum_required(VERSION 3.25)
project(XboxBvhCompat LANGUAGES CXX)
if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "The XboxBvhBuilder public ABI requires MSVC x64")
endif()
add_library(XboxBvhCompat SHARED compat.cpp ../NativeDXR/native_dxr.cpp exports.def)
target_compile_features(XboxBvhCompat PRIVATE cxx_std_17)
target_compile_definitions(XboxBvhCompat PRIVATE NATIVE_DXR_STATIC)
target_include_directories(XboxBvhCompat BEFORE PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/../DirectX12-1.620.2/agility-sdk/build/native/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/../NativeDXR"
  "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(XboxBvhCompat PRIVATE d3d12)
set_target_properties(XboxBvhCompat PROPERTIES OUTPUT_NAME PcBvhBuilder)
install(FILES "$<TARGET_FILE:XboxBvhCompat>" DESTINATION libraries RENAME PcBvhBuilder.dll)
