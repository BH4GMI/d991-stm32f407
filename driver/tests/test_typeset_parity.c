/* 排版引擎对拍:Rust `d991_ts_*` 必须与 C 基线逐像素一致。
 *
 * 对拍的对象是**产品真实输入**:七个原有类别共 31 个解答页,按与
 * `test_control_ui.c` 相同的按键序列进入,然后逐行比较宽度、墨迹上下界与
 * "是否含公式",逐段比较每一条 `$...$` 的宽/高/基线,并把两侧各画一次后的
 * 整帧位平面逐字节比较。
 *
 * 基线是**冻结的** C 实现(目录 `driver/reference`,符号加 `reference_` 前缀),
 * 只在本文目标里编译,不进固件。它不是"另一份产品代码",而是迁移前的算法
 * 快照:产品路径已经全部走 Rust,这里用来证明 Rust 与它逐像素等价。将来若
 * Rust 有了自己的黄金帧基线,这份参考连同本测试一起删。
 *
 * 为什么非比不可:缩放锚点(`doc_height`)、劳斯表高度、186 像素换行宽度都
 * 建立在度量结果上。1 像素的偏差会让滚动位置整体错位,而且不会报错。
 *
 * 不一致时以基线的历史行为为准 —— 先修 Rust,除非能证明基线本身是错的。
 */
#include "control_native_internal.h"
#include "calculator_ui_math_text.h"
#include "calculator_ui_text_engine.h"
#include "calculator_ui_zh9_font.h"
#include "d991_native_lcd_adapter.h"
#include "d991_typeset.h"
#include "d991_course_guide.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

/* `driver/reference/` 里的冻结基线:同一份 C 算法,符号带 `reference_`。 */
calculator_ui_latex_status_t reference_latex_parse(
    calculator_ui_latex_t *document, const char *source,
    calculator_ui_latex_error_t *error);
calculator_ui_latex_status_t reference_latex_measure(
    calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font,
    calculator_ui_latex_metrics_t *metrics);
void reference_latex_draw(d991_lcd_t *lcd, int16_t x, int16_t lower_left_y,
    const calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool foreground_black);
bool reference_math_text_measure(const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_latex_t *math, calculator_ui_math_text_metrics_t *metrics);
uint16_t reference_math_text_width(const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_latex_t *math);
void reference_math_text_draw(d991_lcd_t *lcd, int16_t x, int16_t baseline_y,
    const char *text, const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_latex_t *math, bool foreground_black);

extern const d991_native_descriptor_t *d991_native_descriptor(void);

static cn_context_t ctx;
static d991_lcd_t lcd;
/* 基线单独画在一块缓冲上,两帧逐字节比较。 */
static d991_lcd_t lcd_reference;
static const d991_native_descriptor_t *app;
static calculator_ui_latex_t scratch;

static unsigned compared_lines;
static unsigned compared_formulas;
static unsigned compared_frames;
static unsigned failures;
static unsigned compared_fragments;

/* Frozen pre-optimization control-app fragment scan. Uses the frozen C
 * typesetter too, so width and wrapping cannot validate each other's bugs. */
static size_t reference_fragment(const char *s, char *out, size_t cap,
    unsigned width, const calculator_ui_font_provider_t *font)
{
    size_t end=0,fit=0;
    while(s[end]) {
        size_t next=end+1;
        while(((unsigned char)s[next]&0xc0u)==0x80u)++next;
        if(s[end]=='$') {
            const char *close=strchr(s+end+1,'$');
            if(close!=NULL && close>s+end+1)next=(size_t)(close-s)+1;
        }
        if(next>=cap)break;
        memcpy(out,s,next);out[next]=0;
        if(reference_math_text_width(out,font,CALCULATOR_UI_TEXT_FONT_AUTO,
            true,&ctx.math.formula)>width)break;
        fit=next;end=next;
    }
    if(fit==0 && s[0]) {
        size_t next=1;
        while(((unsigned char)s[next]&0xc0u)==0x80u)++next;
        if(s[0]=='$') {
            const char *close=strchr(s+1,'$');
            if(close!=NULL && close>s+1)next=(size_t)(close-s)+1;
        }
        if(next<cap)fit=next;
    }
    out[fit]=0;return fit;
}

