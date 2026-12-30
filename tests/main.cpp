// Aufruf: Tests.exe [Namensteil ...]; ohne Argument laufen alle Tests.
#include <windows.h>
#include <objbase.h>

#include <chrono>

#include "../src/core/io.h"
#include "test.h"

std::string g_fixtures;
std::wstring g_dll;

std::vector<TestCase>& testCases() {
    static std::vector<TestCase> t;
    return t;
}

int wmain(int argc, wchar_t** wargv) {
    std::vector<std::string> argv;
    for (int i = 0; i < argc; ++i) {
        char buf[512] = {};
        WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, buf, sizeof buf - 1, nullptr, nullptr);
        argv.emplace_back(buf);
    }
    SetConsoleOutputCP(CP_UTF8);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    wchar_t exe[4096];
    GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe));
    std::wstring dir = exe;
    dir.resize(dir.find_last_of(L'\\'));
    g_dll = dir + L"\\ExplorerThumbnails3D.dll";
    g_fixtures = E3DT_FIXTURES;
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;

    int passed = 0, failed = 0;
    for (const TestCase& t : testCases()) {
        bool selected = argc < 2;
        for (int i = 1; i < argc; ++i) selected = selected || std::string(t.name).find(argv[static_cast<size_t>(i)]) != std::string::npos;
        if (!selected) continue;
        const auto start = std::chrono::steady_clock::now();
        std::string error;
        try {
            t.run();
        } catch (const TestFailure& f) {
            error = f.message;
        } catch (const e3dt::ModelError& e) {
            error = std::string("unerwarteter ModelError ") + e3dt::toString(e.code()) + ": " + e.what();
        } catch (const std::exception& e) {
            error = std::string("unerwartete Ausnahme: ") + e.what();
        }
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        std::printf("%s  %s (%lld ms)\n", error.empty() ? "[ OK ]" : "[FEHL]", t.name, static_cast<long long>(ms));
        if (!error.empty()) std::printf("        %s\n", error.c_str());
        std::fflush(stdout);
        ++(error.empty() ? passed : failed);
    }
    std::printf("\n%d bestanden, %d fehlgeschlagen\n", passed, failed);
    CoUninitialize();
    return failed == 0 && passed > 0 ? 0 : 1;
}
