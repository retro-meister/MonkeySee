#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "browser.h"
#include "version.h"


#define ROW_SPACING 1.5f
#define FAST_STEPS 10
#define DATE_LIST_COLS 59

enum { FILTER_ALL, FILTER_SMB1, FILTER_SMB2, FILTER_COUNT };
enum { SORT_NUMBER, SORT_LABEL, SORT_OUTCOME, SORT_LEFT, SORT_SCORE, SORT_JITTER, SORT_SYNC, SORT_DATE, SORT_COUNT };

static const char *sort_names[] = {"#", "LABEL", "OUTCOME", "LEFT", "SCORE", "JIT", "SYNC", "SAVED"};
static const int sort_widths[] = {4, 6, 8, 5, 6, 4, 6, REPLAY_DATE_SIZE - 1};

static const char *filter_names[] = {"ALL", "SMB1", "SMB2"};

static const Replay *replay_at(const Browser *b, int index)
{
    return &b->library->replays.items[index];
}

static int same_group(const Replay *a, const Replay *b)
{
    if (a->game != b->game || strcmp(replay_course(a), replay_course(b)) != 0) return 0;
    return strcmp(replay_course(a), "STORY") != 0 || a->difficulty == b->difficulty;
}

static void upper(char *dst, size_t size, const char *src)
{
    size_t i = 0;
    for (; src[i] && i + 1 < size; i++) dst[i] = (char)toupper((unsigned char)src[i]);
    dst[i] = '\0';
}

static int matches(const Browser *b, const Replay *r, int filter)
{
    if (filter && r->game != filter) return 0;
    if (!b->search[0]) return 1;
    size_t len = strlen(b->search);
    if (len >= 4 && strspn(b->search, "0123456789") >= 4) {
        char date[REPLAY_DATE_SIZE];
        replay_format_date(r, date);
        return strncmp(date, b->search, len) == 0;
    }
    char text[64], found[64];
    snprintf(text, sizeof text, "SMB%d %s %s %s", r->game, r->label, replay_course(r), replay_outcome(r));
    upper(found, sizeof found, text);
    return strstr(found, b->search) != NULL;
}

void browser_init(Browser *b, const Library *library)
{
    memset(b, 0, sizeof *b);
    b->library = library;
    b->selected = -1;
}

static int next_replay(const Browser *b, int row, int step)
{
    for (row += step; row >= 0 && row < b->row_count; row += step)
        if (b->rows[row] >= 0) return row;
    return -1;
}

static int score_known(const Replay *r)
{
    return r->crc_ok && r->stage_score >= 0 && r->stage_score <= 999999999;
}

static int time_known(const Replay *r)
{
    return replay_time_left(r) >= 0;
}

static int sort_known(const Browser *b, int index)
{
    const Replay *r = replay_at(b, index);
    switch (b->sort) {
    case SORT_LEFT: return time_known(r);
    case SORT_SCORE: return score_known(r);
    case SORT_JITTER: return b->verified[index] > 0;
    case SORT_SYNC: return b->verified[index] >= 0;
    case SORT_DATE: return replay_has_save_date(r);
    default: return 1;
    }
}

static int sort_compare(const Browser *b, int x, int y)
{
    const Replay *r = replay_at(b, x), *s = replay_at(b, y);
    int known_x = sort_known(b, x), known_y = sort_known(b, y), result = 0;
    if (known_x != known_y) return known_y - known_x;
    if (known_x) switch (b->sort) {
    case SORT_LABEL: result = strcmp(r->label, s->label); break;
    case SORT_OUTCOME: result = strcmp(replay_outcome(r), replay_outcome(s)); break;
    case SORT_LEFT: result = (replay_time_left(r) > replay_time_left(s)) - (replay_time_left(r) < replay_time_left(s)); break;
    case SORT_SCORE: result = (r->stage_score > s->stage_score) - (r->stage_score < s->stage_score); break;
    case SORT_JITTER: result = (b->jitter[x] > b->jitter[y]) - (b->jitter[x] < b->jitter[y]); break;
    case SORT_SYNC:
        result = (b->verified[x] == r->frame_count) - (b->verified[y] == s->frame_count);
        break;
    case SORT_DATE: result = (r->save_time > s->save_time) - (r->save_time < s->save_time); break;
    }
    if (b->descending) result = -result;
    return result ? result : b->numbers[x] - b->numbers[y];
}

