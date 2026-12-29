#pragma once

#include "app_icon.hpp"
#include "red/game.hpp"
#include "red/link.hpp"
#include "red/save.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace red::desktop {
namespace fs = std::filesystem;
inline constexpr char title[] = "Pokémon Red";
inline constexpr char help[] =
    "Move        Arrow keys or D-pad\n"
    "A / B        Z / X or gamepad south / east\n"
    "Start         Enter\n"
    "Select       Shift or Backspace\n\n"
    "P               Pause\n"
    "M              Mute\n"
    "Tab           Hold for fast-forward\n"
    "F2             Switch palette\n"
    "F11           Full screen\n"
    "Esc           Quit\n\n"
    "Use SAVE in the game's Start menu before quitting.";
inline constexpr char linkHelp[] =
    "\n\nLocal Cable Club\n"
    "Left player uses the keys above.\n"
    "Right player uses WASD, G / H, R for Start, T for Select.\n"
    "F3 switches sound. F4 swaps gamepads.\n"
    "At the Cable Club, both players choose the same room,\n"
    "turn toward the table and press A. Use Start, RESET to leave.";
using Palette = std::array<Uint32, 4>;
inline constexpr std::array<Palette, 3> palettes{{
    {0xffffffff, 0xff999999, 0xff555555, 0xff000000},
    {0xffe0f8d0, 0xff88c070, 0xff346856, 0xff081820},
    {0xfffff2da, 0xffe99d73, 0xffaa414c, 0xff301e38},
}};

template<class T, auto Destroy>
using Object = std::unique_ptr<T, decltype(Destroy)>;
using Window = Object<SDL_Window, SDL_DestroyWindow>;
using Renderer = Object<SDL_Renderer, SDL_DestroyRenderer>;
using Texture = Object<SDL_Texture, SDL_DestroyTexture>;
using Stream = Object<SDL_AudioStream, SDL_DestroyAudioStream>;
using Pad = Object<SDL_Gamepad, SDL_CloseGamepad>;
using Surface = Object<SDL_Surface, SDL_DestroySurface>;

inline void require(bool ok, const char* operation) {
    if (!ok) throw std::runtime_error(std::string(operation) + " - " + SDL_GetError());
}

inline fs::path utf8Path(std::string_view text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}

inline std::string utf8(const fs::path& path) {
    auto u = path.u8string();
    return {u.begin(), u.end()};
}

struct Options {
    int scale = 5, frames = 0;
    bool mute = false, fullscreen = false, hidden = false;
    bool linked = false;
    fs::path save, otherSave, screenshot;
};

inline Options arguments(int argc, char** argv) {
    Options opts;
    bool scaleSet = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        auto value = [&]() -> std::string_view {
            if (++i >= argc) throw std::runtime_error("Missing option value");
            return argv[i];
        };
        auto number = [&](int max) {
            const auto v = value();
            int parsed = 0;
            const auto result = std::from_chars(v.data(), v.data() + v.size(), parsed);
            if (result.ec != std::errc{} || result.ptr != v.data() + v.size() || parsed < 1 || parsed > max)
                throw std::runtime_error("Invalid value for " + std::string(arg));
            return parsed;
        };
        auto path = [&]() {
            const auto v = value();
            if (v.empty()) throw std::runtime_error("Empty path for " + std::string(arg));
            return utf8Path(v);
        };
        if (arg == "--scale") { opts.scale = number(12); scaleSet = true; }
        else if (arg == "--frames") opts.frames = number(10'000'000);
        else if (arg == "--save") opts.save = path();
        else if (arg == "--link") opts.linked = true;
        else if (arg == "--link-save") { opts.linked = true; opts.otherSave = path(); }
        else if (arg == "--screenshot") opts.screenshot = path();
        else if (arg == "--fullscreen") opts.fullscreen = true;
        else if (arg == "--mute") opts.mute = true;
        else if (arg == "--hidden") opts.hidden = true;
        else throw std::runtime_error("Unknown option " + std::string(arg));
    }
    if (opts.hidden && !opts.frames) throw std::runtime_error("--hidden requires a finite --frames count");
    if (!opts.screenshot.empty() && !opts.frames) throw std::runtime_error("--screenshot requires --frames");
    if (opts.linked && !scaleSet) opts.scale = 4;
    return opts;
}

inline fs::path defaultSave() {
    std::unique_ptr<char, decltype(&SDL_free)> path(SDL_GetPrefPath("pokered-cpp", "Red"), SDL_free);
    require(bool(path), "Cannot find save folder");
    return utf8Path(path.get()) / "Red.sav";
}

