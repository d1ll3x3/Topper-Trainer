#include "ipc.hpp"
#include "victory_windows.hpp"
#include "extra_features.hpp"
#include "first_person.hpp"
#include "game_features.hpp"
#include "gamepad.hpp"
#include "input_tuning.hpp"
#include "bench.hpp"
#include "i18n.hpp"
#include "logger.hpp"
#include "lua_scripts.hpp"
#include "menu_ui.hpp"
#include "native_invoker.hpp"
#include "settings.hpp"
#include "world_features.hpp"
#include "trainer_features.hpp"
#include "player_progress.hpp"
#include "saved_locations.hpp"
#include "vehicle_spawn.hpp"

#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <thread>
#if defined(GTA6MASTER_TESTING)
#include <atomic>
#endif

#include <imgui.h>
#include <backends/imgui_impl_dx11.h>
#include <backends/imgui_impl_win32.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {

using Microsoft::WRL::ComPtr;
using i18n::Text;
using menu_ui::List;
using menu_ui::Nav;

struct WeaponPreset {
    std::uint32_t key;
    const char* name;
    int category;
};

constexpr WeaponPreset weapon_presets[]{
#include "weapon_catalog.inc"
};

// English, Chinese, Spanish.
constexpr const char* weapon_categories[][3]{
    {"Pistols", "手枪", "Pistolas"}, {"Revolvers", "左轮手枪", "Revólveres"},
    {"Submachine Guns", "冲锋枪", "Subfusiles"}, {"Shotguns", "霰弹枪", "Escopetas"},
    {"Assault Rifles", "突击步枪", "Fusiles de asalto"}, {"Tactical Rifles", "战术步枪", "Fusiles tácticos"},
    {"Sniper Rifles", "狙击步枪", "Fusiles de francotirador"}, {"Machine Guns", "机枪", "Ametralladoras"},
    {"Launchers", "发射器", "Lanzadores"}, {"Explosives", "爆炸物", "Explosivos"}, {"Special", "特殊武器", "Especiales"},
    {"Melee", "近战武器", "Cuerpo a cuerpo"}, {"Sports", "运动装备", "Deporte"}, {"Equipment", "装备", "Equipo"},
};

std::string utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, result.data(), size, nullptr, nullptr);
    result.resize(static_cast<std::size_t>(size - 1));
    return result;
}

#if defined(GTA6MASTER_TESTING)
std::atomic<bool> test_visibility_override{};
#endif

LRESULT CALLBACK menu_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
#if defined(GTA6MASTER_TESTING)
    // Let the desktop smoke test toggle visibility without stealing the user's focus.
    if (message == WM_APP + 1) {
        const bool visible = !test_visibility_override.load();
        test_visibility_override.store(visible);
        ShowWindow(window, visible ? SW_SHOW : SW_HIDE);
        lua_scripts::emit_event(visible ? "menu.open" : "menu.close");
        return 0;
    }
#endif
    if (message == WM_NCHITTEST) {
        const LRESULT hit = DefWindowProcW(window, message, wparam, lparam);
        if (hit != HTCLIENT) return hit;
        POINT point{static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))};
        if (!ScreenToClient(window, &point)) return hit;
        // The title bar drags the window (its height is kept in GWLP_USERDATA).
        const auto drag_height = static_cast<int>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (point.y >= 0 && point.y < drag_height) return HTCAPTION;
        return hit;
    }
    if (message == WM_SYSCOMMAND && (wparam & 0xfff0) == SC_KEYMENU) return 0;
    if (message == WM_CLOSE) {
        ShowWindow(window, SW_HIDE);
        return 0;
    }
    if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(window, message, wparam, lparam)) return 1;
    return DefWindowProcW(window, message, wparam, lparam);
}

// Claude Opus 5.5 (CGBJ-079): under Wine's Wayland driver the menu window gets no keyboard messages. Keys are
// read with GetAsyncKeyState while the menu is shown and handed to Dear ImGui on this thread (text fields):
// navigation keys as key events, letters, digits, space and a few signs as characters (Latin layout).
struct PolledKey { int vk; ImGuiKey key; char lower; char upper; };
const PolledKey polled_keys[] = {
    {VK_BACK, ImGuiKey_Backspace, 0, 0}, {VK_TAB, ImGuiKey_Tab, 0, 0}, {VK_RETURN, ImGuiKey_Enter, 0, 0},
    {VK_ESCAPE, ImGuiKey_Escape, 0, 0},
    {VK_DELETE, ImGuiKey_Delete, 0, 0}, {VK_HOME, ImGuiKey_Home, 0, 0}, {VK_END, ImGuiKey_End, 0, 0},
    {VK_LEFT, ImGuiKey_LeftArrow, 0, 0}, {VK_RIGHT, ImGuiKey_RightArrow, 0, 0},
    {VK_UP, ImGuiKey_UpArrow, 0, 0}, {VK_DOWN, ImGuiKey_DownArrow, 0, 0},
    {VK_SPACE, ImGuiKey_Space, ' ', ' '}, {VK_OEM_MINUS, ImGuiKey_Minus, '-', '_'},
    {VK_OEM_PERIOD, ImGuiKey_Period, '.', ':'}, {VK_OEM_COMMA, ImGuiKey_Comma, ',', ';'},
};

void poll_menu_keys(bool prev[256]) {
    ImGuiIO& io = ImGui::GetIO();
    const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    io.AddKeyEvent(ImGuiMod_Shift, shift);
    io.AddKeyEvent(ImGuiMod_Ctrl, ctrl);
    const auto edge = [&](int vk, ImGuiKey key, char lower, char upper) {
        const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        if (down == prev[vk]) return;
        prev[vk] = down;
        io.AddKeyEvent(key, down);
        if (down && lower && !ctrl) io.AddInputCharacter(static_cast<unsigned>(shift ? upper : lower));
    };
    for (const auto& k : polled_keys) edge(k.vk, k.key, k.lower, k.upper);
    for (int i = 0; i < 26; ++i)
        edge('A' + i, static_cast<ImGuiKey>(ImGuiKey_A + i), static_cast<char>('a' + i), static_cast<char>('A' + i));
    for (int i = 0; i < 10; ++i) {
        edge('0' + i, static_cast<ImGuiKey>(ImGuiKey_0 + i), static_cast<char>('0' + i), static_cast<char>('0' + i));
        edge(VK_NUMPAD0 + i, static_cast<ImGuiKey>(ImGuiKey_Keypad0 + i), static_cast<char>('0' + i),
            static_cast<char>('0' + i));
    }
}

bool key_down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

// Edge with key repeat: true on the press, then again while held (faster after a while).
struct Repeat {
    bool was{};
    ULONGLONG since{}, next{};
    bool step(bool down, ULONGLONG now, bool* fast = nullptr) {
        if (!down) { was = false; return false; }
        if (fast) *fast = now - since > 1600;
        if (!was) { was = true; since = now; next = now + 330; return true; }
        if (now < next) return false;
        next = now + (now - since > 1400 ? 35 : 75);
        return true;
    }
};

struct Edge {
    bool was{};
    bool step(bool down) { const bool pressed = down && !was; was = down; return pressed; }
};

// Pad combinations that open and close the menu. Default: both sticks pressed (L3 + R3), which does almost
// nothing on its own in the game.
struct Combo { std::uint16_t buttons; Text name; };
constexpr Combo combos[]{
    {gamepad::LeftThumb | gamepad::RightThumb, Text::ComboL3R3},
    {gamepad::RightShoulder | gamepad::DpadRight, Text::ComboRBRight},
    {gamepad::LeftShoulder | gamepad::DpadRight, Text::ComboLBRight},
    {gamepad::Back | gamepad::DpadRight, Text::ComboViewRight},
};

enum Section { Favorites, Player, Vehicle, Weapons, Map, World, Progress, Scripts, Settings, Info, SectionCount };
constexpr Text section_names[]{Text::SecFavorites, Text::SecPlayer, Text::SecVehicle, Text::SecWeapons,
    Text::SecMap, Text::SecWorld, Text::SecProgress, Text::SecScripts, Text::SecSettings, Text::SecInfo};

enum class Page { Root, VehicleCatalog, WeaponCatalog };

constexpr const char* language_tags[]{"es", "en", "zh"};
constexpr i18n::Language languages[]{i18n::Language::Spanish, i18n::Language::English,
    i18n::Language::SimplifiedChinese};

// Choices from ViceMenu (0x000NULL/vicehook).
constexpr float run_rates[]{1.25f, 1.5f, 2.0f, 2.5f, 3.0f};
constexpr float densities[]{0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
constexpr float engine_powers[]{1.0f, 2.0f, 5.0f, 10.0f, 25.0f, 50.0f};
constexpr float rain_levels[]{0.0f, 0.25f, 0.5f, 1.0f};
constexpr float wind_speeds[]{0.0f, 3.0f, 8.0f, 12.0f};
constexpr float clock_speeds[]{0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 15.0f};

// input_tuning's failure messages are English, for the log; the menu shows them in the menu's language.
Text calibration_failure(const std::string& message) {
    const auto has = [&](const char* part) { return message.find(part) != std::string::npos; };
    if (has("cancelled")) return Text::CalFailCancelled;
    if (has("not ready")) return Text::CalFailNotReady;
    if (has("vehicle")) return Text::CalFailVehicle;
    if (has("menu")) return Text::CalFailMenu;
    if (has("right button")) return Text::CalFailRightButton;
    if (has("by itself")) return Text::CalFailMoved;
    if (has("did not turn")) return Text::CalFailNoTurn;
    return Text::CalFailOther;
}
constexpr std::int64_t cash_presets[]{0, 1000, 10000, 50000, 100000, 500000, 1000000, 5000000, 10000000,
    50000000, 100000000, 500000000, 999999999};

class Menu {
public:
    explicit Menu(HINSTANCE instance) : instance_(instance) {}
    ~Menu() {
        hold_input(false);
        if (hold_event_) CloseHandle(hold_event_);
        trainer_features::set_menu_window(nullptr);
        if (dx11_ready_) ImGui_ImplDX11_Shutdown();
        if (win32_ready_) ImGui_ImplWin32_Shutdown();
        if (context_) ImGui::DestroyContext(context_);
        if (device_context_) device_context_->ClearState();
        if (window_) DestroyWindow(window_);
        if (class_registered_) UnregisterClassW(gta6master_window_class, instance_);
    }

    bool initialize(HWND game) {
        settings::load();
        input_tuning::load();
        apply_language();
        extra_features::set_seat_in_spawned(settings::get().seat_in_spawned);
        trainer_features::set_noclip_speed(settings::get().noclip_speed);
        for (std::size_t i = 1; i < vehicle_spawn::preset_count(); ++i)
            vehicle_index_[vehicle_spawn::preset_internal_name(i)] = i;

        WNDCLASSW cls{};
        cls.lpfnWndProc = menu_proc;
        cls.hInstance = instance_;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.lpszClassName = gta6master_window_class;
        class_registered_ = RegisterClassW(&cls) != 0;
        if (!class_registered_) return false;

        scale_ = wanted_scale(game);
        width_ = static_cast<int>(base_width * scale_);
        height_ = static_cast<int>(base_height * scale_);
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW, gta6master_window_class, L"GTAVI Master",
            WS_POPUP, 0, 0, width_, height_, game, nullptr, instance_, nullptr);
        if (!window_) return false;
        game_ = game;
        input_tuning::set_menu_window(window_);
        bench::set_menu_window(window_);

        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.OutputWindow = window_;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        HRESULT result = create_device(D3D_DRIVER_TYPE_HARDWARE, desc);
        if (FAILED(result)) result = create_device(D3D_DRIVER_TYPE_WARP, desc);
        if (FAILED(result)) return false;
        if (!create_target()) return false;
        ComPtr<IDXGIFactory> factory;
        if (SUCCEEDED(swap_chain_->GetParent(IID_PPV_ARGS(&factory))))
            factory->MakeWindowAssociation(window_, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);

        IMGUI_CHECKVERSION();
        context_ = ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        load_fonts();
        apply_style();
        win32_ready_ = ImGui_ImplWin32_Init(window_);
        dx11_ready_ = win32_ready_ && ImGui_ImplDX11_Init(device_.Get(), device_context_.Get());
        return dx11_ready_;
    }

    void run(HWND game, HANDLE stop) {
        bool previous_insert = key_down(VK_INSERT);
#if defined(GTA6MASTER_PREVIEW)
        open(game);
#endif
        while (true) {
            const bool visible = IsWindowVisible(window_) != FALSE;
            const DWORD wait = MsgWaitForMultipleObjects(1, &stop, FALSE, visible ? 12u : 25u, QS_ALLINPUT);
            if (wait == WAIT_OBJECT_0 || wait == WAIT_FAILED || !IsWindow(game)) break;
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.message == WM_QUIT) return;
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            gamepad::poll();
            const auto pad = gamepad::current();
            const auto foreground = GetForegroundWindow();
            DWORD owner{};
            GetWindowThreadProcessId(foreground, &owner);
            const bool ours = owner == GetCurrentProcessId();
            const bool insert = key_down(VK_INSERT);
            const bool insert_pressed = insert && !previous_insert;
            previous_insert = insert;
            const auto mask = combos[std::clamp(settings::get().pad_combo, 0, static_cast<int>(std::size(combos)) - 1)].buttons;
            const bool combo_pressed = combo_edge_.step(pad.connected && (pad.buttons & mask) == mask);

            if (IsWindowVisible(window_)) {
                if (ImGui::GetCurrentContext()) {
                    if (!polling_) ImGui::GetIO().AddFocusEvent(true);
                    polling_ = true;
                    poll_menu_keys(polled_);
                }
#if defined(GTA6MASTER_TESTING)
                const bool test_override = test_visibility_override.load();
#elif defined(GTA6MASTER_PREVIEW)
                constexpr bool test_override = true;
#else
                constexpr bool test_override = false;
#endif
                if (((insert_pressed || combo_pressed) && ours) || close_requested_) {
                    close_requested_ = false;
                    close(game);
                } else if (!test_override && (IsIconic(game) || !ours)) {
                    // The game lost focus (another program in front): hide and give the input back.
                    ShowWindow(window_, SW_HIDE);
                    hold_input(false);
                    lua_scripts::emit_event("menu.close");
                } else if (FAILED(draw())) {
                    break;
                }
            } else {
                polling_ = false;
                if ((insert_pressed || combo_pressed) && foreground == game && !IsIconic(game)) open(game);
            }
        }
        close(game);
    }