static void arrange(Browser *b)
{
    const Replays *list = &b->library->replays;
    int keep = b->selected >= 0 && b->selected < b->row_count ? b->rows[b->selected] : -1;
    int row_count = 0;
    const Replay *previous = NULL;
    for (int i = 0; i < list->count; i++) {
        const Replay *r = replay_at(b, b->order[i]);
        b->numbers[b->order[i]] = i;
        if (!matches(b, r, b->filter)) continue;
        if (b->sort == SORT_NUMBER && (!previous || !same_group(previous, r))) b->rows[row_count++] = -b->order[i] - 1;
        b->rows[row_count++] = b->order[i];
        previous = r;
    }
    if (b->sort != SORT_NUMBER)
        for (int i = 1; i < row_count; i++) {
            int index = b->rows[i], k = i;
            for (; k > 0 && sort_compare(b, b->rows[k - 1], index) > 0; k--) b->rows[k] = b->rows[k - 1];
            b->rows[k] = index;
        }
    b->row_count = row_count;
    b->selected = -1;
    for (int i = 0; i < row_count && b->selected < 0; i++)
        if (b->rows[i] >= 0 && b->rows[i] == keep) b->selected = i;
    if (b->selected < 0) b->selected = next_replay(b, -1, 1);
    b->dirty = 0;
}

const char *browser_refresh(Browser *b)
{
    const Replays *list = &b->library->replays;
    size_t count = list->count ? (size_t)list->count : 1;
    int *rows = realloc(b->rows, 2 * count * sizeof *rows);
    if (rows) b->rows = rows;
    int sorted = b->order && b->order_count == list->count;
    int *order = sorted ? b->order : realloc(b->order, count * sizeof *order);
    if (order) b->order = order;
    int *verified = realloc(b->verified, count * sizeof *verified);
    if (verified) b->verified = verified;
    float *jitter = realloc(b->jitter, count * sizeof *jitter);
    if (jitter) b->jitter = jitter;
    int *numbers = realloc(b->numbers, count * sizeof *numbers);
    if (numbers) b->numbers = numbers;
    if (!rows || !order || !verified || !jitter || !numbers) return "out of memory";
    for (int i = b->known_count; i < list->count; i++) {
        b->verified[i] = -1;
        b->jitter[i] = -1;
    }
    b->known_count = list->count;
    for (int i = sorted ? list->count : 0; i < list->count; i++) {
        int k = i;
        for (; k > 0 && replay_compare(replay_at(b, order[k - 1]), replay_at(b, i)) > 0; k--) order[k] = order[k - 1];
        order[k] = i;
    }
    b->order_count = list->count;
    arrange(b);
    b->follow = 1;
    return NULL;
}

void browser_set_result(Browser *b, int replay, int verified, float jitter)
{
    if (replay < 0 || replay >= b->known_count) return;
    b->verified[replay] = verified;
    b->jitter[replay] = jitter;
    b->dirty = 1;
}

static int group_start(const Browser *b, int row)
{
    while (row > 0 && b->rows[row - 1] >= 0) row--;
    return row;
}

static void select_row(Browser *b, int row)
{
    if (row >= 0) b->selected = row;
    b->follow = 1;
}

int browser_next(Browser *b, int replay)
{
    int row = -1;
    for (int i = 0; replay >= 0 && i < b->row_count && row < 0; i++)
        if (b->rows[i] == replay) row = i;
    if (replay >= 0 && row < 0) return -1;
    row = next_replay(b, row, 1);
    if (row < 0) return -1;
    select_row(b, row);
    return b->rows[row];
}

static void set_sort(Browser *b, int sort)
{
    b->descending = sort == b->sort ? !b->descending
                                   : sort == SORT_LEFT || sort == SORT_SCORE || sort == SORT_JITTER || sort == SORT_DATE;
    b->sort = sort;
    arrange(b);
    b->selected = next_replay(b, -1, 1);
    b->top = 0;
    b->follow = 1;
}

