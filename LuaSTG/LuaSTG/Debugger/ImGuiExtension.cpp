#include "ImGuiExtension.h"
#include "LuaHotReload.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <psapi.h>
#endif

#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_stdlib.h"
#include "imgui_freetype.h"
#include "imgui_impl_sdl3.h"
#include <SDL3/SDL.h>
#if defined(LUASTG_GRAPHICS_SDLGPU)
#define LUASTG_IMGUI_SDL_INIT ImGui_ImplSDL3_InitForSDLGPU
#else
#define LUASTG_IMGUI_SDL_INIT ImGui_ImplSDL3_InitForD3D
#endif
#include "Core/Graphics/Runtime.hpp"
#include <limits>
#include <cmath>
#include "implot.h"

#include "lua.hpp"
#include "lua_imgui.hpp"

#include "core/Configuration.hpp"
#include "core/InputSystem.hpp"
#include "sdl/EventDispatcher.hpp"
#include "sdl/Window.hpp"
#include "utf8.hpp"

#include "AppFrame.h"
#include "LuaBinding/LuaWrapper.hpp"

using std::string_view_literals::operator""sv;

namespace
{
#ifdef _WIN32
    struct ProcessMemoryCountersEx2
    {
        PROCESS_MEMORY_COUNTERS_EX counters;
        SIZE_T private_working_set_size;
        ULONG64 shared_commit_usage;
    };
#endif

    std::string toReadableDataSize(uint64_t const size)
    {
        int count{};
        char buffer[64]{};
        if(size < UINT64_C(1024)) {
            count = std::snprintf(buffer, 64, "%u B", static_cast<uint32_t>(size));
        } else if(size < UINT64_C(1024) * 1024) {
            count = std::snprintf(buffer, 64, "%.2f KiB", static_cast<double>(size) / 1024.0);
        } else if(size < UINT64_C(1024) * 1024 * 1024) {
            count = std::snprintf(buffer, 64, "%.2f MiB", static_cast<double>(size) / 1024.0 / 1024.0);
        } else {
            count = std::snprintf(buffer, 64, "%.2f GiB", static_cast<double>(size) / 1024.0 / 1024.0 / 1024.0);
        }
        return { buffer, static_cast<size_t>(count) };
    }

    template<typename T>
    void plotInfLinesStyled(char const* label_id, T const* values, int count, ImPlotInfLinesFlags flags, ImVec4 const& color)
    {
#if defined(IMPLOT_VERSION_NUM) && IMPLOT_VERSION_NUM >= 10000
        ImPlot::PlotInfLines(label_id, values, count, {
                                                          ImPlotProp_LineColor,
                                                          color,
                                                          ImPlotProp_Flags,
                                                          flags,
                                                      });
#else
        ImPlot::SetNextLineStyle(color);
        ImPlot::PlotInfLines(label_id, values, count, flags);
#endif
    }

    template<typename T>
    void plotShadedAlpha(char const* label_id, T const* xs, T const* ys, int count, float alpha)
    {
#if defined(IMPLOT_VERSION_NUM) && IMPLOT_VERSION_NUM >= 10000
        ImPlot::PlotShaded(label_id, xs, ys, count, 0.0, { ImPlotProp_FillAlpha, alpha });
#else
        ImPlot::PushStyleVar(ImPlotStyleVar_FillAlpha, alpha);
        ImPlot::PlotShaded(label_id, xs, ys, count);
        ImPlot::PopStyleVar();
#endif
    }

    template<typename T>
    void plotShadedAlpha(char const* label_id, T const* xs, T const* ys1, T const* ys2, int count, float alpha)
    {
#if defined(IMPLOT_VERSION_NUM) && IMPLOT_VERSION_NUM >= 10000
        ImPlot::PlotShaded(label_id, xs, ys1, ys2, count, { ImPlotProp_FillAlpha, alpha });
#else
        ImPlot::PushStyleVar(ImPlotStyleVar_FillAlpha, alpha);
        ImPlot::PlotShaded(label_id, xs, ys1, ys2, count);
        ImPlot::PopStyleVar();
#endif
    }
}

namespace imgui
{
    class MemoryUsageWindow
    {
    public:
        void show(bool* is_open = nullptr)
        {
#define format_size(x) (toReadableDataSize(x).c_str())
            if(is_open == nullptr || (is_open != nullptr && *is_open)) {
                if(m_want_fit_window_size) {
                    m_want_fit_window_size = false;
                    ImGui::SetNextWindowSize(ImVec2(), ImGuiCond_Always);
                }
                if(ImGui::Begin("Memory Usage", is_open)) {
                    if(ImGui::Checkbox("More Informations", &m_more_details)) {
                        m_want_fit_window_size = true;
                    }
                    ImGui::SameLine();
                    if(ImGui::Button("Auto Size")) {
                        m_want_fit_window_size = true;
                    }
#ifdef _WIN32
                    if(ImGui::CollapsingHeader("Global", ImGuiTreeNodeFlags_DefaultOpen)) {
                        MEMORYSTATUSEX info = { sizeof(MEMORYSTATUSEX) };
                        if(GlobalMemoryStatusEx(&info)) {
                            if(m_more_details)
                                ImGui::Text("MemoryLoad: %u%%", info.dwMemoryLoad);
                            if(m_more_details)
                                ImGui::Text("TotalPhys: %s", format_size(info.ullTotalPhys));
                            if(m_more_details)
                                ImGui::Text("UsedPhys: %s", format_size(info.ullTotalPhys - info.ullAvailPhys));
                            if(m_more_details)
                                ImGui::Text("AvailPhys: %s", format_size(info.ullAvailPhys));
                            if(m_more_details)
                                ImGui::Text("TotalPageFile: %s", format_size(info.ullTotalPageFile));
                            if(m_more_details)
                                ImGui::Text("UsedPageFile: %s", format_size(info.ullTotalPageFile - info.ullAvailPageFile));
                            if(m_more_details)
                                ImGui::Text("AvailPageFile: %s", format_size(info.ullAvailPageFile));
                            if(m_more_details)
                                ImGui::Text("TotalVirtual: %s", format_size(info.ullTotalVirtual));
                            ImGui::Text("UsedVirtual: %s", format_size(info.ullTotalVirtual - info.ullAvailVirtual));
                            if(m_more_details)
                                ImGui::Text("AvailVirtual: %s", format_size(info.ullAvailVirtual));
                            if(m_more_details)
                                ImGui::Text("AvailExtendedVirtual: %s", format_size(info.ullAvailExtendedVirtual));
                        }
                    }
                    if(ImGui::CollapsingHeader("Process", ImGuiTreeNodeFlags_DefaultOpen)) {
                        HANDLE process = GetCurrentProcess();
                        ProcessMemoryCountersEx2 info{};
                        BOOL result{};
                        if(m_process_memory_counters_v3) {
                            info.counters.cb = sizeof(ProcessMemoryCountersEx2);
                            result = GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&info), info.counters.cb);
                            if(!result) {
                                m_process_memory_counters_v3 = false;
                            }
                        } else if(m_process_memory_counters_v2) {
                            info.counters.cb = sizeof(PROCESS_MEMORY_COUNTERS_EX);
                            result = GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&info), info.counters.cb);
                            if(!result) {
                                m_process_memory_counters_v2 = false;
                            }
                        } else {
                            info.counters.cb = sizeof(PROCESS_MEMORY_COUNTERS);
                            result = GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&info), info.counters.cb);
                        }
                        if(m_more_details) {
                            if(m_process_memory_counters_v3) {
                                ImGui::TextUnformatted("Current API Version: 3");
                            } else if(m_process_memory_counters_v2) {
                                ImGui::TextUnformatted("Current API Version: 2");
                            } else {
                                ImGui::TextUnformatted("Current API Version: 1");
                            }
                        }
                        if(result) {
                            if(m_more_details)
                                ImGui::Text("PageFaultCount: %u", info.counters.PageFaultCount);
                            ImGui::Text("PeakWorkingSetSize: %s", format_size(info.counters.PeakWorkingSetSize));
                            ImGui::Text("WorkingSetSize: %s", format_size(info.counters.WorkingSetSize));
                            if(m_more_details)
                                ImGui::Text("QuotaPeakPagedPoolUsage: %s", format_size(info.counters.QuotaPeakPagedPoolUsage));
                            if(m_more_details)
                                ImGui::Text("QuotaPagedPoolUsage: %s", format_size(info.counters.QuotaPagedPoolUsage));
                            if(m_more_details)
                                ImGui::Text("QuotaPeakNonPagedPoolUsage: %s", format_size(info.counters.QuotaPeakNonPagedPoolUsage));
                            if(m_more_details)
                                ImGui::Text("QuotaNonPagedPoolUsage: %s", format_size(info.counters.QuotaNonPagedPoolUsage));
                            ImGui::Text("PagefileUsage: %s", format_size(info.counters.PagefileUsage));
                            ImGui::Text("PeakPagefileUsage: %s", format_size(info.counters.PeakPagefileUsage));
                            if(m_process_memory_counters_v2) {
                                ImGui::Text("PrivateUsage: %s", format_size(info.counters.PrivateUsage));
                            }
                            if(m_process_memory_counters_v3) {
                                ImGui::Text("PrivateWorkingSetSize: %s", format_size(info.private_working_set_size));
                                ImGui::Text("SharedCommitUsage: %s", format_size(info.shared_commit_usage));
                            }
                        }
                    }
