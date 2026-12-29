// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_preview_model.hpp"
#include <crv/model/curves/curves.hpp>
#include <crv/test/test.hpp>
#include <QtTest/QSignalSpy>

namespace crv::qt {
namespace {

struct curve_preview_model_test_t : Test
{
    using scalar_t = float_t;

    composed_curve_t const curve
        = model::curves::create_composed_curve<scalar_t>(model::curves::synchronous_config_t{}).value();
    curve_preview_failure_t const failure{"failure"};
    curve_preview_failure_t const other_failure{"other failure"};

    curve_preview_model_t sut;
    QSignalSpy spy_preview{&sut, &curve_preview_model_t::previewChanged};

    auto preview() const -> curve_preview_t { return unpack_curve_preview(sut.preview()); }

    auto expect_curve() const -> void
    {
        auto const actual = preview();
        ASSERT_NE(actual.curve(), nullptr);
        EXPECT_EQ((*actual.curve())(scalar_t{7}), curve(scalar_t{7}));
    }

    auto expect_failure(curve_preview_failure_t const& expected) const -> void
    {
        auto const actual = preview();
        ASSERT_NE(actual.failure(), nullptr);
        EXPECT_EQ(*actual.failure(), expected);
    }
};

TEST_F(curve_preview_model_test_t, preview_is_initially_absent)
{
    EXPECT_TRUE(std::holds_alternative<std::monostate>(preview().state));
}

TEST_F(curve_preview_model_test_t, publishes_curve)
{
    sut.publish({curve});
    expect_curve();
}

TEST_F(curve_preview_model_test_t, failure_replaces_curve)
{
    sut.publish({curve});
    sut.publish({failure});
    expect_failure(failure);
}

TEST_F(curve_preview_model_test_t, failure_replaces_earlier_failure)
{
    sut.publish({failure});
    sut.publish({other_failure});
    expect_failure(other_failure);
}

TEST_F(curve_preview_model_test_t, curve_replaces_failure)
{
    sut.publish({failure});
    sut.publish({curve});
    expect_curve();
}

TEST_F(curve_preview_model_test_t, absent_preview_replaces_curve)
{
    sut.publish({curve});
    sut.publish({});
    EXPECT_TRUE(std::holds_alternative<std::monostate>(preview().state));
}

TEST_F(curve_preview_model_test_t, each_publication_notifies_once)
{
    sut.publish({curve});
    EXPECT_EQ(spy_preview.count(), 1);
}

TEST_F(curve_preview_model_test_t, notification_observes_published_preview)
{
    sut.publish({curve});

    auto observed = curve_preview_t{};
    QObject::connect(&sut, &curve_preview_model_t::previewChanged, [&] { observed = preview(); });
    sut.publish({failure});

    ASSERT_NE(observed.failure(), nullptr);
    EXPECT_EQ(*observed.failure(), failure);
}

} // namespace
} // namespace crv::qt
