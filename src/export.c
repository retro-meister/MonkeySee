#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#endif

#include "export.h"
#include "video.h"

static int log_path(const Export *e, char *out)
{
    return snprintf(out, LIBRARY_PATH_SIZE, "%s/export.log", e->work) < LIBRARY_PATH_SIZE;
}

#ifdef _WIN32
static int append_argument(char *line, size_t size, const char *arg)
{
    size_t n = strlen(line);
    if (strchr(arg, '"')) return 0;
    size_t slashes = 0;
    for (const char *c = arg; *c; c++) slashes = *c == '\\' ? slashes + 1 : 0;
    if (snprintf(line + n, size - n, "%s\"%s%.*s\"", n ? " " : "", arg, (int)slashes, arg + strlen(arg) - slashes) >=
        (int)(size - n))
        return 0;
    return 1;
}

static const char *spawn(Export *e, char *const argv[], const char *log)
{
    static char line[6 * LIBRARY_PATH_SIZE];
    line[0] = '\0';
    for (int i = 0; argv[i]; i++)
        if (!append_argument(line, sizeof line, argv[i])) return "too many files or a path that can't be passed on";
    SECURITY_ATTRIBUTES inherit = {sizeof inherit, NULL, TRUE};
    HANDLE out = CreateFileA(log, GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (out == INVALID_HANDLE_VALUE) return "cannot create the export log";
    STARTUPINFOA startup = {.cb = sizeof startup, .dwFlags = STARTF_USESTDHANDLES, .hStdOutput = out, .hStdError = out};
    PROCESS_INFORMATION process;
    HANDLE job = CreateJobObjectA(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits)) {
        if (job) CloseHandle(job);
        CloseHandle(out);
        return "cannot start the video export";
    }
    BOOL ok = CreateProcessA(NULL, line, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, NULL, &startup,
                             &process);
    CloseHandle(out);
    if (ok && !AssignProcessToJobObject(job, process.hProcess)) {
        TerminateProcess(process.hProcess, 1);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        ok = FALSE;
    }
    if (!ok) {
        CloseHandle(job);
        return "cannot start the video export";
    }
    ResumeThread(process.hThread);
    CloseHandle(process.hThread);
    e->process = process.hProcess;
    e->job = job;
    return NULL;
}

static void stop(Export *e)
{
    TerminateJobObject(e->job, 1);
    WaitForSingleObject(e->process, INFINITE);
}

static void release(Export *e)
{
    CloseHandle(e->process);
    CloseHandle(e->job);
}

static int wait_done(Export *e, int *code)
{
    if (WaitForSingleObject(e->process, 0) != WAIT_OBJECT_0) return 0;
    DWORD status = 1;
    GetExitCodeProcess(e->process, &status);
    release(e);
    *code = (int)status;
    return 1;
}
#else
static const char *spawn(Export *e, char *const argv[], const char *log)
{
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, 1, log, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    posix_spawn_file_actions_adddup2(&actions, 1, 2);
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attributes, 0);
    pid_t pid;
    int failed = posix_spawn(&pid, argv[0], &actions, &attributes, argv, environ);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    if (failed) return "cannot start the video export";
    e->pid = pid;
    return NULL;
}

static int wait_done(Export *e, int *code)
{
    int status;
    if (waitpid((pid_t)e->pid, &status, WNOHANG) != (pid_t)e->pid) return 0;
    *code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    return 1;
}

static void stop(Export *e)
{
    int status;
    kill(-(pid_t)e->pid, SIGTERM);
    waitpid((pid_t)e->pid, &status, 0);
}
#endif

const char *export_start(Export *e, const char *const *args, int count, const char *out_path)
{
    if (e->running) return "a video is already recording";
    if (count + 3 > EXPORT_MAX_ARGS) return "too many files to export at once";
    char exe[LIBRARY_PATH_SIZE], log[LIBRARY_PATH_SIZE];
    const char *err = video_exe_path(exe);
    if (err) return err;
    if (strlen(out_path) >= sizeof e->out) return "path is too long";
    if (!video_temp_dir(e->work)) return "cannot create a temporary work directory";
    if (!log_path(e, log)) return "path is too long";
    strcpy(e->out, out_path);
    char *argv[EXPORT_MAX_ARGS];
    int n = 0;
    argv[n++] = exe;
    for (int i = 0; i < count; i++) argv[n++] = (char *)args[i];
    argv[n++] = e->out;
    argv[n] = NULL;
    err = spawn(e, argv, log);
    if (err) {
        video_remove_dir(e->work);
        return err;
    }
    e->progress[0] = '\0';
    e->running = 1;
    return NULL;
}

const char *export_progress(Export *e)
{
    char log[LIBRARY_PATH_SIZE], line[512];
    if (!e->running || !log_path(e, log)) return e->progress;
    FILE *f = fopen(log, "r");
    if (!f) return e->progress;
    int done, total;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "[%d/%d]", &done, &total) == 2) snprintf(e->progress, sizeof e->progress, "%d/%d", done, total);
    fclose(f);
    return e->progress;
}

static void read_result(Export *e, int code)
{
    char log[LIBRARY_PATH_SIZE], line[512 + LIBRARY_PATH_SIZE];
    int saved = code == 0 || code == 3;
    snprintf(e->message, sizeof e->message, "VIDEO EXPORT FAILED");
    FILE *f = log_path(e, log) ? fopen(log, "r") : NULL;
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (strncmp(line, "monkeysee: ", 11) == 0) snprintf(e->message, sizeof e->message, "%s", line + 11);
        if (strncmp(line, "video: ", 7) == 0 && strcmp(line + 7, e->out) == 0) saved = 1;
    }
    if (f) fclose(f);
    if (saved)
        snprintf(e->message, sizeof e->message, "%s: %s", code == 0 || code == 3 ? "VIDEO SAVED" : "VIDEO SAVED WITH ERRORS",
                 e->out);
}

int export_finished(Export *e)
{
    int code;
    if (!e->running || !wait_done(e, &code)) return 0;
    e->running = 0;
    read_result(e, code);
    video_remove_dir(e->work);
    return 1;
}

void export_cancel(Export *e)
{
    if (!e->running) return;
    stop(e);
    int code;
    wait_done(e, &code);
    e->running = 0;
    video_remove_dir(e->work);
}
