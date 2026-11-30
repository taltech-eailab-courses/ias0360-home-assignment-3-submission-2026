add_library(context
    context.c
)

target_include_directories(context PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(context PUBLIC
    pico_stdlib
    hardware_flash
)
