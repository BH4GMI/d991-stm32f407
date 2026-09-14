#include "calculator_formula.h"

#include <ctype.h>
#include <string.h>

typedef struct {
    calculator_formula_t *formula;
    const char *source;
    uint16_t length;
    uint16_t position;
    uint16_t depth;
    bool failed;
} formula_parser_t;

static calculator_formula_node_t *allocate_node(formula_parser_t *parser,
                                                 calculator_ui_layout_type_t type,
                                                 uint16_t start, uint16_t end)
{
    calculator_formula_node_t *node;
    if (parser->failed || parser->formula->node_count >= CALCULATOR_FORMULA_NODE_CAPACITY) {
        parser->failed = true;
        return NULL;
    }
    node = &parser->formula->nodes[parser->formula->node_count++];
    memset(node, 0, sizeof(*node));
    node->layout.type = type;
    node->source_start = start;
    node->source_end = end;
    node->separator = end;
    return node;
}

static calculator_ui_layout_node_t *text_range(formula_parser_t *parser,
                                                uint16_t start, uint16_t end)
{
    calculator_formula_node_t *node;
    uint16_t length = end >= start ? (uint16_t)(end - start) : 0u;
    char *target;
    if ((uint32_t)parser->formula->text_used + length + 1u >
        CALCULATOR_FORMULA_TEXT_CAPACITY) {
        parser->failed = true;
        return NULL;
    }
    node = allocate_node(parser, CALCULATOR_UI_LAYOUT_TEXT, start, end);
    if (node == NULL) return NULL;
    target = &parser->formula->text[parser->formula->text_used];
    if (length != 0u) memcpy(target, parser->source + start, length);
    target[length] = '\0';
    parser->formula->text_used = (uint16_t)(parser->formula->text_used + length + 1u);
    node->layout.text = target;
    return &node->layout;
}

static calculator_ui_layout_node_t *literal(formula_parser_t *parser,
                                             const char *text,
                                             uint16_t start, uint16_t end)
{
    calculator_formula_node_t *node;
    size_t length = strlen(text);
    char *target;
    if ((uint32_t)parser->formula->text_used + length + 1u >
        CALCULATOR_FORMULA_TEXT_CAPACITY) {
        parser->failed = true;
        return NULL;
    }
    node = allocate_node(parser, CALCULATOR_UI_LAYOUT_TEXT, start, end);
    if (node == NULL) return NULL;
    target = &parser->formula->text[parser->formula->text_used];
    memcpy(target, text, length + 1u);
    parser->formula->text_used = (uint16_t)(parser->formula->text_used + length + 1u);
    node->layout.text = target;
    return &node->layout;
}

static calculator_ui_layout_node_t *compound(formula_parser_t *parser,
                                              calculator_ui_layout_type_t type,
                                              calculator_ui_layout_node_t *first,
                                              calculator_ui_layout_node_t *second,
                                              uint16_t start, uint16_t separator,
                                              uint16_t end)
{
    calculator_formula_node_t *node = allocate_node(parser, type, start, end);
    if (node == NULL) return NULL;
    node->layout.first = first;
    node->layout.second = second;
    node->separator = separator;
    return &node->layout;
}

static calculator_ui_layout_node_t *row(formula_parser_t *parser,
                                         calculator_ui_layout_node_t *first,
                                         calculator_ui_layout_node_t *second)
{
    const calculator_formula_node_t *a;
    const calculator_formula_node_t *b;
    if (first == NULL) return second;
    if (second == NULL) return first;
    a = calculator_formula_node(first);
    b = calculator_formula_node(second);
    return compound(parser, CALCULATOR_UI_LAYOUT_ROW, first, second,
                    a->source_start, a->source_end, b->source_end);
}

static bool name_equal(const formula_parser_t *parser, uint16_t start,
                       uint16_t end, const char *name)
{
    size_t length = strlen(name);
    return length == (size_t)(end - start) &&
           memcmp(parser->source + start, name, length) == 0;
}

static uint16_t utf8_length(const char *source, uint16_t remaining)
{
    const unsigned char first = (unsigned char)source[0];
    if (first < 0x80u) return 1u;
    if ((first & 0xe0u) == 0xc0u && remaining >= 2u) return 2u;
    if ((first & 0xf0u) == 0xe0u && remaining >= 3u) return 3u;
    if ((first & 0xf8u) == 0xf0u && remaining >= 4u) return 4u;
    return 1u;
}

static calculator_ui_layout_node_t *parse_expression(formula_parser_t *parser);