static void compare_fragments(const char *s)
{
    static const unsigned widths[]={0,1,30,90,185,186,187,300};
    static const size_t capacities[]={2,8,32,96};
    unsigned w,c;
    for(w=0;w<sizeof(widths)/sizeof(widths[0]);++w)
        for(c=0;c<sizeof(capacities)/sizeof(capacities[0]);++c) {
            char old[96]={0},new_line[96]={0};
            size_t a=reference_fragment(s,old,capacities[c],widths[w],calculator_ui_builtin_zh9_font());
            size_t b=d991_ts_fragment_line(s,calculator_ui_builtin_zh9_font(),
                CALCULATOR_UI_TEXT_FONT_AUTO,1,&scratch,new_line,capacities[c],(uint16_t)widths[w]);
            ++compared_fragments;
            if(a!=b || strcmp(old,new_line)!=0) {
                fprintf(stderr,"fragment mismatch width=%u cap=%u: %s\n",widths[w],(unsigned)capacities[c],s);
                ++failures;
            }
        }
}

static bool clear(void *unused, bool black)
{
    (void)unused;
    d991_lcd_clear_buffer(&lcd, black);
    return true;
}

/* 这个测试不关心像素,只关心度量,所以绘制回调什么也不做。 */
static bool text(void *unused, int16_t x, int16_t y, const char *s,
                 size_t length, bool black)
{
    (void)unused; (void)x; (void)y; (void)s; (void)length; (void)black;
    return true;
}

static bool present(void *unused, uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    (void)unused; (void)x; (void)y; (void)w; (void)h;
    return true;
}

/* 解析结果本身也必须一致,不只是度量结果:C 的绘制函数直接吃这棵树,
 * 迁移期间"Rust 解析 + C 绘制"要先成立。Rust 的工作区与
 * `calculator_ui_latex_t` 同布局,所以这里直接把工作区当 C 结构读 ——
 * 布局一旦漂移,这个函数会立刻炸掉,这正是我们要的效果。 */
static void compare_tree(const char *where, const char *source)
{
    const calculator_ui_latex_t *mine = &scratch;
    const calculator_ui_latex_t *theirs = &ctx.math.formula;
    uint16_t index;
    int array;
    if (mine->node_count != theirs->node_count || mine->text_used != theirs->text_used ||
        mine->root != theirs->root || mine->array_count != theirs->array_count) {
        fprintf(stderr,
            "tree %s: %s\n  C    nodes=%u text=%u root=%u arrays=%u\n"
            "  Rust nodes=%u text=%u root=%u arrays=%u\n",
            where, source, (unsigned)theirs->node_count, (unsigned)theirs->text_used,
            (unsigned)theirs->root, (unsigned)theirs->array_count,
            (unsigned)mine->node_count, (unsigned)mine->text_used,
            (unsigned)mine->root, (unsigned)mine->array_count);
        ++failures;
        return;
    }
    if (memcmp(mine->text, theirs->text, theirs->text_used) != 0) {
        fprintf(stderr, "tree %s: text pool differs: %s\n", where, source);
        ++failures;
    }
    for (index = 0; index < theirs->node_count; ++index) {
        const calculator_ui_latex_node_t *a = &theirs->nodes[index];
        const calculator_ui_latex_node_t *b = &mine->nodes[index];
        if (a->type != b->type || a->option != b->option || a->first != b->first ||
            a->second != b->second || a->next != b->next ||
            a->text_offset != b->text_offset ||
            a->metrics.width != b->metrics.width ||
            a->metrics.height != b->metrics.height ||
            a->metrics.baseline != b->metrics.baseline) {
            fprintf(stderr,
                "tree %s: node %u differs: %s\n"
                "  C    type=%u opt=%u first=%u second=%u next=%u text=%u "
                "w=%u h=%u base=%u\n"
                "  Rust type=%u opt=%u first=%u second=%u next=%u text=%u "
                "w=%u h=%u base=%u\n",
                where, (unsigned)index, source, (unsigned)a->type, (unsigned)a->option,
                (unsigned)a->first, (unsigned)a->second, (unsigned)a->next,
                (unsigned)a->text_offset, (unsigned)a->metrics.width,
                (unsigned)a->metrics.height, (unsigned)a->metrics.baseline,
                (unsigned)b->type, (unsigned)b->option, (unsigned)b->first,
                (unsigned)b->second, (unsigned)b->next, (unsigned)b->text_offset,
                (unsigned)b->metrics.width, (unsigned)b->metrics.height,
                (unsigned)b->metrics.baseline);
            ++failures;
            return;
        }
    }
    for (array = 0; array < theirs->array_count; ++array) {
        const calculator_ui_latex_array_t *a = &theirs->arrays[array];
        const calculator_ui_latex_array_t *b = &mine->arrays[array];
        int row, column;
        if (a->rows != b->rows || a->columns != b->columns ||
            a->rules_after != b->rules_after || a->row_rules != b->row_rules ||
            memcmp(a->cells, b->cells, sizeof(a->cells)) != 0) {
            fprintf(stderr, "tree %s: array %d differs: %s\n", where, array, source);
            ++failures;
            return;
        }
        for (row = 0; row < (int)CALCULATOR_UI_LATEX_MAX_ROWS; ++row) {
            if (a->row_heights[row] != b->row_heights[row] ||
                a->row_baselines[row] != b->row_baselines[row]) {
                fprintf(stderr, "tree %s: array %d row %d differs: %s\n",
                        where, array, row, source);
                ++failures;
                return;
            }
        }
        for (column = 0; column < (int)CALCULATOR_UI_LATEX_MAX_COLUMNS; ++column) {
            if (a->column_widths[column] != b->column_widths[column] ||
                a->alignment[column] != b->alignment[column]) {
                fprintf(stderr, "tree %s: array %d column %d differs: %s\n",
                        where, array, column, source);
                ++failures;
                return;
            }
        }
    }
}

