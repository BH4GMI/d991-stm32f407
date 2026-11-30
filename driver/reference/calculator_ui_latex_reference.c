/* 冻结的排版基线 —— 只用于 Rust 引擎的对拍,不参与固件与其它主机测试。
 *
 * 这是 `calculator_ui_latex.c` 迁移到 Rust(crate `d991-typeset`)之前的算法快照:命令
 * 表、度量与绘制原样保留,供 `driver/tests/test_typeset_parity.c` 当黄金
 * 参考。所有对外符号加 `reference_` 前缀,因此可以和 Rust 实现同时链接、
 * 同时调用、逐字节比较帧缓冲。
 *
 * 2026-11-12 按 AGENTS.md 的排版语义更新规则，同步增加横线语法与几何，
 * 供 Rust 新数组能力逐像素对拍；其余历史语义保持。产品路径已经
 * 走 Rust(`calculator_ui_latex.c` 现在只是 C→Rust 的薄转发)。
 * 删除条件:Rust 引擎有了自己的黄金帧基线后,连同 `typeset_parity_tests`
 * 一起删除。
 */

#define calculator_ui_latex_parse reference_latex_parse
#define calculator_ui_latex_measure reference_latex_measure
#define calculator_ui_latex_diagnose reference_latex_diagnose
#define calculator_ui_latex_draw_region reference_latex_draw_region
#define calculator_ui_latex_draw reference_latex_draw

