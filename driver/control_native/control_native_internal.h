/* ControlNative - flash-embedded native control-engineering extension.
 *
 * C11 UI layer. All rendering goes
 * through d991_native_api_t; all algorithms come from control_lib.
 * Chinese (UTF-8) labels live here in the UI layer, as required by the
 * control_lib contract (the library only emits ASCII tokens).
 */
#ifndef CONTROL_NATIVE_INTERNAL_H
#define CONTROL_NATIVE_INTERNAL_H

#include "d991_native_api.h"
#include "control_lib.h"
#include "calculator_ui_latex.h"

#define CN_SCREEN_W 192u
#define CN_SCREEN_H 64u
#define CN_LINE_H 15u
/* Solution body: a 9x9 glyph cell in a 10 px row (one pixel of gap).  The
 * formula lines keep their own measured pixel heights. */
#define CN_DOC_TEXT_H 10u
#define CN_DOC_BODY_H 63u
#define CN_DOC_TEXT_W 186u
#define CN_DOC_FONT CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII
#define CN_CLASS_COUNT 9
#define CN_COURSE_CLASS 7
#define CN_QUICK_CLASS 8
#define CN_CONCEPT_CLASS 9

#define CN_MAX_FIELDS 48
#define CN_FIELD_TEXT 32
#define CN_LIST_VALUES 16
#define CN_DOC_LINES 192
#define CN_DOC_LINE 96
/* Stack buffer for a generated LaTeX array source (13 rows x 8 columns of
 * six-significant-digit cells fit in well under this). */
#define CN_TABLE_SOURCE 1024u
/* doc_kind values: a stored text item, or a table generated on demand. */
#define CN_DOC_ITEM_TEXT 0u
#define CN_DOC_ITEM_TABLE 1u
#define CN_EVENT_QUEUE 16
#define CN_MAX_N 4   /* state-space order cap for the embedded wizard */
#define CN_MAX_EDGES 24
#define CN_MAX_PZ_ENTRIES 12

enum {
    CN_MODE_CLASS = 0,
    CN_MODE_TYPE,
    CN_MODE_FORM,
    CN_MODE_DOC,
    CN_MODE_HELP,
    CN_MODE_PLOT,
    CN_MODE_SOLVER,
    CN_MODE_CONCEPT_MENU
};

enum {
    CN_FIELD_NUM = 0,   /* one double                            */
    CN_FIELD_LIST,      /* '/'-separated doubles                 */
    CN_FIELD_CPLX,      /* '/'-separated re[:im] pairs           */
    CN_FIELD_CHOICE
};

/* Provenance of a wizard field, shown as a one-word tag on the form page so
 * a pre-filled placeholder is never mistaken for a quantity given in the
 * problem statement. */
enum {
    CN_TAG_NONE = 0,
    CN_TAG_GIVEN,       /* 原题给出                               */
    CN_TAG_MISSING,     /* 原题未给，预填仅为方便输入             */
    CN_TAG_TARGET,      /* 题目要求设计/反求的目标量              */
    CN_TAG_CHOICE,      /* 左右切换的选择项                       */
    CN_TAG_INPUT        /* 由使用者自行给定的输入                 */
};

typedef struct {
    const char *label;   /* Chinese short label                   */
    const char *hint;    /* Chinese meaning/unit hint (SHIFT)     */
    uint8_t kind;
} cn_field_def_t;

#define CN_FIELD_LABEL 20
#define CN_FIELD_HINT 32

typedef struct {
    char label[CN_FIELD_LABEL];
    char hint[CN_FIELD_HINT];
    uint8_t kind;
    uint8_t tag;
    char text[CN_FIELD_TEXT];
} cn_field_t;

typedef struct {
    double x, value; /* fixed cursor position and observation value */
    bool marker_available;
} cn_plot_observation_t;

