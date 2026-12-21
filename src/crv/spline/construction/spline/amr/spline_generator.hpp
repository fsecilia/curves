// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>

#include <algorithm>
#include <cassert>
#include <concepts>
#include <expected>
#include <utility>

namespace crv::spline {

template <std::floating_point scalar_t, typename x_t, typename spline_t, typename typestates_t,
    typename refinement_pool_t, typename refinement_pool_seeder_t, typename refiner_t, typename assembler_t>
class spline_generator_t
{
public:
    using critical_points_t = refinement_pool_seeder_t::critical_points_t;
    using workspace_t = typestates_t::workspace_t;
    using unassembled_t = typestates_t::unassembled_t;
    using error_t = refiner_t::error_t;
    using result_t = std::expected<void, error_t>;

    static_assert(std::same_as<typename refinement_pool_seeder_t::error_t, error_t>);
    static_assert(std::same_as<typename refiner_t::result_t::value_type, unassembled_t>);
    static_assert(std::same_as<typename assembler_t::error_t, error_t>);

    constexpr spline_generator_t(refinement_pool_seeder_t seed_refinement_pool, refiner_t refine, assembler_t assemble)
        : spline_generator_t{std::move(seed_refinement_pool), std::move(refine), std::move(assemble), {}}
    {}

    constexpr spline_generator_t(
        refinement_pool_seeder_t seed_refinement_pool, refiner_t refine, assembler_t assemble, workspace_t workspace)
        : seed_refinement_pool_{std::move(seed_refinement_pool)}, refine_{std::move(refine)},
          assemble_{std::move(assemble)}, workspace_{std::move(workspace)}
    {}

    /// builds spline from target, with a knot at each critical point
    ///
    /// Critical points may be unsorted and may repeat. After that normalization, a point outside the open domain or a
    /// partition beyond the segment budget is an error. The spline is unchanged on failure.
    template <typename target_t>
    constexpr auto operator()(auto& spline, target_t&& target, critical_points_t critical_points) -> result_t
    {
        // A failed request may leave partially constructed intervals in the workspace.
        workspace_.clear();

        std::ranges::sort(critical_points);
        auto const duplicates = std::ranges::unique(critical_points);
        critical_points.erase(duplicates.begin(), duplicates.end());

        auto unseeded_state = typename typestates_t::initial_t{workspace_};
        auto const& construction_target = target;
        auto unrefined_state = seed_refinement_pool_(std::move(unseeded_state), construction_target, critical_points);
        if (!unrefined_state) return std::unexpected{unrefined_state.error()};

        auto unassembled_state = refine_(std::move(*unrefined_state), construction_target);
        if (!unassembled_state) return std::unexpected{std::move(unassembled_state).error()};

        // The state's refinement report ends here. Returning it needs a public result type, which is a later change.
        // Until then, a spline above its tolerance is not reported to the caller.
        auto const assembly_result = assemble_(std::move(*unassembled_state), spline);
        if (!assembly_result) return std::unexpected{assembly_result.error()};

        assert(workspace_.empty());
        return {};
    }

private:
    refinement_pool_seeder_t seed_refinement_pool_;
    refiner_t refine_;
    assembler_t assemble_;
    workspace_t workspace_;
};

template <typename policy_t> struct spline_generator_factory_t
{
    using scalar_t = policy_t::scalar_t;
    using product_t = policy_t::spline_generator_t;

    /// assembles a generator that converges to global_tolerance
    ///
    /// The tolerance is admitted while the assessor is constructed, before a generator exists to sample a target.
    ///
    /// \throws spline_tolerance_exception_t<scalar_t> unless global_tolerance is finite and nonnegative
    [[nodiscard]] auto operator()(scalar_t global_tolerance) const -> product_t
    {
        return typename policy_t::spline_generator_t{typename policy_t::refinement_pool_seeder_t{.create_subdomain = {},
                                                         .create_interval = create_interval_factory()},
            typename policy_t::refiner_t{
                .assess_approximation = typename policy_t::approximation_assessor_t{global_tolerance},
                .classify_geometry = {},
                .subdivide = {.bisect = {}, .create_interval = create_interval_factory()},
            },
            typename policy_t::assembler_t{
                .sort_intervals = {},
                .project_segments = {},
                .prepare_locator_keys = {},
                .validate_segment_locator = typename policy_t::segment_locator_validator_t{},
                .extend_tangent =
                    typename policy_t::tangent_extender_t{
                        .y_limit = policy_t::y_limit,
                        .extract_float = {},
                        .validate = typename policy_t::tangent_validator_t{},
                    },
            }};
    }

    /// assembles the hosted quantization dependencies
    constexpr auto create_segment_factory() const -> typename policy_t::segment_factory_t
    {
        return {
            .quantize_segment = {
                .extract_float = {},
                .search = {
                    .quantize = {.shifter = {}},
                    .build = {
                        .quantize = {.shifter = {}},
                        .validate = {.propagate = {.shifter = typename policy_t::bounds_shifter_t{}}},
                    },
                },
            },
            .pack_segment = {.pack_field = {}},
        };
    }

private:
    constexpr auto create_interval_factory() const -> typename policy_t::interval_factory_t
    {
        return typename policy_t::interval_factory_t{
            .segment_factory = create_segment_factory(),
            .calc_right_gain_slope = {},
            .validate_segment = {.propagate = {.shifter = typename policy_t::bounds_shifter_t{}}},
            .accept_final_endpoint = {},
            .approximant_factory = {},
            .convert_hermite = {},
            .convert_local_coordinate = {},
            .estimate_residual = {},
        };
    }
};

} // namespace crv::spline
