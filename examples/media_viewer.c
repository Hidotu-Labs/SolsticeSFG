/*
 * SolsticeSFG - Lightweight Media Viewer (Images, Animated GIF, Video via ffmpeg pipe)
 * Exercises sol_image_probe_mem, sol_jpeg, sol_gif, sol_png, sol_ico and sol_video.
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifndef _WIN32
    #ifndef _POSIX_C_SOURCE
        #define _POSIX_C_SOURCE 200809L
    #endif
#endif

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sol_backend.h"

#ifdef _WIN32
    #define mv_popen _popen
    #define mv_pclose _pclose
#else
    #define mv_popen popen
    #define mv_pclose pclose
#endif

typedef enum mv_kind { MV_NONE = 0, MV_IMAGE, MV_GIF, MV_VIDEO } mv_kind_t;

typedef struct mv_state {
    mv_kind_t kind;
    char path[512];
    bool paused;

    /* Static image */
    sol_image_t img;

    /* Animated GIF */
    sol_gif_anim_t gif;
    sol_surface_t gif_surf;
    size_t gif_frame_idx;
    uint64_t gif_accum_ms;

    /* Video (raw I420 streamed from ffmpeg pipe -> sol_video_convert_to_surface) */
    FILE *pipe;
    int32_t vid_w;
    int32_t vid_h;
    int64_t vid_frame_dur_us;
    int64_t vid_next_pts_us;
    uint8_t *yuv_buf;
    size_t yuv_frame_bytes;
    uint32_t *vid_px;
    sol_surface_t vid_surf;
    sol_video_sync_t sync;
    bool vid_has_frame;

    uint64_t last_ms;
} mv_state_t;

static bool mv_has_ext(const char *path, const char *ext) {
    size_t plen = strlen(path);
    size_t elen = strlen(ext);
    size_t i;
    if (plen < elen) {
        return false;
    }
    for (i = 0u; i < elen; ++i) {
        char a = (char)tolower((unsigned char)path[plen - elen + i]);
        char b = (char)tolower((unsigned char)ext[i]);
        if (a != b) {
            return false;
        }
    }
    return true;
}

static bool mv_is_video_path(const char *path) {
    return mv_has_ext(path, ".mp4") || mv_has_ext(path, ".mkv") || mv_has_ext(path, ".webm") ||
           mv_has_ext(path, ".mov") || mv_has_ext(path, ".avi") || mv_has_ext(path, ".m4v");
}

static void mv_close_video(mv_state_t *mv) {
    if (mv->pipe != NULL) {
        mv_pclose(mv->pipe);
        mv->pipe = NULL;
    }
    free(mv->yuv_buf);
    mv->yuv_buf = NULL;
    mv->yuv_frame_bytes = 0u;
    free(mv->vid_px);
    mv->vid_px = NULL;
    mv->vid_has_frame = false;
}

static void mv_unload(mv_state_t *mv) {
    mv_close_video(mv);
    sol_gif_destroy(&mv->gif);
    sol_image_destroy(&mv->img);
    mv->kind = MV_NONE;
    mv->gif_frame_idx = 0u;
    mv->gif_accum_ms = 0u;
    mv->paused = false;
}

static bool mv_read_file(const char *path, uint8_t **out_buf, size_t *out_size) {
    FILE *fp = fopen(path, "rb");
    long sz;
    uint8_t *buf;
    if (fp == NULL) {
        return false;
    }
    if (fseek(fp, 0L, SEEK_END) != 0) {
        fclose(fp);
        return false;
    }
    sz = ftell(fp);
    if (sz <= 0 || fseek(fp, 0L, SEEK_SET) != 0) {
        fclose(fp);
        return false;
    }
    buf = (uint8_t *)malloc((size_t)sz);
    if (buf == NULL) {
        fclose(fp);
        return false;
    }
    if (fread(buf, 1u, (size_t)sz, fp) != (size_t)sz) {
        free(buf);
        fclose(fp);
        return false;
    }
    fclose(fp);
    *out_buf = buf;
    *out_size = (size_t)sz;
    return true;
}

