# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Frank Secilia
#
# optional 128-bit floating point support

# handle clang ambiguities with thin polyfills
#
# Each of these supplies what a standard library omits for __float128, usually an overload of the std function with the
# same name. Turn one off if the library gains its own.
set(float128_polyfills
    atan
    cbrt
    erf
    exp
    exp2
    expm1
    formatter
    frexp
    isfinite
    isinf
    isnan
    ldexp
    llrint
    llround
    log
    log2
    nearbyint
    nextafter
    ostream_inserter
    pow
    real
    rint
    round
    sqrt
    tanh
)
foreach(polyfill IN LISTS float128_polyfills)
    option(polyfill_float128_${polyfill} "Define the ${polyfill} polyfill for std::float128_t" ON)
endforeach()

if (BUILD_TESTING OR BUILD_ANALYSIS_TESTS)
    # libquadmath often lives in compiler-private directories omitted from ordinary CMake search paths.
    find_library(libquadmath NAMES quadmath)
    find_path(libquadmath_include NAMES quadmath.h)

    if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        if (NOT libquadmath)
            execute_process(
                COMMAND "${CMAKE_CXX_COMPILER}" "-print-file-name=libquadmath${CMAKE_SHARED_LIBRARY_SUFFIX}"
                RESULT_VARIABLE libquadmath_query_result
                OUTPUT_VARIABLE compiler_libquadmath
                OUTPUT_STRIP_TRAILING_WHITESPACE
            )
            if (libquadmath_query_result EQUAL 0 AND EXISTS "${compiler_libquadmath}")
                set(libquadmath "${compiler_libquadmath}")
            endif()
        endif()

        if (NOT libquadmath)
            execute_process(
                COMMAND "${CMAKE_CXX_COMPILER}" -print-file-name=libquadmath.a
                RESULT_VARIABLE libquadmath_query_result
                OUTPUT_VARIABLE compiler_libquadmath
                OUTPUT_STRIP_TRAILING_WHITESPACE
            )
            if (libquadmath_query_result EQUAL 0 AND EXISTS "${compiler_libquadmath}")
                set(libquadmath "${compiler_libquadmath}")
            endif()
        endif()

        if (NOT libquadmath_include)
            execute_process(
                COMMAND "${CMAKE_CXX_COMPILER}" -print-file-name=include/quadmath.h
                RESULT_VARIABLE libquadmath_include_query_result
                OUTPUT_VARIABLE compiler_quadmath_header
                OUTPUT_STRIP_TRAILING_WHITESPACE
            )
            if (libquadmath_include_query_result EQUAL 0 AND EXISTS "${compiler_quadmath_header}")
                get_filename_component(libquadmath_include "${compiler_quadmath_header}" DIRECTORY)
            endif()
        endif()
    endif()

    if (libquadmath AND libquadmath_include)
        add_library(float128 float128.cpp)
        set_target_properties(float128 PROPERTIES CXX_EXTENSIONS TRUE)
        target_compile_definitions(float128 PUBLIC "-DCRV_FEATURE_FLOAT_128")
        target_link_libraries(float128 PUBLIC "${libquadmath}" lib)

        # Normally, the path to libquadmath should be included this way:
        #
        #   target_include_directories(float128 SYSTEM PUBLIC "${libquadmath_include}")
        #
        # However, libquadmath is shipped as part of gcc. When compiling, gcc already implicitly searches this path.
        # CMake knows this, so when building with gcc, cmake does not emit this path to compile_commands.json. However,
        # clangd does not know this and requires the path.
        #
        # Instead, specify the argument manually so CMake emits it to compile_commands.json for clangd.
        if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(float128 PUBLIC "SHELL:-isystem ${libquadmath_include}")
        endif()

        # These polyfills must be visible before any imports. This introduces an include order dependency, which is
        # fragile. Here, the polyfills header is explicitly included first from the commandline.
        target_compile_options(float128 PUBLIC "-include${CMAKE_CURRENT_SOURCE_DIR}/float128.hpp")

        foreach(polyfill IN LISTS float128_polyfills)
            if (polyfill_float128_${polyfill})
                string(TOUPPER "${polyfill}" polyfill_upper)
                target_compile_definitions(float128 PUBLIC "-DCRV_POLYFILL_FLOAT128_${polyfill_upper}")
            endif()
        endforeach()

        if (BUILD_TESTING)
            add_executable(float128_tests
                authored_curve_test.cpp
                curve_target_test.cpp
                expm1_test.cpp
                float128_test.cpp
                barycentric_interpolant_test.cpp
                gap_audit_test.cpp
                parent_audit_test.cpp
                quadrature_adaptive_test.cpp
                quadrature_rules_test.cpp
                residual_test.cpp
                reversed_hyperbola_test.cpp
                segment_polynomial_test.cpp
            )
            set_target_properties(float128_tests PROPERTIES CXX_EXTENSIONS TRUE)
            target_link_libraries(float128_tests PRIVATE float128 testing)
            add_test(NAME float128_tests COMMAND float128_tests)
            set_tests_properties(float128_tests PROPERTIES LABELS regression)
            add_dependencies(build_tests float128_tests)
        endif()
    else()
        message(WARNING "quadmath development files not found: float128 support unavailable")
    endif()
endif()