static calculator_ui_layout_node_t *parse_primary(formula_parser_t *parser)
{
    uint16_t start = parser->position;
    char current;
    if (start >= parser->length) {
        /* A dangling top-level operator ("-") shows only itself; slot boxes
           belong exclusively to open templates like "log(" or a fraction. */
        calculator_formula_node_t *placeholder;
        if (parser->depth == 0u) return text_range(parser, start, start);
        placeholder = allocate_node(
            parser, CALCULATOR_UI_LAYOUT_PLACEHOLDER, start, start);
        return placeholder == NULL ? NULL : &placeholder->layout;
    }
    current = parser->source[start];
    if (current == ')' || current == ',' ||
        current == CALCULATOR_FORMULA_GROUP_CLOSE) {
        calculator_formula_node_t *placeholder;
        if (parser->depth == 0u) return text_range(parser, start, start);
        placeholder = allocate_node(
            parser, CALCULATOR_UI_LAYOUT_PLACEHOLDER, start, start);
        return placeholder == NULL ? NULL : &placeholder->layout;
    }
    if (current == '(' || current == CALCULATOR_FORMULA_GROUP_OPEN) {
        calculator_ui_layout_node_t *inside;
        calculator_formula_node_t *node;
        char close = current == '(' ? ')' : CALCULATOR_FORMULA_GROUP_CLOSE;
        bool closed = false;
        ++parser->position;
        ++parser->depth;
        if (parser->position >= parser->length ||
            parser->source[parser->position] == close) {
            node = allocate_node(parser, CALCULATOR_UI_LAYOUT_PLACEHOLDER,
                                 parser->position, parser->position);
            inside = node == NULL ? NULL : &node->layout;
        } else {
            inside = parse_expression(parser);
        }
        if (parser->position < parser->length &&
            parser->source[parser->position] == close) {
            ++parser->position;
            closed = true;
        }
        --parser->depth;
        node = allocate_node(parser,
                             current == CALCULATOR_FORMULA_GROUP_OPEN ?
                                 CALCULATOR_UI_LAYOUT_GROUP :
                             closed ? CALCULATOR_UI_LAYOUT_PARENTHESES :
                                      CALCULATOR_UI_LAYOUT_OPEN_PARENTHESIS,
                             start, parser->position);
        if (node == NULL) return NULL;
        node->layout.first = inside;
        node->separator = start;
        return &node->layout;
    }
    if (isalpha((unsigned char)current) || current == '_') {
        uint16_t name_end;
        calculator_ui_layout_node_t *name_node;
        while (parser->position < parser->length &&
               (isalnum((unsigned char)parser->source[parser->position]) ||
                parser->source[parser->position] == '_')) {
            ++parser->position;
        }
        name_end = parser->position;
        if (parser->position < parser->length && parser->source[parser->position] == '(') {
            calculator_ui_layout_node_t *first;
            calculator_ui_layout_node_t *second = NULL;
            calculator_ui_layout_node_t *third = NULL;
            calculator_ui_layout_node_t *arguments;
            calculator_formula_node_t *parentheses;
            uint16_t open = parser->position++;
            bool closed = false;
            ++parser->depth;
            first = parse_expression(parser);
            if (parser->position < parser->length && parser->source[parser->position] == ',') {
                calculator_ui_layout_node_t *comma;
                calculator_ui_layout_node_t *second_comma = NULL;
                uint16_t comma_position = parser->position++;
                second = parse_expression(parser);
                comma = literal(parser, ",", comma_position, (uint16_t)(comma_position + 1u));
                if (parser->position < parser->length && parser->source[parser->position] == ',') {
                    uint16_t second_comma_position = parser->position++;
                    third = parse_expression(parser);
                    second_comma = literal(parser, ",", second_comma_position,
                                           (uint16_t)(second_comma_position + 1u));
                }
                arguments = row(parser, row(parser, first, comma), second);
                if (third != NULL) {
                    arguments = row(parser, arguments,
                                    row(parser, second_comma, third));
                }
            } else {
                arguments = first;
            }
            if (parser->position < parser->length && parser->source[parser->position] == ')') {
                ++parser->position;
                closed = true;
            }
            --parser->depth;
            if (name_equal(parser, start, name_end, "sqrt")) {
                return compound(parser, CALCULATOR_UI_LAYOUT_ROOT, first, NULL,
                                start, open, parser->position);
            }
            if (name_equal(parser, start, name_end, "cbrt")) {
                calculator_ui_layout_node_t *index = literal(parser, "3", start, name_end);
                return compound(parser, CALCULATOR_UI_LAYOUT_ROOT, first, index,
                                start, open, parser->position);
            }
            if (name_equal(parser, start, name_end, "root") && second != NULL) {
                return compound(parser, CALCULATOR_UI_LAYOUT_ROOT, second, first,
                                start, open, parser->position);
            }
            if (name_equal(parser, start, name_end, "int") &&
                second != NULL && third != NULL) {
                calculator_ui_layout_node_t *integral = compound(
                    parser, CALCULATOR_UI_LAYOUT_INTEGRAL, first, second,
                    start, open, parser->position);
                if (integral != NULL) integral->third = third;
                return integral;
            }
            name_node = text_range(parser, start, name_end);
            if (!closed && second == NULL && first != NULL &&
                first->type == CALCULATOR_UI_LAYOUT_PLACEHOLDER) {
                /* A still-empty open call ("log(") displays the name plus one
                   slot box; the literal parenthesis glyphs only appear once
                   the argument has content. */
                return row(parser, name_node, first);
            }
            parentheses = allocate_node(parser,
                                        closed ? CALCULATOR_UI_LAYOUT_PARENTHESES :
                                                 CALCULATOR_UI_LAYOUT_OPEN_PARENTHESIS,
                                        open, parser->position);
            if (parentheses == NULL) return NULL;
            parentheses->layout.first = arguments;
            parentheses->separator = open;
            return row(parser, name_node, &parentheses->layout);
        }
        return text_range(parser, start, name_end);
    }
    if ((unsigned char)current >= 0x80u) {
        parser->position = (uint16_t)(parser->position +
            utf8_length(parser->source + parser->position,
                        (uint16_t)(parser->length - parser->position)));
        return text_range(parser, start, parser->position);
    }
    if (isdigit((unsigned char)current) || current == '.') {
        while (parser->position < parser->length &&
               (isdigit((unsigned char)parser->source[parser->position]) ||
                parser->source[parser->position] == '.')) {
            ++parser->position;
        }
        return text_range(parser, start, parser->position);
    }
    if (current == '/' || current == '*') {
        /* A dangling operator reached as a primary (the tail of a run of
           operator keys) keeps its operator sign glyph: '/' never degrades
           into a literal slash just because it follows another operator. */
        ++parser->position;
        return literal(parser, current == '/' ? "\xc3\xb7" : "\xc3\x97",
                       start, parser->position);
    }
    ++parser->position;
    return text_range(parser, start, parser->position);
}

