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
#define CALC_ENGINE_STAT_CAPACITY   160u
#define CALC_ENGINE_TABLE_CAPACITY  128u
#define CALC_ENGINE_MAX_ROOTS       4u
#define CALC_ENGINE_MAX_INTERVALS   5u
#define CALC_DISPLAY_FLAG_FRACTION_FORMAT 0x01u
#define CALC_DISPLAY_FLAG_ENGINEERING     0x02u
#define CALC_DISPLAY_FLAG_DIGIT_SEPARATOR 0x04u
#define CALC_DISPLAY_FLAG_DECIMAL_COMMA   0x08u
#define CALC_DISPLAY_FLAG_MANUAL_SIMPLIFY 0x10u
#define CALC_DISPLAY_FLAG_SMALL_MULTILINE_FONT 0x20u
#define CALC_DISPLAY_FLAG_ENGLISH 0x40u
#define CALC_DISPLAY_OUTPUT_MODE_MASK 0x03u
#define CALC_DISPLAY_OUTPUT_COMPLEX_POLAR 0x04u
#define CALC_DISPLAY_OUTPUT_LARGE_FONT    0x08u
#define CALC_DEFAULT_IDLE_MHZ             100u
#define CALC_DEFAULT_COMPUTE_MHZ          160u
#define CALC_DEFAULT_QUIET_MHZ            4u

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
    CALC_ERROR_DIMENSION,
    CALC_ERROR_CANCELLED,
    CALC_ERROR_UNSUPPORTED
} calc_status_t;

#define CALC_NUMERIC_JOB_ABI_VERSION 2u
#define CALC_SOLVE_DECIMAL_JOB_ABI_VERSION 1u
#define CALC_INTEGRATE_DECIMAL_JOB_ABI_VERSION 1u
#define CALC_DERIVATIVE_DECIMAL_JOB_ABI_VERSION 1u
#define CALC_NUMERIC_JOB_RESULT_NODE_CAPACITY 21u
#define CALC_RESULT_NODE_ABI_VERSION 1u
#define CALC_NUMERIC_JOB_IDLE       0u
#define CALC_NUMERIC_JOB_RUNNING    1u
#define CALC_NUMERIC_JOB_COMPLETE   2u
#define CALC_NUMERIC_JOB_FAILED     3u
#define CALC_NUMERIC_JOB_CANCELLED  4u

#define CALC_ENGINE_CAPABILITIES_ABI_VERSION 1u
#define CALC_CW_MAX_COMPLEX_COMPONENT 9.999999999e99
#define CALC_CW_MIN_NONZERO 1.0e-99
#define CALC_CAP_COMPLEX              (1u << 0u)
#define CALC_CAP_EXACT_FORMAT         (1u << 1u)
#define CALC_CAP_DECIMAL_REAL         (1u << 2u)
#define CALC_CAP_CUSTOM_FUNCTIONS    (1u << 3u)
#define CALC_CAP_STATISTICS          (1u << 4u)
#define CALC_CAP_SOLVE_JOB           (1u << 5u)
#define CALC_CAP_INTEGRATE_JOB       (1u << 6u)
#define CALC_CAP_DERIVATIVE_JOB      (1u << 7u)
#define CALC_CAP_CW_RANGE            (1u << 8u)
#define CALC_CAP_RESULT_NODE         (1u << 9u)
#define CALC_CAP_SUM_PRODUCT_JOB     (1u << 10u)
#define CALC_CAP_DECIMAL_VECTOR     (1u << 11u)
#define CALC_CAP_DECIMAL_MATRIX     (1u << 12u)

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

/* Compact persistent Decimal: sign, signed base-10 exponent, packed 36 BCD digits. */
typedef struct {
    uint8_t sign;
    int8_t exponent;
    uint8_t digits_bcd[18];
} calc_decimal_compact_t;

