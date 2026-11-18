#ifndef MONKEYSEE_BROWSER_H
#define MONKEYSEE_BROWSER_H

#include "library.h"
#include "render.h"
#include "ui.h"
#include "sokol_app.h"

#define BROWSER_NONE (-1)
#define BROWSER_QUIT (-2)
#define BROWSER_OPEN_CARDS (-3)
#define BROWSER_OPEN_DISCS (-4)
#define BROWSER_EXPORT_ALL (-5)
#define BROWSER_CLEAR_CARDS (-6)
#define BROWSER_CLEAR_DISC(game) (-6 - (game))
#define BROWSER_PLAY_ALL (-9)

typedef struct {
    const Library *library;
    int *rows;
    int row_count;
    int *verified;
    float *jitter;
    int *numbers;
    int *order;
    int order_count;
    int known_count;
    int selected;
    int top;
    int filter;
    int sort;
    int descending;
    int dirty;
    char search[16];
    int visible;
    int follow;
} Browser;

void browser_init(Browser *browser, const Library *library);
const char *browser_refresh(Browser *browser);
void browser_set_result(Browser *browser, int replay, int verified, float jitter);
int browser_event(Browser *browser, const sapp_event *event);
int browser_next(Browser *browser, int replay);
int browser_draw(Browser *browser, Renderer *renderer, Ui *ui, const char *status, const char *export_label);
void browser_free(Browser *browser);

#endif
