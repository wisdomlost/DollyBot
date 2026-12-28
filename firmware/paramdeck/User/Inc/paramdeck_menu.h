#ifndef PARAMDECK_MENU_H
#define PARAMDECK_MENU_H

#include "paramdeck_config.h"
#include "paramdeck_draw.h"
#include "paramdeck_input.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PD_ITEM_SUBMENU = 0,
    PD_ITEM_INT32,
    PD_ITEM_UINT32,
    PD_ITEM_FLOAT,
    PD_ITEM_BOOL,
    PD_ITEM_ENUM,
    PD_ITEM_ACTION,
    PD_ITEM_READONLY,
    PD_ITEM_CUSTOM_PAGE
} PdItemType;

typedef struct PdItem PdItem;
typedef struct PdMenu PdMenu;

typedef struct {
    void (*enter)(void);
    void (*leave)(void);
    void (*update)(uint32_t now_ms);
    void (*draw)(PdCanvas *canvas);
    bool (*handle_input)(PdInput input);
} PdCustomPage;

typedef struct {
    const char *const *labels;
    uint16_t count;
    uint16_t *value;
} PdEnumBinding;

struct PdMenu {
    const char *title;
    const PdItem *items;
    uint16_t count;
};

struct PdItem {
    const char *label;
    PdItemType type;
    union {
        struct {
            const PdItem *items;
            uint16_t count;
        } submenu;
        struct {
            int32_t *value;
            int32_t minimum;
            int32_t maximum;
            int32_t step;
        } int32_value;
        struct {
            uint32_t *value;
            uint32_t minimum;
            uint32_t maximum;
            uint32_t step;
        } uint32_value;
        struct {
            float *value;
            float minimum;
            float maximum;
            float step;
        } float_value;
        bool *bool_value;
        PdEnumBinding enum_value;
        void (*action)(void);
        const char *readonly;
        const PdCustomPage *custom_page;
    } data;
};

typedef struct {
    const PdItem *items;
    uint16_t count;
    uint16_t selected;
    uint16_t scroll;
    const char *title;
} PdMenuLevel;

typedef struct {
    PdMenuLevel levels[PARAMDECK_MAX_MENU_DEPTH];
    uint8_t depth;
    bool editing;
    bool custom_active;
    const PdCustomPage *custom_page;
} PdMenuNavigator;

#define PD_ARRAY_COUNT(array) ((uint16_t)(sizeof(array) / sizeof((array)[0])))
#define PD_SUBMENU(label_text, items_array) { (label_text), PD_ITEM_SUBMENU, { .submenu = { (items_array), PD_ARRAY_COUNT(items_array) } } }
#define PD_INT32(label_text, value_ptr, min_value, max_value, step_value) { (label_text), PD_ITEM_INT32, { .int32_value = { (value_ptr), (min_value), (max_value), (step_value) } } }
#define PD_UINT32(label_text, value_ptr, min_value, max_value, step_value) { (label_text), PD_ITEM_UINT32, { .uint32_value = { (value_ptr), (min_value), (max_value), (step_value) } } }
#define PD_FLOAT(label_text, value_ptr, min_value, max_value, step_value) { (label_text), PD_ITEM_FLOAT, { .float_value = { (value_ptr), (min_value), (max_value), (step_value) } } }
#define PD_BOOL(label_text, value_ptr) { (label_text), PD_ITEM_BOOL, { .bool_value = (value_ptr) } }
#define PD_ENUM(label_text, value_ptr, labels_array) { (label_text), PD_ITEM_ENUM, { .enum_value = { (labels_array), PD_ARRAY_COUNT(labels_array), (value_ptr) } } }
#define PD_ACTION(label_text, function) { (label_text), PD_ITEM_ACTION, { .action = (function) } }
#define PD_READONLY(label_text, text_value) { (label_text), PD_ITEM_READONLY, { .readonly = (text_value) } }
#define PD_CUSTOM_PAGE(label_text, page_ptr) { (label_text), PD_ITEM_CUSTOM_PAGE, { .custom_page = (page_ptr) } }
#define PD_DEFINE_ROOT_MENU(name, title_text, items_array) const PdMenu name = { (title_text), (items_array), PD_ARRAY_COUNT(items_array) }

void PdMenuNavigator_Init(PdMenuNavigator *navigator, const PdMenu *root);
bool PdMenuNavigator_HandleInput(PdMenuNavigator *navigator, PdInput input);
void PdMenuNavigator_Update(PdMenuNavigator *navigator, uint32_t now_ms);
void PdMenuNavigator_Draw(const PdMenuNavigator *navigator, PdCanvas *canvas);
const PdMenuLevel *PdMenuNavigator_CurrentLevel(const PdMenuNavigator *navigator);

#endif
