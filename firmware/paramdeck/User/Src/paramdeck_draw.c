#include "paramdeck_draw.h"
#include "paramdeck_font.h"

static int clip_rect(const PdCanvas *canvas, int *x, int *y, int *width, int *height)
{
    int right;
    int bottom;
    if (canvas == 0 || canvas->pixels == 0 || *width <= 0 || *height <= 0) return 0;

    /* 先算原始右边界和下边界，再把矩形裁剪到屏幕范围内。 */
    right = *x + *width;
    bottom = *y + *height;
    if (right <= 0 || bottom <= 0 || *x >= (int)canvas->width || *y >= (int)canvas->height) return 0;
    if (*x < 0) *x = 0;
    if (*y < 0) *y = 0;
    if (right > (int)canvas->width) right = (int)canvas->width;
    if (bottom > (int)canvas->height) bottom = (int)canvas->height;
    *width = right - *x;
    *height = bottom - *y;
    return *width > 0 && *height > 0;
}

void PdCanvas_Init(PdCanvas *canvas, uint16_t *pixels, uint16_t width, uint16_t height)
{
    if (canvas == 0) return;
    canvas->pixels = pixels;
    canvas->width = width;
    canvas->height = height;
}

void PdCanvas_Clear(PdCanvas *canvas, PdColor color)
{
    uint32_t i;
    uint32_t count;
    if (canvas == 0 || canvas->pixels == 0) return;
    count = (uint32_t)canvas->width * (uint32_t)canvas->height;
    for (i = 0U; i < count; ++i) canvas->pixels[i] = color;
}

void PdCanvas_DrawPixel(PdCanvas *canvas, int x, int y, PdColor color)
{
    if (canvas == 0 || canvas->pixels == 0) return;
    if (x < 0 || y < 0 || x >= (int)canvas->width || y >= (int)canvas->height) return;

    /* 帧缓冲按行连续存放：第 y 行第 x 列 = y * width + x。 */
    canvas->pixels[(uint32_t)y * canvas->width + (uint32_t)x] = color;
}

void PdCanvas_FillRect(PdCanvas *canvas, int x, int y, int width, int height, PdColor color)
{
    int row;
    int col;
    if (!clip_rect(canvas, &x, &y, &width, &height)) return;
    for (row = 0; row < height; ++row) {
        for (col = 0; col < width; ++col) {
            canvas->pixels[(uint32_t)(y + row) * canvas->width + (uint32_t)(x + col)] = color;
        }
    }
}

void PdCanvas_DrawRect(PdCanvas *canvas, int x, int y, int width, int height, PdColor color)
{
    /* 矩形边框由上、下、左、右四条 1 像素宽的填充矩形组成。 */
    PdCanvas_FillRect(canvas, x, y, width, 1, color);
    PdCanvas_FillRect(canvas, x, y + height - 1, width, 1, color);
    PdCanvas_FillRect(canvas, x, y, 1, height, color);
    PdCanvas_FillRect(canvas, x + width - 1, y, 1, height, color);
}

void PdCanvas_DrawTextScaled(PdCanvas *canvas, int x, int y, const char *text, PdColor color, uint8_t scale)
{
    if (text == 0 || scale == 0U) return;
    while (*text != '\0') {
        const uint8_t *glyph = PdFont_GetGlyph(*text++);
        int row;
        int col;
        int dx;
        int dy;

        /* 字体是 5x5 点阵；点阵中的 1 会被画成 scale x scale 的色块。 */
        for (row = 0; row < 5; ++row) {
            for (col = 0; col < 5; ++col) {
                if ((glyph[row] & (uint8_t)(1U << (4 - col))) == 0U) continue;
                for (dy = 0; dy < (int)scale; ++dy) {
                    for (dx = 0; dx < (int)scale; ++dx) {
                        PdCanvas_DrawPixel(canvas, x + col * (int)scale + dx, y + row * (int)scale + dy, color);
                    }
                }
            }
        }
        x += 6 * (int)scale;
    }
}

void PdCanvas_DrawText(PdCanvas *canvas, int x, int y, const char *text, PdColor color)
{
    PdCanvas_DrawTextScaled(canvas, x, y, text, color, 1U);
}

void PdCanvas_DrawTextFit(PdCanvas *canvas, int x, int y, int width, const char *text, PdColor color, uint8_t scale)
{
    int max_chars;
    if (canvas == 0 || text == 0 || width <= 0 || scale == 0U) return;
    max_chars = width / (6 * (int)scale);
    while (*text != '\0' && max_chars > 0) {
        char one[2];
        one[0] = *text++;
        one[1] = '\0';
        PdCanvas_DrawTextScaled(canvas, x, y, one, color, scale);
        x += 6 * (int)scale;
        --max_chars;
    }
}
