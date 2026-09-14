#include "calculator_ui_latex.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#define LATEX_NONE UINT16_MAX
#define LATEX_SCRIPT_ADVANCE 5u
#define LATEX_SCRIPT_WIDTH 4u
#define LATEX_SCRIPT_HEIGHT 5u
#define LATEX_SCRIPT_RISE 3u
#define LATEX_FRACTION_PADDING 2u
#define LATEX_FRACTION_GAP 0u
#define LATEX_ARRAY_COLUMN_GAP 6u
#define LATEX_ARRAY_RULE_GAP 4u
#define LATEX_ARRAY_ROW_GAP 0u

typedef struct {
    calculator_ui_latex_t *document;
    const char *source;
    const char *cursor;
    calculator_ui_latex_error_t *error;
    calculator_ui_latex_status_t status;
} latex_parser_t;

static const uint8_t script_digits[10][LATEX_SCRIPT_HEIGHT] = {
    {0x6u, 0x9u, 0xbu, 0xdu, 0x6u},
    {0x2u, 0x6u, 0x2u, 0x2u, 0x7u},
    {0xeu, 0x1u, 0x6u, 0x8u, 0xfu},
    {0xeu, 0x1u, 0x6u, 0x1u, 0xeu},
    {0x9u, 0x9u, 0xfu, 0x1u, 0x1u},
    {0xfu, 0x8u, 0xeu, 0x1u, 0xeu},
    {0x7u, 0x8u, 0xeu, 0x9u, 0x6u},
    {0xfu, 0x1u, 0x2u, 0x4u, 0x4u},
    {0x6u, 0x9u, 0x6u, 0x9u, 0x6u},
    {0x6u, 0x9u, 0x7u, 0x1u, 0xeu}
};

static void fail(latex_parser_t *parser, calculator_ui_latex_status_t status)
{
    if (parser->status != CALCULATOR_UI_LATEX_OK) return;
    parser->status = status;
    if (parser->error != NULL) {
        size_t offset = (size_t)(parser->cursor - parser->source);
        parser->error->status = status;
        parser->error->byte_offset = offset > UINT16_MAX ? UINT16_MAX :
                                                           (uint16_t)offset;
    }
}

static uint16_t allocate_node(latex_parser_t *parser, uint8_t type)
{
    calculator_ui_latex_node_t *node;
    uint16_t index;
    if (parser->document->node_count >= CALCULATOR_UI_LATEX_MAX_NODES) {
        fail(parser, CALCULATOR_UI_LATEX_ERROR_CAPACITY);
        return LATEX_NONE;
    }
    index = parser->document->node_count++;
    node = &parser->document->nodes[index];
    memset(node, 0, sizeof(*node));
    node->type = type;
    node->first = LATEX_NONE;
    node->second = LATEX_NONE;
    node->next = LATEX_NONE;
    return index;
}

static uint16_t add_text(latex_parser_t *parser, const char *text, size_t length)
{
    uint16_t node_index;
    calculator_ui_latex_node_t *node;
    if (length == 0u || length + 1u > CALCULATOR_UI_LATEX_MAX_TEXT -
                                      parser->document->text_used) {
        fail(parser, length == 0u ? CALCULATOR_UI_LATEX_ERROR_SYNTAX :
                                   CALCULATOR_UI_LATEX_ERROR_CAPACITY);
        return LATEX_NONE;
    }
    node_index = allocate_node(parser, CALCULATOR_UI_LATEX_NODE_TEXT);
    if (node_index == LATEX_NONE) return LATEX_NONE;
    node = &parser->document->nodes[node_index];
    node->text_offset = parser->document->text_used;
    memcpy(parser->document->text + parser->document->text_used, text, length);
    parser->document->text[parser->document->text_used + length] = '\0';
    parser->document->text_used = (uint16_t)(parser->document->text_used +
                                             length + 1u);
    return node_index;
}

static bool starts_with(const char *cursor, const char *value)
{
    return strncmp(cursor, value, strlen(value)) == 0;
}

static uint16_t parse_sequence(latex_parser_t *parser, bool grouped,
                               bool array_cell);