static int key_event(Browser *b, const sapp_event *e)
{
    size_t n = strlen(b->search);
    int repeatable = e->key_code == SAPP_KEYCODE_UP || e->key_code == SAPP_KEYCODE_DOWN ||
                     e->key_code == SAPP_KEYCODE_PAGE_UP || e->key_code == SAPP_KEYCODE_PAGE_DOWN ||
                     e->key_code == SAPP_KEYCODE_BACKSPACE;
    if (e->key_repeat && !repeatable) return BROWSER_NONE;
    switch (e->key_code) {
    case SAPP_KEYCODE_UP:
    case SAPP_KEYCODE_DOWN: {
        int step = e->key_code == SAPP_KEYCODE_UP ? -1 : 1;
        int row = next_replay(b, b->selected, step);
        if (row < 0 && !e->key_repeat) row = next_replay(b, step < 0 ? b->row_count : -1, step);
        for (int i = 1; i < FAST_STEPS && row >= 0 && (e->modifiers & SAPP_MODIFIER_SHIFT); i++) {
            int next = next_replay(b, row, step);
            if (next < 0) break;
            row = next;
        }
        select_row(b, row);
        break;
    }
    case SAPP_KEYCODE_HOME: select_row(b, next_replay(b, -1, 1)); break;
    case SAPP_KEYCODE_END: select_row(b, next_replay(b, b->row_count, -1)); break;
    case SAPP_KEYCODE_PAGE_DOWN: {
        int row = b->selected;
        while (row >= 0 && row < b->row_count && b->rows[row] >= 0) row++;
        if (row >= 0 && row + 1 < b->row_count) select_row(b, row + 1);
        break;
    }
    case SAPP_KEYCODE_PAGE_UP: {
        if (b->selected < 0) break;
        int start = group_start(b, b->selected);
        if (start < b->selected) select_row(b, start);
        else if (start >= 2) select_row(b, group_start(b, start - 2));
        break;
    }
    case SAPP_KEYCODE_TAB:
        set_sort(b, (e->modifiers & SAPP_MODIFIER_SHIFT) ? b->sort : (b->sort + 1) % SORT_COUNT);
        break;
    case SAPP_KEYCODE_LEFT: set_sort(b, (b->sort + SORT_COUNT - 1) % SORT_COUNT); break;
    case SAPP_KEYCODE_RIGHT: set_sort(b, (b->sort + 1) % SORT_COUNT); break;
    case SAPP_KEYCODE_BACKSPACE:
        if (n == 0) return BROWSER_NONE;
        b->search[n - 1] = '\0';
        browser_refresh(b);
        break;
    case SAPP_KEYCODE_ESCAPE:
        if (n == 0) return BROWSER_QUIT;
        b->search[0] = '\0';
        browser_refresh(b);
        break;
    case SAPP_KEYCODE_ENTER:
    case SAPP_KEYCODE_KP_ENTER:
        sapp_consume_event();
        return b->selected >= 0 ? b->rows[b->selected] : BROWSER_NONE;
    default: return BROWSER_NONE;
    }
    sapp_consume_event();
    return BROWSER_NONE;
}

int browser_event(Browser *b, const sapp_event *e)
{
    if (e->type == SAPP_EVENTTYPE_KEY_DOWN) return key_event(b, e);
    if (e->type == SAPP_EVENTTYPE_CHAR) {
        size_t n = strlen(b->search);
        if (e->char_code > 32 && e->char_code < 127 && n + 1 < sizeof b->search &&
            !(e->modifiers & (SAPP_MODIFIER_CTRL | SAPP_MODIFIER_SUPER | SAPP_MODIFIER_ALT))) {
            b->search[n] = (char)toupper((int)e->char_code);
            b->search[n + 1] = '\0';
            browser_refresh(b);
        }
        return BROWSER_NONE;
    }
    if (e->type == SAPP_EVENTTYPE_MOUSE_SCROLL) {
        float scroll = e->scroll_y;
        if (e->modifiers & SAPP_MODIFIER_SHIFT) scroll = (scroll != 0 ? scroll : e->scroll_x) * FAST_STEPS;
        b->top -= scroll > 0 ? (int)ceilf(scroll) : (int)floorf(scroll);
        b->follow = 0;
        return BROWSER_NONE;
    }
    return BROWSER_NONE;
}

static void at(float x, float line)
{
    sdtx_pos(x, (line + 0.5f) * ROW_SPACING + (ROW_SPACING - 1) * 0.5f);
}

static float line_top(float line, float cell)
{
    return (line + 0.5f) * ROW_SPACING * cell;
}

