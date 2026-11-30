/* ControlNative - native control-engineering app entry point.
 *
 * Interaction contract:
 *  - MENU cancels (firmware), SHIFT+AC powers off (firmware).
 *  - Keys arrive as raw matrix events (row<<16 | col<<8 | pressed).
 *  - Arrows repeat at firmware level.
 *  - SHIFT opens/cycles context help pages.
 */
#include "control_native_internal.h"
#include "d991_plot_nav.h"
#include "d991_power_policy.h"
#include "d991_typeset.h"
#include "d991_course_guide.h"
#include "d991_lcd_diff.h"
#include "calculator_ui_math_text.h"
#include "calculator_ui_text_engine.h"
#include "calculator_ui_zh_font.h"
#include "calculator_ui_zh9_font.h"
#include <string.h> /* firmware provides memset/memcpy via newlib */
#include <stdlib.h>
#include <math.h>
static void (*work_hook)(void);
void d991_control_set_work_hook(void (*hook)(void)) { work_hook = hook; }
uint32_t d991_debug_control_phase_last_ms[CN_PHASE_COUNT];
uint32_t d991_debug_control_phase_max_ms[CN_PHASE_COUNT];
uint32_t cn_profile_begin(const cn_context_t *ctx)
{
    return ctx->api != NULL && ctx->api->millis != NULL ?
        ctx->api->millis(ctx->api->context) : 0u;
}
void cn_profile_end(const cn_context_t *ctx, unsigned phase, uint32_t start)
{
    uint32_t elapsed = cn_profile_begin(ctx) - start;
    if (phase >= CN_PHASE_COUNT) return;
    d991_debug_control_phase_last_ms[phase] = elapsed;
    if (elapsed > d991_debug_control_phase_max_ms[phase])
        d991_debug_control_phase_max_ms[phase] = elapsed;
}
#ifdef D991_QEMU_BOARD
#include "qemu_trace.h"

static void publish_control_state(const cn_context_t *ctx)
{
    _Static_assert(CN_MAX_FIELDS == D991_SIM_CONTROL_FIELDS &&
                   CN_FIELD_LABEL == D991_SIM_CONTROL_LABEL &&
                   CN_FIELD_TEXT == D991_SIM_CONTROL_VALUE,
                   "QEMU field sizes must match the control form");
    d991_qemu_control_active = true;
    d991_qemu_control_state.mode = ctx->mode;
    d991_qemu_control_state.class_index = ctx->class_index;
    d991_qemu_control_state.type_index = ctx->type_index;
    d991_qemu_control_state.type_cursor = ctx->mode == CN_MODE_CONCEPT_MENU ?
        ctx->concept_cursor : ctx->type_cursor;
    d991_qemu_control_state.field_cursor = ctx->field_cursor;
    d991_qemu_control_state.doc_top = ctx->doc_top;
    d991_qemu_control_state.doc_count = ctx->doc_count;
    d991_qemu_control_state.field_count = (size_t)ctx->field_count;
    for (size_t i = 0u; i < (size_t)ctx->field_count; ++i) {
        memcpy(d991_qemu_control_state.fields[i].label, ctx->fields[i].label, CN_FIELD_LABEL);
        memcpy(d991_qemu_control_state.fields[i].value, ctx->fields[i].text, CN_FIELD_TEXT);
    }
}
#endif

/* ------------------------------------------------------------------ */
/* NOTE: In the F407 firmware build the freestanding memcpy/memset/     */
/* __errno stubs from the original standalone image are intentionally   */
/* removed.  The firmware links newlib (libc/libm), which already       */
/* provides these symbols; redefining them would trigger duplicate-      */
/* symbol link errors.  control_native relies only on the standard      */
/* library, which is available in this environment.                     */
/* ------------------------------------------------------------------ */

/* ------------------------------------------------------------------ */
/* key codes (calculator matrix, matches the firmware extension feed) */
/* ------------------------------------------------------------------ */

enum {
    CN_KEY_UP = 0, CN_KEY_DOWN, CN_KEY_LEFT, CN_KEY_RIGHT, CN_KEY_EXE,
    CN_KEY_AC, CN_KEY_DEL, CN_KEY_SHIFT, CN_KEY_CHAR, CN_KEY_SOLVE, CN_KEY_NONE
};
_Static_assert(CN_KEY_UP==0&&CN_KEY_RIGHT==3&&CN_KEY_EXE==4&&CN_KEY_SHIFT==7&&CN_KEY_CHAR==8,
    "Rust plot navigation logical-key ABI");

static int decode_key(uint8_t row, uint8_t column, char *out)
{
    *out = '\0';
    if (row == 0u && column == 3u) return CN_KEY_UP;
    if (row == 1u && column == 2u) return CN_KEY_DOWN;
    if (row == 0u && column == 2u) return CN_KEY_LEFT;
    if (row == 1u && column == 3u) return CN_KEY_RIGHT;
    if (row == 8u && column == 4u) return CN_KEY_EXE;
    if (row == 1u && column == 1u) return CN_KEY_SOLVE;
    if (row == 5u && column == 4u) return CN_KEY_AC;
    if (row == 5u && column == 3u) return CN_KEY_DEL;
    if (row == 0u && column == 0u) return CN_KEY_SHIFT;
    if (row >= 5u && row <= 7u && column < 3u) {
        /* row5: 7 8 9, row6: 4 5 6, row7: 1 2 3 */
        /* rows 5/6/7 are 7-9 / 4-6 / 1-3: row base 7/4/1 plus column. */
        int digit = (int)(7u - (row - 5u) * 3u) + (int)column;
        *out = (char)('0' + digit);
        return CN_KEY_CHAR;
    }
    if (row == 8u && column == 0u) { *out = '0'; return CN_KEY_CHAR; }
    if (row == 8u && column == 1u) { *out = '.'; return CN_KEY_CHAR; }
    if (row == 8u && column == 2u) { *out = 'e'; return CN_KEY_CHAR; }
    if (row == 7u && column == 3u) { *out = '+'; return CN_KEY_CHAR; }
    if (row == 7u && column == 4u) { *out = '-'; return CN_KEY_CHAR; }
    if (row == 6u && column == 3u) { *out = '/'; return CN_KEY_CHAR; }
    if (row == 6u && column == 4u) { *out = ':'; return CN_KEY_CHAR; }
    if (row == 3u && column == 0u) { *out = '-'; return CN_KEY_CHAR; }
    return CN_KEY_NONE;
}

/* ------------------------------------------------------------------ */
/* context and descriptor                                              */
/* ------------------------------------------------------------------ */

/* The per-instance context (trimmed firmware: below 40 KiB) is NOT a static
 * here: in the firmware the native runtime allocates it at launch via
 * extension_allocate() and frees it on shutdown via extension_release(),
 * exactly like the legacy ROM-resident DOOM native extension.  Keeping it
 * out of .bss preserves the firmware SRAM budget. */
static d991_native_descriptor_t descriptor;

/* ------------------------------------------------------------------ */
/* help pages                                                          */
/* ------------------------------------------------------------------ */

static const char *const help_pages[] = {
    "上下选择或滚动，等号确认。DEL删除末位。AC返回上级。"
    "乘号输入分隔符/，除号输入虚部分隔符:，科学记数键输入e。",
    "多项式按升幂输入，10/0/1表示10+s²。劳斯系数逐项输入，标签标明幂次。"
    "复数用实部:虚部，如-0.5:0.866。上下浏览帮助，SHIFT切换帮助页。",
    "结果上下滚动过程，左右移动长公式，加减整页。等号看图，AC返回参数。"
    "参数页CALC先求未知量，确认后填回。图中上下连续缩放，DEL复位。"
};

/* ------------------------------------------------------------------ */
/* rendering                                                           */
/* ------------------------------------------------------------------ */

/* Two Han faces share this renderer: the 12x12 subset on menus, help pages and
 * the plot HUD, and a native 9x9 face on the two pages the user reads
 * character by character (parameter input and the worked solution).  The face
 * belongs to the page, so it is derived from the mode -- never from a global
 * switch -- and every measurement uses the same face as the drawing. */
static bool page_uses_small_face(const cn_context_t *ctx)
{
    return ctx->mode == CN_MODE_FORM || ctx->mode == CN_MODE_DOC ||
           ctx->mode == CN_MODE_SOLVER;
}

static uint8_t page_cell_height(const cn_context_t *ctx)
{
    return page_uses_small_face(ctx) ? CALCULATOR_UI_ZH9_HEIGHT : 12u;
}

static const calculator_ui_font_provider_t *page_font(const cn_context_t *ctx)
{
    return page_uses_small_face(ctx) ? calculator_ui_builtin_zh9_font()
                                     : calculator_ui_builtin_zh_font();
}

/* Both faces hang from the top of their glyph cell, so a smaller face keeps
 * the 15 px row grid and only its ink shrinks: menu, form and solver rows
 * stay on the same baselines and the layout does not drift. */
static int page_row_baseline(const cn_context_t *ctx, int row)
{
    return (int)(2u + page_cell_height(ctx) + CN_LINE_H * row);
}

/* Small-face pages render into the context's own LCD and are blitted once per
 * frame.  That is how the text engine gets a per-page font without widening
 * the native canvas ABI; the 12x12 pages keep drawing through canvas_text. */
