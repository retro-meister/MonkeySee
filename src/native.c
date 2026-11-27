#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(_WIN32) && !defined(__APPLE__) && !defined(__EMSCRIPTEN__)
#include <sys/wait.h>
#endif

#include "native.h"
#include "sokol_app.h"

#ifndef __EMSCRIPTEN__
static char chosen[NATIVE_MAX_FILES][LIBRARY_PATH_SIZE];
#endif

#if defined(__APPLE__)
#import <AppKit/AppKit.h>

void native_maximize(void)
{
    NSWindow *window = (__bridge NSWindow *)sapp_macos_get_window();
    NSScreen *screen = window.screen ? window.screen : [NSScreen mainScreen];
    if (window && screen) [window setFrame:screen.visibleFrame display:YES];
}

int native_open(int kind, NativeOpened done, void *data)
{
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = YES;
    panel.allowsMultipleSelection = YES;
    panel.message = kind == NATIVE_DISCS ? @"Choose Super Monkey Ball disc images (.iso, .gcm) or a folder of them"
                                         : @"Choose memory cards (.raw, .gci) or a folder of them";
    [panel beginWithCompletionHandler:^(NSModalResponse result) {
        int count = 0;
        if (result == NSModalResponseOK) {
            for (NSURL *url in panel.URLs) {
                if (count == NATIVE_MAX_FILES) break;
                const char *path = url.fileSystemRepresentation;
                if (path && strlen(path) < LIBRARY_PATH_SIZE) strcpy(chosen[count++], path);
            }
        }
        done(data, chosen, count);
    }];
    return 0;
}

int native_save(const char *name, NativeSaved done, void *data)
{
    NSSavePanel *panel = [NSSavePanel savePanel];
    panel.nameFieldStringValue = [NSString stringWithUTF8String:name];
    [panel beginWithCompletionHandler:^(NSModalResponse result) {
        const char *path = result == NSModalResponseOK ? panel.URL.fileSystemRepresentation : NULL;
        done(data, path && strlen(path) < LIBRARY_PATH_SIZE ? path : NULL);
    }];
    return 0;
}

#elif defined(_WIN32)
#include <windows.h>
#include <commdlg.h>

#define NATIVE_BUFFER 65536

void native_maximize(void)
{
    ShowWindow((HWND)sapp_win32_get_hwnd(), SW_MAXIMIZE);
}

int native_open(int kind, NativeOpened done, void *data)
{
    char *buffer = calloc(NATIVE_BUFFER, 1);
    if (!buffer) return 0;
    OPENFILENAMEA dialog = {
        .lStructSize = sizeof dialog,
        .hwndOwner = (HWND)sapp_win32_get_hwnd(),
        .lpstrFilter = kind == NATIVE_DISCS ? "Disc images (.iso, .gcm)\0*.iso;*.gcm\0All files\0*.*\0"
                                            : "Memory cards (.raw, .gci)\0*.raw;*.gci\0All files\0*.*\0",
        .lpstrFile = buffer,
        .nMaxFile = NATIVE_BUFFER,
        .Flags = OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR,
    };
    int count = 0;
    if (GetOpenFileNameA(&dialog)) {
        const char *dir = buffer, *name = buffer + strlen(buffer) + 1;
        if (!*name && strlen(dir) < LIBRARY_PATH_SIZE) strcpy(chosen[count++], dir);
        for (; *name && count < NATIVE_MAX_FILES; name += strlen(name) + 1)
            if (snprintf(chosen[count], LIBRARY_PATH_SIZE, "%s\\%s", dir, name) < LIBRARY_PATH_SIZE) count++;
    }
    free(buffer);
    done(data, chosen, count);
    return 0;
}

int native_save(const char *name, NativeSaved done, void *data)
{
    char buffer[LIBRARY_PATH_SIZE];
    snprintf(buffer, sizeof buffer, "%s", name);
    OPENFILENAMEA dialog = {
        .lStructSize = sizeof dialog,
        .hwndOwner = (HWND)sapp_win32_get_hwnd(),
        .lpstrFilter = "MP4 video\0*.mp4\0",
        .lpstrFile = buffer,
        .nMaxFile = sizeof buffer,
        .lpstrDefExt = "mp4",
        .Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR,
    };
    done(data, GetSaveFileNameA(&dialog) ? buffer : NULL);
    return 0;
}