static bool mv_open_video(mv_state_t *mv, const char *path) {
    char cmd[1024];
    char line[128];
    FILE *pf;
    int w = 0;
    int h = 0;
    int fn = 30;
    int fd = 1;
    size_t y_sz;
    size_t uv_sz;

    mv_close_video(mv);

    if (snprintf(cmd, sizeof(cmd),
                 "ffprobe -v error -select_streams v:0 "
                 "-show_entries stream=width,height,r_frame_rate -of csv=p=0 \"%s\"",
                 path) >= (int)sizeof(cmd)) {
        return false;
    }
    pf = mv_popen(cmd, "r");
    if (pf == NULL) {
        fprintf(stderr, "[Video] Failed to launch ffprobe\n");
        return false;
    }
    line[0] = '\0';
    if (fgets(line, (int)sizeof(line), pf) == NULL) {
        mv_pclose(pf);
        fprintf(stderr, "[Video] ffprobe returned no stream info for '%s'\n", path);
        return false;
    }
    mv_pclose(pf);

    if (sscanf(line, "%d,%d,%d/%d", &w, &h, &fn, &fd) < 2 || w <= 0 || h <= 0) {
        fprintf(stderr, "[Video] Could not parse ffprobe output: '%s'\n", line);
        return false;
    }
    if (fn <= 0 || fd <= 0) {
        fn = 30;
        fd = 1;
    }

    if (w > 1280) {
        h = (int)(((int64_t)h * 1280) / (int64_t)w);
        w = 1280;
    }
    w &= ~1;
    h &= ~1;
    if (w < 2) {
        w = 2;
    }
    if (h < 2) {
        h = 2;
    }

    y_sz = (size_t)w * (size_t)h;
    uv_sz = (size_t)(w / 2) * (size_t)(h / 2);
    mv->yuv_frame_bytes = y_sz + uv_sz * 2u;
    mv->yuv_buf = (uint8_t *)malloc(mv->yuv_frame_bytes);
    mv->vid_px = (uint32_t *)calloc(y_sz, sizeof(uint32_t));
    if (mv->yuv_buf == NULL || mv->vid_px == NULL) {
        mv_close_video(mv);
        return false;
    }
    sol_surface_init(&mv->vid_surf, mv->vid_px, w, h, w);

    if (snprintf(cmd, sizeof(cmd),
                 "ffmpeg -v error -i \"%s\" -an -f rawvideo -pix_fmt yuv420p -s %dx%d -", path, w,
                 h) >= (int)sizeof(cmd)) {
        mv_close_video(mv);
        return false;
    }
    mv->pipe = mv_popen(cmd, "rb");
    if (mv->pipe == NULL) {
        fprintf(stderr, "[Video] Failed to launch ffmpeg\n");
        mv_close_video(mv);
        return false;
    }

    mv->vid_w = w;
    mv->vid_h = h;
    mv->vid_frame_dur_us = ((int64_t)fd * 1000000) / (int64_t)fn;
    if (mv->vid_frame_dur_us < 1000) {
        mv->vid_frame_dur_us = 16667;
    }
    mv->vid_next_pts_us = 0;
    sol_video_sync_init(&mv->sync);
    mv->kind = MV_VIDEO;
    printf("[Video] Streaming '%s' (%dx%d @ %.2f fps via I420 -> sol_video)\n", path, w, h,
           (double)fn / (double)fd);
    return true;
}