static void rect(float x, float y, float w, float h, float r, float g, float bl)
{
    sgl_c3f(r, g, bl);
    sgl_begin_quads();
    sgl_v2f(x, y); sgl_v2f(x + w, y); sgl_v2f(x + w, y + h); sgl_v2f(x, y + h);
    sgl_end();
}

static void text_color(int kind)
{
    static const float colors[][3] = {
        {0.92f, 0.92f, 0.92f}, {1, 0.75f, 0.27f}, {0.35f, 0.67f, 1}, {1, 0.35f, 0.3f}, {0.42f, 0.47f, 0.59f},
        {0.05f, 0.06f, 0.1f},
    };
    sdtx_color3f(colors[kind][0], colors[kind][1], colors[kind][2]);
}

enum { WHITE, AMBER, BLUE, RED, DIM, DARK };

static void format_jitter(char *out, size_t size, float jitter)
{
    snprintf(out, size, "%.2f", jitter);
    if (strcmp(out, "0.00") == 0 || out[0] == '1') out[3] = 0;
    else memmove(out, out + 1, strlen(out));
}

static void jitter_color(float jitter)
{
    float t = fminf(fmaxf(jitter, 0), 1);
    if (t < 0.5f) sdtx_color3f(0.35f + 1.3f * t, 0.85f, 0.4f - 0.2f * t);
    else sdtx_color3f(1, 0.85f - 1.0f * (t - 0.5f), 0.3f);
}

static const char *base_name(const char *path)
{
    const char *name = path;
    for (const char *c = path; *c; c++)
        if (*c == '/' || *c == '\\') name = c + 1;
    return name;
}

static void format_time(char *out, size_t size, const Replay *r)
{
    int t = replay_time_left(r);
    if (!time_known(r)) snprintf(out, size, "--");
    else snprintf(out, size, "%d.%02d", t / 60, (int)(100.0 * ((float)(t % 60) / 60.0)));
}

static void group_title(const Browser *b, int row, char *out, size_t size)
{
    const Replay *r = replay_at(b, -b->rows[row] - 1);
    int count = 0;
    for (int i = row + 1; i < b->row_count && b->rows[i] >= 0; i++) count++;
    if (strcmp(replay_course(r), "STORY") == 0)
        snprintf(out, size, "SMB%d STORY W%d  %d", r->game, r->difficulty + 1, count);
    else snprintf(out, size, "SMB%d %s  %d", r->game, replay_course(r), count);
}

static void draw_row(const Browser *b, int row, float x, float y, int list_cols)
{
    int index = b->rows[row];
    if (index < 0) {
        char title[64];
        group_title(b, row, title, sizeof title);
        text_color(AMBER);
        at(x, y);
        sdtx_printf("%.*s", list_cols - 3, title);
        return;
    }
    const Replay *r = replay_at(b, index);
    int selected = row == b->selected;
    char outcome[16], time[16];
    upper(outcome, sizeof outcome, replay_outcome(r));
    format_time(time, sizeof time, r);
    text_color(selected ? DARK : DIM);
    at(x, y);
    sdtx_printf("%4d", b->numbers[index]);
    text_color(selected ? DARK : WHITE);
    sdtx_printf(" %-6s", r->label);
    text_color(selected ? DARK : r->flags & REPLAY_GOAL ? BLUE : AMBER);
    sdtx_printf(" %-8s", outcome);
    text_color(selected ? DARK : WHITE);
    sdtx_printf(" %5s", time);
    if (score_known(r)) sdtx_printf(" %6d", r->stage_score);
    else sdtx_printf(" %6s", "--");
    int verified = b->verified[index];
    if (verified >= 0) {
        if (selected) text_color(DARK);
        else jitter_color(b->jitter[index]);
        char score[8];
        format_jitter(score, sizeof score, b->jitter[index]);
        sdtx_printf(" %4s", verified ? score : "--");
        text_color(selected ? DARK : verified == r->frame_count ? BLUE : RED);
        sdtx_puts(verified == r->frame_count ? " OK" : " DESYNC");
    }
    if (list_cols >= DATE_LIST_COLS) {
        char date[REPLAY_DATE_SIZE];
        replay_format_date(r, date);
        text_color(selected ? DARK : WHITE);
        at(x + DATE_LIST_COLS - REPLAY_DATE_SIZE - 2, y);
        sdtx_puts(date);
    }
}

