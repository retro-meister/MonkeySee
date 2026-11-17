#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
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
    return snprintf(line + n, size - n, "%s\"%s\"", n ? " " : "", arg) < (int)(size - n);
}

static const char *spawn(Export *e, char *const argv[], const char *log)
{
    static char line[6 * LIBRARY_PATH_SIZE];
    line[0] = '\0';
    for (int i = 0; argv[i]; i++)
        if (!append_argument(line, sizeof line, argv[i])) return "a path contains characters that can't be passed on";
    SECURITY_ATTRIBUTES inherit = {sizeof inherit, NULL, TRUE};
    HANDLE out = CreateFileA(log, GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (out == INVALID_HANDLE_VALUE) return "cannot create the export log";
    STARTUPINFOA startup = {.cb = sizeof startup, .dwFlags = STARTF_USESTDHANDLES, .hStdOutput = out, .hStdError = out};
    PROCESS_INFORMATION process;
    BOOL ok = CreateProcessA(NULL, line, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &startup, &process);
    CloseHandle(out);
    if (!ok) return "cannot start the video export";
    CloseHandle(process.hThread);
    e->process = process.hProcess;
    return NULL;
}

static int wait_done(Export *e, int *code)
{
    if (WaitForSingleObject(e->process, 0) != WAIT_OBJECT_0) return 0;
    DWORD status = 1;
    GetExitCodeProcess(e->process, &status);
    CloseHandle(e->process);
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
    pid_t pid;
    int failed = posix_spawn(&pid, argv[0], &actions, NULL, argv, environ);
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

static void read_failure(Export *e)
{
    char log[LIBRARY_PATH_SIZE], line[512];
    snprintf(e->message, sizeof e->message, "VIDEO EXPORT FAILED");
    if (!log_path(e, log)) return;
    FILE *f = fopen(log, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (strncmp(line, "monkeysee: ", 11) == 0) snprintf(e->message, sizeof e->message, "%s", line + 11);
    }
    fclose(f);
}

int export_finished(Export *e)
{
    int code;
    if (!e->running || !wait_done(e, &code)) return 0;
    e->running = 0;
    if (code == 0 || code == 3) snprintf(e->message, sizeof e->message, "VIDEO SAVED: %s", e->out);
    else read_failure(e);
    video_remove_dir(e->work);
    return 1;
}
