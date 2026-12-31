// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_preview_model.hpp"
#include <crv/model/config.hpp>
#include <crv/pipeline/configuration/retained_target_composition.hpp>
#include <crv/test/test.hpp>
#include <QtTest/QSignalSpy>

namespace crv::qt {
namespace {

struct curve_preview_model_test_t : Test
{
    using retained_target_composition_t = pipeline::configuration::retained_target_composition_t;

    previewed_target_t const target{retained_target_composition_t::create_builder()(model::curves_t{}).value()};
    curve_preview_failure_t const failure{"failure"};
    curve_preview_failure_t const other_failure{"other failure"};

    curve_preview_model_t sut;
    QSignalSpy spy_preview{&sut, &curve_preview_model_t::previewChanged};

    auto preview() const -> curve_preview_t { return unpack_curve_preview(sut.preview()); }

    auto expect_target() const -> void { EXPECT_EQ(preview().target(), &*target); }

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

TEST_F(curve_preview_model_test_t, publishes_target)
{
    sut.publish({target});
    expect_target();
}

TEST_F(curve_preview_model_test_t, failure_replaces_target)
{
    sut.publish({target});
    sut.publish({failure});
    expect_failure(failure);
}

TEST_F(curve_preview_model_test_t, failure_replaces_earlier_failure)
{
    sut.publish({failure});
    sut.publish({other_failure});
    expect_failure(other_failure);
}

TEST_F(curve_preview_model_test_t, target_replaces_failure)
{
    sut.publish({failure});
    sut.publish({target});
    expect_target();
}

TEST_F(curve_preview_model_test_t, absent_preview_replaces_target)
{
    sut.publish({target});
    sut.publish({});
    EXPECT_TRUE(std::holds_alternative<std::monostate>(preview().state));
}

TEST_F(curve_preview_model_test_t, each_publication_notifies_once)
{
    sut.publish({target});
    EXPECT_EQ(spy_preview.count(), 1);
}

TEST_F(curve_preview_model_test_t, notification_observes_published_preview)
{
    sut.publish({target});

    auto observed = curve_preview_t{};
    QObject::connect(&sut, &curve_preview_model_t::previewChanged, [&] { observed = preview(); });
    sut.publish({failure});

    ASSERT_NE(observed.failure(), nullptr);
    EXPECT_EQ(*observed.failure(), failure);
}

} // namespace
} // namespace crv::qt
