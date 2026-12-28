#include "paramdeck.h"
#include "paramdeck_ui.h"

static PdMenuNavigator g_navigator;
static PdCanvas g_canvas;
static bool g_needs_redraw;

bool ParamDeck_Init(void)
{
    PdMenuNavigator_Init(&g_navigator, ParamDeckUi_GetRootMenu());
    g_needs_redraw = true;
    return PdPort_DisplayInit();
}

void ParamDeck_HandleInput(PdInput input)
{
    if (PdMenuNavigator_HandleInput(&g_navigator, input)) g_needs_redraw = true;
}

void ParamDeck_Update(uint32_t now_ms)
{
    PdMenuNavigator_Update(&g_navigator, now_ms);
}

bool ParamDeck_NeedsRedraw(void)
{
    return g_needs_redraw;
}

void ParamDeck_Render(uint16_t *framebuffer)
{
    PdCanvas_Init(&g_canvas, framebuffer, PARAMDECK_SCREEN_WIDTH, PARAMDECK_SCREEN_HEIGHT);
    PdMenuNavigator_Draw(&g_navigator, &g_canvas);
}

void ParamDeck_ClearRedraw(void)
{
    g_needs_redraw = false;
}

void ParamDeck_RequestRedraw(void)
{
    g_needs_redraw = true;
}
