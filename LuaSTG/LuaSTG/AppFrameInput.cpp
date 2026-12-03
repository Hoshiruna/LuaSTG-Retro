#include "AppFrame.h"
#include "core/InputSystem.hpp"

namespace luastg
{
    core::Vector2F AppFrame::GetMousePosition(const bool no_flip, bool* const inside, const bool raw) noexcept
    {
        const auto& input = core::InputSystem::getInstance();
        const auto mouse = raw ? input.getRawMouseState() : input.getMouseState();
        auto* const app = GetAppModel();
        auto* const window = app->getWindow();
        auto* const swapchain = app->getSwapChain();
        const auto mapped = core::mapMouseToCanvas(
            { mouse.x, mouse.y }, window->getSize(), window->getPixelSize(), swapchain->getCanvasSize(),
            core::Graphics::toCanvasScalingMode(swapchain->getScalingMode()), !no_flip);
        if(inside != nullptr) {
            *inside = mapped.inside;
        }
        return mapped.position;
    }

}