typedef struct {
    int class_index;
    int type_index;
    int class_cursor;
    int type_cursor;
    int concept_cursor;
    int mode;
    cn_field_t fields[CN_MAX_FIELDS];
    int field_count;
    int field_cursor;
    int doc_top; /* document viewport offset, in pixels */
    int doc_count;
    bool doc_overflow;
    char doc[CN_DOC_LINES][CN_DOC_LINE];
    /* A Routh array is generated from ctx->routh when the page is laid out and
       drawn, so its 13x8 LaTeX source never has to fit the 96 byte line store.
       Everything else is stored text. */
    uint8_t doc_kind[CN_DOC_LINES];
    uint16_t doc_height[CN_DOC_LINES];
    uint16_t doc_width[CN_DOC_LINES];
    int help_page;
    bool help_visible;
    unsigned char events[CN_EVENT_QUEUE][2]; /* row, column  */
    unsigned char event_head, event_tail;
    int help_top;
    /* scratch results (kept in .bss so step() stays within the task stack) */
    union {
        clib_routh_result_t routh;
        struct {
            double constant[5], slope[5];
            int order;
        } parameter_routh;
    };
    clib_steady_result_t steady;
    clib_root_asymptotes_t asym;
    union {
        clib_eigen_result_t eigen;
        /* The root-locus document keeps its original endpoints for redraws. */
        struct {
            clib_cplx_t plot_poles[CN_MAX_PZ_ENTRIES], plot_zeros[CN_MAX_PZ_ENTRIES];
        };
    };
    /* Mason results, document layout and plot scratch are used in separate
       phases. The first plot slice initializes its own scratch. */
    union {
        clib_mason_result_t mason;
        struct {
            uint8_t plot_saved_frame[CN_SCREEN_W * CN_SCREEN_H / 8u];
            union {
                clib_root_workspace_t plot_root_workspace;
                struct {
                    cn_plot_observation_t observation;
                    clib_step_response_t step_response;
                    double previous_omega, previous_imag;
                    double real_crossings[3];
                    unsigned crossing_count;
                } sweep;
            };
        };
        struct {
            calculator_ui_latex_t formula;
            d991_lcd_t formula_lcd;
        } math;
    };
    char fmt_a[CN_DOC_LINE];
    char fmt_b[CN_DOC_LINE];
    const d991_native_api_t *api;
    bool dirty;
    bool field_fresh;
    bool plot_ready;
    int plot_nd, plot_dd;
    double plot_num[13], plot_den[13];
    double plot_lo, plot_hi, plot_span, plot_center, plot_omega;
    double plot_home_center, plot_home_span;
    double plot_omega_doc;   /* observation frequency the answer was built at */
    int plot_readout;        /* Bode view: magnitude, phase, Nyquist */
    bool plot_pan;          /* = switches trace / directional pan */
    bool plot_frame_saved;
    double plot_y_center;   /* Cartesian imaginary-axis viewport center */
    double plot_home_lo,plot_home_hi;
    double course_params[16], course_values[10], course_coeff[13];
    int plot_index, plot_oldx[2], plot_oldy[2];
    bool plot_valid[2];
    int plot_kind; /* 0 Nyquist, 1 step, 2 root locus, 3 frequency, 4 Bode asymptote */
    double bode_mag_center,bode_phase_center;
    double bode_mag_home,bode_phase_home;
    float plot_cart_span,plot_cart_home; /* Nyquist viewport kept across Bode */
    double step_y_center;
    int doc_x;
    int solver_method, solver_cursor;
    bool solver_result_ready;
    bool solver_target_fresh;
    bool solver_error;
    char solver_input[3][CN_FIELD_TEXT];
    double solver_value;
    uint8_t parameter_method[CN_MAX_FIELDS];
    double parameter_args[CN_MAX_FIELDS][3];
    int course_tool_origin; /* -1: guide/menu; otherwise originating Q index */
} cn_context_t;
/* Millisecond diagnostics, measured in the main context. Nested phases are
 * inclusive; the counters do not change scheduling or rendering semantics. */
enum { CN_PHASE_EVENT, CN_PHASE_DOCUMENT, CN_PHASE_LAYOUT, CN_PHASE_DRAW,
       CN_PHASE_BLIT, CN_PHASE_PRESENT, CN_PHASE_ROOT_SETUP,
       CN_PHASE_SAMPLES, CN_PHASE_COUNT };
