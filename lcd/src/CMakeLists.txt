add_library(src
    model.cpp
)

target_include_directories(src PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/../lib/pico-tflmicro
)

target_link_libraries(src PUBLIC
    pico_stdlib
    pico-tflmicro
)
