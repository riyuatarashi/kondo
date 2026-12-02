// SPDX-License-Identifier: GPL-3.0-only
// kondo-helper (Windows) : processus administrateur d'un lot (F5.1, ADR-030).
// Lancé par Kondo via le contrôle de compte, il n'accepte que Kondo comme
// interlocuteur, revérifie chaque opération reçue, l'exécute et se ferme.
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kondo/kondo.h"

static HANDLE pipe = INVALID_HANDLE_VALUE;

static void send_line(const char *line)
{
    size_t n = strlen(line);
    while (n > 0) {
        DWORD done = 0;
        if (!WriteFile(pipe, line, (DWORD)n, &done, NULL) || done == 0) {
            ExitProcess(2);
        }
        line += done;
        n -= done;
    }
}

static void report(const kd_op *op, const char *action, const char *location, int64_t freed, void *user)
{
    (void)op;
    (void)location;
    (void)user;
    char line[128];
    snprintf(line, sizeof line, "PROGRESS\t%lld\t%s\n", (long long)freed, action ? action : "progress");
    send_line(line);
}

/* L'interlocuteur doit être kondo.exe, rangé dans le même dossier que nous. */
static BOOL server_is_kondo(void)
{
    ULONG pid = 0;
    if (!GetNamedPipeServerProcessId(pipe, &pid)) {
        return FALSE;
    }
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (h == NULL) {
        return FALSE;
    }
    wchar_t server[MAX_PATH * 4], expected[MAX_PATH * 4];
    DWORD len = (DWORD)(sizeof server / sizeof server[0]);
    BOOL ok = QueryFullProcessImageNameW(h, 0, server, &len);
    CloseHandle(h);
    DWORD n = GetModuleFileNameW(NULL, expected, (DWORD)(sizeof expected / sizeof expected[0]));
    wchar_t *slash = n ? wcsrchr(expected, L'\\') : NULL;
    if (!ok || slash == NULL) {
        return FALSE;
    }
    wcscpy(slash + 1, L"kondo.exe");
    return _wcsicmp(server, expected) == 0;
}

int main(int argc, char *argv[])
{
    const char *name = NULL;
    for (int i = 1; i + 1 < argc; i++) {
        if (strcmp(argv[i], "--pipe") == 0) {
            name = argv[i + 1];
        }
    }
    if (name == NULL || strncmp(name, "\\\\.\\pipe\\kondo-", 15) != 0) {
        return 1;
    }
    pipe = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (pipe == INVALID_HANDLE_VALUE || !server_is_kondo()) {
        return 1;
    }

    kd_helper *helper = NULL;
    kd_status init = kd_helper_new(&helper);

    char buf[65536];
    size_t len = 0;
    for (;;) {
        char *nl = memchr(buf, '\n', len);
        if (nl == NULL) {
            DWORD got = 0;
            if (len == sizeof buf || !ReadFile(pipe, buf + len, (DWORD)(sizeof buf - len), &got, NULL) || got == 0) {
                break;
            }
            len += got;
            continue;
        }
        *nl = '\0';
        size_t used = (size_t)(nl - buf) + 1;
        if (strcmp(buf, "QUIT") == 0) {
            break;
        }
        char line[66000];
        snprintf(line, sizeof line, "%s\n", buf);
        memmove(buf, buf + used, len - used);
        len -= used;

        char reply[1200];
        if (init != KD_OK) {
            snprintf(reply, sizeof reply, "ERR\t%d\t%s\n", (int)init, kd_last_error());
        } else {
            int64_t freed = 0;
            kd_status st = kd_helper_execute(helper, line, report, NULL, &freed);
            if (st == KD_OK) {
                snprintf(reply, sizeof reply, "OK\t%lld\n", (long long)freed);
            } else {
                snprintf(reply, sizeof reply, "ERR\t%d\t%s\n", (int)st, kd_last_error());
            }
        }
        send_line(reply);
    }
    kd_helper_free(helper);
    CloseHandle(pipe);
    return 0;
}
