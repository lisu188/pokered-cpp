#define SDL_MAIN_HANDLED
#include "../src/desktop.hpp"
#include <SDL3/SDL_main.h>

#include "link_session.hpp"
#include "captures.hpp"

#include <chrono>

namespace red::desktop {
struct LinkTest {
    std::unique_ptr<Desktop> app;
    SDL_JoystickID first = 0, second = 0;
    SDL_Joystick *a = nullptr, *b = nullptr;

    static SDL_JoystickID attach(const char* name) {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.name = name;
        const auto id = SDL_AttachVirtualJoystick(&desc);
        require(id != 0, "Attach virtual controller");
        return id;
    }

    static void pad(SDL_Joystick* stick, Byte mask) {
        constexpr SDL_GamepadButton map[]{
            SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_BACK,
            SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_LEFT,
            SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN
        };
        for (int i = 0; i < 8; ++i)
            require(SDL_SetJoystickVirtualButton(stick, map[i], (mask & (1 << i)) != 0),
                    "Set virtual input");
    }

    static void keyMap() {
        std::array<bool, SDL_SCANCODE_COUNT> keys{};
        constexpr SDL_Scancode one[]{SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RETURN,
                                     SDL_SCANCODE_RIGHT, SDL_SCANCODE_LEFT, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN};
        constexpr SDL_Scancode two[]{SDL_SCANCODE_G, SDL_SCANCODE_H, SDL_SCANCODE_T, SDL_SCANCODE_R,
                                     SDL_SCANCODE_D, SDL_SCANCODE_A, SDL_SCANCODE_W, SDL_SCANCODE_S};
        for (int i = 0; i < 8; ++i) {
            keys.fill(false);
            keys[one[i]] = keys[two[7 - i]] = true;
            require(buttons(nullptr, false, keys.data()) == (1 << i), "Left keyboard");
            require(buttons(nullptr, true, keys.data()) == (1 << (7 - i)), "Right keyboard");
        }
    }

    void hotkey(SDL_Scancode code) {
        SDL_Event event{};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.scancode = code;
        event.key.down = true;
        require(SDL_PushEvent(&event), "Send key");
        app->events();
    }

    void play(Byte left, Byte right, int frames) {
        pad(a, left);
        pad(b, right);
        SDL_UpdateJoysticks();
        while (frames--) {
            require(app->step(), "Desktop exited early");
            require(app->game_.keys == left && app->other_->keys == right, "Crossed controller inputs");
            require((app->saved_ >= 2) == (app->otherSaved_ >= 2), "Only one half of a trade reached disk");
        }
        // Check the entire CPU-side texture before the SDL upload.
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const auto i = y * width + x;
                const auto offset = 2 * y * width + x;
                const auto& colors = palettes[app->palette_];
                require(app->pixels_[offset] == colors[app->game_.display.frame[i]], "Left display");
                require(app->pixels_[offset + width] == colors[app->other_->display.frame[i]], "Right display");
            }
        }
    }

    void launch(const Options& options) {
        app = std::make_unique<Desktop>(options);
        app->events();
        app->pad_.reset();
        app->otherPad_.reset();
        app->connect(first);
        app->connect(second);
        require(app->pad_ && app->otherPad_ && app->other_, "Two-player launch");
        a = SDL_GetGamepadJoystick(app->pad_.get());
        b = SDL_GetGamepadJoystick(app->otherPad_.get());
        require(a && b && a != b, "Controller identity");
    }

    void run(const fs::path& tests, const Captures& captures) {
        keyMap();
        const auto battery = test::deskSave(tests, false);
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        const fs::path directory = "link-test-" + std::to_string(nonce);
        require(fs::create_directory(directory), "Create isolated save directory");
        Options options;
        options.scale = captures.enabled() ? 3 : 1;
        options.linked = options.hidden = true;
        options.save = directory / "Red.sav";
        const auto right = directory / "Red-2.sav";
        writeSave(options.save, battery);
        writeSave(right, battery);
        first = attach("Local left");
        second = attach("Local right");
        launch(options);
        require(app->options_.otherSave == right, "Second save name");
        hotkey(SDL_SCANCODE_F3);
        require(app->otherSound_, "Switch sound");
        hotkey(SDL_SCANCODE_F4);
        require(SDL_GetGamepadID(app->pad_.get()) == second &&
                SDL_GetGamepadID(app->otherPad_.get()) == first, "Swap controllers");
        hotkey(SDL_SCANCODE_F4);

        auto session = [&] {
            return test::LinkSession{app->game_, *app->other_, app->cable_,
                [&](Byte l, Byte r, int frames) { play(l, r, frames); },
                [&](const char* name) {
                    if (!captures.enabled()) return;
                    const auto target = captures.file(name);
                    app->render(&target);
                }};
        };
        session().trade();
        require(app->saved_ == 2 && app->otherSaved_ == 2, "Two committed saves");
        require(readSave(options.save) == app->game_.completedSave &&
                readSave(right) == app->other_->completedSave, "Committed trade on disk");
        require(readSave(directory / "Red.sav.bak")[0x2f2d] == 176 &&
                readSave(directory / "Red-2.sav.bak")[0x2f2e] == 165, "Pre-trade backups");

        app.reset();
        launch(options);
        play(0, 0, 550);
        for (int i = 0; i < 70; ++i) {
            play(A, A, 6);
            play(0, 0, 6);
        }
        play(0, 0, 120);
        require(app->game_.read(0xd164) == 165 && app->other_->read(0xd165) == 176,
                "Reopening traded saves from disk");
        app.reset();

        // A separate pair enters the Colosseum. Only the check-in should
        // reach disk, even after fainting, switching and leaving the room.
        auto arena = options;
        arena.save = directory / "Battle.sav";
        const auto opponent = directory / "Battle-2.sav";
        writeSave(arena.save, battery);
        writeSave(opponent, battery);
        launch(arena);
        session().battle();
        require(app->saved_ == 1 && app->otherSaved_ == 1, "Battle save generation");
        require(readSave(arena.save) == app->game_.completedSave &&
                readSave(opponent) == app->other_->completedSave, "Battle check-in saves");
        require(SDL_DetachVirtualJoystick(second), "Unplug second controller");
        app->events();
        require(app->pad_ && SDL_GetGamepadID(app->pad_.get()) == first, "First controller remains");
        require(SDL_DetachVirtualJoystick(first), "Unplug first controller");
        app.reset();
        fs::remove(options.save);
        fs::remove(right);
        fs::remove(directory / "Red.sav.bak");
        fs::remove(directory / "Red-2.sav.bak");
        fs::remove(arena.save);
        fs::remove(opponent);
        fs::remove(directory / "Battle.sav.bak");
        fs::remove(directory / "Battle-2.sav.bak");
        for (auto name : {"Red.sav.lock", "Red-2.sav.lock", "Battle.sav.lock", "Battle-2.sav.lock"})
            fs::remove(directory / name);
        fs::remove(directory);
        std::cout << "Dual SDL3 display, virtual controllers, trade, reload and battle passed.\n";
    }
};
} // namespace red::desktop

int main(int argc, char** argv) try {
    using namespace red::desktop;
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    require(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD), "Initialize SDL3");
    const Captures captures(argc, argv);
    LinkTest{}.run(argv[1], captures);
    SDL_Quit();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    SDL_Quit();
    return 1;
}
