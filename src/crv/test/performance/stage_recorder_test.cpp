// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "stage_recorder.hpp"
#include <crv/test/test.hpp>
#include <concepts>
#include <gmock/gmock.h>
#include <memory>
#include <stdexcept>

namespace crv::performance {
namespace {

using namespace std::chrono_literals;

struct stage_recorder_test_t : Test
{
    using stage_t = construction_stage_t;
    using stage_times_t = construction_times_t::stage_times_t;

    struct mock_clock_t
    {
        virtual ~mock_clock_t() = default;
        MOCK_METHOD(duration_t, call, ());
    };
    StrictMock<mock_clock_t> mock_clock;

    struct clock_t
    {
        mock_clock_t* mock;
        auto operator()() const -> duration_t { return mock->call(); }
    };

    struct mock_operation_t
    {
        virtual ~mock_operation_t() = default;
        MOCK_METHOD(int_t, call, (int_t));
    };
    StrictMock<mock_operation_t> mock_operation;

    // takes a move-only argument, which verifies that calls forward value categories
    struct operation_t
    {
        using error_t = char;

        mock_operation_t* mock;
        auto operator()(std::unique_ptr<int_t> argument) const -> int_t { return mock->call(*argument); }
    };

    using sut_t = stage_recorder_t<clock_t>;
    sut_t sut{clock_t{&mock_clock}};

    using timed_t = timed_fallible_operation_t<operation_t, sut_t, stage_t::target>;
    static_assert(std::same_as<timed_t::error_t, operation_t::error_t>);
    timed_t const timed{{.operation = {&mock_operation}, .recorder = &sut}};
};

TEST_F(stage_recorder_test_t, construction_without_stages_has_only_a_total)
{
    EXPECT_CALL(mock_clock, call()).WillOnce(Return(100ns)).WillOnce(Return(130ns));
    sut.start();
    EXPECT_EQ(sut.finish(), (construction_times_t{.total = 30ns}));
}

TEST_F(stage_recorder_test_t, measure_returns_the_operations_result)
{
    EXPECT_CALL(mock_clock, call()).WillRepeatedly(Return(0ns));
    EXPECT_EQ(sut.measure(stage_t::curve, [] { return 5; }), 5);
}

TEST_F(stage_recorder_test_t, stage_records_its_duration_and_its_end)
{
    EXPECT_CALL(mock_clock, call())
        .WillOnce(Return(100ns))
        .WillOnce(Return(110ns))
        .WillOnce(Return(150ns))
        .WillOnce(Return(175ns));
    sut.start();
    sut.measure(stage_t::spline, [] {});

    auto expected = construction_times_t{.last_stage = stage_t::spline, .total = 75ns};
    expected.stages[static_cast<std::size_t>(stage_t::spline)] = {.elapsed = 40ns, .finished = 50ns};
    EXPECT_EQ(sut.finish(), expected);
}

// creating a curve and shaping it are separate operations of one stage
TEST_F(stage_recorder_test_t, repeated_stage_accumulates_time_inside_it)
{
    EXPECT_CALL(mock_clock, call())
        .WillOnce(Return(0ns))
        .WillOnce(Return(1ns))
        .WillOnce(Return(4ns))
        .WillOnce(Return(10ns))
        .WillOnce(Return(15ns))
        .WillOnce(Return(20ns));
    sut.start();
    sut.measure(stage_t::curve, [] {});
    sut.measure(stage_t::curve, [] {});
    EXPECT_EQ(sut.finish()[stage_t::curve], (stage_times_t{.elapsed = 8ns, .finished = 15ns}));
}

TEST_F(stage_recorder_test_t, throwing_stage_is_recorded_as_the_last)
{
    EXPECT_CALL(mock_clock, call())
        .WillOnce(Return(0ns))
        .WillOnce(Return(1ns))
        .WillOnce(Return(4ns))
        .WillOnce(Return(9ns));
    sut.start();
    EXPECT_THROW(
        sut.measure(stage_t::target, [] [[noreturn]] { throw std::runtime_error{"expected"}; }), std::runtime_error);

    auto expected = construction_times_t{.last_stage = stage_t::target, .total = 9ns};
    expected.stages[static_cast<std::size_t>(stage_t::target)] = {.elapsed = 3ns, .finished = 4ns};
    EXPECT_EQ(sut.finish(), expected);
}

TEST_F(stage_recorder_test_t, start_discards_the_previous_construction)
{
    EXPECT_CALL(mock_clock, call())
        .WillOnce(Return(0ns))
        .WillOnce(Return(1ns))
        .WillOnce(Return(2ns))
        .WillOnce(Return(100ns))
        .WillOnce(Return(103ns));
    sut.start();
    sut.measure(stage_t::curve, [] {});
    sut.start();
    EXPECT_EQ(sut.finish(), (construction_times_t{.total = 3ns}));
}

TEST_F(stage_recorder_test_t, timed_operation_forwards_and_records_its_stage)
{
    EXPECT_CALL(mock_clock, call()).WillRepeatedly(Return(0ns));
    EXPECT_CALL(mock_operation, call(3)).WillOnce(Return(7));
    sut.start();
    EXPECT_EQ(timed(std::make_unique<int_t>(3)), 7);
    EXPECT_EQ(sut.finish().last_stage, stage_t::target);
}

} // namespace
} // namespace crv::performance