#else
                    ImGui::TextUnformatted("System and process memory statistics are unavailable on this platform.");
#endif
                    if(ImGui::CollapsingHeader("Lua", ImGuiTreeNodeFlags_DefaultOpen)) {
                        lua_State* L = LAPP.GetLuaEngine();
                        auto const vm_kb = lua_gc(L, LUA_GCCOUNT, 0);
                        auto const vm_b = lua_gc(L, LUA_GCCOUNTB, 0);
                        auto const size = static_cast<uint64_t>(vm_kb) * 1024 + static_cast<uint64_t>(vm_b);
                        ImGui::Text("Lua Virtual Machine: %s", format_size(size));
                    }
                    if(ImGui::CollapsingHeader("Graphics", ImGuiTreeNodeFlags_DefaultOpen)) {
                        auto const info = LAPP.GetAppModel()->getDevice()->getMemoryUsageStatistics();
                        auto showMemory = [&](const char* name, const core::Graphics::DeviceMemoryUsageStatistics::DeviceMemoryUsage& memory) {
                            if(!memory.available) {
                                ImGui::Text("%s: unavailable", name);
                                return;
                            }
                            ImGui::Text("%s Current Usage: %s", name, format_size(memory.current_usage));
                            if(m_more_details) {
                                ImGui::Text("%s Budget: %s", name, format_size(memory.budget));
                                ImGui::Text("%s Available For Reservation: %s", name, format_size(memory.available_for_reservation));
                                ImGui::Text("%s Current Reservation: %s", name, format_size(memory.current_reservation));
                            }
                        };
                        showMemory("Local", info.local);
                        showMemory("Non-Local", info.non_local);
                    }
                }
                ImGui::End();
            }
#undef format_size
        }

        static MemoryUsageWindow& getInstance()
        {
            static MemoryUsageWindow instance;
            return instance;
        }

    private:
        MemoryUsageWindow() = default;

        bool m_want_fit_window_size{ true };
        bool m_more_details{ true };
        bool m_process_memory_counters_v3{ true };
        bool m_process_memory_counters_v2{ true };
    };
}

// lua imgui backend binding

namespace
{
    struct ImGuiDisplayMapping
    {
        ImVec2 display_size{};
        ImVec2 offset{};
        ImVec2 scale{ 1.0f, 1.0f };

        [[nodiscard]] bool isEnabled() const noexcept
        {
            return display_size.x > 0.0f && display_size.y > 0.0f;
        }

        [[nodiscard]] ImVec2 windowToDisplay(ImVec2 position) const noexcept
        {
            return { (position.x - offset.x) * scale.x, (position.y - offset.y) * scale.y };
        }

        [[nodiscard]] ImVec2 displayToWindow(ImVec2 position) const noexcept
        {
            return { position.x / scale.x + offset.x, position.y / scale.y + offset.y };
        }
    };

    ImGuiDisplayMapping g_imgui_display_mapping;

    // SDL compares new positions with the last queued position in window units.
    // Restore those units during each backend call, then map only its new events.
    class ImGuiWindowCoordinates
    {
    public:
        ImGuiWindowCoordinates()
        {
            if(!g_imgui_display_mapping.isEnabled()) {
                return;
            }
            auto& context = *ImGui::GetCurrentContext();
            m_first_event = context.InputEventsQueue.Size;
            m_mouse_position = context.IO.MousePos;
            if(ImGui::IsMousePosValid(&m_mouse_position)) {
                context.IO.MousePos = g_imgui_display_mapping.displayToWindow(m_mouse_position);
            }
            for(int index = m_first_event - 1; index >= 0; --index) {
                auto& event = context.InputEventsQueue[index];
                if(event.Type == ImGuiInputEventType_MousePos) {
                    m_previous_event = index;
                    m_previous_position = { event.MousePos.PosX, event.MousePos.PosY };
                    if(ImGui::IsMousePosValid(&m_previous_position)) {
                        const auto position = g_imgui_display_mapping.displayToWindow(m_previous_position);
                        event.MousePos.PosX = position.x;
                        event.MousePos.PosY = position.y;
                    }
                    break;
                }
            }
        }

        ~ImGuiWindowCoordinates()
        {
            if(m_first_event < 0) {
                return;
            }
            auto& context = *ImGui::GetCurrentContext();
            context.IO.MousePos = m_mouse_position;
            if(m_previous_event >= 0) {
                auto& event = context.InputEventsQueue[m_previous_event];
                event.MousePos.PosX = m_previous_position.x;
                event.MousePos.PosY = m_previous_position.y;
            }
            for(int index = m_first_event; index < context.InputEventsQueue.Size; ++index) {
                auto& event = context.InputEventsQueue[index];
                if(event.Type == ImGuiInputEventType_MousePos) {
                    const ImVec2 position{ event.MousePos.PosX, event.MousePos.PosY };
                    if(ImGui::IsMousePosValid(&position)) {
                        const auto mapped = g_imgui_display_mapping.windowToDisplay(position);
                        event.MousePos.PosX = mapped.x;
                        event.MousePos.PosY = mapped.y;
                    }
                }
            }
        }

        ImGuiWindowCoordinates(const ImGuiWindowCoordinates&) = delete;
        ImGuiWindowCoordinates& operator=(const ImGuiWindowCoordinates&) = delete;

    private:
        int m_first_event{ -1 };
        int m_previous_event{ -1 };
        ImVec2 m_mouse_position{};
        ImVec2 m_previous_position{};
    };

