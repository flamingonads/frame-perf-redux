cmake_minimum_required(VERSION 3.20)
project(fpr-helper CXX RC)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/utf-8 /EHsc)

# frame-perf-hud (MIT, finaea): its read-only SteamVR streaming reader, used as is
set(FPH ${CMAKE_SOURCE_DIR}/third_party/frame-perf-hud)
add_library(fph-stream STATIC
  ${FPH}/core/reason.cpp ${FPH}/core/metric_registry.cpp ${FPH}/core/metric_store.cpp ${FPH}/core/json.cpp
  ${FPH}/core/link_wire.cpp ${FPH}/core/stream_metrics.cpp
  ${CMAKE_SOURCE_DIR}/patched/reader.cpp ${CMAKE_SOURCE_DIR}/patched/service.cpp ${CMAKE_SOURCE_DIR}/src/redux_hook.cpp ${FPH}/pc/log.cpp ${FPH}/pc/win_text.cpp)
target_include_directories(fph-stream PUBLIC ${CMAKE_SOURCE_DIR}/src ${FPH}/core ${FPH}/pc ${FPH}/pc/streaming ${FPH}/third_party/openvr)
target_compile_definitions(fph-stream PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_link_libraries(fph-stream PUBLIC ws2_32 advapi32 shell32 ole32)


# The redux PC helper
add_executable(fpr-helper WIN32 src/main.cpp src/ui.cpp src/installer.cpp res/helper.rc)
target_link_libraries(fpr-helper PRIVATE fph-stream d2d1 dwrite dwmapi comctl32 user32 gdi32 shell32 ole32 uuid pdh winhttp)
