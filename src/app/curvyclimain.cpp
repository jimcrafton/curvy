// curvyCli - renders a document's output node to disk, or exports it to another format, without the editor. See docs/curvy-cli.md.

#include "curvy/app/curvycli.h"

#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>

namespace {

    std::string toUtf8(const wchar_t* text) {
        const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
        if (size <= 1) {
            return {};
        }
        std::string out(std::size_t(size - 1), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
        return out;
    }

}

// The narrow argv is in the ANSI code page; the documents' paths are UTF-8.
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        args.push_back(toUtf8(argv[i]));
    }
#else
int main(int argc, char** argv) {
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        args.push_back(argv[i]);
    }
#endif
    curvy::CliOptions options;
    std::string error;
    if (!curvy::parseCliOptions(args, options, error)) {
        std::cerr << "curvyCli: " << error << "\n" << curvy::cliUsage();
        return int(curvy::CliExit::usage);
    }
    if (options.help) {
        std::cout << curvy::cliUsage();
        return int(curvy::CliExit::ok);
    }
    return int(curvy::runCli(options, std::cout, std::cerr));
}