    void setImGuiImeData(ImGuiContext*, ImGuiViewport*, ImGuiPlatformImeData* data)
    {
        auto* const window = static_cast<core::WindowSDL3*>(LAPP.GetAppModel()->getWindow());
        std::optional<SDL_Rect> area;
        if(data->WantVisible) {
            ImVec2 position = data->InputPos;
            float height = data->InputLineHeight;
            if(g_imgui_display_mapping.isEnabled()) {
                position = g_imgui_display_mapping.displayToWindow(position);
                height /= g_imgui_display_mapping.scale.y;
            }
            area = SDL_Rect{ static_cast<int>(position.x), static_cast<int>(position.y), 1, std::max(1, static_cast<int>(height)) };
        }
        window->setEditorTextInput(data->WantVisible || data->WantTextInput, area);
    }

    // SetDisplayTransform(width, height, offset_x, offset_y, scale_x, scale_y).
    // display = (window - offset) * scale. Call before backend.NewFrame().
    // SetDisplayTransform() restores window coordinates.
    int lib_SetDisplayTransform(lua_State* L)
    {
        ImGuiDisplayMapping mapping;
        if(!lua_isnoneornil(L, 1)) {
            float values[] = {
                static_cast<float>(luaL_checknumber(L, 1)),
                static_cast<float>(luaL_checknumber(L, 2)),
                static_cast<float>(luaL_optnumber(L, 3, 0.0)),
                static_cast<float>(luaL_optnumber(L, 4, 0.0)),
                static_cast<float>(luaL_optnumber(L, 5, 1.0)),
                static_cast<float>(luaL_optnumber(L, 6, 1.0)),
            };
            for(int index = 0; index < 6; ++index) {
                luaL_argcheck(L, std::isfinite(values[index]), index + 1, "expected a finite number");
            }
            luaL_argcheck(L, values[0] > 0.0f, 1, "display width must be positive");
            luaL_argcheck(L, values[1] > 0.0f, 2, "display height must be positive");
            luaL_argcheck(L, values[4] > 0.0f, 5, "mouse scale must be positive");
            luaL_argcheck(L, values[5] > 0.0f, 6, "mouse scale must be positive");
            mapping = { { values[0], values[1] }, { values[2], values[3] }, { values[4], values[5] } };
        }

        if(mapping.display_size.x == g_imgui_display_mapping.display_size.x
            && mapping.display_size.y == g_imgui_display_mapping.display_size.y
            && mapping.offset.x == g_imgui_display_mapping.offset.x
            && mapping.offset.y == g_imgui_display_mapping.offset.y
            && mapping.scale.x == g_imgui_display_mapping.scale.x
            && mapping.scale.y == g_imgui_display_mapping.scale.y) {
            return 0;
        }

        // Events may already be queued when Lua updates the presentation mapping.
        auto& events = ImGui::GetCurrentContext()->InputEventsQueue;
        for(auto& event : events) {
            if(event.Type == ImGuiInputEventType_MousePos) {
                const ImVec2 position{ event.MousePos.PosX, event.MousePos.PosY };
                if(ImGui::IsMousePosValid(&position)) {
                    const auto window_position = g_imgui_display_mapping.displayToWindow(position);
                    const auto mapped = mapping.windowToDisplay(window_position);
                    event.MousePos.PosX = mapped.x;
                    event.MousePos.PosY = mapped.y;
                }
            }
        }
        g_imgui_display_mapping = mapping;
        auto& imgui_context = *ImGui::GetCurrentContext();
        if(imgui_context.PlatformIO.Platform_SetImeDataFn == &setImGuiImeData && imgui_context.PlatformImeDataPrev.WantVisible) {
            // Moving the canvas doesn't change ImGui's reported caret position.
            setImGuiImeData(&imgui_context, nullptr, &imgui_context.PlatformImeDataPrev);
        }
        auto const window = LAPP.GetAppModel()->getWindow()->getSDLWindow();
        if(SDL_GetMouseFocus() == window && !SDL_GetWindowRelativeMouseMode(window)) {
            const ImGuiWindowCoordinates window_coordinates;
            float x{}, y{};
            SDL_GetMouseState(&x, &y);
            ImGui::GetIO().AddMousePosEvent(x, y);
        }
        return 0;
    }

