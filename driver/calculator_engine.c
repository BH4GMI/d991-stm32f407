/* !!! 仅供参考,不参与任何构建 !!!
 * 本文件的现行实现是 Rust(rust/crates/),此 C 副本仅作行为参考。
 * 契约以同名 .h 头文件为准;布局由 driver/tests/test_abi_layout.c 锁定。
 * 详见 AGENTS.md「Rust 可移植核心」。
 */
#include "calculator_engine.h"

#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846264338327950288
#endif

#define CALC_EPSILON 1.0e-12
#define CALC_ROOT_EPSILON 1.0e-10
#define CALC_MAX_ITERATIONS 128u

typedef struct {
    calculator_engine_t *engine;
    const char *cursor;
    const char *error_cursor;
    bool has_x;
    double x;
    const char *variable_names;
    const double *variable_values;
    uint8_t variable_count;
    calc_status_t status;
} expression_parser_t;

static void parser_fail(expression_parser_t *parser, calc_status_t status,
                        const char *position)
{
    if (parser->status == CALC_OK) parser->status = status;
    if (parser->error_cursor == NULL) parser->error_cursor = position;
}

static bool finite_number(double value) { return isfinite(value) != 0; }
static double angle_to_radians(double value, calc_angle_t angle)
{
    if (angle == CALC_ANGLE_DEG) return value * M_PI / 180.0;
    if (angle == CALC_ANGLE_GRA) return value * M_PI / 200.0;
    return value;
}
static double radians_to_angle(double value, calc_angle_t angle)
{
    if (angle == CALC_ANGLE_DEG) return value * 180.0 / M_PI;
    if (angle == CALC_ANGLE_GRA) return value * 200.0 / M_PI;
    return value;
}

static calc_complex_t complex_make(double real, double imag)
{
    calc_complex_t value = {real, imag};
    return value;
}
static calc_complex_t complex_add(calc_complex_t a, calc_complex_t b)
{ return complex_make(a.real + b.real, a.imag + b.imag); }
static calc_complex_t complex_sub(calc_complex_t a, calc_complex_t b)
{ return complex_make(a.real - b.real, a.imag - b.imag); }
static calc_complex_t complex_mul(calc_complex_t a, calc_complex_t b)
{ return complex_make(a.real * b.real - a.imag * b.imag, a.real * b.imag + a.imag * b.real); }
static double complex_abs_value(calc_complex_t value)
{ return hypot(value.real, value.imag); }
static calc_complex_t complex_div(calc_complex_t a, calc_complex_t b, calc_status_t *status)
{
    double scale = b.real * b.real + b.imag * b.imag;
    if (scale <= DBL_MIN) {
        *status = CALC_ERROR_DIVIDE_BY_ZERO;
        return complex_make(0.0, 0.0);
    }
    return complex_make((a.real * b.real + a.imag * b.imag) / scale,
                        (a.imag * b.real - a.real * b.imag) / scale);
}
static calc_complex_t complex_exp_value(calc_complex_t z)
{
    double magnitude = exp(z.real);
    return complex_make(magnitude * cos(z.imag), magnitude * sin(z.imag));
}
static calc_complex_t complex_log_value(calc_complex_t z, calc_status_t *status)
{
    double magnitude = complex_abs_value(z);
    if (magnitude <= DBL_MIN) {
        *status = CALC_ERROR_DOMAIN;
        return complex_make(0.0, 0.0);
    }
    return complex_make(log(magnitude), atan2(z.imag, z.real));
}
static calc_complex_t complex_sqrt_value(calc_complex_t z)
{
    double magnitude = complex_abs_value(z);
    double real = sqrt(fmax(0.0, (magnitude + z.real) * 0.5));
    double imag = copysign(sqrt(fmax(0.0, (magnitude - z.real) * 0.5)), z.imag);
    return complex_make(real, imag);
}
static calc_complex_t complex_pow_value(calc_complex_t base, calc_complex_t exponent,
                                        calc_status_t *status)
{
    calc_complex_t logarithm;
    if (complex_abs_value(base) <= DBL_MIN) {
        if (fabs(exponent.imag) < CALC_EPSILON && exponent.real > 0.0) {
            return complex_make(0.0, 0.0);
        }
        *status = CALC_ERROR_DOMAIN;
        return complex_make(0.0, 0.0);
    }
    logarithm = complex_log_value(base, status);
    return complex_exp_value(complex_mul(exponent, logarithm));
}
static calc_complex_t complex_sin_value(calc_complex_t z)
{ return complex_make(sin(z.real) * cosh(z.imag), cos(z.real) * sinh(z.imag)); }
static calc_complex_t complex_cos_value(calc_complex_t z)
{ return complex_make(cos(z.real) * cosh(z.imag), -sin(z.real) * sinh(z.imag)); }
static calc_complex_t complex_tan_value(calc_complex_t z, calc_status_t *status)
{ return complex_div(complex_sin_value(z), complex_cos_value(z), status); }
static calc_complex_t complex_sinh_value(calc_complex_t z)
{ return complex_make(sinh(z.real) * cos(z.imag), cosh(z.real) * sin(z.imag)); }
static calc_complex_t complex_cosh_value(calc_complex_t z)
{ return complex_make(cosh(z.real) * cos(z.imag), sinh(z.real) * sin(z.imag)); }
static calc_complex_t complex_tanh_value(calc_complex_t z, calc_status_t *status)
{ return complex_div(complex_sinh_value(z), complex_cosh_value(z), status); }

static void parser_skip_spaces(expression_parser_t *parser)
{
    while (isspace((unsigned char)*parser->cursor)) ++parser->cursor;
}
static bool parser_consume(expression_parser_t *parser, char character)
{
    parser_skip_spaces(parser);
    if (*parser->cursor != character) return false;
    ++parser->cursor;
    return true;
}
static bool identifier_equal(const char *identifier, size_t length, const char *expected)
{ return strlen(expected) == length && strncmp(identifier, expected, length) == 0; }

static calc_complex_t parser_expression(expression_parser_t *parser);
static calc_complex_t parser_power(expression_parser_t *parser);
static double factorial_value(double input, calc_status_t *status);
static int extra_variable_index(char name);

static bool integral_argument(double value, double *result)
{
    double rounded = round(value);
    if (fabs(value) > 9.0e15 || fabs(value - rounded) > CALC_EPSILON) return false;
    *result = rounded;
    return true;
}

static double gcd_value(double left, double right, calc_status_t *status)
{
    double a;
    double b;
    if (!integral_argument(left, &a) || !integral_argument(right, &b) ||
        a < 0.0 || b < 0.0 || (a == 0.0 && b == 0.0)) {
        *status = CALC_ERROR_DOMAIN;
        return 0.0;
    }
    while (b != 0.0) {
        double remainder = fmod(a, b);
        a = b;
        b = remainder;
    }
    return a;
}

static double lcm_value(double left, double right, calc_status_t *status)
{
    double divisor = gcd_value(left, right, status);
    if (*status != CALC_OK) return 0.0;
    if (divisor == 0.0) return 0.0;
    if ((left / divisor) * right > 9.0e15) {
        *status = CALC_ERROR_OVERFLOW;
        return 0.0;
    }
    return fabs((left / divisor) * right);
}

static calc_complex_t parser_function(expression_parser_t *parser, const char *name,
                                      size_t name_length, calc_complex_t first)
{
    calc_complex_t second = complex_make(0.0, 0.0);
    calc_complex_t third = complex_make(0.0, 0.0);
    calc_status_t *status = &parser->status;
    bool has_second = false;
    bool has_third = false;
    if (parser_consume(parser, ',')) {
        second = parser_expression(parser);
        has_second = true;
        if (parser_consume(parser, ',')) {
            third = parser_expression(parser);
            has_third = true;
        }
    }
    if (!parser_consume(parser, ')')) {
        parser_fail(parser, CALC_ERROR_SYNTAX, parser->cursor);
        return complex_make(0.0, 0.0);
    }
    if (identifier_equal(name, name_length, "GCD")) {
        if (!has_second) { *status = CALC_ERROR_SYNTAX; return complex_make(0.0, 0.0); }
        return complex_make(gcd_value(first.real, second.real, status), 0.0);
    }
    if (identifier_equal(name, name_length, "LCM")) {
        if (!has_second) { *status = CALC_ERROR_SYNTAX; return complex_make(0.0, 0.0); }
        return complex_make(lcm_value(first.real, second.real, status), 0.0);
    }
    if (identifier_equal(name, name_length, "Int")) return complex_make(trunc(first.real), 0.0);
    if (identifier_equal(name, name_length, "Intg")) return complex_make(floor(first.real), 0.0);
    if (identifier_equal(name, name_length, "Frac")) return complex_make(first.real - trunc(first.real), 0.0);
    if (identifier_equal(name, name_length, "fact")) return complex_make(factorial_value(first.real, status), 0.0);
    if (identifier_equal(name, name_length, "mix")) {
        if (!has_second || !has_third || fabs(second.imag) > CALC_EPSILON ||
            fabs(third.imag) > CALC_EPSILON || third.real == 0.0) {
            *status = CALC_ERROR_SYNTAX;
            return complex_make(0.0, 0.0);
        }
        return complex_make(first.real + second.real / third.real, 0.0);
    }
    if (identifier_equal(name, name_length, "dms")) {
        double value = first.real;
        if (has_second) value += second.real / 60.0;
        if (has_third) value += third.real / 3600.0;
        return complex_make(value, 0.0);
    }
    if (identifier_equal(name, name_length, "sin")) return complex_sin_value(complex_make(angle_to_radians(first.real, parser->engine->angle), angle_to_radians(first.imag, parser->engine->angle)));
    if (identifier_equal(name, name_length, "cos")) return complex_cos_value(complex_make(angle_to_radians(first.real, parser->engine->angle), angle_to_radians(first.imag, parser->engine->angle)));
    if (identifier_equal(name, name_length, "tan")) return complex_tan_value(complex_make(angle_to_radians(first.real, parser->engine->angle), angle_to_radians(first.imag, parser->engine->angle)), status);
    if (identifier_equal(name, name_length, "sinh")) return complex_sinh_value(first);
    if (identifier_equal(name, name_length, "cosh")) return complex_cosh_value(first);
    if (identifier_equal(name, name_length, "tanh")) return complex_tanh_value(first, status);
    if (identifier_equal(name, name_length, "sqrt")) return complex_sqrt_value(first);
    if (identifier_equal(name, name_length, "cbrt")) {
        if (fabs(first.imag) < CALC_EPSILON) return complex_make(cbrt(first.real), 0.0);
        return complex_pow_value(first, complex_make(1.0 / 3.0, 0.0), status);
    }
    if (identifier_equal(name, name_length, "ln")) return complex_log_value(first, status);
    if (identifier_equal(name, name_length, "log")) {
        calc_complex_t divisor = complex_make(log(has_second ? second.real : 10.0), 0.0);
        return complex_div(complex_log_value(first, status), divisor, status);
    }
    if (identifier_equal(name, name_length, "exp")) return complex_exp_value(first);
    if (identifier_equal(name, name_length, "Abs")) return complex_make(complex_abs_value(first), 0.0);
    if (identifier_equal(name, name_length, "arg")) return complex_make(radians_to_angle(atan2(first.imag, first.real), parser->engine->angle), 0.0);
    if (identifier_equal(name, name_length, "conj")) return complex_make(first.real, -first.imag);
    if (identifier_equal(name, name_length, "Re")) return complex_make(first.real, 0.0);
    if (identifier_equal(name, name_length, "Im")) return complex_make(first.imag, 0.0);
    if (identifier_equal(name, name_length, "root") && has_second) return complex_pow_value(second, complex_div(complex_make(1.0, 0.0), first, status), status);
    if (identifier_equal(name, name_length, "Pol") && has_second) return complex_make(hypot(first.real, second.real), 0.0);
    if (identifier_equal(name, name_length, "Rec") && has_second) return complex_make(first.real * cos(angle_to_radians(second.real, parser->engine->angle)), 0.0);
    if (identifier_equal(name, name_length, "RanInt") && has_second) {
        int32_t random_value = 0;
        *status = calculator_engine_random_integer(parser->engine, (int32_t)first.real,
                                                   (int32_t)second.real, &random_value);
        return complex_make((double)random_value, 0.0);
    }
    if (identifier_equal(name, name_length, "Rnd")) return complex_make(round(first.real * 1.0e9) / 1.0e9, round(first.imag * 1.0e9) / 1.0e9);
    if (identifier_equal(name, name_length, "asin") || identifier_equal(name, name_length, "acos") || identifier_equal(name, name_length, "atan")) {
        if (fabs(first.imag) > CALC_EPSILON) { *status = CALC_ERROR_DOMAIN; return complex_make(0.0, 0.0); }
        if (identifier_equal(name, name_length, "asin")) first.real = asin(first.real);
        else if (identifier_equal(name, name_length, "acos")) first.real = acos(first.real);
        else first.real = atan(first.real);
        if (!finite_number(first.real)) { *status = CALC_ERROR_DOMAIN; return complex_make(0.0, 0.0); }
        return complex_make(radians_to_angle(first.real, parser->engine->angle), 0.0);
    }
    if (identifier_equal(name, name_length, "asinh") || identifier_equal(name, name_length, "acosh") || identifier_equal(name, name_length, "atanh")) {
        if (fabs(first.imag) > CALC_EPSILON) { *status = CALC_ERROR_DOMAIN; return complex_make(0.0, 0.0); }
        if (identifier_equal(name, name_length, "asinh")) first.real = asinh(first.real);
        else if (identifier_equal(name, name_length, "acosh")) first.real = acosh(first.real);
        else first.real = atanh(first.real);
        if (!finite_number(first.real)) *status = CALC_ERROR_DOMAIN;
        return complex_make(first.real, 0.0);
    }
    *status = CALC_ERROR_SYNTAX;
    return complex_make(0.0, 0.0);
}

