#ifndef HEADER_B2_SCANLINE_SHADER
#define HEADER_B2_SCANLINE_SHADER

#include <memory>

// An OpenGL 2.1 display effect. Begin/End must surround only the screen draw,
// with its texture bound on texture unit 0. The previous program is restored.
class ScanlineShader {
  public:
    ScanlineShader();
    ~ScanlineShader();

    ScanlineShader(const ScanlineShader &) = delete;
    ScanlineShader &operator=(const ScanlineShader &) = delete;

    bool Begin(float strength, float num_scanlines);
    void End();

  private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

#endif
