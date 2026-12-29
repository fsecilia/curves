// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "authored_parameter.hpp"
#include <crv/reflection/constraints.hpp>
#include <crv/test/test.hpp>
#include <limits>

namespace crv::model::curves {
namespace {

struct authored_parameter_test_t : Test
{
    using scalar_t = float_t;
    using bounded_t = reflection::param_t<scalar_t, reflection::constraints::static_t<scalar_t, 0.0, 1.0>>;

    static constexpr auto nan = std::numeric_limits<scalar_t>::quiet_NaN();

    struct config_t
    {
        bounded_t first{"first", 0.0};
        bounded_t second{"second", 1.0};
        reflection::param_t<int_t> unconstrained{"unconstrained", 99};

        template <typename self_t, typename inspector_t>
        constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
        {
            self.first.reflect(inspector);
            self.second.reflect(inspector);
            self.unconstrained.reflect(inspector);
            return std::forward<inspector_t>(inspector);
        }
    };

    config_t config;
};

TEST_F(authored_parameter_test_t, accepts_parameters_within_their_constraints)
{
    EXPECT_EQ(find_authored_parameter_error(config), std::nullopt);
}

TEST_F(authored_parameter_test_t, names_violating_parameter)
{
    config.second.value(nan);
    EXPECT_EQ(find_authored_parameter_error(config), authored_parameter_error_t{"second"});
}

TEST_F(authored_parameter_test_t, names_first_of_several_violating_parameters)
{
    config.first.value(nan);
    config.second.value(nan);
    EXPECT_EQ(find_authored_parameter_error(config), authored_parameter_error_t{"first"});
}

} // namespace
} // namespace crv::model::curves
