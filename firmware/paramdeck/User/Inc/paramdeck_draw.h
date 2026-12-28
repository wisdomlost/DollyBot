#ifndef PARAMDECK_DRAW_H
#define PARAMDECK_DRAW_H

#include "paramdeck_config.h"
#include <stdint.h>

typedef struct {
    uint16_t x;
    uint16_t y;
    uint16_t width;
    uint16_t height;
} PdRect;

typedef struct {
    uint16_t *pixels;
    uint16_t width;
    uint16_t height;
} PdCanvas;

/* 初始化画布：pixels 指向 RGB565 帧缓冲，width/height 是屏幕像素尺寸。 */
void PdCanvas_Init(PdCanvas *canvas, uint16_t *pixels, uint16_t width, uint16_t height);

/* 清屏：把整块画布填成同一种颜色。 */
void PdCanvas_Clear(PdCanvas *canvas, PdColor color);

/* 画单个像素：坐标原点在左上角，x 向右增加，y 向下增加。超出屏幕会被忽略。 */
void PdCanvas_DrawPixel(PdCanvas *canvas, int x, int y, PdColor color);

/* 填充矩形：从左上角 (x, y) 开始，填满 width x height 区域，超出屏幕部分会自动裁剪。 */
void PdCanvas_FillRect(PdCanvas *canvas, int x, int y, int width, int height, PdColor color);

/* 画矩形边框：只画外框，不填充内部；width/height 包含边框本身。 */
void PdCanvas_DrawRect(PdCanvas *canvas, int x, int y, int width, int height, PdColor color);

/* 画普通 5x5 字体文本：每个字符占 6 像素宽，包含 1 像素字符间距。 */
void PdCanvas_DrawText(PdCanvas *canvas, int x, int y, const char *text, PdColor color);

/* 按整数倍放大文字：scale=1 是原始大小，scale=2 时字符点阵和间距都会放大 2 倍。 */
void PdCanvas_DrawTextScaled(PdCanvas *canvas, int x, int y, const char *text, PdColor color, uint8_t scale);

/* 在指定宽度内画文字：按字符数截断，避免文本画到右侧区域之外。 */
void PdCanvas_DrawTextFit(PdCanvas *canvas, int x, int y, int width, const char *text, PdColor color, uint8_t scale);

#endif