inline Byte buttons(SDL_Gamepad* pad, bool rightPlayer = false,
                    const bool* key = SDL_GetKeyboardState(nullptr)) {
    auto pressed = [pad](SDL_GamepadButton b) { return pad && SDL_GetGamepadButton(pad, b); };
    const int ax = pad ? SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) : 0;
    const int ay = pad ? SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) : 0;
    Byte mask = 0;
    if (key[rightPlayer ? SDL_SCANCODE_G : SDL_SCANCODE_Z] || pressed(SDL_GAMEPAD_BUTTON_SOUTH)) mask |= A;
    if (key[rightPlayer ? SDL_SCANCODE_H : SDL_SCANCODE_X] || pressed(SDL_GAMEPAD_BUTTON_EAST)) mask |= B;
    const bool start = rightPlayer ? key[SDL_SCANCODE_R] : key[SDL_SCANCODE_RETURN] || key[SDL_SCANCODE_KP_ENTER];
    const bool select = rightPlayer ? key[SDL_SCANCODE_T] :
                        key[SDL_SCANCODE_LSHIFT] || key[SDL_SCANCODE_RSHIFT] || key[SDL_SCANCODE_BACKSPACE];
    if (start || pressed(SDL_GAMEPAD_BUTTON_START)) mask |= Start;
    if (select || pressed(SDL_GAMEPAD_BUTTON_BACK)) mask |= Select;
    const bool up = key[rightPlayer ? SDL_SCANCODE_W : SDL_SCANCODE_UP] ||
                      pressed(SDL_GAMEPAD_BUTTON_DPAD_UP) || ay < -16000;
    const bool down = key[rightPlayer ? SDL_SCANCODE_S : SDL_SCANCODE_DOWN] ||
                      pressed(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || ay > 16000;
    const bool left = key[rightPlayer ? SDL_SCANCODE_A : SDL_SCANCODE_LEFT] ||
                      pressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || ax < -16000;
    const bool right = key[rightPlayer ? SDL_SCANCODE_D : SDL_SCANCODE_RIGHT] ||
                      pressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || ax > 16000;
    if (up != down) mask |= up ? Up : Down;
    if (left != right) mask |= left ? Left : Right;
    return mask;
}

class Desktop {
    friend struct ControllerTest;
    friend struct LinkTest;
    Game game_{translatedProgram()};
    std::unique_ptr<Game> other_;
    LinkCable cable_;
    Options options_;
    std::optional<SaveLock> saveLock_, otherLock_;
    Window window_{nullptr, SDL_DestroyWindow};
    Renderer renderer_{nullptr, SDL_DestroyRenderer};
    Texture texture_{nullptr, SDL_DestroyTexture};
    Stream stream_{nullptr, SDL_DestroyAudioStream};
    Pad pad_{nullptr, SDL_CloseGamepad};
    Pad otherPad_{nullptr, SDL_CloseGamepad};
    std::vector<Uint32> pixels_;
    int screenWidth_ = width;
    bool otherSound_ = false;
    std::size_t palette_ = 0;
    bool running_ = true, paused_ = false, focus_ = true, fast_ = false;
    Uint64 due_ = 0;
    Tick saved_ = 0, otherSaved_ = 0;

    void titleBar() {
        std::string text = title;
        if (other_) {
            text += "   ·   Local link";
            if (!options_.mute && stream_) text += otherSound_ ? "   ·   Sound 2" : "   ·   Sound 1";
        }
        if (paused_ || !focus_) text += "   ·   Paused";
        if (fast_) text += "   ·   4×";
        if (options_.mute) text += "   ·   Muted";
        else if (!stream_) text += "   ·   Audio unavailable";
        text += "   ·   F1 Help";
        SDL_SetWindowTitle(window_.get(), text.c_str());
    }

    void resetClock() {
        if (stream_) SDL_ClearAudioStream(stream_.get());
        due_ = SDL_GetTicksNS();
        titleBar();
    }

    void toggleFullscreen() {
        options_.fullscreen = !options_.fullscreen;
        require(SDL_SetWindowFullscreen(window_.get(), options_.fullscreen), "Full screen");
    }