typedef struct {
    size_t count;
    bool paired;
    double x[CALC_ENGINE_STAT_CAPACITY];
    double y[CALC_ENGINE_STAT_CAPACITY];
    uint16_t frequency[CALC_ENGINE_STAT_CAPACITY];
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

/* Compact display preferences persisted in the reserved storage bytes.
   output bits 0-1 select input/output mode; bit 2 selects polar complex results.
   contrast is the LCD electronic-volume level (0..63), added in storage v8;
   records written before v8 carry no contrast byte and load the 0x25 default. */
typedef struct {
    uint8_t number_format;
    uint8_t flags;
    uint8_t output;
    uint8_t contrast;
    uint8_t idle_frequency_mhz;
    uint8_t compute_frequency_mhz;
    uint8_t quiet_frequency_mhz;
} calc_display_settings_t;

/* Fixed-capacity decimal state: sign, decimal exponent and 36 mantissa digits. */
typedef struct {
    uint8_t sign;
    uint8_t reserved;
    int16_t exponent;
    uint8_t digits[36];
} calc_decimal_t;

#define CALC_DECIMAL_MATRIX_ABI_VERSION 1u
#define CALC_DECIMAL_MATRIX_WORKSPACE_CELLS 48u
#define CALC_DECIMAL_MATRIX_ADD 0u
#define CALC_DECIMAL_MATRIX_SUBTRACT 1u
#define CALC_DECIMAL_MATRIX_MULTIPLY 2u
#define CALC_DECIMAL_MATRIX_SCALE 3u
#define CALC_DECIMAL_MATRIX_TRANSPOSE 4u
#define CALC_DECIMAL_MATRIX_INVERSE 5u
#define CALC_DECIMAL_MATRIX_POWER 6u
#define CALC_DECIMAL_MATRIX_ABS 7u
/* Row-major Decimal entries, fixed stride four; no resident engine allocation. */
typedef struct {
    uint32_t abi_version;
    uint8_t rows;
    uint8_t columns;
    uint8_t reserved[2];
    calc_decimal_t value[16];
} calc_decimal_matrix_v1_t;

/* Versioned engine limits/features; dimensions are generic engine limits.
   The CW UI may enforce a stricter model-specific limit. */
typedef struct {
    uint32_t abi_version;
    uint32_t feature_flags;
    uint16_t max_expression_bytes;
    uint16_t max_statistics_rows;
    uint16_t max_table_rows;
    uint8_t max_matrix_dimension;
    uint8_t max_vector_dimension;
    uint8_t max_polynomial_degree;
    uint8_t numeric_job_state_count;
    uint32_t reserved[2];
} calc_engine_capabilities_t;

/* Statistics outputs (summary/regression/quantile/prediction) are committed
   only on success. Invalid row counts, active non-finite observations and
   non-finite calculated outputs are rejected. Generic limits remain distinct
   from CW page capacities. Probability is 0, .25, .5, .75 or 1. */
calc_status_t calculator_statistics_quantile(const calc_statistics_t *statistics,
                                              double probability, bool y_axis,
                                              double *result);

typedef enum {
    CALC_REGRESSION_LINEAR = 0,
    CALC_REGRESSION_LOGARITHMIC,
    CALC_REGRESSION_EXPONENTIAL,
    CALC_REGRESSION_POWER,
    CALC_REGRESSION_INVERSE,
    CALC_REGRESSION_QUADRATIC,
    /* Appended to preserve the numeric values used by existing extensions. */
    CALC_REGRESSION_EXPONENTIAL_BASE
} calc_regression_type_t;

typedef struct {
    double a;
    double b;
    double c;
    double correlation;
} calc_regression_t;

/* roots has capacity 2; quadratic prediction may return two x values. */
calc_status_t calculator_statistics_predict_x(const calc_regression_t *regression,
                                               calc_regression_type_t type,
                                               double y, double roots[2], size_t *count);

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
    calc_vector_t vector_ans;
    calc_statistics_t statistics;
    calc_display_settings_t display_settings;
    calc_decimal_t decimal_ans;
    calc_decimal_t decimal_variable[6];
    calc_decimal_t decimal_extra_variable[3];
    uint16_t decimal_valid_mask;
    uint16_t decimal_reserved;
    /* VctAns is cleared on app/power transitions and is not serialized. */
    calc_decimal_t decimal_vector_ans[3];
    bool decimal_vector_ans_valid;
    /* Packed Decimal shadows for persistent VctA-D values; bit i marks slot i. */
    calc_decimal_compact_t decimal_vector[CALC_ENGINE_VECTOR_SLOTS][3];
    uint8_t decimal_vector_valid_mask;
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
calc_status_t calculator_engine_get_capabilities(
    calc_engine_capabilities_t *capabilities, size_t capacity,
    uint32_t abi_version);
calc_status_t calculator_engine_decimal_from_f64(double value,
                                                  calc_decimal_t *result);
calc_status_t calculator_engine_decimal_to_f64(const calc_decimal_t *value,
                                                double *result);
calc_status_t calculator_engine_decimal_to_roundtrip_text_v1(
    const calc_decimal_t *value, char *output, size_t capacity);
calc_status_t calculator_engine_sync_decimal_ans(calculator_engine_t *engine,
                                                  double value);
calc_status_t calculator_engine_sync_decimal_ans_v1(
    calculator_engine_t *engine, const calc_decimal_t *value);
calc_status_t calculator_engine_sync_vector_ans_decimal_v1(
    calculator_engine_t *engine, uint8_t dimension,
    const calc_decimal_t values[3]);
calc_status_t calculator_engine_sync_vector_decimal_cw_v1(
    calculator_engine_t *engine, uint8_t slot, uint8_t dimension,
    const calc_decimal_t values[3]);
calc_status_t calculator_engine_set_vector_component_decimal_cw_v1(
    calculator_engine_t *engine, uint8_t slot, uint8_t component,
    const calc_decimal_t *value);
calc_status_t calculator_engine_get_vector_component_decimal_cw_v1(
    const calculator_engine_t *engine, uint8_t slot, uint8_t component,
    calc_decimal_t *result);
calc_status_t calculator_engine_copy_vector_decimal_cw_v1(
    calculator_engine_t *engine, uint8_t destination, uint8_t source);
calc_status_t calculator_engine_clear_vector_decimal_cw_v1(
    calculator_engine_t *engine, uint8_t slot);
calc_status_t calculator_engine_divide_remainder(double a, double b, double *quotient,
    double *remainder, bool *is_remainder);
/* f/g definitions are caller owned; expansion is bounded to 191 bytes/16 calls. */
calc_status_t calculator_engine_expand_functions(const char *expression,
    const char *f, const char *g, char *destination, size_t capacity);
calc_status_t calculator_engine_apply_rounding(const char *expression, uint8_t format,
    char *destination, size_t capacity);
calc_status_t calculator_engine_set_variable(calculator_engine_t *engine,
                                             char name, double value);
/* Preserve a typed CW decimal result when assigning a variable. */
calc_status_t calculator_engine_set_variable_decimal_v1(calculator_engine_t *engine,
    char name, const calc_decimal_t *value);
calc_status_t calculator_engine_get_variable_decimal_v1(const calculator_engine_t *engine,
    char name, calc_decimal_t *value);
calc_status_t calculator_engine_get_variable(const calculator_engine_t *engine,
                                             char name, double *value);
const char *calculator_engine_status_text(calc_status_t status);
calc_status_t calculator_engine_format_real(double value, char *text, size_t capacity);
calc_status_t calculator_engine_format_decimal_real(const calc_decimal_t *value,
                                                      uint8_t number_format,
                                                      char *text, size_t capacity);
calc_status_t calculator_engine_format_norm(double value, bool norm2, char *text, size_t capacity);
calc_status_t calculator_engine_format_engineering_symbol(double value, char *text, size_t capacity);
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
/* Conservative symbolic formatting; unsupported expressions return DOMAIN.
   Fraction groups use the same 0x1e/0x1f markers as the natural editor. */
calc_status_t calculator_engine_format_exact(const char *expression, char *text,
                                             size_t capacity);
calc_status_t calculator_engine_format_standard(const char *expression, calc_angle_t angle,
                                                 char *text, size_t capacity);
calc_status_t calculator_engine_format_standard_mode(const char *expression,
    calc_angle_t angle, bool simplify, char *text, size_t capacity);
calc_status_t calculator_engine_simplify_fraction(const char *expression,
    calc_angle_t angle, int64_t divisor, char *text, size_t capacity,
    double *value, int64_t *factor);
/* FORMAT selection: 3=mixed fraction, 4=DMS, 5=prime factorization. */
calc_status_t calculator_engine_format_special(double value, unsigned format,
                                               char *text, size_t capacity);
/* True only for top-level sums/differences of DMS angle literals. */
bool calculator_engine_is_dms_angle_sum(const char *expression);
calc_status_t calculator_engine_format_complex(calc_complex_t value, calc_angle_t angle,
                                               bool polar, char *text, size_t capacity);

calc_status_t calculator_engine_eval_real(calculator_engine_t *engine, const char *expression,
                                          bool has_x, double x, double *result);
calc_status_t calculator_engine_eval_complex(calculator_engine_t *engine, const char *expression,
                                             calc_complex_t *result);
calc_status_t calculator_engine_eval_real_detailed(
    calculator_engine_t *engine, const char *expression, bool has_x, double x,
    double *result, calc_error_info_t *error);
/* CW calculator entry point: enforces the model's decimal input and
   intermediate/result exponent bounds. General engine evaluation remains
   unrestricted for D991 extensions. */
calc_status_t calculator_engine_eval_real_cw_detailed(
    calculator_engine_t *engine, const char *expression, bool has_x, double x,
    double *result, calc_error_info_t *error);
/* Evaluate a CW expression while substituting one source span with a numeric
   result node, without formatting that intermediate value as source text. */
calc_status_t calculator_engine_eval_real_cw_result_node(
    uint32_t abi_version, calculator_engine_t *engine,
    const char *expression, uint16_t node_start, uint16_t node_end,
    double node_value, double *result, calc_error_info_t *error);
/* Batch form: 1..21 sorted, non-overlapping source spans are replaced by
   typed internal result nodes; error positions map back to the source string. */
calc_status_t calculator_engine_eval_real_cw_result_nodes(
    uint32_t abi_version, calculator_engine_t *engine,
    const char *expression, const uint16_t *node_starts,
    const uint16_t *node_ends, const double *node_values,
    uint8_t node_count, double *result, calc_error_info_t *error);
calc_status_t calculator_engine_eval_real_cw_decimal_result_nodes(
    uint32_t abi_version, calculator_engine_t *engine,
    const char *expression, const uint16_t *node_starts,
    const uint16_t *node_ends, const calc_decimal_t *node_values,
    uint8_t node_count, double *result, calc_error_info_t *error);
calc_status_t calculator_engine_eval_simple_cw_decimal(
    calculator_engine_t *engine, const char *expression,
    calc_decimal_t *result);
calc_status_t calculator_engine_eval_complex_detailed(
    calculator_engine_t *engine, const char *expression, calc_complex_t *result,
    calc_error_info_t *error);
/* ClassWiz-compatible complex input/result bounds; the general engine
   evaluator remains unrestricted for D991 extensions. */
calc_status_t calculator_engine_eval_complex_cw_detailed(
    calculator_engine_t *engine, const char *expression,
    calc_complex_t *result, calc_error_info_t *error, bool polar_output);
calc_status_t calculator_engine_solve(calculator_engine_t *engine, const char *expression,
                                      double initial, double *root);
calc_status_t calculator_engine_solve_variable(calculator_engine_t *engine,
                                      const char *expression, char variable,
                                      double initial, double *root,
                                      double *residual);
calc_status_t calculator_engine_solve_variable_cw(
                                      calculator_engine_t *engine,
                                      const char *expression, char variable,
                                      double initial, double *root,
                                      double *residual);
size_t calculator_engine_solve_job_size(void);
size_t calculator_engine_solve_job_alignment(void);
/* Shared CW workspace bounds for the mutually exclusive numeric jobs. */
/* Shared context size includes 21 aligned decimal result-node slots after the
   largest mutually-exclusive job; query the tail offset before accessing them. */
size_t calculator_engine_numeric_job_size(void);
size_t calculator_engine_numeric_job_alignment(void);
size_t calculator_engine_numeric_job_result_storage_offset(void);
/* Allocate caller-owned storage using the queried size/alignment. The engine
   and immutable NUL-terminated expression must remain valid until completion
   or cancellation. */
calc_status_t calculator_engine_solve_job_init(
                                      void *context, size_t context_size,
                                      uint32_t abi_version,
                                      calculator_engine_t *engine,
                                      const char *expression, char variable,
                                      double initial);
calc_status_t calculator_engine_solve_job_init_cw(
                                      void *context, size_t context_size,
                                      uint32_t abi_version,
                                      calculator_engine_t *engine,
                                      const char *expression, char variable,
                                      double initial);
calc_status_t calculator_engine_solve_job_init_cw_decimal_v1(
                                      void *context, size_t context_size,
                                      uint32_t abi_version,
                                      calculator_engine_t *engine,
                                      const char *expression, uint8_t variable,
                                      const calc_decimal_t *initial);
calc_status_t calculator_engine_solve_job_step(void *context,
                                               uint16_t iteration_budget,
                                               uint8_t *state);
calc_status_t calculator_engine_solve_job_cancel(void *context);
calc_status_t calculator_engine_solve_job_result(void *context,
                                                  uint8_t *state,
                                                  uint16_t *iterations,
                                                  calc_status_t *status,
                                                  double *root,
                                                  double *residual);
/* CW-only typed result; valid after successful completion and independent of
   the binary64 compatibility fields returned by solve_job_result. */
calc_status_t calculator_engine_solve_job_decimal_result(
    void *context, calc_decimal_t *root, calc_decimal_t *residual);
/* Read-only CW snapshot for a running or failed job; cancellation has no value. */
calc_status_t calculator_engine_solve_job_decimal_snapshot(
    void *context, calc_decimal_t *root, calc_decimal_t *residual);
size_t calculator_engine_integrate_job_size(void);
size_t calculator_engine_integrate_job_alignment(void);
/* Same caller-owned lifetime contract as SOLVE jobs. Integration step budget
   counts Gauss–Kronrod panels; the expression and engine stay immutable/live. */
calc_status_t calculator_engine_integrate_job_init(
                                      void *context, size_t context_size,
                                      uint32_t abi_version,
                                      calculator_engine_t *engine,
                                      const char *expression, double lower,
                                      double upper, double tolerance);
calc_status_t calculator_engine_integrate_job_init_cw(
                                      void *context, size_t context_size,
                                      uint32_t abi_version,
                                      calculator_engine_t *engine,
                                      const char *expression, double lower,
                                      double upper, double tolerance);
calc_status_t calculator_engine_integrate_job_init_cw_decimal(
                                      void *context, size_t context_size,
                                      uint32_t abi_version,
                                      calculator_engine_t *engine,
                                      const char *expression,
                                      const calc_decimal_t *lower,
                                      const calc_decimal_t *upper,
                                      double tolerance);
calc_status_t calculator_engine_integrate_job_step(void *context,
                                      uint16_t panel_budget, uint8_t *state);
calc_status_t calculator_engine_integrate_job_cancel(void *context);
calc_status_t calculator_engine_integrate_job_result(void *context,
                                      uint8_t *state, uint16_t *panels,
                                      calc_status_t *status, double *value);
calc_status_t calculator_engine_integrate_job_decimal_result(
                                      void *context, calc_decimal_t *value);
size_t calculator_engine_integrate_job_decimal_v1_size(void);
size_t calculator_engine_integrate_job_decimal_v1_alignment(void);
calc_status_t calculator_engine_integrate_job_init_cw_decimal_v1(
                                      void *context, size_t context_size,
                                      uint32_t abi_version,
                                      calculator_engine_t *engine,
                                      const char *expression,
                                      const calc_decimal_t *lower,
                                      const calc_decimal_t *upper,
                                      const calc_decimal_t *tolerance);
calc_status_t calculator_engine_integrate_job_step_cw_decimal_v1(
                                      void *context, uint16_t panel_budget,
                                      uint8_t *state);
calc_status_t calculator_engine_integrate_job_cancel_cw_decimal_v1(
                                      void *context);
calc_status_t calculator_engine_integrate_job_result_cw_decimal_v1(
                                      void *context, uint8_t *state,
                                      uint16_t *panels, calc_status_t *status,
                                      double *value);
calc_status_t calculator_engine_integrate_job_decimal_result_cw_v1(
                                      void *context, calc_decimal_t *value);
size_t calculator_engine_derivative_job_size(void);
size_t calculator_engine_derivative_job_alignment(void);
calc_status_t calculator_engine_derivative_job_init(
                                      void *context, size_t context_size,
                                      uint32_t abi_version,
                                      calculator_engine_t *engine,
                                      const char *expression, double x,
                                      double tolerance);
calc_status_t calculator_engine_derivative_job_init_cw(
                                      void *context, size_t context_size,
                                      uint32_t abi_version,
                                      calculator_engine_t *engine,
                                      const char *expression, double x,
                                      double tolerance);
size_t calculator_engine_derivative_job_decimal_v1_size(void);
size_t calculator_engine_derivative_job_decimal_v1_alignment(void);
/* CW Decimal x and positive Decimal tolerance >= 1e-22. */
calc_status_t calculator_engine_derivative_job_init_cw_decimal_v1(
                                      void *context, size_t context_size,
                                      uint32_t abi_version,
                                      calculator_engine_t *engine,
                                      const char *expression,
                                      const calc_decimal_t *x,
                                      const calc_decimal_t *tolerance);
calc_status_t calculator_engine_derivative_job_step_decimal_v1(
                                      void *context,
                                      uint8_t refinement_budget,
                                      uint8_t *state);
calc_status_t calculator_engine_derivative_job_cancel_decimal_v1(
                                      void *context);
calc_status_t calculator_engine_derivative_job_result_decimal_v1(
                                      void *context, uint8_t *state,
                                      uint8_t *refinements,
                                      calc_status_t *status, double *value);
calc_status_t calculator_engine_derivative_job_decimal_result_v1(
                                      void *context, calc_decimal_t *value);
calc_status_t calculator_engine_derivative_job_step(void *context,
                                      uint8_t refinement_budget, uint8_t *state);
calc_status_t calculator_engine_derivative_job_cancel(void *context);
calc_status_t calculator_engine_derivative_job_result(void *context,
                                      uint8_t *state, uint8_t *refinements,
                                      calc_status_t *status, double *value);
/* Bounded, cancelable summation/product evaluation; step budget counts terms. */
calc_status_t calculator_engine_sum_product_job_init_cw(
                                      void *context, size_t context_size,
                                      uint32_t abi_version,
                                      calculator_engine_t *engine,
                                      const char *expression, double lower,
                                      double upper, bool product);
calc_status_t calculator_engine_sum_product_job_step(void *context,
                                      uint16_t term_budget, uint8_t *state);
calc_status_t calculator_engine_sum_product_job_cancel(void *context);
calc_status_t calculator_engine_sum_product_job_result(void *context,
                                      uint8_t *state, uint64_t *iterations,
                                      calc_status_t *status, double *value);
calc_status_t calculator_engine_sum_product_job_decimal_result(
                                      void *context, calc_decimal_t *value);
calc_status_t calculator_engine_solve_equation(calculator_engine_t *engine,
                                               const char *equation,
                                               double initial,
                                               calc_equation_solution_t *solution);
calc_status_t calculator_engine_format_equation_solution(
    const calc_equation_solution_t *solution, calc_angle_t angle,
    char *text, size_t capacity);
calc_status_t calculator_engine_integrate(calculator_engine_t *engine, const char *expression,
                                          double lower, double upper, double *result);
calc_status_t calculator_engine_integrate_tolerance(calculator_engine_t *engine,
                                          const char *expression, double lower,
                                          double upper, double tolerance,
                                          double *result);
calc_status_t calculator_engine_derivative(calculator_engine_t *engine, const char *expression,
                                           double x, double *result);
calc_status_t calculator_engine_derivative_tolerance(calculator_engine_t *engine,
                                           const char *expression, double x,
                                           double tolerance, double *result);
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
/* CW Matrix-app decimal determinant; supports dimensions 1x1 through 4x4. */
calc_status_t calculator_matrix_determinant_decimal_cw_v1(
    const calc_matrix_t *matrix, calc_decimal_t *workspace,
    size_t workspace_count, calc_decimal_t *determinant);
calc_status_t calculator_matrix_inverse(const calc_matrix_t *matrix, calc_matrix_t *result);
calc_status_t calculator_matrix_identity(uint8_t size, calc_matrix_t *result);

/* Typed CW matrix service: all outputs remain untouched on failure. Compute's
   result may alias an input; import/export require disjoint source/destination.
   Workspace must be disjoint from inputs/results and contains
   at least CALC_DECIMAL_MATRIX_WORKSPACE_CELLS Decimal cells. Scale uses scalar;
   power uses a scalar integer in 0..99; other unary operations ignore it.
   Conversion to the legacy matrix ABI explicitly rounds to binary64. */
calc_status_t calculator_matrix_import_decimal_cw_v1(
    const calc_matrix_t *source, calc_decimal_matrix_v1_t *result);
calc_status_t calculator_matrix_export_decimal_cw_v1(
    const calc_decimal_matrix_v1_t *source, calc_matrix_t *result);
calc_status_t calculator_matrix_compute_decimal_cw_v1(
    const calc_decimal_matrix_v1_t *left,
    const calc_decimal_matrix_v1_t *right, const calc_decimal_t *scalar,
    uint8_t operation, calc_decimal_t *workspace, size_t workspace_count,
    calc_decimal_matrix_v1_t *result);
calc_status_t calculator_matrix_det_decimal_cw_v1(
    const calc_decimal_matrix_v1_t *matrix, calc_decimal_t *workspace,
    size_t workspace_count, calc_decimal_t *result);

/* Opaque, caller-owned matrix expression context. Evaluation reads engine
   variables without committing any state. Result kind: 0 Decimal, 1 matrix.
   The result view remains valid until this context is evaluated again or freed.
   Expressions are limited to 191 source bytes and 12 live operand slots. */
size_t calculator_matrix_expression_context_size_v1(void);
size_t calculator_matrix_expression_context_alignment_v1(void);
calc_status_t calculator_matrix_expression_eval_cw_v1(
    const calculator_engine_t *engine, const char *expression,
    void *context, size_t context_size, uint32_t abi_version,
    calc_error_info_t *error);
calc_status_t calculator_matrix_expression_result_v1(
    const void *context, size_t context_size,
    const calc_decimal_matrix_v1_t **matrix, calc_decimal_t *scalar,
    uint8_t *kind);

/* Optional, caller-owned compact MatA-D/MatAns state. CW clears it on power
   cycles; legacy engine/storage ABI remains unchanged. NULL/0 reads import a
   legacy matrix. Mutating operations require an initialized bank. */
size_t calculator_matrix_bank_context_size_v1(void);
size_t calculator_matrix_bank_context_alignment_v1(void);
calc_status_t calculator_matrix_bank_init_v1(void *bank, size_t size, uint32_t abi_version);
calc_status_t calculator_matrix_bank_get_v1(const void *bank, size_t size,
    const calculator_engine_t *engine, uint8_t slot, calc_decimal_matrix_v1_t *result);
calc_status_t calculator_matrix_bank_get_component_v1(const void *bank, size_t size,
    const calculator_engine_t *engine, uint8_t slot, uint8_t row, uint8_t column,
    calc_decimal_t *result);
calc_status_t calculator_matrix_bank_set_component_v1(void *bank, size_t size,
    calculator_engine_t *engine, uint8_t slot, uint8_t row, uint8_t column,
    const calc_decimal_t *value);
calc_status_t calculator_matrix_bank_commit_v1(void *bank, size_t size,
    calculator_engine_t *engine, uint8_t slot, const calc_decimal_matrix_v1_t *source);
calc_status_t calculator_matrix_bank_copy_v1(void *bank, size_t size,
    calculator_engine_t *engine, uint8_t source_slot, uint8_t destination_slot);
calc_status_t calculator_matrix_bank_clear_v1(void *bank, size_t size, uint8_t slot);
calc_status_t calculator_matrix_expression_eval_cw_v2(
    const calculator_engine_t *engine, const char *expression,
    const void *bank, size_t bank_size, void *context, size_t context_size,
    uint32_t abi_version, calc_error_info_t *error);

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
calc_status_t calculator_vector_dot_decimal_cw_v1(
    const calc_vector_t *left, const calc_vector_t *right,
    const calc_decimal_t *left_decimal, const calc_decimal_t *right_decimal,
    calc_decimal_t *workspace, size_t workspace_count, calc_decimal_t *result);
calc_status_t calculator_vector_magnitude_decimal_cw_v1(
    const calc_vector_t *vector, const calc_decimal_t *vector_decimal,
    calc_decimal_t *workspace, size_t workspace_count, calc_decimal_t *result);
/* operation: 0 add, 1 subtract; all results are typed Decimal components. */
calc_status_t calculator_vector_add_subtract_decimal_cw_v1(
    const calc_vector_t *left, const calc_vector_t *right,
    const calc_decimal_t *left_decimal, const calc_decimal_t *right_decimal,
    uint8_t operation, calc_decimal_t *workspace, size_t workspace_count,
    calc_decimal_t result[3]);
calc_status_t calculator_vector_scale_decimal_cw_v1(
    const calc_vector_t *vector, const calc_decimal_t *vector_decimal,
    const calc_decimal_t *scalar, calc_decimal_t *workspace,
    size_t workspace_count, calc_decimal_t result[3]);
calc_status_t calculator_vector_angle_decimal_cw_v1(
    const calc_vector_t *left, const calc_vector_t *right,
    const calc_decimal_t *left_decimal, const calc_decimal_t *right_decimal,
    calc_angle_t angle, calc_decimal_t *workspace, size_t workspace_count,
    calc_decimal_t *result);
calc_status_t calculator_vector_cross_decimal_cw_v1(
    const calc_vector_t *left, const calc_vector_t *right,
    const calc_decimal_t *left_decimal, const calc_decimal_t *right_decimal,
    calc_decimal_t *workspace, size_t workspace_count, calc_decimal_t result[3]);
calc_status_t calculator_vector_normalize_decimal_cw_v1(
    const calc_vector_t *vector, const calc_decimal_t *vector_decimal,
    calc_decimal_t *workspace, size_t workspace_count, calc_decimal_t result[3]);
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
/* CW form 0: A:B=X:D; form 1: A:B=C:X. All three known coefficients
   must be nonzero. Result is transactional and retains Decimal precision. */
calc_status_t calculator_ratio_solve_decimal_cw_v1(uint8_t form,
    const calc_decimal_t *a, const calc_decimal_t *b,
    const calc_decimal_t *known, calc_decimal_t *result);

#ifdef __cplusplus
}
#endif

#endif
