// llama.cpp expects UTF-8 filenames, including when the Windows user profile
// or the copied model name cannot be represented in the system code page.
#include "common.h"
#include <shellapi.h>
#include <vector>

int llama_server(int argc, char** argv);

int main() {
    int count = 0;
    auto wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!wide) return 2;
    std::vector<std::string> args;
    for (int i = 0; i < count; ++i) {
        int size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
        std::string value(size, '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, value.data(), size, nullptr, nullptr);
        args.push_back(std::move(value));
    }
    LocalFree(wide);
    std::vector<char*> pointers;
    for (auto& arg : args) pointers.push_back(arg.data());
    pointers.push_back(nullptr);
    return llama_server(count, pointers.data());
}
