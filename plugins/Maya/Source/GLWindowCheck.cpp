#include "GLWindowCheck.h"
#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #pragma comment(lib, "opengl32.lib")

namespace maya
{
bool currentGLWindowSize (int& width, int& height)
{
    const HDC dc = wglGetCurrentDC();
    if (dc == nullptr) return false;
    const HWND hwnd = WindowFromDC (dc);
    RECT r {};
    if (hwnd == nullptr || ! GetClientRect (hwnd, &r)) return false;
    width = (int) (r.right - r.left);
    height = (int) (r.bottom - r.top);
    return width > 0 && height > 0;
}
}
#else
namespace maya
{
bool currentGLWindowSize (int&, int&) { return false; }
}
#endif