    void openSound() {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return;
        const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, Audio::sampleRate};
        stream_.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr));
        if (stream_) {
            SDL_SetAudioStreamGain(stream_.get(), 0.65f);
            if (!SDL_ResumeAudioStreamDevice(stream_.get())) stream_.reset();
        }
    }

    void connect(SDL_JoystickID id) {
        if ((pad_ && SDL_GetGamepadID(pad_.get()) == id) ||
            (otherPad_ && SDL_GetGamepadID(otherPad_.get()) == id)) return;
        if (!pad_) pad_.reset(SDL_OpenGamepad(id));
        else if (other_ && !otherPad_) otherPad_.reset(SDL_OpenGamepad(id));
    }

    void openPads() {
        int count = 0;
        std::unique_ptr<SDL_JoystickID, decltype(&SDL_free)> ids(SDL_GetGamepads(&count), SDL_free);
        for (int i = 0; ids && i < count; ++i) connect(ids.get()[i]);
    }

    void events() {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            switch (ev.type) {
            case SDL_EVENT_QUIT: case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                running_ = false;
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST: case SDL_EVENT_WINDOW_MINIMIZED:
                if (!options_.frames) { focus_ = false; resetClock(); }
                break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED: case SDL_EVENT_WINDOW_RESTORED:
                focus_ = true;
                resetClock();
                break;
            case SDL_EVENT_GAMEPAD_ADDED:
                connect(ev.gdevice.which);
                break;
            case SDL_EVENT_GAMEPAD_REMOVED:
                if (pad_ && SDL_GetGamepadID(pad_.get()) == ev.gdevice.which) pad_.reset();
                if (otherPad_ && SDL_GetGamepadID(otherPad_.get()) == ev.gdevice.which) otherPad_.reset();
                openPads();
                break;
            case SDL_EVENT_KEY_DOWN:
                if (ev.key.repeat) break;
                switch (ev.key.scancode) {
                case SDL_SCANCODE_ESCAPE: running_ = false; break;
                case SDL_SCANCODE_F11: toggleFullscreen(); break;
                case SDL_SCANCODE_F2: palette_ = (palette_ + 1) % palettes.size(); break;
                case SDL_SCANCODE_F3: if (other_) otherSound_ = !otherSound_; break;
                case SDL_SCANCODE_F4: if (other_) pad_.swap(otherPad_); break;
                case SDL_SCANCODE_P: if (!options_.frames) paused_ = !paused_; break;
                case SDL_SCANCODE_M:
                    options_.mute = !options_.mute;
                    if (!options_.mute && !stream_) openSound();
                    break;
                case SDL_SCANCODE_F1: {
                    auto info = std::string(help);
                    if (other_) info += linkHelp;
                    info += "\n\n" + utf8(options_.save);
                    if (other_) info += "\n" + utf8(options_.otherSave);
                    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, title, info.c_str(), window_.get());
                    break;
                }
                default: continue;
                }
                resetClock();
                break;
            default: break;
            }
        }
        const bool fast = SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_TAB];
        if (fast != fast_) { fast_ = fast; resetClock(); }
    }

    void render(const fs::path* capture = nullptr) {
        const auto& colors = palettes[palette_];
        auto copy = [&](const Game& game, int x) {
            for (int y = 0; y < height; ++y) {
                const auto row = game.display.frame.begin() + y * width;
                std::transform(row, row + width, pixels_.begin() + y * screenWidth_ + x,
                               [&](Byte shade) { return colors[shade]; });
            }
        };
        copy(game_, 0);
        if (other_) copy(*other_, width);
        require(SDL_UpdateTexture(texture_.get(), nullptr, pixels_.data(), screenWidth_ * 4), "Update texture");
        require(SDL_RenderClear(renderer_.get()), "Clear");
        require(SDL_RenderTexture(renderer_.get(), texture_.get(), nullptr, nullptr), "Draw");
        if (capture) {
            Surface image(SDL_RenderReadPixels(renderer_.get(), nullptr), SDL_DestroySurface);
            require(bool(image), "Read back frame");
            const auto path = utf8(*capture);
            if (capture->extension() == ".png") {
#if SDL_VERSION_ATLEAST(3, 4, 0)
                require(SDL_SavePNG(image.get(), path.c_str()), "Save PNG");
#else
                throw std::runtime_error("PNG capture needs SDL 3.4 or newer. Use a .bmp file.");
#endif
            } else {
                require(SDL_SaveBMP(image.get(), path.c_str()), "Save BMP");
            }
        }
        require(SDL_RenderPresent(renderer_.get()), "Present");
    }

    void persist() {
        if (options_.frames) return; // A bounded render check is read-only.
        const bool changed = game_.saveGeneration != saved_;
        const bool otherChanged = other_ && other_->saveGeneration != otherSaved_;
        if (!changed && !otherChanged) return;
        // A trade finishes on the two machines at different instants.
        // Do not write a half-completed exchange if the window closes.
        constexpr Word linkState = 0xd12b;
        constexpr Byte trading = 0x32;
        if (other_ && ((changed && game_.read(linkState) == trading) ||
                       (otherChanged && other_->read(linkState) == trading))) {
            if (!(changed && otherChanged)) return;
            writeSavePair(options_.save, game_.completedSave, options_.otherSave, other_->completedSave);
        } else {
            if (changed) writeSave(options_.save, game_.completedSave);
            if (otherChanged) writeSave(options_.otherSave, other_->completedSave);
        }
        saved_ = game_.saveGeneration;
        if (other_) otherSaved_ = other_->saveGeneration;
    }

    void simulate() {
        const auto input = options_.frames ? Byte(0) : buttons(pad_.get());
        const auto otherInput = options_.frames || !other_ ? Byte(0) : buttons(otherPad_.get(), true);
        for (int i = 0; i < (fast_ && !options_.frames ? 4 : 1); ++i) {
            if (other_) cable_.frame(game_, input, *other_, otherInput);
            else game_.runFrame(input);
            persist();
        }
        if (!stream_ || options_.mute || fast_) return;
        const auto& pcm = otherSound_ ? other_->audio.samples() : game_.audio.samples();
        // Keep a finite queue through stalls and audio device changes.
        if (SDL_GetAudioStreamQueued(stream_.get()) < Audio::sampleRate * 4 / 10 &&
            !SDL_PutAudioStreamData(stream_.get(), pcm.data(), int(pcm.size() * sizeof(Audio::Sample)))) {
            stream_.reset();
            titleBar();
        }
    }