    void showParticleSystemEditor(bool* p_open, luastg::IParticlePool* sys)
    {
        struct EditorData
        {
            bool bContinuous = false;
            bool bSyncParticleLife = false;
            bool bSyncSpeed = false;
            bool bSyncGravity = false;
            bool bSyncRadialAccel = false;
            bool bSyncTangentialAccel = false;
            bool bSyncSize = false;
            bool bSyncSpin = false;
            bool bSyncAlpha = false;
            int nBlendMode = 0;
        };
        static std::unordered_map<void*, EditorData> g_EditorData;
        if(ImGui::Begin("Particle System Editor", p_open)) {
            if(sys) {
                auto& info = sys->GetParticleSystemInfo();
                if(g_EditorData.find(&info) == g_EditorData.end()) {
                    g_EditorData.emplace(&info, EditorData{
                                                    .bContinuous = (info.fLifetime - (-1.0f)) < std::numeric_limits<float>::min(),
                                                    .bSyncParticleLife = false,
                                                    .bSyncSpeed = false,
                                                    .bSyncGravity = false,
                                                    .bSyncRadialAccel = false,
                                                    .bSyncTangentialAccel = false,
                                                    .bSyncSize = false,
                                                    .bSyncSpin = false,
                                                    .bSyncAlpha = false,
                                                    .nBlendMode = sys->GetBlendMode() == luastg::BlendMode::MulAdd ? 0 : 1,
                                                });
                }
                auto& data = g_EditorData[&info];

                auto widgetSyncMinMax = [](std::string_view name, float& minv, float& maxv, float a, float b, bool& sync) -> void {
                    std::string checkbox_text = "Sync##";
                    checkbox_text.append(name);
                    std::string min_text = "Min##";
                    min_text.append(name);
                    std::string max_text = "Max##";
                    max_text.append(name);
                    ImGui::AlignTextToFramePadding();
                    ImGui::Text(name.data());
                    ImGui::SameLine();
                    if(ImGui::Checkbox(checkbox_text.data(), &sync)) {
                        if(sync) {
                            maxv = minv;
                        }
                    }
                    if(sync) {
                        if(ImGui::SliderFloat(min_text.data(), &minv, a, b)) {
                            maxv = minv;
                        }
                        if(ImGui::SliderFloat(max_text.data(), &maxv, a, b)) {
                            minv = maxv;
                        }
                    } else {
                        ImGui::SliderFloat(min_text.data(), &minv, a, b);
                        ImGui::SliderFloat(max_text.data(), &maxv, a, b);
                    }
                };

                auto widgetSyncStartEndVar = [](std::string_view name, float& begv, float& endv, float& varv, float a, float b, bool& sync) -> void {
                    std::string checkbox_text = "Sync##";
                    checkbox_text.append(name);
                    std::string beg_text = "Start##";
                    beg_text.append(name);
                    std::string end_text = "End##";
                    end_text.append(name);
                    std::string var_text = "Variation##";
                    var_text.append(name);
                    ImGui::AlignTextToFramePadding();
                    ImGui::Text(name.data());
                    ImGui::SameLine();
                    if(ImGui::Checkbox(checkbox_text.data(), &sync)) {
                        if(sync) {
                            endv = begv;
                        }
                    }
                    if(sync) {
                        if(ImGui::SliderFloat(beg_text.data(), &begv, a, b)) {
                            endv = begv;
                        }
                        if(ImGui::SliderFloat(end_text.data(), &endv, a, b)) {
                            begv = endv;
                        }
                    } else {
                        ImGui::SliderFloat(beg_text.data(), &begv, a, b);
                        ImGui::SliderFloat(end_text.data(), &endv, a, b);
                    }
                    ImGui::SliderFloat(var_text.data(), &varv, 0.0f, 1.0f);
                };

                if(ImGui::CollapsingHeader("System Information")) {
                    ImGui::LabelText("Particle Alive", "%u", (uint32_t)sys->GetAliveCount());
                    ImGui::LabelText("FPS", "%.2f", LAPP.GetFPS());
                }

                if(ImGui::CollapsingHeader("System Parameter")) {
                    if(!data.bContinuous) {
                        if(info.fLifetime < 0.0f) {
                            info.fLifetime = 5.0f;
                        }
                        ImGui::SliderFloat("System Lifetime", &info.fLifetime, 0.0f, 10.0f);
                    } else {
                        float fFake = 5.0f;
                        ImGui::SliderFloat("System Lifetime", &fFake, 0.0f, 10.0f);
                    }
                    ImGui::Checkbox("Continuous", &data.bContinuous);
                    if(data.bContinuous) {
                        info.fLifetime = -1.0f;
                    }
                    ImGui::Separator();

                    ImGui::SliderInt("Emission", &info.nEmission, 0, 1000, "%d (p/sec)");
                    ImGui::Separator();

                    widgetSyncMinMax("Particle Lifetime", info.fParticleLifeMin, info.fParticleLifeMax, 0.0f, 5.0f, data.bSyncParticleLife);
                    ImGui::Separator();

                    char const* const chBlendMode[2] = {
                        "Add",
                        "Alpha",
                    };
                    if(ImGui::Combo("Blend Mode", &data.nBlendMode, chBlendMode, 2)) {
                        sys->SetBlendMode(data.nBlendMode == 0 ? luastg::BlendMode::MulAdd : luastg::BlendMode::MulAlpha);
                    }
                }

                if(ImGui::CollapsingHeader("Particle Movement")) {
                    if(info.bRelative) {
                        float fDir = info.fDirection;
                        ImGui::SliderAngle("Direction", &fDir, 0.0f, 360.0f);
                    } else {
                        ImGui::SliderAngle("Direction", &info.fDirection, 0.0f, 360.0f);
                    }
                    ImGui::Checkbox("Relative", &info.bRelative);
                    ImGui::Separator();

                    ImGui::SliderAngle("Spread", &info.fSpread, 0.0f, 360.0f);
                    ImGui::Separator();

                    widgetSyncMinMax("Start Speed", info.fSpeedMin, info.fSpeedMax, -300.0f, 300.0f, data.bSyncSpeed);
                    ImGui::Separator();

                    widgetSyncMinMax("Gravity", info.fGravityMin, info.fGravityMax, -900.0f, 900.0f, data.bSyncGravity);
                    ImGui::Separator();

                    widgetSyncMinMax("Radial Acceleration", info.fRadialAccelMin, info.fRadialAccelMax, -900.0f, 900.0f, data.bSyncRadialAccel);
                    ImGui::Separator();

                    widgetSyncMinMax("Tangential Acceleration", info.fTangentialAccelMin, info.fTangentialAccelMax, -900.0f, 900.0f, data.bSyncGravity);
                }

                if(ImGui::CollapsingHeader("Particle Appearance")) {
                    widgetSyncStartEndVar("Particle Size", info.fSizeStart, info.fSizeEnd, info.fSizeVar, 1.0f / 32.0f, 100.0f / 32.0f, data.bSyncSize);
                    ImGui::Separator();

                    widgetSyncStartEndVar("Particle Spin", info.fSpinStart, info.fSpinEnd, info.fSpinVar, -50.0f, 50.0f, data.bSyncSpin);
                    ImGui::Separator();

                    widgetSyncStartEndVar("Particle Alpha", info.colColorStart[3], info.colColorEnd[3], info.fAlphaVar, 0.0f, 1.0f, data.bSyncAlpha);
                    ImGui::Separator();

                    ImGui::AlignTextToFramePadding();
                    ImGui::Text("Particle Color");
                    ImGui::ColorEdit3("Start##Particle Color", info.colColorStart);
                    ImGui::ColorEdit3("End##Particle Color", info.colColorEnd);
                    ImGui::SliderFloat("Variation##Particle Color", &info.fColorVar, 0.0f, 1.0f);
                }
            }
        }
        ImGui::End();
    }

    int lib_NewFrame(lua_State* L)
    {
        bool const allow_set_cursor = lua_toboolean(L, 1);
        imgui::lua_hot_reload::update(L);
        imgui::updateEngine(allow_set_cursor);
        return 0;
    }
    int lib_RenderDrawData(lua_State* L)
    {
        std::ignore = L;
        imgui::drawEngine();
        return 0;
    }
    // Remove it
    int lib_CacheGlyphFromString(lua_State*)
    {
        return 0;
    }