static calculator_ui_layout_node_t *parse_power(formula_parser_t *parser)
{
    calculator_ui_layout_node_t *base = parse_primary(parser);
    if (parser->position < parser->length && parser->source[parser->position] == '^') {
        uint16_t separator = parser->position++;
        calculator_ui_layout_node_t *exponent = parse_power(parser);
        calculator_ui_layout_node_t *display_exponent = exponent;
        const calculator_formula_node_t *base_node = calculator_formula_node(base);
        const calculator_formula_node_t *exponent_node = calculator_formula_node(exponent);
        if (exponent != NULL && exponent->type == CALCULATOR_UI_LAYOUT_PARENTHESES) {
            display_exponent = (calculator_ui_layout_node_t *)exponent->first;
        }
        return compound(parser, CALCULATOR_UI_LAYOUT_POWER, base, display_exponent,
                        base_node->source_start, separator, exponent_node->source_end);
    }
    return base;
}

static bool primary_starts(char value)
{
    unsigned char byte = (unsigned char)value;
    return value == '(' || value == CALCULATOR_FORMULA_GROUP_OPEN ||
           value == '.' || value == '_' || byte >= 0x80u ||
           isalnum(byte) || value == '!';
}

static calculator_ui_layout_node_t *parse_product(formula_parser_t *parser)
{
    calculator_ui_layout_node_t *left = parse_power(parser);
    while (parser->position < parser->length) {
        char operation = parser->source[parser->position];
        if (operation == '*' || operation == '/') {
            uint16_t separator = parser->position++;
            calculator_ui_layout_node_t *right = parse_power(parser);
            const calculator_formula_node_t *a = calculator_formula_node(left);
            const calculator_formula_node_t *b = calculator_formula_node(right);
            if (operation == '/') {
                calculator_ui_layout_node_t *numerator = left;
                calculator_ui_layout_node_t *denominator = right;
                /* Only the fraction template (group-wrapped operands) renders
                   as a stacked fraction; the division key types a plain '/'
                   that must display as the division sign, like the FX-991. */
                if (numerator != NULL && numerator->type == CALCULATOR_UI_LAYOUT_GROUP &&
                    denominator != NULL && denominator->type == CALCULATOR_UI_LAYOUT_GROUP) {
                    numerator = (calculator_ui_layout_node_t *)numerator->first;
                    denominator = (calculator_ui_layout_node_t *)denominator->first;
                    left = compound(parser, CALCULATOR_UI_LAYOUT_FRACTION, numerator, denominator,
                                    a->source_start, separator, b->source_end);
                } else {
                    calculator_ui_layout_node_t *divide =
                        literal(parser, "\xc3\xb7", separator, (uint16_t)(separator + 1u));
                    left = row(parser, row(parser, left, divide), right);
                }
            } else {
                calculator_ui_layout_node_t *multiply =
                    literal(parser, "\xc3\x97", separator, (uint16_t)(separator + 1u));
                left = row(parser, row(parser, left, multiply), right);
            }
        } else if (primary_starts(operation)) {
            left = row(parser, left, parse_power(parser));
        } else {
            break;
        }
    }
    return left;
}

