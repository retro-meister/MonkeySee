#include <math.h>
#include <string.h>

#include "ui.h"
#include "sokol_gfx.h"
#include "util/sokol_gl.h"
#include "util/sokol_debugtext.h"

void ui_event(Ui *ui, const sapp_event *e)
{
    float dpi = sapp_dpi_scale();
    if (e->type == SAPP_EVENTTYPE_MOUSE_MOVE || e->type == SAPP_EVENTTYPE_MOUSE_DOWN || e->type == SAPP_EVENTTYPE_MOUSE_UP) {
        ui->mouse_x = e->mouse_x / dpi;
        ui->mouse_y = e->mouse_y / dpi;
    }
    if (e->type == SAPP_EVENTTYPE_MOUSE_LEAVE) ui->mouse_x = ui->mouse_y = -1;
    if (e->type == SAPP_EVENTTYPE_MOUSE_DOWN && e->mouse_button == SAPP_MOUSEBUTTON_LEFT) ui->down = ui->pressed = 1;
    if (e->type == SAPP_EVENTTYPE_MOUSE_UP && e->mouse_button == SAPP_MOUSEBUTTON_LEFT) ui->down = ui->active = 0;
}

static int inside(const Ui *ui, float x, float y, float w, float h)
{
    return ui->mouse_x >= x && ui->mouse_x < x + w && ui->mouse_y >= y && ui->mouse_y < y + h;
}

int ui_clicked(Ui *ui, float x, float y, float w, float h)
{
    if (ui->active || !inside(ui, x, y, w, h)) return 0;
    ui->hot = 1;
    if (!ui->pressed) return 0;
    ui->pressed = 0;
    return 1;
}

static void fill(float x, float y, float w, float h)
{
    sgl_begin_quads();
    sgl_v2f(x, y); sgl_v2f(x + w, y); sgl_v2f(x + w, y + h); sgl_v2f(x, y + h);
    sgl_end();
}

static void draw_button(float x, float y, float w, float h, float cell, const char *label, const float *back, const float *ink)
{
    sgl_c3f(back[0], back[1], back[2]);
    fill(x, y, w, h);
    sdtx_color3f(ink[0], ink[1], ink[2]);
    float dpi = sapp_dpi_scale();
    float left = x + (w - (float)strlen(label) * cell) * 0.5f;
    float top = y + (h - cell) * 0.5f;
    sdtx_pos(roundf(left * dpi) / (cell * dpi), roundf(top * dpi) / (cell * dpi));
    sdtx_puts(label);
}

int ui_button(Ui *ui, float x, float y, float w, float h, float cell, const char *label)
{
    static const float idle[3] = {0.35f, 0.67f, 1}, hot[3] = {0.6f, 0.8f, 1}, ink[3] = {0.05f, 0.06f, 0.1f};
    int hover = !ui->active && inside(ui, x, y, w, h);
    int clicked = ui_clicked(ui, x, y, w, h);
    draw_button(x, y, w, h, cell, label, hover ? hot : idle, ink);
    return clicked;
}

void ui_button_off(Ui *ui, float x, float y, float w, float h, float cell, const char *label, const char *hover_label)
{
    static const float back[3] = {0.22f, 0.26f, 0.34f}, ink[3] = {0.55f, 0.6f, 0.7f};
    draw_button(x, y, w, h, cell, !ui->active && inside(ui, x, y, w, h) ? hover_label : label, back, ink);
}

int ui_slider(Ui *ui, int id, float x, float y, float w, float h, float *value)
{
    float pad = h + 6;
    if (!ui->active && ui_clicked(ui, x, y - pad, w, h + 2 * pad)) ui->active = id;
    if (ui->active == id) ui->hot = 1;
    int changed = ui->active == id && ui->down;
    if (changed) {
        float t = w > 0 ? (ui->mouse_x - x) / w : 0;
        *value = t < 0 ? 0 : t > 1 ? 1 : t;
    }
    sgl_c4f(0.02f, 0.025f, 0.035f, 0.75f);
    fill(x, y, w, h);
    sgl_c3f(1, 190.0f / 255, 70.0f / 255);
    fill(x, y, w * *value, h);
    sgl_c3f(1, 1, 1);
    fill(x + w * *value - 2, y - 4, 4, h + 8);
    return changed;
}

void ui_end_frame(Ui *ui)
{
    sapp_set_mouse_cursor(ui->hot || ui->active ? SAPP_MOUSECURSOR_POINTING_HAND : SAPP_MOUSECURSOR_DEFAULT);
    ui->hot = 0;
    ui->pressed = 0;
}
