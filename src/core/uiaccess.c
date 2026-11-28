// UIAccess for the overlay without a signing certificate or extra files.
//
// Windows 8+ sorts top-level windows into Z-bands. Task Manager's "always on
// top" window uses ZBID_SYSTEM_TOOLS; an elevated process that carries
// TokenUIAccess at creation gets ZBID_UIACCESS, which is above it. The flag
// cannot be added to a running process, so a duplicate of our own elevated
// token is stamped with TokenUIAccess while the thread temporarily impersonates
// winlogon (SeTcbPrivilege), then used to launch a second instance of this exe.

#include <windows.h>
#include <tlhelp32.h>
#include <stdlib.h>

// Returns 0 when the process carries TokenUIAccess, 1 when no UIAccess is
// needed or requested, and a Win32 error code when acquisition failed.
int cw_prepare_uiaccess(void);

static DWORD token_session_id(HANDLE token) {
    DWORD session = 0;
    DWORD length = 0;
    if (!GetTokenInformation(token, TokenSessionId, &session, sizeof(session), &length))
        return 0xFFFFFFFF;
    return session;
}

static BOOL token_has_uiaccess(HANDLE token) {
    BOOL value = FALSE;
    DWORD length = 0;
    return GetTokenInformation(token, TokenUIAccess, &value, sizeof(value), &length)
        ? value : FALSE;
}

static DWORD duplicate_winlogon_token(DWORD session, DWORD access, HANDLE *result) {
    PRIVILEGE_SET privileges;
    ZeroMemory(&privileges, sizeof(privileges));
    privileges.PrivilegeCount = 1;
    privileges.Control = PRIVILEGE_SET_ALL_NECESSARY;
    if (!LookupPrivilegeValueW(NULL, L"SeTcbPrivilege", &privileges.Privilege[0].Luid))
        return GetLastError();

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return GetLastError();

    PROCESSENTRY32W entry;
    ZeroMemory(&entry, sizeof(entry));
    entry.dwSize = sizeof(entry);
    DWORD error = ERROR_NOT_FOUND;
    for (BOOL more = Process32FirstW(snapshot, &entry); more;
         more = Process32NextW(snapshot, &entry)) {
        if (_wcsicmp(entry.szExeFile, L"winlogon.exe") != 0)
            continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                     entry.th32ProcessID);
        if (!process)
            continue;
        HANDLE token = NULL;
        if (OpenProcessToken(process, TOKEN_QUERY | TOKEN_DUPLICATE, &token)) {
            BOOL has_tcb = FALSE;
            if (PrivilegeCheck(token, &privileges, &has_tcb) && has_tcb &&
                token_session_id(token) == session) {
                if (DuplicateTokenEx(token, access, NULL, SecurityImpersonation,
                                     TokenImpersonation, result))
                    error = ERROR_SUCCESS;
                else
                    error = GetLastError();
            }
            CloseHandle(token);
        }
        CloseHandle(process);
        break;
    }
    CloseHandle(snapshot);
    return error;
}

static DWORD make_uiaccess_token(HANDLE *result) {
    HANDLE own = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &own))
        return GetLastError();

    HANDLE system = NULL;
    DWORD error = duplicate_winlogon_token(token_session_id(own), TOKEN_IMPERSONATE,
                                           &system);
    if (error != ERROR_SUCCESS) {
        CloseHandle(own);
        return error;
    }
    if (!SetThreadToken(NULL, system)) {
        error = GetLastError();
        CloseHandle(system);
        CloseHandle(own);
        return error;
    }

    error = ERROR_SUCCESS;
    if (!DuplicateTokenEx(own, TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY |
                          TOKEN_ADJUST_DEFAULT, NULL, SecurityAnonymous,
                          TokenPrimary, result)) {
        error = GetLastError();
    } else {
        BOOL value = TRUE;
        if (!SetTokenInformation(*result, TokenUIAccess, &value, sizeof(value))) {
            error = GetLastError();
            CloseHandle(*result);
            *result = NULL;
        }
    }

    RevertToSelf();
    CloseHandle(system);
    CloseHandle(own);
    return error;
}

int cw_prepare_uiaccess(void) {
    // msvcrt.dll's getenv() needs CRT startup, which this binary does not run.
    char opt_out[8];
    if (GetEnvironmentVariableA("COMPLEXWEEPER_NO_UIACCESS", opt_out, sizeof(opt_out)) > 0 &&
        opt_out[0] == '1')
        return 1;

    DWORD version = GetVersion();
    int major = LOBYTE(LOWORD(version));
    int minor = HIBYTE(LOWORD(version));
    // Windows 7 has no Z-bands: WS_EX_TOPMOST already wins.
    if (major < 6 || (major == 6 && minor < 2))
        return 1;

    HANDLE token = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return (int)GetLastError();
    BOOL already = token_has_uiaccess(token);
    CloseHandle(token);
    if (already)
        return 0;

    token = NULL;
    DWORD error = make_uiaccess_token(&token);
    if (error != ERROR_SUCCESS)
        return (int)error;

    const WCHAR *command = GetCommandLineW();
    DWORD length = command ? (DWORD)wcslen(command) : 0;
    WCHAR *mutable_command = (WCHAR *)LocalAlloc(LPTR, (length + 1) * sizeof(WCHAR));
    if (mutable_command)
        memcpy(mutable_command, command, (length + 1) * sizeof(WCHAR));

    STARTUPINFOW startup;
    PROCESS_INFORMATION process;
    ZeroMemory(&startup, sizeof(startup));
    ZeroMemory(&process, sizeof(process));
    startup.cb = sizeof(startup);
    GetStartupInfoW(&startup);

    BOOL launched = CreateProcessAsUserW(token, NULL, mutable_command, NULL, NULL,
                                         FALSE, 0, NULL, NULL, &startup, &process);
    error = launched ? ERROR_SUCCESS : GetLastError();
    if (launched) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        ExitProcess(0);
    }
    if (mutable_command)
        LocalFree(mutable_command);
    CloseHandle(token);
    return (int)error;
}
