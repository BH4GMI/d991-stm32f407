#ifndef CALCULATOR_ENGINE_H
#define CALCULATOR_ENGINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CALC_ENGINE_MAX_MATRIX_SIZE 10u
#define CALC_ENGINE_MATRIX_SLOTS    4u
#define CALC_ENGINE_VECTOR_SLOTS    4u
#define CALC_ENGINE_STAT_CAPACITY   128u
#define CALC_ENGINE_TABLE_CAPACITY  128u
#define CALC_ENGINE_MAX_ROOTS       4u
#define CALC_ENGINE_MAX_INTERVALS   5u

typedef enum {
    CALC_OK = 0,
    CALC_ERROR_ARGUMENT,
    CALC_ERROR_SYNTAX,
    CALC_ERROR_DOMAIN,
    CALC_ERROR_DIVIDE_BY_ZERO,
    CALC_ERROR_OVERFLOW,
    CALC_ERROR_SINGULAR,
    CALC_ERROR_NO_SOLUTION,
    CALC_ERROR_NOT_CONVERGED,
    CALC_ERROR_CAPACITY,
    CALC_ERROR_DIMENSION
} calc_status_t;

typedef struct {
    calc_status_t status;
    size_t position;
} calc_error_info_t;

typedef enum {
    CALC_ANGLE_DEG = 0,
    CALC_ANGLE_RAD,
    CALC_ANGLE_GRA
} calc_angle_t;

typedef struct {
    double real;
    double imag;
} calc_complex_t;

typedef struct {
    uint8_t rows;
    uint8_t columns;
    double value[CALC_ENGINE_MAX_MATRIX_SIZE][CALC_ENGINE_MAX_MATRIX_SIZE];
} calc_matrix_t;

typedef struct {
    uint8_t dimension;
    double value[3];
} calc_vector_t;

typedef struct {
    size_t count;
    bool paired;
    double x[CALC_ENGINE_STAT_CAPACITY];
    double y[CALC_ENGINE_STAT_CAPACITY];
} calc_statistics_t;

typedef struct {
    size_t n;
    double sum_x;
    double sum_x2;
    double mean_x;
    double population_variance_x;
    double population_stddev_x;
    double sample_variance_x;
    double sample_stddev_x;
    double sum_y;
    double sum_y2;
    double sum_xy;
    double mean_y;
    double population_variance_y;
    double population_stddev_y;
    double sample_variance_y;
    double sample_stddev_y;
} calc_statistics_summary_t;

typedef enum {
    CALC_REGRESSION_LINEAR = 0,
    CALC_REGRESSION_LOGARITHMIC,
    CALC_REGRESSION_EXPONENTIAL,
    CALC_REGRESSION_POWER,
    CALC_REGRESSION_INVERSE,
    CALC_REGRESSION_QUADRATIC
} calc_regression_type_t;

typedef struct {
    double a;
    double b;
    double c;
    double correlation;
} calc_regression_t;

typedef struct {
    double x;
    double f;
    double g;
    bool has_g;
} calc_table_row_t;

typedef enum {
    CALC_BASE_ADD = 0,
    CALC_BASE_SUBTRACT,
    CALC_BASE_MULTIPLY,
    CALC_BASE_DIVIDE,
    CALC_BASE_AND,
    CALC_BASE_OR,
    CALC_BASE_XOR,
    CALC_BASE_XNOR
} calc_base_operation_t;

typedef enum {
    CALC_RELATION_LESS = 0,
    CALC_RELATION_LESS_EQUAL,
    CALC_RELATION_GREATER,
    CALC_RELATION_GREATER_EQUAL
} calc_relation_t;

typedef struct {
    bool all_real;
    bool empty;
    size_t count;
    struct {
        double lower;
        double upper;
        bool lower_infinite;
        bool upper_infinite;
        bool lower_closed;
        bool upper_closed;
    } interval[CALC_ENGINE_MAX_INTERVALS];
} calc_inequality_solution_t;

typedef struct {
    calc_angle_t angle;
    double ans;
    calc_complex_t complex_ans;
    double variable[6];
    /* Extra FX-991 memories beyond A-F: X, Y and the running M register. */
    double extra_variable[3];
    uint32_t random_state;
    calc_matrix_t matrix[CALC_ENGINE_MATRIX_SLOTS];
    calc_matrix_t matrix_ans;
    calc_vector_t vector[CALC_ENGINE_VECTOR_SLOTS];
    calc_statistics_t statistics;
} calculator_engine_t;

