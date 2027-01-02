// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "property_model.hpp"
#include <crv/model/config.hpp>
#include <crv/test/test.hpp>
#include <crv/transitions/continuity.hpp>
#include <gmock/gmock.h>

namespace crv {
namespace {

// loads the offset section the way the application does
struct property_model_offset_test_t : Test
{
    using continuity_t = transitions::continuity_t;
    using roles_t = property_model_t::roles_t;

    static constexpr auto width_row = 1;
    static constexpr auto continuity_row = 2;

    model::offset_t offset;
    property_model_t::undo_stack_t undo_stack;
    command::qt::stack_adapter_t undo_stack_adapter{undo_stack};
    property_model_t sut{undo_stack, hierarchical_inspector_factory_t{}};

    property_model_offset_test_t()
    {
        undo_stack.observer(&undo_stack_adapter);
        sut.load_config(offset);
    }

    auto data(int row, roles_t role) const -> QVariant { return sut.data(sut.index(row), static_cast<int>(role)); }

    // assigns a row's value the way its qml delegate does
    auto edit(int row, QVariant const& value) -> bool
    {
        return sut.setData(sut.index(row), value, static_cast<int>(roles_t::value));
    }
};

TEST_F(property_model_offset_test_t, lists_begin_width_and_continuity)
{
    ASSERT_EQ(sut.rowCount(), 3);
    EXPECT_EQ(data(0, roles_t::path), "begin");
    EXPECT_EQ(data(width_row, roles_t::path), "width");
    EXPECT_EQ(data(continuity_row, roles_t::path), "continuity");
}

TEST_F(property_model_offset_test_t, width_ranges_from_zero)
{
    EXPECT_EQ(data(width_row, roles_t::min), 0.0);
}

TEST_F(property_model_offset_test_t, width_ranges_to_soft_limit)
{
    EXPECT_EQ(data(width_row, roles_t::max), 1000.0);
}

TEST_F(property_model_offset_test_t, edits_width_to_zero)
{
    edit(width_row, 1.0);
    edit(width_row, 0.0);
    EXPECT_EQ(offset.width.value(), 0.0);
}

// this type selects the generic dropdown in PropertyDelegateChooser.qml
TEST_F(property_model_offset_test_t, continuity_is_enum)
{
    EXPECT_EQ(data(continuity_row, roles_t::type), static_cast<int>(property_type_id_t::enum_t));
}

TEST_F(property_model_offset_test_t, continuity_offers_every_choice)
{
    EXPECT_EQ(data(continuity_row, roles_t::choices), (QStringList{"c1", "c2", "c3", "cinfinity"}));
}

TEST_F(property_model_offset_test_t, continuity_starts_at_default)
{
    EXPECT_EQ(data(continuity_row, roles_t::value), static_cast<int>(continuity_t::c2));
}

TEST_F(property_model_offset_test_t, undo_restores_continuity)
{
    ASSERT_TRUE(edit(continuity_row, static_cast<int>(continuity_t::cinfinity)));
    undo_stack.undo();
    EXPECT_EQ(offset.continuity.value(), continuity_t::c2);
}

struct property_model_continuity_edit_test_t : property_model_offset_test_t,
                                               WithParamInterface<transitions::continuity_t>
{
    // starts from a different choice, so that selecting the default is an edit too
    property_model_continuity_edit_test_t()
    {
        auto const other = GetParam() == continuity_t::c1 ? continuity_t::c2 : continuity_t::c1;
        offset.continuity.value(other);
        sut.load_config(offset);
        edit(continuity_row, static_cast<int>(GetParam()));
    }
};

TEST_P(property_model_continuity_edit_test_t, selected_choice_reaches_config)
{
    EXPECT_EQ(offset.continuity.value(), GetParam());
}

TEST_P(property_model_continuity_edit_test_t, selected_choice_reaches_view)
{
    EXPECT_EQ(data(continuity_row, roles_t::value), static_cast<int>(GetParam()));
}

INSTANTIATE_TEST_SUITE_P(continuities, property_model_continuity_edit_test_t,
    Values(transitions::continuity_t::c1, transitions::continuity_t::c2, transitions::continuity_t::c3,
        transitions::continuity_t::cinfinity));

} // namespace
} // namespace crv
