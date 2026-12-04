
add_library(untfslib_km km.cpp)
add_dependencies(untfslib_km psdk)

target_include_directories(untfslib_km
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ../../include/internal ../../include/public
)