#elif !defined(__EMSCRIPTEN__)

void native_maximize(void)
{
}

static int run_picker(const char *zenity, const char *kdialog, int multiple)
{
    const char *commands[] = {zenity, kdialog};
    for (int i = 0; i < 2; i++) {
        FILE *f = popen(commands[i], "r");
        if (!f) continue;
        int count = 0;
        char line[LIBRARY_PATH_SIZE];
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = '\0';
            if (line[0] && count < (multiple ? NATIVE_MAX_FILES : 1)) strcpy(chosen[count++], line);
        }
        int status = pclose(f);
        if (status == 0 || count) return count;
        if (status != -1 && WIFEXITED(status) && WEXITSTATUS(status) == 1) return 0;
    }
    return NATIVE_UNSUPPORTED;
}

int native_open(int kind, NativeOpened done, void *data)
{
    const char *title = kind == NATIVE_DISCS ? "Choose disc images (.iso, .gcm)" : "Choose memory cards (.raw, .gci)";
    const char *filter = kind == NATIVE_DISCS ? "*.iso *.gcm" : "*.raw *.gci";
    char zenity[256], kdialog[256];
    snprintf(zenity, sizeof zenity,
             "zenity --file-selection --multiple --separator='\n' --title='%s' --file-filter='%s' 2>/dev/null", title, filter);
    snprintf(kdialog, sizeof kdialog, "kdialog --getopenfilename . '%s' --multiple --separate-output 2>/dev/null", filter);
    int count = run_picker(zenity, kdialog, 1);
    if (count == NATIVE_UNSUPPORTED) return count;
    done(data, chosen, count);
    return 0;
}

static int shell_safe(const char *text)
{
    return strchr(text, '\'') == NULL;
}

int native_save(const char *name, NativeSaved done, void *data)
{
    if (!shell_safe(name)) return NATIVE_UNSUPPORTED;
    char zenity[256], kdialog[256];
    snprintf(zenity, sizeof zenity,
             "zenity --file-selection --save --confirm-overwrite --filename='%s' 2>/dev/null", name);
    snprintf(kdialog, sizeof kdialog, "kdialog --getsavefilename '%s' 2>/dev/null", name);
    int count = run_picker(zenity, kdialog, 0);
    if (count == NATIVE_UNSUPPORTED) return count;
    done(data, count ? chosen[0] : NULL);
    return 0;
}

#else
#include <emscripten.h>

static NativeOpened opened, dropped;
static void *opened_data, *dropped_data;
static int skipped;

