#include "paramdeck_menu.h"
#include <stdio.h>

static PdMenuLevel *current_level(PdMenuNavigator *navigator)
{
    if (navigator == 0 || navigator->depth == 0U) return 0;
    return &navigator->levels[navigator->depth - 1U];
}

const PdMenuLevel *PdMenuNavigator_CurrentLevel(const PdMenuNavigator *navigator)
{
    if (navigator == 0 || navigator->depth == 0U) return 0;
    return &navigator->levels[navigator->depth - 1U];
}

static void clamp_selected(PdMenuLevel *level)
{
    if (level == 0 || level->count == 0U) return;
    if (level->selected >= level->count) level->selected = (uint16_t)(level->count - 1U);
}

static void keep_visible(PdMenuLevel *level)
{
    if (level == 0) return;
    if (level->selected < level->scroll) level->scroll = level->selected;
    if (level->selected >= (uint16_t)(level->scroll + PARAMDECK_MENU_VISIBLE_ROWS)) {
        level->scroll = (uint16_t)(level->selected - PARAMDECK_MENU_VISIBLE_ROWS + 1U);
    }
}

static void move_selection(PdMenuLevel *level, int direction)
{
    if (level == 0 || level->count == 0U) return;
    if (direction < 0) {
        if (level->selected > 0U) {
            --level->selected;
        } else {
            level->selected = (uint16_t)(level->count - 1U);
        }
    } else if (direction > 0) {
        if (level->selected + 1U < level->count) {
            ++level->selected;
        } else {
            level->selected = 0U;
        }
    }
    keep_visible(level);
}

static int input_delta(PdInput input)
{
    if (input == PD_INPUT_RIGHT || input == PD_INPUT_ENCODER_CW) return 1;
    if (input == PD_INPUT_LEFT || input == PD_INPUT_ENCODER_CCW) return -1;
    return 0;
}

static void adjust_item(const PdItem *item, int delta)
{
    if (item == 0 || delta == 0) return;
    switch (item->type) {
    case PD_ITEM_INT32:
        if (item->data.int32_value.value != 0) {
            int64_t next = (int64_t)*item->data.int32_value.value + (int64_t)item->data.int32_value.step * delta;
            if (next < item->data.int32_value.minimum) next = item->data.int32_value.minimum;
            if (next > item->data.int32_value.maximum) next = item->data.int32_value.maximum;
            *item->data.int32_value.value = (int32_t)next;
        }
        break;
    case PD_ITEM_UINT32:
        if (item->data.uint32_value.value != 0) {
            int64_t next = (int64_t)*item->data.uint32_value.value + (int64_t)item->data.uint32_value.step * delta;
            if (next < (int64_t)item->data.uint32_value.minimum) next = item->data.uint32_value.minimum;
            if (next > (int64_t)item->data.uint32_value.maximum) next = item->data.uint32_value.maximum;
            *item->data.uint32_value.value = (uint32_t)next;
        }
        break;
    case PD_ITEM_FLOAT:
        if (item->data.float_value.value != 0) {
            float next = *item->data.float_value.value + item->data.float_value.step * (float)delta;
            if (next < item->data.float_value.minimum) next = item->data.float_value.minimum;
            if (next > item->data.float_value.maximum) next = item->data.float_value.maximum;
            *item->data.float_value.value = next;
        }
        break;
    case PD_ITEM_BOOL:
        if (item->data.bool_value != 0) *item->data.bool_value = !*item->data.bool_value;
        break;
    case PD_ITEM_ENUM:
        if (item->data.enum_value.value != 0 && item->data.enum_value.count > 0U) {
            int32_t next = (int32_t)*item->data.enum_value.value + delta;
            if (next < 0) next = 0;
            if (next >= (int32_t)item->data.enum_value.count) next = (int32_t)item->data.enum_value.count - 1;
            *item->data.enum_value.value = (uint16_t)next;
        }
        break;
    default:
        break;
    }
}

static bool is_editable(const PdItem *item)
{
    return item != 0 && (item->type == PD_ITEM_INT32 || item->type == PD_ITEM_UINT32 ||
        item->type == PD_ITEM_FLOAT || item->type == PD_ITEM_BOOL || item->type == PD_ITEM_ENUM);
}