#include "calculator_ui_latex.h"
#include "calculator_ui_small_ascii_font.h"
#include "calculator_ui_symbol_font.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#define LATEX_NONE UINT16_MAX
#define LATEX_SCRIPT_ADVANCE 5u
#define LATEX_SCRIPT_WIDTH 4u
#define LATEX_SCRIPT_HEIGHT 5u
#define LATEX_SCRIPT_BOTH 2u
#define LATEX_FRACTION_PADDING 2u
#define LATEX_FRACTION_GAP 1u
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
        if (row > CALCULATOR_UI_LATEX_MAX_ROWS) {
            fail(parser, CALCULATOR_UI_LATEX_ERROR_CAPACITY); break;
        }
        if (column == 0u && starts_with(parser->cursor,"\\hline")) {
            array->row_rules |= (uint16_t)(1u << row);
            parser->cursor += 6;
            while (*parser->cursor==' ' || *parser->cursor=='\t' ||
                   *parser->cursor=='\n' || *parser->cursor=='\r') ++parser->cursor;
            continue;
        }
        if (column==0u && row>0u && starts_with(parser->cursor,"\\end{array}")) {
            parser->cursor += 11; array->rows=row; return node_index;
        }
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
        {"omega", "\xcf\x89"},
        {"alpha", "α"}, {"beta", "β"}, {"gamma", "γ"}, {"delta", "δ"},
        {"epsilon", "ε"}, {"zeta", "ζ"}, {"eta", "η"}, {"theta", "θ"},
        {"lambda", "λ"}, {"mu", "μ"}, {"nu", "ν"}, {"xi", "ξ"},
        {"rho", "ρ"}, {"sigma", "σ"}, {"tau", "τ"}, {"upsilon", "υ"},
        {"phi", "φ"}, {"chi", "χ"}, {"psi", "ψ"},
        {"Gamma", "Γ"}, {"Delta", "Δ"}, {"Theta", "Θ"}, {"Lambda", "Λ"},
        {"Xi", "Ξ"}, {"Pi", "Π"}, {"Sigma", "Σ"}, {"Phi", "Φ"},
        {"Psi", "Ψ"}, {"Omega", "Ω"},
        {"pm", "±"}, {"mp", "∓"}, {"div", "÷"}, {"approx", "≈"},
        {"equiv", "≡"}, {"propto", "∝"}, {"infty", "∞"},
        {"leq", "≤"}, {"geq", "≥"}, {"ne", "≠"}, {"angle", "∠"},
        {"sum", "∑"}, {"prod", "∏"}, {"int", "∫"}, {"partial", "∂"},
        {"nabla", "∇"}, {"in", "∈"}, {"cap", "∩"}, {"cup", "∪"},
        {"land", "∧"}, {"lor", "∨"}, {"therefore", "∴"}, {"because", "∵"},
        {"leftarrow", "←"}, {"rightarrow", "→"}, {"uparrow", "↑"}, {"downarrow", "↓"},
        {"leftrightarrow", "↔"}, {"Leftarrow", "⇐"}, {"Rightarrow", "⇒"},
        {"Leftrightarrow", "⇔"}, {"ldots", "…"}, {"cdots", "⋯"}
    };
    size_t index;
    ++parser->cursor;
    /* Intentional new syntax for Q03. All older branches stay frozen. */
    {
        static const char *const names[]={"dddot","ddot","dot"};
        unsigned k;
        for(k=0;k<3;++k) {
            size_t length=strlen(names[k]);
            if(starts_with(parser->cursor,names[k])) {
                uint16_t dot_node;
                parser->cursor+=length;
                dot_node=allocate_node(parser,CALCULATOR_UI_LATEX_NODE_DOTS);
                if(dot_node==LATEX_NONE)return LATEX_NONE;
                parser->document->nodes[dot_node].first=parse_required_group(parser);
                parser->document->nodes[dot_node].option=(uint8_t)(3u-k);
                return parser->status==CALCULATOR_UI_LATEX_OK?dot_node:LATEX_NONE;
            }
        }
    }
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
    /* Upright multi-letter labels (\mathrm{Im}, \operatorname{sgn}): the group
       is literal text with no nested markup, which is all a function label
       ever needs. */
    {
        static const char *const upright[] = {"operatorname", "mathrm"};
        unsigned slot;
        for (slot = 0u; slot < sizeof(upright) / sizeof(upright[0]); ++slot) {
            size_t length = strlen(upright[slot]);
            const char *start;
            size_t body;
            if (strncmp(parser->cursor, upright[slot], length) != 0) continue;
            parser->cursor += length;
            if (*parser->cursor != '{') {
                fail(parser, CALCULATOR_UI_LATEX_ERROR_UNSUPPORTED);
                return LATEX_NONE;
            }
            start = ++parser->cursor;
            while (*parser->cursor != '\0' && *parser->cursor != '}') ++parser->cursor;
            if (*parser->cursor != '}') {
                fail(parser, CALCULATOR_UI_LATEX_ERROR_UNSUPPORTED);
                return LATEX_NONE;
            }
            body = (size_t)(parser->cursor - start);
            ++parser->cursor;
            return add_text(parser, start, body);
        }
    }
    /* TeX spacing commands: em quads are two glyph advances, thin spaces one.
       They carry no ink, so a formula may breathe without a spacer node. */
    {
        static const struct { const char *command; uint8_t spaces; } spacing[] = {
            {"qquad", 4u}, {"quad", 2u}, {",", 1u}, {";", 2u}, {":", 1u}
        };
        unsigned slot;
        for (slot = 0u; slot < sizeof(spacing) / sizeof(spacing[0]); ++slot) {
            size_t length = strlen(spacing[slot].command);
            if (strncmp(parser->cursor, spacing[slot].command, length) != 0)
                continue;
            if (spacing[slot].command[0] >= 'a' &&
                parser->cursor[length] >= 'a' && parser->cursor[length] <= 'z')
                continue; /* do not eat the prefix of a longer command name */
            parser->cursor += length;
            return add_text(parser, "        ", spacing[slot].spaces);
        }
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
    /* Function names carry no special glyph: they are letters that must read as
       one word ("lim", "arctan"), so no italic correction or spacing applies. */
    {
        static const char *const functions[] = {
            "arcsin", "arccos", "arctan", "sinh", "cosh", "tanh",
            "lim", "lg", "log", "ln", "arg", "sin", "cos", "tan",
            "exp", "max", "min", "det", "sgn"
        };
        size_t length;
        for (index = 0u; index < sizeof(functions) / sizeof(functions[0]); ++index) {
            length = strlen(functions[index]);
            if (strncmp(parser->cursor, functions[index], length) != 0) continue;
            if (parser->cursor[length] >= 'a' && parser->cursor[length] <= 'z')
                continue; /* a longer command name starts here */
            parser->cursor += length;
            return add_text(parser, functions[index], length);
        }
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
        if (*parser->cursor == '^' || *parser->cursor == '_') {
            uint16_t upper = LATEX_NONE, lower = LATEX_NONE;
            uint16_t script_node;
            while (*parser->cursor == '^' || *parser->cursor == '_') {
            uint8_t option = *parser->cursor++ == '^' ? 1u : 0u;
            uint16_t script;
            if ((option && upper != LATEX_NONE) || (!option && lower != LATEX_NONE)) {
                fail(parser, CALCULATOR_UI_LATEX_ERROR_SYNTAX);
                return LATEX_NONE;
            }
            script = parse_script_atom(parser);
            if (script == LATEX_NONE) return LATEX_NONE;
            if (option) upper = script; else lower = script;
            }
            script_node = allocate_node(parser, CALCULATOR_UI_LATEX_NODE_SCRIPT);
            if (script_node == LATEX_NONE) return LATEX_NONE;
            parser->document->nodes[script_node].first = atom;
            parser->document->nodes[script_node].second = upper != LATEX_NONE ? upper : lower;
            parser->document->nodes[script_node].option = upper == LATEX_NONE ? 0u :
                lower == LATEX_NONE ? 1u : LATEX_SCRIPT_BOTH;
            /* text_offset is unused by script nodes: holds the paired lower index. */
            parser->document->nodes[script_node].text_offset = lower;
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

static uint16_t math_axis(calculator_ui_text_font_t style)
{
    return style == CALCULATOR_UI_TEXT_FONT_SCRIPT ? D991_SCRIPT_AXIS : D991_MATH_AXIS;
}

static uint16_t root_prefix(calculator_ui_text_font_t style)
{
    return style == CALCULATOR_UI_TEXT_FONT_SCRIPT ? 5u : 7u;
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
    if(node->type==CALCULATOR_UI_LATEX_NODE_DOTS) {
        calculator_ui_latex_status_t status=measure_node(document,node->first,font,text_font);
        calculator_ui_latex_metrics_t base;
        uint16_t dots=(uint16_t)(2u*node->option-1u);
        if(status!=CALCULATOR_UI_LATEX_OK)return status;
        base=document->nodes[node->first].metrics;
        node->metrics.width=base.width>dots?base.width:dots;
        node->metrics.height=(uint16_t)(base.height+2u);
        node->metrics.baseline=(uint16_t)(base.baseline+2u);
        return CALCULATOR_UI_LATEX_OK;
    }
    if (node->type == CALCULATOR_UI_LATEX_NODE_TEXT) {
        calculator_ui_text_metrics_t metrics;
        int16_t ink_top, ink_bottom;
        if (!calculator_ui_text_measure(document->text + node->text_offset,
                                        font, text_font, false, &metrics)) {
            return CALCULATOR_UI_LATEX_ERROR_GLYPH;
        }
        if (!calculator_ui_text_vertical_bounds(document->text + node->text_offset,
                font, text_font, &ink_top, &ink_bottom)) return CALCULATOR_UI_LATEX_ERROR_GLYPH;
        if (ink_top > 0) ink_top = 0;
        if (ink_bottom < 0) ink_bottom = 0;
        node->metrics.width = metrics.width;
        node->metrics.height = (uint16_t)(ink_bottom - ink_top + 1);
        node->metrics.baseline = (uint16_t)-ink_top;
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
        const calculator_ui_latex_metrics_t *base;
        int top = 0, bottom;
        uint16_t width = 0;
        unsigned k, count = node->option == LATEX_SCRIPT_BOTH ? 2u : 1u;
        calculator_ui_latex_status_t status = measure_node(document, node->first,
                                                            font, text_font);
        if (status != CALCULATOR_UI_LATEX_OK) return status;
        base = &document->nodes[node->first].metrics;
        bottom = base->height - 1;
        for (k = 0; k < count; ++k) {
            uint16_t index = k ? node->text_offset : node->second;
            bool upper = !k && node->option != 0u;
            uint16_t w, h;
            int y;
            status = measure_node(document,index,font,CALCULATOR_UI_TEXT_FONT_SCRIPT);
            if (status != CALCULATOR_UI_LATEX_OK) return status;
            w = document->nodes[index].metrics.width;
            h = document->nodes[index].metrics.height;
            /* Attach to the original baseline, never to another script's box.
               A subscript tucks under the base glyph by two rows: hanging a
               4x5 script fully below a 6-row Latin body reads as a second
               letter rather than a subscript. */
            y = upper ? (int)base->baseline - (int)h - math_axis(text_font) : (int)base->baseline - 2;
            if (y < top) top = y;
            if (y + (int)h - 1 > bottom) bottom = y + (int)h - 1;
            if (w > width) width = w;
        }
        node->metrics.width = (uint16_t)(base->width + width + 1u);
        node->metrics.height = (uint16_t)(bottom - top + 1);
        node->metrics.baseline = (uint16_t)((int)base->baseline - top);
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
        /* The fraction bar is the math axis, four pixels above the baseline. */
        node->metrics.baseline = (uint16_t)(document->nodes[node->first].metrics.height +
                                            LATEX_FRACTION_GAP + math_axis(text_font));
        if (node->metrics.baseline >= node->metrics.height)
            node->metrics.baseline = (uint16_t)(node->metrics.height - 1u);
        return CALCULATOR_UI_LATEX_OK;
    }
    if (node->type == CALCULATOR_UI_LATEX_NODE_ROOT) {
        calculator_ui_latex_status_t status = measure_node(document, node->first,
                                                            font, text_font);
        if (status != CALCULATOR_UI_LATEX_OK) return status;
        node->metrics.width = (uint16_t)(document->nodes[node->first].metrics.width + root_prefix(text_font));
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
            if ((array->row_rules & (uint16_t)(1u << row)) != 0u) height += 3u;
        }
        if ((array->row_rules & (uint16_t)(1u << array->rows)) != 0u) height += 3u;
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
        node->metrics.baseline = height == 0u ? 0u : (uint16_t)((height - 1u) / 2u + math_axis(text_font));
        if (height && node->metrics.baseline >= height) node->metrics.baseline = (uint16_t)(height - 1u);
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
    text_font = text_font == CALCULATOR_UI_TEXT_FONT_SCRIPT ? text_font : CALCULATOR_UI_TEXT_FONT_MATH;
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

static void draw_node(d991_lcd_t *lcd, calculator_ui_surface_t *surface, int16_t x, int16_t top,
                      const calculator_ui_latex_t *document,
                      uint16_t node_index,
                      const calculator_ui_font_provider_t *font,
                      calculator_ui_text_font_t text_font, bool black)
{
    const calculator_ui_latex_node_t *node = &document->nodes[node_index];
    if (node->type == CALCULATOR_UI_LATEX_NODE_TEXT) {
        calculator_ui_text_draw_region(lcd, x,
            (int16_t)(top + node->metrics.baseline),
            document->text + node->text_offset, font, text_font,
            false, black,surface->clip.x,surface->clip.y,surface->clip.width,surface->clip.height);
    } else if (node->type == CALCULATOR_UI_LATEX_NODE_ROW) {
        uint16_t child = node->first;
        while (child != LATEX_NONE) {
            const calculator_ui_latex_node_t *child_node = &document->nodes[child];
            draw_node(lcd,surface, x,
                (int16_t)(top + node->metrics.baseline - child_node->metrics.baseline),
                document, child, font, text_font, black);
            x = (int16_t)(x + child_node->metrics.width);
            child = child_node->next;
        }
    } else if (node->type == CALCULATOR_UI_LATEX_NODE_SCRIPT) {
        const calculator_ui_latex_node_t *base = &document->nodes[node->first];
        int16_t baseline = (int16_t)(top + node->metrics.baseline);
        unsigned k, count = node->option == LATEX_SCRIPT_BOTH ? 2u : 1u;
        draw_node(lcd,surface,x,(int16_t)(baseline-base->metrics.baseline),
                  document,node->first,font,text_font,black);
        for (k = 0; k < count; ++k) {
            uint16_t index = k ? node->text_offset : node->second;
            bool upper = !k && node->option != 0u;
            uint16_t h = document->nodes[index].metrics.height;
            int16_t y = upper ? (int16_t)(baseline-h-math_axis(text_font)) : (int16_t)(baseline-2);
            draw_node(lcd,surface,(int16_t)(x+base->metrics.width),y,document,index,
                      font,CALCULATOR_UI_TEXT_FONT_SCRIPT,black);
        }
    } else if (node->type == CALCULATOR_UI_LATEX_NODE_DOTS) {
        const calculator_ui_latex_node_t *base=&document->nodes[node->first];
        unsigned dot;
        int16_t left=(int16_t)(x+(node->metrics.width-(2u*node->option-1u))/2u);
        for(dot=0;dot<node->option;++dot)
            calculator_ui_surface_pixel(surface,left+(int)(2u*dot),top,black);
        draw_node(lcd,surface,(int16_t)(x+(node->metrics.width-base->metrics.width)/2u),
            (int16_t)(top+2),document,node->first,font,text_font,black);
    } else if (node->type == CALCULATOR_UI_LATEX_NODE_FRACTION) {
        const calculator_ui_latex_node_t *numerator = &document->nodes[node->first];
        const calculator_ui_latex_node_t *denominator = &document->nodes[node->second];
        int16_t line_y = (int16_t)(top + numerator->metrics.height + LATEX_FRACTION_GAP);
        draw_node(lcd,surface, (int16_t)(x + (node->metrics.width - numerator->metrics.width) / 2u),
                  top, document, node->first, font, text_font, black);
        calculator_ui_surface_line(surface, x, line_y,
            (int16_t)(x + node->metrics.width - 1u), line_y, black);
        draw_node(lcd,surface, (int16_t)(x + (node->metrics.width - denominator->metrics.width) / 2u),
            (int16_t)(line_y + LATEX_FRACTION_GAP + 1u), document,
            node->second, font, text_font, black);
    } else if (node->type == CALCULATOR_UI_LATEX_NODE_ROOT) {
        const calculator_ui_latex_node_t *radicand = &document->nodes[node->first];
        calculator_ui_glyph_t sign;
        unsigned row,column;
        uint16_t prefix = root_prefix(text_font);
        if (!calculator_ui_math_glyph_read(0x221au,text_font == CALCULATOR_UI_TEXT_FONT_SCRIPT,&sign)) return;
        /* The radical sign is a font glyph. Only its extensible vinculum is
           a layout rule, like a fraction bar or a matrix separator. */
        for(row=0;row<node->metrics.height;++row) {
            unsigned source=row*sign.height/node->metrics.height;
            for(column=0;column<sign.width;++column)
                if(sign.rows[source]&(0x8000u>>column))
                    calculator_ui_surface_pixel(surface,x+column,top+row,black);
        }
        calculator_ui_surface_line(surface, (int16_t)(x + prefix - 3), top,
                          (int16_t)(x + prefix - 1 + radicand->metrics.width), top, black);
        draw_node(lcd,surface, (int16_t)(x + prefix), (int16_t)(top + 2), document,
                  node->first, font, text_font, black);
    } else if (node->type == CALCULATOR_UI_LATEX_NODE_ARRAY) {
        const calculator_ui_latex_array_t *array = &document->arrays[node->option];
        uint8_t row;
        uint16_t row_top = 0u;
        for (row = 0u; row < array->rows; ++row) {
            uint8_t column;
            uint16_t column_left = 0u;
            if ((array->row_rules & (uint16_t)(1u << row)) != 0u) {
                calculator_ui_surface_line(surface,x,(int16_t)(top+row_top+1u),
                    (int16_t)(x+node->metrics.width-1u),(int16_t)(top+row_top+1u),black);
                row_top=(uint16_t)(row_top+3u);
            }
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
                    draw_node(lcd,surface, (int16_t)(x + column_left + offset),
                        (int16_t)(top + row_top + array->row_baselines[row] -
                                  cell_node->metrics.baseline),
                        document, cell, font, text_font, black);
                }
                column_left = (uint16_t)(column_left + array->column_widths[column]);
                if (column + 1u < array->columns) {
                    if ((array->rules_after & (uint8_t)(1u << column)) != 0u) {
                        int16_t rule_x = (int16_t)(x + column_left + LATEX_ARRAY_RULE_GAP);
                        calculator_ui_surface_line(surface, rule_x, top, rule_x,
                            (int16_t)(top + node->metrics.height - 1u), black);
                        column_left = (uint16_t)(column_left +
                            2u * LATEX_ARRAY_RULE_GAP + 1u);
                    } else column_left = (uint16_t)(column_left + LATEX_ARRAY_COLUMN_GAP);
                }
            }
            row_top = (uint16_t)(row_top + array->row_heights[row] +
                                 LATEX_ARRAY_ROW_GAP);
        }
        if ((array->row_rules & (uint16_t)(1u << array->rows)) != 0u)
            calculator_ui_surface_line(surface,x,(int16_t)(top+row_top+1u),
                (int16_t)(x+node->metrics.width-1u),(int16_t)(top+row_top+1u),black);
    }
}

void calculator_ui_latex_draw(
    d991_lcd_t *lcd, int16_t x, int16_t lower_left_y,
    const calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool foreground_black)
{
    calculator_ui_latex_draw_region(lcd,x,lower_left_y,document,font,text_font,
        foreground_black,calculator_ui_rect(0,0,D991_LCD_WIDTH,D991_LCD_GRAPHICS_HEIGHT));
}

void calculator_ui_latex_draw_region(
    d991_lcd_t *lcd,int16_t x,int16_t lower_left_y,const calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,calculator_ui_text_font_t text_font,
    bool foreground_black,calculator_ui_rect_t clip)
{
    const calculator_ui_latex_node_t *root;
    calculator_ui_surface_t surface=calculator_ui_surface_lcd(lcd);
    int16_t top;
    if (lcd == NULL || document == NULL || document->root >= document->node_count) return;
    root = &document->nodes[document->root];
    top = (int16_t)(lower_left_y - root->metrics.height + 1u);
    surface.clip=calculator_ui_rect_intersect(surface.clip,clip);
    text_font = text_font == CALCULATOR_UI_TEXT_FONT_SCRIPT ? text_font : CALCULATOR_UI_TEXT_FONT_MATH;
    draw_node(lcd, &surface, x, top, document, document->root, font, text_font,
              foreground_black);
}
