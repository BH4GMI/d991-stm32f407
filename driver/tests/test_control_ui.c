#include "control_native_internal.h"
#include "calculator_ui_math_text.h"
#include "calculator_ui_text_engine.h"
#include "calculator_ui_zh_font.h"
#include "calculator_ui_zh9_font.h"
#include "d991_native_lcd_adapter.h"
#include "d991_power_policy.h"
#include "d991_course_guide.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

extern const d991_native_descriptor_t *d991_native_descriptor(void);
extern bool d991_control_needs_poll(const d991_native_context_t *context);
static cn_context_t ctx;
static d991_lcd_t lcd;
static const d991_native_descriptor_t *app;
static const char *output_dir;
static bool capture_only;
static unsigned draws;
static unsigned default_width_failures;
static unsigned work_notifications;
static void work_notification(void) { ++work_notifications; }

static bool clear(void *unused, bool black)
{
    (void)unused;
    d991_lcd_clear_buffer(&lcd, black);
    draws = 0;
    return true;
}

static bool text(void *unused, int16_t x, int16_t y, const char *s,
                 size_t length, bool black)
{
    char buf[256];
    calculator_ui_text_metrics_t metrics;
    calculator_ui_text_diagnostics_t diag;
    (void)unused;
    assert(length < sizeof(buf));
    memcpy(buf, s, length);
    buf[length] = '\0';
    assert(strchr(buf, '^') == NULL);
    if (!capture_only) {
        assert(calculator_ui_text_measure(buf, calculator_ui_builtin_zh_font(),
            CALCULATOR_UI_TEXT_FONT_AUTO, true, &metrics));
        assert(x >= 0 && x + metrics.width <= 192);
        assert(y >= metrics.height + 1 && y < 64);
        assert(calculator_ui_text_diagnose(buf, calculator_ui_builtin_zh_font(),
            CALCULATOR_UI_TEXT_FONT_AUTO, &diag));
        assert(diag.invalid_utf8_count == 0 && diag.missing_glyph_count == 0);
    }
    calculator_ui_text_draw(&lcd, x, y, buf, calculator_ui_builtin_zh_font(),
        CALCULATOR_UI_TEXT_FONT_AUTO, true, black, false);
    ++draws;
    return true;
}

static bool present(void *unused, uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    (void)unused; (void)x; (void)y; (void)w; (void)h;
    return true;
}

static void key(unsigned row, unsigned col)
{
    d991_native_input_event_t event = {(row << 16) | (col << 8) | 1u, 0};
    app->on_event((d991_native_context_t *)&ctx, &event);
    app->step((d991_native_context_t *)&ctx);
}

static void general_model(int nd,int dd,const char *const *num,const char *const *den)
{
    int i;
    char value[8];
    ctx.class_index=CN_COURSE_CLASS;ctx.type_index=19;ctx.field_count=0;ctx.course_tool_origin=-1;
    cn_build_form(&ctx);
    snprintf(value,sizeof(value),"%d",nd);cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,value);
    snprintf(value,sizeof(value),"%d",dd);cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,value);
    cn_build_form(&ctx);
    for(i=0;i<=nd;++i)cn_str_copy(ctx.fields[2+i].text,CN_FIELD_TEXT,num[i]);
    for(i=0;i<=dd;++i)cn_str_copy(ctx.fields[3+nd+i].text,CN_FIELD_TEXT,den[i]);
}

static void type_number(const char *s)
{
    while(*s) {
        char c=*s++;
        if(c>='1'&&c<='9'){unsigned d=(unsigned)(c-'1');key(7-d/3,d%3);}
        else if(c=='0')key(8,0);
        else if(c=='.')key(8,1);
        else if(c=='-')key(7,4);
        else if(c=='/')key(6,3);
        else assert(0);
    }
}

static d991_native_canvas_t plot_canvas(void)
{
    d991_native_canvas_t canvas;
    static d991_native_lcd_adapter_t adapter;
    static d991_native_api_t api;
    d991_native_lcd_adapter_bind(&adapter,&lcd,&api,&canvas);
    assert(canvas.width==192 && canvas.height==64 && canvas.stride==192);
    return canvas;
}

/* The Nyquist view draws straight into the page-major framebuffer and is
   continued over several native turns, so a single render call only covers
   the first 32 of 257 frequency samples. */
static void plot_frames(void)
{
    d991_native_canvas_t canvas = plot_canvas();
    d991_native_context_t *native = (d991_native_context_t *)&ctx;
    unsigned turn;
    ctx.dirty = true;
    for (turn = 0; turn < 1100u && ctx.plot_index < cn_plot_sample_count(&ctx); ++turn) {
        assert(d991_control_needs_poll(native));
        app->render(native, &canvas);
    }
    assert(ctx.plot_index == cn_plot_sample_count(&ctx));
    assert(!d991_control_needs_poll(native));
}

static void save_lcd(const char *name)
{
    char path[512];
    FILE *file;
    unsigned x, y;
    if (output_dir == NULL) return;
    (void)snprintf(path, sizeof(path), "%s/%s.pgm", output_dir, name);
    file = fopen(path, "wb");
    assert(file != NULL);
    fprintf(file, "P5\n768 256\n255\n");
    for (y = 0; y < 256; ++y)
        for (x = 0; x < 768; ++x)
            fputc(d991_lcd_get_raw_pixel(&lcd, x / 4, y / 4) ? 0 : 255, file);
    fclose(file);
}

static void frame(const char *name)
{
    if (ctx.mode == CN_MODE_PLOT && !ctx.help_visible) {
        plot_frames();
        /* Plot frames bypass canvas_text and draw into the framebuffer
           directly, so "something was drawn" means visible pixels. */
        {
            unsigned x, y;
            bool ink = false;
            for (y = 0; y < D991_LCD_RAM_HEIGHT && !ink; ++y)
                for (x = 0; x < D991_LCD_WIDTH; ++x)
                    if (d991_lcd_get_raw_pixel(&lcd, x, y)) { ink = true; break; }
            assert(ink);
        }
    } else {
        ctx.dirty = true;
        {d991_native_canvas_t canvas=plot_canvas();app->render((d991_native_context_t *)&ctx, &canvas);}
        /* A viewport containing only a formula is drawn into the canvas. */
        if(ctx.mode==CN_MODE_DOC) {
            unsigned x,y;
            bool body_ink=false;
            for(y=1;y<64;++y)for(x=0;x<190;++x)
                if(d991_lcd_get_raw_pixel(&lcd,x,y))body_ink=true;
            assert(cn_document_height(&ctx)>0 && body_ink);
        }
    }
    save_lcd(name);
}

