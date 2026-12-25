#include <shared/system.h>
#include <shared/testing.h>
#include "ScanlineShader.h"
#include <SDL.h>
#include <SDL_opengl.h>
#include <array>
#include <stdio.h>

static void Quad(float left, float bottom, float right, float top) {
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0);
    glVertex2f(left, bottom);
    glTexCoord2f(1, 0);
    glVertex2f(right, bottom);
    glTexCoord2f(1, 1);
    glVertex2f(right, top);
    glTexCoord2f(0, 1);
    glVertex2f(left, top);
    glEnd();
}

using Pixels = std::array<uint8_t, 64 * 64 * 4>;

static Pixels Render(ScanlineShader *shader, float strength, float lines, float offset = 0) {
    glClear(GL_COLOR_BUFFER_BIT);
    bool active = shader->Begin(strength, lines);
    TEST_EQ_UU(active, strength > 0);
    Quad(0, offset, 32, 64 + offset);
    if (active) {
        shader->End();
    }

    // A following UI draw must not inherit the screen effect.
    GLint program = -1;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    TEST_EQ_II(program, 0);
    Quad(32, 0, 64, 64);

    Pixels pixels;
    glReadPixels(0, 0, 64, 64, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    TEST_EQ_UU(glGetError(), GL_NO_ERROR);
    for (size_t y = 0; y < 64; ++y) {
        TEST_EQ_UU(pixels[(y * 64 + 48) * 4], 255);
    }
    return pixels;
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        printf("Skipping GPU test: %s\n", SDL_GetError());
        return 77;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 0);
    SDL_Window *window = SDL_CreateWindow("Scanline shader test", 0, 0, 64, 64,
                                           SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    SDL_GLContext context = window ? SDL_GL_CreateContext(window) : nullptr;
    if (!context) {
        printf("Skipping GPU test: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 77;
    }

    glViewport(0, 0, 64, 64);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, 64, 0, 64, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glEnable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    glColor4f(1, 1, 1, 1);

    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    const uint8_t white[] = {255, 255, 255, 128};
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    {
        ScanlineShader shader;
        Pixels plain = Render(&shader, 0, 32);
        Pixels full = Render(&shader, 1, 32);
        Pixels half = Render(&shader, .5f, 32);
        Pixels small = Render(&shader, 1, 64);
        Pixels scaled = Render(&shader, 1, 16);
        Pixels moved = Render(&shader, 1, 32, 3);
        Pixels clamped = Render(&shader, 2, 32);
        for (size_t y = 0; y < 64; ++y) {
            size_t i = (y * 64 + 16) * 4;
            TEST_EQ_UU(plain[i], 255);
            TEST_EQ_UU(small[i], 255);
            TEST_LE_UU(full[i + 3], 129);
            TEST_GE_UU(full[i + 3], 127);
            TEST_EQ_UU(full[i], clamped[i]);
            if (y % 2 == 0) {
                TEST_GE_UU(full[i], 254);
            } else {
                TEST_LE_UU(full[i], 1);
                TEST_GE_UU(half[i], 127);
                TEST_LE_UU(half[i], 129);
            }
            if (y % 4 < 2) {
                TEST_GE_UU(scaled[i], 210);
            } else {
                TEST_LE_UU(scaled[i], 45);
            }
            if (y >= 3) {
                TEST_EQ_UU(moved[i], full[((y - 3) * 64 + 16) * 4]);
            }
        }

        // Restore a nonzero program as well as the fixed-function pipeline.
        TEST_TRUE(shader.Begin(1, 32));
        GLint before = 0, after = 0;
        glGetIntegerv(GL_CURRENT_PROGRAM, &before);
        {
            ScanlineShader other;
            TEST_TRUE(other.Begin(.5f, 32));
            other.End();
        }
        glGetIntegerv(GL_CURRENT_PROGRAM, &after);
        TEST_EQ_II(before, after);
        shader.End();
    }

    glDeleteTextures(1, &texture);
    SDL_GL_DeleteContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    printf("Scanline GPU rendering tests passed.\n");
    return 0;
}