static uint16_t parse_required_group(latex_parser_t *parser)
{
    uint16_t result;
    if (*parser->cursor != '{') {
        fail(parser, CALCULATOR_UI_LATEX_ERROR_SYNTAX);
        return LATEX_NONE;
    }
    ++parser->cursor;
    result = parse_sequence(parser, true, false);
    if (parser->status != CALCULATOR_UI_LATEX_OK) return LATEX_NONE;
    if (*parser->cursor != '}') {
        fail(parser, CALCULATOR_UI_LATEX_ERROR_SYNTAX);
        return LATEX_NONE;
    }
    ++parser->cursor;
    return result;
}

static bool parse_alignment(latex_parser_t *parser,
                            calculator_ui_latex_array_t *array)
{
    bool have_column = false;
    if (*parser->cursor != '{') return false;
    ++parser->cursor;
    while (*parser->cursor != '\0' && *parser->cursor != '}') {
        char value = *parser->cursor++;
        if (value == '|') {
            if (!have_column) return false;
            array->rules_after |= (uint8_t)(1u << (array->columns - 1u));
            continue;
        }
        if (value != 'l' && value != 'c' && value != 'r') return false;
        if (array->columns >= CALCULATOR_UI_LATEX_MAX_COLUMNS) return false;
        array->alignment[array->columns++] = (uint8_t)value;
        have_column = true;
    }
    if (*parser->cursor != '}' || array->columns == 0u) return false;
    ++parser->cursor;
    return true;
}

static uint16_t parse_array(latex_parser_t *parser)
{
    calculator_ui_latex_array_t *array;
    uint16_t node_index;
    uint8_t row = 0u;
    uint8_t column = 0u;
    if (!starts_with(parser->cursor, "{array}")) {
        fail(parser, CALCULATOR_UI_LATEX_ERROR_UNSUPPORTED);
        return LATEX_NONE;
    }
    parser->cursor += 7;
    if (parser->document->array_count >= CALCULATOR_UI_LATEX_MAX_ARRAYS) {
        fail(parser, CALCULATOR_UI_LATEX_ERROR_CAPACITY);
        return LATEX_NONE;
    }
    array = &parser->document->arrays[parser->document->array_count];
    memset(array, 0, sizeof(*array));
    memset(array->cells, 0xff, sizeof(array->cells));
    if (!parse_alignment(parser, array)) {
        fail(parser, CALCULATOR_UI_LATEX_ERROR_SYNTAX);
        return LATEX_NONE;
    }
    node_index = allocate_node(parser, CALCULATOR_UI_LATEX_NODE_ARRAY);
    if (node_index == LATEX_NONE) return LATEX_NONE;
    parser->document->nodes[node_index].option = parser->document->array_count++;
    while (parser->status == CALCULATOR_UI_LATEX_OK) {
        uint16_t cell;
        if (row >= CALCULATOR_UI_LATEX_MAX_ROWS || column >= array->columns) {
            fail(parser, CALCULATOR_UI_LATEX_ERROR_CAPACITY);
            break;
        }
        cell = parse_sequence(parser, false, true);
        if (cell == LATEX_NONE) break;
        array->cells[row][column] = cell;
        if (*parser->cursor == '&') {
            ++parser->cursor;
            ++column;
            continue;
        }
        if (starts_with(parser->cursor, "\\\\")) {
            parser->cursor += 2;
            ++row;
            column = 0u;
            continue;
        }
        if (starts_with(parser->cursor, "\\end{array}")) {
            parser->cursor += 11;
            array->rows = (uint8_t)(row + 1u);
            return node_index;
        }
        fail(parser, CALCULATOR_UI_LATEX_ERROR_SYNTAX);
    }
    return LATEX_NONE;
}

