#include "sol_internal.h"

#define SOL__UI_MAX_DEPTH 64
#define SOL__UI_TITLE_H 32

/* ============================================================================
 * Built-in Themes
 * ============================================================================ */

sol_theme_t sol_theme_dark(void) {
    sol_theme_t t;
    t.bg = SOL_RGB(20, 22, 30);
    t.panel_bg = SOL_ARGB(235, 30, 33, 45);
    t.panel_border = SOL_ARGB(110, 255, 255, 255);
    t.widget_bg = SOL_RGB(45, 50, 68);
    t.widget_hover = SOL_RGB(58, 65, 88);
    t.widget_press = SOL_RGB(35, 40, 56);
    t.accent = SOL_RGB(80, 140, 255);
    t.accent_hover = SOL_RGB(105, 160, 255);
    t.accent_press = SOL_RGB(60, 115, 225);
    t.text = SOL_RGB(240, 242, 248);
    t.text_muted = SOL_RGB(150, 160, 185);
    t.input_bg = SOL_RGB(16, 18, 26);
    t.selection_bg = SOL_ARGB(185, 70, 130, 240);
    t.shadow = SOL_ARGB(140, 0, 0, 0);
    t.radius = 8;
    t.font_size = 16;
    return t;
}

sol_theme_t sol_theme_light(void) {
    sol_theme_t t;
    t.bg = SOL_RGB(242, 244, 248);
    t.panel_bg = SOL_ARGB(245, 255, 255, 255);
    t.panel_border = SOL_RGB(210, 215, 226);
    t.widget_bg = SOL_RGB(228, 232, 240);
    t.widget_hover = SOL_RGB(212, 218, 230);
    t.widget_press = SOL_RGB(195, 202, 218);
    t.accent = SOL_RGB(45, 115, 245);
    t.accent_hover = SOL_RGB(65, 132, 255);
    t.accent_press = SOL_RGB(32, 95, 215);
    t.text = SOL_RGB(24, 28, 38);
    t.text_muted = SOL_RGB(105, 115, 135);
    t.input_bg = SOL_COLOR_WHITE;
    t.selection_bg = SOL_ARGB(160, 90, 155, 255);
    t.shadow = SOL_ARGB(65, 0, 0, 0);
    t.radius = 8;
    t.font_size = 16;
    return t;
}

sol_theme_t sol_theme_equinox(void) {
    sol_theme_t t;
    t.bg = SOL_RGB(12, 13, 24);
    t.panel_bg = SOL_ARGB(195, 22, 25, 44);
    t.panel_border = SOL_ARGB(130, 130, 175, 255);
    t.widget_bg = SOL_RGB(34, 38, 66);
    t.widget_hover = SOL_RGB(48, 54, 92);
    t.widget_press = SOL_RGB(26, 29, 52);
    t.accent = SOL_RGB(145, 95, 255);
    t.accent_hover = SOL_RGB(168, 125, 255);
    t.accent_press = SOL_RGB(115, 70, 220);
    t.text = SOL_RGB(242, 245, 255);
    t.text_muted = SOL_RGB(145, 155, 195);
    t.input_bg = SOL_RGB(15, 17, 32);
    t.selection_bg = SOL_ARGB(195, 145, 95, 255);
    t.shadow = SOL_ARGB(165, 0, 0, 0);
    t.radius = 10;
    t.font_size = 16;
    return t;
}

/* ============================================================================
 * Internal Helpers (UTF-8 Editing & Widget Measurement)
 * ============================================================================ */

SOL_PRIVATE size_t sol__ui_strlen(const char *s) {
    size_t n = 0u;
    if (s == NULL) {
        return 0u;
    }
    while (s[n] != '\0') {
        n++;
    }
    return n;
}

SOL_PRIVATE int32_t sol__ui_font_px(const sol_ui_ctx_t *ctx, const sol_widget_t *w) {
    if (w->font_size > 0) {
        return w->font_size;
    }
    if (ctx != NULL && ctx->theme.font_size > 0) {
        return ctx->theme.font_size;
    }
    return 16;
}

SOL_PRIVATE sol_font_t *sol__ui_font(const sol_ui_ctx_t *ctx, const sol_widget_t *w) {
    if (w->font != NULL) {
        return w->font;
    }
    return (ctx != NULL) ? ctx->font : NULL;
}

SOL_PRIVATE int32_t sol__ui_radius(const sol_ui_ctx_t *ctx, const sol_widget_t *w) {
    return (w->radius >= 0) ? w->radius : ctx->theme.radius;
}

SOL_PRIVATE void sol__ui_label_measure(sol_node_t *node, int32_t avail_w, int32_t avail_h,
                                       int32_t *out_w, int32_t *out_h) {
    sol_widget_t *w = (sol_widget_t *)node;
    (void)avail_h;

    if (w->font != NULL && w->text != NULL) {
        sol_text_style_t st = sol_text_style_default(SOL_COLOR_WHITE);
        sol_text_metrics_t m;
        st.px_height = (w->font_size > 0) ? w->font_size : 16;
        st.flags = w->text_flags;
        sol_text_measure(w->font, w->text, (size_t)-1, &st,
                         (avail_w > 0 && w->text_wrap != SOL_WRAP_NONE) ? avail_w : 0, w->text_wrap,
                         &m);
        *out_w = m.width;
        *out_h = m.height;
    } else {
        *out_w = 0;
        *out_h = 16;
    }
}

SOL_PRIVATE void sol__ui_button_measure(sol_node_t *node, int32_t avail_w, int32_t avail_h,
                                        int32_t *out_w, int32_t *out_h) {
    sol_widget_t *w = (sol_widget_t *)node;
    int32_t tw = 40;
    int32_t th = 16;
    (void)avail_w;
    (void)avail_h;

    if (w->font != NULL && w->text != NULL) {
        sol_text_style_t st = sol_text_style_default(SOL_COLOR_WHITE);
        sol_text_metrics_t m;
        st.px_height = (w->font_size > 0) ? w->font_size : 16;
        sol_text_measure(w->font, w->text, (size_t)-1, &st, 0, SOL_WRAP_NONE, &m);
        tw = m.width;
        th = m.height;
    }
    *out_w = tw + 24;
    *out_h = SOL_MAX(30, th + 14);
}

SOL_PRIVATE void sol__ui_toggle_measure(sol_node_t *node, int32_t avail_w, int32_t avail_h,
                                        int32_t *out_w, int32_t *out_h) {
    sol_widget_t *w = (sol_widget_t *)node;
    int32_t ctrl_w = (w->kind == SOL_WIDGET_TOGGLE) ? 42 : 22;
    int32_t tw = 0;
    int32_t th = 22;
    (void)avail_w;
    (void)avail_h;

    if (w->font != NULL && w->text != NULL && w->text[0] != '\0') {
        sol_text_style_t st = sol_text_style_default(SOL_COLOR_WHITE);
        sol_text_metrics_t m;
        st.px_height = (w->font_size > 0) ? w->font_size : 16;
        sol_text_measure(w->font, w->text, (size_t)-1, &st, 0, SOL_WRAP_NONE, &m);
        tw = 8 + m.width;
        th = SOL_MAX(22, m.height);
    }
    *out_w = ctrl_w + tw;
    *out_h = th;
}

/* ============================================================================
 * Widget Initializers
 * ============================================================================ */

SOL_PRIVATE void sol__ui_base_init(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                                   sol_widget_kind_t kind) {
    SOL_MEMSET(w, 0, sizeof(*w));
    sol_node_init(&w->node);
    w->kind = kind;
    w->font = (ctx != NULL) ? ctx->font : NULL;
    w->font_size = (ctx != NULL) ? ctx->theme.font_size : 16;
    w->radius = -1;
    w->border_px = 1;
    w->node.user_data = w;
    if (parent != NULL) {
        sol_node_add_child(&parent->node, &w->node);
    }
}

void sol_ui_init(sol_ui_ctx_t *ctx, sol_font_t *font, const sol_theme_t *theme) {
    if (ctx == NULL) {
        return;
    }
    SOL_MEMSET(ctx, 0, sizeof(*ctx));
    ctx->font = font;
    ctx->theme = (theme != NULL) ? *theme : sol_theme_dark();
}

void sol_ui_box(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_BOX);
    w->node.style.pad = SOL_PAD_ALL(12);
    w->node.style.gap = 8;
}

void sol_ui_label(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *text) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_LABEL);
    w->text = text;
    w->text_wrap = SOL_WRAP_WORD;
    w->node.measure = sol__ui_label_measure;
}

void sol_ui_button(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *label) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_BUTTON);
    w->text = label;
    w->text_align = SOL_ALIGN_CENTER;
    w->node.measure = sol__ui_button_measure;
}

void sol_ui_checkbox(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *label,
                     bool checked) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_CHECKBOX);
    w->text = label;
    w->checked = checked;
    w->anim_t = checked ? 255u : 0u;
    w->node.measure = sol__ui_toggle_measure;
}

void sol_ui_toggle(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *label,
                   bool checked) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_TOGGLE);
    w->text = label;
    w->checked = checked;
    w->anim_t = checked ? 255u : 0u;
    w->node.measure = sol__ui_toggle_measure;
}

void sol_ui_slider(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, int32_t min_val,
                   int32_t max_val, int32_t value) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_SLIDER);
    w->min_val = min_val;
    w->max_val = (max_val > min_val) ? max_val : (min_val + 100);
    w->value = (value < w->min_val) ? w->min_val : ((value > w->max_val) ? w->max_val : value);
    w->node.style.height = SOL_PX(24);
    w->node.style.min_w = 100;
}

void sol_ui_progress(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, int32_t min_val,
                     int32_t max_val, int32_t value) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_PROGRESS);
    w->min_val = min_val;
    w->max_val = (max_val > min_val) ? max_val : (min_val + 100);
    w->value = (value < w->min_val) ? w->min_val : ((value > w->max_val) ? w->max_val : value);
    w->node.style.height = SOL_PX(16);
    w->node.style.min_w = 100;
}

void sol_ui_input(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, char *buf, size_t cap,
                  const char *placeholder) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_TEXT_INPUT);
    w->input_buf = buf;
    w->input_cap = cap;
    w->placeholder = placeholder;
    if (buf != NULL && cap > 0u) {
        size_t len = sol__ui_strlen(buf);
        if (len >= cap) {
            len = cap - 1u;
            buf[len] = '\0';
        }
        w->input_len = len;
        w->cursor_byte = len;
    }
    w->node.style.height = SOL_PX(34);
    w->node.style.min_w = 120;
}

void sol_ui_scroll(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_SCROLL);
    w->node.style.pad = SOL_PAD(8, 16, 8, 8);
    w->node.style.gap = 6;
}

void sol_ui_window(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *title,
                   sol_rect_t initial_rect) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_WINDOW);
    w->text = title;
    w->has_shadow = true;
    w->resizable = true;
    w->node.style.floating = true;
    w->node.style.float_x = initial_rect.x;
    w->node.style.float_y = initial_rect.y;
    w->node.style.width = SOL_PX(initial_rect.w);
    w->node.style.height = SOL_PX(initial_rect.h);
    w->node.style.pad = SOL_PAD(SOL__UI_TITLE_H + 10, 12, 12, 12);
    w->node.style.gap = 8;
}

void sol_ui_separator(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_SEPARATOR);
    w->node.style.height = SOL_PX(5);
    w->node.style.width = SOL_GROW(1);
}

