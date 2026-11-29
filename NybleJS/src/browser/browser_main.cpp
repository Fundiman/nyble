// Main Nyble browser host: SpiderMonkey-style NybleJS embedding + NybleR
// native frame loop. The default `njs` binary is intentionally unchanged.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>

#include "browser/nyble_browser_c.h"
#include "engine/nyble_sm.h"

namespace {

struct BrowserOptions {
    std::string html;
    std::string html_file;
    std::string script_file;
    std::string title = "Nyble";
    uint32_t width = 640;
    uint32_t height = 480;
    uint32_t fps = 0;
    uint32_t frames = 0;
};

bool read_file(const std::string& path, std::string& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    std::ostringstream buffer;
    buffer << file.rdbuf();
    out = buffer.str();
    return true;
}

bool parse_u32(const std::string& value, uint32_t& out) {
    try {
        size_t used = 0;
        unsigned long long parsed = std::stoull(value, &used);
        if (used != value.size() || parsed > std::numeric_limits<uint32_t>::max()) return false;
        out = static_cast<uint32_t>(parsed);
        return true;
    } catch (...) {
        return false;
    }
}

bool parse_args(int argc, char** argv, BrowserOptions& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next = [&](std::string& destination) -> bool {
            if (i + 1 >= argc) {
                std::cerr << "missing value for " << arg << '\n';
                return false;
            }
            destination = argv[++i];
            return true;
        };
        auto next_u32 = [&](uint32_t& destination) -> bool {
            std::string value;
            return next(value) && parse_u32(value, destination);
        };

        if (arg == "--html") {
            if (!next(options.html)) return false;
        } else if (arg == "--html-file") {
            if (!next(options.html_file)) return false;
        } else if (arg == "--script") {
            if (!next(options.script_file)) return false;
        } else if (arg == "--title") {
            if (!next(options.title)) return false;
        } else if (arg == "--width") {
            if (!next_u32(options.width)) return false;
        } else if (arg == "--height") {
            if (!next_u32(options.height)) return false;
        } else if (arg == "--fps") {
            if (!next_u32(options.fps)) return false;
        } else if (arg == "--frames") {
            if (!next_u32(options.frames)) return false;
        } else if (arg == "--help" || arg == "-help") {
            std::cout
                << "Usage: nyble [options] [script.js]\n"
                << "  --html <html>       Initial document HTML\n"
                << "  --html-file <path>  Read initial HTML from a file\n"
                << "  --script <path>     JavaScript to run before the frame loop\n"
                << "  --title <title>     Window title\n"
                << "  --width <px>        Initial window width (default 640)\n"
                << "  --height <px>       Initial window height (default 480)\n"
                << "  --fps <n>           CPU frame cap (0 = uncapped)\n"
                << "  --frames <n>        Stop after n frames (tests/smokes)\n";
            return false;
        } else if (!arg.empty() && arg[0] == '-') {
            std::cerr << "unknown option: " << arg << '\n';
            return false;
        } else if (options.script_file.empty()) {
            options.script_file = arg;
        } else {
            std::cerr << "unexpected argument: " << arg << '\n';
            return false;
        }
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    BrowserOptions options;
    if (!parse_args(argc, argv, options)) return 1;

    std::string html = options.html;
    if (!options.html_file.empty()) {
        if (!read_file(options.html_file, html)) {
            std::cerr << "cannot read HTML file: " << options.html_file << '\n';
            return 1;
        }
    }
    std::string script;
    if (!options.script_file.empty() && !read_file(options.script_file, script)) {
        std::cerr << "cannot read script file: " << options.script_file << '\n';
        return 1;
    }

    NyRuntime* runtime = Ny_NewRuntime(0, /*node_compat=*/0);
    NyContext* cx = Ny_NewContext(runtime, argc, argv);
    if (!runtime || !cx) {
        std::cerr << "NybleJS runtime could not start\n";
        Ny_DestroyContext(cx);
        Ny_DestroyRuntime(runtime);
        return 1;
    }

    nyble_browser* browser = nyble_browser_create(
        Ny_GetIsolate(cx),
        html.empty() ? nullptr : html.c_str(),
        html.size(),
        options.title.c_str(),
        options.width,
        options.height,
        options.fps,
        options.frames);
    if (!browser) {
        std::cerr << "Nyble browser host could not start\n";
        Ny_DestroyContext(cx);
        Ny_DestroyRuntime(runtime);
        return 1;
    }

    if (!script.empty()) {
        NyValue result = Ny_Evaluate(cx, script.data(), script.size());
        Ny_DrainJobQueue(cx);
        char* exception = nullptr;
        if (Ny_HasPendingException(cx, &exception)) {
            std::cerr << "Uncaught " << (exception ? exception : "JavaScript error") << '\n';
            std::free(exception);
            Ny_FreeValue(cx, result);
            nyble_browser_release(browser);
            Ny_DestroyContext(cx);
            Ny_DestroyRuntime(runtime);
            return 1;
        }
        char* rendered = Ny_ToString(cx, result);
        if (rendered && *rendered) std::cout << rendered << '\n';
        std::free(rendered);
        Ny_FreeValue(cx, result);
    }

    const int status = nyble_browser_run(browser);
    const std::string browser_error = nyble_browser_last_error(browser);
    Ny_DrainJobQueue(cx);
    if (status == NYBLE_BROWSER_SKIPPED) {
        std::cout << "nyble browser loop: skipped (" << browser_error << ")\n";
        nyble_browser_release(browser);
        Ny_DestroyContext(cx);
        Ny_DestroyRuntime(runtime);
        return 0;
    }
    if (status != 0 || !browser_error.empty()) {
        std::cerr << "nyble browser loop failed: " << browser_error << '\n';
        nyble_browser_release(browser);
        Ny_DestroyContext(cx);
        Ny_DestroyRuntime(runtime);
        return 1;
    }

    std::cout << "nyble browser loop: ok\n";
    nyble_browser_release(browser);
    Ny_DestroyContext(cx);
    Ny_DestroyRuntime(runtime);
    return 0;
}
