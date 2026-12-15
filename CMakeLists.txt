cmake_minimum_required(VERSION 3.16)

project(LLMTrace)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(CURL REQUIRED)

add_executable(llm_trace
    src/Scheduler.cpp
    src/ResourceMonitor.cpp
    src/main.cpp
    src/PriorityScheduler.cpp
    src/AdmissionController.cpp   
    src/Comparison.cpp
)

target_link_libraries(llm_trace
    PRIVATE CURL::libcurl
)
target_include_directories(llm_trace
    PRIVATE
    ${PROJECT_SOURCE_DIR}/include
)
