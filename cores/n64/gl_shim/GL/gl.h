// FreeFlow: the Windows SDK hides <GL/gl.h> from UWP builds. The OpenGL 1.1 declarations are
// plain imports from opengl32 (Mesa's, on Xbox), so the real header is included with the desktop
// API partition switched on just for this include.
#pragma once
#pragma push_macro("WINAPI_FAMILY")
#undef WINAPI_FAMILY
#define WINAPI_FAMILY WINAPI_FAMILY_DESKTOP_APP
#include FF_SDK_GL_H
#pragma pop_macro("WINAPI_FAMILY")