SOL_PRIVATE void sol__ui_ws_measure(sol_node_t *node, int32_t avail_w, int32_t avail_h,
                                    int32_t *out_w, int32_t *out_h) {
    sol_widget_t *w = (sol_widget_t *)node;
    int32_t cnt = (w->ws_count > 0) ? w->ws_count : 1;
    (void)avail_w;
    (void)avail_h;
    *out_w = cnt * 24 + 8;
    *out_h = 28;
}

void sol_ui_menu(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, int32_t x, int32_t y,
                 int32_t width) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_MENU);
    w->has_shadow = true;
    w->blur_radius = 6;
    w->node.style.floating = true;
    w->node.style.float_x = x;
    w->node.style.float_y = y;
    w->node.style.width = SOL_PX((width > 40) ? width : 160);
    w->node.style.pad = SOL_PAD_ALL(6);
    w->node.style.gap = 4;
    w->node.style.cross_align = SOL_CROSS_STRETCH;
}

void sol_ui_dock(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, sol_layout_dir_t dir) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_DOCK);
    w->has_shadow = true;
    w->blur_radius = 10;
    w->node.style.dir = dir;
    w->node.style.pad = SOL_PAD_ALL(6);
    w->node.style.gap = 6;
    w->node.style.cross_align = SOL_CROSS_CENTER;
}

void sol_ui_workspaces(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, int32_t count,
                       int32_t active_ws) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_WORKSPACES);
    w->ws_count = (count > 0 && count <= 16) ? count : 4;
    w->active_ws = (active_ws >= 0 && active_ws < w->ws_count) ? active_ws : 0;
    w->occupied_mask = 1u << (uint32_t)w->active_ws;
    w->node.measure = sol__ui_ws_measure;
}

void sol_ui_tray_icon(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                      const sol_surface_t *icon, const char *tooltip) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_TRAY_ICON);
    w->icon = icon;
    w->tooltip = tooltip;
    w->node.style.width = SOL_PX(28);
    w->node.style.height = SOL_PX(28);
}

void sol_ui_set_clipboard(sol_ui_ctx_t *ctx, sol_clipboard_get_fn get_fn,
                          sol_clipboard_set_fn set_fn, void *user_data) {
    if (ctx == NULL) {
        return;
    }
    ctx->clipboard_get = get_fn;
    ctx->clipboard_set = set_fn;
    ctx->clipboard_user = user_data;
}

SOL_PRIVATE void sol__ui_tabs_measure(sol_node_t *node, int32_t avail_w, int32_t avail_h,
                                      int32_t *out_w, int32_t *out_h) {
    sol_widget_t *w = (sol_widget_t *)node;
    int32_t cnt = (w->tab_count > 0) ? w->tab_count : 1;
    (void)avail_w;
    (void)avail_h;
    *out_w = cnt * 84;
    *out_h = 32;
}

void sol_ui_radio(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *label,
                  int32_t group_id, bool checked) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_RADIO);
    w->text = label;
    w->group_id = group_id;
    w->checked = checked;
    w->anim_t = checked ? 255u : 0u;
    w->node.measure = sol__ui_toggle_measure;
}

void sol_ui_tabs(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                 const char *const *labels, int32_t count, int32_t active_tab) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_TABS);
    w->tab_labels = labels;
    w->tab_count = (count > 0) ? count : 1;
    w->active_tab = (active_tab >= 0 && active_tab < w->tab_count) ? active_tab : 0;
    w->node.measure = sol__ui_tabs_measure;
}

void sol_ui_modal(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *title,
                  int32_t width, int32_t height) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_MODAL);
    w->text = title;
    w->has_shadow = true;
    w->blur_radius = 8;
    w->close_on_backdrop = true;
    w->node.style.floating = true;
    w->node.style.width = SOL_PX((width > 160) ? width : 320);
    w->node.style.height = SOL_PX((height > 100) ? height : 180);
    w->node.style.pad = SOL_PAD(SOL__UI_TITLE_H + 12, 14, 14, 14);
    w->node.style.gap = 8;
}

void sol_ui_canvas(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                   sol_widget_draw_fn on_draw, void *user_data) {
    if (w == NULL) {
        return;
    }
    sol__ui_base_init(ctx, w, parent, SOL_WIDGET_CANVAS);
    w->on_draw = on_draw;
    w->draw_user = user_data;
    w->border_px = 0;
}

/* ============================================================================
 * Scroll Shift & Tree Traversal
 * ============================================================================ */

SOL_PRIVATE void sol__ui_shift_subtree(sol_node_t *node, int32_t dx, int32_t dy, int depth) {
    sol_node_t *ch;
    if (node == NULL || depth >= SOL__UI_MAX_DEPTH) {
        return;
    }
    node->rect.x += dx;
    node->rect.y += dy;
    node->content_rect.x += dx;
    node->content_rect.y += dy;
    for (ch = node->first_child; ch != NULL; ch = ch->next_sibling) {
        sol__ui_shift_subtree(ch, dx, dy, depth + 1);
    }
}

SOL_PRIVATE void sol__ui_prepare_tree(sol_ui_ctx_t *ctx, sol_widget_t *w, int depth) {
    sol_node_t *ch;
    if (w == NULL || w->node.style.hidden || depth >= SOL__UI_MAX_DEPTH) {
        return;
    }
    w->clicked = false;
    w->changed = false;
    w->submitted = false;
    w->hovered = false;
    w->pressed = false;
    w->focused = (ctx->focused == w);
    if (w->font == NULL) {
        w->font = ctx->font;
    }

    for (ch = w->node.first_child; ch != NULL; ch = ch->next_sibling) {
        sol__ui_prepare_tree(ctx, (sol_widget_t *)ch, depth + 1);
    }
}

SOL_PRIVATE void sol__ui_apply_scrolls(sol_widget_t *w, int depth) {
    sol_node_t *ch;
    if (w == NULL || w->node.style.hidden || depth >= SOL__UI_MAX_DEPTH) {
        return;
    }

    for (ch = w->node.first_child; ch != NULL; ch = ch->next_sibling) {
        sol__ui_apply_scrolls((sol_widget_t *)ch, depth + 1);
    }

    if (w->kind == SOL_WIDGET_SCROLL) {
        int32_t max_bottom = w->node.content_rect.y;
        int32_t max_scroll;
        for (ch = w->node.first_child; ch != NULL; ch = ch->next_sibling) {
            if (!ch->style.hidden && !ch->style.floating) {
                int32_t b = ch->rect.y + ch->rect.h;
                if (b > max_bottom) {
                    max_bottom = b;
                }
            }
        }
        w->content_h = max_bottom - w->node.content_rect.y;
        max_scroll = w->content_h - w->node.content_rect.h;
        if (max_scroll < 0) {
            max_scroll = 0;
        }
        if (w->scroll_y < 0) {
            w->scroll_y = 0;
        } else if (w->scroll_y > max_scroll) {
            w->scroll_y = max_scroll;
        }

        if (w->scroll_y > 0) {
            for (ch = w->node.first_child; ch != NULL; ch = ch->next_sibling) {
                if (!ch->style.hidden && !ch->style.floating) {
                    sol__ui_shift_subtree(ch, 0, -w->scroll_y, 0);
                }
            }
        }
    }
}

SOL_PRIVATE bool sol__ui_scroll_geom(const sol_widget_t *w, sol_rect_t *out_track,
                                     sol_rect_t *out_thumb, int32_t *out_max_scroll) {
    sol_rect_t r = w->node.rect;
    sol_rect_t cr = w->node.content_rect;
    int32_t max_s;
    int32_t thumb_h;
    int32_t thumb_y;

    if (w->kind != SOL_WIDGET_SCROLL || w->content_h <= cr.h || cr.h <= 8) {
        return false;
    }
    max_s = w->content_h - cr.h;
    thumb_h = SOL_MAX(20, (int32_t)(((int64_t)cr.h * cr.h) / w->content_h));
    if (thumb_h > cr.h) {
        thumb_h = cr.h;
    }
    thumb_y = cr.y + (int32_t)(((int64_t)(cr.h - thumb_h) * w->scroll_y) / SOL_MAX(1, max_s));

    if (out_track != NULL) {
        *out_track = SOL_RECT(r.x + r.w - 14, cr.y, 14, cr.h);
    }
    if (out_thumb != NULL) {
        *out_thumb = SOL_RECT(r.x + r.w - 14, thumb_y, 14, thumb_h);
    }
    if (out_max_scroll != NULL) {
        *out_max_scroll = max_s;
    }
    return true;
}

SOL_PRIVATE void sol__ui_scroll_set(sol_widget_t *w, int32_t new_scroll_y) {
    int32_t max_s = w->content_h - w->node.content_rect.h;
    int32_t old_s = w->scroll_y;
    int32_t delta;
    sol_node_t *ch;

    if (max_s < 0) {
        max_s = 0;
    }
    if (new_scroll_y < 0) {
        new_scroll_y = 0;
    } else if (new_scroll_y > max_s) {
        new_scroll_y = max_s;
    }
    if (new_scroll_y == old_s) {
        return;
    }
    w->scroll_y = new_scroll_y;
    w->changed = true;
    delta = new_scroll_y - old_s;
    for (ch = w->node.first_child; ch != NULL; ch = ch->next_sibling) {
        if (!ch->style.hidden && !ch->style.floating) {
            sol__ui_shift_subtree(ch, 0, -delta, 0);
        }
    }
}

SOL_PRIVATE void sol__ui_input_sync_scroll(const sol_ui_ctx_t *ctx, sol_widget_t *w) {
    sol_font_t *f = sol__ui_font(ctx, w);
    int32_t inner_w = SOL_MAX(1, w->node.rect.w - 16);
    sol_text_style_t st;
    sol_text_metrics_t m;
    sol_rect_t cr;
    int32_t max_sx;

    if (w->kind != SOL_WIDGET_TEXT_INPUT || w->input_buf == NULL || f == NULL ||
        w->input_len == 0u) {
        w->input_scroll_x = 0;
        return;
    }
    st = sol_text_style_default(ctx->theme.text);
    st.px_height = sol__ui_font_px(ctx, w);
    sol_text_measure(f, w->input_buf, w->input_len, &st, 0, SOL_WRAP_NONE, &m);
    max_sx = m.width + 4 - inner_w;
    if (max_sx < 0) {
        max_sx = 0;
    }
    cr = sol_text_cursor_rect(f, w->input_buf, w->input_len, &st, 0, SOL_WRAP_NONE, w->cursor_byte);
    if (cr.x - w->input_scroll_x > inner_w - 4) {
        w->input_scroll_x = cr.x - (inner_w - 4);
    } else if (cr.x - w->input_scroll_x < 0) {
        w->input_scroll_x = cr.x;
    }
    if (w->input_scroll_x < 0) {
        w->input_scroll_x = 0;
    } else if (w->input_scroll_x > max_sx) {
        w->input_scroll_x = max_sx;
    }
}

/* ============================================================================
 * Hit-Testing (Respects Scroll Clip & Floating Windows)
 * ============================================================================ */