/* 一整块公式:C 先解析再度量,Rust 一次调用完成。 */
/* 两帧位平面逐字节比较。帧缓冲按 8 行一页存放,所以字节下标直接对应
   "页(原始行号/8) × 24 列 + 列字节"。不等时指出第一个差异字节与位。 */
static void frame_diff(const char *where, const char *what, const char *source,
                       const d991_lcd_t *baseline, const d991_lcd_t *mine)
{
    size_t index;
    ++compared_frames;
    for (index = 0; index < D991_LCD_FRAMEBUFFER_SIZE; ++index) {
        unsigned char a = baseline->framebuffer[index];
        unsigned char b = mine->framebuffer[index];
        if (a == b) continue;
        {
            unsigned page = (unsigned)(index / (D991_LCD_WIDTH / 8u));
            unsigned column = (unsigned)(index % (D991_LCD_WIDTH / 8u));
            unsigned char difference = (unsigned char)(a ^ b);
            fprintf(stderr,
                "frame %s: %s\n  %s\n"
                "  byte %u (raw row %u..%u, x %u..%u) mask 0x%02x\n"
                "  C    0x%02x\n  Rust 0x%02x\n",
                where, source, what, (unsigned)index, page * 8u, page * 8u + 7u,
                column * 8u, column * 8u + 7u, (unsigned)difference,
                (unsigned)a, (unsigned)b);
            ++failures;
        }
        return;
    }
}