uint32_t cn_profile_begin(const cn_context_t *ctx);
void cn_profile_end(const cn_context_t *ctx, unsigned phase, uint32_t start);
#if CLIB_MAX_PATHS == 16
_Static_assert(sizeof(cn_context_t) <= 40u*1024u,
    "control context must fit the 40 KiB extension pool beside the 8 KiB Native stack");
#endif

/* document builder entry point (control_native_doc.c) */
void cn_build_form(cn_context_t *ctx);
void cn_build_document(cn_context_t *ctx);
/* LaTeX source of the current Routh array, with the s-power labels in the
   first column, vertical separator and horizontal rules. Returns the length
   written, or 0 when the array does not fit `capacity'. */
unsigned cn_routh_array_source(const cn_context_t *ctx, char *buffer,
                               unsigned capacity);
unsigned cn_doc_array_source(const cn_context_t *ctx, uint8_t kind,
                             char *buffer, unsigned capacity);
void cn_course_range_document(cn_context_t *ctx, int question, double gain);
int cn_course_frequency_document(cn_context_t *ctx, int question, double omega);
void cn_course_general_form(cn_context_t *ctx);
bool cn_course_read_degrees(const cn_context_t *ctx, int *numerator, int *denominator);
bool cn_check_field(cn_context_t *ctx, int index);
int cn_structural_field_count(const cn_context_t *ctx);
const char *cn_menu_name(int chapter);
int cn_menu_count(int chapter);
const char *cn_menu_item_name(int chapter, int item);
bool cn_menu_is_concepts(int chapter, int item);
void cn_menu_select(cn_context_t *ctx);
const char *cn_type_name(int class_index, int type_index);
int cn_type_count(int class_index);
int cn_document_height(const cn_context_t *ctx);
void cn_layout_document(cn_context_t *ctx);
void cn_course_form(cn_context_t *ctx);
void cn_course_document(cn_context_t *ctx);
void cn_course_conversion_document(cn_context_t *ctx);
void cn_course_guide_document(cn_context_t *ctx);
void cn_course_calculate_document(cn_context_t *ctx);
void cn_course_plot(cn_context_t *ctx, d991_native_canvas_t *canvas);
void cn_analysis_plot(cn_context_t *ctx, d991_native_canvas_t *canvas);
void cn_plot_info(const cn_context_t *ctx, d991_native_canvas_t *canvas);
void cn_prepare_bode_example(cn_context_t *ctx);
double cn_bode_example_level(const cn_context_t *ctx, double omega);
void cn_bode_autofit(cn_context_t *ctx);
void cn_prepare_step(cn_context_t *ctx, double zeta, double wn);
int cn_plot_sample_count(const cn_context_t *ctx);
int cn_parameter_solve(int method, const double *args, double *value);
void cn_parameter_document(cn_context_t *ctx);
int cn_course_choice_count(const cn_context_t *ctx);
const char *cn_course_choice_label(const cn_context_t *ctx);
void cn_course_field(cn_context_t *ctx, const char *label, const char *hint,
                     int kind, const char *initial);
void cn_course_field_tag(cn_context_t *ctx, const char *label,
                         const char *hint, int kind, const char *initial,
                         int tag);
void cn_course_line(cn_context_t *ctx, const char *line);
void cn_course_number(cn_context_t *ctx, const char *label, double value);

/* shared tiny string helpers (freestanding) */
void cn_str_copy(char *dst, size_t cap, const char *src);
size_t cn_str_len(const char *s);

/* line appender used by the document builder */
typedef struct {
    char *buf;
    size_t cap;
    size_t pos;
} cn_sb_t;

void cn_sb_init(cn_sb_t *sb, char *buf, size_t cap);
void cn_sb_text(cn_sb_t *sb, const char *s);
void cn_sb_num(cn_sb_t *sb, double v);
void cn_sb_int(cn_sb_t *sb, long v);
void cn_sb_ch(cn_sb_t *sb, char c);

#endif /* CONTROL_NATIVE_INTERNAL_H */
