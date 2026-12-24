/*
 * Thin Win32 platform backend for sphigs_core.c.
 * Provides a native double-buffered Win32 window, keyboard/arrow event queue,
 * and optional headless BMP screenshot hooks for automated verification.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sphigslocal.h"

/* Core state defined in sphigs_core.c */
extern int           g_sphigs_width;
extern int           g_sphigs_height;
extern int           g_sphigs_scene_dirty;
extern unsigned int *g_sphigs_pixels;
extern float        *g_sphigs_zbuf;
extern void          sphigs_render_scene(void);

#define MAX_KEY_QUEUE 256

static HWND     g_hwnd = NULL;
static HDC      g_memdc = NULL;
static HBITMAP  g_dib = NULL;
static HBITMAP  g_old_bmp = NULL;
static int      g_quit_requested = FALSE;

static char g_key_queue[MAX_KEY_QUEUE];
static int  g_key_head = 0;
static int  g_key_tail = 0;

static const char *g_test_keys = NULL;
static int         g_test_key_idx = 0;
static const char *g_screenshot_path = NULL;
static int         g_headless = FALSE;

static void save_bmp(const char *path) {
    FILE *f;
    BITMAPFILEHEADER bfh;
    BITMAPINFOHEADER bih;
    int row_bytes = g_sphigs_width * 3;
    int pad = (4 - (row_bytes % 4)) % 4;
    int stride = row_bytes + pad;
    unsigned char *row;
    int y, x;

    if (!path || !g_sphigs_pixels) return;
    f = fopen(path, "wb");
    if (!f) return;

    memset(&bfh, 0, sizeof(bfh));
    memset(&bih, 0, sizeof(bih));
    bfh.bfType = 0x4D42;
    bfh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    bfh.bfSize = bfh.bfOffBits + (DWORD)(stride * g_sphigs_height);

    bih.biSize = sizeof(BITMAPINFOHEADER);
    bih.biWidth = g_sphigs_width;
    bih.biHeight = g_sphigs_height;
    bih.biPlanes = 1;
    bih.biBitCount = 24;
    bih.biCompression = BI_RGB;
    bih.biSizeImage = (DWORD)(stride * g_sphigs_height);

    fwrite(&bfh, sizeof(bfh), 1, f);
    fwrite(&bih, sizeof(bih), 1, f);

    row = (unsigned char *)calloc(1, (size_t)stride);
    if (row) {
        for (y = 0; y < g_sphigs_height; ++y) {
            const unsigned int *src = g_sphigs_pixels + y * g_sphigs_width;
            for (x = 0; x < g_sphigs_width; ++x) {
                unsigned int px = src[x];
                row[x*3 + 0] = (unsigned char)(px & 0xFF);
                row[x*3 + 1] = (unsigned char)((px >> 8) & 0xFF);
                row[x*3 + 2] = (unsigned char)((px >> 16) & 0xFF);
            }
            fwrite(row, 1, (size_t)stride, f);
        }
        free(row);
    }
    fclose(f);
}

static void push_key(char c) {
    int next = (g_key_tail + 1) % MAX_KEY_QUEUE;
    if (next != g_key_head) {
        g_key_queue[g_key_tail] = c;
        g_key_tail = next;
    }
}

static int has_key(void) {
    return g_key_head != g_key_tail;
}

static char pop_key(void) {
    char c = 0;
    if (g_key_head != g_key_tail) {
        c = g_key_queue[g_key_head];
        g_key_head = (g_key_head + 1) % MAX_KEY_QUEUE;
    }
    return c;
}

