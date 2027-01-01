// SPDX-License-Identifier: MIT

/// \file
/// \brief authored curve config to complete, concrete mathematical curve
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/config.hpp>
#include <crv/shaping/curve_evaluator.hpp>
#include <crv/tuple.hpp>
#include <concepts>
#include <cstddef>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

namespace crv::model::construction {

/// builds the active authored curve and passes it to a continuation
///
/// Consumers that share it see the same function and reject the same configs for the same reasons. The interpreted
/// target builder continues from it. The preview still builds only the mathematical curve, until it can keep an
/// interpreted target. The stages run in this order:
///
///     admission -> mathematical curve -> input shaping -> checked evaluation -> output shaping -> consumer
///
/// Input shaping runs on the unchecked curve, because checked evaluation does not forward evaluation from a logarithm.
/// The check then sees the composed curve and reports failures at the physical input.
///
/// Which type of curve results depends on the config, so it is not known until runtime. The builder therefore does not
/// return the curve. It calls the consumer from inside the branch that knows the concrete type. The consumer is
/// compiled separately for each type and pays for neither type erasure nor a variant. A later stage that also chooses
/// between types belongs in build_curve(), where it can branch in the same way.
///
/// Exactly one continuation runs, exactly once, and its result is returned. An error stops construction before the next
/// stage. Evaluating the curve during output shaping can also throw curve_evaluation_exception_t, which passes through
/// before either continuation runs.
template <std::floating_point t_scalar_t, typename t_curve_admitter_t, typename t_curve_factory_t,
    typename t_input_builder_t, typename t_output_builder_t>
struct authored_curve_builder_t
{
    using scalar_t = t_scalar_t;
    using curve_admitter_t = t_curve_admitter_t;
    using curve_factory_t = t_curve_factory_t;
    using input_builder_t = t_input_builder_t;
    using output_builder_t = t_output_builder_t;

    using admission_error_t = curve_admitter_t::error_t;
    using curve_error_t = curve_factory_t::error_t;
    using input_shaping_error_t = input_builder_t::error_t;
    using shaping_error_t = output_builder_t::error_t;

    /// holds an error from any stage, for a consumer that does not handle each type separately
    using error_t = std::variant<admission_error_t, curve_error_t, input_shaping_error_t, shaping_error_t>;

    /// names what a failure continuation returns, which is also what the consumer must return
    template <typename fail_t> using result_t = std::invoke_result_t<fail_t&, admission_error_t>;

    [[no_unique_address]] curve_admitter_t admit_curves;
    [[no_unique_address]] curve_factory_t create_curve;
    [[no_unique_address]] input_builder_t shape_input;
    [[no_unique_address]] output_builder_t shape_curve;

    /// builds a curve that is usable over [0, domain_end]
    ///
    /// \param consume called as consume(curve, interpretation) with the finished curve, which owns everything it needs
    /// \param fail called as fail(error) with the unconverted error type of the stage that failed
    template <typename consume_t, typename fail_t>
        requires std::invocable<fail_t&, admission_error_t> && std::invocable<fail_t&, curve_error_t>
        && std::invocable<fail_t&, input_shaping_error_t> && std::invocable<fail_t&, shaping_error_t>
    [[nodiscard]] auto operator()(curves_t const& curves, scalar_t domain_end, consume_t&& consume, fail_t&& fail) const
        -> result_t<fail_t>
    {
        if (auto const admission = admit_curves(curves); !admission) return fail(admission.error());

        auto result = std::optional<result_t<fail_t>>{};
        tuple::visit_at(curves.configs, static_cast<std::size_t>(curves.active.value()),
            [&](auto const& config) { result.emplace(build_curve(config, domain_end, consume, fail)); });
        return *std::move(result);
    }

private:
    template <typename config_t, typename consume_t, typename fail_t>
    auto build_curve(config_t const& config, scalar_t domain_end, consume_t& consume, fail_t& fail) const
        -> result_t<fail_t>
    {
        auto curve = create_curve(config.specific);
        if (!curve) return fail(std::move(curve).error());

        auto input_shaped_curve = shape_input(*std::move(curve), config.common);
        if (!input_shaped_curve) return fail(std::move(input_shaped_curve).error());

        auto shaped_curve
            = shape_curve(shaping::curve_evaluator_t{*std::move(input_shaped_curve)}, config.common, domain_end);
        if (!shaped_curve) return fail(std::move(shaped_curve).error());

        return consume(*std::move(shaped_curve), config.interpretation.value());
    }
};

} // namespace crv::model::construction
