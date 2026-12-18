# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Frank Secilia
#
# programs that derive constants used by the code and its tests
#
# These are run by hand when their inputs change, so they are excluded from the default build. Build one by naming its
# target.

# derives the integrand of the factory test that overflows only the compensation of the running area
add_executable(compensation_overflow_spike EXCLUDE_FROM_ALL
    compensation_overflow_spike.cpp
)
target_link_libraries(compensation_overflow_spike PRIVATE lib)
