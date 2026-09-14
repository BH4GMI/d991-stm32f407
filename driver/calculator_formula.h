#ifndef CALCULATOR_FORMULA_H
#define CALCULATOR_FORMULA_H

#include "calculator_ui_render.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CALCULATOR_FORMULA_NODE_CAPACITY 192u
#define CALCULATOR_FORMULA_TEXT_CAPACITY 512u
#define CALCULATOR_FORMULA_GROUP_OPEN '\x1e'
#define CALCULATOR_FORMULA_GROUP_CLOSE '\x1f'
#define CALCULATOR_FORMULA_FRACTION_TEMPLATE "\x1e\x1f/\x1e\x1f"
#define CALCULATOR_FORMULA_POWER_TEMPLATE "^\x1e\x1f"
#define CALCULATOR_FORMULA_INTEGRAL_TEMPLATE "int(\x1e\x1f,\x1e\x1f,\x1e\x1f)"

typedef struct {
    calculator_ui_layout_node_t layout;
    uint16_t source_start;
    uint16_t source_end;
    uint16_t separator;
} calculator_formula_node_t;

typedef struct {
    calculator_formula_node_t nodes[CALCULATOR_FORMULA_NODE_CAPACITY];
    char text[CALCULATOR_FORMULA_TEXT_CAPACITY];
    uint16_t node_count;
    uint16_t text_used;
    bool complete;
} calculator_formula_t;

bool calculator_formula_parse(calculator_formula_t *formula, const char *source);
bool calculator_formula_export_expression(const char *source, char *destination,
                                          size_t capacity);
const calculator_ui_layout_node_t *calculator_formula_root(const calculator_formula_t *formula);
const calculator_formula_node_t *calculator_formula_node(
    const calculator_ui_layout_node_t *layout);

#ifdef __cplusplus
}
#endif

#endif
