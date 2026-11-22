// llama.cpp expects UTF-8 filenames, including when the Windows user profile
// or the copied model name cannot be represented in the system code page.
#include "common.h"
#include <shellapi.h>
#include <cstdio>
#include <vector>

#ifndef CRONQ_VULKAN_SERVER
int llama_server(int argc, char** argv);
#endif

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
#ifdef CRONQ_VULKAN_SERVER
    // Export from the pinned x64 llama.cpp distribution.
    const auto library = LoadLibraryExW(L"llama-server-impl.dll", nullptr,
        LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    using ServerMain = int (*)(int, char**);
    const auto llama_server = library ? reinterpret_cast<ServerMain>(
        GetProcAddress(library, "?llama_server@@YAHHPEAPEAD@Z")) : nullptr;
    if (!llama_server) {
        std::fputs("Could not load the bundled Vulkan server library.\n", stderr);
        return 2;
    }
#endif
    return llama_server(count, pointers.data());
}