EM_JS(void, web_listen, (void), {
    let next = 0;
    const stored = new Map();
    const handles = new Map();
    const database = () => new Promise((resolve, reject) => {
        const request = indexedDB.open("monkeysee", 1);
        request.onupgradeneeded = () => request.result.createObjectStore("files");
        request.onsuccess = () => resolve(request.result);
        request.onerror = () => reject(request.error);
    });
    const remember = async function() {
        try {
            const db = await database();
            db.transaction("files", "readwrite").objectStore("files").put(Array.from(handles.values()), "handles");
        } catch (e) {
        }
    };
    const recall = async function() {
        try {
            const db = await database();
            return await new Promise((resolve, reject) => {
                const request = db.transaction("files").objectStore("files").get("handles");
                request.onsuccess = () => resolve(request.result || []);
                request.onerror = () => reject(request.error);
            });
        } catch (e) {
            return [];
        }
    };
    const readSelection = async function(items, dialog, failed) {
        const files = [], kept = [];
        const addFile = (file, handle) => {
            if (!file) return;
            files.push(file);
            kept.push(handle);
        };
        const readHandle = async (handle) => {
            if (handle.kind === "file") {
                addFile(await handle.getFile(), handle);
            } else if (handle.kind === "directory") {
                for await (const child of handle.values()) {
                    try { await readHandle(child); } catch (e) { failed++; }
                }
            }
        };
        const readEntry = async (entry) => {
            if (entry.isFile) {
                addFile(await new Promise((resolve, reject) => entry.file(resolve, reject)), null);
            } else if (entry.isDirectory) {
                const reader = entry.createReader();
                while (true) {
                    const batch = await new Promise((resolve, reject) => reader.readEntries(resolve, reject));
                    if (!batch.length) break;
                    for (const child of batch) {
                        try { await readEntry(child); } catch (e) { failed++; }
                    }
                }
            }
        };
        for (const item of items) {
            try {
                const handle = await item.handle;
                if (handle) await readHandle(handle);
                else if (item.entry) await readEntry(item.entry);
                else addFile(item.file, null);
            } catch (e) {
                failed++;
            }
        }
        await Module.monkeyseeFiles(files, dialog, kept, failed);
    };
    const fromHandles = (list, dialog, failed) => readSelection(list.map(handle => ({handle})), dialog, failed);
    let imports = Promise.resolve();
    const importFiles = async function(files, dialog, picked, failed) {
        const paths = [];
        failed = failed || 0;
        for (let i = 0; i < files.length; i++) {
            const file = files[i];
            if (!/[.](iso|gcm|raw|gci)$/i.test(file.name)) continue;
            const key = file.name + "\n" + file.size + "\n" + file.lastModified;
            let path = stored.get(key);
            if (!path) {
                try {
                    const data = new Uint8Array(await file.arrayBuffer());
                    const dir = "/files/" + next++;
                    FS.mkdirTree(dir);
                    const name = file.name.replaceAll("\r", "_").replaceAll("\n", "_");
                    FS.createDataFile(dir, name, data, true, false, true);
                    path = dir + "/" + name;
                    stored.set(key, path);
                } catch (e) {
                    failed++;
                    continue;
                }
            }
            if (picked && picked[i]) handles.set(path, picked[i]);
            paths.push(path);
        }
        const text = stringToNewUTF8(paths.join("\n"));
        _native_web_files(dialog, failed, text);
        _free(text);
    };
    Module.monkeyseeFiles = function(files, dialog, picked, failed) {
        const run = () => importFiles(files, dialog, picked, failed);
        imports = imports.then(run, run);
        return imports;
    };
    Module.monkeyseeRelease = function(keep) {
        const used = new Set(keep.split("\n"));
        for (const [key, path] of stored) {
            if (used.has(path)) continue;
            FS.unlink(path);
            FS.rmdir(path.slice(0, path.lastIndexOf("/")));
            stored.delete(key);
            handles.delete(path);
        }
        remember();
    };
    Module.monkeyseePick = async function(discs) {
        const extensions = discs ? [".iso", ".gcm"] : [".gci", ".raw"];
        if (!window.showOpenFilePicker) {
            const input = document.createElement("input");
            input.type = "file";
            input.multiple = true;
            input.accept = extensions.join(",");
            input.onchange = () => Module.monkeyseeFiles(Array.from(input.files), 1);
            input.click();
            return;
        }
        let list;
        try {
            list = await window.showOpenFilePicker({
                multiple: true,
                types: [{description: discs ? "Disc images" : "Memory cards", accept: {"application/octet-stream": extensions}}],
            });
        } catch (e) {
            return;
        }
        await fromHandles(list, 1, 0);
    };
    window.addEventListener("dragover", (e) => e.preventDefault());
    window.addEventListener("drop", (e) => {
        e.preventDefault();
        const items = Array.from(e.dataTransfer.items).filter(item => item.kind === "file");
        const files = Array.from(e.dataTransfer.files);
        if (!items.length) {
            Module.monkeyseeFiles(files, 0);
            return;
        }
        const selection = items.map(item => ({
            handle: item.getAsFileSystemHandle?.().catch(() => null),
            entry: item.webkitGetAsEntry?.(),
            file: item.getAsFile(),
        }));
        readSelection(selection, 0, 0);
    });
    recall().then(async (list) => {
        if (!list.length) return;
        const granted = [];
        for (const handle of list)
            if (await handle.queryPermission({mode: "read"}) === "granted") granted.push(handle);
        if (granted.length === list.length) {
            fromHandles(list, 0, 0);
            return;
        }
        const ask = async function() {
            window.removeEventListener("pointerdown", ask, true);
            window.removeEventListener("keydown", ask, true);
            const allowed = [];
            for (const handle of list) {
                try {
                    if (await handle.requestPermission({mode: "read"}) === "granted") allowed.push(handle);
                } catch (e) {
                }
            }
            fromHandles(allowed, 0, 0);
        };
        window.addEventListener("pointerdown", ask, true);
        window.addEventListener("keydown", ask, true);
    });
});