static void page_draw(cn_context_t *ctx, int x, int baseline, const char *s)
{
    if (!page_uses_small_face(ctx)) {
        (void)ctx->api->canvas_text(ctx->api->context, (int16_t)x,
                                    (int16_t)baseline, s, cn_str_len(s), true);
        return;
    }
    calculator_ui_text_draw_clipped(&ctx->math.formula_lcd, (int16_t)x,
                                    (int16_t)baseline, s,
                                    page_font(ctx),
                                    CALCULATOR_UI_TEXT_FONT_AUTO, true, true);
}

static void page_blit(cn_context_t *ctx, d991_native_canvas_t *canvas)
{
    const d991_lcd_t *lcd = &ctx->math.formula_lcd;
    d991_ui_lcd_or(canvas->pixels,canvas->stride,lcd->framebuffer);
}

/* Use the same font metrics and UTF-8 boundaries as the native canvas.
 * No line is shortened merely to fit a byte budget or a pixel boundary.
 * A `$...$` math run is atomic: breaking inside it would split the delimiters
 * across rows and turn one formula into two broken half-lines.  A run wider
 * than the column is kept whole and panned with doc_x instead of vanishing. */
static size_t line_fragment(calculator_ui_latex_t *math, const char *s,
                            const calculator_ui_font_provider_t *font,
                            char *line, size_t cap, unsigned width)
{
    return d991_ts_fragment_line(s,font,CALCULATOR_UI_TEXT_FONT_AUTO,1u,
                                 math,line,cap,(uint16_t)width);
}

static void draw_text(cn_context_t *ctx, int row, const char *s)
{
    page_draw(ctx, 2, page_row_baseline(ctx, row), s);
}

static void draw_text_at(cn_context_t *ctx, int row, int x, const char *s)
{
    if (x < 0) x = 0;
    if (x >= (int)CN_SCREEN_W) return;
    page_draw(ctx, x, page_row_baseline(ctx, row), s);
}

/* Right-align a short badge on a text row.  Skipped when it would overlap the
 * row content, so the label always wins and no glyph is pushed off screen. */
static void draw_text_right(cn_context_t *ctx, int row, const char *s,
                            unsigned left_limit)
{
    calculator_ui_text_metrics_t metrics;
    int x;
    if (!calculator_ui_text_measure(s, page_font(ctx),
            CALCULATOR_UI_TEXT_FONT_AUTO, true, &metrics)) return;
    x = (int)CN_SCREEN_W - 2 - (int)metrics.width;
    if (x < 0 || (unsigned)x < left_limit) return;
    draw_text_at(ctx, row, x, s);
}

static unsigned text_width_px(cn_context_t *ctx, const char *s)
{
    return calculator_ui_math_text_width(s, page_font(ctx),
        CALCULATOR_UI_TEXT_FONT_AUTO, true, &ctx->math.formula);
}

static const char *field_tag_text(int tag)
{
    switch (tag) {
    case CN_TAG_GIVEN: return "已知";
    case CN_TAG_MISSING: return "未给";
    case CN_TAG_TARGET: return "目标";
    case CN_TAG_CHOICE: return "选择";
    case CN_TAG_INPUT: return "输入";
    default: return "";
    }
}

static int wrapped_lines(calculator_ui_latex_t *math, const char *text,
                          const calculator_ui_font_provider_t *font,
                          cn_context_t *ctx, int start, int screen_row,
                          int rows)
{
    char line[CN_DOC_LINE];
    int count = 0;
    do {
        size_t bytes = line_fragment(math, text, font, line, sizeof(line),
                                     CN_SCREEN_W - 4u);
        if (ctx != NULL && count >= start && count < start + rows)
            draw_text(ctx, screen_row + count - start, line);
        ++count;
        text += bytes;
        if (bytes == 0u) break;
    } while (*text != '\0');
    return count;
}

int cn_document_height(const cn_context_t *ctx)
{
    int i, count = 0;
    for (i = 0; i < ctx->doc_count; ++i)
        count += ctx->doc_height[i];
    return count;
}

/* One wrapped solution line occupies its own ink box, floored at the 10 px
 * row.  The box is measured with the same layout the renderer uses, so inline
 * math (fractions, raised scripts, arrays) and superscripts in plain text both
 * claim exactly the rows they paint: nothing overlaps the row above and no row
 * is left half empty. */
static uint16_t text_line_metrics_with_width(calculator_ui_latex_t *math,
                                  const char *line, int *ascent, uint16_t *width)
{
    calculator_ui_math_text_metrics_t metrics;
    int height;
    if (!calculator_ui_math_text_measure(line,
            calculator_ui_builtin_zh9_font(), CALCULATOR_UI_TEXT_FONT_AUTO,
            true, math, &metrics)) {
        *ascent = 8;
        if (width != NULL) *width = 0;
        return (uint16_t)CN_DOC_TEXT_H;
    }
    *ascent = -(int)metrics.top;
    if (width != NULL) *width = metrics.width;
    height = (int)metrics.bottom - (int)metrics.top + 2; /* ink + one blank row */
    if (height < (int)CN_DOC_TEXT_H) height = (int)CN_DOC_TEXT_H;
    return (uint16_t)height;
}

static uint16_t text_line_metrics(calculator_ui_latex_t *math,
                                  const char *line, int *ascent)
{
    return text_line_metrics_with_width(math,line,ascent,NULL);
}

/* Total height of one solution item, and the widest wrapped line for the
 * horizontal pan limit. */
static uint16_t document_text_metrics(calculator_ui_latex_t *math,
                                      const char *s, uint16_t *width)
{
    char line[CN_DOC_LINE];
    uint16_t height = 0u;
    if (width != NULL) *width = 0u;
    do {
        int ascent;
        uint16_t line_width;
        size_t bytes = line_fragment(math, s, calculator_ui_builtin_zh9_font(),
                                     line, sizeof(line), CN_DOC_TEXT_W);
        height = (uint16_t)(height + text_line_metrics_with_width(math, line, &ascent,&line_width));
        if (width != NULL) {
            if (line_width > *width) *width = line_width;
        }
        s += bytes;
        if (!bytes) break;
    } while (*s);
    return height;
}

static void layout_document(cn_context_t *ctx)
{
    int i;
    for (i=0;i<ctx->doc_count;++i) {
        ctx->doc_width[i]=0;
        if(cn_rust_course_figure_height(ctx->doc_kind[i])) {
            ctx->doc_height[i]=cn_rust_course_figure_height(ctx->doc_kind[i]);
            ctx->doc_width[i]=186;continue;
        }
        if (ctx->doc_kind[i] != CN_DOC_ITEM_TEXT) {
            char source[CN_TABLE_SOURCE];
            int ascent;
            if (cn_doc_array_source(ctx, ctx->doc_kind[i], source, sizeof(source)) == 0u) {
                ctx->doc_height[i] = 0u;
                continue;
            }
            ctx->doc_height[i] = text_line_metrics_with_width(&ctx->math.formula, source,
                &ascent,&ctx->doc_width[i]);
            continue;
        }
        ctx->doc_height[i]=document_text_metrics(&ctx->math.formula,ctx->doc[i],
                                                 &ctx->doc_width[i]);
    }
}

void cn_layout_document(cn_context_t *ctx)
{
    uint32_t start = cn_profile_begin(ctx);
    layout_document(ctx);
    cn_profile_end(ctx,CN_PHASE_LAYOUT,start);
}

static void draw_menu_item(cn_context_t *ctx, int row, const char *name,
                            bool selected)
{
    char line[CN_DOC_LINE];
    cn_sb_t sb;
    cn_sb_init(&sb, line, sizeof(line));
    cn_sb_text(&sb, selected ? ">" : " ");
    while (*name != '\0' && *name != '|') cn_sb_ch(&sb, *name++);
    draw_text(ctx, row, line);
}

static void render_class_menu(cn_context_t *ctx)
{
    char line[CN_DOC_LINE];
    int top = ctx->class_cursor >= 3 ? ctx->class_cursor - 2 : 0;
    int i;
    cn_sb_t sb;
    cn_sb_init(&sb, line, sizeof(line));
    cn_sb_text(&sb, "控制工程 ");
    cn_sb_int(&sb, ctx->class_cursor + 1);
    cn_sb_text(&sb, "/");
    cn_sb_int(&sb, CN_CLASS_COUNT);
    draw_text(ctx, 0, line);
    for (i = 0; i < 3 && top + i < CN_CLASS_COUNT; ++i)
        draw_menu_item(ctx, i + 1, cn_menu_name(top + i),
                         top + i == ctx->class_cursor);
}

static void render_type_menu(cn_context_t *ctx)
{
    bool concepts = ctx->mode == CN_MODE_CONCEPT_MENU;
    int count = concepts ? cn_rust_concept_count() : cn_menu_count(ctx->class_cursor);
    int cursor = concepts ? ctx->concept_cursor : ctx->type_cursor;
    int top = cursor >= 3 ? cursor - 2 : 0;
    int i;
    draw_text(ctx, 0, concepts ? "概念题" : cn_menu_name(ctx->class_cursor));
    for (i = 0; i < 3 && top + i < count; ++i) {
        int index = top + i;
        const char *name = concepts ? cn_rust_concept_title(index) :
            cn_menu_item_name(ctx->class_cursor, index);
        draw_menu_item(ctx, i + 1, name, index == cursor);
    }
}