    int lib_ShowTestInputWindow(lua_State* L)
    {
        if(lua_gettop(L) >= 1) {
            bool v = lua_toboolean(L, 1);
            imgui::showTestInputWindow(&v);
            lua_pushboolean(L, v);
            return 1;
        } else {
            imgui::showTestInputWindow();
            return 0;
        }
    }
    int lib_ShowMemoryUsageWindow(lua_State* L)
    {
        bool v = (lua_gettop(L) >= 1) ? lua_toboolean(L, 1) : true;
        imgui::MemoryUsageWindow::getInstance().show(&v);
        lua_pushboolean(L, v);
        return 1;
    }
    int lib_ShowFrameStatistics(lua_State* L)
    {
        constexpr size_t arr_size = 3600;
        static bool is_init = false;
        static std::vector<double> arr_x;
        static std::vector<double> arr_wait_time;
        static std::vector<double> arr_update_time;
        static std::vector<double> arr_render_time;
        static std::vector<double> arr_present_time;
        static std::vector<double> arr_total_time;
        static std::vector<double> arr_mem_mem;
        static std::vector<double> arr_mem_gpu;
        static std::vector<double> arr_mem_lua;
        static std::vector<double> arr_obj_alloc;
        static std::vector<double> arr_obj_free;
        static std::vector<double> arr_obj_alive;
        static std::vector<double> arr_obj_colli;
        static std::vector<double> arr_obj_colli_cb;
        static std::vector<double> arr_gpu_render_time;
        static size_t arr_index = 0;
        static size_t record_range = 240;
        constexpr size_t record_range_min = 60;
        constexpr size_t record_range_max = 3600;
        static float height = 384.0f;
        static float height_gpu = 384.0f;
        static float height_2 = 384.0f;
        static bool auto_fit = true;
        static bool auto_fit_gpu = true;
        static bool auto_fit_2 = true;

        bool v = (lua_gettop(L) >= 1) ? lua_toboolean(L, 1) : true;
        if(v) {
            if(ImGui::Begin("Frame Statistics", &v)) {
                // data buffer

                if(!is_init) {
                    is_init = true;

                    arr_x.resize(arr_size);
                    for(size_t x = 0; x < arr_size; x += 1) {
                        arr_x[x] = (double)x;
                    }

                    arr_wait_time.resize(arr_size);
                    arr_update_time.resize(arr_size);
                    arr_render_time.resize(arr_size);
                    arr_present_time.resize(arr_size);
                    arr_total_time.resize(arr_size);

                    arr_mem_mem.resize(arr_size);
                    arr_mem_gpu.resize(arr_size);
                    arr_mem_lua.resize(arr_size);

                    arr_obj_alloc.resize(arr_size);
                    arr_obj_free.resize(arr_size);
                    arr_obj_alive.resize(arr_size);
                    arr_obj_colli.resize(arr_size);
                    arr_obj_colli_cb.resize(arr_size);

                    arr_gpu_render_time.resize(arr_size);
                }

                ImGui::SliderScalar("Record Range", sizeof(size_t) == 8 ? ImGuiDataType_U64 : ImGuiDataType_U32, &record_range, &record_range_min, &record_range_max);
                record_range = std::clamp<size_t>(record_range, 2, record_range_max);
                auto const plot_index = static_cast<ImU64>(arr_index);

                // frame time

                if(ImGui::CollapsingHeader("Frame Time")) {
                    auto info = LAPP.GetAppModel()->getFrameStatistics();

                    ImGui::Text("Wait   : %.3fms", info.wait_time * 1000.0);
                    ImGui::Text("Update : %.3fms", info.update_time * 1000.0);
                    ImGui::Text("Render : %.3fms", info.render_time * 1000.0);
                    ImGui::Text("Present: %.3fms", info.present_time * 1000.0);
                    ImGui::Text("Total  : %.3fms", info.total_time * 1000.0);

                    ImGui::SliderFloat("Timeline Height", &height, 256.0f, 512.0f);
                    ImGui::Checkbox("Auto-Fit Y Axis", &auto_fit);

                    arr_update_time[arr_index] = 1000.0 * (info.update_time);
                    arr_render_time[arr_index] = 1000.0 * (info.update_time + info.render_time);
                    arr_present_time[arr_index] = 1000.0 * (info.update_time + info.render_time + info.present_time);
                    arr_wait_time[arr_index] = 1000.0 * (info.update_time + info.render_time + info.present_time + info.wait_time);
                    arr_total_time[arr_index] = 1000.0 * (info.total_time);

                    if(ImPlot::BeginPlot("##Frame Statistics", ImVec2(-1, height), 0)) {
                        //ImPlot::SetupAxes("Frame", "Time", flags, flags);
                        ImPlot::SetupAxisLimits(ImAxis_X1, 0.0, (double)(record_range - 1), ImGuiCond_Always);
                        //ImPlot::SetupAxisLimits(ImAxis_Y1, 0.0, 1000.0 / 18.0, ImGuiCond_Always);
                        if(auto_fit)
                            ImPlot::SetupAxes(NULL, NULL, ImPlotAxisFlags_None, ImPlotAxisFlags_AutoFit | ImPlotAxisFlags_RangeFit);
                        else
                            ImPlot::SetupAxes(NULL, NULL);

                        ImPlot::SetupLegend(ImPlotLocation_North, ImPlotLegendFlags_Horizontal | ImPlotLegendFlags_Outside);

                        static double arr_ms[] = {
                            1000.0 / 60.0,
                            1000.0 / 30.0,
                            1000.0 / 20.0,
                        };
                        plotInfLinesStyled("##60 FPS", arr_ms, 1, ImPlotInfLinesFlags_Horizontal, ImVec4(0.2f, 1.0f, 0.2f, 1.0f));
                        //ImPlot::SetNextLineStyle(ImVec4(1.0f, 1.2f, 0.2f, 1.0f));
                        //ImPlot::PlotHLines("##30 FPS", arr_ms + 1, 1);
                        //ImPlot::SetNextLineStyle(ImVec4(1.0f, 0.2f, 0.2f, 1.0f));
                        //ImPlot::PlotHLines("##20 FPS", arr_ms + 2, 1);

                        plotShadedAlpha("Total", arr_x.data(), arr_wait_time.data(), arr_total_time.data(), (int)record_range, 0.25f);
                        plotShadedAlpha("Wait", arr_x.data(), arr_present_time.data(), arr_wait_time.data(), (int)record_range, 0.25f);
                        plotShadedAlpha("Present", arr_x.data(), arr_render_time.data(), arr_present_time.data(), (int)record_range, 0.5f);
                        plotShadedAlpha("Render", arr_x.data(), arr_update_time.data(), arr_render_time.data(), (int)record_range, 0.5f);
                        plotShadedAlpha("Update", arr_x.data(), arr_update_time.data(), (int)record_range, 0.5f);

                        ImPlot::PlotLine("Total", arr_total_time.data(), (int)record_range);
                        ImPlot::PlotLine("Wait", arr_wait_time.data(), (int)record_range);
                        ImPlot::PlotLine("Present", arr_present_time.data(), (int)record_range);
                        ImPlot::PlotLine("Render", arr_render_time.data(), (int)record_range);
                        ImPlot::PlotLine("Update", arr_update_time.data(), (int)record_range);

                        plotInfLinesStyled("##Current Time", &plot_index, 1, ImPlotInfLinesFlags_None, ImVec4(0.2f, 0.2f, 0.2f, 1.0f));

                        ImPlot::EndPlot();
                    }
                }

                // gpu time

                if(ImGui::CollapsingHeader("GPU Time")) {
                    auto info = LAPP.GetAppModel()->getFrameRenderStatistics();

                    if(info.available) {
                        ImGui::Text("Render : %.3fms", info.render_time * 1000.0);
                    } else {
                        ImGui::TextUnformatted("GPU timing: unavailable");
                    }

                    ImGui::SliderFloat("Timeline Height##GPU Time", &height_gpu, 256.0f, 512.0f);
                    ImGui::Checkbox("Auto-Fit Y Axis##GPU Time", &auto_fit_gpu);

                    // 还得再往前一帧
                    arr_gpu_render_time[(arr_index + record_range - 1) % record_range] = info.available ? 1000.0 * info.render_time : std::numeric_limits<double>::quiet_NaN();

                    if(ImPlot::BeginPlot("##Frame Render Statistics", ImVec2(-1, height_gpu), 0)) {
                        //ImPlot::SetupAxes("Frame", "Time", flags, flags);
                        ImPlot::SetupAxisLimits(ImAxis_X1, 0.0, (double)(record_range - 1), ImGuiCond_Always);
                        //ImPlot::SetupAxisLimits(ImAxis_Y1, 0.0, 1000.0 / 18.0, ImGuiCond_Always);
                        if(auto_fit_gpu)
                            ImPlot::SetupAxes(NULL, NULL, ImPlotAxisFlags_None, ImPlotAxisFlags_AutoFit | ImPlotAxisFlags_RangeFit);
                        else
                            ImPlot::SetupAxes(NULL, NULL);

                        ImPlot::SetupLegend(ImPlotLocation_North, ImPlotLegendFlags_Horizontal | ImPlotLegendFlags_Outside);

                        static double arr_ms[] = {
                            1000.0 / 60.0,
                            1000.0 / 30.0,
                            1000.0 / 20.0,
                        };
                        plotInfLinesStyled("##60 FPS", arr_ms, 1, ImPlotInfLinesFlags_Horizontal, ImVec4(0.2f, 1.0f, 0.2f, 1.0f));
                        //ImPlot::SetNextLineStyle(ImVec4(1.0f, 1.2f, 0.2f, 1.0f));
                        //ImPlot::PlotHLines("##30 FPS", arr_ms + 1, 1);
                        //ImPlot::SetNextLineStyle(ImVec4(1.0f, 0.2f, 0.2f, 1.0f));
                        //ImPlot::PlotHLines("##20 FPS", arr_ms + 2, 1);

                        plotShadedAlpha("Render", arr_x.data(), arr_gpu_render_time.data(), arr_gpu_render_time.data(), (int)record_range, 0.5f);

                        ImPlot::PlotLine("Render", arr_gpu_render_time.data(), (int)record_range);

                        plotInfLinesStyled("##Current Time", &plot_index, 1, ImPlotInfLinesFlags_None, ImVec4(0.2f, 0.2f, 0.2f, 1.0f));

                        ImPlot::EndPlot();
                    }
                }

                // memory

                if(ImGui::CollapsingHeader("Memory Usage")) {
#ifdef _WIN32
                    MEMORYSTATUSEX mem_info = { sizeof(MEMORYSTATUSEX) };
                    GlobalMemoryStatusEx(&mem_info);
#endif
                    auto gpu_info = LAPP.GetAppModel()->getDevice()->getMemoryUsageStatistics();
                    lua_State* L_ = LAPP.GetLuaEngine();
                    int lua_infokb = lua_gc(L_, LUA_GCCOUNT, 0);
                    int lua_infob = lua_gc(L_, LUA_GCCOUNTB, 0);
                    uint64_t lua_info = static_cast<uint64_t>(lua_infokb) * 1024 + static_cast<uint64_t>(lua_infob);

#ifdef _WIN32
                    ImGui::Text("Avalid User Mode Memory Space: %s", toReadableDataSize(mem_info.ullAvailVirtual).c_str());
                    ImGui::Text("User Mode Memory Space Usage: %s", toReadableDataSize(mem_info.ullTotalVirtual - mem_info.ullAvailVirtual).c_str());
#else
                    ImGui::TextUnformatted("Process memory usage: unavailable");
#endif
                    ImGui::Text("Lua Runtime Memory Usage: %s", toReadableDataSize(lua_info).c_str());
                    ImGui::Text("Adapter Local Usage: %s", (gpu_info.local.available ? toReadableDataSize(gpu_info.local.current_usage) : "unavailable").c_str());
                    ImGui::Text("Adapter Non-Local Usage: %s", (gpu_info.non_local.available ? toReadableDataSize(gpu_info.non_local.current_usage) : "unavailable").c_str());

                    static float time_line_height = 384.0f;
                    static bool time_line_auto_fit = true;
                    ImGui::SliderFloat("Timeline Height##Memory Usage", &time_line_height, 256.0f, 512.0f);
                    ImGui::Checkbox("Auto-Fit Y Axis##Memory Usage", &time_line_auto_fit);

                    constexpr double const byte_to_MiB = 1.0 / (1024.0 * 1024.0);
#ifdef _WIN32
                    arr_mem_mem[arr_index] = (double)(mem_info.ullTotalVirtual - mem_info.ullAvailVirtual) * byte_to_MiB;
#else
                    arr_mem_mem[arr_index] = std::numeric_limits<double>::quiet_NaN();
#endif
                    arr_mem_gpu[arr_index] = gpu_info.local.available && gpu_info.non_local.available ? (double)(gpu_info.local.current_usage + gpu_info.non_local.current_usage) * byte_to_MiB : std::numeric_limits<double>::quiet_NaN();
                    arr_mem_lua[arr_index] = (double)lua_info * byte_to_MiB;

                    if(ImPlot::BeginPlot("##Memory Usage Statistics", ImVec2(-1, time_line_height), 0)) {
                        //ImPlot::SetupAxes("Frame", "Time", flags, flags);
                        ImPlot::SetupAxisLimits(ImAxis_X1, 0.0, (double)(record_range - 1), ImGuiCond_Always);
                        //ImPlot::SetupAxisLimits(ImAxis_Y1, 0.0, 1000.0 / 18.0, ImGuiCond_Always);
                        if(time_line_auto_fit)
                            ImPlot::SetupAxes(NULL, NULL, ImPlotAxisFlags_None, ImPlotAxisFlags_AutoFit | ImPlotAxisFlags_RangeFit);
                        else
                            ImPlot::SetupAxes(NULL, NULL);

                        ImPlot::SetupLegend(ImPlotLocation_North, ImPlotLegendFlags_Horizontal | ImPlotLegendFlags_Outside);

                        ImPlot::PlotLine("Memory (MiB)", arr_mem_mem.data(), (int)record_range);
                        ImPlot::PlotLine("GPU (MiB)", arr_mem_gpu.data(), (int)record_range);
                        ImPlot::PlotLine("Lua (MiB)", arr_mem_lua.data(), (int)record_range);

                        plotInfLinesStyled("##Current Time", &plot_index, 1, ImPlotInfLinesFlags_None, ImVec4(0.2f, 0.2f, 0.2f, 1.0f));

                        ImPlot::EndPlot();
                    }
                }

                // object

                if(ImGui::CollapsingHeader("GameObject")) {
                    auto obj_info = LAPP.GetGameObjectPool().DebugGetFrameStatistics();

                    ImGui::Text("Create : %llu", obj_info.object_alloc);
                    ImGui::Text("Return : %llu", obj_info.object_free);
                    ImGui::Text("Active : %llu", obj_info.object_alive);
                    ImGui::Text("Colli Check : %llu", obj_info.object_colli_check);
                    ImGui::Text("Colli Callback : %llu", obj_info.object_colli_callback);

                    ImGui::SliderFloat("Timeline Height##GameObject", &height_2, 256.0f, 512.0f);
                    ImGui::Checkbox("Auto-Fit Y Axis##GameObject", &auto_fit_2);

                    arr_obj_alloc[arr_index] = (double)obj_info.object_alloc;
                    arr_obj_free[arr_index] = (double)obj_info.object_free;
                    arr_obj_alive[arr_index] = (double)obj_info.object_alive;
                    arr_obj_colli[arr_index] = (double)obj_info.object_colli_check;
                    arr_obj_colli_cb[arr_index] = (double)obj_info.object_colli_callback;

                    if(ImPlot::BeginPlot("##GameObject Statistics", ImVec2(-1, height_2), 0)) {
                        //ImPlot::SetupAxes("Frame", "Time", flags, flags);
                        ImPlot::SetupAxisLimits(ImAxis_X1, 0.0, (double)(record_range - 1), ImGuiCond_Always);
                        //ImPlot::SetupAxisLimits(ImAxis_Y1, 0.0, 1000.0 / 18.0, ImGuiCond_Always);
                        if(auto_fit_2)
                            ImPlot::SetupAxes(NULL, NULL, ImPlotAxisFlags_None, ImPlotAxisFlags_AutoFit | ImPlotAxisFlags_RangeFit);
                        else
                            ImPlot::SetupAxes(NULL, NULL);

                        ImPlot::SetupLegend(ImPlotLocation_North, ImPlotLegendFlags_Horizontal | ImPlotLegendFlags_Outside);

                        static double arr_ms[] = {
                            1000.0 / 60.0,
                            1000.0 / 30.0,
                            1000.0 / 20.0,
                        };
                        //ImPlot::SetNextLineStyle(ImVec4(0.2f, 1.0f, 0.2f, 1.0f));
                        //ImPlot::PlotHLines("##60 FPS", arr_ms, 1);
                        //ImPlot::SetNextLineStyle(ImVec4(1.0f, 1.2f, 0.2f, 1.0f));
                        //ImPlot::PlotHLines("##30 FPS", arr_ms + 1, 1);
                        //ImPlot::SetNextLineStyle(ImVec4(1.0f, 0.2f, 0.2f, 1.0f));
                        //ImPlot::PlotHLines("##20 FPS", arr_ms + 2, 1);

                        ImPlot::PlotLine("Create", arr_obj_alloc.data(), (int)record_range);
                        ImPlot::PlotLine("Return", arr_obj_free.data(), (int)record_range);
                        ImPlot::PlotLine("Active", arr_obj_alive.data(), (int)record_range);
                        ImPlot::PlotLine("Colli Check", arr_obj_colli.data(), (int)record_range);
                        ImPlot::PlotLine("Colli Callback", arr_obj_colli_cb.data(), (int)record_range);

                        plotInfLinesStyled("##Current Time", &plot_index, 1, ImPlotInfLinesFlags_None, ImVec4(0.2f, 0.2f, 0.2f, 1.0f));

                        ImPlot::EndPlot();
                    }
                }

                // move next

                arr_index = (arr_index + 1) % record_range;
            }
            ImGui::End();
        }
        lua_pushboolean(L, v);
        return 1;
    }
    int lib_ShowResourceManagerDebugWindow(lua_State* L)
    {
        if(lua_gettop(L) >= 1) {
            bool v = lua_toboolean(L, 1);
            LRES.ShowResourceManagerDebugWindow(&v);
            lua_pushboolean(L, v);
            return 1;
        } else {
            LRES.ShowResourceManagerDebugWindow();
            return 0;
        }
    }
    int lib_ShowParticleSystemEditor(lua_State* L)
    {
        if(lua_gettop(L) >= 2) {
            bool v = lua_toboolean(L, 1);
            auto p = luastg::binding::ParticleSystem::Cast(L, 2);
            showParticleSystemEditor(&v, p->ptr);
            lua_pushboolean(L, v);
            return 1;
        } else {
            auto p = luastg::binding::ParticleSystem::Cast(L, 1);
            showParticleSystemEditor(nullptr, p->ptr);
            return 0;
        }
    }
    int lib_SetLuaHotReloadEnabled(lua_State* L)
    {
        imgui::lua_hot_reload::setEnabled(lua_toboolean(L, 1));
        return 0;
    }
    int lib_IsLuaHotReloadEnabled(lua_State* L)
    {
        lua_pushboolean(L, imgui::lua_hot_reload::isEnabled());
        return 1;
    }
    int lib_SetLuaHotReloadModuleEnabled(lua_State* L)
    {
        auto const module_name = luaL_checkstring(L, 1);
        imgui::lua_hot_reload::setModuleEnabled(module_name, lua_toboolean(L, 2));
        return 0;
    }
    int lib_ReloadLuaModule(lua_State* L)
    {
        auto const module_name = luaL_checkstring(L, 1);
        std::string error_message;
        if(imgui::lua_hot_reload::reloadModule(L, module_name, &error_message)) {
            lua_pushboolean(L, true);
            return 1;
        }
        lua_pushboolean(L, false);
        lua_pushlstring(L, error_message.data(), error_message.size());
        return 2;
    }
    int lib_ShowLuaHotReloadWindow(lua_State* L)
    {
        bool is_open = lua_gettop(L) >= 1 ? lua_toboolean(L, 1) : true;
        imgui::lua_hot_reload::showWindow(L, &is_open);
        lua_pushboolean(L, is_open);
        return 1;
    }

