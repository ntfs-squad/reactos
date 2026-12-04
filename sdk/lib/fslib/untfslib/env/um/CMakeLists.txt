
add_library(untfslib_um um.cpp)
add_dependencies(untfslib_um psdk)

target_include_directories(untfslib_um
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ../../include/internal ../../include/public
)
