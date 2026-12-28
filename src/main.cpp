#include "red/game.hpp"
#include "red/save.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace red;
namespace fs = std::filesystem;
constexpr char title[] = "Pokémon Red";
constexpr char help[] =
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
using Palette = std::array<Uint32, 4>;
constexpr std::array<Palette, 3> palettes{{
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

void require(bool ok, const char* operation) {
    if (!ok) throw std::runtime_error(std::string(operation) + " - " + SDL_GetError());
}

fs::path utf8Path(std::string_view text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}

std::string utf8(const fs::path& path) {
    auto u = path.u8string();
    return {u.begin(), u.end()};
}

struct Options {
    int scale = 5, frames = 0;
    bool mute = false, fullscreen = false, hidden = false;
    fs::path save, screenshot;
};

Options arguments(int argc, char** argv) {
    Options opts;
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
        if (arg == "--scale") opts.scale = number(12);
        else if (arg == "--frames") opts.frames = number(10'000'000);
        else if (arg == "--save") opts.save = utf8Path(value());
        else if (arg == "--screenshot") opts.screenshot = utf8Path(value());
        else if (arg == "--fullscreen") opts.fullscreen = true;
        else if (arg == "--mute") opts.mute = true;
        else if (arg == "--hidden") opts.hidden = true;
        else throw std::runtime_error("Unknown option " + std::string(arg));
    }
    if (opts.hidden && !opts.frames) throw std::runtime_error("--hidden requires a finite --frames count");
    return opts;
}

fs::path defaultSave() {
    std::unique_ptr<char, decltype(&SDL_free)> path(SDL_GetPrefPath("pokered-cpp", "Red"), SDL_free);
    require(bool(path), "Cannot find save folder");
    return utf8Path(path.get()) / "Red.sav";
}

Byte buttons(SDL_Gamepad* pad) {
    const auto* key = SDL_GetKeyboardState(nullptr);
    auto pressed = [pad](SDL_GamepadButton b) { return pad && SDL_GetGamepadButton(pad, b); };
    const int ax = pad ? SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) : 0;
    const int ay = pad ? SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) : 0;
    Byte mask = 0;
    if (key[SDL_SCANCODE_Z] || pressed(SDL_GAMEPAD_BUTTON_SOUTH)) mask |= A;
    if (key[SDL_SCANCODE_X] || pressed(SDL_GAMEPAD_BUTTON_EAST)) mask |= B;
    if (key[SDL_SCANCODE_RETURN] || key[SDL_SCANCODE_KP_ENTER] ||
        pressed(SDL_GAMEPAD_BUTTON_START)) mask |= Start;
    if (key[SDL_SCANCODE_LSHIFT] || key[SDL_SCANCODE_RSHIFT] ||
        key[SDL_SCANCODE_BACKSPACE] || pressed(SDL_GAMEPAD_BUTTON_BACK)) mask |= Select;
    const bool up = key[SDL_SCANCODE_UP] || pressed(SDL_GAMEPAD_BUTTON_DPAD_UP) || ay < -16000;
    const bool down = key[SDL_SCANCODE_DOWN] || pressed(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || ay > 16000;
    const bool left = key[SDL_SCANCODE_LEFT] || pressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || ax < -16000;
    const bool right = key[SDL_SCANCODE_RIGHT] || pressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || ax > 16000;
    if (up != down) mask |= up ? Up : Down;
    if (left != right) mask |= left ? Left : Right;
    return mask;
}

class Desktop {
    Game game_{translatedProgram()};
    Options options_;
    Window window_{nullptr, SDL_DestroyWindow};
    Renderer renderer_{nullptr, SDL_DestroyRenderer};
    Texture texture_{nullptr, SDL_DestroyTexture};
    Stream stream_{nullptr, SDL_DestroyAudioStream};
    Pad pad_{nullptr, SDL_CloseGamepad};
    std::array<Uint32, width * height> pixels_{};
    std::size_t palette_ = 0;
    bool running_ = true, paused_ = false, focus_ = true, fast_ = false;
    Uint64 due_ = 0;
    Tick saved_ = 0;