static int form_choice_count(const cn_context_t *ctx)
{
    if(ctx->class_index==CN_COURSE_CLASS)return cn_course_choice_count(ctx);
    if(ctx->class_index==2&&((ctx->type_index==0&&ctx->field_cursor==2)||
        (ctx->type_index==2&&ctx->field_cursor==5)))return 3;
    return 2;
}

static const char *form_choice_label(const cn_context_t *ctx)
{
    int v=atoi(ctx->fields[ctx->field_cursor].text);
    static const char *const signals[]={"阶跃 r(t)=A","斜坡 r(t)=At","抛物线 r(t)=At²/2"};
    if(ctx->class_index==CN_COURSE_CLASS)return cn_course_choice_label(ctx);
    if(ctx->class_index==2) {
        if(ctx->field_cursor==4)return v==0?"跟踪误差 e=r-y":"比较点误差 e=r-Hy";
        if(ctx->type_index==3)return v==0?"正向叠加在对象输入端":"正向叠加在对象输出端";
        return v>=0&&v<3?signals[v]:"请选择有效信号";
    }
    return v==0?"从指定极点出射":"向指定零点入射";
}

/* Preview the polynomial currently being copied, on the spare hint row.
 * Long polynomials retain the explicit per-power hint rather than clip. */
static bool render_course_polynomial(cn_context_t *ctx)
{
    double a[13];
    char poly[CN_DOC_LINE], source[CN_DOC_LINE], *end;
    cn_sb_t sb;
    calculator_ui_math_text_metrics_t m;
    int n, first, degree, i;
    bool numerator;
    bool frequency=ctx->class_index==CN_COURSE_CLASS&&ctx->type_index==18&&ctx->field_cursor<2;
    bool l0=ctx->class_index==CN_COURSE_CLASS&&ctx->type_index==5&&
        ctx->course_tool_origin==5&&ctx->field_cursor<2;
    bool steady=ctx->class_index==2&&ctx->type_index==1&&
        (ctx->course_tool_origin==3||ctx->course_tool_origin==4||ctx->course_tool_origin==6||
         ctx->course_tool_origin==7||ctx->course_tool_origin==8)&&ctx->field_cursor<2;
    if(frequency||l0||steady){
        const char *p=ctx->fields[ctx->field_cursor].text;
        int count=0;
        while(*p&&count<13){
            a[count]=strtod(p,&end);
            if(end==p||!isfinite(a[count]))return false;
            ++count;p=end;
            if(*p){if(*p!='/')return false;++p;if(!*p)return false;}
        }
        if(*p||count==0)return false;
        degree=count-1;
        while(degree>0&&a[degree]==0.0)--degree;
        clib_fmt_poly_asc(poly,sizeof(poly),a,degree);
        if(strlen(poly)>60)return false;
        cn_sb_init(&sb,source,sizeof(source));
        if(l0)cn_sb_text(&sb,ctx->field_cursor==0?"$N_0(s)=" : "$D_0(s)=");
        else cn_sb_text(&sb,ctx->field_cursor==0?"$N(s)=" : "$D(s)=");
        for(i=0;poly[i];++i){
            cn_sb_ch(&sb,poly[i]);
            if(poly[i]=='^'){
                cn_sb_ch(&sb,'{');
                while(poly[i+1]>='0'&&poly[i+1]<='9')cn_sb_ch(&sb,poly[++i]);
                cn_sb_ch(&sb,'}');
            }
        }
        cn_sb_ch(&sb,'$');
        if(!calculator_ui_math_text_measure(source,page_font(ctx),CALCULATOR_UI_TEXT_FONT_AUTO,
            true,&ctx->math.formula,&m)||m.width>186)return false;
        if(ctx->course_tool_origin>=0){
            const char *hint=ctx->fields[ctx->field_cursor].hint;
            /* A long polynomial preview must not hide the entry convention. */
            if((unsigned)m.width+text_width_px(ctx,hint)+8u>=188u)return false;
            page_draw(ctx,(int)(m.width+8u),(int16_t)page_row_baseline(ctx,3),hint);
        }
        calculator_ui_math_text_draw(&ctx->math.formula_lcd,2,(int16_t)page_row_baseline(ctx,3),
            source,page_font(ctx),CALCULATOR_UI_TEXT_FONT_AUTO,true,&ctx->math.formula,true);
        return true;
    }
    if(ctx->class_index!=CN_COURSE_CLASS||ctx->type_index!=19||ctx->field_cursor<2)return false;
    int denominator_degree;
    if (!cn_course_read_degrees(ctx, &n, &denominator_degree)) return false;
    numerator=ctx->field_cursor<3+n;
    degree=numerator?n:denominator_degree;
    first=numerator?2:3+n;
    if(first+degree>=ctx->field_count)return false;
    for(i=0;i<=degree;++i){
        a[i]=strtod(ctx->fields[first+i].text,&end);
        if(end==ctx->fields[first+i].text||*end||!isfinite(a[i]))return false;
    }
    clib_fmt_poly_desc(poly,sizeof(poly),a,degree);
    if(strlen(poly)>60)return false;
    cn_sb_init(&sb,source,sizeof(source));
    cn_sb_text(&sb,numerator?"$N(s)=":"$D(s)=");
    for(i=0;poly[i];++i){
        cn_sb_ch(&sb,poly[i]);
        if(poly[i]=='^'){
            cn_sb_ch(&sb,'{');
            while(poly[i+1]>='0'&&poly[i+1]<='9')cn_sb_ch(&sb,poly[++i]);
            cn_sb_ch(&sb,'}');
        }
    }
    cn_sb_ch(&sb,'$');
    if(!calculator_ui_math_text_measure(source,page_font(ctx),CALCULATOR_UI_TEXT_FONT_AUTO,
        true,&ctx->math.formula,&m)||m.width>186)return false;
    calculator_ui_math_text_draw(&ctx->math.formula_lcd,2,(int16_t)page_row_baseline(ctx,3),
        source,page_font(ctx),CALCULATOR_UI_TEXT_FONT_AUTO,true,&ctx->math.formula,true);
    return true;
}

static void draw_form_progress(cn_context_t *ctx, int row, int cursor, const char *label)
{
    char progress[16];
    cn_sb_t sb;
    cn_sb_init(&sb, progress, sizeof(progress));
    cn_sb_int(&sb, cursor + 1);
    cn_sb_ch(&sb, '/');
    cn_sb_int(&sb, ctx->field_count);
    draw_text_right(ctx, row, progress, text_width_px(ctx, label) + 8u);
}

static void render_form(cn_context_t *ctx)
{
    char line[CN_DOC_LINE];
    cn_sb_t sb;
    const cn_field_t *field;
    {
        /* Course pages lead with the question title; the tag on the label row
         * separates values given in the statement from placeholders supplied
         * only to start editing.  The field counter sits at the right edge so
         * the label keeps the full left column. */
        const char *name = cn_type_name(ctx->class_index, ctx->type_index);
        if(ctx->course_tool_origin>=0){
            switch(ctx->course_tool_origin+1){
            case 2:name="Q02 单自由度机械模型";break;
            case 6:name="Q06 单位反馈增益设计";break;
            case 4:name="Q04 误差系数";break;
            case 5:name="Q05 斜坡误差";break;
            case 7:name="Q07 复合输入误差";break;
            case 8:name="Q08 惯性环节误差";break;
            case 9:name="Q09 组合输入误差";break;
            case 10:name="Q10 任意频率响应";break;
            case 11:name="Q11 串联惯性响应";break;
            case 12:name="Q12 近似Bode核对";break;
            case 13:name="Q13 含K稳定范围";break;
            case 14:name="Q14 已平移模型";break;
            case 15:name="Q15 标准二阶系数";break;
            case 16:name="Q16 阻尼比增益设计";break;
            case 17:name="Q17 固有频率增益设计";break;
            default:break;
            }
        }
        size_t length = 0u;
        while (name[length] != '\0' && name[length] != '|' &&
               length + 1u < sizeof(line)) ++length;
        memcpy(line, name, length);
        line[length] = '\0';
        if (ctx->field_count <= 0) {
            draw_text(ctx, 0, line);
            draw_text(ctx, 1, "本题无数值输入");
            draw_text(ctx, 2, "等号查看解答");
            return;
        }
        {
            int cursor = ctx->field_cursor < ctx->field_count
                ? ctx->field_cursor : 0;
            field = &ctx->fields[cursor];
            draw_text(ctx, 0, line);
            cn_sb_init(&sb, line, sizeof(line));
            if (field->tag != CN_TAG_NONE) {
                cn_sb_text(&sb, field_tag_text(field->tag));
                cn_sb_ch(&sb, ' ');
            }
            cn_sb_text(&sb, field->label);
            draw_text(ctx, 1, line);
            draw_form_progress(ctx, 1, cursor, line);
        }
        if (field->kind == CN_FIELD_CHOICE) {
            draw_text(ctx, 2, form_choice_label(ctx));
            draw_text(ctx, 3, "左右切换，等号确认");
            return;
        }
        cn_sb_init(&sb, line, sizeof(line));
        cn_sb_text(&sb, field->text);
        cn_sb_ch(&sb, '_');
        if (wrapped_lines(&ctx->math.formula, line, page_font(ctx), ctx, 0, 2, 2) == 1) {
            if (ctx->course_tool_origin >= 0) {
                draw_text_right(ctx,2,ctx->field_cursor+1<ctx->field_count?"=下一项":"=计算",
                                text_width_px(ctx,line)+8u);
                if (!render_course_polynomial(ctx)) draw_text(ctx, 3, field->hint);
            }
            else if(!render_course_polynomial(ctx))
                (void)wrapped_lines(&ctx->math.formula, field->hint, page_font(ctx), ctx, 0, 3, 1);
        }
        return;
    }
}