static uint16_t parse_command(latex_parser_t *parser)
{
    static const struct {
        const char *command;
        const char *text;
    } symbols[] = {
        {"times", "\xc3\x97"}, {"cdot", "\xc2\xb7"},
        {"le", "\xe2\x89\xa4"}, {"ge", "\xe2\x89\xa5"},
        {"neq", "\xe2\x89\xa0"}, {"pi", "\xcf\x80"},
        {"omega", "\xcf\x89"}
    };
    size_t index;
    ++parser->cursor;
    if (starts_with(parser->cursor, "frac")) {
        uint16_t node_index;
        parser->cursor += 4;
        node_index = allocate_node(parser, CALCULATOR_UI_LATEX_NODE_FRACTION);
        if (node_index == LATEX_NONE) return LATEX_NONE;
        parser->document->nodes[node_index].first = parse_required_group(parser);
        parser->document->nodes[node_index].second = parse_required_group(parser);
        return parser->status == CALCULATOR_UI_LATEX_OK ? node_index : LATEX_NONE;
    }
    if (starts_with(parser->cursor, "sqrt")) {
        uint16_t node_index;
        parser->cursor += 4;
        node_index = allocate_node(parser, CALCULATOR_UI_LATEX_NODE_ROOT);
        if (node_index == LATEX_NONE) return LATEX_NONE;
        parser->document->nodes[node_index].first = parse_required_group(parser);
        return parser->status == CALCULATOR_UI_LATEX_OK ? node_index : LATEX_NONE;
    }
    if (starts_with(parser->cursor, "begin")) {
        parser->cursor += 5;
        return parse_array(parser);
    }
    for (index = 0u; index < sizeof(symbols) / sizeof(symbols[0]); ++index) {
        size_t length = strlen(symbols[index].command);
        if (strncmp(parser->cursor, symbols[index].command, length) == 0 &&
            !((*parser->cursor >= 'a' && *parser->cursor <= 'z') &&
              parser->cursor[length] >= 'a' && parser->cursor[length] <= 'z')) {
            parser->cursor += length;
            return add_text(parser, symbols[index].text,
                            strlen(symbols[index].text));
        }
    }
    if (*parser->cursor == '{' || *parser->cursor == '}' ||
        *parser->cursor == '_' || *parser->cursor == '^' ||
        *parser->cursor == '&' || *parser->cursor == '\\') {
        char escaped = *parser->cursor++;
        return add_text(parser, &escaped, 1u);
    }
    fail(parser, CALCULATOR_UI_LATEX_ERROR_UNSUPPORTED);
    return LATEX_NONE;
}

static uint16_t parse_atom(latex_parser_t *parser)
{
    uint16_t result;
    const char *start;
    if (*parser->cursor == '{') return parse_required_group(parser);
    if (*parser->cursor == '\\') return parse_command(parser);
    if (*parser->cursor == '\0' || *parser->cursor == '}' ||
        *parser->cursor == '&' || *parser->cursor == '^' ||
        *parser->cursor == '_') {
        fail(parser, CALCULATOR_UI_LATEX_ERROR_SYNTAX);
        return LATEX_NONE;
    }
    start = parser->cursor;
    while (*parser->cursor != '\0' && *parser->cursor != '{' &&
           *parser->cursor != '}' && *parser->cursor != '\\' &&
           *parser->cursor != '&' && *parser->cursor != '^' &&
           *parser->cursor != '_') {
        if ((uint8_t)*parser->cursor < 0x80u) {
            ++parser->cursor;
        } else {
            uint8_t lead = (uint8_t)*parser->cursor;
            size_t length = lead < 0xe0u ? 2u : lead < 0xf0u ? 3u : 4u;
            size_t index;
            for (index = 1u; index < length; ++index) {
                if ((uint8_t)parser->cursor[index] < 0x80u ||
                    ((uint8_t)parser->cursor[index] & 0xc0u) != 0x80u) {
                    fail(parser, CALCULATOR_UI_LATEX_ERROR_SYNTAX);
                    return LATEX_NONE;
                }
            }
            parser->cursor += length;
        }
    }
    result = add_text(parser, start, (size_t)(parser->cursor - start));
    return result;
}