static void compare_formula(const char *where, const char *source)
{
    calculator_ui_latex_metrics_t reference;
    d991_ts_latex_metrics_t measured;
    calculator_ui_latex_status_t status = reference_latex_parse(
        &ctx.math.formula, source, NULL);
    ++compared_formulas;
    if (status != CALCULATOR_UI_LATEX_OK) {
        /* C 解析失败时行内混排会退回原文,两侧必须一起"失败"。 */
        uint8_t rust = d991_ts_measure_latex(source, calculator_ui_builtin_zh9_font(),
            CALCULATOR_UI_TEXT_FONT_AUTO, &scratch, &measured);
        if (rust == D991_TS_OK) {
            fprintf(stderr, "formula %s: C rejected (status %d) but Rust accepted: %s\n",
                    where, (int)status, source);
            ++failures;
        }
        return;
    }
    if (reference_latex_measure(&ctx.math.formula,
            calculator_ui_builtin_zh9_font(), CALCULATOR_UI_TEXT_FONT_AUTO,
            &reference) != CALCULATOR_UI_LATEX_OK) {
        fprintf(stderr, "formula %s: C measure failed: %s\n", where, source);
        ++failures;
        return;
    }
    if (d991_ts_measure_latex(source, calculator_ui_builtin_zh9_font(),
            CALCULATOR_UI_TEXT_FONT_AUTO, &scratch, &measured) != D991_TS_OK) {
        fprintf(stderr, "formula %s: Rust rejected, C accepted: %s\n", where, source);
        ++failures;
        return;
    }
    compare_tree(where, source);
    if (reference.width != measured.width || reference.height != measured.height ||
        reference.baseline != measured.baseline) {
        fprintf(stderr,
            "formula %s: %s\n  C    w=%u h=%u base=%u\n  Rust w=%u h=%u base=%u\n",
            where, source, (unsigned)reference.width, (unsigned)reference.height,
            (unsigned)reference.baseline, (unsigned)measured.width,
            (unsigned)measured.height, (unsigned)measured.baseline);
        ++failures;
        return;
    }
    /* 绘制对拍:两个落点各画一次。右上角那个同时压到裁剪与图形区第 0 行
       偏移;只用左上角会漏掉"越界像素写到缓冲区外"这类错误。 */
    {
        static const int16_t spots[2][2] = {{3, 9}, {150, 55}};
        unsigned spot;
        for (spot = 0u; spot < 2u; ++spot) {
            d991_lcd_clear_buffer(&lcd, false);
            d991_lcd_clear_buffer(&lcd_reference, false);
            reference_latex_draw(&lcd_reference, spots[spot][0], spots[spot][1],
                &ctx.math.formula, calculator_ui_builtin_zh9_font(),
                CALCULATOR_UI_TEXT_FONT_AUTO, true);
            /* 产品路径:同一个入口,现在转发到 Rust。 */
            calculator_ui_latex_draw(&lcd, spots[spot][0], spots[spot][1],
                &scratch,
                calculator_ui_builtin_zh9_font(),
                CALCULATOR_UI_TEXT_FONT_AUTO, true);
            frame_diff(where, "formula draw", source, &lcd_reference, &lcd);
        }
    }
}

/* 一行内每一段 `$...$` 单独比一次:整行不一致时能指出是哪一段。 */
static void compare_runs(const char *where, const char *line)
{
    const char *cursor = line;
    unsigned index = 0u;
    while (*cursor != '\0') {
        const char *close;
        char body[CALCULATOR_UI_LATEX_MAX_INPUT];
        size_t length;
        if (*cursor != '$') {
            ++cursor;
            continue;
        }
        close = strchr(cursor + 1, '$');
        if (close == NULL) {
            fprintf(stderr,"formula %s: unmatched '$': %s\n",where,line);
            ++failures;return;
        }
        length = (size_t)(close - cursor - 1);
        if (length + 1u > sizeof(body)) {
            fprintf(stderr,"formula %s: run exceeds parser capacity: %s\n",where,line);
            ++failures;return;
        }
        memcpy(body, cursor + 1, length);
        body[length] = '\0';
        {
            char label[64];
            snprintf(label, sizeof(label), "%s run %u", where, index++);
            compare_formula(label, body);
        }
        cursor = close + 1;
    }
}