SOL_PRIVATE sol_widget_t *sol__ui_hit_rec(sol_widget_t *w, int32_t x, int32_t y, sol_rect_t clip,
                                          int depth) {
    sol_rect_t eff;
    sol_node_t *ch;

    if (w == NULL || w->node.style.hidden ||
        ((w->kind == SOL_WIDGET_WINDOW || w->kind == SOL_WIDGET_MODAL) && w->closed) ||
        depth >= SOL__UI_MAX_DEPTH) {
        return NULL;
    }

    eff = w->node.style.floating ? w->node.rect : sol_rect_intersect(w->node.rect, clip);

    /* Floating children first (topmost Z) */
    for (ch = w->node.last_child; ch != NULL; ch = ch->prev_sibling) {
        if (ch->style.floating) {
            sol_widget_t *hit = sol__ui_hit_rec((sol_widget_t *)ch, x, y, w->node.rect, depth + 1);
            if (hit != NULL) {
                return hit;
            }
        }
    }

    /* Regular children clipped to content_rect if scroll container */
    if (eff.w > 0 && eff.h > 0 && sol_rect_contains_point(eff, x, y)) {
        sol_rect_t child_clip =
            (w->kind == SOL_WIDGET_SCROLL) ? sol_rect_intersect(eff, w->node.content_rect) : eff;
        for (ch = w->node.last_child; ch != NULL; ch = ch->prev_sibling) {
            if (!ch->style.floating) {
                sol_widget_t *hit =
                    sol__ui_hit_rec((sol_widget_t *)ch, x, y, child_clip, depth + 1);
                if (hit != NULL) {
                    return hit;
                }
            }
        }
        return w;
    }

    return NULL;
}

SOL_PRIVATE sol_widget_t *sol__ui_find_scroll_ancestor(sol_widget_t *w) {
    sol_node_t *cur = (w != NULL) ? &w->node : NULL;
    while (cur != NULL) {
        sol_widget_t *cw = (sol_widget_t *)cur;
        if (cw->kind == SOL_WIDGET_SCROLL) {
            return cw;
        }
        cur = cur->parent;
    }
    return NULL;
}

/* ============================================================================
 * UTF-8 TextInput Editing Helpers
 * ============================================================================ */

SOL_PRIVATE size_t sol__ui_utf8_prev(const char *buf, size_t pos) {
    if (pos == 0u) {
        return 0u;
    }
    pos--;
    while (pos > 0u && (((uint8_t)buf[pos]) & 0xC0u) == 0x80u) {
        pos--;
    }
    return pos;
}

SOL_PRIVATE size_t sol__ui_utf8_next(const char *buf, size_t len, size_t pos) {
    if (pos >= len) {
        return len;
    }
    pos++;
    while (pos < len && (((uint8_t)buf[pos]) & 0xC0u) == 0x80u) {
        pos++;
    }
    return pos;
}

SOL_PRIVATE void sol__ui_input_delete_range(sol_widget_t *w, size_t a, size_t b) {
    if (a >= b || b > w->input_len) {
        return;
    }
    SOL_MEMMOVE(w->input_buf + a, w->input_buf + b, w->input_len - b + 1u);
    w->input_len -= (b - a);
    w->cursor_byte = a;
    w->sel_anchor = a;
    w->sel_active = a;
    w->changed = true;
}

SOL_PRIVATE void sol__ui_input_insert(sol_widget_t *w, const char *ins, size_t ins_len) {
    size_t s0;
    size_t s1;
    if (w->input_buf == NULL || w->input_cap <= 1u || ins == NULL || ins_len == 0u) {
        return;
    }
    s0 = SOL_MIN(w->sel_anchor, w->sel_active);
    s1 = SOL_MAX(w->sel_anchor, w->sel_active);
    if (s0 < s1) {
        sol__ui_input_delete_range(w, s0, s1);
    }
    if (w->input_len + ins_len >= w->input_cap) {
        return;
    }
    SOL_MEMMOVE(w->input_buf + w->cursor_byte + ins_len, w->input_buf + w->cursor_byte,
                w->input_len - w->cursor_byte + 1u);
    SOL_MEMCPY(w->input_buf + w->cursor_byte, ins, ins_len);
    w->input_len += ins_len;
    w->cursor_byte += ins_len;
    w->sel_anchor = w->cursor_byte;
    w->sel_active = w->cursor_byte;
    w->changed = true;
}

SOL_PRIVATE void sol__ui_update_slider_from_x(sol_widget_t *w, int32_t mx) {
    sol_rect_t r = w->node.rect;
    int32_t pad = 8;
    int32_t track_x = r.x + pad;
    int32_t track_w = SOL_MAX(1, r.w - pad * 2);
    int32_t rel = mx - track_x;
    int64_t span = (int64_t)w->max_val - (int64_t)w->min_val;
    int32_t new_val;

    if (rel < 0) {
        rel = 0;
    } else if (rel > track_w) {
        rel = track_w;
    }
    new_val = (int32_t)((int64_t)w->min_val + (span * (int64_t)rel + track_w / 2) / track_w);
    if (new_val != w->value) {
        w->value = new_val;
        w->changed = true;
    }
}

SOL_PRIVATE void sol__ui_step_anims(sol_widget_t *w, uint32_t dt_ms, int depth) {
    sol_node_t *ch;
    if (w == NULL || depth >= SOL__UI_MAX_DEPTH) {
        return;
    }
    if (w->kind == SOL_WIDGET_TOGGLE || w->kind == SOL_WIDGET_CHECKBOX ||
        w->kind == SOL_WIDGET_RADIO) {
        uint8_t target = w->checked ? 255u : 0u;
        uint32_t step = (dt_ms * 2220u + 500u) / 1000u;
        if (step < 1u && dt_ms > 0u) {
            step = 1u;
        }
        if (step > 255u) {
            step = 255u;
        }
        if (w->anim_t < target) {
            uint32_t nv = (uint32_t)w->anim_t + step;
            w->anim_t = (nv > 255u) ? 255u : (uint8_t)nv;
        } else if (w->anim_t > target) {
            w->anim_t = (w->anim_t < step) ? 0u : (uint8_t)((uint32_t)w->anim_t - step);
        }
    }
    for (ch = w->node.first_child; ch != NULL; ch = ch->next_sibling) {
        sol__ui_step_anims((sol_widget_t *)ch, dt_ms, depth + 1);
    }
}

/* ============================================================================
 * UI Event Dispatch & Step
 * ============================================================================ */

SOL_PRIVATE bool sol__ui_inside_menu(sol_widget_t *w) {
    sol_node_t *cur = (w != NULL) ? &w->node : NULL;
    while (cur != NULL) {
        if (((sol_widget_t *)cur)->kind == SOL_WIDGET_MENU) {
            return true;
        }
        cur = cur->parent;
    }
    return false;
}

SOL_PRIVATE void sol__ui_dismiss_menus(sol_widget_t *w, int depth) {
    sol_node_t *ch;
    if (w == NULL || depth >= SOL__UI_MAX_DEPTH) {
        return;
    }
    if (w->kind == SOL_WIDGET_MENU) {
        w->node.style.hidden = true;
    }
    for (ch = w->node.first_child; ch != NULL; ch = ch->next_sibling) {
        sol__ui_dismiss_menus((sol_widget_t *)ch, depth + 1);
    }
}

SOL_PRIVATE void sol__ui_update_snap(sol_ui_ctx_t *ctx, sol_rect_t bounds, int32_t mx, int32_t my) {
    if (mx <= bounds.x + 14) {
        ctx->snap_zone = 1;
        ctx->snap_preview_rect =
            SOL_RECT(bounds.x + 4, bounds.y + 4, bounds.w / 2 - 6, bounds.h - 8);
    } else if (mx >= bounds.x + bounds.w - 14) {
        int32_t hw = bounds.w / 2;
        ctx->snap_zone = 2;
        ctx->snap_preview_rect =
            SOL_RECT(bounds.x + hw + 2, bounds.y + 4, bounds.w - hw - 6, bounds.h - 8);
    } else if (my <= bounds.y + 14) {
        ctx->snap_zone = 3;
        ctx->snap_preview_rect = SOL_RECT(bounds.x + 4, bounds.y + 4, bounds.w - 8, bounds.h - 8);
    } else {
        ctx->snap_zone = 0;
    }
}

