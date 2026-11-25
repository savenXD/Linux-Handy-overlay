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
    CHECK(IsCronqRunValue(L"Eclipse Java", L"anything"));
    CHECK(IsCronqRunValue(L"X", L"\"C:\\Users\\a\\AppData\\Local\\Programs\\Eclipse Java\\eclipse-java.exe\" --supervise"));
    CHECK(IsCronqRunValue(L"X", L"eclipse-java-cli.exe show"));
    CHECK(!IsCronqRunValue(L"OneDrive", L"\"C:\\Program Files\\OneDrive\\OneDrive.exe\" /background"));
    CHECK(!IsCronqRunValue(L"Other", L"C:\\tools\\myeclipse-javahelper.exe"));  // not our executable
    CHECK(!IsCronqRunValue(L"Other", L"C:\\eclipse-java-notes\\notes.exe"));

    CHECK(IsCronqShortcut(L"Eclipse Java.lnk"));
    CHECK(IsCronqShortcut(L"eclipse-java (2).LNK"));
    CHECK(!IsCronqShortcut(L"Eclipse Java notes.txt"));
    CHECK(!IsCronqShortcut(L"Chrome.lnk"));

    std::wstring out;
    CHECK(RemovePathEntry(L"C:\\a;C:\\Users\\u\\eclipse-java\\;%USERPROFILE%\\bin", L"c:\\users\\u\\eclipse-java", &out));
    CHECK(out == L"C:\\a;%USERPROFILE%\\bin");
    CHECK(!RemovePathEntry(L"C:\\a;C:\\b", L"C:\\Users\\u\\Eclipse Java", &out));
    CHECK(out == L"C:\\a;C:\\b");
    CHECK(RemovePathEntry(L"C:\\Eclipse Java", L"C:\\Eclipse Java", &out) && out.empty());
    CHECK(!RemovePathEntry(L"C:\\Eclipse Java2;C:\\Cron", L"C:\\Eclipse Java", &out));  // no partial matches
    CHECK(!RemovePathEntry(L"C:\\a", L"", &out));

    CHECK(RemoveWholeInstallDir(L"C:\\Users\\u\\AppData\\Local\\Programs\\eclipse-java\\",
                                L"c:\\users\\u\\appdata\\local\\programs\\eclipse-java"));
    CHECK(!RemoveWholeInstallDir(L"C:\\Users\\u\\Downloads", L"C:\\Users\\u\\AppData\\Local\\Programs\\Eclipse Java"));
    CHECK(!RemoveWholeInstallDir(L"C:\\x", L""));

    CHECK(IsOwnFile(L"CRONQW.EXE"));
    CHECK(IsOwnFile(L"unins000.exe"));
    CHECK(IsOwnFile(L"ui"));
    CHECK(!IsOwnFile(L"report.docx"));
    CHECK(!IsOwnFile(L"eclipse-java-notes.txt"));
    std::puts("purge_logic_test: all checks passed");
}