static calc_complex_t parser_primary(expression_parser_t *parser)
{
    const char *start;
    size_t identifier_length;
    char *number_end;
    double number;
    calc_complex_t value;
    parser_skip_spaces(parser);
    if (parser_consume(parser, '(')) {
        value = parser_expression(parser);
        if (!parser_consume(parser, ')')) {
            parser_fail(parser, CALC_ERROR_SYNTAX, parser->cursor);
        }
        return value;
    }
    if (isdigit((unsigned char)*parser->cursor) || *parser->cursor == '.') {
        {
            const char *p = parser->cursor;
            double fraction = 0.1;
            number = 0.0;
            while (isdigit((unsigned char)*p)) { number = number * 10.0 + (double)(*p - '0'); ++p; }
            if (*p == '.') {
                ++p;
                while (isdigit((unsigned char)*p)) { number += (double)(*p - '0') * fraction; fraction *= 0.1; ++p; }
            }
            if (*p == 'e' || *p == 'E') {
                int exponent = 0; int sign = 1; ++p;
                if (*p == '+' || *p == '-') { if (*p == '-') sign = -1; ++p; }
                if (!isdigit((unsigned char)*p)) {
                    parser_fail(parser, CALC_ERROR_SYNTAX, p);
                }
                while (isdigit((unsigned char)*p)) { exponent = exponent * 10 + (*p - '0'); ++p; }
                number *= pow(10.0, (double)(sign * exponent));
            }
            number_end = (char *)p;
        }
        parser->cursor = number_end;
        return complex_make(number, 0.0);
    }
    if (isalpha((unsigned char)*parser->cursor) || *parser->cursor == '#') {
        start = parser->cursor;
        if (*parser->cursor == '#') ++parser->cursor;
        else while (isalnum((unsigned char)*parser->cursor) || *parser->cursor == '_' ||
                    *parser->cursor == '#') ++parser->cursor;
        identifier_length = (size_t)(parser->cursor - start);
        if (identifier_length > 1u && start[0] >= 'A' && start[0] <= 'F' &&
            !identifier_equal(start, identifier_length, "Ans") &&
            !identifier_equal(start, identifier_length, "Abs") &&
            !identifier_equal(start, identifier_length, "Frac")) {
            parser->cursor = start + 1;
            identifier_length = 1u;
        }
        parser_skip_spaces(parser);
        if (parser_consume(parser, '(')) {
            value = parser_expression(parser);
            return parser_function(parser, start, identifier_length, value);
        }
        if (identifier_equal(start, identifier_length, "pi")) return complex_make(M_PI, 0.0);
        if (identifier_equal(start, identifier_length, "e")) return complex_make(exp(1.0), 0.0);
        if (identifier_equal(start, identifier_length, "i")) return complex_make(0.0, 1.0);
        if (identifier_equal(start, identifier_length, "Ans")) return parser->engine->complex_ans;
        if ((identifier_equal(start, identifier_length, "x") || identifier_equal(start, identifier_length, "X")) && parser->has_x) return complex_make(parser->x, 0.0);
        if (identifier_length == 1u) {
            int extra = extra_variable_index(start[0]);
            if (extra >= 0) return complex_make(parser->engine->extra_variable[extra], 0.0);
        }
        if (identifier_length == 1u) {
            uint8_t variable_index;
            for (variable_index = 0u; variable_index < parser->variable_count;
                 ++variable_index) {
                if (start[0] == parser->variable_names[variable_index] ||
                    (char)toupper((unsigned char)start[0]) ==
                    (char)toupper((unsigned char)parser->variable_names[variable_index])) {
                    return complex_make(parser->variable_values[variable_index], 0.0);
                }
            }
            if (start[0] >= 'A' && start[0] <= 'F') {
                return complex_make(parser->engine->variable[start[0] - 'A'], 0.0);
            }
        }
        if (identifier_equal(start, identifier_length, "Ran") || identifier_equal(start, identifier_length, "Ran#")) return complex_make(calculator_engine_random(parser->engine), 0.0);
    }
    parser_fail(parser, CALC_ERROR_SYNTAX, parser->cursor);
    return complex_make(0.0, 0.0);
}

static double factorial_value(double input, calc_status_t *status)
{
    uint32_t index;
    double result = 1.0;
    double rounded = round(input);
    if (input < 0.0 || fabs(input - rounded) > CALC_EPSILON || rounded > 170.0) {
        *status = CALC_ERROR_DOMAIN;
        return 0.0;
    }
    for (index = 2u; index <= (uint32_t)rounded; ++index) result *= (double)index;
    return result;
}

static calc_complex_t parser_postfix(expression_parser_t *parser)
{
    calc_complex_t value = parser_primary(parser);
    for (;;) {
        if (parser_consume(parser, '!')) {
            if (fabs(value.imag) > CALC_EPSILON) parser->status = CALC_ERROR_DOMAIN;
            value = complex_make(factorial_value(value.real, &parser->status), 0.0);
        } else if (parser_consume(parser, '%')) {
            value.real /= 100.0; value.imag /= 100.0;
        } else break;
    }
    return value;
}
static calc_complex_t parser_unary(expression_parser_t *parser)
{
    if (parser_consume(parser, '+')) return parser_unary(parser);
    if (parser_consume(parser, '-')) {
        calc_complex_t value = parser_unary(parser);
        return complex_make(-value.real, -value.imag);
    }
    return parser_power(parser);
}
static calc_complex_t parser_power(expression_parser_t *parser)
{
    calc_complex_t left = parser_postfix(parser);
    const char *operator_position;
    parser_skip_spaces(parser);
    operator_position = parser->cursor;
    if (parser_consume(parser, '^')) {
        calc_status_t previous = parser->status;
        calc_complex_t right = parser_unary(parser);
        left = complex_pow_value(left, right, &parser->status);
        if (previous == CALC_OK && parser->status != CALC_OK &&
            parser->error_cursor == NULL) {
            parser->error_cursor = operator_position;
        }
    }
    return left;
}
static bool parser_starts_primary(expression_parser_t *parser)
{
    const char *p = parser->cursor;
    while (isspace((unsigned char)*p)) ++p;
    if (strncmp(p, "nPr", 3u) == 0 || strncmp(p, "nCr", 3u) == 0) return false;
    return *p == '(' || *p == '.' || isdigit((unsigned char)*p) || isalpha((unsigned char)*p) || *p == '#';
}
static calc_complex_t parser_product(expression_parser_t *parser)
{
    calc_complex_t value = parser_unary(parser);
    for (;;) {
        const char *operator_position;
        calc_status_t previous;
        parser_skip_spaces(parser);
        operator_position = parser->cursor;
        previous = parser->status;
        if (parser_consume(parser, '*')) {
            value = complex_mul(value, parser_unary(parser));
        } else if (parser_consume(parser, '/')) {
            value = complex_div(value, parser_unary(parser), &parser->status);
        } else if (parser_starts_primary(parser)) {
            value = complex_mul(value, parser_unary(parser));
        } else {
            break;
        }
        if (previous == CALC_OK && parser->status != CALC_OK &&
            parser->error_cursor == NULL) {
            parser->error_cursor = operator_position;
        }
    }
    return value;
}
static bool parser_word(expression_parser_t *parser, const char *word)
{
    size_t length = strlen(word);
    parser_skip_spaces(parser);
    if (strncmp(parser->cursor, word, length) != 0) return false;
    parser->cursor += length;
    return true;
}
static calc_complex_t parser_combination(expression_parser_t *parser)
{
    calc_complex_t value = parser_product(parser);
    for (;;) {
        double calculated = 0.0;
        calc_complex_t right;
        bool permutation;
        if (parser_word(parser, "nPr")) permutation = true;
        else if (parser_word(parser, "nCr")) permutation = false;
        else break;
        right = parser_product(parser);
        if (fabs(value.imag) > CALC_EPSILON || fabs(right.imag) > CALC_EPSILON) parser->status = CALC_ERROR_DOMAIN;
        else if (permutation) parser->status = calculator_engine_permutation((uint32_t)round(value.real), (uint32_t)round(right.real), &calculated);
        else parser->status = calculator_engine_combination((uint32_t)round(value.real), (uint32_t)round(right.real), &calculated);
        value = complex_make(calculated, 0.0);
    }
    return value;
}
static calc_complex_t parser_expression(expression_parser_t *parser)
{
    calc_complex_t value = parser_combination(parser);
    for (;;) {
        if (parser_consume(parser, '+')) value = complex_add(value, parser_combination(parser));
        else if (parser_consume(parser, '-')) value = complex_sub(value, parser_combination(parser));
        else break;
    }
    return value;
}

void calculator_engine_init(calculator_engine_t *engine)
{
    if (engine == NULL) return;
    memset(engine, 0, sizeof(*engine));
    engine->angle = CALC_ANGLE_DEG;
    engine->random_state = 0x6D2B79F5u;
}

static int extra_variable_index(char name)
{
    switch (name) {
    case 'X': return 0;
    case 'Y': return 1;
    case 'M': return 2;
    default: return -1;
    }
}

calc_status_t calculator_engine_set_variable(calculator_engine_t *engine,
                                             char name, double value)
{
    int extra;
    if (engine == NULL || !finite_number(value)) {
        return CALC_ERROR_ARGUMENT;
    }
    extra = extra_variable_index(name);
    if (extra >= 0) {
        engine->extra_variable[extra] = value;
        return CALC_OK;
    }
    if (name < 'A' || name > 'F') {
        return CALC_ERROR_ARGUMENT;
    }
    engine->variable[name - 'A'] = value;
    return CALC_OK;
}

calc_status_t calculator_engine_get_variable(const calculator_engine_t *engine,
                                             char name, double *value)
{
    int extra;
    if (engine == NULL || value == NULL) {
        return CALC_ERROR_ARGUMENT;
    }
    extra = extra_variable_index(name);
    if (extra >= 0) {
        *value = engine->extra_variable[extra];
        return CALC_OK;
    }
    if (name < 'A' || name > 'F') {
        return CALC_ERROR_ARGUMENT;
    }
    *value = engine->variable[name - 'A'];
    return CALC_OK;
}