SOL_PRIVATE bool sol__ui_is_word_byte(uint8_t b) {
    return (b >= '0' && b <= '9') || (b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || b == '_' ||
           b >= 0x80u;
}

SOL_PRIVATE void sol__ui_select_word(sol_widget_t *inp, size_t pos) {
    size_t a = pos;
    size_t b = pos;
    if (inp->input_buf == NULL || inp->input_len == 0u) {
        return;
    }
    if (a > inp->input_len) {
        a = inp->input_len;
        b = inp->input_len;
    }
    while (a > 0u && sol__ui_is_word_byte((uint8_t)inp->input_buf[a - 1u])) {
        a--;
    }
    while (b < inp->input_len && sol__ui_is_word_byte((uint8_t)inp->input_buf[b])) {
        b++;
    }
    inp->sel_anchor = a;
    inp->sel_active = b;
    inp->cursor_byte = b;
}

SOL_PRIVATE void sol__ui_uncheck_radio_group(sol_widget_t *w, sol_widget_t *target, int depth) {
    sol_node_t *ch;
    if (w == NULL || depth >= SOL__UI_MAX_DEPTH) {
        return;
    }
    if (w->kind == SOL_WIDGET_RADIO && w != target) {
        bool same_group = (target->group_id != 0)
                              ? (w->group_id == target->group_id)
                              : (w->node.parent == target->node.parent && w->group_id == 0);
        if (same_group) {
            w->checked = false;
        }
    }
    for (ch = w->node.first_child; ch != NULL; ch = ch->next_sibling) {
        sol__ui_uncheck_radio_group((sol_widget_t *)ch, target, depth + 1);
    }
}

SOL_PRIVATE void sol__ui_select_radio(sol_widget_t *root, sol_widget_t *target) {
    sol__ui_uncheck_radio_group(root, target, 0);
    target->checked = true;
    target->clicked = true;
    target->changed = true;
}

SOL_PRIVATE void sol__ui_center_modals(sol_widget_t *w, sol_rect_t bounds, int depth) {
    sol_node_t *ch;
    if (w == NULL || w->node.style.hidden || depth >= SOL__UI_MAX_DEPTH) {
        return;
    }
    if (w->kind == SOL_WIDGET_MODAL && !w->closed) {
        int32_t px = (w->node.parent != NULL && w->node.parent->rect.w > 0) ? w->node.parent->rect.x
                                                                            : bounds.x;
        int32_t py = (w->node.parent != NULL && w->node.parent->rect.h > 0) ? w->node.parent->rect.y
                                                                            : bounds.y;
        int32_t mw = w->node.style.width.val;
        int32_t mh = w->node.style.height.val;
        w->node.style.float_x = (bounds.x + (bounds.w - mw) / 2) - px;
        w->node.style.float_y = (bounds.y + (bounds.h - mh) / 2) - py;
    }
    for (ch = w->node.first_child; ch != NULL; ch = ch->next_sibling) {
        sol__ui_center_modals((sol_widget_t *)ch, bounds, depth + 1);
    }
}

SOL_PRIVATE sol_widget_t *sol__ui_find_top_modal(sol_widget_t *w, int depth) {
    sol_node_t *ch;
    sol_widget_t *found = NULL;
    if (w == NULL || w->node.style.hidden || depth >= SOL__UI_MAX_DEPTH) {
        return NULL;
    }
    if (w->kind == SOL_WIDGET_MODAL && !w->closed) {
        found = w;
    }
    for (ch = w->node.first_child; ch != NULL; ch = ch->next_sibling) {
        sol_widget_t *sub = sol__ui_find_top_modal((sol_widget_t *)ch, depth + 1);
        if (sub != NULL) {
            found = sub;
        }
    }
    return found;
}

SOL_PRIVATE bool sol__ui_is_focusable(const sol_widget_t *w) {
    if (w->disabled || w->node.style.hidden) {
        return false;
    }
    return w->kind == SOL_WIDGET_BUTTON || w->kind == SOL_WIDGET_CHECKBOX ||
           w->kind == SOL_WIDGET_TOGGLE || w->kind == SOL_WIDGET_RADIO ||
           w->kind == SOL_WIDGET_SLIDER || w->kind == SOL_WIDGET_TEXT_INPUT ||
           w->kind == SOL_WIDGET_TABS || w->kind == SOL_WIDGET_WORKSPACES;
}

SOL_PRIVATE void sol__ui_collect_focusable(sol_widget_t *w, sol_widget_t **list, int32_t *count,
                                           int32_t max_cnt, int depth) {
    sol_node_t *ch;
    if (w == NULL || w->node.style.hidden ||
        ((w->kind == SOL_WIDGET_WINDOW || w->kind == SOL_WIDGET_MODAL) && w->closed) ||
        depth >= SOL__UI_MAX_DEPTH || *count >= max_cnt) {
        return;
    }
    if (sol__ui_is_focusable(w)) {
        list[(*count)++] = w;
    }
    for (ch = w->node.first_child; ch != NULL; ch = ch->next_sibling) {
        sol__ui_collect_focusable((sol_widget_t *)ch, list, count, max_cnt, depth + 1);
    }
}

SOL_PRIVATE sol_widget_t *sol__ui_step_focus(sol_widget_t *scope, const sol_widget_t *cur,
                                             bool reverse) {
    sol_widget_t *list[128];
    int32_t count = 0;
    int32_t i;
    int32_t cur_idx = -1;

    sol__ui_collect_focusable(scope, list, &count, 128, 0);
    if (count == 0) {
        return NULL;
    }
    for (i = 0; i < count; ++i) {
        if (list[i] == cur) {
            cur_idx = i;
            break;
        }
    }
    if (cur_idx < 0) {
        return reverse ? list[count - 1] : list[0];
    }
    if (reverse) {
        return list[(cur_idx + count - 1) % count];
    }
    return list[(cur_idx + 1) % count];
}

void sol_ui_step(sol_ui_ctx_t *ctx, sol_widget_t *root, sol_rect_t bounds,
                 const sol_input_t *input) {
    sol_widget_t *top_modal;
    sol_widget_t *hit;
    bool l_down;
    bool l_pressed;
    bool l_released;
    uint32_t dt_ms = 16u;

    if (ctx == NULL || root == NULL) {
        return;
    }

    ctx->root_bounds = bounds;
    sol__ui_prepare_tree(ctx, root, 0);
    sol__ui_center_modals(root, bounds, 0);
    sol_layout_compute(&root->node, bounds);
    sol__ui_apply_scrolls(root, 0);

    if (input == NULL) {
        return;
    }
    if (input->now_ms > 0u && ctx->now_ms > 0u && input->now_ms >= ctx->now_ms) {
        uint64_t diff_ms = input->now_ms - ctx->now_ms;
        dt_ms = (diff_ms > 100u) ? 100u : (uint32_t)diff_ms;
    }
    ctx->now_ms = input->now_ms;

    l_down = (input->mouse_down & SOL_BTN_LEFT) != 0u;
    l_pressed = (input->mouse_pressed & SOL_BTN_LEFT) != 0u;
    l_released = (input->mouse_released & SOL_BTN_LEFT) != 0u;

    top_modal = sol__ui_find_top_modal(root, 0);
    hit = sol__ui_hit_rec((top_modal != NULL) ? top_modal : root, input->mouse_x, input->mouse_y,
                          bounds, 0);
    ctx->hot = hit;
    if (hit != ctx->prev_hot) {
        ctx->prev_hot = hit;
        ctx->hover_since_ms = input->now_ms;
    }
    if (hit != NULL && !hit->disabled) {
        hit->hovered = true;
    }

    if (input->wheel_y != 0 && hit != NULL) {
        sol_widget_t *sc = sol__ui_find_scroll_ancestor(hit);
        if (sc != NULL) {
            sol__ui_scroll_set(sc, sc->scroll_y - input->wheel_y * 28);
        }
    }

    if (l_pressed) {
        int32_t dx = input->mouse_x - ctx->last_click_x;
        int32_t dy = input->mouse_y - ctx->last_click_y;
        if (dx < 0) {
            dx = -dx;
        }
        if (dy < 0) {
            dy = -dy;
        }
        if (input->now_ms > 0u && ctx->last_click_ms > 0u &&
            (input->now_ms - ctx->last_click_ms) <= 420u && dx <= 6 && dy <= 6) {
            ctx->click_streak = (ctx->click_streak < 3u) ? (uint8_t)(ctx->click_streak + 1u) : 1u;
        } else {
            ctx->click_streak = 1u;
        }
        ctx->last_click_ms = input->now_ms;
        ctx->last_click_x = input->mouse_x;
        ctx->last_click_y = input->mouse_y;

        if (top_modal != NULL && hit == NULL) {
            if (top_modal->close_on_backdrop) {
                top_modal->closed = true;
                top_modal->clicked = true;
            }
            ctx->active = NULL;
            ctx->focused = NULL;
        } else {
            if (!sol__ui_inside_menu(hit)) {
                sol__ui_dismiss_menus(root, 0);
            }
            ctx->active = (hit != NULL && !hit->disabled) ? hit : NULL;
            ctx->focused = ctx->active;

            if (ctx->active != NULL) {
                sol_widget_t *act = ctx->active;
                act->focused = true;
                if (act->kind == SOL_WIDGET_SLIDER) {
                    sol__ui_update_slider_from_x(act, input->mouse_x);
                } else if (act->kind == SOL_WIDGET_SCROLL) {
                    sol_rect_t track;
                    sol_rect_t thumb;
                    int32_t max_s = 0;
                    if (sol__ui_scroll_geom(act, &track, &thumb, &max_s) &&
                        sol_rect_contains_point(track, input->mouse_x, input->mouse_y)) {
                        act->sb_dragging = true;
                        if (sol_rect_contains_point(thumb, input->mouse_x, input->mouse_y)) {
                            act->sb_drag_off_y = input->mouse_y - thumb.y;
                        } else {
                            int32_t travel = SOL_MAX(1, track.h - thumb.h);
                            int32_t rel = input->mouse_y - track.y - (thumb.h / 2);
                            if (rel < 0) {
                                rel = 0;
                            } else if (rel > travel) {
                                rel = travel;
                            }
                            act->sb_drag_off_y = thumb.h / 2;
                            sol__ui_scroll_set(act, (int32_t)(((int64_t)rel * max_s) / travel));
                        }
                    }
                } else if (act->kind == SOL_WIDGET_TEXT_INPUT && act->input_buf != NULL) {
                    sol_font_t *f = sol__ui_font(ctx, act);
                    if (f != NULL) {
                        sol_text_style_t tst = sol_text_style_default(ctx->theme.text);
                        tst.px_height = sol__ui_font_px(ctx, act);
                        size_t idx = sol_text_hit_test(
                            f, act->input_buf, act->input_len, &tst, 0, SOL_WRAP_NONE,
                            (input->mouse_x - (act->node.rect.x + 8)) + act->input_scroll_x,
                            input->mouse_y - (act->node.rect.y + 6));
                        if (ctx->click_streak == 2u) {
                            sol__ui_select_word(act, idx);
                        } else if (ctx->click_streak >= 3u) {
                            act->sel_anchor = 0u;
                            act->sel_active = act->input_len;
                            act->cursor_byte = act->input_len;
                        } else {
                            act->cursor_byte = idx;
                            act->sel_anchor = idx;
                            act->sel_active = idx;
                        }
                    }
                } else if (act->kind == SOL_WIDGET_WORKSPACES) {
                    int32_t cnt = (act->ws_count > 0) ? act->ws_count : 1;
                    int32_t pill = (input->mouse_x - (act->node.rect.x + 4)) / 24;
                    if (pill >= 0 && pill < cnt && pill != act->active_ws) {
                        act->active_ws = pill;
                        act->occupied_mask |= 1u << (uint32_t)pill;
                        act->changed = true;
                        act->clicked = true;
                    }
                } else if (act->kind == SOL_WIDGET_TABS) {
                    int32_t cnt = (act->tab_count > 0) ? act->tab_count : 1;
                    int32_t tab_w = SOL_MAX(1, act->node.rect.w / cnt);
                    int32_t tidx = (input->mouse_x - act->node.rect.x) / tab_w;
                    if (tidx >= 0 && tidx < cnt && tidx != act->active_tab) {
                        act->active_tab = tidx;
                        act->changed = true;
                        act->clicked = true;
                    }
                } else if (act->kind == SOL_WIDGET_WINDOW || act->kind == SOL_WIDGET_MODAL) {
                    sol_rect_t r = act->node.rect;
                    sol_rect_t close_r = SOL_RECT(r.x + r.w - 28, r.y + 6, 20, 20);
                    bool on_right = (act->kind == SOL_WIDGET_WINDOW) && act->resizable &&
                                    (input->mouse_x >= r.x + r.w - 8);
                    bool on_bot = (act->kind == SOL_WIDGET_WINDOW) && act->resizable &&
                                  (input->mouse_y >= r.y + r.h - 8);

                    if (sol_rect_contains_point(close_r, input->mouse_x, input->mouse_y)) {
                        act->closed = true;
                        act->clicked = true;
                    } else if (on_right || on_bot) {
                        act->resizing = true;
                        act->resize_mask = (uint8_t)((on_right ? 1u : 0u) | (on_bot ? 2u : 0u));
                        act->drag_off_x = input->mouse_x - r.w;
                        act->drag_off_y = input->mouse_y - r.h;
                    } else if (act->kind == SOL_WIDGET_WINDOW && input->mouse_y >= r.y &&
                               input->mouse_y <= r.y + SOL__UI_TITLE_H) {
                        act->dragging = true;
                        act->drag_off_x = input->mouse_x - r.x;
                        act->drag_off_y = input->mouse_y - r.y;
                    }
                }
            }
        }
    }

    if (l_down && ctx->active != NULL && !ctx->active->disabled) {
        sol_widget_t *act = ctx->active;
        act->pressed = true;
        if (act->kind == SOL_WIDGET_SLIDER) {
            sol__ui_update_slider_from_x(act, input->mouse_x);
        } else if (act->kind == SOL_WIDGET_SCROLL && act->sb_dragging) {
            sol_rect_t track;
            sol_rect_t thumb;
            int32_t max_s = 0;
            if (sol__ui_scroll_geom(act, &track, &thumb, &max_s)) {
                int32_t travel = SOL_MAX(1, track.h - thumb.h);
                int32_t rel = (input->mouse_y - act->sb_drag_off_y) - track.y;
                if (rel < 0) {
                    rel = 0;
                } else if (rel > travel) {
                    rel = travel;
                }
                sol__ui_scroll_set(act, (int32_t)(((int64_t)rel * max_s) / travel));
            }
        } else if (act->kind == SOL_WIDGET_TEXT_INPUT && act->input_buf != NULL &&
                   ctx->click_streak == 1u) {
            sol_font_t *f = sol__ui_font(ctx, act);
            if (f != NULL) {
                sol_text_style_t tst = sol_text_style_default(ctx->theme.text);
                tst.px_height = sol__ui_font_px(ctx, act);
                size_t idx = sol_text_hit_test(
                    f, act->input_buf, act->input_len, &tst, 0, SOL_WRAP_NONE,
                    (input->mouse_x - (act->node.rect.x + 8)) + act->input_scroll_x,
                    input->mouse_y - (act->node.rect.y + 6));
                act->cursor_byte = idx;
                act->sel_active = idx;
            }
        } else if (act->kind == SOL_WIDGET_WINDOW && act->resizing) {
            if ((act->resize_mask & 1u) != 0u) {
                int32_t nw = input->mouse_x - act->drag_off_x;
                act->node.style.width = SOL_PX((nw < 120) ? 120 : nw);
            }
            if ((act->resize_mask & 2u) != 0u) {
                int32_t nh = input->mouse_y - act->drag_off_y;
                act->node.style.height = SOL_PX((nh < 80) ? 80 : nh);
            }
            sol_layout_compute(&root->node, bounds);
            sol__ui_apply_scrolls(root, 0);
        } else if (act->kind == SOL_WIDGET_WINDOW && act->dragging) {
            int32_t px = (act->node.parent != NULL) ? act->node.parent->rect.x : bounds.x;
            int32_t py = (act->node.parent != NULL) ? act->node.parent->rect.y : bounds.y;
            act->node.style.float_x = (input->mouse_x - act->drag_off_x) - px;
            act->node.style.float_y = (input->mouse_y - act->drag_off_y) - py;
            sol__ui_update_snap(ctx, bounds, input->mouse_x, input->mouse_y);
            sol_layout_compute(&root->node, bounds);
            sol__ui_apply_scrolls(root, 0);
        }
    }

    if (l_released && ctx->active != NULL) {
        sol_widget_t *act = ctx->active;
        if (act->kind == SOL_WIDGET_SCROLL) {
            act->sb_dragging = false;
        }
        if (act->kind == SOL_WIDGET_WINDOW) {
            if (act->dragging && ctx->snap_zone != 0) {
                int32_t px = (act->node.parent != NULL) ? act->node.parent->rect.x : bounds.x;
                int32_t py = (act->node.parent != NULL) ? act->node.parent->rect.y : bounds.y;
                act->node.style.float_x = ctx->snap_preview_rect.x - px;
                act->node.style.float_y = ctx->snap_preview_rect.y - py;
                act->node.style.width = SOL_PX(ctx->snap_preview_rect.w);
                act->node.style.height = SOL_PX(ctx->snap_preview_rect.h);
                sol_layout_compute(&root->node, bounds);
                sol__ui_apply_scrolls(root, 0);
            }
            act->dragging = false;
            act->resizing = false;
            ctx->snap_zone = 0;
        }
        if (hit == act && !act->disabled) {
            if (act->kind == SOL_WIDGET_BUTTON || act->kind == SOL_WIDGET_TRAY_ICON) {
                act->clicked = true;
            } else if (act->kind == SOL_WIDGET_CHECKBOX || act->kind == SOL_WIDGET_TOGGLE) {
                act->checked = !act->checked;
                act->clicked = true;
                act->changed = true;
            } else if (act->kind == SOL_WIDGET_RADIO) {
                sol__ui_select_radio(root, act);
            }
        }
        ctx->active = NULL;
    }

    /* Keyboard shortcuts: Escape closes modal, Tab moves focus */
    if (top_modal != NULL && input->key_pressed == SOL_KEY_ESCAPE) {
        top_modal->closed = true;
        top_modal->clicked = true;
        ctx->focused = NULL;
        ctx->active = NULL;
    } else if (input->key_pressed == SOL_KEY_TAB) {
        bool rev = (input->key_mods & SOL_MOD_SHIFT) != 0u;
        sol_widget_t *nxt =
            sol__ui_step_focus((top_modal != NULL) ? top_modal : root, ctx->focused, rev);
        if (ctx->focused != NULL) {
            ctx->focused->focused = false;
        }
        ctx->focused = nxt;
        if (nxt != NULL) {
            nxt->focused = true;
        }
    } else if (ctx->focused != NULL && ctx->focused->kind == SOL_WIDGET_TEXT_INPUT &&
               !ctx->focused->disabled && ctx->focused->input_buf != NULL) {
        sol_widget_t *inp = ctx->focused;
        size_t s0 = SOL_MIN(inp->sel_anchor, inp->sel_active);
        size_t s1 = SOL_MAX(inp->sel_anchor, inp->sel_active);
        bool shift = (input->key_mods & SOL_MOD_SHIFT) != 0u;
        bool ctrl = (input->key_mods & SOL_MOD_CTRL) != 0u;

        if (ctrl && input->key_pressed == SOL_KEY_A) {
            inp->sel_anchor = 0u;
            inp->sel_active = inp->input_len;
            inp->cursor_byte = inp->input_len;
        } else if (ctrl && input->key_pressed == SOL_KEY_C) {
            if (s0 < s1 && ctx->clipboard_set != NULL) {
                ctx->clipboard_set(ctx->clipboard_user, inp->input_buf + s0, s1 - s0);
            }
        } else if (ctrl && input->key_pressed == SOL_KEY_X) {
            if (s0 < s1) {
                if (ctx->clipboard_set != NULL) {
                    ctx->clipboard_set(ctx->clipboard_user, inp->input_buf + s0, s1 - s0);
                }
                sol__ui_input_delete_range(inp, s0, s1);
            }
        } else if (ctrl && input->key_pressed == SOL_KEY_V) {
            if (ctx->clipboard_get != NULL) {
                char clip_tmp[256];
                size_t got = ctx->clipboard_get(ctx->clipboard_user, clip_tmp, sizeof(clip_tmp));
                size_t clean_len = 0u;
                while (clean_len < got && clip_tmp[clean_len] != '\r' &&
                       clip_tmp[clean_len] != '\n' && clip_tmp[clean_len] != '\0') {
                    clean_len++;
                }
                if (clean_len > 0u) {
                    sol__ui_input_insert(inp, clip_tmp, clean_len);
                }
            }
        } else if (input->key_pressed == SOL_KEY_LEFT) {
            inp->cursor_byte = sol__ui_utf8_prev(inp->input_buf, inp->cursor_byte);
            if (shift) {
                inp->sel_active = inp->cursor_byte;
            } else {
                inp->sel_anchor = inp->cursor_byte;
                inp->sel_active = inp->cursor_byte;
            }
        } else if (input->key_pressed == SOL_KEY_RIGHT) {
            inp->cursor_byte = sol__ui_utf8_next(inp->input_buf, inp->input_len, inp->cursor_byte);
            if (shift) {
                inp->sel_active = inp->cursor_byte;
            } else {
                inp->sel_anchor = inp->cursor_byte;
                inp->sel_active = inp->cursor_byte;
            }
        } else if (input->key_pressed == SOL_KEY_HOME) {
            inp->cursor_byte = 0u;
            if (!shift) {
                inp->sel_anchor = 0u;
            }
            inp->sel_active = 0u;
        } else if (input->key_pressed == SOL_KEY_END) {
            inp->cursor_byte = inp->input_len;
            if (!shift) {
                inp->sel_anchor = inp->input_len;
            }
            inp->sel_active = inp->input_len;
        } else if (input->key_pressed == SOL_KEY_BACKSPACE) {
            if (s0 < s1) {
                sol__ui_input_delete_range(inp, s0, s1);
            } else if (inp->cursor_byte > 0u) {
                size_t prev = sol__ui_utf8_prev(inp->input_buf, inp->cursor_byte);
                sol__ui_input_delete_range(inp, prev, inp->cursor_byte);
            }
        } else if (input->key_pressed == SOL_KEY_DELETE) {
            if (s0 < s1) {
                sol__ui_input_delete_range(inp, s0, s1);
            } else if (inp->cursor_byte < inp->input_len) {
                size_t nxt = sol__ui_utf8_next(inp->input_buf, inp->input_len, inp->cursor_byte);
                sol__ui_input_delete_range(inp, inp->cursor_byte, nxt);
            }
        } else if (input->key_pressed == SOL_KEY_ENTER) {
            inp->submitted = true;
        }

        if (!ctrl && input->text_len > 0u && input->text_len <= sizeof(input->text_utf8)) {
            sol__ui_input_insert(inp, input->text_utf8, (size_t)input->text_len);
        }
    } else if (ctx->focused != NULL && !ctx->focused->disabled) {
        sol_widget_t *fw = ctx->focused;
        bool activate = (input->key_pressed == SOL_KEY_ENTER) ||
                        (input->text_len == 1u && input->text_utf8[0] == ' ');
        if (activate) {
            if (fw->kind == SOL_WIDGET_BUTTON) {
                fw->clicked = true;
            } else if (fw->kind == SOL_WIDGET_CHECKBOX || fw->kind == SOL_WIDGET_TOGGLE) {
                fw->checked = !fw->checked;
                fw->clicked = true;
                fw->changed = true;
            } else if (fw->kind == SOL_WIDGET_RADIO) {
                sol__ui_select_radio(root, fw);
            }
        } else if (fw->kind == SOL_WIDGET_SLIDER &&
                   (input->key_pressed == SOL_KEY_LEFT || input->key_pressed == SOL_KEY_RIGHT)) {
            int32_t step = SOL_MAX(1, (fw->max_val - fw->min_val) / 20);
            int32_t nv = fw->value + ((input->key_pressed == SOL_KEY_RIGHT) ? step : -step);
            if (nv < fw->min_val) {
                nv = fw->min_val;
            } else if (nv > fw->max_val) {
                nv = fw->max_val;
            }
            if (nv != fw->value) {
                fw->value = nv;
                fw->changed = true;
            }
        }
    }
    if (ctx->focused != NULL && ctx->focused->kind == SOL_WIDGET_TEXT_INPUT) {
        sol__ui_input_sync_scroll(ctx, ctx->focused);
    }
    sol__ui_step_anims(root, dt_ms, 0);
    ctx->prev_mouse_x = input->mouse_x;
    ctx->prev_mouse_y = input->mouse_y;
}

/* ============================================================================
 * Tree Renderer (With Clip Stack + Deferred Floating Windows)
 * ============================================================================ */
SOL_PRIVATE void sol__ui_emit_box_shadow(sol_surface_t *surf, sol_cmd_list_t *cmds, sol_rect_t r,
                                         int32_t rad, int32_t ox, int32_t oy, int32_t blur,
                                         sol_color_t col) {
    if (cmds != NULL) {
        sol_cmd_box_shadow(cmds, r, rad, ox, oy, blur, 0, col);
    } else {
        sol_draw_box_shadow(surf, r, rad, ox, oy, blur, 0, col);
    }
}

SOL_PRIVATE void sol__ui_emit_fill_rrect(sol_surface_t *surf, sol_cmd_list_t *cmds, sol_rect_t r,
                                         sol_corner_radii_t rad, sol_color_t col) {
    if (cmds != NULL) {
        sol_cmd_fill_rounded_rect_ex(cmds, r, rad, col);
    } else {
        sol_fill_rounded_rect_ex_aa(surf, r, rad, col);
    }
}

SOL_PRIVATE void sol__ui_emit_draw_rrect(sol_surface_t *surf, sol_cmd_list_t *cmds, sol_rect_t r,
                                         int32_t rad, int32_t thk, sol_color_t col) {
    if (cmds != NULL) {
        sol_cmd_draw_rounded_rect(cmds, r, rad, thk, col);
    } else {
        sol_draw_rounded_rect_aa(surf, r, rad, thk, col);
    }
}

SOL_PRIVATE void sol__ui_emit_text(sol_surface_t *surf, sol_cmd_list_t *cmds, sol_font_t *f,
                                   sol_rect_t box, const char *txt, size_t len,
                                   const sol_text_style_t *st, sol_text_align_t align,
                                   sol_text_valign_t valign, sol_text_wrap_t wrap) {
    if (cmds != NULL) {
        sol_text_record_box(cmds, f, box, txt, len, st, align, valign, wrap);
    } else {
        sol_text_draw_box(surf, f, box, txt, len, st, align, valign, wrap);
    }
}

SOL_PRIVATE void sol__ui_emit_widget_self(const sol_ui_ctx_t *ctx, const sol_widget_t *w,
                                          sol_surface_t *surf, sol_cmd_list_t *cmds,
                                          sol_rect_t active_clip) {
    sol_rect_t r = w->node.rect;
    sol_font_t *f = sol__ui_font(ctx, w);
    int32_t rad = sol__ui_radius(ctx, w);
    int32_t px = sol__ui_font_px(ctx, w);
    const sol_theme_t *th = &ctx->theme;

    if (r.w <= 0 || r.h <= 0) {
        return;
    }

    switch (w->kind) {
    case SOL_WIDGET_BOX:
    case SOL_WIDGET_SCROLL:
    case SOL_WIDGET_MENU:
    case SOL_WIDGET_DOCK: {
        sol_color_t bg = (w->bg_color != 0u) ? w->bg_color : th->panel_bg;
        sol_color_t brd = (w->border_color != 0u) ? w->border_color : th->panel_border;
        if (w->has_shadow) {
            sol__ui_emit_box_shadow(surf, cmds, r, rad, 0, 8, 18, th->shadow);
        }
        if (w->blur_radius > 0) {
            if (cmds != NULL) {
                sol_cmd_blur_rounded(cmds, r, rad, w->blur_radius);
            } else {
                sol_blur_rounded_rect(surf, r, rad, w->blur_radius);
            }
            if (w->bg_color == 0u && SOL_COLOR_A(bg) > 180u) {
                bg = sol_color_with_alpha(bg, 175u);
            }
        }
        if (SOL_COLOR_A(bg) > 0u) {
            sol__ui_emit_fill_rrect(surf, cmds, r, SOL_CORNERS(rad, rad, rad, rad), bg);
        }
        if (w->border_px > 0 && SOL_COLOR_A(brd) > 0u) {
            sol__ui_emit_draw_rrect(surf, cmds, r, rad, w->border_px, brd);
        }
        if (w->kind == SOL_WIDGET_SCROLL) {
            sol_rect_t track;
            sol_rect_t thumb;
            if (sol__ui_scroll_geom(w, &track, &thumb, NULL)) {
                int32_t bar_w = w->sb_dragging ? 6 : 4;
                int32_t bar_x = r.x + r.w - (w->sb_dragging ? 9 : 8);
                sol_color_t thumb_col = w->sb_dragging ? th->accent_hover : th->accent;
                sol__ui_emit_fill_rrect(surf, cmds, SOL_RECT(bar_x, track.y, bar_w, track.h),
                                        SOL_CORNERS(3, 3, 3, 3), SOL_ARGB(50, 255, 255, 255));
                sol__ui_emit_fill_rrect(surf, cmds, SOL_RECT(bar_x, thumb.y, bar_w, thumb.h),
                                        SOL_CORNERS(3, 3, 3, 3), thumb_col);
            }
        }
        break;
    }

    case SOL_WIDGET_WINDOW:
    case SOL_WIDGET_MODAL: {
        sol_color_t bg = (w->bg_color != 0u) ? w->bg_color : th->panel_bg;
        sol_color_t brd = (w->border_color != 0u) ? w->border_color : th->panel_border;
        sol_rect_t title_r = SOL_RECT(r.x, r.y, r.w, SOL_MIN(SOL__UI_TITLE_H, r.h));
        sol_rect_t close_r = SOL_RECT(r.x + r.w - 26, r.y + 7, 18, 18);

        if (w->has_shadow) {
            sol__ui_emit_box_shadow(surf, cmds, r, rad, 0, 10, 22, th->shadow);
        }
        if (w->blur_radius > 0) {
            if (cmds != NULL) {
                sol_cmd_blur_rounded(cmds, r, rad, w->blur_radius);
            } else {
                sol_blur_rounded_rect(surf, r, rad, w->blur_radius);
            }
        }
        sol__ui_emit_fill_rrect(surf, cmds, r, SOL_CORNERS(rad, rad, rad, rad), bg);
        sol__ui_emit_fill_rrect(surf, cmds, title_r, SOL_CORNERS(rad, rad, 0, 0),
                                SOL_ARGB(60, 255, 255, 255));
        if (cmds != NULL) {
            sol_cmd_fill_rect(cmds, SOL_RECT(r.x + 1, r.y + title_r.h, r.w - 2, 1),
                              SOL_ARGB(45, 255, 255, 255));
        } else {
            sol_draw_hline(surf, r.x + 1, r.y + title_r.h, r.w - 2, SOL_ARGB(45, 255, 255, 255));
        }
        sol__ui_emit_draw_rrect(surf, cmds, r, rad, 1, w->focused ? th->accent : brd);

        if (cmds != NULL) {
            sol_cmd_fill_circle(cmds, close_r.x + 9, close_r.y + 9, 7, SOL_RGB(230, 80, 95));
            sol_cmd_draw_line_aa(cmds, close_r.x + 6, close_r.y + 6, close_r.x + 12, close_r.y + 12,
                                 1, SOL_COLOR_WHITE);
            sol_cmd_draw_line_aa(cmds, close_r.x + 12, close_r.y + 6, close_r.x + 6, close_r.y + 12,
                                 1, SOL_COLOR_WHITE);
        } else {
            sol_fill_circle_aa(surf, close_r.x + 9, close_r.y + 9, 7, SOL_RGB(230, 80, 95));
            sol_draw_line_aa(surf, close_r.x + 6, close_r.y + 6, close_r.x + 12, close_r.y + 12,
                             SOL_COLOR_WHITE);
            sol_draw_line_aa(surf, close_r.x + 12, close_r.y + 6, close_r.x + 6, close_r.y + 12,
                             SOL_COLOR_WHITE);
        }

        if (f != NULL && w->text != NULL) {
            sol_text_style_t st = sol_text_style_default(w->text_color ? w->text_color : th->text);
            st.px_height = px;
            st.flags = SOL_TEXT_BOLD | SOL_TEXT_ELLIPSIS;
            sol__ui_emit_text(surf, cmds, f, SOL_RECT(r.x + 12, r.y + 2, r.w - 46, title_r.h - 4),
                              w->text, (size_t)-1, &st, SOL_ALIGN_LEFT, SOL_VALIGN_MIDDLE,
                              SOL_WRAP_NONE);
        }
        if (w->resizable) {
            sol_color_t grip = SOL_ARGB(140, 255, 255, 255);
            if (cmds != NULL) {
                sol_cmd_draw_line_aa(cmds, r.x + r.w - 11, r.y + r.h - 4, r.x + r.w - 4,
                                     r.y + r.h - 11, 1, grip);
                sol_cmd_draw_line_aa(cmds, r.x + r.w - 7, r.y + r.h - 4, r.x + r.w - 4,
                                     r.y + r.h - 7, 1, grip);
            } else {
                sol_draw_line_aa(surf, r.x + r.w - 11, r.y + r.h - 4, r.x + r.w - 4, r.y + r.h - 11,
                                 grip);
                sol_draw_line_aa(surf, r.x + r.w - 7, r.y + r.h - 4, r.x + r.w - 4, r.y + r.h - 7,
                                 grip);
            }
        }
        break;
    }

    case SOL_WIDGET_LABEL:
        if (f != NULL && w->text != NULL) {
            sol_text_style_t st = sol_text_style_default(w->text_color ? w->text_color : th->text);
            st.px_height = px;
            st.flags = w->text_flags;
            sol__ui_emit_text(surf, cmds, f, r, w->text, (size_t)-1, &st, w->text_align,
                              SOL_VALIGN_TOP, w->text_wrap);
        }
        break;

    case SOL_WIDGET_BUTTON: {
        sol_color_t bg;
        if (w->bg_color != 0u) {
            bg = w->bg_color;
        } else if (w->primary) {
            bg = w->pressed ? th->accent_press : (w->hovered ? th->accent_hover : th->accent);
        } else {
            bg = w->pressed ? th->widget_press : (w->hovered ? th->widget_hover : th->widget_bg);
        }
        if (w->disabled) {
            bg = sol_color_with_alpha(bg, 110u);
        }
        sol__ui_emit_fill_rrect(surf, cmds, r, SOL_CORNERS(rad, rad, rad, rad), bg);
        sol__ui_emit_draw_rrect(surf, cmds, r, rad, 1,
                                w->focused ? th->accent : SOL_ARGB(60, 255, 255, 255));
        if (f != NULL && w->text != NULL) {
            sol_text_style_t st = sol_text_style_default(
                w->text_color ? w->text_color : (w->primary ? SOL_COLOR_WHITE : th->text));
            st.px_height = px;
            st.flags = w->text_flags | SOL_TEXT_ELLIPSIS;
            sol__ui_emit_text(surf, cmds, f, SOL_RECT(r.x + 8, r.y + 2, r.w - 16, r.h - 4), w->text,
                              (size_t)-1, &st, w->text_align, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
        }
        break;
    }

    case SOL_WIDGET_CHECKBOX: {
        sol_rect_t box = SOL_RECT(r.x, r.y + (r.h - 20) / 2, 20, 20);
        sol_color_t fill = sol_color_lerp(th->input_bg, th->accent, w->anim_t);
        sol__ui_emit_fill_rrect(surf, cmds, box, SOL_CORNERS(5, 5, 5, 5), fill);
        sol__ui_emit_draw_rrect(surf, cmds, box, 5, 1,
                                w->hovered ? th->accent_hover : th->panel_border);
        if (w->anim_t > 64u) {
            sol_color_t ck = sol_color_with_alpha(SOL_COLOR_WHITE, w->anim_t);
            if (cmds != NULL) {
                sol_cmd_draw_line_aa(cmds, box.x + 4, box.y + 10, box.x + 8, box.y + 14, 2, ck);
                sol_cmd_draw_line_aa(cmds, box.x + 8, box.y + 14, box.x + 15, box.y + 6, 2, ck);
            } else {
                sol_draw_line_thick_aa(surf, box.x + 4, box.y + 10, box.x + 8, box.y + 14, 2,
                                       SOL_CAP_ROUND, ck);
                sol_draw_line_thick_aa(surf, box.x + 8, box.y + 14, box.x + 15, box.y + 6, 2,
                                       SOL_CAP_ROUND, ck);
            }
        }
        if (f != NULL && w->text != NULL) {
            sol_text_style_t st = sol_text_style_default(w->text_color ? w->text_color : th->text);
            st.px_height = px;
            sol__ui_emit_text(surf, cmds, f, SOL_RECT(r.x + 28, r.y, r.w - 28, r.h), w->text,
                              (size_t)-1, &st, SOL_ALIGN_LEFT, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
        }
        break;
    }

    case SOL_WIDGET_TOGGLE: {
        sol_rect_t track = SOL_RECT(r.x, r.y + (r.h - 22) / 2, 40, 22);
        sol_color_t fill = sol_color_lerp(th->widget_bg, th->accent, w->anim_t);
        int32_t knob_x = track.x + 11 + ((int32_t)w->anim_t * 18) / 255;
        sol__ui_emit_fill_rrect(surf, cmds, track, SOL_CORNERS(11, 11, 11, 11), fill);
        sol__ui_emit_draw_rrect(surf, cmds, track, 11, 1,
                                w->hovered ? th->accent_hover : SOL_ARGB(60, 255, 255, 255));
        if (cmds != NULL) {
            sol_cmd_fill_circle(cmds, knob_x, track.y + 11, 8, SOL_COLOR_WHITE);
        } else {
            sol_fill_circle_aa(surf, knob_x, track.y + 11, 8, SOL_COLOR_WHITE);
        }
        if (f != NULL && w->text != NULL) {
            sol_text_style_t st = sol_text_style_default(w->text_color ? w->text_color : th->text);
            st.px_height = px;
            sol__ui_emit_text(surf, cmds, f, SOL_RECT(r.x + 48, r.y, r.w - 48, r.h), w->text,
                              (size_t)-1, &st, SOL_ALIGN_LEFT, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
        }
        break;
    }

    case SOL_WIDGET_SLIDER: {
        int32_t pad = 8;
        int32_t tw = SOL_MAX(1, r.w - pad * 2);
        int64_t span = (int64_t)w->max_val - (int64_t)w->min_val;
        int32_t fill_w = (span > 0) ? (int32_t)(((int64_t)(w->value - w->min_val) * tw) / span) : 0;
        int32_t cy = r.y + r.h / 2;
        sol_color_t kcol = (w->hovered || w->pressed) ? th->accent_hover : SOL_COLOR_WHITE;
        sol__ui_emit_fill_rrect(surf, cmds, SOL_RECT(r.x + pad, cy - 3, tw, 6),
                                SOL_CORNERS(3, 3, 3, 3), th->widget_bg);
        if (fill_w > 0) {
            sol__ui_emit_fill_rrect(surf, cmds, SOL_RECT(r.x + pad, cy - 3, fill_w, 6),
                                    SOL_CORNERS(3, 3, 3, 3), th->accent);
        }
        if (cmds != NULL) {
            sol_cmd_fill_circle(cmds, r.x + pad + fill_w, cy, w->pressed ? 9 : 8, kcol);
        } else {
            sol_fill_circle_aa(surf, r.x + pad + fill_w, cy, w->pressed ? 9 : 8, kcol);
        }
        break;
    }

    case SOL_WIDGET_PROGRESS: {
        int64_t span = (int64_t)w->max_val - (int64_t)w->min_val;
        int32_t fill_w =
            (span > 0) ? (int32_t)(((int64_t)(w->value - w->min_val) * r.w) / span) : 0;
        int32_t p_rad = SOL_MIN(rad, r.h / 2);
        sol__ui_emit_fill_rrect(surf, cmds, r, SOL_CORNERS(p_rad, p_rad, p_rad, p_rad),
                                th->input_bg);
        if (fill_w > 0) {
            sol__ui_emit_fill_rrect(surf, cmds, SOL_RECT(r.x, r.y, fill_w, r.h),
                                    SOL_CORNERS(p_rad, p_rad, p_rad, p_rad),
                                    w->bg_color ? w->bg_color : th->accent);
        }
        sol__ui_emit_draw_rrect(surf, cmds, r, p_rad, 1, SOL_ARGB(55, 255, 255, 255));
        break;
    }

    case SOL_WIDGET_TEXT_INPUT: {
        sol__ui_emit_fill_rrect(surf, cmds, r, SOL_CORNERS(rad, rad, rad, rad),
                                w->bg_color ? w->bg_color : th->input_bg);
        sol__ui_emit_draw_rrect(surf, cmds, r, rad, w->focused ? 2 : 1,
                                w->focused ? th->accent
                                           : (w->hovered ? th->accent_hover : th->panel_border));
        if (f != NULL) {
            sol_rect_t inner =
                SOL_RECT(r.x + 8, r.y + 4, SOL_MAX(1, r.w - 16), SOL_MAX(1, r.h - 8));
            if (w->input_buf != NULL && w->input_len > 0u) {
                sol_text_style_t st =
                    sol_text_style_default(w->text_color ? w->text_color : th->text);
                sol_text_metrics_t m;
                sol_rect_t eff_clip = sol_rect_intersect(active_clip, inner);
                sol_rect_t prev_clip = {0, 0, 0, 0};
                int32_t ty;
                int32_t draw_x;
                int32_t draw_w;
                st.px_height = px;
                st.selection_bg = th->selection_bg;
                st.sel_start = SOL_MIN(w->sel_anchor, w->sel_active);
                st.sel_end = SOL_MAX(w->sel_anchor, w->sel_active);
                sol_text_measure(f, w->input_buf, w->input_len, &st, 0, SOL_WRAP_NONE, &m);
                ty = inner.y + (inner.h - m.height) / 2;
                draw_x = inner.x - w->input_scroll_x;
                draw_w = SOL_MAX(inner.w + w->input_scroll_x, m.width + 8);
                if (cmds != NULL) {
                    sol_cmd_set_clip(cmds, eff_clip);
                } else {
                    prev_clip = surf->clip;
                    surf->clip = eff_clip;
                }
                if (eff_clip.w > 0 && eff_clip.h > 0) {
                    sol__ui_emit_text(surf, cmds, f, SOL_RECT(draw_x, ty, draw_w, inner.h),
                                      w->input_buf, w->input_len, &st, SOL_ALIGN_LEFT,
                                      SOL_VALIGN_TOP, SOL_WRAP_NONE);
                    if (w->focused && (((ctx->now_ms / 450u) & 1u) == 0u)) {
                        sol_rect_t cr = sol_text_cursor_rect(f, w->input_buf, w->input_len, &st, 0,
                                                             SOL_WRAP_NONE, w->cursor_byte);
                        sol_rect_t caret_r = SOL_RECT(draw_x + cr.x, ty + cr.y, 2, cr.h);
                        if (cmds != NULL) {
                            sol_cmd_fill_rect(cmds, caret_r, th->accent);
                        } else {
                            sol_fill_rect(surf, caret_r, th->accent);
                        }
                    }
                }
                if (cmds != NULL) {
                    sol_cmd_set_clip(cmds, active_clip);
                } else {
                    surf->clip = prev_clip;
                }
            } else {
                if (w->placeholder != NULL) {
                    sol_text_style_t st = sol_text_style_default(th->text_muted);
                    st.px_height = px;
                    sol__ui_emit_text(surf, cmds, f, inner, w->placeholder, (size_t)-1, &st,
                                      SOL_ALIGN_LEFT, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
                }
                if (w->focused && (((ctx->now_ms / 450u) & 1u) == 0u)) {
                    sol_rect_t caret_r = SOL_RECT(inner.x, inner.y + 2, 2, SOL_MAX(8, inner.h - 4));
                    if (cmds != NULL) {
                        sol_cmd_fill_rect(cmds, caret_r, th->accent);
                    } else {
                        sol_fill_rect(surf, caret_r, th->accent);
                    }
                }
            }
        }
        break;
    }

    case SOL_WIDGET_SEPARATOR: {
        sol_color_t sc = w->border_color ? w->border_color : th->panel_border;
        if (cmds != NULL) {
            sol_cmd_fill_rect(cmds, SOL_RECT(r.x, r.y + r.h / 2, r.w, 1), sc);
        } else {
            sol_draw_hline(surf, r.x, r.y + r.h / 2, r.w, sc);
        }
        break;
    }

    case SOL_WIDGET_WORKSPACES: {
        int32_t cnt = (w->ws_count > 0) ? w->ws_count : 1;
        int32_t k;
        sol__ui_emit_fill_rrect(surf, cmds, r, SOL_CORNERS(14, 14, 14, 14),
                                w->bg_color ? w->bg_color : th->input_bg);
        sol__ui_emit_draw_rrect(surf, cmds, r, 14, 1, th->panel_border);
        for (k = 0; k < cnt; ++k) {
            sol_rect_t pill = SOL_RECT(r.x + 4 + k * 24, r.y + 3, 22, 22);
            bool active_w = (k == w->active_ws);
            bool occ = (w->occupied_mask & (1u << (uint32_t)k)) != 0u;
            if (active_w) {
                sol__ui_emit_fill_rrect(surf, cmds, pill, SOL_CORNERS(10, 10, 10, 10), th->accent);
            } else if (occ) {
                if (cmds != NULL) {
                    sol_cmd_fill_circle(cmds, pill.x + 11, pill.y + 18, 2, th->text_muted);
                } else {
                    sol_fill_circle_aa(surf, pill.x + 11, pill.y + 18, 2, th->text_muted);
                }
            }
            if (f != NULL) {
                char num_s[4];
                sol_text_style_t st =
                    sol_text_style_default(active_w ? SOL_COLOR_WHITE : th->text_muted);
                num_s[0] = (char)('1' + (k % 9));
                num_s[1] = '\0';
                st.px_height = 13;
                sol__ui_emit_text(surf, cmds, f, pill, num_s, 1u, &st, SOL_ALIGN_CENTER,
                                  SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
            }
        }
        break;
    }

    case SOL_WIDGET_TRAY_ICON: {
        sol_color_t bg =
            w->pressed ? th->widget_press : (w->hovered ? th->widget_hover : SOL_ARGB(0, 0, 0, 0));
        if (SOL_COLOR_A(bg) > 0u) {
            sol__ui_emit_fill_rrect(surf, cmds, r, SOL_CORNERS(6, 6, 6, 6), bg);
        }
        if (w->icon != NULL) {
            sol_rect_t ir = SOL_RECT(r.x + 4, r.y + 4, r.w - 8, r.h - 8);
            sol_rect_t sr = SOL_RECT(0, 0, w->icon->width, w->icon->height);
            if (cmds != NULL) {
                sol_cmd_blit(cmds, ir, w->icon, sr, SOL_COLOR_WHITE, true, SOL_BLEND_SRC_OVER,
                             (uint64_t)(uintptr_t)w->icon->pixels);
            } else {
                sol_blit_scaled(surf, ir, w->icon, sr, true, SOL_BLEND_SRC_OVER);
            }
        } else {
            sol_color_t ic = w->text_color ? w->text_color : th->text_muted;
            if (cmds != NULL) {
                sol_cmd_fill_circle(cmds, r.x + r.w / 2, r.y + r.h / 2, 6, ic);
            } else {
                sol_fill_circle_aa(surf, r.x + r.w / 2, r.y + r.h / 2, 6, ic);
            }
        }
        if (SOL_COLOR_A(w->badge_color) > 0u) {
            if (cmds != NULL) {
                sol_cmd_fill_circle(cmds, r.x + r.w - 5, r.y + r.h - 5, 3, w->badge_color);
            } else {
                sol_fill_circle_aa(surf, r.x + r.w - 5, r.y + r.h - 5, 3, w->badge_color);
            }
        }
        break;
    }

    case SOL_WIDGET_RADIO: {
        int32_t cx = r.x + 10;
        int32_t cy = r.y + r.h / 2;
        sol_color_t brd =
            w->checked ? th->accent : (w->hovered ? th->accent_hover : th->panel_border);
        if (cmds != NULL) {
            sol_cmd_fill_circle(cmds, cx, cy, 9, th->input_bg);
            sol_cmd_draw_circle(cmds, cx, cy, 9, 2, brd);
        } else {
            sol_fill_circle_aa(surf, cx, cy, 9, th->input_bg);
            sol_draw_circle_aa(surf, cx, cy, 9, 2, brd);
        }
        if (w->anim_t > 24u) {
            int32_t dot_r = 2 + ((int32_t)w->anim_t * 3) / 255;
            sol_color_t dc = sol_color_with_alpha(th->accent, w->anim_t);
            if (cmds != NULL) {
                sol_cmd_fill_circle(cmds, cx, cy, dot_r, dc);
            } else {
                sol_fill_circle_aa(surf, cx, cy, dot_r, dc);
            }
        }
        if (f != NULL && w->text != NULL) {
            sol_text_style_t st = sol_text_style_default(w->text_color ? w->text_color : th->text);
            st.px_height = px;
            sol__ui_emit_text(surf, cmds, f, SOL_RECT(r.x + 28, r.y, r.w - 28, r.h), w->text,
                              (size_t)-1, &st, SOL_ALIGN_LEFT, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
        }
        break;
    }

    case SOL_WIDGET_TABS: {
        int32_t cnt = (w->tab_count > 0) ? w->tab_count : 1;
        int32_t tab_w = SOL_MAX(1, (r.w - 4) / cnt);
        int32_t k;
        sol__ui_emit_fill_rrect(surf, cmds, r, SOL_CORNERS(rad, rad, rad, rad),
                                w->bg_color ? w->bg_color : th->input_bg);
        sol__ui_emit_draw_rrect(surf, cmds, r, rad, 1, th->panel_border);
        for (k = 0; k < cnt; ++k) {
            sol_rect_t tr = SOL_RECT(r.x + 2 + k * tab_w, r.y + 2, tab_w - 2, r.h - 4);
            bool act_t = (k == w->active_tab);
            if (act_t) {
                int32_t tr_rad = SOL_MAX(2, rad - 2);
                sol__ui_emit_fill_rrect(surf, cmds, tr, SOL_CORNERS(tr_rad, tr_rad, tr_rad, tr_rad),
                                        th->accent);
            }
            if (f != NULL && w->tab_labels != NULL && w->tab_labels[k] != NULL) {
                sol_text_style_t st =
                    sol_text_style_default(act_t ? SOL_COLOR_WHITE : th->text_muted);
                st.px_height = px;
                st.flags = (act_t ? SOL_TEXT_BOLD : 0u) | SOL_TEXT_ELLIPSIS;
                sol__ui_emit_text(surf, cmds, f, tr, w->tab_labels[k], (size_t)-1, &st,
                                  SOL_ALIGN_CENTER, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
            }
        }
        break;
    }

    case SOL_WIDGET_CANVAS: {
        sol_rect_t inner =
            (w->node.content_rect.w > 0 && w->node.content_rect.h > 0) ? w->node.content_rect : r;
        if (SOL_COLOR_A(w->bg_color) > 0u) {
            sol__ui_emit_fill_rrect(surf, cmds, r, SOL_CORNERS(rad, rad, rad, rad), w->bg_color);
        }
        if (cmds != NULL && w->on_record != NULL) {
            sol_rect_t c_clip = sol_rect_intersect(active_clip, inner);
            if (c_clip.w > 0 && c_clip.h > 0) {
                sol_cmd_set_clip(cmds, c_clip);
                w->on_record(w, cmds, inner, w->draw_user);
                sol_cmd_set_clip(cmds, active_clip);
            }
        } else if (surf != NULL && w->on_draw != NULL) {
            sol_rect_t prev_clip = surf->clip;
            sol_clip_intersect(surf, inner);
            if (surf->clip.w > 0 && surf->clip.h > 0) {
                w->on_draw(w, surf, inner, w->draw_user);
            }
            surf->clip = prev_clip;
        }
        if (w->border_px > 0 && SOL_COLOR_A(w->border_color) > 0u) {
            sol__ui_emit_draw_rrect(surf, cmds, r, rad, w->border_px, w->border_color);
        }
        break;
    }
    }
}

SOL_PRIVATE void sol__ui_render_normal(const sol_ui_ctx_t *ctx, const sol_widget_t *w,
                                       sol_surface_t *surf, sol_cmd_list_t *cmds,
                                       sol_clip_stack_t *clips, bool allow_self_floating,
                                       int depth) {
    sol_node_t *ch;
    bool clipped = false;
    sol_rect_t vis;

    if (w == NULL || w->node.style.hidden ||
        ((w->kind == SOL_WIDGET_WINDOW || w->kind == SOL_WIDGET_MODAL) && w->closed) ||
        depth >= SOL__UI_MAX_DEPTH) {
        return;
    }
    if (w->node.style.floating && !allow_self_floating) {
        return;
    }

    vis = sol_rect_intersect(w->node.rect, surf->clip);
    if (depth > 0 && (vis.w <= 0 || vis.h <= 0)) {
        return;
    }

    sol__ui_emit_widget_self(ctx, w, (cmds != NULL) ? NULL : surf, cmds, surf->clip);

    if (w->kind == SOL_WIDGET_SCROLL || w->kind == SOL_WIDGET_WINDOW ||
        w->kind == SOL_WIDGET_MODAL) {
        sol_rect_t c_rect = (w->kind == SOL_WIDGET_SCROLL) ? w->node.content_rect : w->node.rect;
        if (sol_push_clip(surf, clips, c_rect) == SOL_OK) {
            clipped = true;
            if (cmds != NULL) {
                sol_cmd_set_clip(cmds, surf->clip);
            }
        }
    }

    for (ch = w->node.first_child; ch != NULL; ch = ch->next_sibling) {
        sol__ui_render_normal(ctx, (const sol_widget_t *)ch, surf, cmds, clips, false, depth + 1);
    }

    if (clipped) {
        sol_pop_clip(surf, clips);
        if (cmds != NULL) {
            sol_cmd_set_clip(cmds, surf->clip);
        }
    }
}

SOL_PRIVATE void sol__ui_render_floating(const sol_ui_ctx_t *ctx, const sol_widget_t *w,
                                         sol_surface_t *surf, sol_cmd_list_t *cmds,
                                         sol_clip_stack_t *clips, int depth) {
    sol_node_t *ch;
    if (w == NULL || w->node.style.hidden ||
        ((w->kind == SOL_WIDGET_WINDOW || w->kind == SOL_WIDGET_MODAL) && w->closed) ||
        depth >= SOL__UI_MAX_DEPTH) {
        return;
    }
    if (w->node.style.floating) {
        if (w->kind == SOL_WIDGET_MODAL) {
            if (cmds != NULL) {
                sol_cmd_fill_rect(cmds, ctx->root_bounds, SOL_ARGB(145, 8, 10, 18));
            } else {
                sol_fill_rect(surf, ctx->root_bounds, SOL_ARGB(145, 8, 10, 18));
            }
        }
        sol__ui_render_normal(ctx, w, surf, cmds, clips, true, depth);
    }
    for (ch = w->node.first_child; ch != NULL; ch = ch->next_sibling) {
        sol__ui_render_floating(ctx, (const sol_widget_t *)ch, surf, cmds, clips, depth + 1);
    }
}

SOL_PRIVATE void sol__ui_emit_all(const sol_ui_ctx_t *ctx, const sol_widget_t *root,
                                  sol_surface_t *surf, sol_cmd_list_t *cmds, sol_rect_t bounds) {
    sol_clip_stack_t clips;
    sol_clip_stack_init(&clips);

    sol__ui_render_normal(ctx, root, surf, cmds, &clips, false, 0);

    if (ctx->snap_zone != 0) {
        sol_color_t sc = sol_color_with_alpha(ctx->theme.accent, 65u);
        sol__ui_emit_fill_rrect(
            (cmds != NULL) ? NULL : surf, cmds, ctx->snap_preview_rect,
            SOL_CORNERS(ctx->theme.radius, ctx->theme.radius, ctx->theme.radius, ctx->theme.radius),
            sc);
        sol__ui_emit_draw_rrect((cmds != NULL) ? NULL : surf, cmds, ctx->snap_preview_rect,
                                ctx->theme.radius, 2, ctx->theme.accent);
    }

    sol__ui_render_floating(ctx, root, surf, cmds, &clips, 0);

    if (ctx->hot != NULL && ctx->hot->tooltip != NULL &&
        (ctx->now_ms - ctx->hover_since_ms) >= 450u) {
        sol_font_t *tf = sol__ui_font(ctx, ctx->hot);
        if (tf != NULL) {
            sol_text_style_t st = sol_text_style_default(ctx->theme.text);
            sol_text_metrics_t m;
            sol_rect_t tip;
            st.px_height = 14;
            sol_text_measure(tf, ctx->hot->tooltip, (size_t)-1, &st, 0, SOL_WRAP_NONE, &m);
            tip = SOL_RECT(ctx->prev_mouse_x + 12, ctx->prev_mouse_y + 18, m.width + 16,
                           m.height + 10);
            if (tip.x + tip.w > bounds.x + bounds.w - 4) {
                tip.x = bounds.x + bounds.w - 4 - tip.w;
            }
            if (tip.y + tip.h > bounds.y + bounds.h - 4) {
                tip.y = ctx->prev_mouse_y - tip.h - 6;
            }
            sol__ui_emit_box_shadow((cmds != NULL) ? NULL : surf, cmds, tip, 6, 0, 4, 8,
                                    ctx->theme.shadow);
            sol__ui_emit_fill_rrect((cmds != NULL) ? NULL : surf, cmds, tip,
                                    SOL_CORNERS(6, 6, 6, 6), ctx->theme.panel_bg);
            sol__ui_emit_draw_rrect((cmds != NULL) ? NULL : surf, cmds, tip, 6, 1,
                                    ctx->theme.panel_border);
            sol__ui_emit_text((cmds != NULL) ? NULL : surf, cmds, tf,
                              SOL_RECT(tip.x + 8, tip.y + 5, m.width + 4, m.height),
                              ctx->hot->tooltip, (size_t)-1, &st, SOL_ALIGN_LEFT, SOL_VALIGN_TOP,
                              SOL_WRAP_NONE);
        }
    }
}

void sol_ui_render(const sol_ui_ctx_t *ctx, const sol_widget_t *root, sol_surface_t *surf) {
    if (ctx == NULL || root == NULL || surf == NULL || surf->pixels == NULL) {
        return;
    }
    sol__ui_emit_all(ctx, root, surf, NULL, SOL_RECT(0, 0, surf->width, surf->height));
}

void sol_ui_record(const sol_ui_ctx_t *ctx, const sol_widget_t *root, sol_cmd_list_t *cmds) {
    sol_surface_t clip_tracker;
    sol_rect_t bounds;
    if (ctx == NULL || root == NULL || cmds == NULL) {
        return;
    }
    bounds =
        (ctx->root_bounds.w > 0 && ctx->root_bounds.h > 0) ? ctx->root_bounds : root->node.rect;
    SOL_MEMSET(&clip_tracker, 0, sizeof(clip_tracker));
    clip_tracker.width = bounds.x + bounds.w;
    clip_tracker.height = bounds.y + bounds.h;
    clip_tracker.clip = bounds;
    sol_cmd_set_clip(cmds, bounds);
    sol__ui_emit_all(ctx, root, &clip_tracker, cmds, bounds);
}
