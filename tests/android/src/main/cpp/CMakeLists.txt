cmake_minimum_required(VERSION 3.19)
project(sfizz_file_test LANGUAGES C CXX)

add_subdirectory(../../../../.. sfizz EXCLUDE_FROM_ALL)

add_library(sfizz_file_test SHARED FileTest.cpp)
target_link_libraries(sfizz_file_test PRIVATE sfizz::static android)
