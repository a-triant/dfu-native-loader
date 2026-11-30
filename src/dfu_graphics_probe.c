/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <SDL.h>

#include <stdio.h>

int main(void)
{
    SDL_version version;
    SDL_GetVersion(&version);
    printf("SDL=%u.%u.%u EGL_error=0x%x GLES_context_query=%s\n",
           version.major, version.minor, version.patch,
           (unsigned)eglGetError(),
           glGetString(GL_VERSION) ? "available" : "no-current-context");
    return 0;
}