static uint16_t parse_script_atom(latex_parser_t *parser)
{
    const char *start = parser->cursor;
    size_t length;
    if (*start == '{') return parse_required_group(parser);
    if (*start == '\\') return parse_command(parser);
    if (*start == '\0' || *start == '}' || *start == '&' ||
        *start == '^' || *start == '_') {
        fail(parser, CALCULATOR_UI_LATEX_ERROR_SYNTAX);
        return LATEX_NONE;
    }
    if ((uint8_t)*start < 0x80u) length = 1u;
    else {
        uint8_t lead = (uint8_t)*start;
        size_t index;
        length = lead < 0xe0u ? 2u : lead < 0xf0u ? 3u : 4u;
        for (index = 1u; index < length; ++index) {
            if ((uint8_t)start[index] < 0x80u ||
                ((uint8_t)start[index] & 0xc0u) != 0x80u) {
                fail(parser, CALCULATOR_UI_LATEX_ERROR_SYNTAX);
                return LATEX_NONE;
            }
        }
    }
    parser->cursor += length;
    return add_text(parser, start, length);
}

static uint16_t parse_sequence(latex_parser_t *parser, bool grouped,
                               bool array_cell)
{
    uint16_t row_index = allocate_node(parser, CALCULATOR_UI_LATEX_NODE_ROW);
    uint16_t tail = LATEX_NONE;
    if (row_index == LATEX_NONE) return LATEX_NONE;
    while (parser->status == CALCULATOR_UI_LATEX_OK) {
        uint16_t atom;
        if (*parser->cursor == '\0' || (grouped && *parser->cursor == '}') ||
            (array_cell && (*parser->cursor == '&' ||
             starts_with(parser->cursor, "\\\\") ||
             starts_with(parser->cursor, "\\end{array}")))) break;
        atom = parse_atom(parser);
        if (atom == LATEX_NONE) break;
        while (*parser->cursor == '^' || *parser->cursor == '_') {
            uint8_t option = *parser->cursor++ == '^' ? 1u : 0u;
            uint16_t script;
            uint16_t script_node;
            script = parse_script_atom(parser);
            if (script == LATEX_NONE) return LATEX_NONE;
            script_node = allocate_node(parser, CALCULATOR_UI_LATEX_NODE_SCRIPT);
            if (script_node == LATEX_NONE) return LATEX_NONE;
            parser->document->nodes[script_node].first = atom;
            parser->document->nodes[script_node].second = script;
            parser->document->nodes[script_node].option = option;
            atom = script_node;
        }
        if (tail == LATEX_NONE) parser->document->nodes[row_index].first = atom;
        else parser->document->nodes[tail].next = atom;
        tail = atom;
    }
    if (parser->document->nodes[row_index].first == LATEX_NONE) {
        return add_text(parser, " ", 1u);
    }
    return row_index;
}

calculator_ui_latex_status_t calculator_ui_latex_parse(
    calculator_ui_latex_t *document, const char *source,
    calculator_ui_latex_error_t *error)
{
    latex_parser_t parser;
    size_t length;
    if (error != NULL) {
        error->status = CALCULATOR_UI_LATEX_OK;
        error->byte_offset = 0u;
    }
    if (document == NULL || source == NULL) return CALCULATOR_UI_LATEX_ERROR_ARGUMENT;
    length = strlen(source);
    if (length == 0u || length > CALCULATOR_UI_LATEX_MAX_INPUT) {
        if (error != NULL) error->status = length == 0u ?
            CALCULATOR_UI_LATEX_ERROR_SYNTAX : CALCULATOR_UI_LATEX_ERROR_CAPACITY;
        return error != NULL ? error->status : CALCULATOR_UI_LATEX_ERROR_CAPACITY;
    }
    memset(document, 0, sizeof(*document));
    parser.document = document;
    parser.source = source;
    parser.cursor = source;
    parser.error = error;
    parser.status = CALCULATOR_UI_LATEX_OK;
    document->root = parse_sequence(&parser, false, false);
    if (parser.status == CALCULATOR_UI_LATEX_OK && *parser.cursor != '\0') {
        fail(&parser, CALCULATOR_UI_LATEX_ERROR_SYNTAX);
    }
    return parser.status;
}