static void compare_line(const char *where, const char *line)
{
    calculator_ui_math_text_metrics_t reference;
    d991_ts_line_metrics_t measured;
    uint8_t status;
    compared_lines++;
    compare_fragments(line);
    if (!reference_math_text_measure(line, calculator_ui_builtin_zh9_font(),
            CALCULATOR_UI_TEXT_FONT_AUTO, true, &ctx.math.formula, &reference)) {
        fprintf(stderr, "line %s: C measure failed: %s\n", where, line);
        ++failures;
        return;
    }
    status = d991_ts_measure_line(line, calculator_ui_builtin_zh9_font(),
        CALCULATOR_UI_TEXT_FONT_AUTO, 1u, &scratch, &measured);
    if (status != D991_TS_OK) {
        fprintf(stderr, "line %s: Rust status %u: %s\n", where, (unsigned)status, line);
        ++failures;
        return;
    }
    if (reference.width != measured.width || reference.top != measured.top ||
        reference.bottom != measured.bottom ||
        (reference.has_math ? 1u : 0u) != measured.has_math) {
        fprintf(stderr,
            "line %s: %s\n  C    w=%u top=%d bottom=%d math=%u\n"
            "  Rust w=%u top=%d bottom=%d math=%u\n",
            where, line, (unsigned)reference.width, (int)reference.top,
            (int)reference.bottom, reference.has_math ? 1u : 0u,
            (unsigned)measured.width, (int)measured.top, (int)measured.bottom,
            (unsigned)measured.has_math);
        ++failures;
    }
    if(d991_ts_line_width(line,calculator_ui_builtin_zh9_font(),
        CALCULATOR_UI_TEXT_FONT_AUTO,1,&scratch)!=reference.width) {
        fprintf(stderr,"width-only mismatch: %s\n",line);++failures;
    }
    /* 整行绘制对拍:中文与公式混排时基线只有一个,错了整行会整体偏移。 */
    d991_lcd_clear_buffer(&lcd, false);
    d991_lcd_clear_buffer(&lcd_reference, false);
    reference_math_text_draw(&lcd_reference, 2, 12, line,
        calculator_ui_builtin_zh9_font(), CALCULATOR_UI_TEXT_FONT_AUTO, true,
        &ctx.math.formula, true);
    calculator_ui_math_text_draw(&lcd, 2, 12, line,
        calculator_ui_builtin_zh9_font(), CALCULATOR_UI_TEXT_FONT_AUTO, true,
        &scratch, true);
    frame_diff(where, "line draw", line, &lcd_reference, &lcd);
    compare_runs(where, line);
}

/* 页面里没出现、但引擎支持的构造。每个 `\命令` 都单独过一遍,命令表漏项
   或判定顺序错位都会在这里变成"C 接受、Rust 拒绝"。 */
static const char *const corpus[] = {
    "$x$",
    "$a+b$",
    "$\\frac{1}{2}$",
    "$\\frac{s+1}{s^2+2s+3}$",
    "$\\frac{\\frac{1}{2}}{3}$",
    "$\\sqrt{2}$",
    "$\\sqrt{s^2+1}$",
    "$\\sqrt{\\frac{a}{b}}$",
    "$s^2+2\\zeta\\omega_n s+\\omega_n^2$",
    "$K_p+K_i/s+K_d s$",
    "$e^{-\\pi\\zeta/\\sqrt{1-\\zeta^2}}$",
    "$\\lim_{s\\to 0} s G(s)$",
    "$\\lg 20-\\lg 2$",
    "$\\mathrm{Im}$",
    "$\\operatorname{sgn}(K)$",
    "$\\rank Q_c$",
    "$a\\,b\\quad c\\qquad d$",
    "$\\begin{array}{lrr}s^2&1&20\\\\s^1&2&0\\\\s^0&20&\\end{array}$",
    "$\\begin{array}{l|cr}a&b&c\\end{array}$",
    "$\\begin{array}{l|rr}\\hline s^2&1&2\\\\s^1&3&0\\\\\\hline s^0&2&0\\\\\\hline\\end{array}$",
    "$\\begin{array}{l|r}\\hline a&\\frac{1}{2}\\\\\\hline b&\\sqrt{3}\\\\\\hline\\end{array}$",
    "$\\{a\\}&b\\%$",
    "由 $D(s)=s^3+4s^2+5s+2$ 得",
    "令 $k=\\pi\\sigma/\\omega_d=0.5$ 得",
    "核验 $D_c=s^2+2s+20$ 首列全正",
    "【答】$K=20$",
    "$a$b$c$",
    "无公式的一行",
    "",
    "$\\times\\cdot\\le\\ge\\neq\\pi\\omega\\alpha\\beta\\gamma\\delta$",
    "$\\epsilon\\zeta\\eta\\theta\\lambda\\mu\\nu\\xi\\rho\\sigma\\tau\\upsilon\\phi\\chi\\psi$",
    "$\\Gamma\\Delta\\Theta\\Lambda\\Xi\\Pi\\Sigma\\Phi\\Psi\\Omega$",
    "$\\pm\\mp\\div\\approx\\equiv\\propto\\infty\\leq\\geq\\ne\\angle$",
    "$\\sum\\prod\\int\\partial\\nabla\\in\\cap\\cup\\land\\lor$",
    "$\\therefore\\because\\leftarrow\\rightarrow\\uparrow\\downarrow\\leftrightarrow$",
    "$\\Leftarrow\\Rightarrow\\Leftrightarrow\\ldots\\cdots$",
    "$\\arcsin\\arccos\\arctan\\sinh\\cosh\\tanh\\lim\\lg\\log\\ln$",
    "$\\arg\\sin\\cos\\tan\\exp\\max\\min\\det\\sgn$",
    "$s_{1}+s^{2}+s_{1}^{2}$",
    "$x^{10}$",
    "$\\frac{a}{b}^{2}$",
    "$\\sqrt{a}_{1}$",
    "$1.5\\times 10^{3}$",
    "$\\begin{array}{c}x\\end{array}$",
};

