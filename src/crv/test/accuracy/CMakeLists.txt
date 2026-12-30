# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Frank Secilia
#
# fixed-point accuracy tests

if (TARGET float128)
    add_executable(accuracy_curves
        accuracy_test_runner.hpp
        curve_accuracy_boundary.hpp
        curves.cpp
    )
    target_link_libraries(accuracy_curves PRIVATE lib float128)
    set_target_properties(accuracy_curves PROPERTIES CXX_EXTENSIONS TRUE)

    add_executable(accuracy_exp2
        accuracy_test_runner.hpp
        exp2.cpp
    )
    target_link_libraries(accuracy_exp2 PRIVATE lib float128)
    set_target_properties(accuracy_exp2 PROPERTIES CXX_EXTENSIONS TRUE)

    add_executable(accuracy_rexp2m1
        accuracy_test_runner.hpp
        exp2_neg_m1.cpp
    )
    target_link_libraries(accuracy_rexp2m1 PRIVATE lib float128)
    set_target_properties(accuracy_rexp2m1 PROPERTIES CXX_EXTENSIONS TRUE)

    add_executable(accuracy_rsqrt
        accuracy_test_runner.hpp
        rsqrt.cpp
    )
    target_link_libraries(accuracy_rsqrt PRIVATE lib float128)
    set_target_properties(accuracy_rsqrt PROPERTIES CXX_EXTENSIONS TRUE)
    # The references here widen double parameters on purpose, which is exact. Clang reports that as a promotion. This is set
    # on the sources because options inherited from lib come after the target's own.
    set_source_files_properties(quadrature.cpp sensitivity_quadrature.cpp PROPERTIES
        COMPILE_OPTIONS "-Wno-double-promotion"
    )

    add_executable(accuracy_quadrature
        quadrature.cpp
    )
    target_link_libraries(accuracy_quadrature PRIVATE lib float128)
    set_target_properties(accuracy_quadrature PROPERTIES CXX_EXTENSIONS TRUE)

    add_executable(accuracy_sensitivity_quadrature
        sensitivity_quadrature.cpp
    )
    target_link_libraries(accuracy_sensitivity_quadrature PRIVATE lib float128)
    set_target_properties(accuracy_sensitivity_quadrature PROPERTIES CXX_EXTENSIONS TRUE)
endif()