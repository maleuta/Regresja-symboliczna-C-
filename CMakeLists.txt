cmake_minimum_required(VERSION 3.20)
project(symbolic_regression VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SR_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    if(SR_SANITIZERS)
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()

# Core library: data, expressions, constraints and the search.
add_library(sr
    src/dataset.cpp src/problems.cpp src/operators.cpp src/expression.cpp src/constraints.cpp src/text.cpp
    src/options.cpp src/variation.cpp src/optimize.cpp src/simplify.cpp src/expression_template.cpp src/hall_of_fame.cpp
    src/search.cpp)
target_include_directories(sr PUBLIC include)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    # errno is never read; without it std::sqrt is a plain instruction and its loop vectorizes.
    target_compile_options(sr PRIVATE -fno-math-errno)
endif()

# Vector math (iteration 4): glibc libmvec computes cos/sin/exp/log of four doubles per call
# with AVX2. Used only when the library links here and, at run time, only on CPUs with AVX2;
# otherwise the scalar libm functions are used.
option(SR_VECTOR_MATH "Use glibc libmvec for cos, sin, exp and log" ON)
if(SR_VECTOR_MATH AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    include(CheckCXXSourceCompiles)
    set(CMAKE_REQUIRED_LIBRARIES mvec)
    check_cxx_source_compiles("
        #include <immintrin.h>
        extern \"C\" __m256d _ZGVdN4v_cos(__m256d);
        __attribute__((target(\"avx2\"))) int main() { return (int)_mm256_cvtsd_f64(_ZGVdN4v_cos(_mm256_set1_pd(0))); }"
        SR_HAVE_LIBMVEC)
    unset(CMAKE_REQUIRED_LIBRARIES)
    if(SR_HAVE_LIBMVEC)
        target_compile_definitions(sr PRIVATE SR_HAVE_LIBMVEC)
        target_link_libraries(sr PUBLIC mvec)
    endif()
endif()

# Benchmark tooling on top of the core: plan, C++ runs, scoring and reports.
add_library(sr_benchmark_tools
    src/benchmark/plan.cpp src/benchmark/runner.cpp src/benchmark/scoring.cpp src/benchmark/report.cpp)
target_link_libraries(sr_benchmark_tools PUBLIC sr)

# Command-line handling shared by the programs.
add_library(sr_cli apps/common/cli.cpp)
target_include_directories(sr_cli PUBLIC apps)

function(sr_program name)
    add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE sr sr_cli)
endfunction()
sr_program(sr_example apps/example.cpp)
sr_program(sr_generate apps/generate_data.cpp)
sr_program(sr_custom apps/custom_functions.cpp)
sr_program(sr_constraints apps/constraints.cpp)
sr_program(sr_template apps/template.cpp)
sr_program(sr_search apps/search/main.cpp apps/search/recorder.cpp apps/search/report.cpp)
sr_program(sr_microbenchmark apps/microbenchmark.cpp)
sr_program(sr_benchmark apps/benchmark/main.cpp)
target_link_libraries(sr_benchmark PRIVATE sr_benchmark_tools)

include(CTest)
if(BUILD_TESTING)
    add_executable(sr_tests tests/test_sr.cpp)
    target_link_libraries(sr_tests PRIVATE sr)
    add_test(NAME sr_tests COMMAND sr_tests)
    add_executable(sr_search_tests tests/test_search.cpp)
    target_link_libraries(sr_search_tests PRIVATE sr)
    add_test(NAME sr_search_tests COMMAND sr_search_tests)
    add_executable(sr_template_tests tests/test_template.cpp)
    target_link_libraries(sr_template_tests PRIVATE sr)
    add_test(NAME sr_template_tests COMMAND sr_template_tests)
    add_test(NAME example COMMAND sr_example)
    add_test(NAME custom_functions COMMAND sr_custom)
    add_test(NAME search COMMAND sr_search --iterations 10)
    add_test(NAME constraints COMMAND sr_constraints)
    add_test(NAME template COMMAND sr_template)
    add_test(NAME microbenchmark COMMAND sr_microbenchmark --rows 256 --repeats 50)
    add_test(NAME generate_data COMMAND sr_generate "${CMAKE_CURRENT_BINARY_DIR}/test-data")
    # Benchmark pipeline end to end with a tiny budget (PySR runs are reported as missing).
    set(SR_BENCH "${CMAKE_CURRENT_BINARY_DIR}/test-benchmark")
    add_test(NAME benchmark_plan COMMAND sr_benchmark plan "${CMAKE_CURRENT_BINARY_DIR}/test-data" "${SR_BENCH}/plan.csv"
             --budget 0.05 --seeds 0)
    add_test(NAME benchmark_search COMMAND sr_benchmark search "${SR_BENCH}/plan.csv" "${CMAKE_CURRENT_BINARY_DIR}/test-data"
             "${SR_BENCH}/cpp")
    add_test(NAME benchmark_compare COMMAND sr_benchmark compare "${SR_BENCH}/plan.csv"
             "${CMAKE_CURRENT_BINARY_DIR}/test-data" "${SR_BENCH}" "${SR_BENCH}/tex")
    set_tests_properties(generate_data PROPERTIES FIXTURES_SETUP sr_data)
    set_tests_properties(benchmark_plan PROPERTIES FIXTURES_REQUIRED sr_data FIXTURES_SETUP sr_plan)
    set_tests_properties(benchmark_search PROPERTIES FIXTURES_REQUIRED "sr_data;sr_plan" FIXTURES_SETUP sr_runs)
    set_tests_properties(benchmark_compare PROPERTIES FIXTURES_REQUIRED "sr_data;sr_plan;sr_runs")
endif()