static bool simple_script_text(const calculator_ui_latex_t *document,
                               uint16_t node_index, const char **text)
{
    const calculator_ui_latex_node_t *node;
    if (node_index == LATEX_NONE || node_index >= document->node_count) return false;
    node = &document->nodes[node_index];
    if (node->type == CALCULATOR_UI_LATEX_NODE_ROW && node->first != LATEX_NONE &&
        document->nodes[node->first].next == LATEX_NONE) {
        node = &document->nodes[node->first];
    }
    if (node->type != CALCULATOR_UI_LATEX_NODE_TEXT) return false;
    *text = document->text + node->text_offset;
    while (**text != '\0') {
        char value = **text;
        if ((value < '0' || value > '9') && value != '-' && value != '+') return false;
        ++*text;
    }
    *text = document->text + node->text_offset;
    return true;
}

static calculator_ui_latex_status_t measure_node(
    calculator_ui_latex_t *document, uint16_t node_index,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font)
{
    calculator_ui_latex_node_t *node;
    if (node_index == LATEX_NONE || node_index >= document->node_count) {
        return CALCULATOR_UI_LATEX_ERROR_SYNTAX;
    }
    node = &document->nodes[node_index];
    if (node->type == CALCULATOR_UI_LATEX_NODE_TEXT) {
        calculator_ui_text_metrics_t metrics;
        if (!calculator_ui_text_measure(document->text + node->text_offset,
                                        font, text_font, false, &metrics)) {
            return CALCULATOR_UI_LATEX_ERROR_GLYPH;
        }
        node->metrics.width = metrics.width;
        node->metrics.height = metrics.height;
        node->metrics.baseline = (uint16_t)(metrics.height - 1u);
        return CALCULATOR_UI_LATEX_OK;
    }
    if (node->type == CALCULATOR_UI_LATEX_NODE_ROW) {
        uint16_t child = node->first;
        uint16_t above = 0u;
        uint16_t below = 0u;
        uint32_t width = 0u;
        while (child != LATEX_NONE) {
            calculator_ui_latex_status_t status = measure_node(document, child,
                                                                font, text_font);
            calculator_ui_latex_node_t *child_node;
            uint16_t child_below;
            if (status != CALCULATOR_UI_LATEX_OK) return status;
            child_node = &document->nodes[child];
            if (child_node->metrics.baseline > above) above = child_node->metrics.baseline;
            child_below = (uint16_t)(child_node->metrics.height -
                                     child_node->metrics.baseline - 1u);
            if (child_below > below) below = child_below;
            width += child_node->metrics.width;
            if (width > UINT16_MAX) return CALCULATOR_UI_LATEX_ERROR_CAPACITY;
            child = child_node->next;
        }
        node->metrics.width = (uint16_t)width;
        node->metrics.baseline = above;
        node->metrics.height = (uint16_t)(above + below + 1u);
        return CALCULATOR_UI_LATEX_OK;
    }
    if (node->type == CALCULATOR_UI_LATEX_NODE_SCRIPT) {
        const char *script;
        size_t script_length;
        calculator_ui_latex_status_t status = measure_node(document, node->first,
                                                            font, text_font);
        if (status != CALCULATOR_UI_LATEX_OK ||
            !simple_script_text(document, node->second, &script)) {
            return status != CALCULATOR_UI_LATEX_OK ? status :
                   CALCULATOR_UI_LATEX_ERROR_UNSUPPORTED;
        }
        script_length = strlen(script);
        node->metrics.width = (uint16_t)(document->nodes[node->first].metrics.width +
            script_length * LATEX_SCRIPT_ADVANCE - 1u);
        node->metrics.height = (uint16_t)(document->nodes[node->first].metrics.height +
            (node->option != 0u ? LATEX_SCRIPT_RISE : 0u));
        node->metrics.baseline = (uint16_t)(document->nodes[node->first].metrics.baseline +
                                            (node->option != 0u ? LATEX_SCRIPT_RISE : 0u));
        return CALCULATOR_UI_LATEX_OK;
    }
    if (node->type == CALCULATOR_UI_LATEX_NODE_FRACTION) {
        calculator_ui_latex_status_t status = measure_node(document, node->first,
                                                            font, text_font);
        uint16_t widest;
        if (status != CALCULATOR_UI_LATEX_OK) return status;
        status = measure_node(document, node->second, font, text_font);
        if (status != CALCULATOR_UI_LATEX_OK) return status;
        widest = document->nodes[node->first].metrics.width >
                 document->nodes[node->second].metrics.width ?
                 document->nodes[node->first].metrics.width :
                 document->nodes[node->second].metrics.width;
        node->metrics.width = (uint16_t)(widest + 2u * LATEX_FRACTION_PADDING);
        node->metrics.height = (uint16_t)(document->nodes[node->first].metrics.height +
            document->nodes[node->second].metrics.height + 2u * LATEX_FRACTION_GAP + 1u);
        node->metrics.baseline = (uint16_t)(document->nodes[node->first].metrics.height +
                                            LATEX_FRACTION_GAP);
        return CALCULATOR_UI_LATEX_OK;
    }
    if (node->type == CALCULATOR_UI_LATEX_NODE_ROOT) {
        calculator_ui_latex_status_t status = measure_node(document, node->first,
                                                            font, text_font);
        if (status != CALCULATOR_UI_LATEX_OK) return status;
        node->metrics.width = (uint16_t)(document->nodes[node->first].metrics.width + 7u);
        node->metrics.height = (uint16_t)(document->nodes[node->first].metrics.height + 2u);
        node->metrics.baseline = (uint16_t)(document->nodes[node->first].metrics.baseline + 2u);
        return CALCULATOR_UI_LATEX_OK;
    }
    if (node->type == CALCULATOR_UI_LATEX_NODE_ARRAY) {
        calculator_ui_latex_array_t *array = &document->arrays[node->option];
        uint8_t row;
        uint8_t column;
        uint32_t width = 0u;
        uint32_t height = 0u;
        for (row = 0u; row < array->rows; ++row) {
            uint16_t above = 0u;
            uint16_t below = 0u;
            for (column = 0u; column < array->columns; ++column) {
                uint16_t cell = array->cells[row][column];
                uint16_t cell_below;
                calculator_ui_latex_status_t status;
                if (cell == LATEX_NONE) continue;
                status = measure_node(document, cell, font, text_font);
                if (status != CALCULATOR_UI_LATEX_OK) return status;
                if (document->nodes[cell].metrics.width > array->column_widths[column]) {
                    array->column_widths[column] = document->nodes[cell].metrics.width;
                }
                if (document->nodes[cell].metrics.baseline > above) {
                    above = document->nodes[cell].metrics.baseline;
                }
                cell_below = (uint16_t)(document->nodes[cell].metrics.height -
                    document->nodes[cell].metrics.baseline - 1u);
                if (cell_below > below) below = cell_below;
            }
            array->row_baselines[row] = above;
            array->row_heights[row] = (uint16_t)(above + below + 1u);
            height += array->row_heights[row];
            if (row + 1u < array->rows) height += LATEX_ARRAY_ROW_GAP;
        }
        for (column = 0u; column < array->columns; ++column) {
            width += array->column_widths[column];
            if (column + 1u < array->columns) {
                width += (array->rules_after & (uint8_t)(1u << column)) != 0u ?
                         2u * LATEX_ARRAY_RULE_GAP + 1u : LATEX_ARRAY_COLUMN_GAP;
            }
        }
        if (width > UINT16_MAX || height > UINT16_MAX) {
            return CALCULATOR_UI_LATEX_ERROR_CAPACITY;
        }
        node->metrics.width = (uint16_t)width;
        node->metrics.height = (uint16_t)height;
        node->metrics.baseline = height == 0u ? 0u : (uint16_t)((height - 1u) / 2u);
        return CALCULATOR_UI_LATEX_OK;
    }
    return CALCULATOR_UI_LATEX_ERROR_UNSUPPORTED;
}