public:
    explicit Desktop(Options options) : options_(std::move(options)) {
        if (options_.save.empty()) options_.save = defaultSave();
        if (options_.linked) {
            if (options_.otherSave.empty()) {
                auto name = options_.save.stem();
                name += "-2";
                name += options_.save.extension();
                options_.otherSave = options_.save.parent_path() / name;
            }
            other_ = std::make_unique<Game>(translatedProgram());
            screenWidth_ = 2 * width;
        }
        validatePaths(options_.save, options_.otherSave, options_.screenshot);
        if (!options_.frames) {
            saveLock_.emplace(options_.save);
            if (other_) otherLock_.emplace(options_.otherSave);
        }
        game_.sram = readSave(options_.save);
        if (other_) other_->sram = readSave(options_.otherSave);
        pixels_.resize(screenWidth_ * height);
        const auto flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                           (options_.hidden ? SDL_WINDOW_HIDDEN : 0);
        window_.reset(SDL_CreateWindow(title, screenWidth_ * options_.scale, height * options_.scale, flags));
        require(bool(window_), "Create window");
        auto icon = translated::icon;
        Surface image(SDL_CreateSurfaceFrom(16, 16, SDL_PIXELFORMAT_ARGB8888, icon.data(), 16 * 4),
                      SDL_DestroySurface);
        if (image) SDL_SetWindowIcon(window_.get(), image.get());
        SDL_SetWindowMinimumSize(window_.get(), screenWidth_, height);
        if (options_.fullscreen) require(SDL_SetWindowFullscreen(window_.get(), true), "Full screen");
        renderer_.reset(SDL_CreateRenderer(window_.get(), nullptr));
        if (!renderer_) renderer_.reset(SDL_CreateRenderer(window_.get(), "software"));
        require(bool(renderer_), "Create renderer");
        require(SDL_SetRenderLogicalPresentation(renderer_.get(), screenWidth_, height,
                 SDL_LOGICAL_PRESENTATION_INTEGER_SCALE), "Set integer scaling");
        SDL_SetRenderDrawColor(renderer_.get(), 9, 11, 14, 255);
        texture_.reset(SDL_CreateTexture(renderer_.get(), SDL_PIXELFORMAT_ARGB8888,
                                         SDL_TEXTUREACCESS_STREAMING, screenWidth_, height));
        require(bool(texture_), "Create screen texture");
        require(SDL_SetTextureScaleMode(texture_.get(), SDL_SCALEMODE_NEAREST), "Set pixel scaling");
        if (SDL_InitSubSystem(SDL_INIT_GAMEPAD)) openPads();
        if (!options_.mute) openSound();
        resetClock();
    }

    bool step() {
        events();
        if (!running_) return false;
        if (!paused_ && focus_) simulate();
        const bool capture = options_.frames && game_.frames == Tick(options_.frames) &&
                             !options_.screenshot.empty();
        render(capture ? &options_.screenshot : nullptr);
        return true;
    }

    void run() {
        constexpr Uint64 interval = 1'000'000'000ull * dotsPerFrame / frequency;
        while (step()) {
            if (paused_ || !focus_) {
                SDL_Delay(32);
                continue;
            }
            if (options_.frames) {
                if (game_.frames >= Tick(options_.frames)) break;
                continue;
            }
            due_ += interval;
            const Uint64 now = SDL_GetTicksNS();
            if (due_ > now) SDL_DelayPrecise(due_ - now);
            else if (now - due_ > interval * 4) due_ = now;
        }
        if (options_.frames) {
            std::cout << game_.describe() << '\n';
            if (other_) std::cout << other_->describe() << '\n';
        }
    }
};
} // namespace red::desktop