static void draw_detail(const Browser *b, float x, float y, int panel_cols)
{
    const Replay *r = replay_at(b, b->rows[b->selected]);
    char text[64], time[16];
    text_color(AMBER);
    at(x, y);
    sdtx_puts(r->label);
    text_color(WHITE);
    at(x, y + 1);
    if (strcmp(replay_course(r), "STORY") == 0) sdtx_printf("SMB%d  STORY W%d", r->game, r->difficulty + 1);
    else sdtx_printf("SMB%d  %s", r->game, replay_course(r));
    upper(text, sizeof text, replay_outcome(r));
    format_time(time, sizeof time, r);
    const int key_cols = 11;
    const char *keys[] = {"OUTCOME", "TIME LEFT", "FRAMES", "CHARACTER", "SCORE", "JITTER", "CHECKSUM", "SAVED"};
    for (int i = 0; i < (int)(sizeof keys / sizeof *keys); i++) {
        text_color(DIM);
        at(x, y + 3 + i);
        sdtx_printf("%-*s", key_cols, keys[i]);
        text_color(WHITE);
        switch (i) {
        case 0: text_color(r->flags & REPLAY_GOAL ? BLUE : AMBER); sdtx_puts(text); break;
        case 1: sdtx_puts(time); break;
        case 2: sdtx_printf("%d", r->frame_count); break;
        case 3: upper(text, sizeof text, replay_character(r)); sdtx_puts(text); break;
        case 4:
            if (score_known(r)) sdtx_printf("%d", r->stage_score);
            else sdtx_puts("--");
            break;
        case 5:
            if (b->verified[b->rows[b->selected]] > 0) {
                jitter_color(b->jitter[b->rows[b->selected]]);
                format_jitter(text, sizeof text, b->jitter[b->rows[b->selected]]);
                sdtx_puts(text);
            } else sdtx_puts("--");
            break;
        case 6: text_color(r->crc_ok ? WHITE : RED); sdtx_puts(r->crc_ok ? "OK" : "BAD"); break;
        case 7:
            replay_format_datetime(r, text);
            if (panel_cols < key_cols + REPLAY_DATETIME_SIZE - 1 && strlen(text) >= REPLAY_DATE_SIZE) {
                text[REPLAY_DATE_SIZE - 1] = '\0';
                sdtx_puts(text);
                at(x + key_cols, y + 4 + i);
                sdtx_puts(text + REPLAY_DATE_SIZE);
            } else sdtx_puts(text);
            break;
        }
    }
}

