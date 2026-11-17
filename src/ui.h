#ifndef MONKEYSEE_UI_H
#define MONKEYSEE_UI_H

#include "sokol_app.h"

typedef struct {
    float mouse_x;
    float mouse_y;
    int down;
    int pressed;
    int active;
    int hot;
} Ui;

void ui_event(Ui *ui, const sapp_event *event);
int ui_clicked(Ui *ui, float x, float y, float w, float h);
int ui_button(Ui *ui, float x, float y, float w, float h, float cell, const char *label);
void ui_button_off(Ui *ui, float x, float y, float w, float h, float cell, const char *label, const char *hover_label);
int ui_slider(Ui *ui, int id, float x, float y, float w, float h, float *value);
void ui_end_frame(Ui *ui);

#endif
