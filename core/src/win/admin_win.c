// SPDX-License-Identifier: GPL-3.0-only
// Canal vers le processus administrateur sous Windows (F5.1, ADR-030) :
// kondo-helper.exe est lancé une fois par lot via le contrôle de compte, et
// dialogue avec Kondo par un tube nommé réservé à cette session.
#ifndef UNICODE
#define UNICODE
#endif
#define _CRT_RAND_S
#include "internal.h"

#include <windows.h>
#include <shellapi.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct kd_admin {
    HANDLE pipe;
    HANDLE process;
    HANDLE event;
    char buf[8192];
    size_t len;
};

/* E/S avec recouvrement sur le tube (ouvert en mode asynchrone). */
static bool pipe_io(kd_admin *a, bool write, void *data, DWORD size, DWORD *done)
{
    OVERLAPPED ov = {0};
    ov.hEvent = a->event;
    ResetEvent(a->event);
    BOOL ok = write ? WriteFile(a->pipe, data, size, NULL, &ov) : ReadFile(a->pipe, data, size, NULL, &ov);
    if (!ok && GetLastError() != ERROR_IO_PENDING) {
        return false;
    }
    return GetOverlappedResult(a->pipe, &ov, done, TRUE) && (*done > 0 || size == 0);
}

static kd_status send_line(kd_admin *a, const char *line)
{
    size_t n = strlen(line);
    while (n > 0) {
        DWORD done = 0;
        if (!pipe_io(a, true, (void *)line, (DWORD)n, &done)) {
            return kd_fail(KD_ERR_IO, "le processus administrateur ne répond plus");
        }
        line += done;
        n -= done;
    }
    return KD_OK;
}

/* Lit une ligne (sans le saut de ligne) ; à libérer. */
static kd_status read_line(kd_admin *a, char **out)
{
    for (;;) {
        char *nl = memchr(a->buf, '\n', a->len);
        if (nl != NULL) {
            size_t n = (size_t)(nl - a->buf);
            char *line = malloc(n + 1);
            if (line == NULL) {
                return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
            }
            memcpy(line, a->buf, n);
            line[n] = '\0';
            memmove(a->buf, nl + 1, a->len - n - 1);
            a->len -= n + 1;
            *out = line;
            return KD_OK;
        }
        if (a->len == sizeof a->buf) {
            return kd_fail(KD_ERR_IO, "réponse trop longue du processus administrateur");
        }
        DWORD got = 0;
        if (!pipe_io(a, false, a->buf + a->len, (DWORD)(sizeof a->buf - a->len), &got)) {
            return kd_fail(KD_ERR_IO, "le processus administrateur s'est arrêté");
        }
        a->len += got;
    }
}

kd_status kd_admin_open(kd_admin **out)
{
    if (out == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    *out = NULL;
    kd_admin *a = calloc(1, sizeof *a);
    if (a == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }

    /* kondo-helper.exe est à côté de kondo.exe. */
    wchar_t helper[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(NULL, helper, (DWORD)(sizeof helper / sizeof helper[0]));
    wchar_t *slash = n ? wcsrchr(helper, L'\\') : NULL;
    if (slash == NULL) {
        free(a);
        return kd_fail(KD_ERR_IO, "dossier de Kondo introuvable");
    }
    wcscpy(slash + 1, L"kondo-helper.exe");

    /* Tube au nom imprévisible, une seule instance, pas de clients distants. */
    unsigned int r1 = 0, r2 = 0;
    rand_s(&r1);
    rand_s(&r2);
    wchar_t name[128];
    swprintf(name, sizeof name / sizeof name[0], L"\\\\.\\pipe\\kondo-%lu-%08x%08x", GetCurrentProcessId(), r1, r2);
    a->pipe = CreateNamedPipeW(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE | FILE_FLAG_OVERLAPPED,
                               PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 65536,
                               65536, 0, NULL);
    a->event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (a->pipe == INVALID_HANDLE_VALUE || a->event == NULL) {
        kd_admin_close(a);
        return kd_fail(KD_ERR_IO, "création du canal administrateur impossible");
    }

    /* Une seule demande de droits pour tout le lot (F5.1). */
    wchar_t params[200];
    swprintf(params, sizeof params / sizeof params[0], L"--pipe %ls", name);
    SHELLEXECUTEINFOW sei = {0};
    sei.cbSize = sizeof sei;
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    sei.lpVerb = L"runas";
    sei.lpFile = helper;
    sei.lpParameters = params;
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei)) {
        DWORD err = GetLastError();
        kd_admin_close(a);
        return err == ERROR_CANCELLED ? kd_fail(KD_ERR_CANCELLED, "droits administrateur refusés")
                                      : kd_fail(KD_ERR_IO, "lancement du processus administrateur impossible (%lu)", err);
    }
    a->process = sei.hProcess;

    /* Attente de la connexion, ou de l'arrêt prématuré du processus. */
    OVERLAPPED ov = {0};
    ov.hEvent = a->event;
    BOOL connected = ConnectNamedPipe(a->pipe, &ov);
    if (!connected && GetLastError() == ERROR_IO_PENDING) {
        HANDLE waits[2] = {a->event, a->process};
        DWORD w = WaitForMultipleObjects(2, waits, FALSE, 60000);
        DWORD dummy;
        connected = w == WAIT_OBJECT_0 && GetOverlappedResult(a->pipe, &ov, &dummy, FALSE);
    } else if (!connected && GetLastError() == ERROR_PIPE_CONNECTED) {
        connected = TRUE;
    }
    /* Le client doit être exactement le processus que l'on vient de lancer. */
    ULONG client = 0;
    if (!connected || !GetNamedPipeClientProcessId(a->pipe, &client) || client != GetProcessId(a->process)) {
        kd_admin_close(a);
        return kd_fail(KD_ERR_REFUSED, "le processus administrateur n'a pas pu être vérifié");
    }
    *out = a;
    return KD_OK;
}