static void leave_custom(PdMenuNavigator *navigator)
{
    if (navigator == 0 || !navigator->custom_active) return;
    if (navigator->custom_page != 0 && navigator->custom_page->leave != 0) navigator->custom_page->leave();
    navigator->custom_page = 0;
    navigator->custom_active = false;
}

void PdMenuNavigator_Init(PdMenuNavigator *navigator, const PdMenu *root)
{
    uint8_t i;
    if (navigator == 0) return;
    for (i = 0U; i < PARAMDECK_MAX_MENU_DEPTH; ++i) {
        navigator->levels[i].items = 0;
        navigator->levels[i].count = 0U;
        navigator->levels[i].selected = 0U;
        navigator->levels[i].scroll = 0U;
        navigator->levels[i].title = 0;
    }
    navigator->depth = 0U;
    navigator->editing = false;
    navigator->custom_active = false;
    navigator->custom_page = 0;
    if (root != 0) {
        navigator->levels[0].items = root->items;
        navigator->levels[0].count = root->count;
        navigator->levels[0].title = root->title;
        navigator->depth = 1U;
    }
}

bool PdMenuNavigator_HandleInput(PdMenuNavigator *navigator, PdInput input)
{
    PdMenuLevel *level;
    const PdItem *item;
    if (navigator == 0 || input == PD_INPUT_NONE) return false;
    if (navigator->custom_active) {
        if (navigator->custom_page != 0 && navigator->custom_page->handle_input != 0 &&
            navigator->custom_page->handle_input(input)) {
            return true;
        }
        if (input == PD_INPUT_BACK || input == PD_INPUT_LEFT) {
            leave_custom(navigator);
            return true;
        }
        return false;
    }
    level = current_level(navigator);
    if (level == 0 || level->count == 0U) return false;
    clamp_selected(level);
    item = &level->items[level->selected];
    if (navigator->editing) {
        if (input == PD_INPUT_CONFIRM) {
            navigator->editing = false;
            return true;
        }
        if (input == PD_INPUT_BACK) {
            navigator->editing = false;
            return true;
        }
        if (PdInput_IsEditingStep(input)) {
            adjust_item(item, input_delta(input));
            return true;
        }
        return false;
    }
    if (input == PD_INPUT_UP || input == PD_INPUT_ENCODER_CCW) {
        move_selection(level, -1);
        return true;
    }
    if (input == PD_INPUT_DOWN || input == PD_INPUT_ENCODER_CW) {
        move_selection(level, 1);
        return true;
    }
    if (input == PD_INPUT_BACK || input == PD_INPUT_LEFT) {
        if (navigator->depth > 1U) {
            --navigator->depth;
            return true;
        }
        return false;
    }
    if (input != PD_INPUT_CONFIRM && input != PD_INPUT_RIGHT) return false;
    switch (item->type) {
    case PD_ITEM_SUBMENU:
        if (item->data.submenu.items != 0 && item->data.submenu.count > 0U &&
            navigator->depth < PARAMDECK_MAX_MENU_DEPTH) {
            PdMenuLevel *next = &navigator->levels[navigator->depth++];
            next->items = item->data.submenu.items;
            next->count = item->data.submenu.count;
            next->selected = 0U;
            next->scroll = 0U;
            next->title = item->label;
            return true;
        }
        return false;
    case PD_ITEM_ACTION:
        if (input == PD_INPUT_CONFIRM && item->data.action != 0) {
            item->data.action();
            return true;
        }
        return false;
    case PD_ITEM_CUSTOM_PAGE:
        if (item->data.custom_page != 0) {
            navigator->custom_page = item->data.custom_page;
            navigator->custom_active = true;
            if (navigator->custom_page->enter != 0) navigator->custom_page->enter();
            return true;
        }
        return false;
    default:
        if (is_editable(item)) {
            if (item->type == PD_ITEM_BOOL && input == PD_INPUT_CONFIRM) adjust_item(item, 1);
            else navigator->editing = true;
            return true;
        }
        return false;
    }
}