    void imgui_binding_lua_register_backend(lua_State* L)
    {
        const luaL_Reg lib_fun[] = {
            { "NewFrame", &lib_NewFrame },
            { "SetDisplayTransform", &lib_SetDisplayTransform },
            { "RenderDrawData", &lib_RenderDrawData },
            { "CacheGlyphFromString", &lib_CacheGlyphFromString },
            { "ShowTestInputWindow", &lib_ShowTestInputWindow },
            { "ShowMemoryUsageWindow", &lib_ShowMemoryUsageWindow },
            { "ShowFrameStatistics", &lib_ShowFrameStatistics },
            { "ShowResourceManagerDebugWindow", &lib_ShowResourceManagerDebugWindow },
            { "ShowParticleSystemEditor", &lib_ShowParticleSystemEditor },
            { "SetLuaHotReloadEnabled", &lib_SetLuaHotReloadEnabled },
            { "IsLuaHotReloadEnabled", &lib_IsLuaHotReloadEnabled },
            { "SetLuaHotReloadModuleEnabled", &lib_SetLuaHotReloadModuleEnabled },
            { "ReloadLuaModule", &lib_ReloadLuaModule },
            { "ShowLuaHotReloadWindow", &lib_ShowLuaHotReloadWindow },
            { NULL, NULL },
        };
        const auto lib_func = (sizeof(lib_fun) / sizeof(luaL_Reg)) - 1;

        //                                      // ? m
        lua_pushstring(L, "backend"); // ? m k
        lua_createtable(L, 0, lib_func); // ? m k t
        luaL_setfuncs(L, lib_fun, 0); // ? m k t
        lua_settable(L, -3); // ? m
    }
}

