#include "desktop.hpp"

#include <SDL3/SDL_main.h>

int main(int argc, char** argv) {
    using namespace red::desktop;
    bool hidden = false;
    for (int i = 1; i < argc; ++i)
        if (std::string_view(argv[i]) == "--hidden") hidden = true;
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