typedef enum {
    CALC_EQUATION_ROOTS = 0,
    CALC_EQUATION_ALL_REAL,
    CALC_EQUATION_NO_SOLUTION
} calc_equation_solution_type_t;

typedef struct {
    calc_equation_solution_type_t type;
    uint8_t degree;
    uint8_t root_count;
    bool polynomial;
    calc_complex_t roots[CALC_ENGINE_MAX_ROOTS];
} calc_equation_solution_t;

void calculator_engine_init(calculator_engine_t *engine);
calc_status_t calculator_engine_set_variable(calculator_engine_t *engine,
                                             char name, double value);
calc_status_t calculator_engine_get_variable(const calculator_engine_t *engine,
                                             char name, double *value);
const char *calculator_engine_status_text(calc_status_t status);
calc_status_t calculator_engine_format_real(double value, char *text, size_t capacity);
calc_status_t calculator_engine_format_real_fixed(double value, unsigned precision,
                                                  char *text, size_t capacity);
/* SCI display format: one leading digit plus `digits` decimal places with an
   explicit exponent, matching the FX-991 SCI mode. */
calc_status_t calculator_engine_format_real_sci(double value, unsigned digits,
                                                char *text, size_t capacity);
/* Format a real value as a small, loss-bounded rational number.  Returns
   CALC_ERROR_DOMAIN when no useful fraction can be found. */
calc_status_t calculator_engine_format_fraction(double value, char *text,
                                                size_t capacity);
calc_status_t calculator_engine_format_complex(calc_complex_t value, calc_angle_t angle,
                                               bool polar, char *text, size_t capacity);

calc_status_t calculator_engine_eval_real(calculator_engine_t *engine, const char *expression,
                                          bool has_x, double x, double *result);
calc_status_t calculator_engine_eval_complex(calculator_engine_t *engine, const char *expression,
                                             calc_complex_t *result);
calc_status_t calculator_engine_eval_real_detailed(
    calculator_engine_t *engine, const char *expression, bool has_x, double x,
    double *result, calc_error_info_t *error);
calc_status_t calculator_engine_eval_complex_detailed(
    calculator_engine_t *engine, const char *expression, calc_complex_t *result,
    calc_error_info_t *error);
calc_status_t calculator_engine_solve(calculator_engine_t *engine, const char *expression,
                                      double initial, double *root);
calc_status_t calculator_engine_solve_equation(calculator_engine_t *engine,
                                               const char *equation,
                                               double initial,
                                               calc_equation_solution_t *solution);
calc_status_t calculator_engine_format_equation_solution(
    const calc_equation_solution_t *solution, calc_angle_t angle,
    char *text, size_t capacity);
calc_status_t calculator_engine_integrate(calculator_engine_t *engine, const char *expression,
                                          double lower, double upper, double *result);
calc_status_t calculator_engine_derivative(calculator_engine_t *engine, const char *expression,
                                           double x, double *result);
double calculator_engine_random(calculator_engine_t *engine);
calc_status_t calculator_engine_random_integer(calculator_engine_t *engine, int32_t lower,
                                               int32_t upper, int32_t *result);
calc_status_t calculator_engine_permutation(uint32_t n, uint32_t r, double *result);
calc_status_t calculator_engine_combination(uint32_t n, uint32_t r, double *result);
void calculator_engine_rect_to_polar(calc_complex_t value, calc_angle_t angle,
                                     double *radius, double *theta);
calc_complex_t calculator_engine_polar_to_rect(double radius, double theta, calc_angle_t angle);

void calculator_statistics_clear(calc_statistics_t *statistics, bool paired);
calc_status_t calculator_statistics_add(calc_statistics_t *statistics, double x, double y);
calc_status_t calculator_statistics_set(calc_statistics_t *statistics, size_t index,
                                         double x, double y);
calc_status_t calculator_statistics_remove(calc_statistics_t *statistics, size_t index);
calc_status_t calculator_statistics_summarize(const calc_statistics_t *statistics,
                                               calc_statistics_summary_t *summary);