const char *calculator_engine_status_text(calc_status_t status)
{
    static const char *const text[] = {
        "OK", "参数错误", "语法错误", "数学错误", "除数为零", "数值溢出",
        "矩阵奇异", "无解", "未收敛", "容量不足", "维数错误"
    };
    return (unsigned)status < sizeof(text) / sizeof(text[0]) ? text[status] : "未知错误";
}

calc_status_t calculator_engine_format_real(double value, char *text, size_t capacity)
{
    char digits[13];
    char output[40];
    size_t length = 0u;
    size_t digit_count = 12u;
    int exponent;
    size_t index;
    bool scientific;
    double normalized;
    if (text == NULL || capacity == 0u || !finite_number(value)) return CALC_ERROR_ARGUMENT;
    if (fabs(value) < 5.0e-15) value = 0.0;
    if (value == 0.0) {
        if (capacity < 2u) return CALC_ERROR_CAPACITY;
        text[0] = '0'; text[1] = '\0'; return CALC_OK;
    }
    if (value < 0.0) { output[length++] = '-'; value = -value; }
    exponent = (int)floor(log10(value));
    normalized = value / pow(10.0, (double)exponent);
    normalized += 5.0e-12;
    if (normalized >= 10.0) { normalized /= 10.0; ++exponent; }
    for (index = 0u; index < 12u; ++index) {
        int digit = (int)floor(normalized);
        digits[index] = (char)('0' + digit);
        normalized = (normalized - (double)digit) * 10.0;
    }
    while (digit_count > 1u && digits[digit_count - 1u] == '0') --digit_count;
    scientific = exponent >= 12 || exponent <= -5;
    if (scientific) {
        output[length++] = digits[0];
        if (digit_count > 1u) {
            output[length++] = '.';
            for (index = 1u; index < digit_count; ++index) output[length++] = digits[index];
        }
        output[length++] = 'e';
        if (exponent < 0) { output[length++] = '-'; exponent = -exponent; }
        else output[length++] = '+';
        if (exponent >= 100) output[length++] = (char)('0' + exponent / 100);
        if (exponent >= 10) output[length++] = (char)('0' + (exponent / 10) % 10);
        output[length++] = (char)('0' + exponent % 10);
    } else if (exponent >= 0) {
        for (index = 0u; index <= (size_t)exponent; ++index) {
            output[length++] = index < digit_count ? digits[index] : '0';
        }
        if (digit_count > (size_t)exponent + 1u) {
            output[length++] = '.';
            for (index = (size_t)exponent + 1u; index < digit_count; ++index) output[length++] = digits[index];
        }
    } else {
        output[length++] = '0'; output[length++] = '.';
        for (index = 0u; index < (size_t)(-exponent - 1); ++index) output[length++] = '0';
        for (index = 0u; index < digit_count; ++index) output[length++] = digits[index];
    }
    if (length + 1u > capacity) return CALC_ERROR_CAPACITY;
    memcpy(text, output, length); text[length] = '\0'; return CALC_OK;
}

calc_status_t calculator_engine_format_real_fixed(double value, unsigned precision,
                                                  char *text, size_t capacity)
{
    int written;
    if (text == NULL || capacity == 0u || !finite_number(value))
        return CALC_ERROR_ARGUMENT;
    if (precision > 12u) precision = 12u;
    written = snprintf(text, capacity, "%.*f", (int)precision, value);
    if (written < 0 || (size_t)written >= capacity) return CALC_ERROR_CAPACITY;
    return CALC_OK;
}

calc_status_t calculator_engine_format_real_sci(double value, unsigned digits,
                                                char *text, size_t capacity)
{
    char body[48];
    size_t length = 0u;
    unsigned precision = digits;
    int written;
    char *exponent;
    if (text == NULL || capacity == 0u || !finite_number(value))
        return CALC_ERROR_ARGUMENT;
    if (precision > 9u) precision = 9u;
    written = snprintf(body, sizeof(body), "%.*e", (int)precision, value);
    if (written < 0 || (size_t)written >= sizeof(body)) return CALC_ERROR_CAPACITY;
    /* Normalize "e+05" / "e-012" to the calculator's "e±nn" style. */
    exponent = strchr(body, 'e');
    if (exponent == NULL) return CALC_ERROR_CAPACITY;
    length = (size_t)(exponent - body);
    body[length++] = 'e';
    {
        int sign = 1;
        int magnitude = 0;
        char *p = exponent + 1;
        if (*p == '+') ++p;
        else if (*p == '-') { sign = -1; ++p; }
        while (*p != '\0') magnitude = magnitude * 10 + (*p++ - '0');
        body[length++] = sign < 0 ? '-' : '+';
        if (magnitude >= 100) body[length++] = (char)('0' + magnitude / 100);
        if (magnitude >= 10) body[length++] = (char)('0' + (magnitude / 10) % 10);
        body[length++] = (char)('0' + magnitude % 10);
    }
    if (length + 1u > capacity) return CALC_ERROR_CAPACITY;
    memcpy(text, body, length);
    text[length] = '\0';
    return CALC_OK;
}

