#pragma once
/**
 * @file gfx.hpp
 * @brief Framebuffer monocromatico 128x64 no formato nativo do SSD1306
 *        (8 paginas de 8 linhas; 1 byte = 1 coluna de 8 pixels, bit0 em cima)
 *        e primitivas de desenho. Portavel: o mesmo codigo gera as previas no PC.
 *
 * Fonte 5x7 (celula 6x8). Caracteres especiais:
 *   \x80 seta cima  \x81 seta baixo  \x82 seta direita  \x83 seta esquerda
 *   \x84 circulo cheio (REC)  \x85 micro (u)  \x86 marca (check)  \x87 grau
 */
#include <cstddef>
#include <cstdint>

namespace pearl
{

class Gfx
{
public:
    static constexpr int W = 128;
    static constexpr int H = 64;
    static constexpr int PAGES = H / 8;
    static constexpr int CHAR_W = 6;
    static constexpr int CHAR_H = 8;

    void clear() { for (auto& b : fb_) b = 0; }
    void pixel(int x, int y, bool on = true);
    bool get(int x, int y) const;
    void hline(int x0, int x1, int y, bool on = true);
    void vline(int x, int y0, int y1, bool on = true);
    void dotted_hline(int x0, int x1, int y, int period = 3);
    void rect(int x, int y, int w, int h, bool on = true);
    void fill_rect(int x, int y, int w, int h, bool on = true);
    void invert_rect(int x, int y, int w, int h);
    void line(int x0, int y0, int x1, int y1, bool on = true);
    /// Desenha texto; retorna x final. scale 1 = 6x8, 2 = 12x16.
    int text(int x, int y, const char* s, int scale = 1, bool on = true);
    int textf(int x, int y, const char* fmt, ...);
    static int text_width(const char* s, int scale = 1);
    /// Texto centralizado horizontalmente.
    void text_center(int y, const char* s, int scale = 1);
    /// Texto alinhado a direita terminando em x_right (exclusivo).
    void text_right(int x_right, int y, const char* s, int scale = 1);

    const uint8_t* data() const { return fb_; }
    uint8_t* page(int p) { return fb_ + p * W; }
    const uint8_t* page(int p) const { return fb_ + p * W; }

private:
    void glyph(int x, int y, unsigned char c, int scale, bool on);
    uint8_t fb_[W * PAGES] = {};
};

} // namespace pearl