/* 把每一页的解答行交给对拍。表格项没有存文本,源码按需生成。 */
static void compare_page(const char *where)
{
    char source[CN_TABLE_SOURCE];
    int line;
    for (line = 0; line < ctx.doc_count; ++line) {
        char label[80];
        if (ctx.doc_kind[line] == CN_DOC_ITEM_TABLE) {
            unsigned length = cn_routh_array_source(&ctx, source, sizeof(source));
            if (length == 0u || length >= sizeof(source)) {
                fprintf(stderr, "table %s line %d: source unavailable\n", where, line);
                ++failures;
                continue;
            }
            snprintf(label, sizeof(label), "%s table %d", where, line);
            compare_formula(label, source);
            continue;
        }
        snprintf(label, sizeof(label), "%s line %d", where, line);
        compare_line(label, ctx.doc[line]);
    }
}

/* 课程指南 Q01..Q18:与原有页面同样的行内数学对拍。直接构建指南文档(指南是
 * 静态内容,不依赖参数),ROM 示意图项不含排版文字故跳过;Q03 对照表是按需生成
 * 的数组项,按整行(含 $...$)比较。每段公式仍由 compare_line 内的 compare_runs
 * 逐段解析,整行再各画一次做整帧零容差比较。 */
static void compare_guide(int q)
{
    char where[32];
    int line;
    ctx.class_index = CN_COURSE_CLASS;
    ctx.type_index = q - 1;
    ctx.course_tool_origin = -1;
    ctx.field_count = 0;
    ctx.mode = CN_MODE_FORM;
    cn_build_form(&ctx);
    cn_build_document(&ctx);
    snprintf(where, sizeof(where), "Q%02d", q);
    for (line = 0; line < ctx.doc_count; ++line) {
        char label[80];
        char source[CN_TABLE_SOURCE];
        if (cn_rust_course_figure_height(ctx.doc_kind[line])) continue;
        if (ctx.doc_kind[line] != CN_DOC_ITEM_TEXT) {
            unsigned length = cn_doc_array_source(&ctx, ctx.doc_kind[line],
                source, sizeof(source));
            if (length == 0u || length >= sizeof(source)) {
                fprintf(stderr, "guide %s array %d: source unavailable\n", where, line);
                ++failures;
                continue;
            }
            snprintf(label, sizeof(label), "%s array %d", where, line);
            if(q==3){
                char formula[CN_TABLE_SOURCE];
                size_t source_length=strlen(source);
                if(source_length<3u||source[0]!='$'||source[source_length-1]!='$'||
                   source_length-2u>=sizeof(formula)){
                    fprintf(stderr,"guide %s Q03 table has invalid delimiters/capacity\n",where);
                    ++failures;continue;
                }
                memcpy(formula,source+1,source_length-2u);
                formula[source_length-2u]='\0';
                calculator_ui_latex_status_t reference_status=reference_latex_parse(
                    &ctx.math.formula,formula,NULL);
                calculator_ui_latex_status_t product_status=calculator_ui_latex_parse(
                    &ctx.math.formula,formula,NULL);
                if(reference_status!=CALCULATOR_UI_LATEX_OK||product_status!=CALCULATOR_UI_LATEX_OK){
                    fprintf(stderr,"guide %s Q03 table must parse: reference=%d product=%d\n",
                        where,(int)reference_status,(int)product_status);
                    ++failures;continue;
                }
            }
            compare_line(label, source);
            continue;
        }
        snprintf(label, sizeof(label), "%s line %d", where, line);
        compare_line(label, ctx.doc[line]);
    }
}