static void draw_course_figure(cn_context_t *ctx,uint8_t kind,int top)
{
    d991_lcd_t *lcd=&ctx->math.formula_lcd;
    calculator_ui_surface_t surface=calculator_ui_surface_lcd(lcd);
    surface.clip=calculator_ui_rect(0,0,190,CN_DOC_BODY_H);
    for(uint32_t index=0;index<64;++index) {
        int16_t p[4];const char *label=NULL;
        uint8_t op=cn_rust_course_figure_op(kind,index,p,&label);
        if(!op)break;
        int y=top+p[1];
        if(op==1)calculator_ui_surface_line(&surface,p[0],y,p[2],top+p[3],true);
        else if(op==2) {
            calculator_ui_surface_line(&surface,p[0],y,p[0]+p[2],y,true);
            calculator_ui_surface_line(&surface,p[0],y,p[0],y+p[3],true);
            calculator_ui_surface_line(&surface,p[0]+p[2],y,p[0]+p[2],y+p[3],true);
            calculator_ui_surface_line(&surface,p[0],y+p[3],p[0]+p[2],y+p[3],true);
        } else if(op==3)calculator_ui_text_draw_region(lcd,p[0],(int16_t)y,label,
            calculator_ui_builtin_zh9_font(),CALCULATOR_UI_TEXT_FONT_AUTO,false,true,0,0,190,CN_DOC_BODY_H);
        else if(op==4) {
            calculator_ui_text_run_t run={label,calculator_ui_builtin_zh9_font(),
                CALCULATOR_UI_TEXT_FONT_AUTO,0};
            (void)calculator_ui_view_labels(lcd,calculator_ui_rect(p[0],(int16_t)y,
                (uint16_t)p[2],(uint16_t)p[3]),&run,1,1,true);
        }
    }
}

static void render_doc(cn_context_t *ctx)
{
    int i, top = -ctx->doc_top;
    unsigned y;
    d991_lcd_t *lcd = &ctx->math.formula_lcd;
    for (i = 0; i < ctx->doc_count; ++i) {
        if(cn_rust_course_figure_height(ctx->doc_kind[i])) {
            if(top+ctx->doc_height[i]>0 && top<(int)CN_DOC_BODY_H)
                draw_course_figure(ctx,ctx->doc_kind[i],top);
            top+=ctx->doc_height[i];continue;
        }
        if (top + ctx->doc_height[i] > 0 && top < (int)CN_DOC_BODY_H) {
            const char *s = ctx->doc[i];
            char source[CN_TABLE_SOURCE];
            bool wrapped = ctx->doc_kind[i] == CN_DOC_ITEM_TEXT;
            if (!wrapped) {
                if (cn_doc_array_source(ctx, ctx->doc_kind[i], source, sizeof(source)) == 0u) {
                    top += ctx->doc_height[i];
                    continue;
                }
                s = source;
            }
            int line_top = top;
            do {
                char line[CN_DOC_LINE];
                const char *text = line;
                int ascent;
                uint16_t line_height;
                size_t bytes;
                if (wrapped) {
                    bytes = line_fragment(&ctx->math.formula, s,
                        calculator_ui_builtin_zh9_font(), line, sizeof(line),
                        CN_DOC_TEXT_W);
                } else {
                    /* A table is one indivisible item: never wrapped. */
                    bytes = strlen(s);
                    text = s;
                }
                line_height = text_line_metrics(&ctx->math.formula, text, &ascent);
                /* A row taller than the viewport is an oversized array: show it
                   clipped from the viewport top so scrolling can reveal the
                   rest, instead of hiding it until it fits. */
                if ((line_height <= (uint16_t)CN_DOC_BODY_H &&
                     line_top >= 0 &&
                     line_top + (int)line_height <= (int)CN_DOC_BODY_H) ||
                    (line_height > (uint16_t)CN_DOC_BODY_H &&
                     line_top < (int)CN_DOC_BODY_H &&
                     line_top + (int)line_height > 0))
                    calculator_ui_math_text_draw(lcd,
                        (int16_t)(2 - ctx->doc_x),
                        (int16_t)(line_top + ascent), text,
                        calculator_ui_builtin_zh9_font(),
                        CALCULATOR_UI_TEXT_FONT_AUTO, true,
                        &ctx->math.formula, true);
                line_top += (int)line_height;
                s += bytes;
                if (!bytes) break;
            } while (*s);
        }
        top += ctx->doc_height[i];
        if (top >= (int)CN_DOC_BODY_H) break;
    }
    /* No permanent footer: only a two-pixel vertical position indicator. */
    for(y=0;y<CN_DOC_BODY_H;++y) {
        (void)d991_lcd_set_graphics_pixel(lcd,190,(uint8_t)y,false);
        (void)d991_lcd_set_graphics_pixel(lcd,191,(uint8_t)y,false);
    }
    {
        int height=cn_document_height(ctx);
        if(height>(int)CN_DOC_BODY_H) {
            int thumb=(int)(CN_DOC_BODY_H*CN_DOC_BODY_H)/(height);
            int pos;
            if(thumb<4)thumb=4;
            pos=ctx->doc_top*((int)CN_DOC_BODY_H-thumb)/(height-(int)CN_DOC_BODY_H);
            if(pos<0)pos=0;
            if(pos>(int)CN_DOC_BODY_H-thumb)pos=(int)CN_DOC_BODY_H-thumb;
            for(i=0;i<thumb;++i) {
                (void)d991_lcd_set_graphics_pixel(lcd,190,(uint8_t)(pos+i),true);
                (void)d991_lcd_set_graphics_pixel(lcd,191,(uint8_t)(pos+i),true);
            }
        }
    }
}

static int document_max_x(const cn_context_t *ctx)
{
    int i,top=0,width=0;
    for(i=0;i<ctx->doc_count;++i) {
        int rows=ctx->doc_height[i];
        if(top+rows>ctx->doc_top&&top<ctx->doc_top+(int)CN_DOC_BODY_H&&ctx->doc_width[i]>width)
            width=ctx->doc_width[i];
        top+=rows;
    }
    return width>(int)CN_DOC_TEXT_W?width-(int)CN_DOC_TEXT_W:0;
}

/* Move between complete text rows/formulas, not arbitrary menu-sized slots.
   A formula taller than the viewport gets additional 10 px scroll anchors.
   Text rows are anchored at their measured heights, so a scrolled position
   always lands on a row start instead of hiding a partly visible row. */
typedef struct {
    int current;
    int last;
    int target;
    int direction;
    bool page;
    int previous;
    int next;
} document_scan_t;

static void document_scan_anchor(document_scan_t *scan, int at)
{
    if (at >= scan->last) return;
    if (scan->direction > 0) {
        /* Keep the last boundary before a page edge: the next one may skip a
           line/formula that did not fit on this page. */
        if (at > scan->current &&
            ((scan->page && at <= scan->target) ||
             (!scan->page && scan->next < 0)))
            scan->next = at;
    } else if (at < scan->current &&
               (!scan->page || at <= scan->target)) {
        scan->previous = at;
    }
}

static void document_scroll(cn_context_t *ctx, int direction, bool page)
{
    document_scan_t scan;
    int start=0, i;
    scan.last=cn_document_height(ctx)-(int)CN_DOC_BODY_H;
    scan.target=ctx->doc_top+direction*(page?(int)CN_DOC_BODY_H:(int)CN_DOC_TEXT_H);
    scan.current=ctx->doc_top;
    scan.direction=direction;
    scan.page=page;
    scan.previous=0;
    scan.next=-1;
    if(scan.last<0)scan.last=0;
    for(i=0;i<ctx->doc_count;++i) {
        if(cn_rust_course_figure_height(ctx->doc_kind[i])) {
            document_scan_anchor(&scan,start);start+=ctx->doc_height[i];continue;
        }
        const char *s=ctx->doc[i];
        char source[CN_TABLE_SOURCE];
        bool wrapped=ctx->doc_kind[i]==CN_DOC_ITEM_TEXT;
        if(!wrapped) {
            if(cn_doc_array_source(ctx,ctx->doc_kind[i],source,sizeof(source))==0u)continue;
            s=source;
        }
        do {
            char line[CN_DOC_LINE];
            const char *text=line;
            int ascent;
            uint16_t line_height;
            size_t bytes;
            if(wrapped) {
                bytes=line_fragment(&ctx->math.formula,s,
                                    calculator_ui_builtin_zh9_font(),
                                    line,sizeof(line),CN_DOC_TEXT_W);
            } else {
                bytes=strlen(s);
                text=s;
            }
            line_height=text_line_metrics(&ctx->math.formula,text,&ascent);
            if(line_height>(uint16_t)CN_DOC_BODY_H) {
                /* An array taller than the viewport scrolls in whole rows. */
                int p, anchors=((int)line_height-1)/(int)CN_DOC_TEXT_H+1;
                for(p=0;p<anchors;++p)
                    document_scan_anchor(&scan,start+p*(int)CN_DOC_TEXT_H);
            } else document_scan_anchor(&scan,start);
            start+=(int)line_height;
            s+=bytes;
            if(!bytes)break;
        } while(*s);
    }
    ctx->doc_top=direction>0?(scan.next<0?scan.last:scan.next):scan.previous;
    ctx->doc_x=0;
}