static LRESULT CALLBACK sphigs_wndproc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (g_memdc) {
                BitBlt(hdc, 0, 0, g_sphigs_width, g_sphigs_height, g_memdc, 0, 0, SRCCOPY);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_CHAR:
            push_key((char)(wParam & 0xFF));
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                push_key('q');
                return 0;
            } else if (wParam == VK_UP) {
                push_key('w');
                return 0;
            } else if (wParam == VK_DOWN) {
                push_key('s');
                return 0;
            } else if (wParam == VK_LEFT) {
                push_key('a');
                return 0;
            } else if (wParam == VK_RIGHT) {
                push_key('d');
                return 0;
            }
            break;
        case WM_CLOSE:
            g_quit_requested = TRUE;
            push_key('q');
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            g_quit_requested = TRUE;
            g_hwnd = NULL;
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void sphigs_platform_begin(int width, int height) {
    WNDCLASSA wc;
    RECT rc;
    BITMAPINFO bmi;
    HDC screen_dc;

    g_key_head = g_key_tail = 0;
    g_quit_requested = FALSE;

    g_test_keys = getenv("SPHIGS_TEST_KEYS");
    g_test_key_idx = 0;
    g_screenshot_path = getenv("SPHIGS_SCREENSHOT");
    g_headless = (g_test_keys != NULL && getenv("SPHIGS_HEADLESS") != NULL);

    g_sphigs_zbuf = (float *)malloc((size_t)width * (size_t)height * sizeof(float));

    if (g_headless) {
        g_sphigs_pixels = (unsigned int *)calloc((size_t)width * (size_t)height, sizeof(unsigned int));
        return;
    }

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc   = sphigs_wndproc;
    wc.hInstance     = GetModuleHandleA(NULL);
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "SPHIGSWin32Class";
    RegisterClassA(&wc);

    rc.left = 0; rc.top = 0; rc.right = width; rc.bottom = height;
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW & ~(WS_THICKFRAME | WS_MAXIMIZEBOX), FALSE);

    g_hwnd = CreateWindowA(
        "SPHIGSWin32Class",
        "SPHIGS 3D Tank  |  ,/. Tank   a/d or Left/Right Turret   w/s or Up/Down Gun   q Quit",
        (WS_OVERLAPPEDWINDOW & ~(WS_THICKFRAME | WS_MAXIMIZEBOX)) | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top,
        NULL, NULL, wc.hInstance, NULL);

    screen_dc = GetDC(g_hwnd);
    g_memdc = CreateCompatibleDC(screen_dc);

    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = width;
    bmi.bmiHeader.biHeight      = height; /* bottom-up */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    g_dib = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, (void **)&g_sphigs_pixels, NULL, 0);
    g_old_bmp = (HBITMAP)SelectObject(g_memdc, g_dib);
    ReleaseDC(g_hwnd, screen_dc);

    ShowWindow(g_hwnd, SW_SHOW);
    UpdateWindow(g_hwnd);
}

void sphigs_platform_present(void) {
    if (g_hwnd && !g_headless) {
        InvalidateRect(g_hwnd, NULL, FALSE);
        UpdateWindow(g_hwnd);
    }
}

void SPH_end(void) {
    if (g_screenshot_path && g_sphigs_pixels) {
        if (g_sphigs_scene_dirty) sphigs_render_scene();
        save_bmp(g_screenshot_path);
    }
    if (g_memdc) {
        if (g_old_bmp) SelectObject(g_memdc, g_old_bmp);
        if (g_dib) DeleteObject(g_dib);
        DeleteDC(g_memdc);
        g_memdc = NULL; g_dib = NULL; g_old_bmp = NULL; g_sphigs_pixels = NULL;
    } else if (g_sphigs_pixels) {
        free(g_sphigs_pixels);
        g_sphigs_pixels = NULL;
    }
    if (g_sphigs_zbuf) {
        free(g_sphigs_zbuf);
        g_sphigs_zbuf = NULL;
    }
    if (g_hwnd) {
        DestroyWindow(g_hwnd);
        g_hwnd = NULL;
    }
}

int SPH_waitEvent(int maximum_wait_time) {
    MSG msg;
    (void)maximum_wait_time;

    if (g_sphigs_scene_dirty) {
        sphigs_render_scene();
    }

    if (g_test_keys) {
        char c = g_test_keys[g_test_key_idx];
        if (c == '\0') {
            if (g_screenshot_path) save_bmp(g_screenshot_path);
            push_key('q');
            return KEYBOARD;
        }
        g_test_key_idx++;
        if (c == 'q' && g_screenshot_path) {
            save_bmp(g_screenshot_path);
        }
        push_key(c);
        return KEYBOARD;
    }

    while (!has_key()) {
        if (g_quit_requested || !g_hwnd) {
            push_key('q');
            break;
        }
        if (GetMessageA(&msg, NULL, 0, 0) <= 0) {
            push_key('q');
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    if (has_key()) {
        if (g_screenshot_path && g_key_queue[g_key_head] == 'q') {
            save_bmp(g_screenshot_path);
        }
        return KEYBOARD;
    }
    return NO_DEVICE;
}

void SPH_getKeyboard(char *measure, int max_len) {
    char c = pop_key();
    if (!measure || max_len <= 0) return;
    if (max_len == 1) {
        measure[0] = '\0';
        return;
    }
    measure[0] = c;
    measure[1] = '\0';
}