EM_JS(void, web_pick, (int discs), {
    Module.monkeyseePick(discs);
});

EM_JS(void, web_release, (const char *keep), {
    Module.monkeyseeRelease(UTF8ToString(keep));
});

EMSCRIPTEN_KEEPALIVE void native_web_files(int dialog, int failed, const char *paths)
{
    int capacity = *paths != '\0';
    for (const char *p = paths; *p; p++) capacity += *p == '\n';
    char (*chosen)[LIBRARY_PATH_SIZE] = capacity ? malloc((size_t)capacity * sizeof *chosen) : NULL;
    int count = 0;
    if (capacity && !chosen) failed++;
    while (*paths && chosen) {
        size_t n = strcspn(paths, "\n");
        if (n < LIBRARY_PATH_SIZE) snprintf(chosen[count++], LIBRARY_PATH_SIZE, "%.*s", (int)n, paths);
        else failed++;
        paths += n;
        if (*paths) paths++;
    }
    skipped += failed;
    NativeOpened done = dialog ? opened : dropped;
    void *data = dialog ? opened_data : dropped_data;
    if (dialog) opened = NULL;
    if (done) done(data, chosen, count);
    free(chosen);
}

int native_skipped(void)
{
    int count = skipped;
    skipped = 0;
    return count;
}

void native_release(const Library *library)
{
    size_t size = 1;
    for (int game = GAME_SMB1; game <= GAME_SMB2; game++) size += strlen(library->discs.path[game]) + 1;
    for (int i = 0; i < library->replays.card_count; i++) size += strlen(library->replays.cards[i]) + 1;
    char *keep = malloc(size);
    if (!keep) return;
    keep[0] = '\0';
    for (int game = GAME_SMB1; game <= GAME_SMB2; game++) {
        strcat(keep, library->discs.path[game]);
        strcat(keep, "\n");
    }
    for (int i = 0; i < library->replays.card_count; i++) {
        strcat(keep, library->replays.cards[i]);
        strcat(keep, "\n");
    }
    web_release(keep);
    free(keep);
}

void native_on_drop(NativeOpened done, void *data)
{
    dropped = done;
    dropped_data = data;
    web_listen();
}

void native_maximize(void)
{
}

int native_open(int kind, NativeOpened done, void *data)
{
    opened = done;
    opened_data = data;
    web_pick(kind == NATIVE_DISCS);
    return 0;
}

int native_save(const char *name, NativeSaved done, void *data)
{
    (void)name;
    (void)done;
    (void)data;
    return NATIVE_UNSUPPORTED;
}

EM_JS(int, web_record_available, (void), {
    return typeof MediaRecorder !== "undefined" && typeof Module.canvas?.captureStream === "function";
});