calculator_ui_latex_status_t calculator_ui_latex_measure(
    calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font,
    calculator_ui_latex_metrics_t *metrics)
{
    calculator_ui_latex_status_t status;
    if (document == NULL || metrics == NULL || document->node_count == 0u ||
        document->root >= document->node_count) return CALCULATOR_UI_LATEX_ERROR_ARGUMENT;
    status = measure_node(document, document->root, font, text_font);
    if (status == CALCULATOR_UI_LATEX_OK) *metrics = document->nodes[document->root].metrics;
    return status;
}

bool calculator_ui_latex_diagnose(
    const calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font,
    calculator_ui_text_diagnostics_t *diagnostics)
{
    uint16_t index;
    if (document == NULL || diagnostics == NULL) return false;
    memset(diagnostics, 0, sizeof(*diagnostics));
    for (index = 0u; index < document->node_count; ++index) {
        calculator_ui_text_diagnostics_t current;
        const calculator_ui_latex_node_t *node = &document->nodes[index];
        if (node->type != CALCULATOR_UI_LATEX_NODE_TEXT) continue;
        if (!calculator_ui_text_diagnose(document->text + node->text_offset,
                                         font, text_font, &current)) return false;
#define LATEX_SATURATING_ADD(field) \
        diagnostics->field = current.field > UINT32_MAX - diagnostics->field ? \
                             UINT32_MAX : diagnostics->field + current.field
        LATEX_SATURATING_ADD(question_mark_count);
        LATEX_SATURATING_ADD(invalid_utf8_count);
        LATEX_SATURATING_ADD(missing_glyph_count);
#undef LATEX_SATURATING_ADD
        if (diagnostics->first_missing_codepoint == 0u) {
            diagnostics->first_missing_codepoint = current.first_missing_codepoint;
        }
    }
    return true;
}

