add_library(untfslib)
add_subdirectory(src)
add_dependencies(untfslib psdk)

target_include_directories(untfslib
    PUBLIC include/public
    PRIVATE include/internal
)

add_subdirectory(env)
