#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <GL/gl.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int contains_ci(const char *hay, const char *needle) {
    if (!hay || !needle) return 0;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i == nlen) return 1;
    }
    return 0;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("=== Mesa Zink x64 OpenGL Hardware Test ===\n");

    const int W = 256, H = 256;
    WNDCLASSA wc = { 0 };
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "ZinkG720TestWnd";
    RegisterClassA(&wc);

    RECT rc = { 0, 0, W, H };
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExA(0, "ZinkG720TestWnd", "Zink Mali-G720 Test",
                                WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                50, 50, rc.right - rc.left, rc.bottom - rc.top,
                                NULL, NULL, wc.hInstance, NULL);
    if (!hwnd) {
        printf("FAIL: CreateWindowExA err=%lu\n", GetLastError());
        return 1;
    }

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

    const char *vendor = (const char *)glGetString(GL_VENDOR);
    const char *renderer = (const char *)glGetString(GL_RENDERER);
    const char *version = (const char *)glGetString(GL_VERSION);
    printf("GL_VENDOR   = %s\n", vendor ? vendor : "(null)");
    printf("GL_RENDERER = %s\n", renderer ? renderer : "(null)");
    printf("GL_VERSION  = %s\n", version ? version : "(null)");

    glViewport(0, 0, W, H);
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glBegin(GL_TRIANGLES);
    glColor3f(1.0f, 0.0f, 0.0f);
    glVertex2f(0.0f, 0.9f);
    glVertex2f(-0.9f, -0.9f);
    glVertex2f(0.9f, -0.9f);
    glEnd();

    glFinish();

    unsigned char center[4] = { 0xAA, 0xAA, 0xAA, 0xAA };
    unsigned char corner[4] = { 0xAA, 0xAA, 0xAA, 0xAA };
    glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, center);
    glReadPixels(5, 5, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, corner);
    GLenum err = glGetError();
    printf("GL_ERROR    = 0x%X\n", (unsigned)err);
    printf("CENTER      = (%u,%u,%u,%u)\n", center[0], center[1], center[2], center[3]);
    printf("CORNER      = (%u,%u,%u,%u)\n", corner[0], corner[1], corner[2], corner[3]);

    SwapBuffers(hdc);
    glFinish();

    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(ctx);
    ReleaseDC(hwnd, hdc);
    DestroyWindow(hwnd);

    int is_zink = contains_ci(renderer, "zink") && contains_ci(renderer, "Mali-G720");
    int px_ok = (center[0] > 240 && center[1] < 15 && center[2] < 15 &&
                 corner[0] < 15 && corner[1] < 15 && corner[2] > 240);
    if (!is_zink) {
        printf("FAIL: GL_RENDERER does not contain zink + Mali-G720\n");
        return 1;
    }
    if (!px_ok) {
        printf("FAIL: pixel check failed\n");
        return 1;
    }
    printf("ZINK_TEST_PASSED\n");
    return 0;
}