int main(int argc, char **argv)
{
    const d991_native_api_t api = {
        .version = D991_NATIVE_API_VERSION, .size = sizeof(d991_native_api_t),
        .canvas_clear = clear, .canvas_text = text, .canvas_latex = text,
        .canvas_present = present
    };
    int i;
    if (argc > 1) output_dir = argv[1];
    if (argc > 2 && strcmp(argv[2], "--capture-only") == 0) capture_only = true;
    app = d991_native_descriptor();
    assert(app->context_size == sizeof(ctx));
    assert(app->init((d991_native_context_t *)&ctx, &api));
    d991_control_set_work_hook(work_notification);
    frame("classes_first");
    assert(work_notifications > 0);
    assert(!d991_control_needs_poll((const d991_native_context_t *)&ctx));
    {
        unsigned before = work_notifications;
        d991_native_canvas_t canvas = plot_canvas();
        app->step((d991_native_context_t *)&ctx);
        app->render((d991_native_context_t *)&ctx, &canvas);
        assert(work_notifications == before); /* idle poll must not boost */
        key(1,2);
        assert(work_notifications > before); /* work boosts before handling */
        key(0,3); /* restore selection */
    }
    {
        static const int questions[][6] = {
            {4, 6, 7, 8, 9}, {13, 14}, {2, 3, 21, 22, 23, 24},
            {15, 16, 17}, {12, 25}, {1, 26, 27, 28, 29}, {10, 11}, {30, 31, 32},
        };
        int chapter, item;
        assert(strcmp(cn_menu_name(0), "1 公式速查") == 0);
        assert(strcmp(cn_menu_item_name(0, 0), "二阶超调与响应时间") == 0);
        assert(strcmp(cn_menu_item_name(0, 1), "由传函求幅值相角") == 0);
        assert(strcmp(cn_menu_item_name(0, 2), "伯德图识别零点极点") == 0);
        for (chapter = 1; chapter < CN_CLASS_COUNT; ++chapter) {
            key(1, 2);
            assert(ctx.class_cursor == chapter);
            key(8, 4);
            assert(ctx.mode == CN_MODE_TYPE && ctx.type_cursor == 0);
            for (item = 0; item < 6 && questions[chapter-1][item]; ++item) {
                key(8, 4);
                assert(ctx.mode == CN_MODE_DOC && ctx.class_index == CN_COURSE_CLASS);
                assert(ctx.type_index == questions[chapter-1][item]-1 && ctx.doc_count > 0);
                key(5, 4);
                assert(ctx.mode == CN_MODE_TYPE && ctx.type_cursor == item);
                key(1, 2);
            }
            assert(ctx.type_cursor == item-1);
            key(5, 4);
            assert(ctx.mode == CN_MODE_CLASS);
        }
        frame("classes_last");
    }
    {
        static const char *const concept_titles[] = {
            "控制系统性能要求", "典型闭环框图", "稳定性与特征根", "两种固有频率",
            "幅值与相位穿越频率", "幅值与相位裕量", "Nyquist 稳定判据",
            "降低稳态误差", "开环与闭环比较",
        };
        const int last = cn_menu_count(0) - 1;
        const int count = (int)(sizeof(concept_titles) / sizeof(concept_titles[0]));
        assert(cn_rust_concept_count() == count);
        for (i = 1; i < CN_CLASS_COUNT; ++i) key(0, 3);
        key(8, 4);
        for (i = 0; i <= last; ++i) key(1, 2);
        assert(ctx.type_cursor == last && last == cn_rust_quick_count());
        assert(strcmp(cn_menu_item_name(0, last), "概念题") == 0);
        key(8, 4);
        key(0, 3);
        for (i = 0; i < count; ++i) {
            int line;
            assert(ctx.mode == CN_MODE_CONCEPT_MENU && ctx.concept_cursor == i);
            key(8, 4);
            assert(ctx.mode == CN_MODE_DOC && ctx.class_index == CN_CONCEPT_CLASS);
            assert(ctx.type_index == i && ctx.doc_count > 1 && !ctx.doc_overflow);
            assert(ctx.field_count == 0 && !ctx.plot_ready && ctx.doc_top == 0);
            assert(strcmp(ctx.doc[0], concept_titles[i]) == 0);
            assert((cn_rust_course_figure_height(ctx.doc_kind[1]) > 0) == (i == 1 || i == 6));
            for (line = 0; line < ctx.doc_count; ++line) {
                calculator_ui_math_text_metrics_t metrics;
                if (ctx.doc_kind[line] != CN_DOC_ITEM_TEXT) continue;
                assert(calculator_ui_math_text_measure(
                    ctx.doc[line], calculator_ui_builtin_zh9_font(), CN_DOC_FONT,
                    true, &ctx.math.formula, &metrics));
                if (metrics.width > CN_DOC_TEXT_W) {
                    fprintf(stderr, "concept %d line %d too wide (%d px): %s\n",
                            i + 1, line + 1, metrics.width, ctx.doc[line]);
                    ++default_width_failures;
                }
            }
            key(5, 4);
            assert(ctx.mode == CN_MODE_CONCEPT_MENU && ctx.concept_cursor == i);
            key(1, 2);
        }
        assert(ctx.concept_cursor == count - 1);
        key(5, 4);
        assert(ctx.mode == CN_MODE_TYPE && ctx.type_cursor == last);
        key(5, 4);
        assert(ctx.mode == CN_MODE_CLASS && ctx.class_cursor == 0);
    }
    /* Routh's default cubic: capture the array and following conclusion. */
    ctx.help_visible = false;
    ctx.class_index = 0; ctx.type_index = 0; ctx.field_count = 0;
    cn_build_form(&ctx);
    cn_build_document(&ctx);
    ctx.mode = CN_MODE_DOC; ctx.doc_top = 3 * CN_DOC_TEXT_H;
    frame("routh_table");
    if (capture_only) return 0;
    ctx.doc_top = 0;
    frame("routh_equation");
    for (i = 0; i < cn_document_height(&ctx); i += CN_DOC_TEXT_H) {
        ctx.doc_top = i;
        ctx.dirty = true;
        app->render((d991_native_context_t *)&ctx, NULL);
    }
    {
        int category, type, line;
        for (category = 0; category < CN_CLASS_COUNT; ++category) {
            for (type = 0; type < cn_type_count(category); ++type) {
                if (category == CN_COURSE_CLASS) continue;
                ctx.class_index = category;
                ctx.type_index = ctx.type_cursor = type;
                ctx.course_tool_origin = -1;
                ctx.field_count = ctx.field_cursor = 0;
                memset(ctx.parameter_method, 0, sizeof(ctx.parameter_method));
                ctx.mode = CN_MODE_FORM;
                cn_build_form(&ctx);
                if (!ctx.field_count) {
                    cn_build_document(&ctx);
                    ctx.mode = CN_MODE_DOC;
                }
                printf("case %d.%d fields %d\n", category + 1, type + 1, ctx.field_count);
                if (category < CN_COURSE_CLASS) {
                    char name[32];
                    snprintf(name, sizeof(name), "legacy_%d_%d_form", category + 1, type + 1);
                    frame(name);
                }
                while (ctx.mode == CN_MODE_FORM) key(8, 4);
                assert(ctx.mode == CN_MODE_DOC && ctx.doc_count > 0);
                assert(strcmp(ctx.doc[0], "参数格式错误：") != 0);
                assert(strcmp(ctx.doc[0], "请输入范围内的整数") != 0);
                if (category != CN_COURSE_CLASS) {
                    char name[32];
                    int formula_index=-1,physical=0;
                    int has_step = 0, has_answer = 0, has_question = 0;
                    for(line=0;line<ctx.doc_count;++line) {
                        /* Homework shape: the statement already stands on the
                           input page, so a solution page opens with numbered
                           steps and closes with an answer.  A page that lost
                           the steps reads as a bare conclusion. */
                        if (strncmp(ctx.doc[line], "(1)", 3) == 0) has_step = 1;
                        if (strncmp(ctx.doc[line], "【题】", strlen("【题】")) == 0)
                            has_question = 1;
                        if (strncmp(ctx.doc[line], "【答】", strlen("【答】")) == 0)
                            has_answer = 1;
                        /* Every line is measured through the inline-math layer:
                           a formula that fails to parse falls back to literal
                           "$...$" there, which the return value reports. */
                        if (ctx.doc_kind[line] == CN_DOC_ITEM_TEXT) {
                            calculator_ui_math_text_metrics_t inline_metrics;
                            if (category == CN_QUICK_CLASS && formula_index < 0 &&
                                strchr(ctx.doc[line], '$') != NULL) formula_index = physical;
                            if (!calculator_ui_math_text_measure(
                                    ctx.doc[line], calculator_ui_builtin_zh_font(),
                                    CALCULATOR_UI_TEXT_FONT_AUTO, true,
                                    &ctx.math.formula, &inline_metrics)) {
                                fprintf(stderr, "unparseable line at %d.%d line %d: %s\n",
                                        category + 1, type + 1, line, ctx.doc[line]);
                                assert(0);
                            }
                            assert(calculator_ui_math_text_measure(
                                ctx.doc[line], calculator_ui_builtin_zh9_font(),
                                CALCULATOR_UI_TEXT_FONT_AUTO, true,
                                &ctx.math.formula, &inline_metrics));
                            if (inline_metrics.width > CN_DOC_TEXT_W) {
                                ++default_width_failures;
                                fprintf(stderr,"default line too wide at %d.%d line %d (%d px): %s\n",
                                    category+1,type+1,line,inline_metrics.width,ctx.doc[line]);
                            }
                        }
                        if(strstr(ctx.doc[line],"公式排版失败")!=NULL)fprintf(stderr,"invalid formula at %d.%d line %d\n",category+1,type+1,line);
                        assert(strstr(ctx.doc[line],"公式排版失败")==NULL);
                        {   /* A stray '$' splits the line into runs of the wrong
                               parity and the tail renders as literal maths. */
                            int dollars = 0;
                            const char *p;
                            for (p = ctx.doc[line]; *p; ++p)
                                if (*p == '$') ++dollars;
                            if (dollars & 1)
                                fprintf(stderr, "odd '$' at %d.%d line %d: %s\n",
                                        category + 1, type + 1, line, ctx.doc[line]);
                            assert((dollars & 1) == 0);
                        }
                        if(ctx.doc[line][0]=='$') {
                            calculator_ui_latex_metrics_t m;calculator_ui_text_diagnostics_t d;
                            assert(calculator_ui_latex_parse(&ctx.math.formula,ctx.doc[line]+1,NULL)==CALCULATOR_UI_LATEX_OK);
                            assert(calculator_ui_latex_measure(&ctx.math.formula,calculator_ui_builtin_zh_font(),CN_DOC_FONT,&m)==CALCULATOR_UI_LATEX_OK);
                            assert(calculator_ui_latex_diagnose(&ctx.math.formula,calculator_ui_builtin_zh_font(),CALCULATOR_UI_TEXT_FONT_AUTO,&d));
                            assert(d.invalid_utf8_count==0&&d.missing_glyph_count==0);
                            if(formula_index<0)formula_index=physical;
                        }
                        physical+=ctx.doc_height[line];
                    }
                    if (category == CN_QUICK_CLASS) {
                        assert(ctx.field_count == 0 && !ctx.plot_ready && formula_index >= 0);
                        assert(strcmp(ctx.doc[0], cn_type_name(category, type)) == 0);
                        if (type == 0) {
                            assert(strstr(ctx.doc[1], "0<ζ<1") != NULL);
                            assert(strstr(ctx.doc[2], "$M_p=") != NULL);
                            assert(strstr(ctx.doc[3], "$t_p=") != NULL);
                            assert(strstr(ctx.doc[4], "±5% 调节时间 $t_s≈") != NULL);
                            assert(strstr(ctx.doc[5], "±2% 调节时间 $t_s≈") != NULL);
                            assert(strstr(ctx.doc[6], "$T_d=") != NULL);
                            assert(strstr(ctx.doc[7], "$N≈\\frac{t_s}{T_d}$") != NULL);
                        }
                    } else {
                        assert(has_question && has_step && has_answer);
                    }
                    assert(!ctx.doc_overflow);
                    snprintf(name, sizeof(name), category == CN_QUICK_CLASS ?
                             "quick_%d_%d_doc" : "legacy_%d_%d_doc", category + 1, type + 1);
                    frame(name);
                    if(formula_index>=0){ctx.doc_top=formula_index;snprintf(name,sizeof(name),"legacy_%d_%d_math",category+1,type+1);frame(name);}
                    if(ctx.plot_ready){ctx.mode=CN_MODE_PLOT;ctx.plot_index=0;snprintf(name,sizeof(name),"legacy_%d_%d_plot",category+1,type+1);frame(name);ctx.mode=CN_MODE_DOC;}
                }
                for (line = 0; line < cn_document_height(&ctx); line += CN_DOC_TEXT_H) {
                    ctx.doc_top = line;
                    ctx.dirty = true;
                    {d991_native_canvas_t canvas=plot_canvas();app->render((d991_native_context_t *)&ctx, &canvas);}
                }
                key(5, 4);
                if (ctx.mode == CN_MODE_FORM) key(5, 4);
                assert(ctx.mode == CN_MODE_TYPE && ctx.type_cursor == type);
            }
        }
        {
            /* The Routh table is a document item of its own kind whose source is
               built on demand, and it must be a real LaTeX array: measured, not
               aligned text, so the columns line up and the block stays compact. */
            char source[CN_TABLE_SOURCE];
            unsigned length;
            calculator_ui_latex_metrics_t table_metrics;
            int line, saw_table = 0;
            ctx.mode = CN_MODE_CLASS;
            ctx.class_index = 0;
            ctx.type_index = 0;
            ctx.field_count = 0;
            cn_build_form(&ctx);
            cn_build_document(&ctx);
            for (line = 0; line < ctx.doc_count; ++line) {
                if (ctx.doc_kind[line] != CN_DOC_ITEM_TABLE) continue;
                saw_table = 1;
                assert(ctx.doc[line][0] == '\0');
                length = cn_routh_array_source(&ctx, source, sizeof(source));
                assert(length > 0 && length < sizeof(source));
                assert(strncmp(source, "$\\begin{array}", 13) == 0);
                assert(calculator_ui_latex_parse(&ctx.math.formula, source + 1, NULL) ==
                       CALCULATOR_UI_LATEX_OK);
                assert(calculator_ui_latex_measure(&ctx.math.formula,
                       calculator_ui_builtin_zh_font(), CN_DOC_FONT, &table_metrics) ==
                       CALCULATOR_UI_LATEX_OK);
                /* The layout adds the row's own leading; the array alone must be
                   tall enough for its rows and still fit well inside a screen. */
                assert(table_metrics.height <= ctx.doc_height[line]);
                assert(ctx.doc_height[line] >= 30 && ctx.doc_height[line] <= 60);
            }
            assert(saw_table);
        }
        {
            /* K is entered where it appears: coefficients without K, then the
               power that carries K and its coefficient. */
            int i, saw_answer = 0, saw_table = 0, saw_origin = 0;
            static const char *const coefficients[5] = {"1", "3", "3", "2", "0"};
            assert(cn_type_count(0) == 4);
            ctx.class_index = 0;
            ctx.type_index = 1;
            ctx.field_count = 0;
            cn_build_form(&ctx);
            cn_str_copy(ctx.fields[0].text, CN_FIELD_TEXT, "4");
            cn_build_form(&ctx);
            assert(ctx.field_count == 8);
            for (i = 0; i < 5; ++i)
                cn_str_copy(ctx.fields[1 + i].text, CN_FIELD_TEXT, coefficients[i]);
            cn_str_copy(ctx.fields[6].text, CN_FIELD_TEXT, "0");
            cn_str_copy(ctx.fields[7].text, CN_FIELD_TEXT, "1");
            cn_build_document(&ctx);
            for (i = 0; i < ctx.doc_count; ++i) {
                if (strstr(ctx.doc[i], "0<K<\\frac{14}{9}") != NULL) saw_answer = 1;
                if (strstr(ctx.doc[i], "有原点根") != NULL) saw_origin = 1;
                if (ctx.doc_kind[i] == CN_DOC_ITEM_TABLE) {
                    char source[CN_TABLE_SOURCE];
                    assert(cn_routh_array_source(&ctx, source, sizeof(source)) > 0);
                    assert(strstr(source, "s^4&1&3&K") != NULL);
                    assert(strstr(source, "s^1&2-\\frac{9}{7}K") != NULL);
                    saw_table = 1;
                }
            }
            assert(saw_answer && saw_table && saw_origin);
        }
        {
            /* Rust byte overflow may happen before the document slots fill. */
            int field;
            ctx.class_index=0; ctx.type_index=0; ctx.field_count=0;
            cn_build_form(&ctx);
            cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"12");
            cn_build_form(&ctx);
            for(field=1;field<ctx.field_count;++field)
                cn_str_copy(ctx.fields[field].text,CN_FIELD_TEXT,"123456");
            cn_build_document(&ctx);
            assert(ctx.doc_overflow && !ctx.plot_ready && ctx.doc_count==1);
            assert(strcmp(ctx.doc[0],"【答】完整过程超出容量，请简化")==0);
        }
        {
            /* A 4x5 script has to sit against its base: hanging it entirely
               below the baseline made "s1" read as two separate letters. */
            calculator_ui_math_text_metrics_t plain, sub, sup;
            assert(calculator_ui_math_text_measure("$s$", calculator_ui_builtin_zh_font(),
                CALCULATOR_UI_TEXT_FONT_AUTO, true, &ctx.math.formula, &plain));
            assert(calculator_ui_math_text_measure("$s_1$", calculator_ui_builtin_zh_font(),
                CALCULATOR_UI_TEXT_FONT_AUTO, true, &ctx.math.formula, &sub));
            assert(calculator_ui_math_text_measure("$s^2$", calculator_ui_builtin_zh_font(),
                CALCULATOR_UI_TEXT_FONT_AUTO, true, &ctx.math.formula, &sup));
            assert(sub.bottom >= plain.bottom);
            assert(sub.bottom <= plain.bottom + 2);
            assert(sup.top <= plain.top - 2);
        }
        /* Routh coefficient edits survive a trip back to the unchanged order. */
        ctx.mode = CN_MODE_FORM;
        ctx.class_index = ctx.type_index = ctx.field_count = ctx.field_cursor = 0;
        cn_build_form(&ctx);
        key(8, 4);
        key(5, 0);
        key(0, 2); key(1, 3);
        assert(ctx.field_cursor == 1 && strcmp(ctx.fields[1].text, "7") == 0);
        key(0, 3); key(8, 4);
        assert(ctx.field_cursor == 1 && strcmp(ctx.fields[1].text, "7") == 0);
        key(8, 2);
        while (ctx.mode == CN_MODE_FORM) key(8, 4);
        assert(strcmp(ctx.doc[0], "参数格式错误：") == 0);
        key(5, 4);
        assert(ctx.mode == CN_MODE_FORM && ctx.field_cursor == 1);
        key(0, 3); key(8, 0); key(8, 4);
        assert(ctx.mode == CN_MODE_DOC && strcmp(ctx.doc[0], "请输入范围内的整数") == 0);
        key(5, 4); key(7, 1); key(8, 4);
        assert(ctx.mode == CN_MODE_FORM && ctx.field_cursor == 1 && ctx.field_count == 4);
        {
            int i, saw_stable = 0, saw_step = 0;
            ctx.class_index = CN_COURSE_CLASS;
            ctx.type_index = 19;
            ctx.mode = CN_MODE_FORM;
            ctx.field_count = 0;
            cn_build_form(&ctx);
            cn_build_document(&ctx);
            for (i = 0; i < ctx.doc_count; ++i) {
                if (strcmp(ctx.doc[i], "结论：闭环渐近稳定") == 0) saw_stable = 1;
                if (strcmp(ctx.doc[i], "阶跃误差=0.5") == 0) saw_step = 1;
            }
            assert(saw_stable && saw_step);
            assert(strcmp(ctx.doc[3], "斜坡误差无界") == 0);
            cn_str_copy(ctx.fields[0].text, CN_FIELD_TEXT, "1/x");
            cn_build_document(&ctx);
            saw_stable = 0;
            for (i = 0; i < ctx.doc_count; ++i)
                if (strstr(ctx.doc[i], "参数格式错误") != NULL) saw_stable = 1;
            assert(saw_stable);
            general_model(0,1,(const char *[]){"1"},(const char *[]){"-1","1"});
            cn_build_document(&ctx);
            saw_stable = 0;
            for (i = 0; i < ctx.doc_count; ++i)
                if (strstr(ctx.doc[i], "未达到渐近稳定") != NULL) saw_stable = 1;
            assert(saw_stable);
            general_model(0,1,(const char *[]){"-1"},(const char *[]){"1","1"});
            cn_build_document(&ctx);
            assert(strcmp(ctx.doc[1], "结论：未达到渐近稳定") == 0);
            general_model(0,1,(const char *[]){"1"},(const char *[]){"1","0"});
            cn_build_document(&ctx);
            assert(strcmp(ctx.doc[2], "阶跃误差=0") == 0);
            assert(strcmp(ctx.doc[3], "斜坡误差=1") == 0);
            general_model(1,2,(const char *[]){"1","1"},(const char *[]){"1","1","1"});
            cn_build_document(&ctx);
            saw_stable = 0;
            for (i = 0; i < ctx.doc_count; ++i)
                if (strstr(ctx.doc[i], "含零点") != NULL) saw_stable = 1;
            assert(saw_stable);
            general_model(0,2,(const char *[]){"0"},(const char *[]){"1","1","1"});
            cn_build_document(&ctx);
            saw_stable = 0;
            for (i = 0; i < ctx.doc_count; ++i)
                if (strstr(ctx.doc[i], "分子为0") != NULL) saw_stable = 1;
            assert(saw_stable);
            general_model(2,1,(const char *[]){"1","1","1"},(const char *[]){"1","1"});
            cn_build_document(&ctx);
            saw_stable = 0;
            for (i = 0; i < ctx.doc_count; ++i)
                if (strstr(ctx.doc[i], "分子次数") != NULL) saw_stable = 1;
            assert(saw_stable);
            general_model(1,2,(const char *[]){"2","3"},(const char *[]){"4","0","5"});
            cn_str_copy(ctx.fields[0].text, CN_FIELD_TEXT, "0.1e1");
            cn_str_copy(ctx.fields[1].text, CN_FIELD_TEXT, "0.2e1");
            cn_build_form(&ctx);
            assert(ctx.field_count==7 && strcmp(ctx.fields[2].text,"2")==0);
            assert(strcmp(ctx.fields[3].text,"3")==0 && strcmp(ctx.fields[5].text,"0")==0);
            cn_build_document(&ctx);
            assert(ctx.plot_num[0]==3 && ctx.plot_num[1]==2);
            assert(ctx.plot_den[0]==5 && ctx.plot_den[1]==0 && ctx.plot_den[2]==4);
            general_model(12,12,(const char *[]){"1","0","0","0","0","0","0","0","0","0","0","0","1"},
                (const char *[]){"1","0","0","0","0","0","0","0","0","0","0","0","2"});
            assert(ctx.field_count==28 && cn_structural_field_count(&ctx)==2);
        }
        ctx.class_index = CN_COURSE_CLASS;
        ctx.type_index = 19;
        ctx.type_cursor = 19;
        ctx.mode = CN_MODE_TYPE;
        frame("course_types_last");
        ctx.field_count=0;
        cn_build_form(&ctx);
        cn_build_document(&ctx);
        ctx.mode = CN_MODE_PLOT;
        ctx.plot_center = 0.0;
        ctx.plot_span = 1.0;
        key(5, 3);
        assert(ctx.plot_center == -0.5 && ctx.plot_span == 3.0);
        ctx.class_index = 1; ctx.type_index = 0; ctx.field_count = 0;
        cn_build_form(&ctx);
        cn_str_copy(ctx.fields[0].text, CN_FIELD_TEXT, "1e+");
        cn_build_document(&ctx);
        assert(strcmp(ctx.doc[0], "参数格式错误：") == 0);
        cn_str_copy(ctx.fields[0].text, CN_FIELD_TEXT, "1e9999999999999");
        cn_build_document(&ctx);
        assert(strcmp(ctx.doc[0], "参数格式错误：") == 0);
    }
    {
        /* Real matrix keys: solve the leading model coefficient from 2x+3=11,
           confirm it, then build the transfer function with that value. */
        ctx.class_index=5;ctx.type_index=2;ctx.field_count=0;ctx.field_cursor=0;
        ctx.mode=CN_MODE_FORM;ctx.help_visible=false;cn_build_form(&ctx);
        key(8,4);key(8,4);
        assert(ctx.field_cursor==2);
        key(1,1);assert(ctx.mode==CN_MODE_SOLVER);
        key(8,4);type_number("2");key(8,4);type_number("3");key(8,4);type_number("11");key(8,4);
        assert(ctx.solver_result_ready&&ctx.solver_value==4);
        frame("parameter_solution");key(8,4);
        assert(ctx.mode==CN_MODE_FORM&&strcmp(ctx.fields[2].text,"4")==0);
        while(ctx.mode==CN_MODE_FORM)key(8,4);
        assert(ctx.plot_num[0]==4&&ctx.parameter_method[2]==1);
        frame("parameter_transfer");
        /* Cancel preserves the original field. An invalid equation has an
           explicit error and never writes a guessed value. */
        key(5,4);key(1,1);key(8,4);type_number("0");key(8,4);key(8,4);key(8,4);
        assert(ctx.solver_error&&!ctx.solver_result_ready);
        key(5,4);key(5,4);assert(ctx.mode==CN_MODE_FORM);
        /* Every state-matrix coefficient has its own scalar parameter solver. */
        ctx.class_index=6;ctx.type_index=3;ctx.field_count=0;ctx.field_cursor=0;cn_build_form(&ctx);
        assert(ctx.field_count==10&&strcmp(ctx.fields[1].label,"A[1,1]")==0);
        for(i=1;i<ctx.field_count;++i)assert(ctx.fields[i].kind==CN_FIELD_NUM);
        cn_build_document(&ctx);
        assert(ctx.plot_ready&&ctx.plot_den[0]==1&&ctx.plot_den[1]==2&&ctx.plot_den[2]==1);
        /* A defective matrix still has a perfectly valid transfer function. */
        assert(ctx.plot_num[0]==1);
        /* Direction keys have spatial meaning on results. */
        ctx.mode=CN_MODE_DOC;ctx.doc_top=0;ctx.doc_x=0;
        key(1,2);assert(ctx.doc_top==CN_DOC_TEXT_H);
        key(0,3);assert(ctx.doc_top==0);
        {
            int row,offset=0;
            for(row=0;row<ctx.doc_count;++row) {
                if(ctx.doc_width[row]>192)break;
                offset+=ctx.doc_height[row];
            }
            if(row<ctx.doc_count) {
                ctx.doc_top=offset;key(1,3);assert(ctx.doc_x>0&&ctx.doc_top==offset);
                key(0,2);assert(ctx.doc_x==0&&ctx.doc_top==offset);
            }
        }
        /* Small reversible zoom steps add ticks and increase sample density. */
        ctx.mode=CN_MODE_PLOT;ctx.plot_kind=3;ctx.plot_index=0;
        {double span=ctx.plot_span;key(7,3);assert(ctx.plot_span<span&&ctx.plot_span>span*0.9);
            key(7,4);assert(fabs(ctx.plot_span-span)<1e-10);}
        for(i=0;i<16;++i)key(7,3);
        assert(cn_plot_sample_count(&ctx)==1025);
        frame("bode_zoom_detail");key(5,3);
        assert(cn_plot_sample_count(&ctx)==257&&ctx.plot_span==ctx.plot_home_span);
        cn_prepare_step(&ctx,0.5,4);ctx.mode=CN_MODE_PLOT;
        key(7,3);assert(ctx.plot_lo>0&&ctx.plot_hi<4);
        assert(ctx.step_y_center>0.9&&ctx.step_y_center<1.1);
        for(i=0;i<16;++i)key(7,3);
        frame("step_zoom_detail");key(5,3);
        assert(ctx.plot_lo==0&&ctx.plot_hi==4&&ctx.plot_span==1);
        assert(ctx.plot_pan);
        {double width=ctx.plot_hi-ctx.plot_lo,center=ctx.step_y_center;
            key(1,3);assert(ctx.plot_lo>0&&fabs(ctx.plot_hi-ctx.plot_lo-width)<1e-10);
            key(0,3);assert(ctx.step_y_center>center);
            key(1,2);assert(fabs(ctx.step_y_center-center)<1e-10);
        }
        frame("step_move");
        key(8,4);assert(!ctx.plot_pan&&ctx.mode==CN_MODE_PLOT);
        ctx.plot_omega=ctx.plot_lo;key(1,3);assert(ctx.plot_omega>ctx.plot_lo);
        frame("step_read");
        {double lo=ctx.plot_lo,hi=ctx.plot_hi;
            key(0,0);assert(ctx.help_visible);frame("plot_help");
            key(5,4);assert(!ctx.help_visible&&ctx.mode==CN_MODE_PLOT);
            assert(ctx.plot_lo==lo&&ctx.plot_hi==hi);
        }
        key(5,3);assert(ctx.plot_pan&&ctx.plot_y_center==0);
        key(5,4);assert(ctx.mode==CN_MODE_DOC);
        ctx.class_index=4;ctx.type_index=0;ctx.field_count=0;cn_build_form(&ctx);cn_build_document(&ctx);
        ctx.mode=CN_MODE_DOC;key(8,4);assert(ctx.mode==CN_MODE_PLOT&&ctx.plot_pan);
        {double lo=ctx.plot_lo,hi=ctx.plot_hi,mag=ctx.bode_mag_center;
            key(1,3);assert(ctx.plot_lo>lo&&fabs(ctx.plot_hi/ctx.plot_lo-hi/lo)<1e-6);
            key(0,3);assert(ctx.bode_mag_center>mag);
            frame("bode_move");
            key(5,3);assert(ctx.plot_lo==lo&&ctx.plot_hi==hi&&ctx.bode_mag_center==ctx.bode_mag_home);
            key(8,0);assert(ctx.plot_readout==1);frame("bode_phase_move");
            key(8,0);assert(ctx.plot_readout==2);
            key(0,3);assert(ctx.plot_y_center>0);frame("nyquist_move_up");
            key(1,2);assert(fabs(ctx.plot_y_center)<1e-12);
            key(8,4);assert(!ctx.plot_pan);frame("nyquist_read");
            {int index=ctx.plot_index;key(5,2);assert(ctx.plot_index==index);}
        }
        ctx.class_index=3;ctx.type_index=0;ctx.field_count=0;cn_build_form(&ctx);cn_build_document(&ctx);
        ctx.mode=CN_MODE_DOC;key(8,4);assert(ctx.mode==CN_MODE_PLOT&&ctx.plot_kind==2&&ctx.plot_pan);
        frame("root_move");
        /* The dotted imaginary axis reaches the panel edges and SHIFT
           restores the exact framebuffer without restarting the sweep. */
        assert(d991_lcd_get_raw_pixel(&lcd,102,0));
        assert(d991_lcd_get_raw_pixel(&lcd,102,60));
        key(1,2);assert(ctx.plot_y_center<0);frame("root_move_down");
        assert(d991_lcd_get_raw_pixel(&lcd,0,22));
        assert(!d991_lcd_get_raw_pixel(&lcd,0,23));
        /* x=59 is between axis dots and ticks, so only a locus sample
           should fill this column on the real axis. */
        assert(d991_lcd_get_raw_pixel(&lcd,59,22));
        assert(!d991_lcd_get_raw_pixel(&lcd,59,23));
        {
            uint8_t saved[sizeof(lcd.framebuffer)];
            int completed=ctx.plot_index;
            d991_native_canvas_t canvas=plot_canvas();
            memcpy(saved,lcd.framebuffer,sizeof(saved));
            key(8,0);assert(ctx.help_visible);frame("root_info");
            assert(memcmp(saved,lcd.framebuffer,sizeof(saved))!=0);
            key(5,4);assert(!ctx.help_visible);
            app->render((d991_native_context_t *)&ctx,&canvas);
            assert(ctx.plot_index==completed);
            assert(memcmp(saved,lcd.framebuffer,sizeof(saved))==0);
        }
        key(5,3);key(0,3);assert(ctx.plot_y_center>0);frame("root_move_up");
        key(8,4);assert(!ctx.plot_pan);frame("root_read");
        {double gain=ctx.plot_omega;key(1,3);assert(ctx.plot_omega>gain);frame("root_read_next");}
        key(5,3);assert(ctx.plot_pan&&ctx.plot_y_center==0);
        ctx.class_index=2;ctx.type_index=0;ctx.field_count=0;ctx.field_cursor=0;ctx.mode=CN_MODE_FORM;cn_build_form(&ctx);
        key(8,4);key(8,4);assert(ctx.fields[2].kind==CN_FIELD_CHOICE);
        key(0,2);assert(strcmp(ctx.fields[2].text,"0")==0);
        key(0,2);assert(strcmp(ctx.fields[2].text,"2")==0);
    }
    {
        char name[64];
        int question, line_count, last_top;
        for (question = 0; question < 32; ++question) {
            if (question == 17) continue;
            ctx.class_index = CN_COURSE_CLASS;
            ctx.type_index = question;
            ctx.mode = CN_MODE_FORM;
            ctx.field_count = 0;
            ctx.field_cursor = 0;
            ctx.help_visible = false;
            cn_build_form(&ctx);
            snprintf(name, sizeof(name), "course_q%02d_form", question + 1);
            frame(name);
            /* First field help page, so the hint/unit path is rendered too. */
            if (ctx.field_count > 0) {
                ctx.help_visible = true;
                ctx.help_page = 0;
                ctx.help_top = 0;
                snprintf(name, sizeof(name), "course_q%02d_help", question + 1);
                frame(name);
                ctx.help_visible = false;
            }
            cn_build_document(&ctx);
            ctx.mode = CN_MODE_DOC;
            ctx.doc_top = 0;
            if(question==3||question==4||question==8||question==11||question==13||question==14){
                int items=question==3?3:question==8?4:question==4?6:5,used=0,j;
                for(j=0;j<items;++j)used+=ctx.doc_height[j];
                fprintf(stderr,"prototype Q%02d first-screen height=%d/%u\n",question+1,used,CN_DOC_BODY_H);
                fprintf(stderr,"  item heights:");for(j=0;j<items;++j)fprintf(stderr," %u",ctx.doc_height[j]);fputc('\n',stderr);
                assert(used<=(int)CN_DOC_BODY_H);
            }
            if(question!=2 && question!=18 && question!=19){
                int item,tables=0;
                assert(!ctx.doc_overflow);
                for(item=0;item<ctx.doc_count;++item){
                    char source[CN_TABLE_SOURCE];
                    const char *body=ctx.doc[item];
                    calculator_ui_math_text_metrics_t m;
                    if(cn_rust_course_figure_height(ctx.doc_kind[item])) {++tables;continue;}
                    if(ctx.doc_kind[item]!=CN_DOC_ITEM_TEXT){
                        assert(cn_doc_array_source(&ctx,ctx.doc_kind[item],source,sizeof(source))>0);
                        body=source;++tables;
                    }
                    assert(calculator_ui_math_text_measure(body,calculator_ui_builtin_zh9_font(),
                        CALCULATOR_UI_TEXT_FONT_AUTO,true,&ctx.math.formula,&m));
                    if(strchr(body,'$')){
                        const char *open=strchr(body,'$');
                        while(open){
                            const char *close=strchr(open+1,'$');char formula[CN_DOC_LINE];size_t bytes;
                            assert(close!=NULL);bytes=(size_t)(close-open-1);assert(bytes+1<sizeof(formula));
                            memcpy(formula,open+1,bytes);formula[bytes]='\0';
                            assert(calculator_ui_latex_parse(&ctx.math.formula,formula,NULL)==CALCULATOR_UI_LATEX_OK);
                            open=strchr(close+1,'$');
                        }
                    }
                    if(m.width>186){fprintf(stderr,"course Q%d wide: %u %s\n",question+1,m.width,body);assert(0);}
                }
                {int has_figure=question==0||question==1||question==3||question==9||question==11||question==13||question==14;
                    assert(tables==(has_figure?1:0));}
            }
            snprintf(name, sizeof(name), "course_q%02d_doc1", question + 1);
            frame(name);
            line_count = cn_document_height(&ctx);
            if (question == 19) {
                ctx.doc_top = 4 * CN_DOC_TEXT_H;
                frame("course_q20_doc2");
            }
            last_top = line_count > (int)CN_DOC_BODY_H
                ? line_count - (int)CN_DOC_BODY_H : 0;
            ctx.doc_top = last_top;
            snprintf(name, sizeof(name), "course_q%02d_docN", question + 1);
            frame(name);
            if (ctx.plot_ready) {
                ctx.mode = CN_MODE_PLOT;
                ctx.plot_index = 0;
                snprintf(name, sizeof(name), "course_q%02d_plot", question + 1);
                frame(name);
            }
            /* Q10: capture the second system and its Nyquist branch too. */
            if (question == 9 && ctx.field_count > 0) {
                cn_str_copy(ctx.fields[0].text, CN_FIELD_TEXT, "2");
                cn_build_document(&ctx);
                ctx.mode = CN_MODE_PLOT;
                ctx.plot_index = 0;
                frame("course_q10_plot_b");
                ctx.plot_readout = 1;
                ctx.plot_index = 0;
                frame("course_q10_plot_a");
                ctx.plot_readout = 2;
                ctx.plot_index = 0;
                frame("course_q10_plot_legend");
                ctx.plot_readout = 3;
                ctx.plot_index = 0;
                frame("course_q10_plot_view");
                ctx.plot_readout = 0;
            }
        }
    }
    {
        /* The ROM figure ABI is scalar-only and every operation stays inside
           the 192x52 graphic viewport. */
        const uint8_t kinds[]={40,41,42,43,44,45,46};
        unsigned k;int16_t p[4];const char *label=NULL;
        for(k=0;k<sizeof(kinds);++k){
            unsigned index=0;uint8_t op;
            uint16_t expected=kinds[k]==40?42:kinds[k]==44?30:kinds[k]==46?26:28;
            assert(cn_rust_course_figure_height(kinds[k])==expected);
            while((op=cn_rust_course_figure_op(kinds[k],index++,p,&label))!=0){
                assert(op>=1&&op<=4);
                if(op==1)assert(p[0]>=0&&p[0]<192&&p[1]>=0&&p[1]<52&&p[2]>=0&&p[2]<192&&p[3]>=0&&p[3]<52);
                else if(op==2)assert(p[0]>=0&&p[1]>=0&&p[2]>0&&p[3]>0&&p[0]+p[2]<=192&&p[1]+p[3]<=52);
                else if(op==3)assert(p[0]>=0&&p[0]<192&&p[1]>=0&&p[1]<52&&label&&label[0]);
                else assert(p[0]>=0&&p[1]>=0&&p[2]>0&&p[3]>0&&p[0]+p[2]<=190&&p[1]+p[3]<=42&&label&&label[0]);
            }
            assert(index>1);
        }
        {int16_t p[4];const char *label=NULL;
            assert(cn_rust_course_figure_op(40,4,p,&label)==4&&p[0]==2&&p[1]==0&&p[2]==26&&p[3]==10);
            assert(cn_rust_course_figure_op(41,4,p,&label)==1&&p[0]==10&&p[1]==25&&p[2]==24&&p[3]==20);
            assert(cn_rust_course_figure_op(41,13,p,&label)==1&&p[0]==50&&p[1]==2&&p[2]==50&&p[3]==24);
            assert(cn_rust_course_figure_op(41,14,p,&label)==1&&p[0]==146&&p[1]==13&&p[2]==146&&p[3]==24);
        }
        for(k=32;k<=39;++k)assert(cn_rust_course_figure_height((uint8_t)k)==0);
        assert(cn_rust_course_figure_height(31)==0);
        assert(cn_rust_course_figure_op(32,999,p,&label)==0);
    }
    {
        /* EXE from a guide opens the generic tool; AC from its form returns to
           the same guide. Parameters remain editable and drive new results. */
        const int qs[]={2,4,5,6,7,8,9,10,11,12,13,14,15,16,17};unsigned i;
        for(i=0;i<sizeof(qs)/sizeof(qs[0]);++i){
            int q=qs[i];
            ctx.class_index=CN_COURSE_CLASS;ctx.type_index=q-1;ctx.course_tool_origin=-1;
            ctx.field_count=0;ctx.help_visible=false;cn_build_document(&ctx);ctx.mode=CN_MODE_DOC;
            if(q==12)key(1,1);else key(8,4);
            assert(ctx.mode==CN_MODE_FORM&&ctx.course_tool_origin==q-1);
            {char fn[48];snprintf(fn,sizeof(fn),"course_tool_q%02d_form",q);frame(fn);}
            if(q==9){ctx.field_cursor=4;frame("course_tool_q09_hint_field");ctx.field_cursor=0;}
            if(q==14){ctx.field_cursor=1;frame("course_tool_q14_hint_field");ctx.field_cursor=0;}
            if(q==2){assert(ctx.class_index==CN_COURSE_CLASS&&ctx.field_count==3);
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"2");cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"0");
                cn_str_copy(ctx.fields[2].text,CN_FIELD_TEXT,"8");cn_build_document(&ctx);
                {int j,model=0,wn=0,zeta=0,damping=0,action=0;for(j=0;j<ctx.doc_count;++j){
                    if(strstr(ctx.doc[j],"\\frac{1}{2s^2+8}")!=NULL)model=1;
                    if(strstr(ctx.doc[j],"ω_n=2")!=NULL)wn=1;
                    if(strstr(ctx.doc[j],"ζ=0")!=NULL)zeta=1;
                    if(strstr(ctx.doc[j],"无阻尼振荡")!=NULL)damping=1;
                    if(strstr(ctx.doc[j],"=看归一化响应")!=NULL)action=1;
                }assert(model&&wn&&zeta&&damping&&action);}}
            if(q==4){assert(ctx.class_index==2&&ctx.type_index==1&&ctx.field_count==2);
                assert(strcmp(ctx.fields[0].label,"分子N(s)")==0&&strcmp(ctx.fields[1].label,"分母D(s)")==0);
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"2");cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"0/1");
                cn_build_document(&ctx);assert(strstr(ctx.doc[0],"Q04 1型")!=NULL);
                {int j,kv=0;for(j=0;j<ctx.doc_count;++j)if(strstr(ctx.doc[j],"K_v=2")!=NULL)kv=1;assert(kv);}}
            if(q==5||q==8){assert(ctx.class_index==2&&ctx.type_index==1&&ctx.field_count==3);
                assert(strcmp(ctx.fields[2].label,"斜坡斜率v")==0);
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,q==5?"2":"0.5");
                cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,q==5?"0/1":"0/1/5/6");
                cn_str_copy(ctx.fields[2].text,CN_FIELD_TEXT,q==5?"4":"1");cn_build_document(&ctx);
                {char qtag[16];snprintf(qtag,sizeof(qtag),"Q%02d",q);
                    assert(strstr(ctx.doc[0],qtag)!=NULL&&strstr(ctx.doc[0],"=2")!=NULL);}}
            if(q==7){assert(ctx.class_index==2&&ctx.type_index==1&&ctx.field_count==4);
                assert(strcmp(ctx.fields[2].label,"a0")==0&&strcmp(ctx.fields[3].label,"a1")==0);
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"2");cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"0/1");
                cn_str_copy(ctx.fields[2].text,CN_FIELD_TEXT,"0");cn_str_copy(ctx.fields[3].text,CN_FIELD_TEXT,"4");
                cn_build_document(&ctx);assert(strstr(ctx.doc[0],"Q07 稳态误差=2")!=NULL);}
            if(q==6){assert(ctx.class_index==CN_COURSE_CLASS&&ctx.field_count==4);
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"2");cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"0/1");
                cn_str_copy(ctx.fields[2].text,CN_FIELD_TEXT,"4");cn_str_copy(ctx.fields[3].text,CN_FIELD_TEXT,"0.2");
                cn_build_document(&ctx);assert(ctx.plot_ready);
                {int j,found=0,action=0;for(j=0;j<ctx.doc_count;++j){
                    if(strstr(ctx.doc[j],"10")!=NULL)found=1;
                    if(strstr(ctx.doc[j],"=看频率轨迹")!=NULL)action=1;
                }assert(found&&action);}}
            if(q==9){assert(ctx.class_index==2&&ctx.type_index==1&&ctx.field_count==5);
                assert(strcmp(ctx.fields[4].label,"二次项系数a2")==0&&strstr(ctx.fields[4].hint,"加速度÷2")!=NULL);
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"1");cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"0");
                cn_str_copy(ctx.fields[2].text,CN_FIELD_TEXT,"0");cn_str_copy(ctx.fields[3].text,CN_FIELD_TEXT,"1");
                cn_str_copy(ctx.fields[4].text,CN_FIELD_TEXT,"0");cn_build_document(&ctx);
                assert(ctx.doc_count==4);
                assert(strcmp(ctx.doc[0],"输入有误")==0&&strcmp(ctx.doc[1],"分母不能全为0")==0);
                assert(strcmp(ctx.doc[2],"请修改分母系数")==0&&strcmp(ctx.doc[3],"AC返回修改")==0);
                ctx.mode=CN_MODE_DOC;ctx.doc_top=0;frame("course_tool_q09_error");
                for(int j=0;j<ctx.doc_count;++j){
                    assert(strstr(ctx.doc[j],"【计算过程】")==NULL&&strstr(ctx.doc[j],"【题】")==NULL);
                    assert(strstr(ctx.doc[j],"【答】")==NULL&&strstr(ctx.doc[j],"G=(")==NULL);
                    assert(strstr(ctx.doc[j],"e_{ss}=")==NULL);
                }
                ctx.mode=CN_MODE_DOC;key(5,4);assert(ctx.mode==CN_MODE_FORM&&ctx.field_cursor==1);
                frame("course_tool_q09_correct_denominator");
                assert(strcmp(ctx.fields[1].label,"分母D(s)")==0);
                cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"0/1");
                key(8,4);key(8,4);key(8,4);key(8,4);
                assert(ctx.mode==CN_MODE_DOC&&strcmp(ctx.doc[0],"Q09 稳态误差=1")==0);
                ctx.doc_top=0;frame("course_tool_q09_result");
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"1/1");
                cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"0/0/1");
                cn_str_copy(ctx.fields[2].text,CN_FIELD_TEXT,"0");
                cn_str_copy(ctx.fields[3].text,CN_FIELD_TEXT,"0");
                cn_str_copy(ctx.fields[4].text,CN_FIELD_TEXT,"0.5");
                cn_build_document(&ctx);ctx.mode=CN_MODE_DOC;ctx.doc_top=0;
                assert(strcmp(ctx.doc[0],"Q09 稳态误差=1")==0);
                {int j,model=0,signal=0;for(j=0;j<ctx.doc_count;++j){
                    if(strstr(ctx.doc[j],"\\frac{1+s}{s^2}")!=NULL)model=1;
                    if(strstr(ctx.doc[j],"r(t)=0.5t^2")!=NULL)signal=1;
                }assert(model&&signal);}
                frame("course_tool_q09_fraction_result");
                ctx.mode=CN_MODE_FORM;
                /* Trailing high-order zeros must use the same trimmed closed-loop
                   characteristic in the summary and the Rust worked solution. */
                cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"0/1/0");
                cn_str_copy(ctx.fields[2].text,CN_FIELD_TEXT,"1");cn_str_copy(ctx.fields[3].text,CN_FIELD_TEXT,"0");
                cn_str_copy(ctx.fields[4].text,CN_FIELD_TEXT,"0");cn_build_document(&ctx);
                assert(strcmp(ctx.doc[0],"Q09 稳态误差=0")==0);
                /* Cancellation of the highest powers is trimmed consistently. */
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"1/0/1");
                cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"2/1/-1");cn_build_document(&ctx);
                assert(strcmp(ctx.doc[0],"Q09 稳态误差=0.666667")==0);
                assert(fabs(ctx.steady.ess-2.0/3.0)<1e-9);
                /* A stable type-one loop has unbounded parabolic error. */
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"1");cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"0/1");
                cn_str_copy(ctx.fields[2].text,CN_FIELD_TEXT,"0");cn_str_copy(ctx.fields[3].text,CN_FIELD_TEXT,"0");
                cn_str_copy(ctx.fields[4].text,CN_FIELD_TEXT,"1");cn_build_document(&ctx);
                assert(strcmp(ctx.doc[0],"Q09 稳态误差=无界")==0);
                cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"1/-3/1");
                cn_str_copy(ctx.fields[4].text,CN_FIELD_TEXT,"0");cn_build_document(&ctx);
                assert(strcmp(ctx.doc[0],"Q09 闭环不稳定")==0);}
            if(q==10||q==11||q==12){assert(ctx.class_index==CN_COURSE_CLASS&&ctx.type_index==18&&ctx.field_count==3);
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"1");cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"1/1");
                cn_str_copy(ctx.fields[2].text,CN_FIELD_TEXT,"1");
                cn_build_document(&ctx);
                {char qtag[16];snprintf(qtag,sizeof(qtag),"Q%d",q);
                    assert(strstr(ctx.doc[0],qtag)!=NULL&&strstr(ctx.doc[0],"ω=1 rad/s")!=NULL);}
                assert(ctx.plot_ready&&fabs(ctx.plot_omega-1.0)<1e-12&&
                    fabs(ctx.plot_lo-0.01)<1e-12&&fabs(ctx.plot_hi-100.0)<1e-9);
                {int j,model=0,response=0,amplitude=0,phase=0,action=0;for(j=0;j<ctx.doc_count;++j){
                    if(strstr(ctx.doc[j],"L(s)=")!=NULL)model=1;
                    if(strstr(ctx.doc[j],"L(jω)=")!=NULL)response=1;
                    if(strstr(ctx.doc[j],"A(ω)=")!=NULL)amplitude=1;
                    if(strstr(ctx.doc[j],"φ(ω)=")!=NULL)phase=1;
                    if(strstr(ctx.doc[j],"=看频率轨迹")!=NULL)action=1;
                    assert(strstr(ctx.doc[j],"【结论】")==NULL&&strstr(ctx.doc[j],"【计算过程】")==NULL);
                }assert(model&&response&&amplitude&&phase&&action);}}
            if(q==13||q==14)assert(ctx.class_index==0&&ctx.type_index==1);
            if(q==13||q==14){
                assert(ctx.field_count == (q==13 ? 8 : 7));
                assert(strstr(ctx.fields[1].label, q==13 ? "s" : "z") != NULL);
                cn_build_document(&ctx);assert(ctx.doc_count>3);
                char source[CN_TABLE_SOURCE];
                assert(cn_routh_array_source(&ctx, source, sizeof(source)) > 0);
                assert(strstr(source, q==13 ? "s^4&1&3&K" : "z^3&1&9") != NULL);
                assert(strstr(ctx.doc[0],q==13?"Q13 稳定K范围":"Q14 平移后稳定K范围")!=NULL);
                {int j,range=0,model=0;for(j=0;j<ctx.doc_count;++j){
                    if(strstr(ctx.doc[j],q==13 ? "0<K<\\frac{14}{9}" : "\\frac{19}{10}<K<10")!=NULL)range=1;
                    if(strstr(ctx.doc[j],"P(s,K)=")!=NULL||strstr(ctx.doc[j],"P(z,K)=")!=NULL)model=1;
                }if(!range||!model){fprintf(stderr,"Q%d summary flags range=%d model=%d\n",q,range,model);for(int j=0;j<ctx.doc_count;++j)fprintf(stderr,"  %s\n",ctx.doc[j]);}assert(range&&model);}
            }
            if(q==15){assert(ctx.class_index==1&&ctx.type_index==2);
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"2");cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"3");cn_build_document(&ctx);
                assert(ctx.doc_count>1&&strstr(ctx.doc[0],"Q15 二阶指标")!=NULL);
                {int j,model=0,mp=0,ts=0,action=0;for(j=0;j<ctx.doc_count;++j){
                    if(strstr(ctx.doc[j],"D(s)=s^2+2s+3")!=NULL)model=1;
                    if(strstr(ctx.doc[j],"P.O.=")!=NULL)mp=1;
                    if(strstr(ctx.doc[j],"2%调节时间≈")!=NULL)ts=1;
                    if(strstr(ctx.doc[j],"=看归一化阶跃响应")!=NULL)action=1;
                }assert(model&&mp&&ts&&action);}
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"0");cn_build_document(&ctx);
                {int j,undamped=0;for(j=0;j<ctx.doc_count;++j)if(strstr(ctx.doc[j],"无阻尼")!=NULL)undamped=1;assert(undamped);}
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"-1");cn_build_document(&ctx);
                assert(strstr(ctx.doc[0],"Q15 二阶指标")!=NULL&&strstr(ctx.doc[2],"负阻尼")!=NULL);
                for(int j=0;j<ctx.doc_count;++j)assert(strstr(ctx.doc[j],"P.O.=")==NULL&&strstr(ctx.doc[j],"调节时间≈")==NULL);
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"2");cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"1");cn_build_document(&ctx);
                {int j,over=0;for(j=0;j<ctx.doc_count;++j)if(strstr(ctx.doc[j],"ζ≥1")!=NULL)over=1;assert(over);}}
            if(q==16||q==17){assert(ctx.class_index==CN_COURSE_CLASS&&ctx.field_count==4);
                cn_str_copy(ctx.fields[0].text,CN_FIELD_TEXT,"2");cn_str_copy(ctx.fields[1].text,CN_FIELD_TEXT,"3");
                cn_str_copy(ctx.fields[2].text,CN_FIELD_TEXT,"4");cn_str_copy(ctx.fields[3].text,CN_FIELD_TEXT,q==16?"0.6":"5");
                cn_build_document(&ctx);assert(ctx.doc_count>4&&strstr(ctx.doc[0],q==16?"Q16 由阻尼比":"Q17 由固有频率")!=NULL);
                {int j,model=0,metrics=0,stable=0,action=0;for(j=0;j<ctx.doc_count;++j){
                    if(q==16&&strstr(ctx.doc[j],"2s^2+3s+3.125")!=NULL)model=1;
                    if(q==17&&strstr(ctx.doc[j],"2s^2+3s+50")!=NULL)model=1;
                    if(strstr(ctx.doc[j],"ω_n=")!=NULL&&strstr(ctx.doc[j],"ζ=")!=NULL)metrics=1;
                    if(strstr(ctx.doc[j],"闭环渐近稳定")!=NULL)stable=1;
                    if(strstr(ctx.doc[j],"=看归一化阶跃响应")!=NULL)action=1;
                }
                if(!(model&&metrics&&stable&&action)){
                    fprintf(stderr,"Q%d flags model=%d metrics=%d stable=%d action=%d\n",q,model,metrics,stable,action);
                    for(int j=0;j<ctx.doc_count;++j)fprintf(stderr,"  %s\n",ctx.doc[j]);
                }
                assert(model&&metrics&&stable&&action);}}
            ctx.mode=CN_MODE_DOC;ctx.doc_top=0;
            {char fn[48];snprintf(fn,sizeof(fn),"course_tool_q%02d_result",q);frame(fn);}
            ctx.mode=CN_MODE_FORM;
            key(5,4);
            assert(ctx.mode==CN_MODE_DOC&&ctx.class_index==CN_COURSE_CLASS&&
                ctx.type_index==q-1&&ctx.course_tool_origin==-1);
            {char qtag[16];snprintf(qtag,sizeof(qtag),"Q%02d",q);
                assert(strstr(ctx.doc[0],qtag)!=NULL);}
        }
        /* Direct entry to the legacy tools keeps the original homework order
         * (no leading 【结论】); only course-source results are conclusion-first. */
        ctx.class_index=2;ctx.type_index=1;ctx.course_tool_origin=-1;ctx.field_count=0;
        cn_build_form(&ctx);cn_build_document(&ctx);
        assert(strstr(ctx.doc[0],"【结论】")==NULL);
        ctx.class_index=1;ctx.type_index=2;ctx.course_tool_origin=-1;ctx.field_count=0;
        cn_build_form(&ctx);cn_build_document(&ctx);
        assert(strstr(ctx.doc[0],"【结论】")==NULL);
    }
    {
        /* Last-line ink probe: the text engine must not drop a glyph whose
           12-row cell is shifted down by its vertical ink alignment. */
        unsigned ink = 0;
        unsigned x, y;
        d991_lcd_clear_buffer(&lcd, false);
        calculator_ui_text_draw(&lcd, 2, 62, "一 二 三 ，",
            calculator_ui_builtin_zh_font(),
            CALCULATOR_UI_TEXT_FONT_AUTO, true, true, false);
        for (y = 50; y < 63; ++y)
            for (x = 0; x < 80; ++x)
                if (d991_lcd_get_raw_pixel(&lcd, x, y)) ++ink;
        assert(ink > 0);
        save_lcd("glyph_probe");
        d991_lcd_clear_buffer(&lcd, false);
        calculator_ui_text_draw(&lcd, 2, 62, ctx.fields[0].hint,
            calculator_ui_builtin_zh_font(),
            CALCULATOR_UI_TEXT_FONT_AUTO, true, true, false);
        save_lcd("glyph_probe_hint62");
    }
    /* Dense text has one blank raster row, and no permanent footer. */
    ctx.mode=CN_MODE_DOC;ctx.doc_top=0;ctx.doc_x=0;ctx.doc_count=4;
    /* Synthetic layout fixtures fill doc[] by hand: clear any figure/array kind
     * left by the guide walk so each row is measured as plain text. */
    for(i=0;i<CN_DOC_LINES;++i)ctx.doc_kind[i]=CN_DOC_ITEM_TEXT;
    for(i=0;i<4;++i)cn_str_copy(ctx.doc[i],CN_DOC_LINE,"【解】比较系数求参数");
    cn_layout_document(&ctx);
    assert(cn_document_height(&ctx)==4*CN_DOC_TEXT_H);
    frame("compact_four_lines");
    {
        /* Every text row keeps one blank raster row, and nothing is drawn
           below the text: derive the rows from the layout constant instead of
           hardcoding a pitch, so a font-size change cannot silently break it. */
        unsigned x,y;
        for(y=0;y<4u*CN_DOC_TEXT_H;y+=CN_DOC_TEXT_H)
            for(x=0;x<190;++x)
                assert(!d991_lcd_get_raw_pixel(&lcd,x,y));
        for(y=4u*CN_DOC_TEXT_H;y<64u;++y)
            for(x=0;x<190;++x)
                assert(!d991_lcd_get_raw_pixel(&lcd,x,y));
    }
    /* A superscript (s², ωn²) is drawn above the 9 px cell, so its line needs
       more than the 10 px row.  If layout squeezed it, the line would touch
       the one above and the two would read as a single ink band. */
    ctx.doc_count=3;
    cn_str_copy(ctx.doc[0],CN_DOC_LINE,"与s²+2ζωns+ωn²比较");
    cn_str_copy(ctx.doc[1],CN_DOC_LINE,"解得 K=ωn²");
    cn_str_copy(ctx.doc[2],CN_DOC_LINE,"【结论】比较系数求参数");
    cn_layout_document(&ctx);
    assert(cn_document_height(&ctx)>(int)(3*CN_DOC_TEXT_H));
    frame("compact_superscript");
    {
        unsigned x,y,bands=0;
        bool inked=false;
        for(y=0;y<64;++y){
            bool row_ink=false;
            for(x=0;x<190;++x)
                if(d991_lcd_get_raw_pixel(&lcd,x,y)) row_ink=true;
            if(row_ink && !inked) ++bands;
            inked=row_ink;
        }
        assert(bands==3);
    }
    /* Inline math: a text row may embed $...$ runs, so a homework line reads
       "首列全正：2>0、K>0" instead of spending one row per formula.  The row
       claims the ink box of its tallest run, so a fraction straddling the
       baseline still leaves a blank row above the next line. */
    ctx.doc_count=3;
    cn_str_copy(ctx.doc[0],CN_DOC_LINE,"首列全正：$2>0$、$K>0$");
    cn_str_copy(ctx.doc[1],CN_DOC_LINE,"得 $0<K<\\frac{2}{3}$");
    cn_str_copy(ctx.doc[2],CN_DOC_LINE,"【结论】稳定范围已确定");
    cn_layout_document(&ctx);
    assert(cn_document_height(&ctx)>(int)(3*CN_DOC_TEXT_H));
    frame("compact_inline_math");
    {
        unsigned x,y,bands=0;
        bool inked=false;
        for(y=0;y<64;++y){
            bool row_ink=false;
            for(x=0;x<190;++x)
                if(d991_lcd_get_raw_pixel(&lcd,x,y)) row_ink=true;
            if(row_ink && !inked) ++bands;
            inked=row_ink;
        }
        assert(bands==3);
    }
    /* A math run wider than the text column stays on one row and becomes
       horizontally pannable: breaking it would split the delimiters and turn
       one formula into two broken half-lines. */
    ctx.doc_count=1;
    cn_str_copy(ctx.doc[0],CN_DOC_LINE,
        "$D(s)=s^3+2s^2+3s+4+5s+6s+7s+8s+9s+10s$");
    cn_layout_document(&ctx);
    assert(ctx.doc_width[0]>(unsigned)CN_DOC_TEXT_W);
    assert(ctx.doc_height[0]<=(unsigned)(2*CN_DOC_TEXT_H));
    ctx.doc_count=8;
    for(i=4;i<8;++i)cn_str_copy(ctx.doc[i],CN_DOC_LINE,"【解】比较系数求参数");
    cn_layout_document(&ctx);
    key(7,3);
    assert(ctx.doc_top>0 && ctx.doc_top<=4*(int)CN_DOC_TEXT_H);
    key(7,4);assert(ctx.doc_top==0);
    ctx.doc_count=3;
    cn_str_copy(ctx.doc[0],CN_DOC_LINE,"二阶系统比较系数");
    cn_str_copy(ctx.doc[1],CN_DOC_LINE,"$T(s)=\\frac{ω_n^2}{s^2+2ζω_ns+ω_n^2}");
    cn_str_copy(ctx.doc[2],CN_DOC_LINE,"【结论】比较系数求参数");
    cn_layout_document(&ctx);
    frame("compact_transfer");
    ctx.doc_count=4;
    cn_str_copy(ctx.doc[0],CN_DOC_LINE,"+ − × ÷ = ≠ ≈ ≤ ≥ ±");
    cn_str_copy(ctx.doc[1],CN_DOC_LINE,"α β γ ε ζ θ λ μ π σ τ φ ω");
    cn_str_copy(ctx.doc[2],CN_DOC_LINE,"Δ Λ Σ ∑ ∏ ∫ √ ∞ ∠");
    cn_str_copy(ctx.doc[3],CN_DOC_LINE,"← ↑ → ↓ ↔ ⇒ ⇔ · …");
    cn_layout_document(&ctx);
    frame("compact_symbols");
    ctx.doc_top=CN_DOC_TEXT_H;
    frame("compact_symbols_end");
    /* Q03 must be a static nine-row lookup, with no form/model/evaluation. */
    ctx.class_index=CN_COURSE_CLASS;ctx.type_index=2;ctx.field_count=0;
    ctx.course_params[0]=NAN;ctx.plot_num[0]=12345;ctx.plot_den[0]=67890;
    cn_build_form(&ctx);
    assert(ctx.field_count==0);
    cn_build_document(&ctx);
    assert(ctx.doc_count==2 && ctx.doc_kind[0]==CN_DOC_ITEM_TEXT && ctx.doc_kind[1]==7);
    assert(!ctx.plot_ready && isnan(ctx.course_params[0]));
    assert(ctx.plot_num[0]==12345 && ctx.plot_den[0]==67890);
    {
        char source[CN_TABLE_SOURCE];calculator_ui_latex_metrics_t metrics;
        unsigned n,dot_nodes=0,dots=0;
        assert(cn_doc_array_source(&ctx,7,source,sizeof(source))>0);
        /* Parse the complete table and check all derivative marks survived. */
        source[strlen(source)-1]=0;
        assert(calculator_ui_latex_parse(&ctx.math.formula,source+1,NULL)==CALCULATOR_UI_LATEX_OK);
        assert(calculator_ui_latex_measure(&ctx.math.formula,calculator_ui_builtin_zh9_font(),
            CALCULATOR_UI_TEXT_FONT_AUTO,&metrics)==CALCULATOR_UI_LATEX_OK);
        assert(ctx.math.formula.arrays[0].rows==10 && ctx.math.formula.arrays[0].columns==2);
        assert(metrics.width<=CN_DOC_TEXT_W);
        for(n=0;n<ctx.math.formula.node_count;++n)if(ctx.math.formula.nodes[n].type==CALCULATOR_UI_LATEX_NODE_DOTS) {
            ++dot_nodes;dots+=ctx.math.formula.nodes[n].option;
        }
        assert(dot_nodes==5 && dots==9);
    }
    ctx.mode=CN_MODE_DOC;ctx.doc_top=0;frame("q03_table_top");
    ctx.doc_top=42;frame("q03_table_middle");
    ctx.doc_top=cn_document_height(&ctx)-(int)CN_DOC_BODY_H;frame("q03_table_bottom");
    assert(default_width_failures==0);
    puts("control UI: rendering bounds, UTF-8 and native entry points OK");
    return 0;
}