static const char *const solver_names[]={
    "线性方程ax+b=c","超调量求阻尼比","峰值时间求ωn","调节时间求ωn",
    "阶跃实验求增益","转折频率求T","质量刚度求ωn","机械参数求ζ"
};
static const char *const solver_labels[8][3]={
    {"系数a","常数b","右端c"},{"百分比超调(%)","",""},
    {"阻尼比ζ","峰值时间tp(s)",""},{"阻尼比ζ","2%调节时间(s)",""},
    {"阶跃幅值A","稳态输出Y",""},{"转折ω(rad/s)","",""},
    {"质量m","刚度k",""},{"质量m","阻尼c","刚度k"}
};
static const char *const solver_formulas[]={
    "x=\\frac{c-b}{a}","ζ=\\frac{-\\ln M_p}{\\sqrt{π^2+(\\ln M_p)^2}}",
    "ω_n=\\frac{π}{t_p\\sqrt{1-ζ^2}}","ω_n≈\\frac{4}{ζt_s}",
    "K=\\frac{Y}{A}","T=\\frac{1}{ω}","ω_n=\\sqrt{\\frac{k}{m}}",
    "ζ=\\frac{c}{2\\sqrt{mk}}"
};
static int solver_count(int m) {return m==0||m==7?3:m==1||m==5?1:2;}

int cn_parameter_solve(int method,const double *args,double *value)
{return clib_parameter_solve(method,args,value);}

void cn_parameter_document(cn_context_t *ctx)
{
    int i,j;unsigned methods=0;
    for(i=0;i<ctx->field_count;++i)if(ctx->parameter_method[i]) {
        int m=ctx->parameter_method[i]-1;char line[CN_DOC_LINE];cn_sb_t s;
        double value=0;
        if(!(methods&(1u<<m))) {
            methods|=1u<<m;cn_course_line(ctx,solver_names[m]);
            cn_sb_init(&s,line,sizeof(line));cn_sb_ch(&s,'$');cn_sb_text(&s,solver_formulas[m]);cn_course_line(ctx,line);
            if(m==1)cn_course_line(ctx,"$M_p$ 为输入百分数除以100");
            if(m==3)cn_course_line(ctx,"欠阻尼，使用教材2%调节近似");
        }
        cn_sb_init(&s,line,sizeof(line));cn_sb_text(&s,ctx->fields[i].label);cn_sb_text(&s," 代入：");
        for(j=0;j<solver_count(m);++j) {if(j)cn_sb_text(&s,", ");cn_sb_num(&s,ctx->parameter_args[i][j]);}
        cn_course_line(ctx,line);
        if(clib_parameter_solve(m,ctx->parameter_args[i],&value)==CLIB_STATUS_OK)cn_course_number(ctx,"解得未知量=",value);
    }
}

static void render_solver(cn_context_t *ctx)
{
    char line[CN_DOC_LINE];cn_sb_t s;
    draw_text(ctx,0,solver_names[ctx->solver_method]);
    if(ctx->solver_cursor<0) {
        draw_text(ctx,1,"左右选择求解方法");
        draw_text(ctx,2,"等号输入已知条件");
        draw_text(ctx,3,"AC返回原参数");
    } else if(ctx->solver_result_ready) {
        cn_sb_init(&s,line,sizeof(line));cn_sb_text(&s,"算得未知量=");cn_sb_num(&s,ctx->solver_value);
        (void)wrapped_lines(&ctx->math.formula,line,page_font(ctx),ctx,0,1,2);
        draw_text(ctx,3,"等号填回，AC修改条件");
    } else {
        draw_text(ctx,1,solver_labels[ctx->solver_method][ctx->solver_cursor]);
        cn_sb_init(&s,line,sizeof(line));cn_sb_text(&s,ctx->solver_input[ctx->solver_cursor]);cn_sb_ch(&s,'_');
        draw_text(ctx,2,line);draw_text(ctx,3,ctx->solver_error?"条件不适用，请修改":"等号下一步，AC返回");
    }
}

static void solver_key(cn_context_t *ctx,int key,char c)
{
    if(ctx->solver_cursor<0) {
        if(key==CN_KEY_LEFT||key==CN_KEY_RIGHT)
            ctx->solver_method=(ctx->solver_method+(key==CN_KEY_RIGHT?1:7))%8;
        else if(key==CN_KEY_EXE){ctx->solver_cursor=0;ctx->field_fresh=true;}
        else if(key==CN_KEY_AC){ctx->mode=CN_MODE_FORM;ctx->field_fresh=ctx->solver_target_fresh;}
    } else if(ctx->solver_result_ready) {
        if(key==CN_KEY_EXE) {
            cn_field_t *f=&ctx->fields[ctx->field_cursor];
            char number[CN_FIELD_TEXT];size_t length;
            int i;
            (void)clib_fmt_double(number,sizeof(number),ctx->solver_value);
            if(f->kind==CN_FIELD_NUM||ctx->solver_target_fresh)cn_str_copy(f->text,sizeof(f->text),number);
            else {
                length=cn_str_len(f->text);
                if(length+cn_str_len(number)+1u>=sizeof(f->text))return;
                if(length && f->text[length-1]!='/' && f->text[length-1]!=':')f->text[length++]='/';
                cn_str_copy(f->text+length,sizeof(f->text)-length,number);
            }
            ctx->parameter_method[ctx->field_cursor]=(uint8_t)(ctx->solver_method+1);
            for(i=0;i<3;++i)ctx->parameter_args[ctx->field_cursor][i]=strtod(ctx->solver_input[i],NULL);
            ctx->field_fresh=false;ctx->mode=CN_MODE_FORM;
        } else if(key==CN_KEY_AC){ctx->solver_result_ready=false;ctx->solver_cursor=0;ctx->field_fresh=true;}
    } else {
        char *s=ctx->solver_input[ctx->solver_cursor];size_t len=cn_str_len(s);
        if(key==CN_KEY_CHAR) {
            if(ctx->field_fresh){s[0]='\0';len=0;ctx->field_fresh=false;}
            ctx->solver_error=false;
            if(len+1<CN_FIELD_TEXT){s[len]=c;s[len+1]='\0';}
        } else if(key==CN_KEY_DEL){if(len)s[len-1]='\0';ctx->field_fresh=false;}
        else if(key==CN_KEY_AC){ctx->solver_cursor=-1;ctx->field_fresh=true;}
        else if(key==CN_KEY_EXE) {
            char *end;double v=strtod(s,&end);
            if(end==s||*end!='\0'||!isfinite(v)){ctx->solver_error=true;ctx->dirty=true;return;}
            if(ctx->solver_cursor+1<solver_count(ctx->solver_method)){++ctx->solver_cursor;ctx->field_fresh=true;}
            else {
                double args[3];int i;
                for(i=0;i<3;++i)args[i]=strtod(ctx->solver_input[i],NULL);
                if(cn_parameter_solve(ctx->solver_method,args,&ctx->solver_value)==CLIB_STATUS_OK)
                    ctx->solver_result_ready=true;
                else {ctx->solver_error=true;ctx->solver_cursor=0;ctx->field_fresh=true;}
            }
        }
    }
    ctx->dirty=true;
}

static void render_help(cn_context_t *ctx)
{
    char line[CN_DOC_LINE];
    cn_sb_t sb;
    cn_sb_init(&sb, line, sizeof(line));
    cn_sb_text(&sb, "帮助 ");
    cn_sb_int(&sb, ctx->help_page + 1);
    cn_sb_text(&sb, "/3");
    draw_text(ctx, 0, sb.buf);
    if (ctx->mode == CN_MODE_FORM && ctx->help_page == 0 &&
        ctx->field_cursor < ctx->field_count) {
        draw_text(ctx, 1, ctx->fields[ctx->field_cursor].label);
        (void)wrapped_lines(&ctx->math.formula, ctx->fields[ctx->field_cursor].hint, page_font(ctx), ctx,
                             ctx->help_top, 2, 2);
    } else
        (void)wrapped_lines(&ctx->math.formula, help_pages[ctx->help_page], page_font(ctx), ctx, ctx->help_top, 1, 3);
}

/* ------------------------------------------------------------------ */
/* event handling                                                      */
/* ------------------------------------------------------------------ */

