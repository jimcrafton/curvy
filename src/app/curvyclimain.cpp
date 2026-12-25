// curvyCli - renders a document's output node to disk, or exports it to another format, without the editor. See docs/curvy-cli.md.

#include "curvy/app/curvycli.h"

#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    const std::vector<std::string> args(argv + 1, argv + argc);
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