static bool mv_read_next_video_frame(mv_state_t *mv) {
    size_t got;
    size_t y_sz;
    size_t uv_sz;
    sol_video_frame_t vf;

    if (mv->pipe == NULL || mv->yuv_buf == NULL) {
        return false;
    }
    got = fread(mv->yuv_buf, 1u, mv->yuv_frame_bytes, mv->pipe);
    if (got != mv->yuv_frame_bytes) {
        return false;
    }

    y_sz = (size_t)mv->vid_w * (size_t)mv->vid_h;
    uv_sz = (size_t)(mv->vid_w / 2) * (size_t)(mv->vid_h / 2);
    memset(&vf, 0, sizeof(vf));
    vf.planes[0] = mv->yuv_buf;
    vf.planes[1] = mv->yuv_buf + y_sz;
    vf.planes[2] = mv->yuv_buf + y_sz + uv_sz;
    vf.strides[0] = mv->vid_w;
    vf.strides[1] = mv->vid_w / 2;
    vf.strides[2] = mv->vid_w / 2;
    vf.width = mv->vid_w;
    vf.height = mv->vid_h;
    vf.fmt = SOL_VFMT_I420;
    vf.colorspace = SOL_YUV_BT709_LIMITED;
    vf.pts_us = mv->vid_next_pts_us;
    vf.duration_us = mv->vid_frame_dur_us;

    if (sol_video_convert_to_surface(&vf, &mv->vid_surf) != SOL_OK) {
        return false;
    }
    mv->vid_next_pts_us += mv->vid_frame_dur_us;
    mv->vid_has_frame = true;
    return true;
}

static bool mv_load(mv_state_t *mv, const char *path) {
    uint8_t *buf = NULL;
    size_t sz = 0u;
    sol_image_info_t info;
    sol_image_format_t fmt;

    if (path == NULL || path[0] == '\0') {
        return false;
    }
    mv_unload(mv);
    snprintf(mv->path, sizeof(mv->path), "%s", path);
    mv->last_ms = sol_time_ms();

    if (mv_is_video_path(path)) {
        if (mv_open_video(mv, path)) {
            mv_read_next_video_frame(mv);
            return true;
        }
        return false;
    }

    if (!mv_read_file(path, &buf, &sz)) {
        fprintf(stderr, "[Viewer] Cannot open '%s'\n", path);
        return false;
    }

    fmt = sol_image_detect(buf, sz);
    if (sol_image_probe_mem(&info, buf, sz) == SOL_OK) {
        printf("[Probe] '%s': fmt=%d %dx%d bpp=%d alpha=%d frames=%u\n", path, (int)info.format,
               (int)info.width, (int)info.height, (int)info.bits_per_pixel, info.has_alpha ? 1 : 0,
               (unsigned int)info.frame_count);
    }

    if (fmt == SOL_IMG_GIF) {
        sol_status_t st = sol_gif_load_mem(&mv->gif, buf, sz, NULL);
        free(buf);
        if (st != SOL_OK) {
            fprintf(stderr, "[GIF] Decode failed for '%s' (status=%d)\n", path, (int)st);
            return false;
        }
        sol_surface_init(&mv->gif_surf, mv->gif.frames[0].pixels, mv->gif.width, mv->gif.height,
                         mv->gif.width);
        mv->kind = MV_GIF;
        printf("[GIF] Loaded %u frame(s) (%dx%d, loop=%u)\n", (unsigned int)mv->gif.frame_count,
               (int)mv->gif.width, (int)mv->gif.height, (unsigned int)mv->gif.loop_count);
        return true;
    }

    {
        sol_status_t st = sol_image_load_mem(&mv->img, buf, sz, NULL);
        free(buf);
        if (st != SOL_OK) {
            fprintf(stderr, "[Image] Decode failed for '%s' (status=%d)\n", path, (int)st);
            return false;
        }
        mv->kind = MV_IMAGE;
        printf("[Image] Loaded '%s' (%dx%d)\n", path, (int)mv->img.surface.width,
               (int)mv->img.surface.height);
        return true;
    }
}

static void mv_draw_checker(sol_surface_t *surf) {
    int32_t y;
    int32_t x;
    for (y = 0; y < surf->height; y += 16) {
        for (x = 0; x < surf->width; x += 16) {
            sol_color_t c =
                ((((x >> 4) + (y >> 4)) & 1) == 0) ? SOL_RGB(24, 27, 38) : SOL_RGB(33, 37, 52);
            sol_fill_rect(surf, SOL_RECT(x, y, 16, 16), c);
        }
    }
}

