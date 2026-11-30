add_library(models
    mnist_model_data.cpp
)

target_include_directories(models PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../src
)