/* Course calculation results use the same C/Rust text and LaTeX renderer as
 * the frozen pages. Exercise representative step-model, design, and Q15
 * results so new numeric cards cannot bypass the zero-tolerance parity gate. */
static void compare_course_result(int question)
{
    char where[40];
    ctx.course_tool_origin=question-1;
    ctx.field_count=0;ctx.field_cursor=0;ctx.help_visible=false;
    ctx.doc_top=0;ctx.doc_x=0;ctx.plot_ready=false;
    if(question==2){ctx.class_index=CN_COURSE_CLASS;ctx.type_index=1;}
    else if(question==15){ctx.class_index=1;ctx.type_index=2;}
    else if(question==16){ctx.class_index=CN_COURSE_CLASS;ctx.type_index=15;}
    else {++failures;return;}
    cn_build_form(&ctx);
    if(question==2){
        cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"2");
        cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"0");
        cn_str_copy(ctx.fields[2].text,CN_FIELD_TEXT,"8");
    }else if(question==15){
        cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"2");
        cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"3");
    }else{
        cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"2");
        cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"3");
        cn_str_copy(ctx.fields[2].text,CN_FIELD_TEXT,"4");
        cn_str_copy(ctx.fields[3].text,CN_FIELD_TEXT,"0.6");
    }
    cn_build_document(&ctx);
    if(ctx.doc_count<=0){fprintf(stderr,"course Q%02d result missing\n",question);++failures;return;}
    snprintf(where,sizeof(where),"course Q%02d result",question);
    compare_page(where);
}

/* C 与 Rust 的容量、解析结构体尺寸必须一致:容量不足时两侧的截断点不同,
 * 排版结果会不等;布局不同则下面把工作区当 C 结构读的检查没有意义。 */
static void check_layout(void)
{
    uint32_t values[10];
    static const struct {
        const char *name;
        uint32_t value;
    } expected[] = {
        {"capacity_nodes", CALCULATOR_UI_LATEX_MAX_NODES},
        {"capacity_text", CALCULATOR_UI_LATEX_MAX_TEXT},
        {"capacity_arrays", CALCULATOR_UI_LATEX_MAX_ARRAYS},
        {"capacity_rows", CALCULATOR_UI_LATEX_MAX_ROWS},
        {"capacity_columns", CALCULATOR_UI_LATEX_MAX_COLUMNS},
        {"capacity_input", CALCULATOR_UI_LATEX_MAX_INPUT},
        {"size_document", sizeof(calculator_ui_latex_t)},
        {"size_node", sizeof(calculator_ui_latex_node_t)},
        {"size_array", sizeof(calculator_ui_latex_array_t)},
        {"align_document", _Alignof(calculator_ui_latex_t)},
    };
    uint32_t count = d991_ts_abi_probe(values);
    unsigned index;
    if (count != 10u) {
        fprintf(stderr, "typeset ABI: probe returned %u entries\n", (unsigned)count);
        ++failures;
        return;
    }
    for (index = 0u; index < 10u; ++index) {
        if (values[index] != expected[index].value) {
            fprintf(stderr, "typeset ABI %s: rust=%u c=%u\n", expected[index].name,
                    (unsigned)values[index], (unsigned)expected[index].value);
            ++failures;
        }
    }
}