// imgui backend binding

namespace
{
    bool g_imgui_initialized = false;
    bool g_imgui_renderer_initialized = false;

}

namespace imgui
{
    class ImGuiBackendEventListener
        : public core::Graphics::IDeviceEventListener,
          public core::IWindowEventListener,
          public core::ISDLEventListener
    {
    public:
        // IDeviceEventListener

        void onDeviceDestroy() override
        {
            g_imgui_renderer_initialized = false;
            LAPP.GetAppModel()->getGraphicsRuntime()->shutdownImGui();
        }
        void onDeviceCreate() override
        {
            g_imgui_renderer_initialized = false;
            if(!LAPP.GetAppModel()->getGraphicsRuntime()->initializeImGui()) {
                spdlog::error("[imgui] Graphics renderer initialization failed");
            }
        }

        // IWindowEventListener

        void onWindowCreate() override
        {
            auto* const window = static_cast<core::WindowSDL3*>(LAPP.GetAppModel()->getWindow());
            if(!LUASTG_IMGUI_SDL_INIT(window->getSDLWindow())) {
                spdlog::error("[imgui] ImGui SDL platform initialization failed");
            } else {
                m_window = window;
                // The window arbitrates between Lua and ImGui; do not forward to ImGui's SDL IME owner.
                ImGui::GetPlatformIO().Platform_SetImeDataFn = &setImGuiImeData;
            }
        }
        void onWindowDestroy() override
        {
            if(m_window) {
                m_window->setEditorTextInput(false, std::nullopt);
                m_window = nullptr;
                ImGui_ImplSDL3_Shutdown();
            }
            m_dpi_changed.store(0);
        }
        void onWindowDpiChange() override
        {
            m_dpi_changed.fetch_or(0x1);
        }

        void processSDLEvent(const SDL_Event& event) override
        {
            if(!m_window || (event.type == SDL_EVENT_TEXT_INPUT && !m_window->hasEditorTextInput())) {
                return;
            }
            const ImGuiWindowCoordinates window_coordinates;
            if(g_imgui_display_mapping.isEnabled()
                && (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP)
                && event.button.windowID == SDL_GetWindowID(m_window->getSDLWindow())) {
                ImGui::GetIO().AddMousePosEvent(event.button.x, event.button.y);
            }
            ImGui_ImplSDL3_ProcessEvent(&event);
        }
        // ImGuiBackendEventListener

        [[nodiscard]] bool isDpiChanged(bool const zero = false)
        {
            if(zero) {
                return 0x1 == m_dpi_changed.exchange(0);
            }
            return 0x1 == m_dpi_changed.load();
        }

    private:
        core::WindowSDL3* m_window{};
        std::atomic_int m_dpi_changed{};
    };
}

namespace
{
    imgui::ImGuiBackendEventListener g_imgui_backend_event_listener;