static void form_append(cn_context_t *ctx, char c)
{
    cn_field_t *field;
    size_t len;
    if (ctx->field_cursor >= ctx->field_count) return;
    field = &ctx->fields[ctx->field_cursor];
    ctx->parameter_method[ctx->field_cursor]=0;
    if (field->kind == CN_FIELD_CHOICE) return;
    if (field->kind == CN_FIELD_LIST && c == ':') c = '/';
    if (ctx->field_fresh) {
        field->text[0] = '\0';
        ctx->field_fresh = false;
    }
    len = cn_str_len(field->text);
    if (len + 1u >= CN_FIELD_TEXT) return;
    field->text[len] = c;
    field->text[len + 1u] = '\0';
}

static void form_delete(cn_context_t *ctx)
{
    cn_field_t *field;
    size_t len;
    if (ctx->field_cursor >= ctx->field_count) return;
    field = &ctx->fields[ctx->field_cursor];
    ctx->parameter_method[ctx->field_cursor]=0;
    if(field->kind==CN_FIELD_CHOICE)return;
    ctx->field_fresh = false;
    len = cn_str_len(field->text);
    if (len > 0u) field->text[len - 1u] = '\0';
}

static bool open_course_tool(cn_context_t *ctx)
{
    int q=ctx->type_index+1,cls=CN_COURSE_CLASS,type=ctx->type_index;
    if(ctx->class_index!=CN_COURSE_CLASS || ctx->course_tool_origin>=0)return false;
    switch(q) {
    case 2:case 6:case 16:case 17:break;
    case 4:case 5:case 7:case 8:case 9:cls=2;type=1;break;
    case 10:case 11:case 12:type=18;break;
    case 13:case 14:cls=0;type=1;break;
    case 15:cls=1;type=2;break;
    default:return false;
    }
    ctx->course_tool_origin=q-1;ctx->class_index=cls;ctx->type_index=type;
    ctx->field_count=0;ctx->field_cursor=0;ctx->mode=CN_MODE_FORM;
    memset(ctx->parameter_method,0,sizeof(ctx->parameter_method));
    cn_build_form(ctx);
    for(int i=0;i<ctx->field_count;++i)ctx->fields[i].tag=CN_TAG_INPUT;
    if(ctx->class_index==2&&ctx->type_index==1){
        cn_str_copy(ctx->fields[0].label,CN_FIELD_LABEL,"分子N(s)");
        cn_str_copy(ctx->fields[0].hint,CN_FIELD_HINT,"升幂系数，以/分隔");
        cn_str_copy(ctx->fields[1].label,CN_FIELD_LABEL,"分母D(s)");
        cn_str_copy(ctx->fields[1].hint,CN_FIELD_HINT,"升幂系数，以/分隔");
        if(q==4)ctx->field_count=2;
        else if(q==5||q==8){
            cn_str_copy(ctx->fields[2].label,CN_FIELD_LABEL,"斜坡斜率v");
            cn_str_copy(ctx->fields[2].hint,CN_FIELD_HINT,"r(t)=vt，单位同输出");
            cn_str_copy(ctx->fields[2].text,CN_FIELD_TEXT,"1");
            ctx->fields[2].tag=CN_TAG_INPUT;ctx->field_count=3;
        }else if(q==7){
            /* 第10页 8分题：50/[s(0.1s+1)(s+5)]，r(t)=2+2t。 */
            ctx->field_count=4;
            cn_str_copy(ctx->fields[0].text,CN_FIELD_TEXT,"50");
            cn_str_copy(ctx->fields[1].text,CN_FIELD_TEXT,"0/5/1.5/0.1");
            cn_str_copy(ctx->fields[2].text,CN_FIELD_TEXT,"2");
            cn_str_copy(ctx->fields[3].text,CN_FIELD_TEXT,"2");
        }else if(q==9){
            /* 例6-1 系统(b)：10(s+1)/[s²(s+4)]，r(t)=4+6t+3t²。 */
            ctx->field_count=5;
            cn_str_copy(ctx->fields[0].text,CN_FIELD_TEXT,"10/10");
            cn_str_copy(ctx->fields[1].text,CN_FIELD_TEXT,"0/0/4/1");
            cn_str_copy(ctx->fields[2].text,CN_FIELD_TEXT,"4");
            cn_str_copy(ctx->fields[3].text,CN_FIELD_TEXT,"6");
            cn_str_copy(ctx->fields[4].text,CN_FIELD_TEXT,"3");
        }
    }
    if(q==9&&ctx->class_index==2&&ctx->field_count>=5){
        cn_str_copy(ctx->fields[4].label,CN_FIELD_LABEL,"二次项系数a2");
        cn_str_copy(ctx->fields[4].hint,CN_FIELD_HINT,"t²系数；加速度÷2");
    }
    if(q==15) {
        cn_str_copy(ctx->fields[0].text,CN_FIELD_TEXT,"1");
        cn_str_copy(ctx->fields[1].text,CN_FIELD_TEXT,"9");
    }
    ctx->dirty=true;return true;
}

