#include <shared/system.h>
#include "ScanlineShader.h"
#include <SDL.h>
#include <SDL_opengl.h>
#include <algorithm>

static const char VERTEX_SHADER[] = R"glsl(#version 120
void main() {
    gl_Position = ftransform();
    gl_TexCoord[0] = gl_MultiTexCoord0;
    gl_FrontColor = gl_Color;
}
)glsl";

static const char FRAGMENT_SHADER[] = R"glsl(#version 120
uniform sampler2D screen_texture;
uniform float strength;
uniform float num_scanlines;

void main() {
    vec4 colour = texture2D(screen_texture, gl_TexCoord[0].st) * gl_Color;
    float line = gl_TexCoord[0].t * num_scanlines;

    // Fade out before the pattern falls below two pixels per scanline, to
    // avoid moire and flickering when the window is small or being resized.
    float visibility = 1.0 - smoothstep(0.5, 1.0, fwidth(line));
    float gap = 0.5 - 0.5 * sin(6.28318530718 * line);
    gl_FragColor = vec4(colour.rgb * (1.0 - strength * visibility * gap), colour.a);
}
)glsl";

struct ScanlineShader::Impl {
    // Load entry points through SDL: Windows only exports OpenGL 1.1 directly.
    PFNGLCREATESHADERPROC CreateShader = nullptr;
    PFNGLSHADERSOURCEPROC ShaderSource = nullptr;
    PFNGLCOMPILESHADERPROC CompileShader = nullptr;
    PFNGLGETSHADERIVPROC GetShaderiv = nullptr;
    PFNGLGETSHADERINFOLOGPROC GetShaderInfoLog = nullptr;
    PFNGLDELETESHADERPROC DeleteShader = nullptr;
    PFNGLCREATEPROGRAMPROC CreateProgram = nullptr;
    PFNGLATTACHSHADERPROC AttachShader = nullptr;
    PFNGLLINKPROGRAMPROC LinkProgram = nullptr;
    PFNGLGETPROGRAMIVPROC GetProgramiv = nullptr;
    PFNGLGETPROGRAMINFOLOGPROC GetProgramInfoLog = nullptr;
    PFNGLDELETEPROGRAMPROC DeleteProgram = nullptr;
    PFNGLUSEPROGRAMPROC UseProgram = nullptr;
    PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation = nullptr;
    PFNGLUNIFORM1IPROC Uniform1i = nullptr;
    PFNGLUNIFORM1FPROC Uniform1f = nullptr;

    bool attempted_init = false;
    SDL_Window *window = nullptr;
    SDL_GLContext context = nullptr;
    GLuint program = 0;
    GLint previous_program = 0;
    GLint texture_location = -1;
    GLint strength_location = -1;
    GLint num_scanlines_location = -1;

    ~Impl() {
        if (program) {
            SDL_Window *old_window = SDL_GL_GetCurrentWindow();
            SDL_GLContext old_context = SDL_GL_GetCurrentContext();
            // Each emulator window owns a separate GL context.
            if (SDL_GL_MakeCurrent(window, context) == 0) {
                DeleteProgram(program);
                SDL_GL_MakeCurrent(old_window, old_context);
            }
        }
    }

    GLuint Compile(GLenum type, const char *source) {
        GLuint shader = CreateShader(type);
        ShaderSource(shader, 1, &source, nullptr);
        CompileShader(shader);
        GLint compiled = GL_FALSE;
        GetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (!compiled) {
            char log[2048] = {};
            GetShaderInfoLog(shader, sizeof log, nullptr, log);
            SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "Scanlines unavailable: %s", log);
            DeleteShader(shader);
            return 0;
        }
        return shader;
    }

    void Init() {
        attempted_init = true;
        window = SDL_GL_GetCurrentWindow();
        context = SDL_GL_GetCurrentContext();

#define LOAD_GL(NAME)                                                                      \
    NAME = reinterpret_cast<decltype(NAME)>(SDL_GL_GetProcAddress("gl" #NAME));              \
    if (!NAME) {                                                                          \
        SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "Scanlines unavailable: missing gl" #NAME);    \
        return;                                                                           \
    }
        LOAD_GL(CreateShader);
        LOAD_GL(ShaderSource);
        LOAD_GL(CompileShader);
        LOAD_GL(GetShaderiv);
        LOAD_GL(GetShaderInfoLog);
        LOAD_GL(DeleteShader);
        LOAD_GL(CreateProgram);
        LOAD_GL(AttachShader);
        LOAD_GL(LinkProgram);
        LOAD_GL(GetProgramiv);
        LOAD_GL(GetProgramInfoLog);
        LOAD_GL(DeleteProgram);
        LOAD_GL(UseProgram);
        LOAD_GL(GetUniformLocation);
        LOAD_GL(Uniform1i);
        LOAD_GL(Uniform1f);
#undef LOAD_GL

        GLuint vertex = Compile(GL_VERTEX_SHADER, VERTEX_SHADER);
        if (!vertex) {
            return;
        }
        GLuint fragment = Compile(GL_FRAGMENT_SHADER, FRAGMENT_SHADER);
        if (!fragment) {
            DeleteShader(vertex);
            return;
        }

        program = CreateProgram();
        AttachShader(program, vertex);
        AttachShader(program, fragment);
        LinkProgram(program);
        DeleteShader(vertex);
        DeleteShader(fragment);

        GLint linked = GL_FALSE;
        GetProgramiv(program, GL_LINK_STATUS, &linked);
        if (!linked) {
            char log[2048] = {};
            GetProgramInfoLog(program, sizeof log, nullptr, log);
            SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "Scanlines unavailable: %s", log);
            DeleteProgram(program);
            program = 0;
            return;
        }

        texture_location = GetUniformLocation(program, "screen_texture");
        strength_location = GetUniformLocation(program, "strength");
        num_scanlines_location = GetUniformLocation(program, "num_scanlines");
    }
};

ScanlineShader::ScanlineShader()
    : m_impl(std::make_unique<Impl>()) {
}

ScanlineShader::~ScanlineShader() = default;

bool ScanlineShader::Begin(float strength, float num_scanlines) {
    if (strength <= 0.f || num_scanlines <= 0.f) {
        return false;
    }
    if (!m_impl->attempted_init) {
        m_impl->Init();
    }
    if (!m_impl->program) {
        return false;
    }

    glGetIntegerv(GL_CURRENT_PROGRAM, &m_impl->previous_program);
    m_impl->UseProgram(m_impl->program);
    m_impl->Uniform1i(m_impl->texture_location, 0);
    m_impl->Uniform1f(m_impl->strength_location, std::clamp(strength, 0.f, 1.f));
    m_impl->Uniform1f(m_impl->num_scanlines_location, num_scanlines);
    return true;
}

void ScanlineShader::End() {
    m_impl->UseProgram((GLuint)m_impl->previous_program);
}
