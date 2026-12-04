# Recognises hand-drawn shapes, lines and arrows in a bitmap of ink. Standard C++ only, so it
# builds and tests on its own; the server links it in to read shapes without a model.
add_library(inkcast_sketch STATIC src/raster.cpp src/recognise.cpp src/trace.cpp)
target_include_directories(inkcast_sketch PUBLIC include)
target_compile_features(inkcast_sketch PUBLIC cxx_std_20)
inkcast_warnings(inkcast_sketch)

add_executable(sketch_tests tests/main.cpp tests/recognise_test.cpp tests/trace_test.cpp)
target_link_libraries(sketch_tests PRIVATE inkcast_sketch doctest::doctest)
inkcast_warnings(sketch_tests)
doctest_discover_tests(sketch_tests)
