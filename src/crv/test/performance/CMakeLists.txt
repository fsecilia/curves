# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Frank Secilia
#
# various performance tests

add_executable(performance_test_curve_construction
    curve_construction.cpp
    curve_construction_corpus.cpp
    curve_construction_corpus.hpp
    curve_construction_measurement.hpp
    curve_construction_verification.cpp
    fixed_text.hpp
    isolated_run.hpp
    latency_summary.hpp
    performance.hpp
    stage_recorder.hpp
)
target_link_libraries(performance_test_curve_construction PRIVATE lib)

add_executable(performance_test_shifted_int_divider
    performance.hpp
    shifted_int_divider.cpp
)
target_link_libraries(performance_test_shifted_int_divider PRIVATE lib)

add_executable(performance_test_pipeline
    performance.hpp
    pipeline.cpp
)
target_link_libraries(performance_test_pipeline PRIVATE lib)

add_executable(performance_test_spline_hint
    performance.hpp
    spline_hint.cpp
)
target_link_libraries(performance_test_spline_hint PRIVATE lib)
