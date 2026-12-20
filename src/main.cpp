#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "cli.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#include <shellapi.h>

#include <cwchar>

namespace {

// Windows gives main() its arguments in the old code page, which can't hold Arabic file
// names. Read them as UTF-16 instead and turn them into UTF-8, as on every other system.
std::vector<std::string> utf8_arguments() {
    int count = 0;
    wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::string> args;
    for (int i = 1; i < count; ++i) {
        const int wide_length = static_cast<int>(std::wcslen(wide[i]));
        const int length = WideCharToMultiByte(CP_UTF8, 0, wide[i], wide_length, nullptr, 0, nullptr, nullptr);
        std::string arg(static_cast<std::size_t>(length > 0 ? length : 0), '\0');
        if (length > 0) {
            WideCharToMultiByte(CP_UTF8, 0, wide[i], wide_length, arg.data(), length, nullptr, nullptr);
        }
        args.push_back(std::move(arg));
    }
    LocalFree(wide);
    return args;
}

}  // namespace
#endif

int main(int argc, char** argv) {
    std::ios::sync_with_stdio(false);
#ifdef _WIN32
    (void)argc;
    (void)argv;
    // CSV passes through standard input and output byte for byte (no \n to \r\n changes),
    // and the console shows the UTF-8 we print.
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    SetConsoleOutputCP(CP_UTF8);
    const std::vector<std::string> args = utf8_arguments();
#else
    const std::vector<std::string> args(argv + 1, argv + argc);
#endif
    return csvsift::run_cli(args, std::cin, std::cout, std::cerr);
}
