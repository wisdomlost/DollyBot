#include "paramdeck_font.h"

const uint8_t *PdFont_GetGlyph(char c)
{
    static const uint8_t unknown[5] = {31, 17, 21, 17, 31};
    static const uint8_t space[5] = {0, 0, 0, 0, 0};
    static const uint8_t colon[5] = {0, 10, 0, 10, 0};
    static const uint8_t slash[5] = {1, 2, 4, 8, 16};
    static const uint8_t dash[5] = {0, 4, 4, 4, 0};
    static const uint8_t dot[5] = {0, 0, 0, 0, 4};
    static const uint8_t percent[5] = {25, 26, 4, 11, 19};
    static const uint8_t star[5] = {17, 10, 4, 10, 17};
    static const uint8_t letters[26][5] = {
        {14,17,31,17,17},{30,17,30,17,30},{15,16,16,16,15},
        {30,17,17,17,30},{31,16,30,16,31},{31,16,30,16,16},
        {15,16,23,17,15},{17,17,31,17,17},{31,4,4,4,31},
        {7,2,2,18,12},{17,18,28,18,17},{16,16,16,16,31},
        {17,27,21,17,17},{17,25,21,19,17},{14,17,17,17,14},
        {30,17,30,16,16},{14,17,17,19,15},{30,17,30,18,17},
        {15,16,14,1,30},{31,4,4,4,4},{17,17,17,17,14},
        {17,17,17,10,4},{17,17,21,27,17},{17,10,4,10,17},
        {17,10,4,4,4},{31,2,4,8,31}
    };
    static const uint8_t digits[10][5] = {
        {14,17,19,21,14},{4,12,4,4,14},{14,17,2,4,31},{30,1,14,1,30},
        {2,6,10,31,2},{31,16,30,1,30},{14,16,30,17,14},{31,1,2,4,4},
        {14,17,14,17,14},{14,17,15,1,30}
    };
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return letters[c - 'A'];
    if (c >= '0' && c <= '9') return digits[c - '0'];
    if (c == ' ') return space;
    if (c == ':') return colon;
    if (c == '/') return slash;
    if (c == '-') return dash;
    if (c == '.') return dot;
    if (c == '%') return percent;
    if (c == '*') return star;
    return unknown;
}