static sol_rect_t mv_fit_rect(int32_t win_w, int32_t win_h, int32_t src_w, int32_t src_h) {
    int32_t max_w = (win_w > 16) ? (win_w - 16) : win_w;
    int32_t max_h = (win_h > 16) ? (win_h - 16) : win_h;
    int32_t dw = max_w;
    int32_t dh = max_h;

    if (src_w <= 0 || src_h <= 0 || max_w <= 0 || max_h <= 0) {
        return SOL_RECT(0, 0, 0, 0);
    }
    if ((int64_t)src_w * (int64_t)max_h > (int64_t)src_h * (int64_t)max_w) {
        dh = (int32_t)(((int64_t)src_h * (int64_t)max_w) / (int64_t)src_w);
    } else {
        dw = (int32_t)(((int64_t)src_w * (int64_t)max_h) / (int64_t)src_h);
    }
    if (dw < 1) {
        dw = 1;
    }
    if (dh < 1) {
        dh = 1;
    }
    return SOL_RECT((win_w - dw) / 2, (win_h - dh) / 2, dw, dh);
}

static void mv_tick(mv_state_t *mv, uint64_t now_ms) {
    uint64_t dt_ms = (now_ms > mv->last_ms) ? (now_ms - mv->last_ms) : 0u;
    mv->last_ms = now_ms;
    if (dt_ms > 100u) {
        dt_ms = 100u;
    }
    if (mv->paused) {
        return;
    }

    if (mv->kind == MV_GIF && mv->gif.frame_count > 1u) {
        uint32_t delay = mv->gif.frames[mv->gif_frame_idx].delay_ms;
        if (delay < 10u) {
            delay = 100u;
        }
        mv->gif_accum_ms += dt_ms;
        while (mv->gif_accum_ms >= (uint64_t)delay) {
            mv->gif_accum_ms -= (uint64_t)delay;
            mv->gif_frame_idx = (mv->gif_frame_idx + 1u) % mv->gif.frame_count;
            delay = mv->gif.frames[mv->gif_frame_idx].delay_ms;
            if (delay < 10u) {
                delay = 100u;
            }
        }
        mv->gif_surf.pixels = mv->gif.frames[mv->gif_frame_idx].pixels;
    } else if (mv->kind == MV_VIDEO && mv->pipe != NULL) {
        sol_video_sync_step(&mv->sync, (int64_t)dt_ms * 1000);
        for (;;) {
            sol_video_action_t act = sol_video_sync_decide(&mv->sync, mv->vid_next_pts_us);
            if (act == SOL_VIDEO_WAIT) {
                break;
            }
            if (!mv_read_next_video_frame(mv)) {
                /* EOF: loop video cleanly */
                if (!mv_open_video(mv, mv->path) || !mv_read_next_video_frame(mv)) {
                    mv_close_video(mv);
                }
                break;
            }
            if (act == SOL_VIDEO_PRESENT) {
                break;
            }
        }
    }
}

static void mv_render(const mv_state_t *mv, sol_surface_t *surf) {
    const sol_surface_t *src = NULL;
    sol_rect_t dst;

    mv_draw_checker(surf);

    if (mv->kind == MV_IMAGE && mv->img.pixels != NULL) {
        src = &mv->img.surface;
    } else if (mv->kind == MV_GIF && mv->gif.frame_count > 0u) {
        src = &mv->gif_surf;
    } else if (mv->kind == MV_VIDEO && mv->vid_has_frame) {
        src = &mv->vid_surf;
    }

    if (src != NULL) {
        dst = mv_fit_rect(surf->width, surf->height, src->width, src->height);
        sol_blit_scaled(surf, dst, src, SOL_RECT(0, 0, src->width, src->height), true,
                        SOL_BLEND_SRC_OVER);
        sol_draw_rect(surf, dst, SOL_ARGB(90, 255, 255, 255));
    }
}