int browser_draw(Browser *b, Renderer *renderer, Ui *ui, const char *status, const char *export_label)
{
    int action = BROWSER_NONE;
    float dpi = sapp_dpi_scale(), w = sapp_widthf() / dpi, h = sapp_heightf() / dpi;
    float font = fmaxf(1.0f, floorf(fminf(h / 360.0f, w / 680.0f) * dpi) / dpi), cell = 8 * font;
    int cols = (int)(w / cell), lines = (int)(h / cell);
    int wide = cols >= 76, list_cols = wide ? (cols >= DATE_LIST_COLS + 28 ? DATE_LIST_COLS : 48) : cols, list_line = 5;
    lines = (int)((float)lines / ROW_SPACING - 0.5f);
    float list_y = line_top((float)list_line, cell), list_width = (float)list_cols * cell, row_height = cell * ROW_SPACING;
    b->visible = lines - list_line - 3;
    if (b->visible < 1) b->visible = 1;
    if (b->follow && b->selected >= 0) {
        if (b->selected < b->top + 1) b->top = b->selected > 0 && b->rows[b->selected - 1] < 0 ? b->selected - 1 : b->selected;
        if (b->selected >= b->top + b->visible) b->top = b->selected - b->visible + 1;
        b->follow = 0;
    }
    if (b->dirty && (b->sort == SORT_JITTER || b->sort == SORT_SYNC)) arrange(b);
    if (b->top > b->row_count - b->visible) b->top = b->row_count - b->visible;
    if (b->top < 0) b->top = 0;

    sgl_defaults();
    sgl_viewport(0, 0, sapp_width(), sapp_height(), true);
    sgl_load_pipeline(renderer->overlay);
    sgl_matrix_mode_projection(); sgl_load_identity(); sgl_ortho(0, w, h, 0, -1, 1);
    sgl_matrix_mode_modelview(); sgl_load_identity();
    rect(0, 0, list_width, h, 12.0f / 255, 14.0f / 255, 20.0f / 255);
    float footer = line_top((float)(lines - 2), cell);
    rect(0, footer, w, h - footer, 7.0f / 255, 8.0f / 255, 12.0f / 255);
    rect(0, footer, w, font, 0.3f, 0.35f, 0.45f);
    if (b->selected >= b->top && b->selected < b->top + b->visible)
        rect(0, list_y + (float)(b->selected - b->top) * row_height, list_width, row_height, 1, 0.75f, 0.27f);
    if (b->row_count > b->visible) {
        float track = (float)b->visible * row_height, size = track * (float)b->visible / (float)b->row_count;
        float pos = (track - size) * (float)b->top / (float)(b->row_count - b->visible);
        rect(list_width - font * 2, list_y + pos, font * 2, size, 0.3f, 0.35f, 0.45f);
    }
    rect((8.0f + (float)strlen(b->search)) * cell, line_top(2, cell) + (row_height - cell) * 0.5f, cell, cell, 1, 0.75f,
         0.27f);
    int counts[FILTER_COUNT] = {0}, shown = 0;
    for (int i = 0; i < b->library->replays.count; i++)
        for (int f = 0; f < FILTER_COUNT; f++) counts[f] += matches(b, replay_at(b, i), f);
    for (int i = 0; i < b->row_count; i++) shown += b->rows[i] >= 0;
    float x = 1;
    for (int f = 0; f < FILTER_COUNT; f++) {
        int length = snprintf(NULL, 0, "%s %d", filter_names[f], counts[f]);
        if (f == b->filter) rect((x - 0.5f) * cell, line_top(3, cell), ((float)length + 1) * cell, row_height, 0.35f, 0.67f, 1);
        x += (float)length + 2;
    }

    sdtx_canvas(w / font, h / font);
    sdtx_origin(0, 0);
    text_color(AMBER);
    at(1, 0);
    sdtx_puts("MONKEYSEE");
    text_color(DIM);
    sdtx_puts(" by ");
    text_color(WHITE);
    sdtx_puts(MONKEYSEE_AUTHOR);
    char text[64];
    snprintf(text, sizeof text, "%d/%d", shown, b->library->replays.count);
    text_color(DIM);
    at((float)(list_cols - (int)strlen(text) - 1), 0);
    sdtx_puts(text);
    text_color(DIM);
    float gap = (row_height - cell) * 0.25f, half = ((float)list_cols - 3) * cell * 0.5f;
    if (ui_button(ui, cell, line_top(1, cell) + gap, half, row_height - 2 * gap, cell, "OPEN MEMORY CARD"))
        action = BROWSER_OPEN_CARDS;
    if (ui_button(ui, cell * 2 + half, line_top(1, cell) + gap, half, row_height - 2 * gap, cell, "OPEN DISC IMAGE"))
        action = BROWSER_OPEN_DISCS;
    text_color(DIM);
    at(1, 2);
    sdtx_puts("SEARCH ");
    text_color(AMBER);
    sdtx_puts(b->search);
    x = 1;
    for (int f = 0; f < FILTER_COUNT; f++) {
        int length = snprintf(NULL, 0, "%s %d", filter_names[f], counts[f]);
        if (ui_clicked(ui, (x - 0.5f) * cell, line_top(3, cell), ((float)length + 1) * cell, row_height) && f != b->filter) {
            b->filter = f;
            browser_refresh(b);
        }
        text_color(f == b->filter ? DARK : WHITE);
        at(x, 3);
        sdtx_printf("%s %d", filter_names[f], counts[f]);
        x += (float)length + 2;
    }
    if (b->row_count) {
        float column = 1;
        for (int c = 0; c < SORT_COUNT; c++) {
            int width = sort_widths[c];
            if (column + (float)width > (float)(list_cols - 2)) break;
            if (ui_clicked(ui, (column - 0.5f) * cell, line_top((float)(list_line - 1), cell), ((float)width + 1) * cell,
                           row_height)) {
                set_sort(b, c);
            }
            text_color(c == b->sort ? AMBER : DIM);
            at(column, (float)(list_line - 1));
            if (c == SORT_NUMBER || c == SORT_LEFT || c == SORT_SCORE || c == SORT_JITTER) sdtx_printf("%*s", width, sort_names[c]);
            else sdtx_printf("%-*s", width, sort_names[c]);
            column += (float)width + 1;
        }
    }
    if (!b->library->replays.count) {
        text_color(WHITE);
        at(1, (float)list_line);
        sdtx_printf("%.*s", list_cols - 2, "OPEN OR DROP A MEMORY CARD");
    } else if (!b->row_count) {
        text_color(DIM);
        at(1, (float)list_line);
        sdtx_puts("NO MATCHES");
    }
    for (int i = 0; i < b->visible && b->top + i < b->row_count; i++) {
        int row = b->top + i;
        if (b->rows[row] >= 0 && ui_clicked(ui, 0, list_y + (float)i * row_height, list_width, row_height)) {
            if (row == b->selected) action = b->rows[row];
            b->selected = row;
        }
        draw_row(b, row, 1, (float)(list_line + i), list_cols);
    }
    if (wide) {
        float detail = (float)list_cols + 3;
        int panel_cols = cols - 1 - (int)detail, clear_cols = 14, disc_clear_cols = 7;
        upper(text, sizeof text, "BUILD " MONKEYSEE_VERSION);
        text_color(DIM);
        at((float)(cols - (int)strlen(text) - 1), 0);
        sdtx_puts(text);
        if (b->selected >= 0) draw_detail(b, detail, 1, panel_cols);
        float tall = row_height - 2 * gap, left = detail * cell, right = (float)(cols - 1) * cell;
        if (ui_button(ui, left, line_top((float)(lines - 7), cell) + gap, panel_cols * cell, tall, cell, "PLAY ALL"))
            action = BROWSER_PLAY_ALL;
        const char *export_text = export_label ? export_label : "EXPORT ALL TO VIDEO";
        int split_cols = panel_cols - clear_cols - 1;
        int stack = (int)strlen(export_text) + 2 > split_cols;
        int export_cols = stack ? panel_cols : split_cols;
        float top = line_top((float)(lines - 6), cell) + gap;
        snprintf(text, sizeof text, "%.*s", export_cols - 2, export_text);
        if (!export_label) ui_button_off(ui, left, top, export_cols * cell, tall, cell, text, "DESKTOP ONLY");
        else if (ui_button(ui, left, top, export_cols * cell, tall, cell, text)) action = BROWSER_EXPORT_ALL;
        float clear_x = stack ? left : right - clear_cols * cell;
        float clear_y = stack ? top + row_height : top;
        if (ui_button(ui, clear_x, clear_y, (stack ? panel_cols : clear_cols) * cell, tall, cell, "CLEAR REPLAYS"))
            action = BROWSER_CLEAR_CARDS;
        for (int game = GAME_SMB1; game <= GAME_SMB2; game++) {
            float line = (float)(lines - 5 + game);
            int known = b->library->discs.score[game] != 0;
            text_color(DIM);
            at(detail, line);
            sdtx_printf("SMB%d DISC  ", game);
            text_color(known ? WHITE : DIM);
            if (!known) {
                sdtx_puts("--");
                continue;
            }
            int room = panel_cols - 12 - disc_clear_cols;
            sdtx_printf("%.*s", room, base_name(b->library->discs.path[game]));
            if (ui_button(ui, right - disc_clear_cols * cell, line_top(line, cell) + gap, disc_clear_cols * cell,
                          tall, cell, "CLEAR")) action = BROWSER_CLEAR_DISC(game);
        }
    }
    if (status) {
        text_color(AMBER);
        at(1, (float)(lines - 2));
        sdtx_printf("%.*s", cols - 2, status);
    } else if (!wide && list_cols < DATE_LIST_COLS && b->selected >= 0) {
        char date[REPLAY_DATE_SIZE];
        replay_format_date(replay_at(b, b->rows[b->selected]), date);
        text_color(DIM);
        at(1, (float)(lines - 2));
        sdtx_printf("SAVED %s", date);
    }
    text_color(DIM);
    at(1, (float)(lines - 1));
    sdtx_printf("%.*s", cols - 2, "ENTER PLAY  TAB SORT  PGUP/PGDN COURSE  ESC QUIT");
    return action;
}

void browser_free(Browser *b)
{
    free(b->rows);
    free(b->verified);
    free(b->jitter);
    free(b->order);
    free(b->numbers);
    memset(b, 0, sizeof *b);
}