static void draw_script(d991_lcd_t *lcd, int16_t x, int16_t top,
                        const char *text, bool black)
{
    while (*text != '\0') {
        uint8_t row;
        for (row = 0u; row < LATEX_SCRIPT_HEIGHT; ++row) {
            uint8_t bits = *text == '-' ? (row == 2u ? 0xfu : 0u) :
                           *text == '+' ? (row == 2u ? 0xfu :
                                           (row == 1u || row == 3u ? 0x4u : 0u)) :
                           script_digits[(uint8_t)(*text - '0')][row];
            uint8_t column;
            for (column = 0u; column < LATEX_SCRIPT_WIDTH; ++column) {
                if ((bits & (uint8_t)(1u << (LATEX_SCRIPT_WIDTH - 1u - column))) != 0u) {
                    (void)d991_lcd_set_graphics_pixel(lcd,
                        (uint16_t)(x + column), (uint8_t)(top + row), black);
                }
            }
        }
        x = (int16_t)(x + LATEX_SCRIPT_ADVANCE);
        ++text;
    }
}

static void draw_node(d991_lcd_t *lcd, int16_t x, int16_t top,
                      const calculator_ui_latex_t *document,
                      uint16_t node_index,
                      const calculator_ui_font_provider_t *font,
                      calculator_ui_text_font_t text_font, bool black)
{
    const calculator_ui_latex_node_t *node = &document->nodes[node_index];
    if (node->type == CALCULATOR_UI_LATEX_NODE_TEXT) {
        calculator_ui_text_draw(lcd, x,
            (int16_t)(top + node->metrics.baseline),
            document->text + node->text_offset, font, text_font,
            false, black, false);
    } else if (node->type == CALCULATOR_UI_LATEX_NODE_ROW) {
        uint16_t child = node->first;
        while (child != LATEX_NONE) {
            const calculator_ui_latex_node_t *child_node = &document->nodes[child];
            draw_node(lcd, x,
                (int16_t)(top + node->metrics.baseline - child_node->metrics.baseline),
                document, child, font, text_font, black);
            x = (int16_t)(x + child_node->metrics.width);
            child = child_node->next;
        }
    } else if (node->type == CALCULATOR_UI_LATEX_NODE_SCRIPT) {
        const calculator_ui_latex_node_t *base = &document->nodes[node->first];
        const char *script = NULL;
        int16_t base_top = node->option != 0u ? (int16_t)(top + LATEX_SCRIPT_RISE) : top;
        draw_node(lcd, x, base_top, document, node->first, font, text_font, black);
        (void)simple_script_text(document, node->second, &script);
        draw_script(lcd, (int16_t)(x + base->metrics.width),
            node->option != 0u ? top :
            (int16_t)(top + base->metrics.height - LATEX_SCRIPT_HEIGHT),
            script, black);
    } else if (node->type == CALCULATOR_UI_LATEX_NODE_FRACTION) {
        const calculator_ui_latex_node_t *numerator = &document->nodes[node->first];
        const calculator_ui_latex_node_t *denominator = &document->nodes[node->second];
        int16_t line_y = (int16_t)(top + numerator->metrics.height + LATEX_FRACTION_GAP);
        draw_node(lcd, (int16_t)(x + (node->metrics.width - numerator->metrics.width) / 2u),
                  top, document, node->first, font, text_font, black);
        d991_lcd_draw_line(lcd, x, line_y,
            (int16_t)(x + node->metrics.width - 1u), line_y, black);
        draw_node(lcd, (int16_t)(x + (node->metrics.width - denominator->metrics.width) / 2u),
            (int16_t)(line_y + LATEX_FRACTION_GAP + 1u), document,
            node->second, font, text_font, black);
    } else if (node->type == CALCULATOR_UI_LATEX_NODE_ROOT) {
        const calculator_ui_latex_node_t *radicand = &document->nodes[node->first];
        d991_lcd_draw_line(lcd, x, (int16_t)(top + node->metrics.height - 5u),
                          (int16_t)(x + 2), (int16_t)(top + node->metrics.height - 1u), black);
        d991_lcd_draw_line(lcd, (int16_t)(x + 2),
                          (int16_t)(top + node->metrics.height - 1u),
                          (int16_t)(x + 5), (int16_t)(top + 1), black);
        d991_lcd_draw_line(lcd, (int16_t)(x + 5), top,
                          (int16_t)(x + 6 + radicand->metrics.width), top, black);
        draw_node(lcd, (int16_t)(x + 7), (int16_t)(top + 2), document,
                  node->first, font, text_font, black);
    } else if (node->type == CALCULATOR_UI_LATEX_NODE_ARRAY) {
        const calculator_ui_latex_array_t *array = &document->arrays[node->option];
        uint8_t row;
        uint16_t row_top = 0u;
        for (row = 0u; row < array->rows; ++row) {
            uint8_t column;
            uint16_t column_left = 0u;
            for (column = 0u; column < array->columns; ++column) {
                uint16_t cell = array->cells[row][column];
                if (cell != LATEX_NONE) {
                    const calculator_ui_latex_node_t *cell_node = &document->nodes[cell];
                    uint16_t offset = 0u;
                    if (array->alignment[column] == 'c') {
                        offset = (uint16_t)((array->column_widths[column] -
                                            cell_node->metrics.width) / 2u);
                    } else if (array->alignment[column] == 'r') {
                        offset = (uint16_t)(array->column_widths[column] -
                                            cell_node->metrics.width);
                    }
                    draw_node(lcd, (int16_t)(x + column_left + offset),
                        (int16_t)(top + row_top + array->row_baselines[row] -
                                  cell_node->metrics.baseline),
                        document, cell, font, text_font, black);
                }
                column_left = (uint16_t)(column_left + array->column_widths[column]);
                if (column + 1u < array->columns) {
                    if ((array->rules_after & (uint8_t)(1u << column)) != 0u) {
                        int16_t rule_x = (int16_t)(x + column_left + LATEX_ARRAY_RULE_GAP);
                        d991_lcd_draw_line(lcd, rule_x, top, rule_x,
                            (int16_t)(top + node->metrics.height - 1u), black);
                        column_left = (uint16_t)(column_left +
                            2u * LATEX_ARRAY_RULE_GAP + 1u);
                    } else column_left = (uint16_t)(column_left + LATEX_ARRAY_COLUMN_GAP);
                }
            }
            row_top = (uint16_t)(row_top + array->row_heights[row] +
                                 LATEX_ARRAY_ROW_GAP);
        }
    }
}

void calculator_ui_latex_draw(
    d991_lcd_t *lcd, int16_t x, int16_t lower_left_y,
    const calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool foreground_black)
{
    const calculator_ui_latex_node_t *root;
    int16_t top;
    if (lcd == NULL || document == NULL || document->root >= document->node_count) return;
    root = &document->nodes[document->root];
    top = (int16_t)(lower_left_y - root->metrics.height + 1u);
    draw_node(lcd, x, top, document, document->root, font, text_font,
              foreground_black);
}
