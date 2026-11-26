// Custom: no counterpart in the original client. The login screen's saved password, encrypted with DPAPI for the
// current Windows user, so another user or machine can't read it. It is kept in WTF\SavedPassword.wtf, not a CVar:
// the encrypted blob is longer than the 256 characters a Config.wtf line holds.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#include <cstring>
#include "WoW/Source/Client.h"

#pragma comment(lib, "crypt32.lib")

static const char s_savedPasswordFile[] = "WTF\\SavedPassword.wtf";

void ClientGetSavedPassword(char* password, uint32_t size) {
    password[0] = '\0';

    HANDLE file = CreateFileA(s_savedPasswordFile, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    if (file == INVALID_HANDLE_VALUE) {
        return;
    }

    BYTE bytes[4096];
    DWORD length = 0;
    BOOL read = ReadFile(file, bytes, sizeof(bytes), &length, nullptr);
    CloseHandle(file);

    if (!read || !length) {
        return;
    }

    DATA_BLOB in = { length, bytes };
    DATA_BLOB out = {};

    if (CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        uint32_t copy = out.cbData < size - 1 ? out.cbData : size - 1;
        memcpy(password, out.pbData, copy);
        password[copy] = '\0';
        SecureZeroMemory(out.pbData, out.cbData);
        LocalFree(out.pbData);
    }
}

void ClientSetSavedPassword(const char* password) {
    if (!password || !*password) {
        DeleteFileA(s_savedPasswordFile);
        return;
    }

    DATA_BLOB in = { static_cast<DWORD>(strlen(password)), reinterpret_cast<BYTE*>(const_cast<char*>(password)) };
    DATA_BLOB out = {};

    if (!CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        DeleteFileA(s_savedPasswordFile);
        return;
    }

    HANDLE file = CreateFileA(s_savedPasswordFile, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    if (file != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(file, out.pbData, out.cbData, &written, nullptr);
        CloseHandle(file);
    }

    LocalFree(out.pbData);
}
