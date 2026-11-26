// Custom: no counterpart in the original client. Starts the client again once it has closed, e.g. for a realm whose
// realm-tagged patch archives differ from the ones open (see PatchFilesNeedRestart).

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <string>
#include "WoW/Source/Client.h"

#pragma comment(lib, "shell32.lib")

static bool s_restartOnExit;

void ClientRestartOnExit() {
    s_restartOnExit = true;
}

// Quotes one argument so CommandLineToArgvW reads it back unchanged (backslashes before a quote are doubled)
static void AppendQuoted(std::wstring& commandLine, const wchar_t* arg) {
    commandLine += L'"';

    for (const wchar_t* c = arg;; c++) {
        size_t backslashes = 0;

        while (*c == L'\\') {
            backslashes++;
            c++;
        }

        if (!*c) {
            commandLine.append(backslashes * 2, L'\\');
            break;
        }

        if (*c == L'"') {
            commandLine.append(backslashes * 2 + 1, L'\\');
        } else {
            commandLine.append(backslashes, L'\\');
        }

        commandLine += *c;
    }

    commandLine += L'"';
}

void ClientRestartIfRequested() {
    if (!s_restartOnExit) {
        return;
    }

    int32_t argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    if (!argv) {
        return;
    }

    wchar_t exePath[MAX_PATH];

    if (!GetModuleFileNameW(nullptr, exePath, MAX_PATH)) {
        LocalFree(argv);
        return;
    }

    std::wstring commandLine;
    AppendQuoted(commandLine, exePath);

    for (int32_t i = 1; i < argc; i++) {
        // -realmname would win over the realm just saved in Config.wtf
        if (!_wcsicmp(argv[i], L"-realmname")) {
            i++;
            continue;
        }

        commandLine += L' ';
        AppendQuoted(commandLine, argv[i]);
    }

    LocalFree(argv);

    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};

    if (CreateProcessW(exePath, &commandLine[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
}