kd_status kd_admin_execute(kd_admin *admin, const kd_op *op, kd_report_fn report, void *user, int64_t *freed)
{
    if (admin == NULL || op == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    kd_plan one = {(kd_op *)op, 1};
    char *line = kd_plan_serialize(&one);
    if (line == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    kd_status st = send_line(admin, line);
    free(line);
    if (freed != NULL) {
        *freed = 0;
    }
    while (st == KD_OK) {
        char *reply = NULL;
        st = read_line(admin, &reply);
        if (st != KD_OK) {
            break;
        }
        if (strncmp(reply, "PROGRESS\t", 9) == 0) {
            long long bytes = strtoll(reply + 9, NULL, 10);
            const char *action = strchr(reply + 9, '\t');
            if (report != NULL) {
                report(op, action ? action + 1 : "progress", NULL, bytes, user);
            }
            free(reply);
            continue;
        }
        if (strncmp(reply, "OK\t", 3) == 0) {
            if (freed != NULL) {
                *freed = strtoll(reply + 3, NULL, 10);
            }
            free(reply);
            return KD_OK;
        }
        if (strncmp(reply, "ERR\t", 4) == 0) {
            char *end = NULL;
            long code = strtol(reply + 4, &end, 10);
            const char *msg = (end && *end == '\t') ? end + 1 : "erreur du processus administrateur";
            st = kd_fail(code > 0 ? (kd_status)code : KD_ERR_IO, "%s", msg);
            free(reply);
            return st;
        }
        free(reply);
        st = kd_fail(KD_ERR_IO, "réponse inattendue du processus administrateur");
    }
    return st;
}

kd_status kd_admin_end_action(kd_admin *admin, kd_end_action action)
{
    (void)admin;
    return kd_end_action_run(action); /* sans droits administrateur sous Windows */
}

void kd_admin_close(kd_admin *admin)
{
    if (admin == NULL) {
        return;
    }
    if (admin->pipe != INVALID_HANDLE_VALUE && admin->pipe != NULL && admin->process != NULL) {
        send_line(admin, "QUIT\n");
        WaitForSingleObject(admin->process, 10000);
    }
    if (admin->pipe != INVALID_HANDLE_VALUE && admin->pipe != NULL) {
        CloseHandle(admin->pipe);
    }
    if (admin->process != NULL) {
        CloseHandle(admin->process);
    }
    if (admin->event != NULL) {
        CloseHandle(admin->event);
    }
    free(admin);
}

/* Le service SMAppService n'existe que sur macOS. */
kd_service_status kd_admin_service_status(void)
{
    return KD_SERVICE_ENABLED;
}

kd_status kd_admin_service_register(void)
{
    return KD_OK;
}

kd_status kd_admin_service_unregister(void)
{
    return KD_OK;
}

void kd_admin_open_approval_settings(void)
{
}
