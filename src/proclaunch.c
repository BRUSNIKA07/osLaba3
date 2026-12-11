#include "proclaunch.h"

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32

#include <windows.h>
#include <ctype.h>

static char *build_command_line(const char *const argv[])
{
    size_t capacity = 1;

    for (int i = 0; argv[i] != NULL; i++) {
        capacity += 2 * strlen(argv[i]) + 4;
    }

    char *cmd = malloc(capacity);
    if (!cmd) return NULL;

    char *p = cmd;

    for (int i = 0; argv[i] != NULL; i++) {
        if (i > 0) *p++ = ' ';

        const char *s = argv[i];

        *p++ = '"';

        while (*s) {
            size_t slashes = 0;

            while (*s == '\\') {
                slashes++;
                s++;
            }

            if (*s == '"') {
                for (size_t j = 0; j < slashes * 2 + 1; j++)
                    *p++ = '\\';

                *p++ = *s++;
            }
            else if (*s == '\0') {
                for (size_t j = 0; j < slashes * 2; j++)
                    *p++ = '\\';
            }
            else {
                for (size_t j = 0; j < slashes; j++)
                    *p++ = '\\';

                *p++ = *s++;
            }
        }

        *p++ = '"';
    }

    *p = '\0';

    return cmd;
}

int pl_start(const char *const argv[], pl_process *proc)
{
    if (!argv || !argv[0] || !proc)
        return -1;

    char *cmd = build_command_line(argv);
    if (!cmd) return -1;

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;

    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));

    si.cb = sizeof(si);

    BOOL result = CreateProcessA(
        NULL,
        cmd,
        NULL,
        NULL,
        FALSE,
        0,
        NULL,
        NULL,
        &si,
        &pi
    );

    free(cmd);

    if (!result)
        return -1;

    CloseHandle(pi.hThread);

    proc->handle = (intptr_t)pi.hProcess;
    proc->pid = (long)pi.dwProcessId;

    return 0;
}

static int finish_process(
    pl_process *proc,
    int *exit_code,
    DWORD timeout
)
{
    if (!proc || !exit_code || proc->handle == -1)
        return -1;

    HANDLE h = (HANDLE)proc->handle;

    DWORD result = WaitForSingleObject(h, timeout);

    if (result == WAIT_TIMEOUT)
        return 0;

    if (result != WAIT_OBJECT_0)
        return -1;

    DWORD code;

    if (!GetExitCodeProcess(h, &code)) {
        CloseHandle(h);
        proc->handle = -1;
        return -1;
    }

    *exit_code = (int)code;

    CloseHandle(h);
    proc->handle = -1;

    return 1;
}

int pl_wait(pl_process *proc, int *exit_code)
{
    int result = finish_process(
        proc, exit_code, INFINITE
    );

    return result == 1 ? 0 : -1;
}

int pl_poll(pl_process *proc, int *exit_code)
{
    return finish_process(proc, exit_code, 0);
}

#else

#include <spawn.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <errno.h>

extern char **environ;

static int decode_status(int status)
{
    if (WIFEXITED(status))
        return WEXITSTATUS(status);

    if (WIFSIGNALED(status))
        return 128 + WTERMSIG(status);

    return -1;
}

int pl_start(const char *const argv[], pl_process *proc)
{
    if (!argv || !argv[0] || !proc)
        return -1;

    pid_t pid;

    int result = posix_spawnp(
        &pid,
        argv[0],
        NULL,
        NULL,
        (char *const *)argv,
        environ
    );

    if (result != 0)
        return -1;

    proc->pid = (long)pid;
    proc->handle = -1;

    return 0;
}

static int finish_process(
    pl_process *proc,
    int *exit_code,
    int options
)
{
    if (!proc || !exit_code || proc->pid <= 0)
        return -1;

    int status;
    pid_t result;

    do {
        result = waitpid(
            (pid_t)proc->pid,
            &status,
            options
        );
    } while (result == -1 && errno == EINTR);

    if (result == 0)
        return 0;

    if (result == -1)
        return -1;

    *exit_code = decode_status(status);
    proc->pid = -1;

    return *exit_code >= 0 ? 1 : -1;
}

int pl_wait(pl_process *proc, int *exit_code)
{
    int result = finish_process(proc, exit_code, 0);

    return result == 1 ? 0 : -1;
}

int pl_poll(pl_process *proc, int *exit_code)
{
    return finish_process(proc, exit_code, WNOHANG);
}

#endif