static void handle_key(cn_context_t *ctx, uint8_t row, uint8_t column)
{
    char c=0;
    int key = decode_key(row, column, &c);
    if (key == CN_KEY_NONE) return;
    if(!ctx->help_visible && ctx->mode==CN_MODE_DOC &&
       (key==CN_KEY_SOLVE || (key==CN_KEY_EXE && ctx->plot_kind!=4)) &&
       open_course_tool(ctx))return;
    if(!ctx->help_visible && ctx->mode==CN_MODE_FORM && key==CN_KEY_AC && ctx->course_tool_origin>=0) {
        ctx->type_index=ctx->course_tool_origin;ctx->course_tool_origin=-1;
        ctx->class_index=CN_COURSE_CLASS;ctx->field_count=0;
        cn_build_document(ctx);ctx->mode=CN_MODE_DOC;ctx->dirty=true;return;
    }
    if(ctx->mode==CN_MODE_SOLVER){solver_key(ctx,key,c);return;}
    if(key==CN_KEY_SOLVE && ctx->mode==CN_MODE_FORM && ctx->class_index!=CN_COURSE_CLASS &&
        ctx->field_cursor>=cn_structural_field_count(ctx)&&ctx->fields[ctx->field_cursor].kind!=CN_FIELD_CHOICE) {
        int i;for(i=0;i<3;++i)cn_str_copy(ctx->solver_input[i],CN_FIELD_TEXT,"1");
        ctx->solver_target_fresh=ctx->field_fresh;ctx->solver_error=false;
        ctx->solver_cursor=-1;ctx->solver_method=0;ctx->solver_result_ready=false;
        ctx->mode=CN_MODE_SOLVER;ctx->dirty=true;return;
    }
    if(key==CN_KEY_SOLVE)key=ctx->mode==CN_MODE_PLOT?CN_KEY_SHIFT:CN_KEY_EXE;
    if (ctx->mode == CN_MODE_PLOT) {
        int action=d991_ui_plot_action((uint8_t)key,(uint8_t)c,ctx->plot_pan);
        bool bode=ctx->plot_kind==4||(ctx->plot_kind==3&&ctx->plot_readout<2);
        if(ctx->help_visible) {
            ctx->help_visible=false;ctx->dirty=true;return;
        }
        if(action==D991_PLOT_NONE)return;
        if(action==D991_PLOT_HELP||(action==D991_PLOT_VIEW&&ctx->plot_kind!=3)) {
            ctx->help_visible=true;ctx->dirty=true;return;
        }
        if(action==D991_PLOT_TOGGLE){ctx->plot_pan=!ctx->plot_pan;ctx->plot_index=0;ctx->dirty=true;return;}
        if (action==D991_PLOT_BACK) ctx->mode = CN_MODE_DOC;
        else if ((action==D991_PLOT_ZOOM_IN||action==D991_PLOT_ZOOM_OUT) &&
            ((action==D991_PLOT_ZOOM_IN&&ctx->plot_span>1e-9)||(action==D991_PLOT_ZOOM_OUT&&ctx->plot_span<1e9))) {
            double factor=action==D991_PLOT_ZOOM_IN?1.0/1.10:1.10;
            ctx->plot_span*=factor;
            if(ctx->plot_kind==1) {
                double anchor=ctx->plot_pan?(ctx->plot_lo+ctx->plot_hi)/2:ctx->plot_omega;
                if(!ctx->plot_pan)(void)clib_second_order_response(ctx->course_values[0],ctx->course_values[1],ctx->plot_omega,&ctx->step_y_center);
                double half=(ctx->plot_hi-ctx->plot_lo)*factor/2;
                ctx->plot_lo=fmax(0,anchor-half);
                ctx->plot_hi=anchor+half;
                if(ctx->plot_omega>ctx->plot_hi)ctx->plot_omega=ctx->plot_hi;
            } else if(!ctx->plot_pan&&ctx->plot_kind==4) {
                ctx->bode_mag_center=cn_bode_example_level(ctx,ctx->plot_omega);
            } else if(!ctx->plot_pan&&bode) {
                clib_cplx_t z;double amp,phase;
                if(clib_course_frequency(ctx->plot_num,ctx->plot_nd,ctx->plot_den,ctx->plot_dd,ctx->plot_omega,&z,&amp,&phase)==CLIB_STATUS_OK&&amp>0) {
                    ctx->bode_mag_center=20*log10(amp);
                    if(ctx->plot_readout==1)ctx->bode_phase_center=ctx->course_values[9];
                }
            }
        }
        else if (action==D991_PLOT_PREV||action==D991_PLOT_NEXT) {
            double direction=action==D991_PLOT_NEXT?1:-1;
            if(ctx->plot_kind==1)ctx->plot_omega+=direction*(ctx->plot_hi-ctx->plot_lo)/40;
            else ctx->plot_omega*=direction>0?1.25:0.8;
        }
        else if(action>=D991_PLOT_LEFT&&action<=D991_PLOT_DOWN) {
            bool vertical=action==D991_PLOT_UP||action==D991_PLOT_DOWN;
            double direction=(action==D991_PLOT_RIGHT||action==D991_PLOT_UP)?1:-1;
            if(!vertical&&bode) {
                double f=pow(ctx->plot_hi/ctx->plot_lo,direction*0.1);
                if(isfinite(f)&&ctx->plot_lo*f>1e-12&&ctx->plot_hi*f<1e12) {
                    ctx->plot_lo*=f;ctx->plot_hi*=f;
                }
            } else if(vertical&&(ctx->plot_kind==0||ctx->plot_kind==2||(ctx->plot_kind==3&&ctx->plot_readout==2)))
                ctx->plot_y_center+=direction*ctx->plot_span*0.2;
            else if(vertical&&ctx->plot_kind==1)ctx->step_y_center+=direction*ctx->plot_span*0.2;
            else
            if(bode) {
                if(ctx->plot_readout==0)ctx->bode_mag_center+=direction*ctx->plot_span*6;
                else ctx->bode_phase_center+=direction*ctx->plot_span*24;
            } else if(ctx->plot_kind==1) {
                double width=ctx->plot_hi-ctx->plot_lo;
                ctx->plot_lo=fmax(0,ctx->plot_lo+direction*width*0.25);
                ctx->plot_hi=ctx->plot_lo+width;
            } else ctx->plot_center+=direction*ctx->plot_span*0.25;
        }
        else if (action==D991_PLOT_VIEW) {
            int previous=ctx->plot_readout;
            ctx->plot_readout = (ctx->plot_readout + 1) % 3;
            if(previous==2&&ctx->plot_readout!=2) {
                /* Nyquist uses plot_span as a Cartesian scale; keep it while
                   the Bode views carry their own fitted span. */
                ctx->plot_cart_span=ctx->plot_span;
                ctx->plot_cart_home=ctx->plot_home_span;
                if(ctx->plot_kind==3)cn_bode_autofit(ctx);
            } else if(ctx->plot_readout==2) {
                ctx->plot_span=ctx->plot_cart_span;
                ctx->plot_home_span=ctx->plot_cart_home;
            }
        }
        else if (action==D991_PLOT_RESET) {
            ctx->plot_y_center=0;ctx->plot_pan=true;
            if(ctx->plot_home_hi>ctx->plot_home_lo) {
                ctx->plot_lo=ctx->plot_home_lo;ctx->plot_hi=ctx->plot_home_hi;
            }
            ctx->plot_span = ctx->plot_home_span;
            ctx->plot_center = ctx->plot_home_center;
            ctx->plot_omega = ctx->plot_omega_doc;
            ctx->bode_mag_center=ctx->bode_mag_home;
            ctx->bode_phase_center=ctx->bode_phase_home;
            if(ctx->plot_kind==1) {
                double z=ctx->course_values[0],w=ctx->course_values[1];
                ctx->plot_hi=z>1?12*(z+sqrt(z*z-1))/w:z>0?8/(z*w):12/w;
                ctx->plot_lo=0;
                ctx->step_y_center=0.95;
            }
        }
        if (ctx->plot_omega < ctx->plot_lo) ctx->plot_omega = ctx->plot_lo;
        if (ctx->plot_omega > ctx->plot_hi) ctx->plot_omega = ctx->plot_hi;
        ctx->plot_index = 0;
        ctx->dirty = true;
        return;
    }
    if (key == CN_KEY_SHIFT) {
        if (!ctx->help_visible) { ctx->help_visible = true; ctx->help_page = 0; }
        else ctx->help_page = (ctx->help_page + 1) % 3;
        ctx->help_top = 0;
        ctx->dirty = true;
        return;
    }
    if (ctx->help_visible) {
        int rows = 3;
        const char *help = help_pages[ctx->help_page];
        if (ctx->mode == CN_MODE_FORM && ctx->help_page == 0 &&
            ctx->field_cursor < ctx->field_count) {
            help = ctx->fields[ctx->field_cursor].hint;
            rows = 2;
        }
        if (key == CN_KEY_DOWN) {
            if (ctx->help_top + rows < wrapped_lines(&ctx->math.formula, help, calculator_ui_builtin_zh_font(), NULL, 0, 0, 0))
                ++ctx->help_top;
        } else if (key == CN_KEY_UP) {
            if (ctx->help_top > 0) --ctx->help_top;
        } else ctx->help_visible = false;
        ctx->dirty = true;
        return;
    }
    switch (ctx->mode) {
    case CN_MODE_CLASS:
        switch (key) {
        case CN_KEY_UP:
            if (ctx->class_cursor > 0) --ctx->class_cursor;
            break;
        case CN_KEY_DOWN:
            if (ctx->class_cursor + 1 < CN_CLASS_COUNT) ++ctx->class_cursor;
            break;
        case CN_KEY_EXE:
            ctx->mode = CN_MODE_TYPE;
            ctx->type_cursor = 0;
            break;
        default: break;
        }
        break;
    case CN_MODE_TYPE:
        switch (key) {
        case CN_KEY_UP:
            if (ctx->type_cursor > 0) --ctx->type_cursor;
            break;
        case CN_KEY_DOWN:
            if (ctx->type_cursor < cn_menu_count(ctx->class_cursor) - 1)
                ++ctx->type_cursor;
            break;
        case CN_KEY_EXE:
            if (cn_menu_is_concepts(ctx->class_cursor, ctx->type_cursor)) {
                ctx->concept_cursor = 0;
                ctx->mode = CN_MODE_CONCEPT_MENU;
                break;
            }
            cn_menu_select(ctx);
            ctx->course_tool_origin=-1;
            ctx->field_count = 0;
            memset(ctx->parameter_method,0,sizeof(ctx->parameter_method));
            ctx->field_cursor = 0;
            ctx->mode = CN_MODE_FORM;
            cn_build_form(ctx);
            if (ctx->field_count == 0) {
                cn_build_document(ctx);
                ctx->mode = CN_MODE_DOC;
            }
            break;
        case CN_KEY_AC:
            ctx->mode = CN_MODE_CLASS;
            break;
        default: break;
        }
        break;
    case CN_MODE_CONCEPT_MENU:
        switch (key) {
        case CN_KEY_UP:
            if (ctx->concept_cursor > 0) --ctx->concept_cursor;
            break;
        case CN_KEY_DOWN:
            if (ctx->concept_cursor + 1 < cn_rust_concept_count()) ++ctx->concept_cursor;
            break;
        case CN_KEY_EXE:
            ctx->class_index = CN_CONCEPT_CLASS;
            ctx->type_index = ctx->concept_cursor;
            ctx->course_tool_origin = -1;
            ctx->field_count = 0;
            ctx->field_cursor = 0;
            cn_build_document(ctx);
            ctx->mode = CN_MODE_DOC;
            break;
        case CN_KEY_AC:
            ctx->mode = CN_MODE_TYPE;
            break;
        default: break;
        }
        break;
    case CN_MODE_FORM:
        if (ctx->field_cursor < ctx->field_count &&
            ctx->fields[ctx->field_cursor].kind == CN_FIELD_CHOICE &&
            (key == CN_KEY_LEFT || key == CN_KEY_RIGHT)) {
            cn_field_t *field = &ctx->fields[ctx->field_cursor];
            int value = field->text[0] - '0';
            int count = form_choice_count(ctx);
            int minimum=ctx->class_index==CN_COURSE_CLASS?1:0;
            value += key == CN_KEY_RIGHT ? 1 : -1;
            if (value < minimum) value = minimum+count-1;
            if (value >= minimum+count) value = minimum;
            field->text[0] = (char)('0' + value); field->text[1] = '\0';
            ctx->dirty = true;
            return;
        }
        if (key == CN_KEY_UP || key == CN_KEY_DOWN || key == CN_KEY_EXE) {
            bool structural = ctx->field_cursor < cn_structural_field_count(ctx);
            if ((key == CN_KEY_EXE || structural) && !cn_check_field(ctx, ctx->field_cursor)) {
                ctx->mode = CN_MODE_DOC;
                ctx->dirty = true;
                return;
            }
            if (!ctx->field_fresh && structural)
                cn_build_form(ctx);
            ctx->field_fresh = true;
        }
        switch (key) {
        case CN_KEY_UP:
            if (ctx->field_cursor > 0) --ctx->field_cursor;
            break;
        case CN_KEY_DOWN:
            if (ctx->field_cursor + 1 < ctx->field_count) ++ctx->field_cursor;
            break;
        case CN_KEY_DEL:
            form_delete(ctx);
            break;
        case CN_KEY_CHAR:
            form_append(ctx, c);
            break;
        case CN_KEY_EXE:
            if (ctx->field_cursor + 1 < ctx->field_count) {
                ++ctx->field_cursor;
            } else {
                cn_build_document(ctx);
                ctx->mode = CN_MODE_DOC;
                ctx->doc_top = 0;
            }
            break;
        case CN_KEY_AC:
            ctx->mode = CN_MODE_TYPE;
            break;
        default: break;
        }
        break;
    case CN_MODE_DOC:
    default:
        switch (key) {
        case CN_KEY_CHAR:
        {
            /* Optional fast vertical paging; arrows retain spatial meaning. */
            if(c=='+')document_scroll(ctx,1,true);
            if(c=='-')document_scroll(ctx,-1,true);
            break;
        }
        case CN_KEY_EXE:
            if (ctx->plot_ready) {
                ctx->mode = CN_MODE_PLOT; ctx->plot_index = 0;ctx->plot_pan=true;
                ctx->plot_cart_span=ctx->plot_span;
                ctx->plot_cart_home=ctx->plot_home_span;
                if(ctx->plot_kind==4||(ctx->plot_kind==3&&ctx->plot_readout!=2))
                    cn_bode_autofit(ctx);
                if(ctx->plot_home_hi<=ctx->plot_home_lo) {
                    ctx->plot_home_lo=ctx->plot_lo;ctx->plot_home_hi=ctx->plot_hi;
                }
            }
            break;
        case CN_KEY_UP:
            document_scroll(ctx,-1,false);
            break;
        case CN_KEY_DOWN:
            document_scroll(ctx,1,false);
            break;
        case CN_KEY_LEFT:
            ctx->doc_x-=16;
            if(ctx->doc_x<0)ctx->doc_x=0;
            break;
        case CN_KEY_RIGHT: {
            int max_x=document_max_x(ctx);
            ctx->doc_x+=16;
            if(ctx->doc_x>max_x)ctx->doc_x=max_x;
            break;
        }
        case CN_KEY_AC:
            if (ctx->class_index == CN_CONCEPT_CLASS) ctx->mode = CN_MODE_CONCEPT_MENU;
            else ctx->mode = ctx->field_count ? CN_MODE_FORM : CN_MODE_TYPE;
            ctx->field_fresh = true;
            break;
        default: break;
        }
        break;
    }
    ctx->dirty = true;
}