    std::string const& getIniPath()
    {
        static bool g_ini_path_initialized = false;
        static std::string g_ini_path;

        if(!g_ini_path_initialized) {
            auto const& config = core::ConfigurationLoader::getInstance().getFileSystem();
            if(config.hasUser()) {
                std::filesystem::path directory;
                core::ConfigurationLoader::resolvePathWithPredefinedVariables(config.getUser(), directory, true);
                std::filesystem::path const path = directory / u8"imgui.ini"sv;
                auto const u8 = path.generic_u8string();
                g_ini_path = std::string_view(reinterpret_cast<char const*>(u8.data()), u8.size());
            } else {
                g_ini_path = "imgui.ini"sv;
            }
            g_ini_path_initialized = true;
        }

        return g_ini_path;
    }
    void applyStyle()
    {
        ImGuiStyle style;
        ImGui::StyleColorsDark(&style); // apply default dark theme colors

        style.WindowRounding = 0.0f;
        style.ChildRounding = 0.0f;
        style.PopupRounding = 0.0f;
        style.FrameRounding = 0.0f;
        style.ScrollbarRounding = 0.0f;
        style.GrabRounding = 0.0f;
        style.TabRounding = 0.0f;

        style.WindowBorderSize = 1.0f;
        style.ChildBorderSize = 1.0f;
        style.PopupBorderSize = 1.0f;
        style.FrameBorderSize = 1.0f;
        style.TabBorderSize = 1.0f;

        if(auto const framework = LAPP.GetAppModel()) {
            style.FontScaleDpi = framework->getWindow()->getDPIScaling();
            style.ScaleAllSizes(framework->getWindow()->getDPIScaling());
        }

        ImGui::GetStyle() = style;
    }
}

namespace imgui
{
    void bindEngine()
    {
        lua_hot_reload::shutdown();
        IMGUI_CHECKVERSION();
        g_imgui_display_mapping = {};
        ImGui::CreateContext();
        ImPlot::CreateContext();

        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = getIniPath().c_str(); // managed by imgui
        io.Fonts->AddFontDefault();
        //io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
        //io.ConfigFlags |= ImGuiConfigFlags_NavEnableSetMousePos;

        applyStyle();

        g_imgui_backend_event_listener.onWindowCreate();
        core::SDLEventDispatcher::addListener(&g_imgui_backend_event_listener);
        auto const window = LAPP.GetAppModel()->getWindow();
        window->addEventListener(&g_imgui_backend_event_listener);

        g_imgui_backend_event_listener.onDeviceCreate();
        auto const device = LAPP.GetAppModel()->getDevice();
        device->addEventListener(&g_imgui_backend_event_listener);

        auto const vm = LAPP.GetLuaEngine();
        luaopen_imgui(vm);
        imgui_binding_lua_register_backend(vm);
        lua_pop(vm, 1);

        g_imgui_initialized = true;
    }
    void unbindEngine()
    {
        lua_hot_reload::shutdown();
        if(LAPP.GetAppModel()) {
            auto const device = LAPP.GetAppModel()->getDevice();
            device->removeEventListener(&g_imgui_backend_event_listener);
            g_imgui_backend_event_listener.onDeviceDestroy();

            auto const window = LAPP.GetAppModel()->getWindow();
            window->removeEventListener(&g_imgui_backend_event_listener);
            core::SDLEventDispatcher::removeListener(&g_imgui_backend_event_listener);
            g_imgui_backend_event_listener.onWindowDestroy();
        } else {
            core::SDLEventDispatcher::removeListener(&g_imgui_backend_event_listener);
            g_imgui_backend_event_listener.onDeviceDestroy();
            g_imgui_backend_event_listener.onWindowDestroy();
        }

        ImPlot::DestroyContext();
        ImGui::DestroyContext();

        g_imgui_initialized = false;
        g_imgui_renderer_initialized = false;
        g_imgui_display_mapping = {};
    }

    void cancelSetCursor()
    {
        if(g_imgui_initialized) {
            auto& io = ImGui::GetIO();
            io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        }
    }
    void updateEngine(bool const allow_set_cursor)
    {
        tracy_zone_scoped_with_name("imgui.backend.NewFrame");
        if(g_imgui_initialized) {
            if(g_imgui_backend_event_listener.isDpiChanged(true)) {
                applyStyle();
            }

            if(allow_set_cursor) {
                constexpr int mask = ~static_cast<ImGuiConfigFlags>(ImGuiConfigFlags_NoMouseCursorChange);
                ImGui::GetIO().ConfigFlags &= mask;
            }

            {
                tracy_zone_scoped_with_name("imgui.backend.NewFrame-Renderer");
                LAPP.GetAppModel()->getGraphicsRuntime()->newImGuiFrame();
            }

            {
                tracy_zone_scoped_with_name("imgui.backend.NewFrame-SDL3");
                {
                    const ImGuiWindowCoordinates window_coordinates;
                    ImGui_ImplSDL3_NewFrame();
                }
                auto& io = ImGui::GetIO();
                if(g_imgui_display_mapping.isEnabled() && io.DisplaySize.x > 0.0f && io.DisplaySize.y > 0.0f) {
                    io.DisplaySize = g_imgui_display_mapping.display_size;
                    io.DisplayFramebufferScale = { 1.0f, 1.0f };
                }
            }

            g_imgui_renderer_initialized = true;
        }
    }
    void drawEngine()
    {
        if(g_imgui_initialized && g_imgui_renderer_initialized) {
            LAPP.GetAppModel()->getRenderer()->endBatch();
            LAPP.GetAppModel()->getGraphicsRuntime()->renderImGui(ImGui::GetDrawData());
            LAPP.GetAppModel()->getRenderer()->beginBatch(); // restore
        }
    }

    void syncInputCapture()
    {
        bool capture_keyboard{};
        bool capture_mouse{};
        if(g_imgui_initialized && ImGui::GetCurrentContext() != nullptr) {
            const auto& io = ImGui::GetIO();
            capture_keyboard = io.WantCaptureKeyboard;
            capture_mouse = io.WantCaptureMouse;
        }
        core::InputSystem::getInstance().setGameplayCapture(capture_keyboard, capture_mouse);
    }

    bool wantsKeyboardCapture()
    {
        return g_imgui_initialized && ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantCaptureKeyboard;
    }

    void showTestInputWindow(bool* p_open)
    {
        auto& input_system = core::InputSystem::getInstance();
        if(!ImGui::Begin("Input##80FF", p_open)) {
            ImGui::End();
            return;
        }

        const auto mouse = input_system.getRawMouseState();
        ImGui::Text("Mouse position: %.2f, %.2f", mouse.x, mouse.y);
        ImGui::Text("Mouse movement: %.2f, %.2f", mouse.delta_x, mouse.delta_y);
        ImGui::Text("Mouse wheel: %.2f, %.2f", mouse.wheel_x, mouse.wheel_y);

        if(ImGui::CollapsingHeader("Gamepads")) {
            const auto gamepads = input_system.getGamepads();
            if(gamepads.empty()) {
                ImGui::TextDisabled("No mapped gamepads connected");
            }
            for(const auto& gamepad : gamepads) {
                ImGui::BulletText("%s (ID %u, player %d)", gamepad.name.c_str(), gamepad.id, input_system.getGamepadPlayerIndex(gamepad.id));
            }
        }

        if(ImGui::CollapsingHeader("Raw joysticks")) {
            const auto joysticks = input_system.getJoysticks();
            if(joysticks.empty()) {
                ImGui::TextDisabled("No raw joysticks connected");
            }
            for(const auto& joystick : joysticks) {
                ImGui::BulletText(
                    "%s (ID %u, %u buttons, %u axes, %u hats)",
                    joystick.name.c_str(),
                    joystick.id,
                    input_system.getJoystickButtonCount(joystick.id),
                    input_system.getJoystickAxisCount(joystick.id),
                    input_system.getJoystickHatCount(joystick.id));
            }
        }
        ImGui::End();
    }
};
