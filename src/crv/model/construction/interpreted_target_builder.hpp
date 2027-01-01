// SPDX-License-Identifier: MIT

/// \file
/// \brief authored curve config to complete, interpreted mathematical target
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curves/curve_interpretation.hpp>
#include <crv/model/config.hpp>
#include <crv/quadrature/mean_error.hpp>
#include <concepts>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

namespace crv::model::construction {

/// describes how accurately a sensitivity was integrated
///
/// Missing the requested tolerance is not a failure. The target is still the best that quadrature could do, and this
/// says how good it is.
template <std::floating_point t_scalar_t> struct integration_report_t
{
    using scalar_t = t_scalar_t;

    scalar_t achieved_error; // estimated error of the whole area
    scalar_t max_error; // largest estimated error of any one interval
    bool refinement_limited = false; // some interval stopped before it settled

    /// largest gain error that limited intervals are estimated to cause; present only if any interval is limited
    std::optional<quadrature::mean_error_t<scalar_t>> limited_gain_error{};

    constexpr auto operator==(integration_report_t const&) const noexcept -> bool = default;
};

/// finished mathematical target, with what a consumer needs to use it
///
/// The target gives the applied gain and the transfer, whether the author described a gain or a sensitivity. It owns
/// everything that it evaluates, so it can outlive the config and the builder.
///
/// It is valid over [0, domain_end], apart from any positive coordinate before first_query. A production sensitivity is
/// integrated for queries from its first query on, and rejects positive coordinates before that, where nothing assessed
/// its accuracy. A gain evaluates its curve directly, so it has no such limit.
template <typename t_target_t, std::floating_point t_scalar_t> struct interpreted_target_t
{
    using target_t = t_target_t;
    using scalar_t = t_scalar_t;

    target_t target;
    scalar_t domain_end;

    /// smallest positive coordinate that the target accepts; zero if it accepts all of them
    scalar_t first_query = 0;

    /// every distinct critical point that the curve reports strictly inside the domain, in order
    ///
    /// This can include points that were too close together for quadrature to use.
    std::vector<scalar_t> critical_points;

    /// not present for a gain, which is not integrated
    std::optional<integration_report_t<scalar_t>> integration{};
};

/// builds the target that the active authored curve describes and passes it to a continuation
///
/// This continues from the authored curve builder, and works the same way. The stages run in this order:
///
///     shaped curve -> critical points -> interpreted target -> consumer
///
/// The type of the target depends on the curve and on its interpretation, so the consumer is called from inside the
/// branch that knows both. It receives a concrete interpreted_target_t by value, and may keep it.
///
/// Exactly one continuation runs, exactly once, and its result is returned. The failure continuation receives only the
/// errors that the curve builder reports to it.
///
/// Every later stage reports failure by throwing, as does evaluating the curve in any stage. These exceptions pass
/// through unchanged, before either continuation runs. An exception from the consumer passes through as well, so a
/// caller that must tell the two apart should have its consumer keep the target, and use it after this returns.
template <std::floating_point t_scalar_t, typename t_curve_builder_t, typename t_critical_point_builder_t,
    typename t_gain_target_builder_t, typename t_sensitivity_target_builder_t>
struct interpreted_target_builder_t
{
    using scalar_t = t_scalar_t;
    using curve_builder_t = t_curve_builder_t;
    using critical_point_builder_t = t_critical_point_builder_t;
    using gain_target_builder_t = t_gain_target_builder_t;
    using sensitivity_target_builder_t = t_sensitivity_target_builder_t;

    using admission_error_t = curve_builder_t::admission_error_t;
    using curve_error_t = curve_builder_t::curve_error_t;
    using input_shaping_error_t = curve_builder_t::input_shaping_error_t;
    using shaping_error_t = curve_builder_t::shaping_error_t;

    /// holds any error passed to the failure continuation, for a consumer that does not handle each type separately
    using error_t = curve_builder_t::error_t;

    /// names what a failure continuation returns, which is also what the consumer must return
    template <typename fail_t> using result_t = std::invoke_result_t<fail_t&, admission_error_t>;

    [[no_unique_address]] curve_builder_t build_curve;
    [[no_unique_address]] critical_point_builder_t build_critical_points;
    [[no_unique_address]] gain_target_builder_t build_gain_target;
    [[no_unique_address]] sensitivity_target_builder_t build_sensitivity_target;

    /// builds a target that is usable over [0, domain_end]
    ///
    /// \param consume called as consume(interpreted_target) with the finished target, which owns everything it needs
    /// \param fail called as fail(error) with the unconverted error type of the stage that failed
    template <typename consume_t, typename fail_t>
        requires std::invocable<fail_t&, admission_error_t> && std::invocable<fail_t&, curve_error_t>
        && std::invocable<fail_t&, input_shaping_error_t> && std::invocable<fail_t&, shaping_error_t>
    [[nodiscard]] auto operator()(curves_t const& curves, scalar_t domain_end, consume_t&& consume, fail_t&& fail) const
        -> result_t<fail_t>
    {
        return build_curve(
            curves, domain_end,
            [&](auto curve, curves::curve_interpretation_t interpretation) -> result_t<fail_t> {
                return build_target<result_t<fail_t>>(std::move(curve), interpretation, domain_end, consume);
            },
            fail);
    }

private:
    // finishes the target for the authored interpretation, inside the branch that knows its type
    template <typename return_t, typename curve_t, typename consume_t>
    auto build_target(curve_t curve, curves::curve_interpretation_t interpretation, scalar_t domain_end,
        consume_t& consume) const -> return_t
    {
        auto critical_points = build_critical_points(curve, domain_end);

        switch (interpretation)
        {
            case curves::curve_interpretation_t::gain:
                return consume(
                    assemble(build_gain_target(std::move(curve)), domain_end, std::move(critical_points.all)));
            case curves::curve_interpretation_t::sensitivity:
            {
                auto result = build_sensitivity_target(std::move(curve), domain_end, critical_points.integration);
                auto const first_query = result.target.first_query;
                return consume(
                    assemble(std::move(result.target), domain_end, std::move(critical_points.all), first_query,
                        integration_report_t<scalar_t>{
                            .achieved_error = result.achieved_error,
                            .max_error = result.max_error,
                            .refinement_limited = result.refinement_limited,
                            .limited_gain_error = result.limited_gain_error,
                        }));
            }
        }

        std::unreachable();
    }

    // names the product from the type of its target
    template <typename target_t>
    static auto assemble(target_t target, scalar_t domain_end, std::vector<scalar_t> critical_points,
        scalar_t first_query = 0, std::optional<integration_report_t<scalar_t>> integration = std::nullopt)
        -> interpreted_target_t<target_t, scalar_t>
    {
        return {
            .target = std::move(target),
            .domain_end = domain_end,
            .first_query = first_query,
            .critical_points = std::move(critical_points),
            .integration = integration,
        };
    }
};

} // namespace crv::model::construction