/* ------------------------------------------------------------------ */
/* descriptor entry points                                             */
/* ------------------------------------------------------------------ */

static bool control_init(cn_context_t *ctx, const d991_native_api_t *api)
{
    if (ctx == NULL || api == NULL || api->version != D991_NATIVE_API_VERSION ||
        api->canvas_clear == NULL || api->canvas_text == NULL ||
        api->canvas_present == NULL) return false;
    memset(ctx, 0, sizeof(*ctx));
    ctx->api = api;
    ctx->mode = CN_MODE_CLASS;
    ctx->class_index = CN_QUICK_CLASS;
    ctx->course_tool_origin=-1;
    ctx->dirty = true;
#ifdef D991_QEMU_BOARD
    publish_control_state(ctx);
#endif
    return api->canvas_clear(api->context, false);
}

static void control_event(cn_context_t *ctx,
                          const d991_native_input_event_t *event)
{
    unsigned char next;
    if (ctx == NULL || event == NULL) return;
    if ((event->code & 0xffu) != 1u) return; /* presses only */
    next = (unsigned char)((ctx->event_head + 1u) % CN_EVENT_QUEUE);
    if (next == ctx->event_tail) return; /* full: drop oldest is unsafe */
    ctx->events[ctx->event_head][0] = (unsigned char)(event->code >> 16);
    ctx->events[ctx->event_head][1] = (unsigned char)(event->code >> 8);
    ctx->event_head = next;
}

static void control_step(cn_context_t *ctx)
{
    bool work;
    if (ctx == NULL || ctx->api == NULL) return;
    work = ctx->event_tail != ctx->event_head;
    if (work && work_hook != NULL) work_hook();
    while (ctx->event_tail != ctx->event_head) {
        uint32_t start = cn_profile_begin(ctx);
        unsigned char row = ctx->events[ctx->event_tail][0];
        unsigned char column = ctx->events[ctx->event_tail][1];
        ctx->event_tail = (unsigned char)((ctx->event_tail + 1u) %
                                          CN_EVENT_QUEUE);
        handle_key(ctx, row, column);
        cn_profile_end(ctx,CN_PHASE_EVENT,start);
#ifdef D991_QEMU_BOARD
        publish_control_state(ctx);
#endif
    }
    if (work && work_hook != NULL) work_hook();
}

static void control_render(cn_context_t *ctx, d991_native_canvas_t *canvas)
{
    bool small_face,plot_info,restore_plot;
    uint32_t start;
    if (ctx == NULL || ctx->api == NULL) return;
    if (!ctx->dirty) return;
    if (work_hook != NULL) work_hook();
    start = cn_profile_begin(ctx);
    plot_info=ctx->mode==CN_MODE_PLOT&&ctx->help_visible;
    restore_plot=ctx->mode==CN_MODE_PLOT&&!plot_info&&ctx->plot_frame_saved&&ctx->plot_index>0;
    if(plot_info && ctx->plot_index>0 && !ctx->plot_frame_saved && canvas!=NULL&&canvas->pixels!=NULL) {
        memcpy(ctx->plot_saved_frame,canvas->pixels,sizeof(ctx->plot_saved_frame));
        ctx->plot_frame_saved=true;
    }
    if ((ctx->help_visible || ctx->mode != CN_MODE_PLOT || ctx->plot_index == 0) &&
        !ctx->api->canvas_clear(ctx->api->context, false)) return;
#ifdef D991_QEMU_BOARD
    if(ctx->mode==CN_MODE_PLOT&&(plot_info||restore_plot||ctx->plot_index==0))
        d991_qemu_trace_clear();
#endif
    small_face = page_uses_small_face(ctx);
    if (small_face)
        memset(ctx->math.formula_lcd.framebuffer, 0,
               sizeof(ctx->math.formula_lcd.framebuffer));
    if(plot_info) {
        if(canvas!=NULL&&canvas->pixels!=NULL)cn_plot_info(ctx,canvas);
    } else if(restore_plot && canvas!=NULL && canvas->pixels!=NULL) {
        memcpy(canvas->pixels,ctx->plot_saved_frame,sizeof(ctx->plot_saved_frame));
    } else if (ctx->help_visible) render_help(ctx);
    else switch (ctx->mode) {
    case CN_MODE_CLASS: render_class_menu(ctx); break;
    case CN_MODE_TYPE:
    case CN_MODE_CONCEPT_MENU: render_type_menu(ctx); break;
    case CN_MODE_FORM: render_form(ctx); break;
    case CN_MODE_DOC: render_doc(ctx); break;
    case CN_MODE_SOLVER: render_solver(ctx); break;
    case CN_MODE_PLOT:
        if(ctx->plot_kind==0)cn_course_plot(ctx,canvas);
        else cn_analysis_plot(ctx,canvas);
        break;
    default: break;
    }
    if(!plot_info)ctx->plot_frame_saved=false;
    cn_profile_end(ctx,CN_PHASE_DRAW,start);
    start = cn_profile_begin(ctx);
    if (small_face && canvas != NULL) page_blit(ctx, canvas);
    cn_profile_end(ctx,CN_PHASE_BLIT,start);
    start = cn_profile_begin(ctx);
    (void)ctx->api->canvas_present(ctx->api->context, 0, 0,
                                   (uint16_t)CN_SCREEN_W, (uint16_t)CN_SCREEN_H);
    cn_profile_end(ctx,CN_PHASE_PRESENT,start);
    ctx->dirty = !ctx->help_visible && ctx->mode == CN_MODE_PLOT && ctx->plot_index < cn_plot_sample_count(ctx);
    if (work_hook != NULL) work_hook();
}

static void control_shutdown(cn_context_t *ctx)
{
#ifdef D991_QEMU_BOARD
    d991_qemu_control_active = false;
#endif
    if (ctx != NULL) { ctx->api = NULL; ctx->dirty = false; }
}

static bool control_init_shim(d991_native_context_t *opaque,
                              const d991_native_api_t *api)
{
    return control_init((cn_context_t *)opaque, api);
}

static void control_event_shim(d991_native_context_t *opaque,
                               const d991_native_input_event_t *event)
{
    control_event((cn_context_t *)opaque, event);
}

static void control_step_shim(d991_native_context_t *opaque)
{
    control_step((cn_context_t *)opaque);
}

static void control_render_shim(d991_native_context_t *opaque,
                                d991_native_canvas_t *canvas)
{
    control_render((cn_context_t *)opaque, canvas);
}

static void control_shutdown_shim(d991_native_context_t *opaque)
{
    control_shutdown((cn_context_t *)opaque);
}

bool d991_control_needs_poll(const d991_native_context_t *opaque)
{
    const cn_context_t *ctx = (const cn_context_t *)opaque;
    return ctx != NULL && (ctx->dirty || ctx->event_head != ctx->event_tail);
}

const d991_native_descriptor_t *d991_native_descriptor(void)
{
    descriptor.api_version = D991_NATIVE_API_VERSION;
    descriptor.context_size = sizeof(cn_context_t);
    descriptor.flags = 0u;
    descriptor.init = control_init_shim;
    descriptor.on_event = control_event_shim;
    descriptor.step = control_step_shim;
    descriptor.render = control_render_shim;
    descriptor.shutdown = control_shutdown_shim;
    return &descriptor;
}
