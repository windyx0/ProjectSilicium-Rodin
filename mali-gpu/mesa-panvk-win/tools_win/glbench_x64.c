#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <GL/gl.h>

#include <stdio.h>
#include <stdlib.h>

static double now_ms(void) {
    static LARGE_INTEGER freq = {0};
    LARGE_INTEGER t;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)freq.QuadPart;
}

static void pump_messages(void) {
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    SetProcessDPIAware();

    int req_w = 1280;
    int req_h = 720;
    int frames = 120;
    if (argc >= 2) req_w = atoi(argv[1]);
    if (argc >= 3) req_h = atoi(argv[2]);
    if (argc >= 4) frames = atoi(argv[3]);
    if (req_w < 16) req_w = 16;
    if (req_h < 16) req_h = 16;
    if (frames < 1) frames = 1;

    WNDCLASSA wc = { 0 };
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "ZinkBenchWnd";
    RegisterClassA(&wc);

    DWORD style = WS_POPUP | WS_VISIBLE;
    RECT rc = { 0, 0, req_w, req_h };
    AdjustWindowRect(&rc, style, FALSE);
    HWND hwnd = CreateWindowExA(0, "ZinkBenchWnd", "Zink Mali-G720 Bench",
                                style, 0, 0, rc.right - rc.left, rc.bottom - rc.top,
                                NULL, NULL, wc.hInstance, NULL);
    if (!hwnd) {
        printf("FAIL: CreateWindowExA err=%lu\n", GetLastError());
        return 1;
    }

    RECT crc = { 0 };
    GetClientRect(hwnd, &crc);
    int W = crc.right - crc.left;
    int H = crc.bottom - crc.top;

    HDC hdc = GetDC(hwnd);
    if (!hdc) {
        printf("FAIL: GetDC err=%lu\n", GetLastError());
        DestroyWindow(hwnd);
        return 1;
    }

    PIXELFORMATDESCRIPTOR pfd = { 0 };
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    pfd.cDepthBits = 24;
    pfd.iLayerType = PFD_MAIN_PLANE;

    int pf = ChoosePixelFormat(hdc, &pfd);
    if (!pf || !SetPixelFormat(hdc, pf, &pfd)) {
        printf("FAIL: Choose/SetPixelFormat pf=%d err=%lu\n", pf, GetLastError());
        ReleaseDC(hwnd, hdc);
        DestroyWindow(hwnd);
        return 1;
    }

    HGLRC ctx = wglCreateContext(hdc);
    if (!ctx || !wglMakeCurrent(hdc, ctx)) {
        printf("FAIL: wglCreateContext/MakeCurrent err=%lu\n", GetLastError());
        if (ctx) wglDeleteContext(ctx);
        ReleaseDC(hwnd, hdc);
        DestroyWindow(hwnd);
        return 1;
    }

    const char *renderer = (const char *)glGetString(GL_RENDERER);
    const char *version = (const char *)glGetString(GL_VERSION);
    printf("GL_RENDERER = %s\n", renderer ? renderer : "(null)");
    printf("GL_VERSION  = %s\n", version ? version : "(null)");

    /* Orientation / stride sanity check: red top half, blue bottom half */
    glViewport(0, 0, W, H);
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glBegin(GL_QUADS);
    glColor3f(1.0f, 0.0f, 0.0f);
    glVertex2f(-1.0f, 0.0f);
    glVertex2f( 1.0f, 0.0f);
    glVertex2f( 1.0f, 1.0f);
    glVertex2f(-1.0f, 1.0f);
    glEnd();
    glFinish();

    unsigned char top_px[4] = { 0 }, bot_px[4] = { 0 };
    glReadPixels(W / 2, (H * 3) / 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, top_px);
    glReadPixels(W / 2, H / 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, bot_px);
    int orient_ok = (top_px[0] > 240 && top_px[2] < 15 && bot_px[2] > 240 && bot_px[0] < 15);
    printf("ORIENT_CHECK: %s top=(%u,%u,%u) bot=(%u,%u,%u)\n",
           orient_ok ? "OK" : "FAIL",
           top_px[0], top_px[1], top_px[2],
           bot_px[0], bot_px[1], bot_px[2]);
    SwapBuffers(hdc);
    pump_messages();

    /* Warmup (10 frames) + timed loop */
    const int warmup = 10;
    double sum_draw_ms = 0.0;
    double sum_swap_ms = 0.0;
    double sum_total_ms = 0.0;

    for (int f = 0; f < warmup + frames; f++) {
        pump_messages();
        double t0 = now_ms();

        float phase = (float)(f % 60) / 60.0f;
        glClearColor(0.05f, 0.08f, 0.14f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glBegin(GL_QUADS);
        for (int q = 0; q < 64; q++) {
            float row = (float)(q / 8);
            float col = (float)(q % 8);
            float x0 = -0.95f + col * 0.24f + (phase - 0.5f) * 0.08f;
            float y0 = -0.95f + row * 0.24f + ((q & 1) ? (phase - 0.5f) : (0.5f - phase)) * 0.08f;
            float sz = 0.18f;
            glColor3f((float)(q & 7) / 7.0f, (float)((q >> 3) & 7) / 7.0f, 0.8f - 0.5f * phase);
            glVertex2f(x0, y0);
            glVertex2f(x0 + sz, y0);
            glVertex2f(x0 + sz, y0 + sz);
            glVertex2f(x0, y0 + sz);
        }
        glEnd();
        glFlush();
        double t1 = now_ms();
        SwapBuffers(hdc);
        double t2 = now_ms();

        if (f >= warmup) {
            sum_draw_ms += (t1 - t0);
            sum_swap_ms += (t2 - t1);
            sum_total_ms += (t2 - t0);
        }
    }

    double avg_draw = sum_draw_ms / (double)frames;
    double avg_swap = sum_swap_ms / (double)frames;
    double avg_total = sum_total_ms / (double)frames;
    double fps = avg_total > 0.0001 ? 1000.0 / avg_total : 0.0;

    printf("GLBENCH %dx%d frames=%d fps=%.1f total=%.2fms (draw=%.2fms swap=%.2fms)\n",
           W, H, frames, fps, avg_total, avg_draw, avg_swap);

    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(ctx);
    ReleaseDC(hwnd, hdc);
    DestroyWindow(hwnd);
    return orient_ok ? 0 : 1;
}
