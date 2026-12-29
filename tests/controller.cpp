#define SDL_MAIN_HANDLED
#include "../src/desktop.hpp"
#include <SDL3/SDL_main.h>
#include "recording.hpp"
#include "captures.hpp"

#include <chrono>
#include <map>

namespace red::desktop {
struct ControllerTest {
    SDL_JoystickID which = 0;
    SDL_Joystick* stick = nullptr;
    Options options;
    std::unique_ptr<Desktop> app;

    void launch() {
        app = std::make_unique<Desktop>(options);
        app->events();
        require(bool(app->stream_), "Open dummy SDL audio stream");
        require(bool(app->pad_), "Discover virtual controller");
        // Another gamepad may already be plugged in. The test only sends
        // events to its own virtual device.
        if (SDL_GetGamepadID(app->pad_.get()) != which)
            app->pad_.reset(SDL_OpenGamepad(which));
        require(bool(app->pad_), "Open virtual controller");
        stick = SDL_GetGamepadJoystick(app->pad_.get());
        require(stick && SDL_GetJoystickID(stick) == which, "Identify controller");
    }

    void hotkey(SDL_Scancode code) {
        SDL_Event event{};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.scancode = code;
        event.key.down = true;
        require(SDL_PushEvent(&event), "Send key");
        app->events();
    }

    void input(int frames, const std::string& key) {
        static const std::map<std::string, std::pair<SDL_GamepadButton, Byte>> mapping{
            {"wait", {SDL_GAMEPAD_BUTTON_INVALID, 0}},
            {"up", {SDL_GAMEPAD_BUTTON_DPAD_UP, Up}},
            {"down", {SDL_GAMEPAD_BUTTON_DPAD_DOWN, Down}},
            {"left", {SDL_GAMEPAD_BUTTON_DPAD_LEFT, Left}},
            {"right", {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, Right}},
            {"a", {SDL_GAMEPAD_BUTTON_SOUTH, A}},
            {"b", {SDL_GAMEPAD_BUTTON_EAST, B}},
            {"select", {SDL_GAMEPAD_BUTTON_BACK, Select}},
            {"start", {SDL_GAMEPAD_BUTTON_START, Start}},
        };
        const auto [button, mask] = mapping.at(key);
        if (mask) require(SDL_SetJoystickVirtualButton(stick, button, true), "Press button");
        SDL_UpdateJoysticks();
        require(buttons(app->pad_.get()) == mask, "Gamepad mapping");
        for (int i = 0; i < frames; ++i) {
            require(app->step(), "Desktop exited early");
            require(app->game_.keys == mask, "Game received different buttons");
        }
        if (mask) require(SDL_SetJoystickVirtualButton(stick, button, false), "Release button");
        SDL_UpdateJoysticks();
    }

    void run(const std::string& path, const Captures& captures) {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.name = "Red controller test";
        which = SDL_AttachVirtualJoystick(&desc);
        require(which != 0, "Attach virtual controller");
        options.hidden = true;
        options.scale = captures.enabled() ? 4 : 1;
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        const fs::path directory = "controller-" + std::to_string(nonce);
        require(fs::create_directory(directory), "Create isolated save directory");
        options.save = directory / "Red.sav";
        launch();
        bool busy = false;
        try {
            SaveLock competing(options.save);
        } catch (const std::runtime_error&) {
            busy = true;
        }
        require(busy && !fs::exists(options.save), "Lock save before starting play");

        hotkey(SDL_SCANCODE_P);
        require(app->step() && app->paused_ && !app->game_.frames, "Pause");
        hotkey(SDL_SCANCODE_P);
        require(!app->paused_, "Resume");
        hotkey(SDL_SCANCODE_M);
        require(app->options_.mute, "Mute");
        hotkey(SDL_SCANCODE_M);
        require(!app->options_.mute, "Unmute");
        hotkey(SDL_SCANCODE_F2);
        require(app->palette_ == 1, "Change palette");
        for (std::size_t n = 1; n < palettes.size(); ++n) hotkey(SDL_SCANCODE_F2);
        require(app->palette_ == 0, "Wrap palette");
        require(SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTX, -18000), "Tilt stick");
        SDL_UpdateJoysticks();
        require(buttons(app->pad_.get()) == Left, "Left stick");
        require(SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTX, 0), "Center stick");
        for (auto key : {"up", "down", "left", "right", "a", "b", "start", "select"})
            input(0, key);

        const auto mark = [&](const std::string& label, auto&) {
            if (!captures.enabled()) return;
            for (const auto* name : {"title", "bedroom", "pallet", "lab", "charmander", "fight", "saved"}) {
                if (label != name) continue;
                const auto target = captures.file(name);
                app->render(&target);
            }
        };
        recording(path, [&](int n, const auto& key) { input(n, key); }, mark);
        require(app->saved_ && app->game_.completedSave == readSave(options.save), "Desktop save");
        const auto before = app->game_.state();
        require(before.level == 6 && before.map == 0, "Rival battle");
        require(bool(app->stream_), "Keep audio stream open");
        std::cout << "Saved via SDL3 controller " << app->game_.describe() << '\n';
        hotkey(SDL_SCANCODE_ESCAPE);
        require(!app->running_, "Escape key");
        app.reset();

        launch();
        input(550, "wait");
        for (int n = 0; n < 70; ++n) {
            input(6, "a");
            input(6, "wait");
        }
        input(120, "wait");
        const auto after = app->game_.state();
        require(before.level == after.level && before.party == after.party &&
                before.x == after.x && before.y == after.y && before.map == after.map &&
                before.hp == after.hp && app->game_.read(0xd088) == 2, "Desktop Continue");
        require(SDL_DetachVirtualJoystick(which), "Disconnect controller");
        app->events();
        require(!app->pad_ || SDL_GetGamepadID(app->pad_.get()) != which, "Hot unplug");
        std::cout << "Continue and hot unplug passed " << app->game_.describe() << '\n';
        app.reset();
        fs::remove(options.save);
        fs::remove(directory / "Red.sav.lock");
        fs::remove(directory);
    }
};
} // namespace red::desktop

int main(int argc, char** argv) try {
    using namespace red::desktop;
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    require(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD), "Initialize SDL3");
    const Captures captures(argc, argv);
    ControllerTest{}.run(argv[1], captures);
    SDL_Quit();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    SDL_Quit();
    return 1;
}