calc_status_t calculator_statistics_regression(const calc_statistics_t *statistics,
                                                calc_regression_type_t type,
                                                calc_regression_t *result);
calc_status_t calculator_statistics_predict_y(const calc_regression_t *regression,
                                               calc_regression_type_t type,
                                               double x, double *y);

calc_status_t calculator_base_parse(const char *text, unsigned base, int32_t *value);
calc_status_t calculator_base_format(int32_t value, unsigned base, char *text, size_t capacity);
calc_status_t calculator_base_evaluate(const char *expression, unsigned base,
                                       int32_t *value);
calc_status_t calculator_base_calculate(int32_t left, calc_base_operation_t operation,
                                        int32_t right, int32_t *result);
int32_t calculator_base_not(int32_t value);
int32_t calculator_base_neg(int32_t value);

calc_status_t calculator_solve_linear(uint8_t dimension,
                                      const double coefficients[4][4],
                                      const double constants[4], double solution[4]);
calc_status_t calculator_engine_solve_linear_system(
    calculator_engine_t *engine, const char *const equations[4],
    const char variables[4], uint8_t dimension, double solution[4]);
calc_status_t calculator_polynomial_roots(uint8_t degree, const double coefficients[5],
                                          calc_complex_t roots[CALC_ENGINE_MAX_ROOTS]);

calc_status_t calculator_matrix_set(calc_matrix_t *matrix, uint8_t rows, uint8_t columns,
                                    const double *row_major_values);
calc_status_t calculator_matrix_add(const calc_matrix_t *left, const calc_matrix_t *right,
                                    calc_matrix_t *result);
calc_status_t calculator_matrix_subtract(const calc_matrix_t *left, const calc_matrix_t *right,
                                         calc_matrix_t *result);
calc_status_t calculator_matrix_multiply(const calc_matrix_t *left, const calc_matrix_t *right,
                                         calc_matrix_t *result);
calc_status_t calculator_matrix_scale(const calc_matrix_t *matrix, double scalar,
                                      calc_matrix_t *result);
calc_status_t calculator_matrix_transpose(const calc_matrix_t *matrix, calc_matrix_t *result);
calc_status_t calculator_matrix_determinant(const calc_matrix_t *matrix, double *determinant);
calc_status_t calculator_matrix_inverse(const calc_matrix_t *matrix, calc_matrix_t *result);
calc_status_t calculator_matrix_identity(uint8_t size, calc_matrix_t *result);

calc_status_t calculator_table_generate(calculator_engine_t *engine, const char *f_expression,
                                        const char *g_expression, double start, double end,
                                        double step, calc_table_row_t *rows, size_t capacity,
                                        size_t *count);

calc_status_t calculator_vector_set(calc_vector_t *vector, uint8_t dimension,
                                    const double *values);
calc_status_t calculator_vector_add(const calc_vector_t *left, const calc_vector_t *right,
                                    calc_vector_t *result);
calc_status_t calculator_vector_subtract(const calc_vector_t *left, const calc_vector_t *right,
                                         calc_vector_t *result);
calc_status_t calculator_vector_scale(const calc_vector_t *vector, double scalar,
                                      calc_vector_t *result);
calc_status_t calculator_vector_dot(const calc_vector_t *left, const calc_vector_t *right,
                                    double *result);
calc_status_t calculator_vector_cross(const calc_vector_t *left, const calc_vector_t *right,
                                      calc_vector_t *result);
calc_status_t calculator_vector_magnitude(const calc_vector_t *vector, double *result);
calc_status_t calculator_vector_normalize(const calc_vector_t *vector, calc_vector_t *result);
calc_status_t calculator_vector_angle(const calc_vector_t *left, const calc_vector_t *right,
                                      calc_angle_t angle, double *result);

calc_status_t calculator_solve_inequality(uint8_t degree, const double coefficients[5],
                                          calc_relation_t relation,
                                          calc_inequality_solution_t *solution);
calc_status_t calculator_ratio_solve_x_over_d(double a, double b, double d, double *x);
calc_status_t calculator_ratio_solve_c_over_x(double a, double b, double c, double *x);

#ifdef __cplusplus
}
#endif

#endif