int main(int argc, char **argv) {
    sol_window_t *win;
    static mv_state_t s_mv;
    sol_event_t ev;
    bool running = true;
    uint64_t title_timer;

    sol_mt_init(0);
    memset(&s_mv, 0, sizeof(s_mv));

    win = sol_window_create("SolsticeSFG Media Viewer (drop image/GIF/video)", 960, 640);
    if (win == NULL) {
        fprintf(stderr, "Failed to create window\n");
        sol_mt_shutdown();
        return 1;
    }

    if (argc > 1) {
        mv_load(&s_mv, argv[1]);
    }
    title_timer = sol_time_ms();

    while (running) {
        uint64_t now = sol_time_ms();
        sol_surface_t *surf;

        while (sol_window_poll_event(win, &ev)) {
            if (ev.type == SOL_EVENT_QUIT) {
                running = false;
            } else if (ev.type == SOL_EVENT_DROP_FILE) {
                mv_load(&s_mv, ev.drop_path);
            } else if (ev.type == SOL_EVENT_KEY_DOWN) {
                if (ev.key == SOL_KEY_ESCAPE) {
                    running = false;
                } else if (ev.key == SOL_KEY_SPACE) {
                    s_mv.paused = !s_mv.paused;
                } else if (ev.key == SOL_KEY_R && s_mv.path[0] != '\0') {
                    mv_load(&s_mv, s_mv.path);
                } else if (s_mv.kind == MV_GIF && s_mv.gif.frame_count > 1u) {
                    if (ev.key == SOL_KEY_RIGHT) {
                        s_mv.paused = true;
                        s_mv.gif_frame_idx = (s_mv.gif_frame_idx + 1u) % s_mv.gif.frame_count;
                        s_mv.gif_surf.pixels = s_mv.gif.frames[s_mv.gif_frame_idx].pixels;
                    } else if (ev.key == SOL_KEY_LEFT) {
                        s_mv.paused = true;
                        s_mv.gif_frame_idx =
                            (s_mv.gif_frame_idx + s_mv.gif.frame_count - 1u) % s_mv.gif.frame_count;
                        s_mv.gif_surf.pixels = s_mv.gif.frames[s_mv.gif_frame_idx].pixels;
                    }
                }
            }
        }

        mv_tick(&s_mv, now);

        surf = sol_window_surface(win);
        if (surf != NULL) {
            mv_render(&s_mv, surf);
            sol_window_present(win);
        }

        if (now - title_timer >= 200u) {
            char title[256];
            if (s_mv.kind == MV_GIF) {
                snprintf(title, sizeof(title),
                         "Media Viewer [GIF %ux%u] frame %u/%u (%ums) %s | Space/Arrows/R",
                         (unsigned int)s_mv.gif.width, (unsigned int)s_mv.gif.height,
                         (unsigned int)(s_mv.gif_frame_idx + 1u),
                         (unsigned int)s_mv.gif.frame_count,
                         (unsigned int)s_mv.gif.frames[s_mv.gif_frame_idx].delay_ms,
                         s_mv.paused ? "PAUSED" : "PLAY");
            } else if (s_mv.kind == MV_VIDEO) {
                snprintf(title, sizeof(title),
                         "Media Viewer [VIDEO %dx%d I420->ARGB] t=%.2fs drop=%u %s | Space/R",
                         (int)s_mv.vid_w, (int)s_mv.vid_h, (double)s_mv.sync.clock_us / 1e6,
                         (unsigned int)s_mv.sync.dropped_frames, s_mv.paused ? "PAUSED" : "PLAY");
            } else if (s_mv.kind == MV_IMAGE) {
                snprintf(title, sizeof(title), "Media Viewer [IMG %dx%d] | Drop file or R/ESC",
                         (int)s_mv.img.surface.width, (int)s_mv.img.surface.height);
            } else {
                snprintf(title, sizeof(title),
                         "SolsticeSFG Media Viewer | Drop JPG/PNG/GIF/ICO/MP4 here");
            }
            sol_window_set_title(win, title);
            title_timer = now;
        }

        sol_sleep_ms(4u);
    }

    mv_unload(&s_mv);
    sol_window_destroy(win);
    sol_mt_shutdown();
    return 0;
}