private:
    static constexpr float base_width = 860.0f, base_height = 720.0f, base_font = 17.0f;

    const char* text(Text key) const { return i18n::utf8(language_, key); }
    // Labels without the "###id" part some catalog strings carry for ImGui.
    const char* label(Text key) {
        const char* value = text(key);
        const char* hash = std::strstr(value, "##");
        if (!hash) return value;
        auto& stored = stripped_[static_cast<std::size_t>(key)];
        if (stored.empty()) stored.assign(value, hash);
        return stored.c_str();
    }
    const char* fmt(const char* format, auto... values) {
        std::snprintf(scratch_[scratch_index_ % 8], sizeof(scratch_[0]), format, values...);
        return scratch_[scratch_index_++ % 8];
    }

    void apply_language() {
        const auto& tag = settings::get().language;
        for (std::size_t i = 0; i < std::size(language_tags); ++i)
            if (tag == language_tags[i]) language_ = languages[i];
        if (language_ == i18n::Language::SimplifiedChinese && !cjk_font_) language_ = i18n::Language::English;
        stripped_.clear();
    }
    int language_index() const {
        for (int i = 0; i < static_cast<int>(std::size(languages)); ++i) if (languages[i] == language_) return i;
        return 0;
    }

    float wanted_scale(HWND game) const {
        RECT client{};
        float automatic = 1.0f;
        if (GetClientRect(game, &client) && client.bottom > 0)
            automatic = std::clamp(static_cast<float>(client.bottom) / 1080.0f, 0.8f, 2.5f);
        return automatic * std::clamp(settings::get().ui_scale, 0.6f, 2.0f);
    }

    void load_fonts() {
        auto& io = ImGui::GetIO();
        ImFontConfig config{};
        config.Flags |= ImFontFlags_NoLoadError;
        std::wstring windows(MAX_PATH, L'\0');
        const UINT length = GetWindowsDirectoryW(windows.data(), static_cast<UINT>(windows.size()));
        windows.resize(length < windows.size() ? length : 0);
        // Readable sans-serif fonts with Spanish accents: the host's Noto Sans (Wine maps Z: to /), then fonts a
        // Windows prefix may have.
        const std::wstring regular[]{L"Z:\\usr\\share\\fonts\\noto\\NotoSans-Regular.ttf",
            L"Z:\\usr\\share\\fonts\\TTF\\NotoSans-Regular.ttf", L"Z:\\usr\\share\\fonts\\liberation\\LiberationSans-Regular.ttf",
            windows + L"\\Fonts\\segoeui.ttf", windows + L"\\Fonts\\arial.ttf", windows + L"\\Fonts\\tahoma.ttf"};
        const std::wstring bold[]{L"Z:\\usr\\share\\fonts\\noto\\NotoSans-Bold.ttf",
            L"Z:\\usr\\share\\fonts\\TTF\\NotoSans-Bold.ttf", L"Z:\\usr\\share\\fonts\\liberation\\LiberationSans-Bold.ttf",
            windows + L"\\Fonts\\segoeuib.ttf", windows + L"\\Fonts\\arialbd.ttf"};
        for (const auto& path : regular) {
            if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
            if (io.Fonts->AddFontFromFileTTF(utf8(path).c_str(), base_font, &config)) {
                gta6master_log::write("Menu font: " + utf8(path));
                body_font_ = true;
                break;
            }
        }
        if (!body_font_) {
            io.Fonts->AddFontDefault();
            gta6master_log::write("No TrueType menu font found; using Dear ImGui's default font.");
        }
        // Chinese glyphs merged into the body font, only if a CJK font exists.
        ImFontConfig merge{};
        merge.MergeMode = true;
        merge.Flags |= ImFontFlags_NoLoadError;
        const std::wstring cjk[]{L"Z:\\usr\\share\\fonts\\noto-cjk\\NotoSansCJK-Regular.ttc",
            windows + L"\\Fonts\\msyh.ttc", windows + L"\\Fonts\\simsun.ttc"};
        if (settings::get().language == "zh") {
            for (const auto& path : cjk) {
                if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
                if (io.Fonts->AddFontFromFileTTF(utf8(path).c_str(), base_font, &merge)) { cjk_font_ = true; break; }
            }
        } else {
            for (const auto& path : cjk) cjk_font_ |= GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
        }
        for (const auto& path : bold) {
            if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
            if ((bold_font_ = io.Fonts->AddFontFromFileTTF(utf8(path).c_str(), base_font, &config))) break;
        }
        apply_language();
    }

    void apply_style() {
        auto& style = ImGui::GetStyle();
        style = ImGuiStyle();
        ImGui::StyleColorsDark();
        style.FontSizeBase = base_font;
        style.FontScaleDpi = scale_;
        style.WindowPadding = ImVec2(0, 0);
        style.ItemSpacing = ImVec2(8, 4);
        style.FramePadding = ImVec2(8, 5);
        style.FrameRounding = 5;
        style.ChildRounding = 6;
        style.WindowRounding = 0;
        style.WindowBorderSize = 0;
        style.ChildBorderSize = 0;
        style.ScrollbarSize = 10;
        style.ScrollbarRounding = 6;
        auto* colors = style.Colors;
        colors[ImGuiCol_WindowBg] = ImVec4(0.055f, 0.06f, 0.08f, 1.0f);
        colors[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
        colors[ImGuiCol_Text] = ImVec4(0.93f, 0.94f, 0.96f, 1.0f);
        colors[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.58f, 0.65f, 1.0f);
        colors[ImGuiCol_FrameBg] = ImVec4(1, 1, 1, 0.06f);
        colors[ImGuiCol_FrameBgHovered] = ImVec4(1, 1, 1, 0.10f);
        colors[ImGuiCol_FrameBgActive] = ImVec4(1, 1, 1, 0.14f);
        colors[ImGuiCol_Button] = ImVec4(1.0f, 0.36f, 0.55f, 0.25f);
        colors[ImGuiCol_ButtonHovered] = ImVec4(1.0f, 0.36f, 0.55f, 0.45f);
        colors[ImGuiCol_ButtonActive] = ImVec4(1.0f, 0.36f, 0.55f, 0.65f);
        colors[ImGuiCol_CheckMark] = ImVec4(1.0f, 0.36f, 0.55f, 1.0f);
        colors[ImGuiCol_SliderGrab] = ImVec4(1.0f, 0.36f, 0.55f, 0.8f);
        colors[ImGuiCol_Header] = ImVec4(1.0f, 0.36f, 0.55f, 0.22f);
        colors[ImGuiCol_HeaderHovered] = ImVec4(1.0f, 0.36f, 0.55f, 0.35f);
        colors[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
        colors[ImGuiCol_ScrollbarGrab] = ImVec4(1, 1, 1, 0.12f);
        colors[ImGuiCol_TextSelectedBg] = ImVec4(1.0f, 0.36f, 0.55f, 0.35f);
        style.ScaleAllSizes(scale_);
        SetWindowLongPtrW(window_, GWLP_USERDATA, static_cast<LONG_PTR>(title_height()));
    }

    float title_height() const { return std::round(54.0f * scale_); }

    HRESULT create_device(D3D_DRIVER_TYPE driver, const DXGI_SWAP_CHAIN_DESC& desc) {
        return D3D11CreateDeviceAndSwapChain(nullptr, driver, nullptr, 0, nullptr, 0,
            D3D11_SDK_VERSION, &desc, swap_chain_.ReleaseAndGetAddressOf(),
            device_.ReleaseAndGetAddressOf(), nullptr, device_context_.ReleaseAndGetAddressOf());
    }

    bool create_target() {
        ComPtr<ID3D11Texture2D> buffer;
        return SUCCEEDED(swap_chain_->GetBuffer(0, IID_PPV_ARGS(&buffer))) &&
            SUCCEEDED(device_->CreateRenderTargetView(buffer.Get(), nullptr, target_.ReleaseAndGetAddressOf()));
    }

    // Size and place the window for the game's current size and the chosen menu size.
    void place(HWND game) {
        const float scale = wanted_scale(game);
        RECT bounds{};
        if (!GetWindowRect(game, &bounds)) return;
        MONITORINFO monitor{sizeof(MONITORINFO)};
        if (!GetMonitorInfoW(MonitorFromWindow(game, MONITOR_DEFAULTTONEAREST), &monitor)) return;
        const auto& work = monitor.rcWork;
        const int width = (std::min)(static_cast<int>(base_width * scale), static_cast<int>(work.right - work.left));
        const int height = (std::min)(static_cast<int>(base_height * scale), static_cast<int>(work.bottom - work.top));
        if (width != width_ || height != height_ || scale != scale_) {
            width_ = width;
            height_ = height;
            scale_ = scale;
            target_.Reset();
            device_context_->OMSetRenderTargets(0, nullptr, nullptr);
            swap_chain_->ResizeBuffers(0, width_, height_, DXGI_FORMAT_UNKNOWN, 0);
            create_target();
            apply_style();
        }
        const int game_width = bounds.right - bounds.left;
        int x = settings::get().open_at_left ? bounds.left + game_width / 30 : (bounds.left + bounds.right - width_) / 2;
        int y = (bounds.top + bounds.bottom - height_) / 2;
        x = std::clamp(x, static_cast<int>(work.left), (std::max)(static_cast<int>(work.left), static_cast<int>(work.right) - width_));
        y = std::clamp(y, static_cast<int>(work.top), (std::max)(static_cast<int>(work.top), static_cast<int>(work.bottom) - height_));
        SetWindowPos(window_, HWND_TOP, x, y, width_, height_, SWP_SHOWWINDOW);
    }

    // Claude Opus 5.5 (CGBJ-080): VIctory (this fork) keeps the game's input while the event is set.
    void hold_input(bool hold) {
        if (hold && !hold_event_) {
            const auto name = L"Local\\VictoryInputHold." + std::to_wstring(GetCurrentProcessId());
            hold_event_ = OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, name.c_str());
            hold_supported_ = hold_event_ != nullptr;
        }
        if (!hold_event_) return;
        if (hold && settings::get().hold_game_input) SetEvent(hold_event_);
        else ResetEvent(hold_event_);
        holding_ = hold && settings::get().hold_game_input;
    }

    void open(HWND game) {
        trainer_features::set_menu_window(window_);
        place(game);
        SetForegroundWindow(window_);
        // What is held now (the keys or buttons that opened the menu) does nothing until released.
        const auto pad = gamepad::current();
        pad_swallow_ = pad.buttons;
        stick_armed_ = false;
        for (auto* repeat : {&up_, &down_, &left_, &right_, &page_up_, &page_down_}) {
            repeat->was = true;
            repeat->next = ~0ULL; // Fires again only after a release.
        }
        for (auto* edge : {&accept_, &back_, &favorite_, &prev_section_, &next_section_, &close_}) edge->was = true;
        hold_input(true);
        lua_scripts::emit_event("menu.open");
        draw();
    }

    void close(HWND game) {
        hold_input(false);
        if (!IsWindowVisible(window_)) return;
        List::stop_editing();
        if (GetForegroundWindow() == window_ && IsWindow(game)) SetForegroundWindow(game);
        ShowWindow(window_, SW_HIDE);
        lua_scripts::emit_event("menu.close");
    }

    // One frame of menu input from the pad and the keyboard.
    Nav read_nav() {
        Nav nav;
        const auto now = GetTickCount64();
        auto pad = gamepad::current();
        pad_swallow_ &= pad.buttons;
        pad.buttons &= ~pad_swallow_;
        if (std::fabs(pad.left_x) < 0.3f && std::fabs(pad.left_y) < 0.3f) stick_armed_ = true;
        if (!stick_armed_) pad.left_x = pad.left_y = 0;
        const bool typing = List::editing();
        const auto b = [&](std::uint16_t button) { return (pad.buttons & button) != 0; };
        const bool pad_up = b(gamepad::DpadUp) || pad.left_y > 0.55f;
        const bool pad_down = b(gamepad::DpadDown) || pad.left_y < -0.55f;
        const bool pad_left = b(gamepad::DpadLeft) || pad.left_x < -0.55f;
        const bool pad_right = b(gamepad::DpadRight) || pad.left_x > 0.55f;
        const bool k = !typing;
        bool fast_left{}, fast_right{};
        nav.up = up_.step(pad_up || key_down(VK_UP), now);
        nav.down = down_.step(pad_down || key_down(VK_DOWN), now);
        nav.left = left_.step(pad_left || (k && key_down(VK_LEFT)), now, &fast_left);
        nav.right = right_.step(pad_right || (k && key_down(VK_RIGHT)), now, &fast_right);
        nav.fast = (nav.left && fast_left) || (nav.right && fast_right);
        nav.page_up = page_up_.step(pad.left_trigger > 0.5f || key_down(VK_PRIOR), now);
        nav.page_down = page_down_.step(pad.right_trigger > 0.5f || key_down(VK_NEXT), now);
        nav.accept = accept_.step(b(gamepad::A) || (k && (key_down(VK_RETURN) || key_down(VK_SPACE))));
        nav.back = back_.step(b(gamepad::B) || key_down(VK_ESCAPE) || (k && key_down(VK_BACK)));
        nav.favorite = favorite_.step(b(gamepad::X) || (k && key_down('F')));
        const bool shift = key_down(VK_SHIFT);
        const bool tab = k && key_down(VK_TAB);
        nav.prev_section = prev_section_.step(b(gamepad::LeftShoulder) || (tab && shift));
        nav.next_section = next_section_.step(b(gamepad::RightShoulder) || (tab && !shift));
        const bool close_pressed = close_.step(b(gamepad::Start) || b(gamepad::Back));
        const bool any_pad = pad.buttons || std::fabs(pad.left_x) > 0.5f || std::fabs(pad.left_y) > 0.5f ||
            pad.left_trigger > 0.5f || pad.right_trigger > 0.5f;
        const bool any_key = key_down(VK_UP) || key_down(VK_DOWN) || key_down(VK_LEFT) || key_down(VK_RIGHT) ||
            key_down(VK_RETURN) || key_down(VK_ESCAPE) || key_down(VK_TAB) ||
            std::fabs(ImGui::GetIO().MouseDelta.x) + std::fabs(ImGui::GetIO().MouseDelta.y) > 3.0f;
        if (any_pad) last_pad_ = true;
        else if (any_key) last_pad_ = false;
        nav.pad = last_pad_;
        if (close_pressed) close_requested_ = true;
        return nav;
    }

    bool favorite(const std::string& id) const { return settings::is_favorite(id); }

    void handle_favorite(const List& list) {
        const auto& id = list.favorite_request();
        if (id.empty()) return;
        const bool was = settings::is_favorite(id);
        settings::toggle_favorite(id);
        toast(was ? Text::FavoriteRemoved : Text::FavoriteAdded);
    }

    void toast(Text message) {
        toast_ = message;
        toast_until_ = GetTickCount64() + 2500;
    }

    // ---- Rows shared by the sections and the favourites page -------------------------------------------------

    void refresh_state() {
        const auto now = GetTickCount64();
        if (now < next_refresh_) return;
        next_refresh_ = now + 400;
        game_features::refresh_player_health();
        world_features::refresh();
        extra_features::refresh();
        if (now >= next_location_load_) {
            location_file_error_ = !saved_locations::load(locations_);
            next_location_load_ = now + 1500;
        }
    }

    void toggle_row(List& list, const char* id, const char* name, extra_features::Toggle feature) {
        const bool on = extra_features::enabled(feature);
        if (list.toggle(id, name, on, extra_features::available(feature))) extra_features::set_enabled(feature, !on);
    }
    void toggle_row(List& list, const char* id, const char* name, trainer_features::Toggle feature) {
        const bool on = trainer_features::enabled(feature);
        if (list.toggle(id, name, on, trainer_features::available(feature))) trainer_features::set_enabled(feature, !on);
    }

    // Draws the row for a feature id; false for an unknown id.
    bool feature(List& list, std::string_view id) {
        using extra_features::Toggle;
        using TT = trainer_features::Toggle;
        const std::string key(id);
        const char* k = key.c_str();
        if (id == "player.invincible") toggle_row(list, k, label(Text::RowInvincible), Toggle::Invincible);
        else if (id == "player.autoheal") toggle_row(list, k, label(Text::RowAutoHeal), Toggle::AutoHeal);
        else if (id == "player.no_ragdoll") toggle_row(list, k, label(Text::NoRagdoll), TT::NoRagdoll);
        else if (id == "player.invisible") toggle_row(list, k, label(Text::Invisible), TT::Invisible);
        else if (id == "player.long_breath") toggle_row(list, k, label(Text::LongBreath), TT::LongBreath);
        else if (id == "player.heal") {
            if (list.action(k, label(Text::RestoreHealth), nullptr, game_features::health_available()))
                game_features::restore_health();
        } else if (id == "player.armour") {
            if (list.action(k, label(Text::RefillArmour), nullptr, trainer_features::armour_available()))
                trainer_features::refill_armour();
        } else if (id == "player.infinite_stamina") toggle_row(list, k, label(Text::RowInfiniteStamina), Toggle::InfiniteStamina);
        else if (id == "player.stamina") {
            if (list.action(k, label(Text::RestoreStamina), nullptr, game_features::stamina_available()))
                game_features::restore_stamina();
        } else if (id == "player.never_wanted") toggle_row(list, k, label(Text::RowNeverWanted), Toggle::NeverWanted);
        else if (id == "player.clear_wanted") {
            if (list.action(k, label(Text::ClearWantedLevel), nullptr, game_features::wanted_level_available()))
                game_features::clear_wanted_level();
        } else if (id == "player.noclip") toggle_row(list, k, label(Text::Noclip), TT::Noclip);
        else if (id == "vehicle.repair") {
            if (list.action(k, label(Text::RepairVehicle), nullptr, game_features::vehicle_repair_available()))
                game_features::repair_current_vehicle();
        } else if (id == "vehicle.god") toggle_row(list, k, label(Text::RowVehicleGod), Toggle::VehicleGodMode);
        else if (id == "vehicle.autorepair") toggle_row(list, k, label(Text::RowAutoRepair), Toggle::VehicleAutoRepair);
        else if (id == "vehicle.tyres") toggle_row(list, k, label(Text::BulletproofTyres), TT::BulletproofTyres);
        else if (id == "vehicle.nitro") toggle_row(list, k, label(Text::Nitro), TT::Nitro);
        else if (id == "vehicle.fuel") {
            if (list.action(k, label(Text::RefillFuel), nullptr, trainer_features::fuel_available()))
                trainer_features::refill_fuel();
        } else if (id == "vehicle.clean") {
            if (list.action(k, label(Text::CleanVehicle), nullptr, game_features::vehicle_controls_available()))
                game_features::clean_current_vehicle();
        } else if (id == "vehicle.upright") {
            if (list.action(k, label(Text::UprightVehicle), nullptr, game_features::vehicle_controls_available()))
                game_features::upright_current_vehicle();
        } else if (id == "vehicle.engine_on") {
            if (list.action(k, label(Text::EngineOn), nullptr, game_features::vehicle_controls_available()))
                game_features::set_vehicle_engine(true);
        } else if (id == "vehicle.engine_off") {
            if (list.action(k, label(Text::EngineOff), nullptr, game_features::vehicle_controls_available()))
                game_features::set_vehicle_engine(false);
        } else if (id == "vehicle.boost") {
            if (list.action(k, label(Text::RowBoost), fmt("+%.0f m/s", settings::get().boost_speed),
                    extra_features::vehicle_motion_available()))
                extra_features::boost_vehicle(settings::get().boost_speed);
        } else if (id == "vehicle.stop") {
            if (list.action(k, label(Text::RowStopVehicle), nullptr, extra_features::vehicle_motion_available()))
                extra_features::stop_vehicle();
        } else if (id == "vehicle.copy") {
            if (list.action(k, label(Text::SpawnCurrentModel), nullptr, vehicle_spawn::available() && !vehicle_spawn::busy()))
                vehicle_spawn::spawn(0, settings::get().spawn_distance);
        } else if (id == "weapon.refill") {
            if (list.action(k, label(Text::RefillCurrentWeapon), nullptr, game_features::ammo_refill_available()))
                game_features::refill_current_weapon();
        } else if (id == "weapon.infinite") {
            const bool on = game_features::infinite_ammo_enabled();
            if (list.toggle(k, label(Text::InfiniteAmmoClip), on, game_features::infinite_ammo_available()))
                game_features::set_infinite_ammo(!on);
        } else if (id == "map.waypoint") {
            if (list.action(k, label(Text::TeleportToWaypoint), nullptr, game_features::waypoint_teleport_available()))
                game_features::teleport_to_waypoint();
        } else if (id == "map.back") {
            if (list.action(k, label(Text::RowTeleportBack), nullptr, trainer_features::return_available()))
                trainer_features::teleport_back();
        } else if (id == "map.forward") {
            if (list.action(k, label(Text::RowTeleportForward), fmt("%.0f m", forward_distance_),
                    extra_features::teleport_forward_available()))
                extra_features::teleport_forward(forward_distance_);
        } else if (id == "player.police_ignore") toggle_row(list, k, label(Text::RowPoliceIgnore), Toggle::PoliceIgnore);
        else if (id == "player.everyone_ignore") toggle_row(list, k, label(Text::RowEveryoneIgnore), Toggle::EveryoneIgnore);
        else if (id == "player.fast_run") toggle_row(list, k, label(Text::RowFastRun), Toggle::FastRun);
        else if (id == "player.super_jump") toggle_row(list, k, label(Text::RowSuperJump), Toggle::SuperJump);
        else if (id == "player.launch") {
            if (list.action(k, label(Text::RowLaunchUp), nullptr, extra_features::world_extras_available()))
                extra_features::launch_up();
        } else if (id == "weapon.explosive") toggle_row(list, k, label(Text::RowExplosiveAmmo), Toggle::ExplosiveAmmo);
        else if (id == "weapon.oneshot") toggle_row(list, k, label(Text::RowOneShot), Toggle::OneShot);
        else if (id == "vehicle.seatbelt") toggle_row(list, k, label(Text::RowSeatbelt), Toggle::Seatbelt);
        else if (id == "vehicle.invisible") toggle_row(list, k, label(Text::RowVehicleInvisible), Toggle::VehicleInvisible);
        else if (id == "vehicle.fix_tyres") {
            if (list.action(k, label(Text::RowFixTyres))) extra_features::fix_tyres();
        } else if (id == "vehicle.jump") {
            if (list.action(k, label(Text::RowVehicleJump))) extra_features::vehicle_jump();
        } else if (id == "vehicle.doors_open") {
            if (list.action(k, label(Text::RowDoorsOpen))) extra_features::vehicle_doors(true);
        } else if (id == "vehicle.doors_close") {
            if (list.action(k, label(Text::RowDoorsClose))) extra_features::vehicle_doors(false);
        } else if (id == "vehicle.lock") {
            if (list.action(k, label(Text::RowLock))) extra_features::vehicle_lock(true);
        } else if (id == "vehicle.unlock") {
            if (list.action(k, label(Text::RowUnlock))) extra_features::vehicle_lock(false);
        } else if (id == "vehicle.lights_on") {
            if (list.action(k, label(Text::RowLightsOn))) extra_features::vehicle_lights(true);
        } else if (id == "vehicle.lights_normal") {
            if (list.action(k, label(Text::RowLightsNormal))) extra_features::vehicle_lights(false);
        } else if (id == "vehicle.explode") {
            if (list.action(k, label(Text::RowExplode))) extra_features::explode_vehicle();
        } else if (id == "map.nearest_vehicle") {
            if (list.action(k, label(Text::RowNearestVehicle))) extra_features::enter_nearest_vehicle();
        } else if (id == "map.go_other") {
            if (list.action(k, label(Text::RowGoOther))) extra_features::go_to_other_character();
        } else if (id == "map.bring_other") {
            if (list.action(k, label(Text::RowBringOther))) extra_features::bring_other_character();
        } else if (id == "map.up") {
            if (list.action(k, label(Text::RowStepUp), "+5 m")) extra_features::step(5.0f);
        } else if (id == "map.down") {
            if (list.action(k, label(Text::RowStepDown), "-5 m")) extra_features::step(-5.0f);
        } else if (id == "world.no_cops") toggle_row(list, k, label(Text::RowNoCops), Toggle::NoCops);
        else if (id == "world.no_trains") toggle_row(list, k, label(Text::RowNoTrains), Toggle::NoTrains);
        else if (id == "world.no_boats") toggle_row(list, k, label(Text::RowNoBoats), Toggle::NoBoats);
        else if (id == "world.peds_flee") toggle_row(list, k, label(Text::RowPedsFlee), Toggle::PedsFlee);
        else if (id == "world.clear_area") {
            if (list.action(k, label(Text::RowClearArea), "50 m")) extra_features::clear_area();
        } else if (id == "world.normal_weather") {
            if (list.action(k, label(Text::RowWeatherNormal))) extra_features::weather_back_to_normal();
        } else if (id == "world.clear_effects") {
            if (list.action(k, label(Text::RowClearEffects))) extra_features::clear_screen_effects();
        } else if (id == "world.stop_shake") {
            if (list.action(k, label(Text::RowStopShake))) extra_features::stop_camera_shake();
        } else if (id == "world.next_radio") {
            if (list.action(k, label(Text::RowNextRadio))) extra_features::next_radio_track();
        } else if (id == "world.freeze") toggle_row(list, k, label(Text::RowFreezeClock), Toggle::FreezeClock);
        else if (id == "world.dawn" || id == "world.noon" || id == "world.sunset" || id == "world.midnight") {
            const int hour = id == "world.dawn" ? 6 : id == "world.noon" ? 12 : id == "world.sunset" ? 19 : 0;
            const Text name = id == "world.dawn" ? Text::RowDawn : id == "world.noon" ? Text::RowNoon
                : id == "world.sunset" ? Text::RowSunset : Text::RowMidnight;
            if (list.action(k, label(name), fmt("%02d:00", hour), world_features::clock_available()))
                world_features::set_clock(hour, 0);
        } else if (id == "world.restore_weather") {
            if (list.action(k, label(Text::RestoreWeather), nullptr, world_features::weather_available()))
                world_features::restore_weather();
        } else if (id.starts_with("veh:")) {
            const auto found = vehicle_index_.find(key.substr(4));
            if (found == vehicle_index_.end()) return false;
            vehicle_row(list, found->second);
        } else if (id.starts_with("wpn:")) {
            const auto value = std::strtoul(key.c_str() + 4, nullptr, 16);
            for (const auto& weapon : weapon_presets)
                if (weapon.key == value) { weapon_row(list, weapon); return true; }
            return false;
        } else if (id.starts_with("loc:")) {
            const auto found = std::find_if(locations_.begin(), locations_.end(),
                [&](const auto& location) { return location.name == key.substr(4); });
            if (found == locations_.end()) return false;
            location_row(list, *found);
        } else {
            return false;
        }
        return true;
    }

    void vehicle_row(List& list, std::size_t index) {
        const std::string id = std::string("veh:") + vehicle_spawn::preset_internal_name(index);
        const char* category = label(vehicle_spawn::category_name(vehicle_spawn::preset_category(index)));
        if (list.action(id.c_str(), vehicle_spawn::preset_name(index, language_), category,
                vehicle_spawn::available() && !vehicle_spawn::busy())) {
            vehicle_spawn::spawn(index, settings::get().spawn_distance);
            settings::remember_vehicle(vehicle_spawn::preset_internal_name(index));
        }
    }

    const char* weapon_category_name(int category) const {
        const int column = language_ == i18n::Language::SimplifiedChinese ? 1 : language_ == i18n::Language::Spanish ? 2 : 0;
        return category >= 0 && category < static_cast<int>(std::size(weapon_categories))
            ? weapon_categories[category][column] : "";
    }

    void weapon_row(List& list, const WeaponPreset& weapon) {
        char id[16];
        std::snprintf(id, sizeof(id), "wpn:%08X", weapon.key);
        if (list.action(id, weapon.name, weapon_category_name(weapon.category),
                game_features::weapon_acquisition_available() && !game_features::weapon_acquisition_pending() &&
                weapon_queue_.empty()))
            game_features::acquire_weapon(weapon.key);
    }

    void location_row(List& list, const saved_locations::Location& location) {
        const std::string id = "loc:" + location.name;
        if (delete_mode_) {
            if (list.action(id.c_str(), location.name.c_str(), label(Text::RowDeleteThis)))
                game_features::remove_saved_location(location.name);
        } else if (list.action(id.c_str(), location.name.c_str(), fmt("%.0f, %.0f", location.x, location.y),
                       game_features::location_controls_available())) {
            game_features::teleport_to_location(location);
        }
    }

    // ---- Sections ----------------------------------------------------------------------------------------------

    void draw_favorites(List& list) {
        auto& favorites = settings::get().favorites;
        if (favorites.empty()) {
            list.spacer();
            list.note(text(Text::FavoritesEmpty));
            return;
        }
        for (const auto favorite : std::vector<std::string>(favorites)) {
            if (!feature(list, favorite)) {
                // A place that was deleted or a vehicle not in this catalog: show it so it can be unpinned.
                list.action(favorite.c_str(), favorite.c_str(), label(Text::FavoriteMissing), false);
            }
        }
    }

    void draw_player(List& list) {
        const auto& t = menu_ui::theme();
        if (const auto health = game_features::player_health()) {
            list.info(label(Text::InfoHealth), fmt("%d / %d", health->current, health->maximum),
                health->current >= health->maximum ? t.good : t.text);
            if (health->stamina && health->maximum_stamina)
                list.info(label(Text::InfoStamina), fmt("%.0f / %.0f", *health->stamina, *health->maximum_stamina));
        }
        if (const auto status = extra_features::status(); status && status->wanted_level) {
            list.info(label(Text::InfoWanted), *status->wanted_level ? fmt("%d", *status->wanted_level) : "0",
                *status->wanted_level ? t.warn : t.good);
        }
        list.header(label(Text::HdrProtection));
        for (const char* id : {"player.invincible", "player.autoheal", "player.heal", "player.armour",
                "player.no_ragdoll", "player.invisible", "player.long_breath"}) feature(list, id);

        list.header(label(Text::HdrPolice));
        feature(list, "player.never_wanted");
        feature(list, "player.clear_wanted");
        feature(list, "player.police_ignore");
        feature(list, "player.everyone_ignore");
        list.slider_int("player.raise_wanted_level", label(Text::WantedLevel), wanted_level_, 1, 6, 1, "%d");
        if (list.action("player.raise_wanted", label(Text::RowRaiseWanted), fmt("%d", wanted_level_),
                game_features::wanted_level_available()))
            game_features::set_wanted_level(wanted_level_);
        list.slider_int("player.max_wanted_level", label(Text::MaxWantedLevel), max_wanted_level_, 0, 6, 1, "%d");
        if (list.action("player.apply_max_wanted", label(Text::ApplyWantedLevel), nullptr,
                game_features::wanted_level_available()))
            game_features::set_max_wanted_level(max_wanted_level_);
        list.note(text(Text::WantedNote));

        list.header(label(Text::HdrStamina));
        feature(list, "player.infinite_stamina");
        feature(list, "player.stamina");
        list.slider_float("player.depletion", label(Text::StaminaDepletion), stamina_depletion_, 0.0f, 5.0f, 0.1f, "x%.1f");
        list.slider_float("player.recharge", label(Text::StaminaRecharge), stamina_recharge_, 0.0f, 5.0f, 0.1f, "x%.1f");
        const bool modifiers = game_features::stamina_modifiers_available();
        if (list.action("player.apply_stamina", label(Text::ApplyStaminaModifiers), nullptr, modifiers))
            game_features::set_stamina_modifiers(stamina_depletion_, stamina_recharge_);
        if (list.action("player.restore_stamina", label(Text::RestoreStaminaModifiers), nullptr, modifiers))
            game_features::reset_stamina_modifiers();

        list.header(label(Text::HdrMovement));
        feature(list, "player.fast_run");
        if (list.choice("player.run_rate", label(Text::RowRunRate), run_rate_index_, static_cast<int>(std::size(run_rates)),
                [this](int i) { return fmt("x%.2f", run_rates[i]); }))
            extra_features::set_run_rate(run_rates[run_rate_index_]);
        feature(list, "player.super_jump");
        feature(list, "player.launch");
        feature(list, "player.noclip");
        float speed = settings::get().noclip_speed;
        if (list.slider_float("player.noclip_speed", label(Text::NoclipSpeed), speed, 1.0f, 100.0f, 1.0f, "%.0f m/s")) {
            settings::get().noclip_speed = speed;
            trainer_features::set_noclip_speed(speed);
            dirty_ = true;
        }
        list.note(text(Text::NoclipHelpBoth));

        list.header(label(Text::HdrCamera));
        if (list.toggle("player.first_person", label(Text::RowFirstPerson),
                first_person::state() == first_person::State::On, first_person::available()))
            first_person::toggle();
        list.note(text(Text::FirstPersonNote));

        list.header(label(Text::HdrMoney));
        int cash_index = 0;
        for (int i = 0; i < static_cast<int>(std::size(cash_presets)); ++i) if (cash_presets[i] <= cash_amount_) cash_index = i;
        if (list.choice("player.cash_amount", label(Text::CashAmount), cash_index, static_cast<int>(std::size(cash_presets)),
                [this](int i) { return money(cash_presets[i]); }))
            cash_amount_ = cash_presets[cash_index];
        bool submitted{};
        if (list.text_input("player.cash_typed", label(Text::RowTypeAmount), cash_text_, sizeof(cash_text_), "999999", &submitted) ||
            submitted) {
            const auto value = std::strtoll(cash_text_, nullptr, 10);
            if (value >= 0 && value <= 999999999999LL) cash_amount_ = value;
        }
        if (list.action("player.set_cash", label(Text::SetCash), money(std::min<std::int64_t>(cash_amount_, player_progress::wallet_cap)), game_features::cash_available()))
            game_features::set_cash(cash_amount_);
        if (list.action("player.add_cash", label(Text::AddCash), money(std::min<std::int64_t>(cash_amount_, player_progress::wallet_cap)),
                player_progress::cash_transactions_available() && !player_progress::cash_busy() && cash_amount_ > 0))
            player_progress::add_cash(std::min<std::int64_t>(cash_amount_, player_progress::wallet_cap));
        if (list.action("player.add_buckme", label(Text::AddBuckMe), money(std::min<std::int64_t>(cash_amount_, 999999999)),
                player_progress::bank_available() && !player_progress::cash_busy() && cash_amount_ > 0))
            player_progress::add_bank(std::min<std::int64_t>(cash_amount_, 999999999));
    }

    const char* money(std::int64_t value) {
        char digits[32];
        std::snprintf(digits, sizeof(digits), "%lld", static_cast<long long>(value));
        std::string grouped;
        const int length = static_cast<int>(std::strlen(digits));
        for (int i = 0; i < length; ++i) {
            if (i && (length - i) % 3 == 0) grouped += language_ == i18n::Language::English ? ',' : '.';
            grouped += digits[i];
        }
        return fmt("$%s", grouped.c_str());
    }

    void draw_vehicle(List& list) {
        list.header(label(Text::HdrSpawn));
        if (list.submenu("vehicle.catalog", label(Text::RowCatalog),
                fmt("%u", static_cast<unsigned>(vehicle_spawn::preset_count() - 1))))
            push(Page::VehicleCatalog);
        for (const auto& name : settings::get().recent_vehicles) {
            if (&name - settings::get().recent_vehicles.data() >= 3) break;
            if (const auto found = vehicle_index_.find(name); found != vehicle_index_.end()) vehicle_row(list, found->second);
        }
        feature(list, "vehicle.copy");
        float distance = settings::get().spawn_distance;
        if (list.slider_float("vehicle.distance", label(Text::SpawnDistance), distance, 5.0f, 30.0f, 1.0f, "%.0f m")) {
            settings::get().spawn_distance = distance;
            dirty_ = true;
        }
        bool seat = settings::get().seat_in_spawned;
        if (list.toggle("vehicle.seat", label(Text::RowSeatInSpawned), seat)) {
            settings::get().seat_in_spawned = !seat;
            extra_features::set_seat_in_spawned(!seat);
            dirty_ = true;
        }
        if (vehicle_spawn::busy() && list.action("vehicle.stop_spawn", label(Text::StopVehicleSpawn)))
            vehicle_spawn::cancel();

        list.header(label(Text::HdrCurrentVehicle));
        for (const char* id : {"vehicle.repair", "vehicle.god", "vehicle.autorepair", "vehicle.tyres", "vehicle.fix_tyres",
                "vehicle.fuel", "vehicle.clean", "vehicle.upright", "vehicle.seatbelt", "vehicle.invisible",
                "vehicle.engine_on", "vehicle.engine_off", "vehicle.doors_open", "vehicle.doors_close", "vehicle.lock",
                "vehicle.unlock", "vehicle.lights_on", "vehicle.lights_normal", "vehicle.explode"}) feature(list, id);
        feature(list, "vehicle.nitro");
        list.note(text(Text::NitroHelp));

        list.header(label(Text::HdrVehicleMotion));
        if (list.choice("vehicle.power", label(Text::RowEnginePower), power_index_, static_cast<int>(std::size(engine_powers)),
                [this](int i) { return fmt("x%g", engine_powers[i]); }))
            extra_features::set_engine_power(engine_powers[power_index_]);
        feature(list, "vehicle.jump");
        feature(list, "vehicle.boost");
        float boost = settings::get().boost_speed;
        if (list.slider_float("vehicle.boost_speed", label(Text::RowBoostSpeed), boost, 5.0f, 80.0f, 5.0f, "%.0f m/s")) {
            settings::get().boost_speed = boost;
            dirty_ = true;
        }
        feature(list, "vehicle.stop");
        list.note(text(Text::SpawnSpecialHelp));
    }

    bool vehicle_matches(std::size_t index) const {
        return (spawn_category_ < 0 || vehicle_spawn::preset_category(index) == static_cast<std::size_t>(spawn_category_)) &&
            vehicle_spawn::preset_matches(index, spawn_search_);
    }

    void draw_vehicle_catalog(List& list) {
        list.text_input("catalog.search", label(Text::RowSearch), spawn_search_, sizeof(spawn_search_), text(Text::SearchHint));
        int category = spawn_category_ + 1;
        if (list.choice("catalog.category", label(Text::SpawnCategory), category,
                static_cast<int>(vehicle_spawn::category_count()) + 1, [this](int i) {
                    return i == 0 ? label(Text::SpawnAllCategories) : label(vehicle_spawn::category_name(i - 1));
                }))
            spawn_category_ = category - 1;
        unsigned matching{};
        for (std::size_t i = 1; i < vehicle_spawn::preset_count(); ++i) if (vehicle_matches(i)) ++matching;
        list.header(fmt(text(Text::CatalogCount), matching));
        if (!matching) list.note(text(Text::SpawnNoMatches));
        for (std::size_t i = 1; i < vehicle_spawn::preset_count(); ++i) if (vehicle_matches(i)) vehicle_row(list, i);
    }

    void draw_weapons(List& list) {
        if (list.submenu("weapon.catalog", label(Text::RowWeaponCatalog), fmt("%u", static_cast<unsigned>(std::size(weapon_presets)))))
            push(Page::WeaponCatalog);
        list.header(label(Text::HdrWeaponSets));
        list.choice("weapon.set", label(Text::RowWeaponSet), weapon_set_, 4, [this](int i) {
            const Text names[]{Text::WeaponSetBasic, Text::WeaponSetGunslinger, Text::WeaponSetHeavy, Text::WeaponSetStealth};
            return label(names[i]);
        });
        if (list.action("weapon.give_set", label(Text::RowGiveWeaponSet), nullptr, extra_features::world_extras_available()))
            extra_features::give_weapon_set(weapon_set_);
        list.header(label(Text::HdrAmmo));
        feature(list, "weapon.refill");
        feature(list, "weapon.infinite");
        feature(list, "weapon.explosive");
        feature(list, "weapon.oneshot");
        if (!weapon_queue_.empty()) list.info(label(Text::RowGetAll), fmt("%d / %d", weapon_done_, weapon_total_));
    }

    bool weapon_matches(const WeaponPreset& weapon) const {
        if (weapon_category_ >= 0 && weapon.category != weapon_category_) return false;
        if (!weapon_search_[0]) return true;
        std::string name(weapon.name), search(weapon_search_);
        for (auto* s : {&name, &search}) for (auto& c : *s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return name.find(search) != std::string::npos;
    }

    void draw_weapon_catalog(List& list) {
        list.text_input("weapons.search", label(Text::RowSearch), weapon_search_, sizeof(weapon_search_), text(Text::SearchHint));
        int category = weapon_category_ + 1;
        if (list.choice("weapons.category", label(Text::WeaponCategory), category,
                static_cast<int>(std::size(weapon_categories)) + 1,
                [this](int i) { return i == 0 ? label(Text::SpawnAllCategories) : weapon_category_name(i - 1); }))
            weapon_category_ = category - 1;
        int matching{};
        for (const auto& weapon : weapon_presets) matching += weapon_matches(weapon);
        const bool can_get = game_features::weapon_acquisition_available() && weapon_queue_.empty() && matching > 0;
        if (list.action("weapons.get_all", fmt(text(Text::RowGetAllCount), matching),
                weapon_queue_.empty() ? nullptr : fmt("%d / %d", weapon_done_, weapon_total_), can_get)) {
            for (const auto& weapon : weapon_presets) if (weapon_matches(weapon)) weapon_queue_.push_back(weapon.key);
            weapon_total_ = static_cast<int>(weapon_queue_.size());
            weapon_done_ = 0;
        }
        if (!weapon_queue_.empty() && list.action("weapons.stop_all", label(Text::RowStopGetAll))) weapon_queue_.clear();
        list.header(fmt(text(Text::WeaponCount), matching));
        if (!matching) list.note(text(Text::WeaponNoMatches));
        for (const auto& weapon : weapon_presets) if (weapon_matches(weapon)) weapon_row(list, weapon);
    }

    // Gets the queued weapons one after another: each waits for the game to confirm the last.
    void pump_weapon_queue() {
        if (weapon_queue_.empty() || game_features::weapon_acquisition_pending()) return;
        const auto now = GetTickCount64();
        if (now < next_weapon_) return;
        next_weapon_ = now + 150;
        if (game_features::acquire_weapon(weapon_queue_.front()) || ++weapon_retries_ > 20) {
            weapon_queue_.pop_front();
            ++weapon_done_;
            weapon_retries_ = 0;
        }
    }

    void draw_map(List& list) {
        feature(list, "map.waypoint");
        feature(list, "map.back");
        feature(list, "map.forward");
        feature(list, "map.up");
        feature(list, "map.down");
        feature(list, "map.nearest_vehicle");
        feature(list, "map.go_other");
        feature(list, "map.bring_other");
        list.slider_float("map.forward_distance", label(Text::RowForwardDistance), forward_distance_, 2.0f, 50.0f, 1.0f, "%.0f m");
        if (trainer_features::teleport_busy() && list.action("map.cancel", label(Text::CancelTeleport)))
            trainer_features::cancel_teleport();

        list.header(label(Text::SavedLocations));
        bool submitted{};
        list.text_input("map.name", label(Text::LocationName), location_name_, sizeof(location_name_),
            text(Text::LocationNameHint), &submitted);
        if (list.action("map.save", label(Text::SaveCurrentLocation), nullptr, game_features::location_controls_available()) ||
            submitted) {
            std::string name = location_name_;
            if (name.find_first_not_of(' ') == std::string::npos) {
                // With a pad there is no keyboard: number the place.
                int number = static_cast<int>(locations_.size()) + 1;
                const auto taken = [&](const std::string& value) {
                    return std::any_of(locations_.begin(), locations_.end(), [&](auto& l) { return l.name == value; });
                };
                do name = fmt(text(Text::AutoLocationName), number++); while (taken(name));
            }
            game_features::save_current_location(name);
            location_name_[0] = 0;
            next_location_load_ = 0;
        }
        if (location_file_error_) list.note(text(Text::LocationFileFailed));
        if (list.toggle("map.delete_mode", label(Text::RowDeleteMode), delete_mode_)) delete_mode_ = !delete_mode_;
        if (locations_.empty()) list.note(text(Text::NoLocations));
        for (const auto& location : locations_) location_row(list, location);
    }

    void draw_world(List& list) {
        const auto& t = menu_ui::theme();
        const auto state = world_features::state();
        if (state && state->hour >= 0 && state->hour < 24 && state->minute >= 0 && state->minute < 60)
            list.info(label(Text::InfoClock), fmt("%02d:%02d", state->hour, state->minute), t.text);
        list.header(label(Text::HdrTime));
        for (const char* id : {"world.dawn", "world.noon", "world.sunset", "world.midnight"}) feature(list, id);
        list.slider_int("world.hour", label(Text::ClockHour), clock_hour_, 0, 23, 1, "%02d");
        list.slider_int("world.minute", label(Text::ClockMinute), clock_minute_, 0, 59, 5, "%02d");
        if (list.action("world.apply_clock", label(Text::ApplyClock), fmt("%02d:%02d", clock_hour_, clock_minute_),
                world_features::clock_available()))
            world_features::set_clock(clock_hour_, clock_minute_);
        feature(list, "world.freeze");
        list.choice("world.clock_speed", label(Text::RowClockSpeed), clock_speed_index_,
            static_cast<int>(std::size(clock_speeds)), [this](int i) { return fmt("x%g", clock_speeds[i]); },
            extra_features::clock_speed_available());
        if (list.action("world.apply_clock_speed", label(Text::ApplyClockSpeed), nullptr, extra_features::clock_speed_available()))
            extra_features::set_clock_speed(clock_speeds[clock_speed_index_]);
        if (list.action("world.restore_clock_speed", label(Text::RestoreClockSpeed),
                fmt("x%g", extra_features::clock_speed()), extra_features::clock_speed_available()))
            extra_features::restore_clock_speed();

        list.header(label(Text::HdrCity));
        if (list.choice("world.traffic", label(Text::RowTraffic), traffic_index_, static_cast<int>(std::size(densities)),
                [this](int i) { return fmt("x%.2f", densities[i]); }))
            extra_features::set_traffic_density(densities[traffic_index_]);
        if (list.choice("world.peds", label(Text::RowPedestrians), peds_index_, static_cast<int>(std::size(densities)),
                [this](int i) { return fmt("x%.2f", densities[i]); }))
            extra_features::set_ped_density(densities[peds_index_]);
        for (const char* id : {"world.no_cops", "world.no_trains", "world.no_boats", "world.peds_flee"}) feature(list, id);
        if (list.choice("world.gravity", label(Text::RowGravity), gravity_index_, 4, [this](int i) {
                const Text names[]{Text::GravityNormal, Text::GravityLow, Text::GravityVeryLow, Text::GravityNone};
                return label(names[i]);
            }))
            extra_features::set_gravity(gravity_index_);
        feature(list, "world.clear_area");

        list.header(label(Text::HdrSlowMotion));
        list.slider_float("world.time_scale", label(Text::TimeScale), time_scale_, 0.1f, 1.0f, 0.05f, "x%.2f");
        if (list.action("world.apply_time_scale", label(Text::ApplyTimeScale), nullptr, world_features::time_scale_available()))
            world_features::set_time_scale(time_scale_);
        if (list.action("world.restore_time_scale", label(Text::RestoreTimeScale), nullptr, world_features::time_scale_available()))
            world_features::restore_time_scale();

        list.header(label(Text::HdrWeather));
        if (state && !state->weather_types.empty()) {
            const auto& types = state->weather_types;
            weather_index_ = std::clamp(weather_index_, 0, static_cast<int>(types.size()) - 1);
            list.choice("world.weather", label(Text::WeatherType), weather_index_, static_cast<int>(types.size()),
                [&](int i) { return label(world_features::weather_name(types[i])); });
            if (list.action("world.apply_weather", label(Text::ApplyWeather), nullptr, world_features::weather_available()))
                world_features::set_weather(types[weather_index_]);
        } else {
            list.note(text(Text::WeatherUnavailable));
        }
        feature(list, "world.restore_weather");
        feature(list, "world.normal_weather");
        if (list.choice("world.rain", label(Text::RowRain), rain_index_, static_cast<int>(std::size(rain_levels)),
                [this](int i) { return fmt("%.0f %%", rain_levels[i] * 100); }))
            extra_features::set_rain(rain_levels[rain_index_]);
        if (list.choice("world.wind", label(Text::RowWind), wind_index_, static_cast<int>(std::size(wind_speeds)),
                [this](int i) { return fmt("%.0f m/s", wind_speeds[i]); }))
            extra_features::set_wind(wind_speeds[wind_index_]);

        list.header(label(Text::HdrOther));
        for (const char* id : {"world.clear_effects", "world.stop_shake", "world.next_radio"}) feature(list, id);
    }

    void draw_progress(List& list) {
        list.note(text(Text::ProgressHelp));
        list.choice("progress.character", label(Text::RowCharacter), progress_character_, 2,
            [this](int i) { return label(i ? Text::CharacterJason : Text::CharacterLucia); });
        const Text names[]{Text::AttributeHealth, Text::AttributeStamina, Text::AttributeMelee, Text::AttributeFocus};
        list.header(label(Text::HdrAttributes));
        for (int i = 0; i < 4; ++i)
            list.slider_int(fmt("progress.attribute%d", i), label(names[i]), attribute_ranks_[progress_character_][i], 0, 100, 5);
        if (list.action("progress.apply_attributes", label(Text::ApplyAttributes), nullptr, player_progress::attributes_available()))
            player_progress::set_attributes(progress_character_, attribute_ranks_[progress_character_]);
        list.header(label(Text::HdrRecord));
        list.slider_int("progress.record", label(Text::CriminalRecord), criminal_record_[progress_character_], 0, 3, 1);
        if (list.action("progress.apply_record", label(Text::ApplyCriminalRecord), nullptr, player_progress::criminal_record_available()))
            player_progress::set_criminal_record(progress_character_, criminal_record_[progress_character_]);
        list.slider_int("progress.relationship", label(Text::RelationshipPoints), relationship_points_, 0, 100, 5);
        if (list.action("progress.apply_relationship", label(Text::ApplyRelationship), nullptr, player_progress::relationship_available()))
            player_progress::set_relationship(relationship_points_);
    }

    void draw_settings(List& list) {
        auto& s = settings::get();
        const auto& t = menu_ui::theme();
        list.header(label(Text::HdrInterface));
        int language = language_index();
        if (list.choice("settings.language", label(Text::RowLanguage), language, static_cast<int>(std::size(languages)),
                [](int i) { return i == 0 ? "Español" : i == 1 ? "English" : "简体中文"; })) {
            s.language = language_tags[language];
            dirty_ = true;
            apply_language();
            if (languages[language] == i18n::Language::SimplifiedChinese && !cjk_font_) toast(Text::RestartForChinese);
        }
        int size = static_cast<int>(std::lround(s.ui_scale * 100));
        if (list.slider_int("settings.scale", label(Text::RowScale), size, 60, 200, 5, "%d %%")) {
            s.ui_scale = size / 100.0f;
            dirty_ = true;
            rescale_ = true;
        }
        if (list.toggle("settings.left", label(Text::RowAtLeft), s.open_at_left)) {
            s.open_at_left = !s.open_at_left;
            dirty_ = true;
            rescale_ = true;
        }
        list.header(label(Text::HdrControls));
        list.choice("settings.combo", label(Text::RowPadCombo), s.pad_combo, static_cast<int>(std::size(combos)),
            [this](int i) { return label(combos[i].name); });
        if (list.toggle("settings.hold", label(Text::RowHoldInput), s.hold_game_input)) {
            s.hold_game_input = !s.hold_game_input;
            dirty_ = true;
            hold_input(true);
        }
        const auto pad = gamepad::current();
        list.info(label(Text::InfoPad), label(pad.connected ? Text::PadConnected : Text::PadNone), pad.connected ? t.good : t.warn);
        list.info(label(Text::InfoHold), label(hold_supported_ ? (holding_ ? Text::HoldActive : Text::HoldReady) : Text::HoldMissing),
            hold_supported_ ? t.good : t.warn);
        list.note(text(Text::ControlsNote));
        draw_input(list);
    }

    // Claude Opus 5.5 (CGBJ-083): VIctory's keyboard and mouse (input.txt, read again while playing).
    void draw_input(List& list) {
        auto& in = input_tuning::get();
        const auto& t = menu_ui::theme();
        bool changed = false;
        list.header(label(Text::HdrMouse));
        changed |= list.slider_float("input.sens", label(Text::RowMouseSens), in.mouse_sens, 0.1f, 5.0f, 0.05f, "x%.2f");
        changed |= list.slider_float("input.vertical", label(Text::RowMouseVertical), in.mouse_vertical, 0.3f, 2.0f, 0.05f, "x%.2f");
        if (list.toggle("input.invert", label(Text::RowInvertY), in.invert_y)) {
            in.invert_y = !in.invert_y;
            changed = true;
        }
        if (list.toggle("input.direct", label(Text::RowDirectLook), in.direct_look)) {
            in.direct_look = !in.direct_look;
            changed = true;
        }
        {
            const auto look = input_tuning::look_state();
            const Text state = look == input_tuning::LookState::Working ? Text::LookWorking
                : look == input_tuning::LookState::Checking ? Text::LookChecking
                : look == input_tuning::LookState::Stick ? Text::LookStick
                : look == input_tuning::LookState::Unavailable ? Text::LookUnavailable : Text::LookOff;
            list.info(label(Text::InfoDirectLook), label(state),
                look == input_tuning::LookState::Working ? t.good : t.warn);
            list.note(text(Text::DirectLookNote));
        }
        const auto calibration = input_tuning::progress();
        const bool busy = calibration.phase == input_tuning::Phase::Waiting || calibration.phase == input_tuning::Phase::Running;
        list.info(label(Text::InfoCalibration), label(!in.curve_x.empty() ? (!in.curve_aim_x.empty() ? Text::CalibratedBoth
            : Text::CalibratedNormal) : Text::NotCalibrated), !in.curve_x.empty() ? t.good : t.warn);
        if (busy) {
            list.info(label(Text::InfoCalibrating), calibration.phase == input_tuning::Phase::Waiting ? label(Text::CalibrationWaiting)
                : fmt("%d / %d", calibration.step, calibration.steps), t.warn);
            if (list.action("input.cancel", label(Text::RowCancelCalibration))) input_tuning::cancel_calibration();
        } else {
            if (calibration.phase == input_tuning::Phase::Failed && !calibration.message.empty())
                list.info(label(Text::InfoLastCalibration), label(calibration_failure(calibration.message)), t.warn);
            if (list.action("input.calibrate", label(Text::RowCalibrate), nullptr, input_tuning::calibration_available())) {
                if (input_tuning::start_calibration(false)) {
                    toast(Text::CalibrationStarting);
                    close_requested_ = true;
                }
            }
            if (list.action("input.calibrate_aim", label(Text::RowCalibrateAim), nullptr, input_tuning::calibration_available())) {
                if (input_tuning::start_calibration(true)) {
                    toast(Text::CalibrationStarting);
                    close_requested_ = true;
                }
            }
            if (!in.curve_x.empty() && list.action("input.uncalibrate", label(Text::RowForgetCalibration))) {
                in.curve_x.clear();
                in.curve_y.clear();
                in.curve_aim_x.clear();
                in.curve_aim_y.clear();
                changed = true;
            }
        }
        list.note(text(Text::CalibrationNote));
        list.header(label(Text::HdrFlight));
        if (list.toggle("input.flight", label(Text::RowFlightMouse), in.flight_mouse)) {
            in.flight_mouse = !in.flight_mouse;
            changed = true;
        }
        if (list.toggle("input.flight_invert", label(Text::RowFlightInvert), in.flight_invert)) {
            in.flight_invert = !in.flight_invert;
            changed = true;
        }
        changed |= list.slider_float("input.flight_sens", label(Text::RowFlightSens), in.flight_sens, 0.2f, 4.0f, 0.1f, "x%.1f");
        list.note(text(Text::FlightNote));
        list.header(label(Text::HdrDriving));
        changed |= list.slider_float("input.steer", label(Text::RowSteerRamp), in.steer_ramp_ms, 0.0f, 400.0f, 10.0f, "%.0f ms");
        list.note(text(Text::SteerNote));
        list.header(label(Text::HdrBench));
        {
            const auto b = bench::progress();
            const bool running = b.phase == bench::Phase::Waiting || b.phase == bench::Phase::Travelling ||
                b.phase == bench::Phase::Settling || b.phase == bench::Phase::Measuring;
            const auto where = bench::spot();
            list.info(label(Text::InfoBenchSpot), where ? fmt("%.0f, %.0f", where->x, where->y) : label(Text::BenchNoSpot),
                where ? t.good : t.warn);
            if (running) {
                list.info(label(Text::InfoBench), b.phase == bench::Phase::Measuring ? fmt("%s (%d s)", label(Text::BenchMeasuring), b.seconds_left)
                    : b.phase == bench::Phase::Settling ? fmt("%s (%d s)", label(Text::BenchLoading), b.seconds_left)
                    : label(Text::CalibrationWaiting), t.warn);
                if (list.action("bench.cancel", label(Text::RowBenchCancel))) bench::cancel();
            } else {
                if (b.phase == bench::Phase::Done) list.info(label(Text::InfoBench), label(Text::BenchDone), t.good);
                else if (b.phase == bench::Phase::Failed) list.info(label(Text::InfoBench), b.message.c_str(), t.warn);
                if (list.action("bench.spot", label(Text::RowBenchSpot), nullptr, bench::available()))
                    bench::save_spot_here();
                if (list.action("bench.run", label(Text::RowBenchRun), nullptr, bench::available() && where.has_value())) {
                    if (bench::start()) {
                        toast(Text::BenchStarting);
                        close_requested_ = true;
                    }
                }
            }
            list.note(text(Text::BenchNote));
        }
        if (changed) input_dirty_ = true;
    }

    void draw_info(List& list) {
        const auto runtime = utf8(native_invoker::status());
        list.info("VIctory PID", fmt("%lu", GetCurrentProcessId()));
        list.info(label(Text::InfoRuntime), runtime.c_str(),
            native_invoker::ready() ? menu_ui::theme().good : menu_ui::theme().warn);
        const auto path = gta6master_log::file_path();
        if (!path.empty()) {
            list.header(label(Text::LogFile));
            list.note(utf8(path).c_str());
        }
        list.header(label(Text::HdrLog));
        const auto lines = gta6master_log::recent(60);
        for (auto line = lines.rbegin(); line != lines.rend(); ++line) list.note(line->c_str());
    }

    void draw_scripts() {
        // Lua scripts draw ordinary Dear ImGui widgets: mouse and keyboard only.
        ImGui::BeginChild("scripts", ImVec2(0, 0), ImGuiChildFlags_None);
        ImGui::Indent(ImGui::GetFontSize() * 0.6f);
        lua_scripts::draw_manager_tab(language_);
        if (ImGui::BeginTabBar("lua_tabs")) {
            lua_scripts::draw_registered_tabs();
            ImGui::EndTabBar();
        }
        ImGui::Unindent();
        ImGui::EndChild();
    }

    void push(Page page) {
        pages_.push_back(page);
        List::stop_editing();
    }

    menu_ui::PageState& page_state() {
        const int key = pages_.empty() ? section_ : 100 + static_cast<int>(pages_.back());
        return page_states_[key];
    }

    // ---- Frame ---------------------------------------------------------------------------------------------

    void draw_sidebar(float width, float height) {
        const auto& t = menu_ui::theme();
        auto* draw = ImGui::GetWindowDrawList();
        const auto origin = ImGui::GetCursorScreenPos();
        draw->AddRectFilled(origin, ImVec2(origin.x + width, origin.y + height), IM_COL32(255, 255, 255, 6));
        const float row = std::round(ImGui::GetFontSize() * 2.1f);
        const float pad = ImGui::GetFontSize() * 0.9f;
        for (int i = 0; i < SectionCount; ++i) {
            const ImVec2 a(origin.x, origin.y + ImGui::GetFontSize() * 0.6f + i * row), b(origin.x + width, a.y + row);
            ImGui::SetCursorScreenPos(a);
            ImGui::PushID(i);
            if (ImGui::InvisibleButton("##section", ImVec2(width, row))) {
                section_ = i;
                pages_.clear();
                List::stop_editing();
            }
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            const bool current = section_ == i;
            if (current) {
                draw->AddRectFilled(a, b, t.row_focus);
                draw->AddRectFilled(a, ImVec2(a.x + (std::max)(3.0f, ImGui::GetFontSize() * 0.2f), b.y), t.accent);
            } else if (hovered) {
                draw->AddRectFilled(a, b, t.row_hover);
            }
            const char* name = label(section_names[i]);
            draw->AddText(ImVec2(a.x + pad, a.y + (row - ImGui::GetFontSize()) * 0.5f), current ? t.text : t.text_dim, name);
            if (i == Favorites) {
                const auto count = settings::get().favorites.size();
                if (count) {
                    const char* number = fmt("%u", static_cast<unsigned>(count));
                    const float w = ImGui::CalcTextSize(number).x;
                    draw->AddText(ImVec2(b.x - pad - w, a.y + (row - ImGui::GetFontSize()) * 0.5f), t.warn, number);
                }
            }
        }
        ImGui::SetCursorScreenPos(origin);
        ImGui::Dummy(ImVec2(width, height));
    }

    void draw_title(float width) {
        const auto& t = menu_ui::theme();
        auto* draw = ImGui::GetWindowDrawList();
        const auto origin = ImGui::GetCursorScreenPos();
        const float height = title_height();
        // A thin sunset gradient across the top edge.
        const float band = (std::max)(3.0f, 4.0f * scale_);
        draw->AddRectFilledMultiColor(origin, ImVec2(origin.x + width, origin.y + band), IM_COL32(255, 92, 141, 255),
            IM_COL32(255, 184, 77, 255), IM_COL32(255, 184, 77, 255), IM_COL32(255, 92, 141, 255));
        const float pad = ImGui::GetFontSize() * 0.9f;
        if (bold_font_) ImGui::PushFont(bold_font_, base_font * 1.3f);
        else ImGui::PushFont(nullptr, base_font * 1.3f);
        const float title_size = ImGui::GetFontSize();
        draw->AddText(ImVec2(origin.x + pad, origin.y + (height - title_size) * 0.5f + band * 0.5f), t.text, "GTA VI");
        const float x = origin.x + pad + ImGui::CalcTextSize("GTA VI ").x;
        draw->AddText(ImVec2(x, origin.y + (height - title_size) * 0.5f + band * 0.5f), t.accent, "TRAINER");
        ImGui::PopFont();
        // Where we are, on the right.
        std::string where = label(section_names[section_]);
        if (!pages_.empty())
            where += std::string("  \xe2\x80\xba  ") + label(pages_.back() == Page::VehicleCatalog ? Text::RowCatalog : Text::RowWeaponCatalog);
        const float w = ImGui::CalcTextSize(where.c_str()).x;
        draw->AddText(ImVec2(origin.x + width - pad - w, origin.y + (height - ImGui::GetFontSize()) * 0.5f + band * 0.5f),
            t.text_dim, where.c_str());
        draw->AddLine(ImVec2(origin.x, origin.y + height - 1), ImVec2(origin.x + width, origin.y + height - 1),
            IM_COL32(255, 255, 255, 18));
        ImGui::Dummy(ImVec2(width, height));
    }

    void draw_footer(float width, float height) {
        const auto& t = menu_ui::theme();
        auto* draw = ImGui::GetWindowDrawList();
        const auto origin = ImGui::GetCursorScreenPos();
        draw->AddRectFilled(origin, ImVec2(origin.x + width, origin.y + height), IM_COL32(0, 0, 0, 70));
        const float pad = ImGui::GetFontSize() * 0.9f;
        // Status: the last result, or a short-lived note about favourites.
        const bool toast = GetTickCount64() < toast_until_;
        const char* status = text(toast ? toast_ : game_features::status());
        draw->PushClipRect(origin, ImVec2(origin.x + width - pad, origin.y + height), true);
        draw->AddText(ImVec2(origin.x + pad, origin.y + ImGui::GetFontSize() * 0.45f), toast ? t.warn : t.text, status);
        draw->PopClipRect();
        ImGui::SetCursorScreenPos(ImVec2(origin.x + pad, origin.y + ImGui::GetFontSize() * 1.75f));
        ImGui::PushFont(nullptr, base_font * 0.9f);
        const bool scripts = section_ == Scripts && pages_.empty();
        if (last_pad_) {
            menu_ui::hint("A", IM_COL32(96, 200, 110, 255), label(Text::HintSelect));
            menu_ui::hint("B", IM_COL32(230, 80, 80, 255), label(pages_.empty() ? Text::HintClose : Text::HintBack));
            if (!scripts) menu_ui::hint("X", IM_COL32(70, 140, 240, 255), label(Text::HintFavorite));
            menu_ui::hint("LB RB", IM_COL32(200, 200, 210, 255), label(Text::HintSection));
            menu_ui::hint("LT RT", IM_COL32(200, 200, 210, 255), label(Text::HintPage));
        } else {
            menu_ui::key_hint("Enter", label(Text::HintSelect));
            menu_ui::key_hint("Esc", label(pages_.empty() ? Text::HintClose : Text::HintBack));
            if (!scripts) menu_ui::key_hint("F", label(Text::HintFavorite));
            menu_ui::key_hint("Tab", label(Text::HintSection));
            menu_ui::key_hint("Insert", label(Text::HintClose));
        }
        ImGui::PopFont();
        ImGui::SetCursorScreenPos(origin);
        ImGui::Dummy(ImVec2(width, height));
    }

    HRESULT draw() {
        if (rescale_) {
            rescale_ = false;
            place(game_);
        }
        refresh_state();
        pump_weapon_queue();
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        const Nav nav = read_nav();
        // Sections and pages.
        if (nav.next_section || nav.prev_section) {
            section_ = (section_ + (nav.next_section ? 1 : SectionCount - 1)) % SectionCount;
            pages_.clear();
            List::stop_editing();
        }
        if (nav.back && !List::editing()) {
            if (!pages_.empty()) pages_.pop_back();
            else close_requested_ = true;
        }

        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        constexpr auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse;
        ImGui::Begin("gta6master", nullptr, flags);
        const auto size = ImGui::GetIO().DisplaySize;
        draw_title(size.x);
        const float footer = std::round(ImGui::GetFontSize() * 3.3f);
        const float body = size.y - title_height() - footer;
        const float sidebar = std::round(size.x * 0.24f);
        const auto body_origin = ImGui::GetCursorScreenPos();
        draw_sidebar(sidebar, body);
        ImGui::SetCursorScreenPos(ImVec2(body_origin.x + sidebar + ImGui::GetFontSize() * 0.6f,
            body_origin.y + ImGui::GetFontSize() * 0.5f));
        ImGui::BeginChild("content", ImVec2(size.x - sidebar - ImGui::GetFontSize() * 1.2f, body - ImGui::GetFontSize() * 0.7f),
            ImGuiChildFlags_None, ImGuiWindowFlags_NoNav);
        if (section_ == Scripts && pages_.empty()) {
            draw_scripts();
        } else {
            List list;
            auto& state = page_state();
            list.begin("rows", nav, state, [this](const std::string& id) { return favorite(id); });
            if (!pages_.empty() && pages_.back() == Page::VehicleCatalog) draw_vehicle_catalog(list);
            else if (!pages_.empty() && pages_.back() == Page::WeaponCatalog) draw_weapon_catalog(list);
            else switch (section_) {
                case Favorites: draw_favorites(list); break;
                case Player: draw_player(list); break;
                case Vehicle: draw_vehicle(list); break;
                case Weapons: draw_weapons(list); break;
                case Map: draw_map(list); break;
                case World: draw_world(list); break;
                case Progress: draw_progress(list); break;
                case Settings: draw_settings(list); break;
                case Info: draw_info(list); break;
                default: break;
            }
            list.end();
            handle_favorite(list);
        }
        ImGui::EndChild();
        ImGui::SetCursorScreenPos(ImVec2(body_origin.x, body_origin.y + body));
        draw_footer(size.x, footer);
        ImGui::End();
        ImGui::Render();

        if (input_dirty_ && GetTickCount64() >= next_input_save_) {
            input_dirty_ = false;
            next_input_save_ = GetTickCount64() + 400;
            input_tuning::save();
        }
        if (dirty_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && GetTickCount64() >= next_save_) {
            dirty_ = false;
            next_save_ = GetTickCount64() + 1000;
            settings::save();
        }

        constexpr float background[] = {0.055f, 0.06f, 0.08f, 1.0f};
        device_context_->OMSetRenderTargets(1, target_.GetAddressOf(), nullptr);
        device_context_->ClearRenderTargetView(target_.Get(), background);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
#if defined(GTA6MASTER_PREVIEW)
        preview_step();
#endif
        return swap_chain_->Present(0, 0);
    }

#if defined(GTA6MASTER_PREVIEW)
    // Out-of-game check: steps through the pages and writes a BMP of each to %TEMP%.
    void preview_step() {
        struct Shot { int section; int page; int focus; const char* name; };
        static constexpr Shot shots[]{{Player, -1, 1, "1-jugador"}, {Player, -1, 30, "2-jugador-abajo"},
            {Vehicle, -1, 4, "3-vehiculo"}, {Vehicle, 0, 3, "4-catalogo"}, {Weapons, 1, 2, "5-armas"},
            {Map, -1, 0, "6-mapa"}, {World, -1, 2, "7-mundo"}, {Settings, -1, 14, "8-ajustes"},
            {Favorites, -1, 1, "9-favoritos"}, {Info, -1, 0, "10-info"}};
        const int scenario = preview_frame_ / 25, frame = preview_frame_ % 25;
        ++preview_frame_;
        if (scenario >= static_cast<int>(std::size(shots))) { ExitProcess(0); }
        const auto& shot = shots[scenario];
        if (frame == 0) {
            if (shot.section == Favorites) {
                for (const char* id : {"player.invincible", "player.never_wanted", "vehicle.repair", "map.waypoint"})
                    if (!settings::is_favorite(id)) settings::toggle_favorite(id);
            }
            section_ = shot.section;
            pages_.clear();
            if (shot.page == 0) pages_.push_back(Page::VehicleCatalog);
            if (shot.page == 1) pages_.push_back(Page::WeaponCatalog);
            auto& state = page_state();
            state.focus = shot.focus;
            state.scroll = true;
            last_pad_ = scenario % 2 == 0;
        }
        if (frame != 20) return;
        ComPtr<ID3D11Texture2D> back, staging;
        if (FAILED(swap_chain_->GetBuffer(0, IID_PPV_ARGS(&back)))) return;
        D3D11_TEXTURE2D_DESC desc{};
        back->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        desc.MiscFlags = 0;
        if (FAILED(device_->CreateTexture2D(&desc, nullptr, &staging))) return;
        device_context_->CopyResource(staging.Get(), back.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(device_context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return;
        wchar_t directory[MAX_PATH]{};
        GetTempPathW(MAX_PATH, directory);
        const auto path = std::wstring(directory) + L"gta6master-" + std::wstring(shot.name, shot.name + std::strlen(shot.name)) + L".bmp";
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(desc.Width) * desc.Height * 4);
        for (UINT y = 0; y < desc.Height; ++y) {
            const auto* row = static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch;
            auto* out = pixels.data() + static_cast<std::size_t>(desc.Height - 1 - y) * desc.Width * 4;
            for (UINT x = 0; x < desc.Width; ++x) {
                out[x * 4 + 0] = row[x * 4 + 2];
                out[x * 4 + 1] = row[x * 4 + 1];
                out[x * 4 + 2] = row[x * 4 + 0];
                out[x * 4 + 3] = 255;
            }
        }
        device_context_->Unmap(staging.Get(), 0);
        BITMAPFILEHEADER file{};
        BITMAPINFOHEADER info{};
        info.biSize = sizeof(info);
        info.biWidth = static_cast<LONG>(desc.Width);
        info.biHeight = static_cast<LONG>(desc.Height);
        info.biPlanes = 1;
        info.biBitCount = 32;
        file.bfType = 0x4D42;
        file.bfOffBits = sizeof(file) + sizeof(info);
        file.bfSize = file.bfOffBits + static_cast<DWORD>(pixels.size());
        const HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (handle == INVALID_HANDLE_VALUE) return;
        DWORD written{};
        WriteFile(handle, &file, sizeof(file), &written, nullptr);
        WriteFile(handle, &info, sizeof(info), &written, nullptr);
        WriteFile(handle, pixels.data(), static_cast<DWORD>(pixels.size()), &written, nullptr);
        CloseHandle(handle);
        gta6master_log::write("Preview written: " + utf8(path));
    }
    int preview_frame_{};
#endif

    HINSTANCE instance_;
    HWND window_{};
    HWND game_{};
    bool polled_[256]{};
    bool polling_{};
    bool close_requested_{};
    bool dirty_{};
    bool input_dirty_{};
    ULONGLONG next_input_save_{};
    ULONGLONG next_save_{};
    bool rescale_{};
    // Input
    Edge combo_edge_, accept_, back_, favorite_, prev_section_, next_section_, close_;
    Repeat up_, down_, left_, right_, page_up_, page_down_;
    std::uint16_t pad_swallow_{};
    bool stick_armed_{};
    bool last_pad_{true};
    HANDLE hold_event_{};
    bool hold_supported_{};
    bool holding_{};
    // Navigation
    int section_{Player};
    std::vector<Page> pages_;
    std::unordered_map<int, menu_ui::PageState> page_states_;
    Text toast_{Text::FavoriteAdded};
    ULONGLONG toast_until_{};
    // Values
    ULONGLONG next_refresh_{}, next_location_load_{};
    std::vector<saved_locations::Location> locations_;
    bool location_file_error_{};
    bool delete_mode_{};
    char location_name_[96]{};
    int wanted_level_{1};
    int max_wanted_level_{5};
    std::int64_t cash_amount_{1000000};
    char cash_text_[24]{};
    float stamina_depletion_{1.0f}, stamina_recharge_{1.0f};
    float forward_distance_{5.0f};
    int clock_hour_{12}, clock_minute_{};
    int clock_speed_index_{2};
    int run_rate_index_{1}, traffic_index_{4}, peds_index_{4}, power_index_{}, gravity_index_{};
    int rain_index_{}, wind_index_{}, weapon_set_{};
    float time_scale_{0.5f};
    int weather_index_{};
    int progress_character_{};
    int attribute_ranks_[2][4]{{100, 100, 100, 100}, {100, 100, 100, 100}};
    int criminal_record_[2]{};
    int relationship_points_{50};
    int spawn_category_{-1};
    char spawn_search_[64]{};
    int weapon_category_{-1};
    char weapon_search_[64]{};
    std::deque<std::uint32_t> weapon_queue_;
    int weapon_total_{}, weapon_done_{}, weapon_retries_{};
    ULONGLONG next_weapon_{};
    std::unordered_map<std::string, std::size_t> vehicle_index_;
    // Text
    std::unordered_map<std::size_t, std::string> stripped_;
    char scratch_[8][160]{};
    unsigned scratch_index_{};
    // Rendering
    bool class_registered_{};
    bool win32_ready_{};
    bool dx11_ready_{};
    bool body_font_{};
    bool cjk_font_{};
    ImFont* bold_font_{};
    i18n::Language language_{i18n::Language::Spanish};
    int width_{};
    int height_{};
    float scale_{1.0f};
    ImGuiContext* context_{};
    ComPtr<IDXGISwapChain> swap_chain_;
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> device_context_;
    ComPtr<ID3D11RenderTargetView> target_;
};

DWORD run_session(HINSTANCE instance) {
    gta6master_log::initialize();
    gta6master_log::write("gta6master session started in VIctory PID " +
        std::to_string(GetCurrentProcessId()) + ".");
    const auto pid = GetCurrentProcessId();
    Handle map(OpenFileMappingW(FILE_MAP_WRITE, FALSE, ipc_name(pid, L".state").c_str()));
    Handle ready(OpenEventW(EVENT_MODIFY_STATE, FALSE, ipc_name(pid, L".ready").c_str()));
    Handle stop(OpenEventW(SYNCHRONIZE, FALSE, ipc_name(pid, L".stop").c_str()));
    // Claude Opus 5.5 (CGBJ-078): loaded by VIctory from its mods folder before the game starts, with no loader.
    // Without the loader's objects, the session makes its own (a stop event never set: the session ends with the
    // game window) and waits for this process's VIctory window itself, as the loader would have chosen it.
    if (!map && !ready && !stop) {
        gta6master_log::write("No loader: loaded as a mod; waiting for the game window.");
        HWND window{};
        for (int i = 0; i < 1800 && !window; ++i) {
            for (const auto& target : victory_windows::find_targets())
                if (target.pid == pid) window = target.window;
            if (!window) Sleep(500);
        }
        if (!window) {
            gta6master_log::write("Startup failed: no VIctory window in 15 minutes.");
            gta6master_log::shutdown();
            return 1;
        }
        // Give the game a moment to finish its start before the native hook goes in.
#if !defined(GTA6MASTER_PREVIEW)
        Sleep(5000);
#endif
        map.value = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Session), nullptr);
        ready.value = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        stop.value = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (map) {
            SessionView own(map.value, FILE_MAP_WRITE);
            if (own.data) own.data->game_window = reinterpret_cast<ULONG_PTR>(window);
        }
    }
    if (!map || !ready || !stop) {
        gta6master_log::write("Startup failed: loader IPC objects could not be opened.");
        gta6master_log::shutdown();
        return 1;
    }
    SessionView session(map.value, FILE_MAP_WRITE);
    if (!session.data) {
        gta6master_log::write("Startup failed: loader IPC memory could not be mapped.");
        gta6master_log::shutdown();
        return 1;
    }

    const auto report = [&](Startup status) {
        InterlockedExchange(&session.data->startup, static_cast<LONG>(status));
        SetEvent(ready.value);
    };
    const auto game = reinterpret_cast<HWND>(session.data->game_window);
    DWORD owner{};
    GetWindowThreadProcessId(game, &owner);
    if (owner != pid) {
        gta6master_log::write("Startup failed: game window owner does not match the VIctory PID.");
        report(Startup::InvalidWindow);
        gta6master_log::shutdown();
        return 1;
    }
    Menu menu(instance);
    if (!menu.initialize(game)) {
        gta6master_log::write("Startup failed: menu renderer initialization failed.");
        report(Startup::GraphicsError);
        gta6master_log::shutdown();
        return 1;
    }
    gta6master_log::write("gta6master menu initialized.");
    lua_scripts::initialize();
    report(Startup::Ready);
    std::thread runtime_thread([] { native_invoker::initialize(); });
    menu.run(game, stop.value);
    lua_scripts::shutdown();
    if (runtime_thread.joinable()) runtime_thread.join();
    if (!game_features::shutdown()) gta6master_log::write("Timed out restoring temporary trainer settings before unload.");
    gta6master_log::write("gta6master menu session is stopping.");
    const bool stopped = native_invoker::shutdown();
    if (!stopped) gta6master_log::write("Native hook shutdown failed; the DLL remains pinned.");
    gta6master_log::shutdown();
    return stopped ? 0 : 2;
}

DWORD WINAPI session_thread(void* instance) {
    const auto module = static_cast<HINSTANCE>(instance);
    const auto result = run_session(module);
    if (result == 2) {
        HMODULE pinned{};
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(&session_thread), &pinned);
    }
    FreeLibraryAndExitThread(module, result);
}

} // namespace

BOOL APIENTRY DllMain(HINSTANCE instance, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        // Windows calls the worker after DLL_PROCESS_ATTACH returns. Keep all
        // window, graphics and session initialization outside the loader lock.
        const HANDLE thread = CreateThread(nullptr, 0, session_thread, instance, 0, nullptr);
        if (!thread) return FALSE;
        CloseHandle(thread);
    }
    return TRUE;
}