static bool append_unsigned(char *text, size_t capacity, size_t *length,
                            uint64_t value)
{
    char digits[24];
    size_t count = 0u;
    if (text == NULL || length == NULL) return false;
    do {
        digits[count++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u && count < sizeof(digits));
    if (count == sizeof(digits) || *length + count + 1u > capacity) return false;
    while (count != 0u) text[(*length)++] = digits[--count];
    text[*length] = '\0';
    return true;
}

calc_status_t calculator_engine_format_fraction(double value, char *text,
                                                size_t capacity)
{
    const uint64_t max_denominator = 10000u;
    const double tolerance = 5.0e-10;
    double magnitude;
    double reciprocal;
    uint64_t p0 = 0u;
    uint64_t p1 = 1u;
    uint64_t q0 = 1u;
    uint64_t q1 = 0u;
    uint64_t numerator;
    uint64_t denominator;
    unsigned iteration;
    bool negative;
    if (text == NULL || capacity == 0u || !finite_number(value)) {
        return CALC_ERROR_ARGUMENT;
    }
    if (fabs(value) < 5.0e-15) value = 0.0;
    if (value == 0.0) {
        if (capacity < 2u) return CALC_ERROR_CAPACITY;
        text[0] = '0'; text[1] = '\0'; return CALC_OK;
    }
    negative = value < 0.0;
    magnitude = negative ? -value : value;
    if (magnitude > 9.0e15) return CALC_ERROR_DOMAIN;
    reciprocal = magnitude;
    numerator = 0u;
    denominator = 1u;
    for (iteration = 0u; iteration < 32u; ++iteration) {
        double integral = floor(reciprocal);
        uint64_t term;
        uint64_t p2;
        uint64_t q2;
        uint64_t candidate_p;
        uint64_t candidate_q;
        if (integral > 18446744073709551615.0) return CALC_ERROR_DOMAIN;
        term = (uint64_t)integral;
        if (p1 != 0u && term > (UINT64_MAX - p0) / p1) return CALC_ERROR_DOMAIN;
        if (q1 != 0u && term > (UINT64_MAX - q0) / q1) return CALC_ERROR_DOMAIN;
        p2 = term * p1 + p0;
        q2 = term * q1 + q0;
        if (q2 > max_denominator) {
            uint64_t k = q1 == 0u ? 0u : (max_denominator - q0) / q1;
            if (k != 0u && k <= (UINT64_MAX - p0) / p1) {
                candidate_p = k * p1 + p0;
                candidate_q = k * q1 + q0;
                if (candidate_q != 0u &&
                    fabs(magnitude - (double)candidate_p / (double)candidate_q) <
                    fabs(magnitude - (double)p1 / (double)q1)) {
                    p1 = candidate_p;
                    q1 = candidate_q;
                }
            }
            break;
        }
        p0 = p1; p1 = p2;
        q0 = q1; q1 = q2;
        numerator = p1;
        denominator = q1;
        reciprocal -= integral;
        if (reciprocal < 1.0e-12) break;
        reciprocal = 1.0 / reciprocal;
    }
    numerator = p1;
    denominator = q1;
    if (denominator == 0u ||
        fabs(magnitude - (double)numerator / (double)denominator) > tolerance) {
        return CALC_ERROR_DOMAIN;
    }
    if (denominator == 1u) {
        size_t length = 0u;
        if (negative && length + 1u >= capacity) return CALC_ERROR_CAPACITY;
        if (negative) text[length++] = '-';
        if (!append_unsigned(text, capacity, &length, numerator)) return CALC_ERROR_CAPACITY;
        return CALC_OK;
    }
    {
        size_t length = 0u;
        if (negative && length + 1u >= capacity) return CALC_ERROR_CAPACITY;
        if (negative) text[length++] = '-';
        if (!append_unsigned(text, capacity, &length, numerator)) return CALC_ERROR_CAPACITY;
        if (length + 2u > capacity) return CALC_ERROR_CAPACITY;
        text[length++] = '/';
        if (!append_unsigned(text, capacity, &length, denominator)) return CALC_ERROR_CAPACITY;
    }
    return CALC_OK;
}

calc_status_t calculator_engine_format_complex(calc_complex_t value, calc_angle_t angle,
                                               bool polar, char *text, size_t capacity)
{
    char first[40];
    char second[40];
    size_t first_length;
    size_t second_length;
    calc_status_t status;
    if (text == NULL || capacity == 0u || !finite_number(value.real) || !finite_number(value.imag)) return CALC_ERROR_ARGUMENT;
    if (polar) {
        double radius;
        double theta;
        calculator_engine_rect_to_polar(value, angle, &radius, &theta);
        status = calculator_engine_format_real(radius, first, sizeof(first));
        if (status != CALC_OK) return status;
        status = calculator_engine_format_real(theta, second, sizeof(second));
        if (status != CALC_OK) return status;
        first_length = strlen(first); second_length = strlen(second);
        if (first_length + second_length + 2u > capacity) return CALC_ERROR_CAPACITY;
        memcpy(text, first, first_length); text[first_length] = '<';
        memcpy(text + first_length + 1u, second, second_length + 1u);
        return CALC_OK;
    }
    if (fabs(value.imag) < CALC_ROOT_EPSILON) return calculator_engine_format_real(value.real, text, capacity);
    status = calculator_engine_format_real(value.real, first, sizeof(first));
    if (status != CALC_OK) return status;
    status = calculator_engine_format_real(value.imag, second, sizeof(second));
    if (status != CALC_OK) return status;
    first_length = strlen(first); second_length = strlen(second);
    if (first_length + second_length + (value.imag >= 0.0 ? 3u : 2u) > capacity) return CALC_ERROR_CAPACITY;
    memcpy(text, first, first_length);
    if (value.imag >= 0.0) text[first_length++] = '+';
    memcpy(text + first_length, second, second_length); first_length += second_length;
    text[first_length++] = 'i'; text[first_length] = '\0'; return CALC_OK;
}

static calc_status_t evaluate_complex_internal(calculator_engine_t *engine, const char *expression,
                                               bool has_x, double x, calc_complex_t *result,
                                               calc_error_info_t *error)
{
    expression_parser_t parser;
    if (error != NULL) {
        error->status = CALC_OK;
        error->position = 0u;
    }
    if (engine == NULL || expression == NULL || result == NULL || *expression == '\0') {
        if (error != NULL) error->status = CALC_ERROR_ARGUMENT;
        return CALC_ERROR_ARGUMENT;
    }
    parser.engine = engine; parser.cursor = expression; parser.error_cursor = NULL;
    parser.has_x = has_x; parser.x = x;
    parser.variable_names = NULL; parser.variable_values = NULL;
    parser.variable_count = 0u; parser.status = CALC_OK;
    *result = parser_expression(&parser);
    parser_skip_spaces(&parser);
    if (parser.status == CALC_OK && *parser.cursor != '\0') parser.status = CALC_ERROR_SYNTAX;
    if (parser.status == CALC_OK && (!finite_number(result->real) || !finite_number(result->imag))) parser.status = CALC_ERROR_OVERFLOW;
    if (error != NULL) {
        error->status = parser.status;
        error->position = (size_t)((parser.error_cursor != NULL ?
                                    parser.error_cursor : parser.cursor) - expression);
    }
    return parser.status;
}

calc_status_t calculator_engine_eval_real_detailed(
    calculator_engine_t *engine, const char *expression, bool has_x, double x,
    double *result, calc_error_info_t *error)
{
    calc_complex_t value;
    calc_status_t status;
    if (result == NULL) {
        if (error != NULL) {
            error->status = CALC_ERROR_ARGUMENT;
            error->position = 0u;
        }
        return CALC_ERROR_ARGUMENT;
    }
    status = evaluate_complex_internal(engine, expression, has_x, x, &value, error);
    if (status == CALC_OK && fabs(value.imag) > CALC_ROOT_EPSILON) {
        status = CALC_ERROR_DOMAIN;
        if (error != NULL) {
            error->status = status;
            error->position = strlen(expression);
        }
    }
    if (status == CALC_OK) { *result = value.real; engine->ans = value.real; engine->complex_ans = value; }
    return status;
}

calc_status_t calculator_engine_eval_real(calculator_engine_t *engine, const char *expression,
                                          bool has_x, double x, double *result)
{
    return calculator_engine_eval_real_detailed(engine, expression, has_x, x,
                                                result, NULL);
}

calc_status_t calculator_engine_eval_complex_detailed(
    calculator_engine_t *engine, const char *expression, calc_complex_t *result,
    calc_error_info_t *error)
{
    calc_status_t status = evaluate_complex_internal(engine, expression, false, 0.0,
                                                     result, error);
    if (status == CALC_OK) { engine->complex_ans = *result; engine->ans = result->real; }
    return status;
}

calc_status_t calculator_engine_eval_complex(calculator_engine_t *engine, const char *expression,
                                             calc_complex_t *result)
{
    return calculator_engine_eval_complex_detailed(engine, expression, result, NULL);
}

static calc_status_t evaluate_equation(calculator_engine_t *engine, const char *expression,
                                       double x, double *value)
{
    const char *equals = strchr(expression, '=');
    if (equals != NULL) {
        char left[192]; char right[192]; size_t left_length = (size_t)(equals - expression);
        double a; double b; calc_status_t status;
        if (strchr(equals + 1, '=') != NULL || left_length == 0u ||
            equals[1] == '\0') return CALC_ERROR_SYNTAX;
        if (left_length >= sizeof(left) || strlen(equals + 1) >= sizeof(right)) return CALC_ERROR_CAPACITY;
        memcpy(left, expression, left_length); left[left_length] = '\0'; strcpy(right, equals + 1);
        status = calculator_engine_eval_real(engine, left, true, x, &a);
        if (status != CALC_OK) return status;
        status = calculator_engine_eval_real(engine, right, true, x, &b);
        if (status != CALC_OK) return status;
        *value = a - b;
        return CALC_OK;
    }
    return calculator_engine_eval_real(engine, expression, true, x, value);
}

static calc_status_t evaluate_with_variables(calculator_engine_t *engine,
                                             const char *expression,
                                             const char *names,
                                             const double *values,
                                             uint8_t count,
                                             double *result)
{
    expression_parser_t parser;
    calc_complex_t parsed;
    if (engine == NULL || expression == NULL || result == NULL) return CALC_ERROR_ARGUMENT;
    parser.engine = engine; parser.cursor = expression; parser.error_cursor = NULL;
    parser.has_x = false; parser.x = 0.0;
    parser.variable_names = names; parser.variable_values = values;
    parser.variable_count = count; parser.status = CALC_OK;
    parsed = parser_expression(&parser);
    parser_skip_spaces(&parser);
    if (parser.status == CALC_OK && *parser.cursor != '\0') parser.status = CALC_ERROR_SYNTAX;
    if (parser.status == CALC_OK && fabs(parsed.imag) > CALC_ROOT_EPSILON) parser.status = CALC_ERROR_DOMAIN;
    if (parser.status == CALC_OK) *result = parsed.real;
    return parser.status;
}

static calc_status_t evaluate_equation_with_variables(calculator_engine_t *engine,
                                                      const char *equation,
                                                      const char *names,
                                                      const double *values,
                                                      uint8_t count,
                                                      double *result)
{
    const char *equals = strchr(equation, '=');
    char left[192];
    char right[192];
    size_t left_length;
    double left_value;
    double right_value;
    calc_status_t status;
    if (equals == NULL || strchr(equals + 1, '=') != NULL) return CALC_ERROR_SYNTAX;
    left_length = (size_t)(equals - equation);
    if (left_length == 0u || equals[1] == '\0' || left_length >= sizeof(left) ||
        strlen(equals + 1) >= sizeof(right)) return CALC_ERROR_SYNTAX;
    memcpy(left, equation, left_length); left[left_length] = '\0';
    strcpy(right, equals + 1);
    status = evaluate_with_variables(engine, left, names, values, count, &left_value);
    if (status != CALC_OK) return status;
    status = evaluate_with_variables(engine, right, names, values, count, &right_value);
    if (status == CALC_OK) *result = left_value - right_value;
    return status;
}

static double evaluate_power_polynomial(const double coefficients[5], double x)
{
    double value = coefficients[4];
    int index;
    for (index = 3; index >= 0; --index) value = value * x + coefficients[index];
    return value;
}

static calc_status_t extract_polynomial(calculator_engine_t *engine,
                                        const char *equation,
                                        double coefficients[5],
                                        uint8_t *degree,
                                        bool *is_polynomial)
{
    static const double nodes[5] = {-2.0, -1.0, 0.0, 1.0, 2.0};
    static const double checks[5] = {-3.25, -0.5, 0.375, 2.75, 4.5};
    double augmented[5][6] = {{0}};
    double scale = 0.0;
    uint8_t row;
    uint8_t column;
    *is_polynomial = false;
    for (row = 0u; row < 5u; ++row) {
        double power = 1.0;
        calc_status_t status = evaluate_equation(engine, equation, nodes[row],
                                                 &augmented[row][5]);
        if (status != CALC_OK) return CALC_OK;
        scale = fmax(scale, fabs(augmented[row][5]));
        for (column = 0u; column < 5u; ++column) {
            augmented[row][column] = power;
            power *= nodes[row];
        }
    }
    for (column = 0u; column < 5u; ++column) {
        uint8_t pivot = column;
        double best = fabs(augmented[column][column]);
        for (row = (uint8_t)(column + 1u); row < 5u; ++row) {
            if (fabs(augmented[row][column]) > best) {
                best = fabs(augmented[row][column]);
                pivot = row;
            }
        }
        if (best < CALC_EPSILON) return CALC_ERROR_SINGULAR;
        if (pivot != column) {
            uint8_t index;
            for (index = column; index < 6u; ++index) {
                double temporary = augmented[column][index];
                augmented[column][index] = augmented[pivot][index];
                augmented[pivot][index] = temporary;
            }
        }
        for (row = (uint8_t)(column + 1u); row < 5u; ++row) {
            double factor = augmented[row][column] / augmented[column][column];
            uint8_t index;
            for (index = column; index < 6u; ++index) {
                augmented[row][index] -= factor * augmented[column][index];
            }
        }
    }
    for (row = 5u; row-- > 0u;) {
        double value = augmented[row][5];
        for (column = (uint8_t)(row + 1u); column < 5u; ++column) {
            value -= augmented[row][column] * coefficients[column];
        }
        coefficients[row] = value / augmented[row][row];
    }
    for (row = 0u; row < 5u; ++row) {
        double actual;
        double expected = evaluate_power_polynomial(coefficients, checks[row]);
        calc_status_t status = evaluate_equation(engine, equation, checks[row], &actual);
        if (status != CALC_OK || fabs(actual - expected) >
            2.0e-8 * (1.0 + scale + fabs(actual))) return CALC_OK;
    }
    scale = 0.0;
    for (row = 0u; row < 5u; ++row) scale = fmax(scale, fabs(coefficients[row]));
    *degree = 4u;
    while (*degree > 0u && fabs(coefficients[*degree]) <=
           2.0e-9 * (1.0 + scale)) {
        coefficients[*degree] = 0.0;
        --*degree;
    }
    *is_polynomial = true;
    return CALC_OK;
}

calc_status_t calculator_engine_solve_equation(calculator_engine_t *engine,
                                               const char *equation,
                                               double initial,
                                               calc_equation_solution_t *solution)
{
    double ascending[5] = {0};
    double descending[5] = {0};
    uint8_t degree = 0u;
    uint8_t index;
    bool polynomial;
    calc_status_t status;
    if (engine == NULL || equation == NULL || solution == NULL ||
        equation[0] == '\0') return CALC_ERROR_ARGUMENT;
    memset(solution, 0, sizeof(*solution));
    status = extract_polynomial(engine, equation, ascending, &degree, &polynomial);
    if (status != CALC_OK) return status;
    if (polynomial) {
        solution->polynomial = true;
        solution->degree = degree;
        if (degree == 0u) {
            if (fabs(ascending[0]) <= CALC_ROOT_EPSILON) {
                solution->type = CALC_EQUATION_ALL_REAL;
                return CALC_OK;
            }
            solution->type = CALC_EQUATION_NO_SOLUTION;
            return CALC_OK;
        }
        for (index = 0u; index <= degree; ++index) {
            descending[index] = ascending[degree - index];
        }
        status = calculator_polynomial_roots(degree, descending, solution->roots);
        if (status != CALC_OK) return status;
        solution->type = CALC_EQUATION_ROOTS;
        solution->root_count = degree;
        engine->complex_ans = solution->roots[0];
        engine->ans = solution->roots[0].real;
        return CALC_OK;
    }
    status = calculator_engine_solve(engine, equation, initial,
                                     &solution->roots[0].real);
    if (status != CALC_OK) return status;
    solution->type = CALC_EQUATION_ROOTS;
    solution->root_count = 1u;
    solution->roots[0].imag = 0.0;
    return CALC_OK;
}

static calc_status_t append_equation_text(char *text, size_t capacity,
                                          size_t *length, const char *addition)
{
    size_t addition_length = strlen(addition);
    if (*length + addition_length + 1u > capacity) return CALC_ERROR_CAPACITY;
    memcpy(text + *length, addition, addition_length);
    *length += addition_length;
    text[*length] = '\0';
    return CALC_OK;
}

static calc_status_t format_equation_root(calc_complex_t root, calc_angle_t angle,
                                          char *text, size_t capacity)
{
    char real[48];
    char imaginary[48];
    if (fabs(root.imag) < CALC_ROOT_EPSILON) {
        char reversed[24];
        size_t length = 0u;
        size_t digits = 0u;
        double magnitude = fabs(root.real);
        uint64_t integer;
        uint32_t fraction;
        if (magnitude >= 10000000000.0) {
            return calculator_engine_format_real(root.real, text, capacity);
        }
        integer = (uint64_t)floor(magnitude);
        fraction = (uint32_t)floor((magnitude - (double)integer) * 100000000.0 + 0.5);
        if (fraction == 100000000u) {
            fraction = 0u;
            ++integer;
        }
        if (root.real < 0.0) {
            if (length + 1u >= capacity) return CALC_ERROR_CAPACITY;
            text[length++] = '-';
        }
        do {
            reversed[digits++] = (char)('0' + integer % 10u);
            integer /= 10u;
        } while (integer != 0u);
        if (length + digits + 10u > capacity) return CALC_ERROR_CAPACITY;
        while (digits != 0u) text[length++] = reversed[--digits];
        text[length++] = '.';
        {
            uint32_t divisor = 10000000u;
            while (divisor != 0u) {
                text[length++] = (char)('0' + (fraction / divisor) % 10u);
                divisor /= 10u;
            }
        }
        text[length] = '\0';
        return CALC_OK;
    }
    if (calculator_engine_format_real(root.real, real, sizeof(real)) != CALC_OK ||
        calculator_engine_format_real(root.imag, imaginary, sizeof(imaginary)) != CALC_OK) {
        return CALC_ERROR_ARGUMENT;
    }
    (void)angle;
    {
        size_t real_length = strlen(real);
        size_t imaginary_length = strlen(imaginary);
        size_t sign_length = root.imag >= 0.0 ? 1u : 0u;
        if (real_length + sign_length + imaginary_length + 2u > capacity) {
            return CALC_ERROR_CAPACITY;
        }
        memcpy(text, real, real_length);
        if (sign_length != 0u) text[real_length++] = '+';
        memcpy(text + real_length, imaginary, imaginary_length);
        real_length += imaginary_length;
        text[real_length++] = 'i';
        text[real_length] = '\0';
    }
    return CALC_OK;
}

calc_status_t calculator_engine_format_equation_solution(
    const calc_equation_solution_t *solution, calc_angle_t angle,
    char *text, size_t capacity)
{
    uint8_t index;
    size_t length = 0u;
    if (solution == NULL || text == NULL || capacity == 0u) return CALC_ERROR_ARGUMENT;
    text[0] = '\0';
    if (solution->type == CALC_EQUATION_ALL_REAL) {
        return append_equation_text(text, capacity, &length, "所有实数");
    }
    if (solution->type == CALC_EQUATION_NO_SOLUTION) {
        return append_equation_text(text, capacity, &length, "无解");
    }
    for (index = 0u; index < solution->root_count; ++index) {
        char number[48];
        char label[5] = {'x', (char)('1' + index), '=', '\0', '\0'};
        calc_status_t status;
        if (index != 0u) {
            status = append_equation_text(text, capacity, &length, "\n");
            if (status != CALC_OK) return status;
        }
        status = append_equation_text(text, capacity, &length, label);
        if (status != CALC_OK) return status;
        status = format_equation_root(solution->roots[index], angle,
                                      number, sizeof(number));
        if (status != CALC_OK) return status;
        status = append_equation_text(text, capacity, &length, number);
        if (status != CALC_OK) return status;
    }
    return CALC_OK;
}

calc_status_t calculator_engine_solve(calculator_engine_t *engine, const char *expression,
                                      double initial, double *root)
{
    double x = initial;
    double previous = initial + (fabs(initial) + 1.0) * 0.01;
    unsigned iteration;
    if (root == NULL) return CALC_ERROR_ARGUMENT;
    for (iteration = 0u; iteration < CALC_MAX_ITERATIONS; ++iteration) {
        double fx; double fp; double fm; double h; double derivative; double next;
        calc_status_t status = evaluate_equation(engine, expression, x, &fx);
        if (status != CALC_OK) return status;
        if (fabs(fx) < CALC_ROOT_EPSILON) { *root = x; engine->ans = x; return CALC_OK; }
        h = sqrt(DBL_EPSILON) * (fabs(x) + 1.0);
        status = evaluate_equation(engine, expression, x + h, &fp); if (status != CALC_OK) return status;
        status = evaluate_equation(engine, expression, x - h, &fm); if (status != CALC_OK) return status;
        derivative = (fp - fm) / (2.0 * h);
        if (fabs(derivative) > 1.0e-14) next = x - fx / derivative;
        else {
            double previous_value;
            status = evaluate_equation(engine, expression, previous, &previous_value); if (status != CALC_OK) return status;
            if (fabs(fx - previous_value) < 1.0e-15) return CALC_ERROR_NOT_CONVERGED;
            next = x - fx * (x - previous) / (fx - previous_value);
        }
        if (!finite_number(next)) return CALC_ERROR_NOT_CONVERGED;
        if (fabs(next - x) <= CALC_ROOT_EPSILON * (1.0 + fabs(next))) { *root = next; engine->ans = next; return CALC_OK; }
        previous = x; x = next;
    }
    return CALC_ERROR_NOT_CONVERGED;
}

calc_status_t calculator_engine_integrate(calculator_engine_t *engine, const char *expression,
                                          double lower, double upper, double *result)
{
    unsigned n = 64u; double previous = 0.0; unsigned pass;
    if (result == NULL) return CALC_ERROR_ARGUMENT;
    for (pass = 0u; pass < 12u; ++pass) {
        double h = (upper - lower) / (double)n; double sum = 0.0; unsigned i;
        for (i = 0u; i <= n; ++i) {
            double y; calc_status_t status = calculator_engine_eval_real(engine, expression, true, lower + h * (double)i, &y);
            if (status != CALC_OK) return status;
            sum += (i == 0u || i == n) ? y : ((i & 1u) != 0u ? 4.0 * y : 2.0 * y);
        }
        sum *= h / 3.0;
        if (pass != 0u && fabs(sum - previous) <= 1.0e-11 * (1.0 + fabs(sum))) { *result = sum; engine->ans = sum; return CALC_OK; }
        previous = sum; n *= 2u;
    }
    *result = previous; engine->ans = previous; return CALC_OK;
}

calc_status_t calculator_engine_derivative(calculator_engine_t *engine, const char *expression,
                                           double x, double *result)
{
    double h = cbrt(DBL_EPSILON) * (fabs(x) + 1.0); double p2, p1, m1, m2; calc_status_t status;
    if (result == NULL) return CALC_ERROR_ARGUMENT;
    status = calculator_engine_eval_real(engine, expression, true, x + 2.0 * h, &p2); if (status != CALC_OK) return status;
    status = calculator_engine_eval_real(engine, expression, true, x + h, &p1); if (status != CALC_OK) return status;
    status = calculator_engine_eval_real(engine, expression, true, x - h, &m1); if (status != CALC_OK) return status;
    status = calculator_engine_eval_real(engine, expression, true, x - 2.0 * h, &m2); if (status != CALC_OK) return status;
    *result = (-p2 + 8.0 * p1 - 8.0 * m1 + m2) / (12.0 * h); engine->ans = *result; return CALC_OK;
}

double calculator_engine_random(calculator_engine_t *engine)
{
    uint32_t x;
    if (engine == NULL) return 0.0;
    x = engine->random_state; x ^= x << 13; x ^= x >> 17; x ^= x << 5; engine->random_state = x;
    return (double)(x >> 8) / 16777216.0;
}
calc_status_t calculator_engine_random_integer(calculator_engine_t *engine, int32_t lower,
                                               int32_t upper, int32_t *result)
{
    uint64_t range;
    if (engine == NULL || result == NULL || lower > upper) return CALC_ERROR_ARGUMENT;
    range = (uint64_t)((int64_t)upper - (int64_t)lower) + 1u;
    *result = (int32_t)((int64_t)lower + (int64_t)(calculator_engine_random(engine) * (double)range));
    if (*result > upper) *result = upper;
    return CALC_OK;
}
calc_status_t calculator_engine_permutation(uint32_t n, uint32_t r, double *result)
{
    uint32_t i; double value = 1.0;
    if (result == NULL || r > n) return CALC_ERROR_ARGUMENT;
    for (i = 0u; i < r; ++i) value *= (double)(n - i);
    if (!finite_number(value)) return CALC_ERROR_OVERFLOW;
    *result = value; return CALC_OK;
}
calc_status_t calculator_engine_combination(uint32_t n, uint32_t r, double *result)
{
    uint32_t i; double value = 1.0;
    if (result == NULL || r > n) return CALC_ERROR_ARGUMENT;
    if (r > n - r) r = n - r;
    for (i = 1u; i <= r; ++i) value = value * (double)(n - r + i) / (double)i;
    if (!finite_number(value)) return CALC_ERROR_OVERFLOW;
    *result = value; return CALC_OK;
}
void calculator_engine_rect_to_polar(calc_complex_t value, calc_angle_t angle, double *radius, double *theta)
{ if (radius != NULL) *radius = complex_abs_value(value); if (theta != NULL) *theta = radians_to_angle(atan2(value.imag, value.real), angle); }
calc_complex_t calculator_engine_polar_to_rect(double radius, double theta, calc_angle_t angle)
{ double radians = angle_to_radians(theta, angle); return complex_make(radius * cos(radians), radius * sin(radians)); }

void calculator_statistics_clear(calc_statistics_t *statistics, bool paired)
{ if (statistics != NULL) { memset(statistics, 0, sizeof(*statistics)); statistics->paired = paired; } }
calc_status_t calculator_statistics_add(calc_statistics_t *statistics, double x, double y)
{
    if (statistics == NULL || statistics->count >= CALC_ENGINE_STAT_CAPACITY || !finite_number(x) || !finite_number(y)) return CALC_ERROR_CAPACITY;
    statistics->x[statistics->count] = x; statistics->y[statistics->count] = y; ++statistics->count; return CALC_OK;
}
calc_status_t calculator_statistics_set(calc_statistics_t *statistics, size_t index, double x, double y)
{ if (statistics == NULL || index >= statistics->count) return CALC_ERROR_ARGUMENT; statistics->x[index] = x; statistics->y[index] = y; return CALC_OK; }
calc_status_t calculator_statistics_remove(calc_statistics_t *statistics, size_t index)
{
    if (statistics == NULL || index >= statistics->count) return CALC_ERROR_ARGUMENT;
    if (index + 1u < statistics->count) {
        memmove(&statistics->x[index], &statistics->x[index + 1u], (statistics->count - index - 1u) * sizeof(double));
        memmove(&statistics->y[index], &statistics->y[index + 1u], (statistics->count - index - 1u) * sizeof(double));
    }
    --statistics->count; return CALC_OK;
}
calc_status_t calculator_statistics_summarize(const calc_statistics_t *statistics, calc_statistics_summary_t *summary)
{
    size_t i; double vx = 0.0; double vy = 0.0;
    if (statistics == NULL || summary == NULL || statistics->count == 0u) return CALC_ERROR_ARGUMENT;
    memset(summary, 0, sizeof(*summary)); summary->n = statistics->count;
    for (i = 0u; i < statistics->count; ++i) {
        summary->sum_x += statistics->x[i]; summary->sum_x2 += statistics->x[i] * statistics->x[i];
        if (statistics->paired) { summary->sum_y += statistics->y[i]; summary->sum_y2 += statistics->y[i] * statistics->y[i]; summary->sum_xy += statistics->x[i] * statistics->y[i]; }
    }
    summary->mean_x = summary->sum_x / (double)summary->n; summary->mean_y = summary->sum_y / (double)summary->n;
    for (i = 0u; i < statistics->count; ++i) { double dx = statistics->x[i] - summary->mean_x; vx += dx * dx; if (statistics->paired) { double dy = statistics->y[i] - summary->mean_y; vy += dy * dy; } }
    summary->population_variance_x = vx / (double)summary->n; summary->population_stddev_x = sqrt(summary->population_variance_x);
    summary->population_variance_y = vy / (double)summary->n; summary->population_stddev_y = sqrt(summary->population_variance_y);
    if (summary->n > 1u) { summary->sample_variance_x = vx / (double)(summary->n - 1u); summary->sample_stddev_x = sqrt(summary->sample_variance_x); summary->sample_variance_y = vy / (double)(summary->n - 1u); summary->sample_stddev_y = sqrt(summary->sample_variance_y); }
    return CALC_OK;
}

static calc_status_t linear_fit(const double *x, const double *y, size_t n, double *a, double *b, double *correlation)
{
    size_t i; double sx = 0.0, sy = 0.0, sxx = 0.0, syy = 0.0, sxy = 0.0, denominator;
    if (n < 2u) return CALC_ERROR_ARGUMENT;
    for (i = 0u; i < n; ++i) { sx += x[i]; sy += y[i]; sxx += x[i] * x[i]; syy += y[i] * y[i]; sxy += x[i] * y[i]; }
    denominator = (double)n * sxx - sx * sx; if (fabs(denominator) < CALC_EPSILON) return CALC_ERROR_SINGULAR;
    *b = ((double)n * sxy - sx * sy) / denominator; *a = (sy - *b * sx) / (double)n;
    denominator = sqrt(((double)n * sxx - sx * sx) * ((double)n * syy - sy * sy));
    *correlation = denominator > CALC_EPSILON ? ((double)n * sxy - sx * sy) / denominator : 0.0; return CALC_OK;
}
calc_status_t calculator_statistics_regression(const calc_statistics_t *statistics, calc_regression_type_t type, calc_regression_t *result)
{
    double tx[CALC_ENGINE_STAT_CAPACITY], ty[CALC_ENGINE_STAT_CAPACITY]; size_t i; calc_status_t status;
    if (statistics == NULL || result == NULL || !statistics->paired || statistics->count < 2u) return CALC_ERROR_ARGUMENT;
    memset(result, 0, sizeof(*result));
    if (type == CALC_REGRESSION_QUADRATIC) {
        double coefficients[4][4] = {{0}}; double constants[4] = {0}; double solution[4] = {0};
        for (i = 0u; i < statistics->count; ++i) { double x = statistics->x[i], y = statistics->y[i], x2 = x*x; coefficients[0][0] += 1.0; coefficients[0][1] += x; coefficients[0][2] += x2; coefficients[1][0] += x; coefficients[1][1] += x2; coefficients[1][2] += x2*x; coefficients[2][0] += x2; coefficients[2][1] += x2*x; coefficients[2][2] += x2*x2; constants[0] += y; constants[1] += x*y; constants[2] += x2*y; }
        status = calculator_solve_linear(3u, (const double (*)[4])coefficients,
                                         constants, solution);
        if (status != CALC_OK) return status;
        result->a = solution[0]; result->b = solution[1]; result->c = solution[2]; return CALC_OK;
    }
    for (i = 0u; i < statistics->count; ++i) {
        double x = statistics->x[i], y = statistics->y[i]; tx[i] = x; ty[i] = y;
        if (type == CALC_REGRESSION_LOGARITHMIC) { if (x <= 0.0) return CALC_ERROR_DOMAIN; tx[i] = log(x); }
        else if (type == CALC_REGRESSION_EXPONENTIAL) { if (y <= 0.0) return CALC_ERROR_DOMAIN; ty[i] = log(y); }
        else if (type == CALC_REGRESSION_POWER) { if (x <= 0.0 || y <= 0.0) return CALC_ERROR_DOMAIN; tx[i] = log(x); ty[i] = log(y); }
        else if (type == CALC_REGRESSION_INVERSE) { if (x == 0.0) return CALC_ERROR_DOMAIN; tx[i] = 1.0 / x; }
    }
    status = linear_fit(tx, ty, statistics->count, &result->a, &result->b, &result->correlation);
    if (status == CALC_OK && (type == CALC_REGRESSION_EXPONENTIAL || type == CALC_REGRESSION_POWER)) result->a = exp(result->a);
    return status;
}
calc_status_t calculator_statistics_predict_y(const calc_regression_t *r, calc_regression_type_t type, double x, double *y)
{
    if (r == NULL || y == NULL) return CALC_ERROR_ARGUMENT;
    if (type == CALC_REGRESSION_LINEAR) *y = r->a + r->b*x;
    else if (type == CALC_REGRESSION_LOGARITHMIC) { if (x <= 0.0) return CALC_ERROR_DOMAIN; *y = r->a + r->b*log(x); }
    else if (type == CALC_REGRESSION_EXPONENTIAL) *y = r->a*exp(r->b*x);
    else if (type == CALC_REGRESSION_POWER) { if (x <= 0.0) return CALC_ERROR_DOMAIN; *y = r->a*pow(x,r->b); }
    else if (type == CALC_REGRESSION_INVERSE) { if (x == 0.0) return CALC_ERROR_DOMAIN; *y = r->a+r->b/x; }
    else *y = r->a+r->b*x+r->c*x*x;
    return finite_number(*y) ? CALC_OK : CALC_ERROR_OVERFLOW;
}

calc_status_t calculator_base_parse(const char *text, unsigned base, int32_t *value)
{
    const char *cursor;
    uint32_t parsed = 0u;
    bool negative = false;
    bool any = false;
    if (text == NULL || value == NULL || (base != 2u && base != 8u && base != 10u && base != 16u)) return CALC_ERROR_ARGUMENT;
    cursor = text; while (isspace((unsigned char)*cursor)) ++cursor;
    if (*cursor == '+' || *cursor == '-') {
        if (base != 10u) return CALC_ERROR_SYNTAX;
        negative = *cursor == '-'; ++cursor;
    }
    while (*cursor != '\0' && !isspace((unsigned char)*cursor)) {
        unsigned digit;
        if (*cursor >= '0' && *cursor <= '9') digit = (unsigned)(*cursor - '0');
        else if (*cursor >= 'A' && *cursor <= 'F') digit = (unsigned)(*cursor - 'A') + 10u;
        else if (*cursor >= 'a' && *cursor <= 'f') digit = (unsigned)(*cursor - 'a') + 10u;
        else return CALC_ERROR_SYNTAX;
        if (digit >= base || parsed > (UINT32_MAX - digit) / base) return CALC_ERROR_OVERFLOW;
        parsed = parsed * base + digit; any = true; ++cursor;
    }
    while (isspace((unsigned char)*cursor)) ++cursor;
    if (!any || *cursor != '\0') return CALC_ERROR_SYNTAX;
    if (base == 2u && parsed > 0x3ffu) return CALC_ERROR_OVERFLOW;
    if (base == 8u && parsed > 0x3fffffffu) return CALC_ERROR_OVERFLOW;
    if (negative) { if (parsed > 0x80000000u) return CALC_ERROR_OVERFLOW; *value = parsed == 0x80000000u ? INT32_MIN : -(int32_t)parsed; }
    else if (base == 10u) { if (parsed > INT32_MAX) return CALC_ERROR_OVERFLOW; *value = (int32_t)parsed; }
    else if (base == 2u && (parsed & 0x200u) != 0u) *value = (int32_t)(parsed | 0xfffffc00u);
    else if (base == 8u && (parsed & 0x20000000u) != 0u) *value = (int32_t)(parsed | 0xc0000000u);
    else *value = (int32_t)parsed;
    return CALC_OK;
}
calc_status_t calculator_base_format(int32_t value, unsigned base, char *text, size_t capacity)
{
    static const char digits[] = "0123456789ABCDEF"; char reverse[34]; size_t length = 0u, i; uint32_t bits = (uint32_t)value;
    if (text == NULL || capacity == 0u || (base != 2u && base != 8u && base != 10u && base != 16u)) return CALC_ERROR_ARGUMENT;
    if (base == 10u) {
        char decimal[12]; size_t decimal_length = 0u; uint32_t magnitude;
        bool negative = value < 0;
        magnitude = negative ? (uint32_t)(-(int64_t)value) : (uint32_t)value;
        do { decimal[decimal_length++] = (char)('0' + magnitude % 10u); magnitude /= 10u; } while (magnitude != 0u);
        if (decimal_length + (negative ? 2u : 1u) > capacity) return CALC_ERROR_CAPACITY;
        length = 0u; if (negative) text[length++] = '-';
        while (decimal_length != 0u) text[length++] = decimal[--decimal_length];
        text[length] = '\0'; return CALC_OK;
    }
    if (base == 2u) bits &= 0x3ffu;
    else if (base == 8u) bits &= 0x3fffffffu;
    do { reverse[length++] = digits[bits % base]; bits /= base; } while (bits != 0u);
    if (length + 1u > capacity) return CALC_ERROR_CAPACITY;
    for (i = 0u; i < length; ++i) {
        text[i] = reverse[length - i - 1u];
    }
    text[length] = '\0';
    return CALC_OK;
}
calc_status_t calculator_base_calculate(int32_t left, calc_base_operation_t op, int32_t right, int32_t *result)
{
    int64_t wide;
    if (result == NULL) return CALC_ERROR_ARGUMENT;
    if (op == CALC_BASE_ADD) wide = (int64_t)left + right;
    else if (op == CALC_BASE_SUBTRACT) wide = (int64_t)left - right;
    else if (op == CALC_BASE_MULTIPLY) wide = (int64_t)left * right;
    else if (op == CALC_BASE_DIVIDE) { if (right == 0) return CALC_ERROR_DIVIDE_BY_ZERO; if (left == INT32_MIN && right == -1) return CALC_ERROR_OVERFLOW; wide = left / right; }
    else if (op == CALC_BASE_AND) wide = left & right;
    else if (op == CALC_BASE_OR) wide = left | right;
    else if (op == CALC_BASE_XOR) wide = left ^ right;
    else if (op == CALC_BASE_XNOR) wide = ~(left ^ right);
    else return CALC_ERROR_ARGUMENT;
    if (wide < INT32_MIN || wide > INT32_MAX) return CALC_ERROR_OVERFLOW;
    *result = (int32_t)wide;
    return CALC_OK;
}
int32_t calculator_base_not(int32_t value) { return ~value; }
int32_t calculator_base_neg(int32_t value) { return (int32_t)(~(uint32_t)value + 1u); }

typedef struct { const char *cursor; unsigned base; calc_status_t status; } base_parser_t;

static void base_skip_spaces(base_parser_t *parser)
{ while (isspace((unsigned char)*parser->cursor)) ++parser->cursor; }

static bool base_match_word(base_parser_t *parser, const char *word)
{
    const char *cursor = parser->cursor;
    while (*word != '\0' && tolower((unsigned char)*cursor) ==
           tolower((unsigned char)*word)) { ++cursor; ++word; }
    if (*word != '\0' || isalpha((unsigned char)*cursor)) return false;
    parser->cursor = cursor; return true;
}

static int32_t base_parse_or(base_parser_t *parser);

static int32_t base_parse_primary(base_parser_t *parser)
{
    const char *start; char token[36]; size_t length; int32_t value = 0;
    base_skip_spaces(parser);
    if (*parser->cursor == '(') {
        ++parser->cursor; value = base_parse_or(parser); base_skip_spaces(parser);
        if (*parser->cursor != ')') parser->status = CALC_ERROR_SYNTAX;
        else ++parser->cursor;
        return value;
    }
    if (base_match_word(parser, "Not")) return calculator_base_not(base_parse_primary(parser));
    if (base_match_word(parser, "Neg")) return calculator_base_neg(base_parse_primary(parser));
    start = parser->cursor;
    if (parser->base == 10u && (*parser->cursor == '+' || *parser->cursor == '-')) ++parser->cursor;
    while (isalnum((unsigned char)*parser->cursor)) ++parser->cursor;
    length = (size_t)(parser->cursor - start);
    if (length == 0u || length >= sizeof(token)) { parser->status = CALC_ERROR_SYNTAX; return 0; }
    memcpy(token, start, length); token[length] = '\0';
    parser->status = calculator_base_parse(token, parser->base, &value);
    return value;
}

static int32_t base_parse_product(base_parser_t *parser)
{
    int32_t value = base_parse_primary(parser);
    while (parser->status == CALC_OK) {
        int32_t right; calc_base_operation_t operation; base_skip_spaces(parser);
        if (*parser->cursor == '*') operation = CALC_BASE_MULTIPLY;
        else if (*parser->cursor == '/') operation = CALC_BASE_DIVIDE;
        else break;
        ++parser->cursor; right = base_parse_primary(parser);
        if (parser->status == CALC_OK) parser->status = calculator_base_calculate(value, operation, right, &value);
    }
    return value;
}

static int32_t base_parse_sum(base_parser_t *parser)
{
    int32_t value = base_parse_product(parser);
    while (parser->status == CALC_OK) {
        int32_t right; calc_base_operation_t operation; base_skip_spaces(parser);
        if (*parser->cursor == '+') operation = CALC_BASE_ADD;
        else if (*parser->cursor == '-') operation = CALC_BASE_SUBTRACT;
        else break;
        ++parser->cursor; right = base_parse_product(parser);
        if (parser->status == CALC_OK) parser->status = calculator_base_calculate(value, operation, right, &value);
    }
    return value;
}

static int32_t base_parse_and(base_parser_t *parser)
{
    int32_t value = base_parse_sum(parser);
    while (parser->status == CALC_OK) {
        int32_t right; base_skip_spaces(parser); if (!base_match_word(parser, "and")) break;
        right = base_parse_sum(parser);
        if (parser->status == CALC_OK) parser->status = calculator_base_calculate(value, CALC_BASE_AND, right, &value);
    }
    return value;
}

static int32_t base_parse_xor(base_parser_t *parser)
{
    int32_t value = base_parse_and(parser);
    while (parser->status == CALC_OK) {
        int32_t right; calc_base_operation_t operation; base_skip_spaces(parser);
        if (base_match_word(parser, "xnor")) operation = CALC_BASE_XNOR;
        else if (base_match_word(parser, "xor")) operation = CALC_BASE_XOR;
        else break;
        right = base_parse_and(parser);
        if (parser->status == CALC_OK) parser->status = calculator_base_calculate(value, operation, right, &value);
    }
    return value;
}

static int32_t base_parse_or(base_parser_t *parser)
{
    int32_t value = base_parse_xor(parser);
    while (parser->status == CALC_OK) {
        int32_t right; base_skip_spaces(parser); if (!base_match_word(parser, "or")) break;
        right = base_parse_xor(parser);
        if (parser->status == CALC_OK) parser->status = calculator_base_calculate(value, CALC_BASE_OR, right, &value);
    }
    return value;
}

calc_status_t calculator_base_evaluate(const char *expression, unsigned base, int32_t *value)
{
    base_parser_t parser;
    if (expression == NULL || value == NULL || (base != 2u && base != 8u && base != 10u && base != 16u)) return CALC_ERROR_ARGUMENT;
    parser.cursor = expression; parser.base = base; parser.status = CALC_OK;
    *value = base_parse_or(&parser); base_skip_spaces(&parser);
    if (parser.status == CALC_OK && *parser.cursor != '\0') parser.status = CALC_ERROR_SYNTAX;
    return parser.status;
}

calc_status_t calculator_solve_linear(uint8_t dimension, const double coefficients[4][4], const double constants[4], double solution[4])
{
    double a[4][5] = {{0}}; uint8_t row, column, pivot;
    if (coefficients == NULL || constants == NULL || solution == NULL || dimension < 2u || dimension > 4u) return CALC_ERROR_ARGUMENT;
    for (row=0u;row<dimension;++row){for(column=0u;column<dimension;++column)a[row][column]=coefficients[row][column];a[row][dimension]=constants[row];}
    for(column=0u;column<dimension;++column){double best=fabs(a[column][column]);pivot=column;for(row=(uint8_t)(column+1u);row<dimension;++row)if(fabs(a[row][column])>best){best=fabs(a[row][column]);pivot=row;}if(best<CALC_EPSILON)return CALC_ERROR_SINGULAR;if(pivot!=column)for(row=column;row<=dimension;++row){double t=a[column][row];a[column][row]=a[pivot][row];a[pivot][row]=t;}for(row=(uint8_t)(column+1u);row<dimension;++row){double factor=a[row][column]/a[column][column];uint8_t k;for(k=column;k<=dimension;++k)a[row][k]-=factor*a[column][k];}}
    for(row=dimension;row-- >0u;){double sum=a[row][dimension];for(column=(uint8_t)(row+1u);column<dimension;++column)sum-=a[row][column]*solution[column];solution[row]=sum/a[row][row];}
    return CALC_OK;
}

calc_status_t calculator_engine_solve_linear_system(
    calculator_engine_t *engine, const char *const equations[4],
    const char variables[4], uint8_t dimension, double solution[4])
{
    double coefficients[4][4] = {{0}};
    double constants[4] = {0};
    double zero[4] = {0};
    uint8_t equation_index;
    uint8_t variable_index;
    calc_status_t status;
    if (engine == NULL || equations == NULL || variables == NULL || solution == NULL ||
        dimension < 2u || dimension > 4u) return CALC_ERROR_ARGUMENT;
    for (equation_index = 0u; equation_index < dimension; ++equation_index) {
        double at_zero;
        if (equations[equation_index] == NULL) return CALC_ERROR_ARGUMENT;
        status = evaluate_equation_with_variables(engine, equations[equation_index],
                                                  variables, zero, dimension, &at_zero);
        if (status != CALC_OK) return status;
        constants[equation_index] = -at_zero;
        for (variable_index = 0u; variable_index < dimension; ++variable_index) {
            double basis[4] = {0};
            double value;
            basis[variable_index] = 1.0;
            status = evaluate_equation_with_variables(engine, equations[equation_index],
                                                      variables, basis, dimension, &value);
            if (status != CALC_OK) return status;
            coefficients[equation_index][variable_index] = value - at_zero;
        }
        {
            double check[4] = {0.25, -0.5, 0.75, -1.25};
            double actual;
            double expected = -constants[equation_index];
            status = evaluate_equation_with_variables(engine, equations[equation_index],
                                                      variables, check, dimension, &actual);
            if (status != CALC_OK) return status;
            for (variable_index = 0u; variable_index < dimension; ++variable_index) {
                expected += coefficients[equation_index][variable_index] * check[variable_index];
            }
            if (fabs(actual - expected) > 1.0e-9 * (1.0 + fabs(actual))) {
                return CALC_ERROR_DOMAIN;
            }
        }
    }
    return calculator_solve_linear(dimension,
                                   (const double (*)[4])coefficients,
                                   constants, solution);
}

static calc_complex_t polynomial_value(uint8_t degree, const double coefficients[5], calc_complex_t x)
{ uint8_t i; calc_complex_t value=complex_make(coefficients[0],0.0);for(i=1u;i<=degree;++i)value=complex_add(complex_mul(value,x),complex_make(coefficients[i],0.0));return value; }
calc_status_t calculator_polynomial_roots(uint8_t degree, const double coefficients[5], calc_complex_t roots[CALC_ENGINE_MAX_ROOTS])
{
    double normalized[5]; double radius=1.0; unsigned iteration; uint8_t i,j;
    if(coefficients==NULL||roots==NULL||degree<1u||degree>4u||fabs(coefficients[0])<CALC_EPSILON)return CALC_ERROR_ARGUMENT;
    for(i=0u;i<=degree;++i) normalized[i]=coefficients[i]/coefficients[0];
    for(i=1u;i<=degree;++i) radius=fmax(radius,1.0+fabs(normalized[i]));
    for(i=0u;i<degree;++i){double angle=2.0*M_PI*(double)i/(double)degree+0.173;roots[i]=complex_make(radius*cos(angle),radius*sin(angle));}
    for(iteration=0u;iteration<4096u;++iteration){double movement=0.0;for(i=0u;i<degree;++i){calc_complex_t denominator=complex_make(1.0,0.0),delta;calc_status_t status=CALC_OK;for(j=0u;j<degree;++j)if(i!=j)denominator=complex_mul(denominator,complex_sub(roots[i],roots[j]));delta=complex_div(polynomial_value(degree,normalized,roots[i]),denominator,&status);if(status!=CALC_OK){roots[i].real+=1e-7*(double)(i+1u);roots[i].imag+=1e-7*(double)(degree-i);continue;}roots[i]=complex_sub(roots[i],delta);movement=fmax(movement,complex_abs_value(delta));}if(movement<CALC_ROOT_EPSILON)break;}
    if(iteration==4096u) {
        double maximum_residual = 0.0;
        for(i=0u;i<degree;++i) maximum_residual=fmax(maximum_residual,complex_abs_value(polynomial_value(degree,normalized,roots[i])));
        if(maximum_residual>1e-7) return CALC_ERROR_NOT_CONVERGED;
    }
    for(i=0u;i<degree;++i){
        unsigned polish;
        for(polish=0u;polish<32u;++polish){
            calc_complex_t value=polynomial_value(degree,normalized,roots[i]);
            calc_complex_t derivative=complex_make((double)degree*normalized[0],0.0);
            uint8_t k;
            calc_status_t status=CALC_OK;
            for(k=1u;k<degree;++k)derivative=complex_add(complex_mul(derivative,roots[i]),complex_make((double)(degree-k)*normalized[k],0.0));
            if(complex_abs_value(derivative)<1e-14)break;
            {calc_complex_t correction=complex_div(value,derivative,&status);if(status!=CALC_OK)break;roots[i]=complex_sub(roots[i],correction);if(complex_abs_value(correction)<1e-10)break;}
        }
    }
    for(i=0u;i<degree;++i) if(fabs(roots[i].imag)<1.0e-9) roots[i].imag=0.0;
    for(i=0u;i<degree;++i)for(j=(uint8_t)(i+1u);j<degree;++j)if(roots[j].real<roots[i].real||(roots[j].real==roots[i].real&&roots[j].imag<roots[i].imag)){calc_complex_t t=roots[i];roots[i]=roots[j];roots[j]=t;}
    return CALC_OK;
}

static bool matrix_valid(const calc_matrix_t *m){return m!=NULL&&m->rows>=1u&&m->rows<=CALC_ENGINE_MAX_MATRIX_SIZE&&m->columns>=1u&&m->columns<=CALC_ENGINE_MAX_MATRIX_SIZE;}
calc_status_t calculator_matrix_set(calc_matrix_t *m,uint8_t rows,uint8_t columns,const double *v){uint8_t r,c;if(m==NULL||v==NULL||rows<1u||rows>CALC_ENGINE_MAX_MATRIX_SIZE||columns<1u||columns>CALC_ENGINE_MAX_MATRIX_SIZE)return CALC_ERROR_ARGUMENT;memset(m,0,sizeof(*m));m->rows=rows;m->columns=columns;for(r=0u;r<rows;++r)for(c=0u;c<columns;++c)m->value[r][c]=v[(size_t)r*columns+c];return CALC_OK;}
calc_status_t calculator_matrix_add(const calc_matrix_t *a,const calc_matrix_t *b,calc_matrix_t *r){uint8_t i,j;if(!matrix_valid(a)||!matrix_valid(b)||r==NULL||a->rows!=b->rows||a->columns!=b->columns)return CALC_ERROR_DIMENSION;*r=*a;for(i=0u;i<a->rows;++i)for(j=0u;j<a->columns;++j)r->value[i][j]+=b->value[i][j];return CALC_OK;}
calc_status_t calculator_matrix_subtract(const calc_matrix_t *a,const calc_matrix_t *b,calc_matrix_t *r){uint8_t i,j;if(!matrix_valid(a)||!matrix_valid(b)||r==NULL||a->rows!=b->rows||a->columns!=b->columns)return CALC_ERROR_DIMENSION;*r=*a;for(i=0u;i<a->rows;++i)for(j=0u;j<a->columns;++j)r->value[i][j]-=b->value[i][j];return CALC_OK;}
calc_status_t calculator_matrix_multiply(const calc_matrix_t *a,const calc_matrix_t *b,calc_matrix_t *r){calc_matrix_t out;uint8_t i,j,k;if(!matrix_valid(a)||!matrix_valid(b)||r==NULL||a->columns!=b->rows)return CALC_ERROR_DIMENSION;memset(&out,0,sizeof(out));out.rows=a->rows;out.columns=b->columns;for(i=0u;i<out.rows;++i)for(j=0u;j<out.columns;++j)for(k=0u;k<a->columns;++k)out.value[i][j]+=a->value[i][k]*b->value[k][j];*r=out;return CALC_OK;}
calc_status_t calculator_matrix_scale(const calc_matrix_t *m,double scalar,calc_matrix_t *r){uint8_t i,j;if(!matrix_valid(m)||r==NULL)return CALC_ERROR_ARGUMENT;*r=*m;for(i=0u;i<m->rows;++i)for(j=0u;j<m->columns;++j)r->value[i][j]*=scalar;return CALC_OK;}
calc_status_t calculator_matrix_transpose(const calc_matrix_t *m,calc_matrix_t *r){calc_matrix_t out;uint8_t i,j;if(!matrix_valid(m)||r==NULL)return CALC_ERROR_ARGUMENT;memset(&out,0,sizeof(out));out.rows=m->columns;out.columns=m->rows;for(i=0u;i<m->rows;++i)for(j=0u;j<m->columns;++j)out.value[j][i]=m->value[i][j];*r=out;return CALC_OK;}
calc_status_t calculator_matrix_determinant(const calc_matrix_t *m,double *det){double a[CALC_ENGINE_MAX_MATRIX_SIZE][CALC_ENGINE_MAX_MATRIX_SIZE];double value=1.0;uint8_t n,i,j,k,p;if(!matrix_valid(m)||det==NULL||m->rows!=m->columns)return CALC_ERROR_DIMENSION;n=m->rows;memcpy(a,m->value,sizeof(a));for(i=0u;i<n;++i){double best=fabs(a[i][i]);p=i;for(j=(uint8_t)(i+1u);j<n;++j)if(fabs(a[j][i])>best){best=fabs(a[j][i]);p=j;}if(best<CALC_EPSILON){*det=0.0;return CALC_OK;}if(p!=i){for(k=0u;k<n;++k){double t=a[i][k];a[i][k]=a[p][k];a[p][k]=t;}value=-value;}value*=a[i][i];for(j=(uint8_t)(i+1u);j<n;++j){double f=a[j][i]/a[i][i];for(k=(uint8_t)(i+1u);k<n;++k)a[j][k]-=f*a[i][k];}}*det=value;return CALC_OK;}
calc_status_t calculator_matrix_inverse(const calc_matrix_t *m,calc_matrix_t *r){double a[CALC_ENGINE_MAX_MATRIX_SIZE][CALC_ENGINE_MAX_MATRIX_SIZE*2u]={{0}};uint8_t n,i,j,k,p;if(!matrix_valid(m)||r==NULL||m->rows!=m->columns)return CALC_ERROR_DIMENSION;n=m->rows;for(i=0u;i<n;++i)for(j=0u;j<n;++j){a[i][j]=m->value[i][j];a[i][j+n]=i==j?1.0:0.0;}for(i=0u;i<n;++i){double best=fabs(a[i][i]);double divisor;p=i;for(j=(uint8_t)(i+1u);j<n;++j)if(fabs(a[j][i])>best){best=fabs(a[j][i]);p=j;}if(best<CALC_EPSILON)return CALC_ERROR_SINGULAR;if(p!=i)for(k=0u;k<2u*n;++k){double t=a[i][k];a[i][k]=a[p][k];a[p][k]=t;}divisor=a[i][i];for(k=0u;k<2u*n;++k)a[i][k]/=divisor;for(j=0u;j<n;++j)if(j!=i){double f=a[j][i];for(k=0u;k<2u*n;++k)a[j][k]-=f*a[i][k];}}memset(r,0,sizeof(*r));r->rows=n;r->columns=n;for(i=0u;i<n;++i)for(j=0u;j<n;++j)r->value[i][j]=a[i][j+n];return CALC_OK;}
calc_status_t calculator_matrix_identity(uint8_t n,calc_matrix_t *r){uint8_t i;if(r==NULL||n<1u||n>CALC_ENGINE_MAX_MATRIX_SIZE)return CALC_ERROR_ARGUMENT;memset(r,0,sizeof(*r));r->rows=n;r->columns=n;for(i=0u;i<n;++i)r->value[i][i]=1.0;return CALC_OK;}

calc_status_t calculator_table_generate(calculator_engine_t *engine,const char *f,const char *g,double start,double end,double step,calc_table_row_t *rows,size_t capacity,size_t *count){size_t n=0u;double x;bool ascending;if(engine==NULL||f==NULL||rows==NULL||count==NULL||step==0.0)return CALC_ERROR_ARGUMENT;ascending=step>0.0;if((ascending&&start>end)||(!ascending&&start<end))return CALC_ERROR_ARGUMENT;for(x=start;(ascending?x<=end+fabs(step)*1e-12:x>=end-fabs(step)*1e-12);x+=step){calc_status_t status;if(n>=capacity)return CALC_ERROR_CAPACITY;rows[n].x=x;status=calculator_engine_eval_real(engine,f,true,x,&rows[n].f);if(status!=CALC_OK)return status;rows[n].has_g=g!=NULL&&*g!='\0';if(rows[n].has_g){status=calculator_engine_eval_real(engine,g,true,x,&rows[n].g);if(status!=CALC_OK)return status;}else rows[n].g=0.0;++n;}*count=n;return CALC_OK;}

static bool vector_valid(const calc_vector_t *v){return v!=NULL&&(v->dimension==2u||v->dimension==3u);}
calc_status_t calculator_vector_set(calc_vector_t *v,uint8_t n,const double *values){if(v==NULL||values==NULL||(n!=2u&&n!=3u))return CALC_ERROR_ARGUMENT;memset(v,0,sizeof(*v));v->dimension=n;memcpy(v->value,values,n*sizeof(double));return CALC_OK;}
calc_status_t calculator_vector_add(const calc_vector_t *a,const calc_vector_t *b,calc_vector_t *r){uint8_t i;if(!vector_valid(a)||!vector_valid(b)||r==NULL||a->dimension!=b->dimension)return CALC_ERROR_DIMENSION;*r=*a;for(i=0u;i<a->dimension;++i)r->value[i]+=b->value[i];return CALC_OK;}
calc_status_t calculator_vector_subtract(const calc_vector_t *a,const calc_vector_t *b,calc_vector_t *r){uint8_t i;if(!vector_valid(a)||!vector_valid(b)||r==NULL||a->dimension!=b->dimension)return CALC_ERROR_DIMENSION;*r=*a;for(i=0u;i<a->dimension;++i)r->value[i]-=b->value[i];return CALC_OK;}
calc_status_t calculator_vector_scale(const calc_vector_t *v,double s,calc_vector_t *r){uint8_t i;if(!vector_valid(v)||r==NULL)return CALC_ERROR_ARGUMENT;*r=*v;for(i=0u;i<v->dimension;++i)r->value[i]*=s;return CALC_OK;}
calc_status_t calculator_vector_dot(const calc_vector_t *a,const calc_vector_t *b,double *r){uint8_t i;if(!vector_valid(a)||!vector_valid(b)||r==NULL||a->dimension!=b->dimension)return CALC_ERROR_DIMENSION;*r=0.0;for(i=0u;i<a->dimension;++i)*r+=a->value[i]*b->value[i];return CALC_OK;}
calc_status_t calculator_vector_cross(const calc_vector_t *a,const calc_vector_t *b,calc_vector_t *r){if(!vector_valid(a)||!vector_valid(b)||r==NULL||a->dimension!=3u||b->dimension!=3u)return CALC_ERROR_DIMENSION;r->dimension=3u;r->value[0]=a->value[1]*b->value[2]-a->value[2]*b->value[1];r->value[1]=a->value[2]*b->value[0]-a->value[0]*b->value[2];r->value[2]=a->value[0]*b->value[1]-a->value[1]*b->value[0];return CALC_OK;}
calc_status_t calculator_vector_magnitude(const calc_vector_t *v,double *r){uint8_t i;if(!vector_valid(v)||r==NULL)return CALC_ERROR_ARGUMENT;*r=0.0;for(i=0u;i<v->dimension;++i)*r+=v->value[i]*v->value[i];*r=sqrt(*r);return CALC_OK;}
calc_status_t calculator_vector_normalize(const calc_vector_t *v,calc_vector_t *r){double m;calc_status_t s=calculator_vector_magnitude(v,&m);if(s!=CALC_OK)return s;if(m<CALC_EPSILON)return CALC_ERROR_DOMAIN;return calculator_vector_scale(v,1.0/m,r);}
calc_status_t calculator_vector_angle(const calc_vector_t *a,const calc_vector_t *b,calc_angle_t angle,double *r){double dot,ma=0.0,mb=0.0,ratio;calc_status_t s=calculator_vector_dot(a,b,&dot);if(s!=CALC_OK)return s;s=calculator_vector_magnitude(a,&ma);if(s!=CALC_OK)return s;s=calculator_vector_magnitude(b,&mb);if(s!=CALC_OK)return s;if(ma<CALC_EPSILON||mb<CALC_EPSILON)return CALC_ERROR_DOMAIN;ratio=fmax(-1.0,fmin(1.0,dot/(ma*mb)));*r=radians_to_angle(acos(ratio),angle);return CALC_OK;}

static double polynomial_real(uint8_t degree,const double coefficients[5],double x){uint8_t i;double y=coefficients[0];for(i=1u;i<=degree;++i)y=y*x+coefficients[i];return y;}
calc_status_t calculator_solve_inequality(uint8_t degree,const double coefficients[5],calc_relation_t relation,calc_inequality_solution_t *solution){calc_complex_t roots[4];double real_roots[4];size_t root_count=0u;size_t i;calc_status_t status;if(solution==NULL)return CALC_ERROR_ARGUMENT;memset(solution,0,sizeof(*solution));status=calculator_polynomial_roots(degree,coefficients,roots);if(status!=CALC_OK)return status;for(i=0u;i<degree;++i)if(fabs(roots[i].imag)<1e-8&&(root_count==0u||fabs(roots[i].real-real_roots[root_count-1u])>1e-7))real_roots[root_count++]=roots[i].real;for(i=0u;i<=root_count;++i){double sample;if(i==0u)sample=root_count==0u?0.0:real_roots[0]-fmax(1.0,fabs(real_roots[0]));else if(i==root_count)sample=real_roots[i-1u]+fmax(1.0,fabs(real_roots[i-1u]));else sample=(real_roots[i-1u]+real_roots[i])*0.5;{double value=polynomial_real(degree,coefficients,sample);bool accepted=(relation==CALC_RELATION_LESS||relation==CALC_RELATION_LESS_EQUAL)?value<0.0:value>0.0;if(accepted){size_t n=solution->count++;solution->interval[n].lower_infinite=i==0u;solution->interval[n].upper_infinite=i==root_count;solution->interval[n].lower=i==0u?0.0:real_roots[i-1u];solution->interval[n].upper=i==root_count?0.0:real_roots[i];solution->interval[n].lower_closed=i!=0u&&(relation==CALC_RELATION_LESS_EQUAL||relation==CALC_RELATION_GREATER_EQUAL);solution->interval[n].upper_closed=i!=root_count&&(relation==CALC_RELATION_LESS_EQUAL||relation==CALC_RELATION_GREATER_EQUAL);}}}if(root_count==0u){solution->all_real=solution->count==1u;solution->empty=solution->count==0u;}else solution->empty=solution->count==0u;return CALC_OK;}
calc_status_t calculator_ratio_solve_x_over_d(double a,double b,double d,double *x){if(x==NULL)return CALC_ERROR_ARGUMENT;if(fabs(b)<CALC_EPSILON)return CALC_ERROR_DIVIDE_BY_ZERO;*x=a*d/b;return finite_number(*x)?CALC_OK:CALC_ERROR_OVERFLOW;}
calc_status_t calculator_ratio_solve_c_over_x(double a,double b,double c,double *x){if(x==NULL)return CALC_ERROR_ARGUMENT;if(fabs(a)<CALC_EPSILON)return CALC_ERROR_DIVIDE_BY_ZERO;*x=b*c/a;return finite_number(*x)?CALC_OK:CALC_ERROR_OVERFLOW;}