static int fragment_benchmark(void)
{
    static const char *const samples[]={
        "系统稳定要求劳斯表首列全部为正",
        "(1) 由 $D(s)=s^3+4s^2+5s+2$ 得",
        "首列全正：$2>0$、$K>0$"
    };
    char output[96];unsigned i,j;clock_t start;volatile size_t checksum=0;
    start=clock();
    for(i=0;i<10000;++i)for(j=0;j<3;++j)
        checksum+=reference_fragment(samples[j],output,sizeof(output),186,calculator_ui_builtin_zh9_font());
    printf("fragment frozen C 30000 lines: %.3f ms\n",1000.0*(clock()-start)/CLOCKS_PER_SEC);
    start=clock();
    for(i=0;i<10000;++i)for(j=0;j<3;++j)
        checksum+=d991_ts_fragment_line(samples[j],calculator_ui_builtin_zh9_font(),
            CALCULATOR_UI_TEXT_FONT_AUTO,1,&scratch,output,sizeof(output),186);
    printf("fragment Rust 30000 lines: %.3f ms; checksum=%u\n",
        1000.0*(clock()-start)/CLOCKS_PER_SEC,(unsigned)checksum);
    return 0;
}

int main(int argc,char **argv)
{
    const d991_native_api_t api = {
        .version = D991_NATIVE_API_VERSION, .size = sizeof(d991_native_api_t),
        .canvas_clear = clear, .canvas_text = text, .canvas_latex = text,
        .canvas_present = present
    };
    int category, type;
    size_t index;

    if (d991_ts_scratch_bytes() > sizeof(scratch)) {
        fprintf(stderr, "scratch too small: need %u, have %u\n",
                (unsigned)d991_ts_scratch_bytes(), (unsigned)sizeof(scratch));
        return 1;
    }
    if(argc>1 && strcmp(argv[1],"--benchmark")==0)return fragment_benchmark();
    check_layout();
    compare_line("time derivatives","$y(t),\\dot{y}(t),\\ddot{y}(t),\\dddot{y}(t)$");
    compare_line("input derivatives","$r(t),\\dot{r}(t),\\ddot{r}(t)$");
    {
        char source[CN_TABLE_SOURCE];
        if(cn_doc_array_source(&ctx,7,source,sizeof(source))==0)++failures;
        else compare_line("Q03 table",source);
    }
    compare_fragments("");compare_fragments("$$");compare_fragments("$s^");
    compare_fragments("甲$\\bad{x}$乙$s^2$丙");
    compare_fragments("\xff\xe4\xb8\xad");
    if (failures != 0u) return 1;
    app = d991_native_descriptor();
    if (app->context_size != sizeof(ctx)) {
        fprintf(stderr, "context size mismatch\n");
        return 1;
    }
    if (!app->init((d991_native_context_t *)&ctx, &api)) {
        fprintf(stderr, "init failed\n");
        return 1;
    }
    for (index = 0u; index < sizeof(corpus) / sizeof(corpus[0]); ++index)
        compare_line("corpus", corpus[index]);

    /* 保留通用解题的排版语料。课件菜单由 control_ui_tests 走实际按键。 */
    for (category = 0; category < CN_CLASS_COUNT; ++category) {
        if (category == CN_COURSE_CLASS) continue;
        for (type = 0; type < cn_type_count(category); ++type) {
            char where[32];
            ctx.class_index = category;
            ctx.type_index = type;
            ctx.field_count = ctx.field_cursor = 0;
            cn_build_form(&ctx);
            cn_build_document(&ctx);
            if (ctx.doc_count <= 0) {
                fprintf(stderr, "page %d.%d has no content\n", category + 1, type + 1);
                return 1;
            }
            snprintf(where, sizeof(where), "%d.%d", category + 1, type + 1);
            compare_page(where);
        }
    }

    /* 课件指南共用行内排版引擎,同样纳入零容差对拍;ROM 示意图是
     * 固定几何,不含排版文字,Q03 对照表按整行比较。 */
    for (type = 1; type <= 32; ++type)
        if (type <= 17 || type >= 21) compare_guide(type);

    compare_course_result(2);
    compare_course_result(15);
    compare_course_result(16);

    printf("typeset parity: %u lines, %u formulas, %u frames, %u fragments, %u failures\n",
           compared_lines, compared_formulas, compared_frames, compared_fragments, failures);
    if (compared_lines < 200u || compared_formulas < 60u || compared_frames < 480u) {
        fprintf(stderr, "coverage too small: the page walk did not run\n");
        return 1;
    }
    return failures == 0u ? 0 : 1;
}
