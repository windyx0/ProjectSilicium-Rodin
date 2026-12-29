
#include <windows.h>
#include <stdio.h>
typedef const unsigned char* (WINAPI *pfn_glGetString)(unsigned int);
int main(void) {
    HMODULE gl = LoadLibraryA("opengl32.dll");
    if (!gl) { printf("LoadLibrary opengl32.dll failed err=%lu\n", GetLastError()); return 1; }
    WNDCLASSA wc = {0};
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "GLChk";
    RegisterClassA(&wc);
    HWND hw = CreateWindowA("GLChk", "GLChk", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, NULL, NULL, wc.hInstance, NULL);
    HDC dc = GetDC(hw);
    PIXELFORMATDESCRIPTOR pfd = { sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32 };
    int pf = ChoosePixelFormat(dc, &pfd);
    if (!pf || !SetPixelFormat(dc, pf, &pfd)) { printf("PixelFormat failed err=%lu\n", GetLastError()); return 2; }
    HGLRC rc = wglCreateContext(dc);
    if (!rc || !wglMakeCurrent(dc, rc)) { printf("wglCreateContext/MakeCurrent failed err=%lu\n", GetLastError()); return 3; }
    pfn_glGetString gs = (pfn_glGetString)GetProcAddress(gl, "glGetString");
    printf("GL_VENDOR=%s\nGL_RENDERER=%s\nGL_VERSION=%s\n",
        gs ? (const char*)gs(0x1F00) : "?",
        gs ? (const char*)gs(0x1F01) : "?",
        gs ? (const char*)gs(0x1F02) : "?");
    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(rc);
    ReleaseDC(hw, dc);
    DestroyWindow(hw);
    return 0;
}
