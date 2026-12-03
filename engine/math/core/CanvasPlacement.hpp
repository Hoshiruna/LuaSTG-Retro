#pragma once

#include "core/Vector2.hpp"
#include <algorithm>
#include <cmath>

namespace core
{
    enum class CanvasScalingMode : uint8_t
    {
        stretch,
        aspect_ratio,
        integer_aspect_ratio,
    };

    struct CanvasPlacement
    {
        Vector2F offset;
        Vector2F size;
        Vector2F scale;
        bool point_sampler{};
    };

    // All dimensions are in pixels. Input in logical window units must be converted first.
    [[nodiscard]] inline CanvasPlacement calcCanvasPlacement(
        const Vector2U drawable_size, const Vector2U canvas_size, const CanvasScalingMode mode) noexcept
    {
        if(!drawable_size.x || !drawable_size.y || !canvas_size.x || !canvas_size.y) {
            return {};
        }
        const Vector2F drawable{ static_cast<float>(drawable_size.x), static_cast<float>(drawable_size.y) };
        const Vector2F canvas{ static_cast<float>(canvas_size.x), static_cast<float>(canvas_size.y) };
        const Vector2F scale = drawable / canvas;
        if(mode == CanvasScalingMode::stretch) {
            return { {}, drawable, scale, false };
        }
        const float fit = (std::min)(scale.x, scale.y);
        const bool point_sampler = mode == CanvasScalingMode::integer_aspect_ratio && fit >= 1.0f;
        const float uniform_scale = point_sampler ? std::floor(fit) : fit;
        const Vector2F size = canvas * uniform_scale;
        return { (drawable - size) * 0.5f, size, { uniform_scale, uniform_scale }, point_sampler };
    }
}