EM_JS(int, web_record_start, (const char *name), {
    const baseName = UTF8ToString(name);
    const types = ["video/mp4;codecs=avc1", "video/webm;codecs=vp8", "video/webm", "video/mp4", ""];
    const source = Module.canvas;
    if (!source.width || !source.height) return 0;
    const scale = Math.min(1, 1920 / source.width, 1080 / source.height);
    const canvas = document.createElement("canvas");
    canvas.width = Math.max(2, Math.floor(source.width * scale / 2) * 2);
    canvas.height = Math.max(2, Math.floor(source.height * scale / 2) * 2);
    const capture = canvas.getContext("2d", {alpha: false});
    if (!capture) return 0;
    let stream;
    try {
        stream = canvas.captureStream(60);
    } catch (e) {
        return 0;
    }
    for (const mime of types) {
        if (mime && MediaRecorder.isTypeSupported && !MediaRecorder.isTypeSupported(mime)) continue;
        const opts = { videoBitsPerSecond: 12000000 };
        if (mime) opts.mimeType = mime;
        let recorder;
        try {
            recorder = new MediaRecorder(stream, opts);
        } catch (e) {
            continue;
        }
        const state = {recorder, stream, capture, chunks: [], status: 1, save: null, badge: null, url: null};
        recorder.ondataavailable = (e) => { if (e.data?.size) state.chunks.push(e.data); };
        recorder.onerror = () => {
            state.status = -1;
            state.chunks.length = 0;
            state.badge?.remove();
            stream.getTracks().forEach(track => track.stop());
        };
        recorder.onstop = () => {
            stream.getTracks().forEach(track => track.stop());
            if (!state.save || state.status < 0 || !state.chunks.length) {
                if (state.status >= 0) state.status = state.save === false ? 0 : -1;
                state.badge?.remove();
                return;
            }
            const type = recorder.mimeType || state.chunks[0].type || mime || "video/webm";
            const ext = type.startsWith("video/mp4") ? ".mp4" : ".webm";
            const dot = baseName.lastIndexOf(".");
            const blob = new Blob(state.chunks, {type});
            state.chunks.length = 0;
            state.url = URL.createObjectURL(blob);
            const link = document.createElement("a");
            link.href = state.url;
            link.download = (dot > 0 ? baseName.slice(0, dot) : baseName) + ext;
            link.textContent = "DOWNLOAD VIDEO";
            link.style.color = "inherit";
            state.badge.replaceChildren(link);
            state.badge.style.pointerEvents = "auto";
            state.status = 2;
            link.click();
        };
        try {
            recorder.start(250);
        } catch (e) {
            continue;
        }
        const previous = Module.monkeyseeRecorder;
        previous?.badge?.remove();
        if (previous?.url) URL.revokeObjectURL(previous.url);
        const badge = document.createElement("div");
        badge.style.cssText = "position:fixed;top:12px;right:12px;z-index:9999;padding:8px 12px;" +
            "background:rgba(12,14,20,0.9);color:#ffbf45;border:1px solid #59abff;" +
            "font:bold 13px monospace;pointer-events:none;";
        badge.textContent = "RECORDING SIM... (ESC TO CANCEL)";
        document.body.appendChild(badge);
        state.badge = badge;
        Module.monkeyseeRecorder = state;
        return 1;
    }
    stream.getTracks().forEach(track => track.stop());
    return 0;
});

EM_JS(void, web_record_frame, (void), {
    const state = Module.monkeyseeRecorder;
    if (!state || state.status !== 1 || state.save !== null) return;
    const source = Module.canvas;
    if (!source.width || !source.height) return;
    const capture = state.capture;
    const {width, height} = capture.canvas;
    const scale = Math.min(width / source.width, height / source.height);
    const w = Math.round(source.width * scale), h = Math.round(source.height * scale);
    capture.clearRect(0, 0, width, height);
    capture.drawImage(source, Math.floor((width - w) / 2), Math.floor((height - h) / 2), w, h);
});

EM_JS(int, web_record_status, (void), {
    return Module.monkeyseeRecorder?.status ?? 0;
});

EM_JS(void, web_record_progress, (int frame, int total), {
    const state = Module.monkeyseeRecorder;
    if (!state || state.status !== 1 || state.save) return;
    const pct = total > 0 ? Math.min(100, Math.round((frame * 100) / total)) : 0;
    state.badge.textContent = "RECORDING SIM... " + pct + "% (ESC TO CANCEL)";
});

EM_JS(void, web_record_stop, (int save), {
    const state = Module.monkeyseeRecorder;
    if (!state || state.status !== 1) return;
    state.save = !!save;
    if (state.recorder.state !== "inactive") {
        if (save) state.badge.textContent = "FINISHING VIDEO...";
        state.recorder.stop();
    } else if (!save) {
        state.status = 0;
        state.stream.getTracks().forEach(track => track.stop());
        state.badge.remove();
    }
});

int native_web_record_available(void)
{
    return web_record_available();
}

int native_web_record_start(const char *name)
{
    return web_record_available() && web_record_start(name);
}

int native_web_record_status(void)
{
    return web_record_status();
}

void native_web_record_frame(void)
{
    web_record_frame();
}

void native_web_record_progress(int frame, int total)
{
    web_record_progress(frame, total);
}

void native_web_record_stop(int save)
{
    web_record_stop(save);
}

#endif