static calculator_ui_layout_node_t *parse_sum(formula_parser_t *parser)
{
    calculator_ui_layout_node_t *left;
    if (parser->position < parser->length &&
        (parser->source[parser->position] == '+' || parser->source[parser->position] == '-')) {
        uint16_t sign = parser->position++;
        left = row(parser, text_range(parser, sign, parser->position), parse_product(parser));
    } else {
        left = parse_product(parser);
    }
    while (parser->position < parser->length &&
           (parser->source[parser->position] == '+' || parser->source[parser->position] == '-')) {
        uint16_t operation = parser->position++;
        /* Capture the operator node before parsing the right side: the
           argument list reads parser->position, and C leaves the evaluation
           order of the two calls undefined. */
        calculator_ui_layout_node_t *sign =
            text_range(parser, operation, parser->position);
        calculator_ui_layout_node_t *right = parse_product(parser);
        left = row(parser, row(parser, left, sign), right);
    }
    return left;
}

static calculator_ui_layout_node_t *parse_expression(formula_parser_t *parser)
{
    calculator_ui_layout_node_t *left = parse_sum(parser);
    while (parser->position < parser->length && parser->source[parser->position] == '=') {
        uint16_t operation = parser->position++;
        calculator_ui_layout_node_t *sign =
            text_range(parser, operation, parser->position);
        calculator_ui_layout_node_t *right = parse_sum(parser);
        left = row(parser, row(parser, left, sign), right);
    }
    return left;
}

bool calculator_formula_parse(calculator_formula_t *formula, const char *source)
{
    formula_parser_t parser;
    calculator_ui_layout_node_t *root;
    size_t length;
    if (formula == NULL || source == NULL) return false;
    memset(formula, 0, sizeof(*formula));
    length = strlen(source);
    if (length > UINT16_MAX) return false;
    parser.formula = formula;
    parser.source = source;
    parser.length = (uint16_t)length;
    parser.position = 0u;
    parser.depth = 0u;
    parser.failed = false;
    root = parse_expression(&parser);
    while (!parser.failed && parser.position < parser.length) {
        uint16_t start = parser.position++;
        root = row(&parser, root, text_range(&parser, start, parser.position));
    }
    (void)root;
    formula->complete = !parser.failed && formula->node_count != 0u;
    return formula->complete;
}

bool calculator_formula_export_expression(const char *source, char *destination,
                                          size_t capacity)
{
    size_t index;
    size_t depth = 0u;
    if (source == NULL || destination == NULL || capacity == 0u) return false;
    for (index = 0u; source[index] != '\0'; ++index) {
        char value = source[index];
        if (index + 1u >= capacity) {
            destination[0] = '\0';
            return false;
        }
        if (value == CALCULATOR_FORMULA_GROUP_OPEN) {
            if (source[index + 1u] == CALCULATOR_FORMULA_GROUP_CLOSE) {
                destination[0] = '\0';
                return false;
            }
            ++depth;
            destination[index] = '(';
        } else if (value == CALCULATOR_FORMULA_GROUP_CLOSE) {
            if (depth == 0u) {
                destination[0] = '\0';
                return false;
            }
            --depth;
            destination[index] = ')';
        } else {
            destination[index] = value;
        }
    }
    destination[index] = '\0';
    return depth == 0u;
}

const calculator_ui_layout_node_t *calculator_formula_root(const calculator_formula_t *formula)
{
    return formula != NULL && formula->complete && formula->node_count != 0u ?
           &formula->nodes[formula->node_count - 1u].layout : NULL;
}

const calculator_formula_node_t *calculator_formula_node(
    const calculator_ui_layout_node_t *layout)
{
    return (const calculator_formula_node_t *)layout;
}