    void titleBar() {
        std::string text = title;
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

    void openPad() {
        int count = 0;
        std::unique_ptr<SDL_JoystickID, decltype(&SDL_free)> ids(SDL_GetGamepads(&count), SDL_free);
        for (int i = 0; ids && i < count && !pad_; ++i)
            pad_.reset(SDL_OpenGamepad(ids.get()[i]));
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
                if (!pad_) pad_.reset(SDL_OpenGamepad(ev.gdevice.which));
                break;
            case SDL_EVENT_GAMEPAD_REMOVED:
                if (pad_ && SDL_GetGamepadID(pad_.get()) == ev.gdevice.which) {
                    pad_.reset();
                    openPad();
                }
                break;
            case SDL_EVENT_KEY_DOWN:
                if (ev.key.repeat) break;
                switch (ev.key.scancode) {
                case SDL_SCANCODE_ESCAPE: running_ = false; break;
                case SDL_SCANCODE_F11: toggleFullscreen(); break;
                case SDL_SCANCODE_F2: palette_ = (palette_ + 1) % palettes.size(); break;
                case SDL_SCANCODE_P: if (!options_.frames) paused_ = !paused_; break;
                case SDL_SCANCODE_M:
                    options_.mute = !options_.mute;
                    if (!options_.mute && !stream_) openSound();
                    break;
                case SDL_SCANCODE_F1: {
                    auto info = std::string(help) + "\n\n" + utf8(options_.save);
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

    void render() {
        const auto& colors = palettes[palette_];
        std::transform(game_.display.frame.begin(), game_.display.frame.end(), pixels_.begin(),
                       [&](Byte shade) { return colors[shade]; });
        require(SDL_UpdateTexture(texture_.get(), nullptr, pixels_.data(), width * 4), "Update texture");
        require(SDL_RenderClear(renderer_.get()), "Clear");
        require(SDL_RenderTexture(renderer_.get(), texture_.get(), nullptr, nullptr), "Draw");
        if (options_.frames && game_.frames == Tick(options_.frames) && !options_.screenshot.empty()) {
            Surface image(SDL_RenderReadPixels(renderer_.get(), nullptr), SDL_DestroySurface);
            require(bool(image), "Read back frame");
            require(SDL_SaveBMP(image.get(), utf8(options_.screenshot).c_str()), "Save screenshot");
        }
        require(SDL_RenderPresent(renderer_.get()), "Present");
    }

    void simulate() {
        const auto input = options_.frames ? Byte(0) : buttons(pad_.get());
        for (int i = 0; i < (fast_ && !options_.frames ? 4 : 1); ++i) {
            game_.runFrame(input);
            if (game_.saveGeneration != saved_) {
                writeSave(options_.save, game_.completedSave);
                saved_ = game_.saveGeneration;
            }
        }
        if (!stream_ || options_.mute || fast_) return;
        const auto& pcm = game_.audio.samples();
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
        game_.sram = readSave(options_.save);
        const auto flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                           (options_.hidden ? SDL_WINDOW_HIDDEN : 0);
        window_.reset(SDL_CreateWindow(title, width * options_.scale, height * options_.scale, flags));
        require(bool(window_), "Create window");
        SDL_SetWindowMinimumSize(window_.get(), width, height);
        if (options_.fullscreen) require(SDL_SetWindowFullscreen(window_.get(), true), "Full screen");
        renderer_.reset(SDL_CreateRenderer(window_.get(), nullptr));
        if (!renderer_) renderer_.reset(SDL_CreateRenderer(window_.get(), "software"));
        require(bool(renderer_), "Create renderer");
        require(SDL_SetRenderLogicalPresentation(renderer_.get(), width, height,
                 SDL_LOGICAL_PRESENTATION_INTEGER_SCALE), "Set integer scaling");
        SDL_SetRenderDrawColor(renderer_.get(), 9, 11, 14, 255);
        texture_.reset(SDL_CreateTexture(renderer_.get(), SDL_PIXELFORMAT_ARGB8888,
                                         SDL_TEXTUREACCESS_STREAMING, width, height));
        require(bool(texture_), "Create screen texture");
        require(SDL_SetTextureScaleMode(texture_.get(), SDL_SCALEMODE_NEAREST), "Set pixel scaling");
        if (SDL_InitSubSystem(SDL_INIT_GAMEPAD)) openPad();
        if (!options_.mute) openSound();
        resetClock();
    }

    void run() {
        constexpr Uint64 interval = 1'000'000'000ull * dotsPerFrame / frequency;
        while (running_) {
            events();
            if (!running_) break;
            if (paused_ || !focus_) {
                render();
                SDL_Delay(32);
                continue;
            }
            simulate();
            render();
            if (options_.frames) {
                if (game_.frames >= Tick(options_.frames)) break;
                continue;
            }
            due_ += interval;
            const Uint64 now = SDL_GetTicksNS();
            if (due_ > now) SDL_DelayPrecise(due_ - now);
            else if (now - due_ > interval * 4) due_ = now;
        }
        if (options_.frames) std::cout << game_.describe() << '\n';
    }
};
} // namespace

int main(int argc, char** argv) {
    bool hidden = false;
    try {
        auto opts = arguments(argc, argv);
        hidden = opts.hidden;
        SDL_SetAppMetadata(title, "0.1.0", "org.pokeredcpp.red");
        require(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS), "Initialize SDL3");
        std::make_unique<Desktop>(std::move(opts))->run();
        SDL_Quit();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        if (!hidden) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, e.what(), nullptr);
        SDL_Quit();
        return 1;
    }
}
