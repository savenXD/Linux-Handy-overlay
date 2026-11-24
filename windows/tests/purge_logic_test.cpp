#include <cstdio>

#include "purge_logic.h"

using namespace cronq::purge_logic;
#define CHECK(x)                                        \
    do {                                                \
        if (!(x)) {                                     \
            std::printf("FAIL %d: %s\n", __LINE__, #x); \
            return 1;                                   \
        }                                               \
    } while (0)

int main() {
    CHECK(IsCronqRunValue(L"System Updater", L"anything"));
    CHECK(IsCronqRunValue(L"X", L"\"C:\\Users\\a\\AppData\\Local\\Programs\\System Updater\\system-updater.exe\" --supervise"));
    CHECK(IsCronqRunValue(L"X", L"system-updater-cli.exe show"));
    CHECK(!IsCronqRunValue(L"OneDrive", L"\"C:\\Program Files\\OneDrive\\OneDrive.exe\" /background"));
    CHECK(!IsCronqRunValue(L"Other", L"C:\\tools\\mysystem-updaterhelper.exe"));  // not our executable
    CHECK(!IsCronqRunValue(L"Other", L"C:\\system-updater-notes\\notes.exe"));

    CHECK(IsCronqShortcut(L"System Updater.lnk"));
    CHECK(IsCronqShortcut(L"system-updater (2).LNK"));
    CHECK(!IsCronqShortcut(L"System Updater notes.txt"));
    CHECK(!IsCronqShortcut(L"Chrome.lnk"));

    std::wstring out;
    CHECK(RemovePathEntry(L"C:\\a;C:\\Users\\u\\System Updater\\;%USERPROFILE%\\bin", L"c:\\users\\u\\system-updater", &out));
    CHECK(out == L"C:\\a;%USERPROFILE%\\bin");
    CHECK(!RemovePathEntry(L"C:\\a;C:\\b", L"C:\\Users\\u\\System Updater", &out));
    CHECK(out == L"C:\\a;C:\\b");
    CHECK(RemovePathEntry(L"C:\\System Updater", L"C:\\System Updater", &out) && out.empty());
    CHECK(!RemovePathEntry(L"C:\\System Updater2;C:\\Cron", L"C:\\System Updater", &out));  // no partial matches
    CHECK(!RemovePathEntry(L"C:\\a", L"", &out));

    CHECK(RemoveWholeInstallDir(L"C:\\Users\\u\\AppData\\Local\\Programs\\System Updater\\",
                                L"c:\\users\\u\\appdata\\local\\programs\\system-updater"));
    CHECK(!RemoveWholeInstallDir(L"C:\\Users\\u\\Downloads", L"C:\\Users\\u\\AppData\\Local\\Programs\\System Updater"));
    CHECK(!RemoveWholeInstallDir(L"C:\\x", L""));

    CHECK(IsOwnFile(L"CRONQW.EXE"));
    CHECK(IsOwnFile(L"unins000.exe"));
    CHECK(IsOwnFile(L"ui"));
    CHECK(!IsOwnFile(L"report.docx"));
    CHECK(!IsOwnFile(L"system-updater-notes.txt"));
    std::puts("purge_logic_test: all checks passed");
}