void PdMenuNavigator_Update(PdMenuNavigator *navigator, uint32_t now_ms)
{
    if (navigator != 0 && navigator->custom_active && navigator->custom_page != 0 &&
        navigator->custom_page->update != 0) {
        navigator->custom_page->update(now_ms);
    }
}

static const char *item_value_text(const PdItem *item, char *buffer, unsigned size)
{
    if (item == 0) return "";
    switch (item->type) {
    case PD_ITEM_SUBMENU:
        return "";
    case PD_ITEM_INT32:
        if (item->data.int32_value.value != 0) (void)snprintf(buffer, size, "%ld", (long)*item->data.int32_value.value);
        return buffer;
    case PD_ITEM_UINT32:
        if (item->data.uint32_value.value != 0) (void)snprintf(buffer, size, "%lu", (unsigned long)*item->data.uint32_value.value);
        return buffer;
    case PD_ITEM_FLOAT:
        if (item->data.float_value.value != 0) (void)snprintf(buffer, size, "%.1f", (double)*item->data.float_value.value);
        return buffer;
    case PD_ITEM_BOOL:
        return (item->data.bool_value != 0 && *item->data.bool_value) ? "ON" : "OFF";
    case PD_ITEM_ENUM:
        if (item->data.enum_value.labels != 0 && item->data.enum_value.value != 0 &&
            *item->data.enum_value.value < item->data.enum_value.count) {
            return item->data.enum_value.labels[*item->data.enum_value.value];
        }
        return "?";
    case PD_ITEM_ACTION:
        return "RUN";
    case PD_ITEM_READONLY:
        return item->data.readonly != 0 ? item->data.readonly : "";
    case PD_ITEM_CUSTOM_PAGE:
        return "";
    default:
        return "";
    }
}

void PdMenuNavigator_Draw(const PdMenuNavigator *navigator, PdCanvas *canvas)
{
    const PdMenuLevel *level;
    uint16_t i;
    int row_y;
    if (canvas == 0) return;
    if (navigator != 0 && navigator->custom_active && navigator->custom_page != 0) {
        if (navigator->custom_page->draw != 0) navigator->custom_page->draw(canvas);
        return;
    }
    level = PdMenuNavigator_CurrentLevel(navigator);
    PdCanvas_Clear(canvas, PD_COLOR_DARK);
    if (level == 0) return;
    PdCanvas_FillRect(canvas, 0, 0, (int)canvas->width, 18, PD_COLOR_SURFACE);
    PdCanvas_DrawTextFit(canvas, 4, 5, (int)canvas->width - 8, level->title != 0 ? level->title : "ParamDeck", PD_COLOR_WHITE, 1U);
    row_y = 23;
    for (i = level->scroll; i < level->count && i < (uint16_t)(level->scroll + PARAMDECK_MENU_VISIBLE_ROWS); ++i) {
        const PdItem *item = &level->items[i];
        char value[24] = "";
        const char *value_text = item_value_text(item, value, sizeof(value));
        int selected = i == level->selected;
        int y = row_y + (int)(i - level->scroll) * 15;
        if (selected) {
            PdCanvas_FillRect(canvas, 0, y - 2, (int)canvas->width, 13,
                navigator->editing ? PD_COLOR_MENU_EDIT : PD_COLOR_ACCENT);
        }
        PdCanvas_DrawTextFit(canvas, 4, y, 72, item->label != 0 ? item->label : "", selected ? PD_COLOR_WHITE : PD_COLOR_TEXT_DIM, 1U);
        PdCanvas_DrawTextFit(canvas, 82, y, 42, value_text, PD_COLOR_WHITE, 1U);
    }
    PdCanvas_FillRect(canvas, 0, (int)canvas->height - 14, (int)canvas->width, 14, PD_COLOR_BLACK);
    PdCanvas_DrawTextFit(canvas, 4, (int)canvas->height - 10, (int)canvas->width - 8,
        navigator != 0 && navigator->editing ? "LEFT RIGHT OK" : "UP DOWN OK BACK", PD_COLOR_TEXT_DIM, 1U);
}
