/* ControlNative document builder: parameter wizard definitions and the
 * undergraduate step-by-step Chinese solution document for every problem
 * type.  All numerics come from control_lib; only labels are Chinese. */
#include "control_native_internal.h"
#include "d991_course_guide.h"
#include "d991_control_doc.h"
#include <stdlib.h>
#include <math.h>
#include <limits.h>
#include <string.h>
/* snprintf formats the course K-interval conclusion in build_routh (always
 * built); printf below stays guarded by CN_TEST_DEBUG. */
#include <stdio.h>

/* ------------------------------------------------------------------ */
/* freestanding string helpers                                         */
/* ------------------------------------------------------------------ */

size_t cn_str_len(const char *s)
{
    size_t n = 0u;
    if (s != NULL) while (s[n] != '\0') ++n;
    return n;
}

void cn_str_copy(char *dst, size_t cap, const char *src)
{
    size_t i = 0u;
    if (dst == NULL || cap == 0u) return;
    if (src == NULL) src = "";
    while (src[i] != '\0') {
        size_t end = i + 1u, j;
        while (((unsigned char)src[end] & 0xc0u) == 0x80u) ++end;
        if (end >= cap) break;
        for (j = i; j < end; ++j) dst[j] = src[j];
        i = end;
    }
    dst[i] = '\0';
}

void cn_sb_init(cn_sb_t *sb, char *buf, size_t cap)
{
    sb->buf = buf; sb->cap = cap; sb->pos = 0u;
    if (cap != 0u) buf[0] = '\0';
}

void cn_sb_ch(cn_sb_t *sb, char c)
{
    if (sb->buf == NULL || sb->pos + 1u >= sb->cap) return;
    sb->buf[sb->pos++] = c;
    sb->buf[sb->pos] = '\0';
}

void cn_sb_text(cn_sb_t *sb, const char *s)
{
    size_t i = 0u;
    if (s == NULL) return;
    while (s[i] != '\0') {
        size_t end = i + 1u;
        while (((unsigned char)s[end] & 0xc0u) == 0x80u) ++end;
        if (sb->pos + end - i >= sb->cap) break;
        while (i < end) cn_sb_ch(sb, s[i++]);
    }
}

void cn_sb_num(cn_sb_t *sb, double v)
{
    char tmp[CN_DOC_LINE];
    (void)clib_fmt_double(tmp, sizeof(tmp), v);
    cn_sb_text(sb, tmp);
}

void cn_sb_int(cn_sb_t *sb, long v)
{
    char tmp[24];
    unsigned long u; size_t i = 0u, j;
    if (v < 0) { cn_sb_ch(sb, '-'); u = (unsigned long)(-(v + 1)) + 1u; }
    else u = (unsigned long)v;
    if (u == 0u) tmp[i++] = '0';
    while (u != 0u && i < sizeof(tmp)) { tmp[i++] = (char)('0' + (int)(u % 10u)); u /= 10u; }
    for (j = i; j > 0u; --j) cn_sb_ch(sb, tmp[j - 1u]);
}

/* ------------------------------------------------------------------ */
/* document accumulation                                               */
/* ------------------------------------------------------------------ */

static const char *const super_digits[] = {
    "⁰", "¹", "²", "³", "⁴", "⁵", "⁶", "⁷", "⁸", "⁹"
};

static void sb_power(cn_sb_t *sb, unsigned power)
{
    if (power >= 10) sb_power(sb, power / 10);
    cn_sb_text(sb, super_digits[power % 10]);
}

static void doc_line(cn_context_t *ctx, const char *text)
{
    cn_sb_t sb;
    bool in_math;
    if (ctx->doc_count >= CN_DOC_LINES) {ctx->doc_overflow=true;return;}
    ctx->doc_height[ctx->doc_count] = 0;
    ctx->doc_width[ctx->doc_count] = 0;
    ctx->doc_kind[ctx->doc_count] = CN_DOC_ITEM_TEXT;
    if(ctx->class_index!=CN_COURSE_CLASS &&
        (strncmp(text,"答：",6)==0||strncmp(text,"答案：",9)==0)) {
        char line[CN_DOC_LINE];cn_sb_t result;
        const char *answer=text+(strncmp(text,"答案：",9)==0?9:6);
        cn_sb_init(&result,line,sizeof(line));cn_sb_text(&result,"【结论】");cn_sb_text(&result,answer);
        cn_str_copy(ctx->doc[ctx->doc_count++],CN_DOC_LINE,line);return;
    }
    cn_sb_init(&sb, ctx->doc[ctx->doc_count], CN_DOC_LINE);
    /* `^n` becomes a superscript glyph for plain text, but inside a $...$ run
       the caret belongs to LaTeX: converting it would feed "s³" to the formula
       parser and lose the exponent. */
    in_math = false;
    while (*text) {
        if (*text == '$') {
            in_math = !in_math;
            if (sb.pos + 1u < sb.cap) cn_sb_ch(&sb, *text);
            ++text;
        } else if (!in_math && *text == '^' && text[1] >= '0' && text[1] <= '9') {
            ++text;
            while (*text >= '0' && *text <= '9')
                cn_sb_text(&sb, super_digits[*text++ - '0']);
        } else {
            const char *start = text++;
            while (((unsigned char)*text & 0xc0u) == 0x80u) ++text;
            if (sb.pos + (size_t)(text - start) >= sb.cap) break;
            while (start < text) cn_sb_ch(&sb, *start++);
        }
    }
    ++ctx->doc_count;
}

/* ------------------------------------------------------------------ */
/* menu tables                                                         */
/* ------------------------------------------------------------------ */

typedef struct {
    int question;
    const char *title;
} cn_course_item_t;

static const struct {
    const char *title;
    cn_course_item_t items[6];
} course_menu[] = {
    {"1 公式速查", {{0, NULL}}},
    {"2 稳态误差计算", {
        {4, "型别与静态误差系数"},
        {6, "由稳态误差反求K"}, {7, "常值与斜坡误差"},
        {8, "含惯性环节的稳态误差"}, {9, "二次输入稳态误差"}}},
    {"3 劳斯判据", {
        {13, "三阶与四阶K稳定范围"}, {14, "指定极点实部边界"}}},
    {"4 微分方程求传函", {
        {2, "质量弹簧阻尼建模"}, {3, "导数与积分转换表"},
        {21, "题2.7(1) 三阶方程"}, {22, "题2.7(2) 约去公因子"},
        {23, "题2.7(3) 无阻尼系统"}, {24, "题2.7(4) 积分项"}}},
    {"5 二阶动态性能", {
        {15, "二阶阶跃性能指标"}, {16, "由阻尼比反求K"},
        {17, "由固有频率反求K"}}},
    {"6 Bode图与传函", {
        {12, "幅频折线反求传函"}, {25, "由传函绘幅频折线"}}},
    {"7 方框图化简", {
        {1, "移动取样点与比较点"}, {26, "第17页 含正反馈"},
        {27, "第18页 四个前向环节"}, {28, "第18页 双积分电路"},
        {29, "第19页 三处取样"}}},
    {"8 Nyquist图", {
        {10, "幅频相频与实轴交点"}, {11, "三个惯性环节串联"}}},
    {"9 概念与简答", {
        {30, "开环闭环与调速器"}, {31, "稳定性与稳态误差措施"},
        {32, "穿越频率与稳定裕度"}}},
};
_Static_assert(sizeof(course_menu) / sizeof(course_menu[0]) == CN_CLASS_COUNT,
               "every review chapter has a menu");

const char *cn_menu_name(int chapter)
{
    return course_menu[chapter].title;
}

int cn_menu_count(int chapter)
{
    int count = 0;
    if (chapter == 0) return cn_rust_quick_count() + 1;
    while (count < 6 && course_menu[chapter].items[count].title != NULL) ++count;
    return count;
}

const char *cn_menu_item_name(int chapter, int item)
{
    if (cn_menu_is_concepts(chapter, item)) return "概念题";
    if (chapter == 0) return cn_rust_quick_title(item);
    return course_menu[chapter].items[item].title;
}

bool cn_menu_is_concepts(int chapter, int item)
{
    return chapter == 0 && item == cn_rust_quick_count();
}

void cn_menu_select(cn_context_t *ctx)
{
    if (ctx->class_cursor == 0) {
        ctx->class_index = CN_QUICK_CLASS;
        ctx->type_index = ctx->type_cursor;
    } else {
        ctx->class_index = CN_COURSE_CLASS;
        ctx->type_index = course_menu[ctx->class_cursor].items[ctx->type_cursor].question - 1;
    }
}

static const char *const type_names[CN_CLASS_COUNT] = {
    "1 稳定性判定|"         /* 0 */
    "2 参数K稳定范围|"
    "3 临界K与振荡频率|"
    "4 三阶系统K稳定范围|",

    "1 阻尼比与固有频率|"     /* 1 */
    "2 超调量反求阻尼比|"
    "3 二阶特征式求指标|"
    "4 主导极点求指标|"
    "5 测速反馈参数设计|",

    "1 典型输入稳态误差|"        /* 2 */
    "2 复合输入稳态误差|"
    "3 非单位反馈误差|"
    "4 扰动稳态误差|"
    "5 I型系统设计|",

    "1 渐近线与实轴段|"     /* 3 */
    "2 分离点|"
    "3 虚轴交点|"
    "4 出射入射角|"
    "5 三实极点分离|",

    "1 增益裕度|"          /* 4 */
    "2 相角裕度|"
    "3 相角裕度反求增益|"
    "4 积分滞后网络|"
    "5 超前校正网络|",

    "1 Mason信号增益|"      /* 5 */
    "2 三级负反馈化简|"
    "3 系数建模传函|",

    "1 可控性判定|"         /* 6 */
    "2 可观测性判定|"
    "3 特征值特征向量|"
    "4 传递函数综合|",
    "Q01 反馈与框图|Q02 机械系统建模|Q03 导数积分转换|"
    "Q04 型别与误差系数|Q05 斜坡误差|Q06 误差设计增益|"
    "Q07 常值与斜坡|Q08 惯性环节与误差|Q09 二次输入与型别|"
    "Q10 频率特性|Q11 串联惯性环节|Q12 幅频折线辨识|"
    "Q13 含参稳定范围|Q14 指定根实部边界|Q15 二阶时域指标|"
    "Q16 按阻尼比设计|Q17 按固有频率设计|方法速查与判据|通用频率特性|"
    "通用分析(输出接回输入)|"
};

int cn_type_count(int class_index)
{
    const char *p;
    int count = 0;
    if (class_index < 0 || class_index >= CN_CLASS_COUNT) return 0;
    if (class_index == CN_QUICK_CLASS) return cn_rust_quick_count();
    for (p = type_names[class_index]; *p != '\0'; ++p)
        if (*p == '|') ++count;
    return count;
}

const char *cn_type_name(int class_index, int type_index)
{
    const char *p;
    int i = 0;
    if (class_index < 0 || class_index >= CN_CLASS_COUNT || type_index < 0) return "";
    if (class_index == CN_QUICK_CLASS) return cn_rust_quick_title(type_index);
    p = type_names[class_index];
    while (*p != '\0' && i < type_index) { if (*p == '|') ++i; ++p; }
    if (*p == '\0') return "";
    return p;
}

/* ------------------------------------------------------------------ */
/* field parsing                                                       */
/* ------------------------------------------------------------------ */

static double parse_number(const char *s)
{
    char *end;
    double value;
    if (s == NULL) return NAN;
    value = strtod(s, &end);
    return end != s && *end == '\0' && isfinite(value) ? value : NAN;
}

static int valid_field(const cn_field_t *field)
{
    const char *p = field->text;
    if (field->kind == CN_FIELD_NUM) return isfinite(parse_number(p));
    if (*p == '\0') return field->kind == CN_FIELD_CPLX;
    for (;;) {
        char *end;
        double value = strtod(p, &end);
        if (end == p || !isfinite(value)) return 0;
        p = end;
        if (*p == ':' && field->kind == CN_FIELD_CPLX) {
            ++p;
            value = strtod(p, &end);
            if (end == p || !isfinite(value)) return 0;
            p = end;
        }
        if (*p == '\0') return 1;
        if (*p != '/' && *p != ',' && *p != ';' && *p != ' ') return 0;
        ++p;
        if (*p == '\0') return 0;
    }
}

/* split on '/' ',' ';' ' ' */
static int parse_list(const char *text, double *out, int cap)
{
    int count = 0;
    const char *p = text;
    if (text == NULL) return 0;
    for (;;) {
        char item[CN_FIELD_TEXT];
        size_t i = 0u;
        while (*p != '\0' && *p != '/' && *p != ',' && *p != ';' && *p != ' ') {
            if (i + 1u < sizeof(item)) item[i++] = *p;
            ++p;
        }
        item[i] = '\0';
        if (item[0] != '\0') {
            if (count >= cap) return -1;
            out[count++] = parse_number(item);
        }
        if (*p == '\0') break;
        ++p;
    }
    return count;
}

/* re:im pairs separated like a list; ':' or 'i' separates imaginary part */
static int parse_cplx(const char *text, clib_cplx_t *out, int cap)
{
    double flat[CN_LIST_VALUES * 2];
    int n = parse_list(text, flat, (int)(sizeof(flat) / sizeof(flat[0])));
    const char *p = text;
    int count = 0, seen = 0, has_im = 0;
    double re = 0.0, im = 0.0;
    char item[CN_FIELD_TEXT];
    size_t i;
    (void)n;
    for (;;) {
        i = 0u;
        while (*p != '\0' && *p != '/' && *p != ',' && *p != ';' && *p != ' ') {
            if (*p == ':' || *p == 'j') { has_im = 1; break; }
            if (i + 1u < sizeof(item)) item[i++] = *p;
            ++p;
        }
        item[i] = '\0';
        if (has_im) {
            char im_text[CN_FIELD_TEXT];
            size_t k = 0u;
            ++p;
            while (*p != '\0' && *p != '/' && *p != ',' && *p != ';') {
                if ((*p == 'j' || *p == 'i') && k == 0u) { ++p; continue; }
                if (k + 1u < sizeof(im_text)) im_text[k++] = *p;
                ++p;
            }
            im_text[k] = '\0';
            re = parse_number(item);
            im = parse_number(im_text);
        } else {
            re = parse_number(item);
            im = 0.0;
        }
        if (seen || item[0] != '\0') {
            if (count >= cap) return -1;
            out[count].re = re;
            out[count].im = im;
            ++count;
            seen = 0;
        }
        if (*p == '\0') break;
        ++p;
        has_im = 0;
    }
    return count;
}

static double f_num(const cn_context_t *ctx, int index)
{
    if (index < 0 || index >= ctx->field_count) return 0.0;
    return parse_number(ctx->fields[index].text);
}

static int f_int(const cn_context_t *ctx, int index)
{
    double value = f_num(ctx, index);
    if (!isfinite(value) || value > INT_MAX || value < INT_MIN) return 0;
    return (int)value;
}

static int f_list(const cn_context_t *ctx, int index, double *out, int cap)
{
    if (index < 0 || index >= ctx->field_count) return 0;
    return parse_list(ctx->fields[index].text, out, cap);
}

static int f_cplx(const cn_context_t *ctx, int index, clib_cplx_t *out, int cap)
{
    if (index < 0 || index >= ctx->field_count) return 0;
    return parse_cplx(ctx->fields[index].text, out, cap);
}

/* add_poly_fields creates one field per coefficient: read them back one
 * value per field starting at `base`. */
static int f_poly(const cn_context_t *ctx, int base, double *out, int count)
{
    int i;
    for (i = 0; i < count; ++i) out[i] = f_num(ctx, base + i);
    return count;
}

/* ------------------------------------------------------------------ */
/* parameter wizard construction                                       */
/* ------------------------------------------------------------------ */

static void add_field_tag(cn_context_t *ctx, const char *label,
                          const char *hint, int kind, const char *initial,
                          int tag)
{
    cn_field_t *field;
    if (ctx->field_count >= CN_MAX_FIELDS) return;
    field = &ctx->fields[ctx->field_count];
    cn_str_copy(field->label, CN_FIELD_LABEL, label);
    cn_str_copy(field->hint, CN_FIELD_HINT, hint);
    field->kind = (uint8_t)kind;
    field->tag = (uint8_t)tag;
    cn_str_copy(field->text, CN_FIELD_TEXT, initial);
    ++ctx->field_count;
}

static void add_field(cn_context_t *ctx, const char *label, const char *hint,
                      int kind, const char *initial)
{
    add_field_tag(ctx, label, hint, kind, initial, CN_TAG_INPUT);
}

static void add_poly_fields(cn_context_t *ctx, const char *what, int count,
                            int ascending, const char *var)
{
    char label[24], hint[32];
    cn_sb_t sb, hb;
    int i;
    /* Labels carry the explicit power so a[0] always means the s^0 (or
       K^0) term regardless of entry order. */
    for (i = 0; i < count; ++i) {
        int power = ascending ? i : count - 1 - i;
        cn_sb_init(&sb, label, sizeof(label));
        cn_sb_text(&sb, what);
        cn_sb_ch(&sb, ' ');
        cn_sb_text(&sb, var);
        sb_power(&sb, (unsigned)power);
        cn_sb_init(&hb, hint, sizeof(hint));
        cn_sb_text(&hb, var);
        sb_power(&hb, (unsigned)power);
        cn_sb_text(&hb, "项；CALC求未知");
        add_field(ctx, label, hint, CN_FIELD_NUM, "1");
    }
}

bool cn_course_read_degrees(const cn_context_t *ctx, int *numerator, int *denominator)
{
    if (ctx->field_count < 2) return false;
    double n = f_num(ctx, 0);
    double d = f_num(ctx, 1);
    if (!(n >= 0.0 && n <= 12.0 && d >= 0.0 && d <= 12.0) ||
        n != floor(n) || d != floor(d)) return false;
    *numerator = (int)n;
    *denominator = (int)d;
    return true;
}

/* Beginner entry: copy coefficients as printed, one explicit power per field.
 * Reconfirming an unchanged degree preserves the entire model and CALC work. */
void cn_course_general_form(cn_context_t *ctx)
{
    int nd, dd, count;
    char label[24];
    cn_sb_t sb;
    if (ctx->field_count < 2) {
        ctx->field_count = 0;
        add_field(ctx,"分子最高次数","单位负反馈；常数填0",CN_FIELD_NUM,"0");
        add_field(ctx,"分母最高次数","最高s幂次；范围0至12",CN_FIELD_NUM,"2");
        ctx->fields[0].tag=ctx->fields[1].tag=CN_TAG_INPUT;
    }
    if (!cn_course_read_degrees(ctx, &nd, &dd)) return;
    count=nd+dd+4;
    cn_sb_init(&sb,label,sizeof(label));
    if(nd==0)cn_sb_text(&sb,"分子 常数项");
    else {cn_sb_text(&sb,"分子 s");sb_power(&sb,(unsigned)nd);}
    if(ctx->field_count==count&&strcmp(ctx->fields[2].label,label)==0)return;
    ctx->field_count=2;
    for(int i=2;i<CN_MAX_FIELDS;++i)ctx->parameter_method[i]=0;
    add_poly_fields(ctx,"分子",nd+1,0,"s");
    add_poly_fields(ctx,"分母",dd+1,0,"s");
    cn_str_copy(ctx->fields[2+nd].label,CN_FIELD_LABEL,"分子 常数项");
    cn_str_copy(ctx->fields[3+nd+dd].label,CN_FIELD_LABEL,"分母 常数项");
    for(int i=2;i<ctx->field_count;++i) {
        ctx->fields[i].tag=CN_TAG_INPUT;
        bool leading=i==2||i==nd+3;
        cn_str_copy(ctx->fields[i].text,CN_FIELD_TEXT,
                    leading||(nd==0&&dd==2)?"1":"0");
        cn_str_copy(ctx->fields[i].hint,CN_FIELD_HINT,"照题填系数，缺项填0");
    }
}

/* Fields whose commit changes the shape of the rest of the wizard. */
static int structural_field_count_impl(const cn_context_t *ctx)
{
    switch (ctx->class_index) {
    case CN_COURSE_CLASS: return ctx->type_index==19 ? 2 : 0;
    case 0: return ctx->type_index < 3 ? 1 : 0;          /* order n       */
    case 6: return 1;                                   /* order n       */
    case 5: return ctx->type_index == 0 ? 4 : ctx->type_index == 2 ? 2 : 0;
    default: return 0;
    }
}

int cn_structural_field_count(const cn_context_t *ctx)
{
    return ctx == NULL ? 0 : structural_field_count_impl(ctx);
}

void cn_build_form(cn_context_t *ctx)
{
    ctx->field_fresh = true;
    if (ctx->class_index == CN_COURSE_CLASS) { cn_course_form(ctx); return; }
    if (ctx->class_index == CN_QUICK_CLASS || ctx->class_index == CN_CONCEPT_CLASS) {
        ctx->field_count = 0;
        return;
    }
    /* Fields after the structural prefix are rebuilt from the values the
     * user committed (order n, edge count m) without losing earlier input. */
    int keep = structural_field_count_impl(ctx);
    if (keep > ctx->field_count) keep = ctx->field_count;
    if (ctx->field_count > keep) ctx->field_count = keep;
    {int i;for(i=keep;i<CN_MAX_FIELDS;++i)ctx->parameter_method[i]=0;}
    switch (ctx->class_index) {
    case 0: /* Routh */
        if (ctx->type_index < 3 && ctx->field_count == 0)
            add_field(ctx, "阶数n", ctx->type_index == 1 ? "特征方程阶次1..4" :
                      ctx->type_index == 2 ? "特征方程阶次2..12" : "特征方程阶次1..12",
                      CN_FIELD_NUM, ctx->type_index == 1 && ctx->course_tool_origin == 12 ? "4" : "3");
        if (ctx->type_index == 0) {
            int n = f_int(ctx, 0);
            if (n < 1) n = 3;
            if (n > CLIB_MAX_ORDER) n = CLIB_MAX_ORDER;
            add_poly_fields(ctx, "系数", n + 1, 0, "s");
            if(n==3){cn_str_copy(ctx->fields[1].text,CN_FIELD_TEXT,"1");cn_str_copy(ctx->fields[2].text,CN_FIELD_TEXT,"4");cn_str_copy(ctx->fields[3].text,CN_FIELD_TEXT,"5");cn_str_copy(ctx->fields[4].text,CN_FIELD_TEXT,"2");}
        } else if (ctx->type_index == 1) {
            int n = f_int(ctx, 0);
            if (n < 1) n = 3;
            if (n > CLIB_MAX_ORDER) n = CLIB_MAX_ORDER;
            /* K is entered where it appears: coefficients without K, then the
               power that carries K and its coefficient. */
            add_poly_fields(ctx, "系数", n + 1, 0, ctx->course_tool_origin == 13 ? "z" : "s");
            for (int i = 1; i <= n + 1; ++i)
                cn_str_copy(ctx->fields[i].hint, CN_FIELD_HINT, "只填不含K的部分，缺项填0");
            add_field(ctx, "K所在幂次", "常数项填0，最高次填n", CN_FIELD_NUM, "0");
            add_field(ctx, "K的系数", "该幂次项中K乘的系数", CN_FIELD_NUM, "1");
            if (n == 4 && ctx->course_tool_origin == 12) {
                static const char *const example[] = {"1", "3", "3", "2", "0", "0", "1"};
                for (int i = 0; i < 7; ++i)
                    cn_str_copy(ctx->fields[i + 1].text, CN_FIELD_TEXT, example[i]);
            } else if (n == 3 && ctx->course_tool_origin == 13) {
                static const char *const example[] = {"1", "9", "9", "-19", "0", "10"};
                for (int i = 0; i < 6; ++i)
                    cn_str_copy(ctx->fields[i + 1].text, CN_FIELD_TEXT, example[i]);
            } else if(n==3) {
                static const char *const example[]={"1","2","3","0","0","1"};
                int i;for(i=0;i<6;++i)cn_str_copy(ctx->fields[i+1].text,CN_FIELD_TEXT,example[i]);
            }
        } else if (ctx->type_index == 2) {
            int n = f_int(ctx, 0);
            if (n < 1) n = 3;
            if (n > CLIB_MAX_ORDER) n = CLIB_MAX_ORDER;
            add_poly_fields(ctx, "常数a", n + 1, 0, "s");
            add_poly_fields(ctx, "乘K项b", n + 1, 0, "s");
            if(n==3) {
                static const char *const example[]={"1","2","3","0","0","0","0","1"};
                int i;for(i=0;i<8;++i)cn_str_copy(ctx->fields[i+1].text,CN_FIELD_TEXT,example[i]);
            }
            add_field(ctx, "K下限", "两端须一稳一不稳", CN_FIELD_NUM, "1");
            add_field(ctx, "K上限", "两端须一稳一不稳", CN_FIELD_NUM, "10");
            add_field(ctx, "ω下限", "频率扫描", CN_FIELD_NUM, "0.01");
            add_field(ctx, "ω上限", "频率扫描", CN_FIELD_NUM, "100");
        } else if (ctx->type_index == 3) {
            add_field(ctx, "a", "s³+as²+bs+K", CN_FIELD_NUM, "2");
            add_field(ctx, "b", "s系数", CN_FIELD_NUM, "3");
        }
        break;
    case 1: /* time domain */
        if (ctx->type_index == 0) {
            add_field(ctx, "阻尼比ζ", "ζ>=0；CALC反求", CN_FIELD_NUM, "0.5");
            add_field(ctx, "ωn", "无阻尼频率rad/s", CN_FIELD_NUM, "4");
        } else if (ctx->type_index == 1) {
            add_field(ctx, "P.O.%", "百分比超调", CN_FIELD_NUM, "20");
        } else if (ctx->type_index == 2) {
            add_field(ctx, "一次项系数a", "s²+as+b中的a", CN_FIELD_NUM, "4");
            add_field(ctx, "常数项b", "s²+as+b中的b", CN_FIELD_NUM, "16");
        } else if (ctx->type_index == 3) {
            add_field(ctx, "极点实部", "-σ", CN_FIELD_NUM, "-2");
            add_field(ctx, "极点虚部", "ωd", CN_FIELD_NUM, "3.464");
        } else {
            add_field(ctx, "K", "开环增益", CN_FIELD_NUM, "10");
            add_field(ctx, "a", "s+a", CN_FIELD_NUM, "2");
            add_field(ctx, "ζ", "期望阻尼比", CN_FIELD_NUM, "0.707");
        }
        break;
    case 2: /* steady state */
        if (ctx->type_index <= 1) {
            add_field(ctx, "分子Ng", "升幂/分隔", CN_FIELD_LIST, "10");
            add_field(ctx, "分母Dg", "升幂/分隔", CN_FIELD_LIST, "0/1");
            if (ctx->type_index == 0) {
                add_field(ctx, "输入信号", "左右选信号，等号确认", CN_FIELD_CHOICE, "1");
                add_field(ctx, "幅值A", "输入幅值", CN_FIELD_NUM, "1");
            } else {
                add_field(ctx, "a0", "常值", CN_FIELD_NUM, "1");
                add_field(ctx, "a1", "t系数", CN_FIELD_NUM, "2");
                add_field(ctx, "二次项系数a2", "t²系数；加速度÷2", CN_FIELD_NUM, "0.5");
            }
        } else if (ctx->type_index <= 3) {
            add_field(ctx, "G分子Ng", "升幂", CN_FIELD_LIST, "10");
            add_field(ctx, "G分母Dg", "升幂", CN_FIELD_LIST, "0/1");
            add_field(ctx, "H分子Nh", "升幂", CN_FIELD_LIST, "1");
            add_field(ctx, "H分母Dh", "升幂", CN_FIELD_LIST, "1");
            add_field(ctx, "误差定义", "左右选误差的定义", CN_FIELD_CHOICE, "0");
            if (ctx->type_index == 2) {
                add_field(ctx, "输入信号", "左右选信号，等号确认", CN_FIELD_CHOICE, "0");
                add_field(ctx, "幅值A", "输入幅值", CN_FIELD_NUM, "1");
            } else {
                add_field(ctx, "扰动位置", "左右选择正向叠加位置", CN_FIELD_CHOICE, "0");
                add_field(ctx, "幅值N", "扰动幅值", CN_FIELD_NUM, "1");
            }
        } else {
            add_field(ctx, "开环系数a", "G=K/[s(s+a)]，a>0", CN_FIELD_NUM, "2");
            add_field(ctx, "斜坡幅值A", "r(t)=At，A>0", CN_FIELD_NUM, "1");
            add_field(ctx, "目标误差", "ess>0，反求K", CN_FIELD_NUM, "0.1");
        }
        break;
    case 3: /* root locus */
        if (ctx->type_index == 0) {
            add_field(ctx, "极点p", "re:im/分隔", CN_FIELD_CPLX, "0/-1/-2/-4");
            add_field(ctx, "零点z", "re:im/分隔", CN_FIELD_CPLX, "-3");
        } else if (ctx->type_index <= 2) {
            add_field(ctx, "极点p", "re:im/分隔", CN_FIELD_CPLX, "0/-1/-2");
            add_field(ctx, "零点z", "re:im/分隔", CN_FIELD_CPLX, "");
            add_field(ctx, ctx->type_index == 1 ? "区间lo" : "ω下限",
                      "单个候选搜索区间", CN_FIELD_NUM, ctx->type_index == 1 ? "-0.9" : "0.01");
            add_field(ctx, ctx->type_index == 1 ? "区间hi" : "ω上限",
                      "须避开极点零点", CN_FIELD_NUM, ctx->type_index == 1 ? "-0.1" : "10");
        } else if (ctx->type_index == 3) {
            add_field(ctx, "极点p", "re:im/分隔", CN_FIELD_CPLX, "0/-2/-1:1/-1:-1");
            add_field(ctx, "零点z", "re:im/分隔", CN_FIELD_CPLX, "");
            add_field(ctx, "序号k", "第几个极/零点", CN_FIELD_NUM, "0");
            add_field(ctx, "角度类型", "左右选择出射或入射", CN_FIELD_CHOICE, "0");
        } else {
            add_field(ctx, "a", "s(s+a)(s+b)", CN_FIELD_NUM, "1");
            add_field(ctx, "b", "", CN_FIELD_NUM, "2");
        }
        break;
    case 4: /* margins */
        if (ctx->type_index <= 1) {
            add_field(ctx, "极点p", "re:im/分隔", CN_FIELD_CPLX, "0/-1/-10");
            add_field(ctx, "零点z", "re:im/分隔", CN_FIELD_CPLX, "");
            add_field(ctx, "增益K", "回路增益", CN_FIELD_NUM, "1");
            add_field(ctx, "ω下限", "二分区间", CN_FIELD_NUM, "0.01");
            add_field(ctx, "ω上限", "二分区间", CN_FIELD_NUM, "100");
        } else if (ctx->type_index == 2) {
            add_field(ctx, "极点p", "re:im/分隔", CN_FIELD_CPLX, "0/-1/-10");
            add_field(ctx, "目标γ°", "相角裕度", CN_FIELD_NUM, "45");
            add_field(ctx, "ω下限", "二分区间", CN_FIELD_NUM, "0.01");
            add_field(ctx, "ω上限", "二分区间", CN_FIELD_NUM, "100");
        } else if (ctx->type_index == 3) {
            add_field(ctx, "增益K", "L=K/[s(s+a)]", CN_FIELD_NUM, "1");
            add_field(ctx, "极点系数a", "a>0，单位rad/s", CN_FIELD_NUM, "1");
        } else {
            add_field(ctx, "α alpha", "超前系数大于1", CN_FIELD_NUM, "4");
            add_field(ctx, "T", "时间常数", CN_FIELD_NUM, "1");
        }
        break;
    case 5: /* Mason */
        if (ctx->type_index == 0) {
            int m, e;
                char label[16], hint[32];
            if (ctx->field_count == 0) {
                add_field(ctx, "节点数", "含源和汇", CN_FIELD_NUM, "4");
                add_field(ctx, "源节点", "编号从0起", CN_FIELD_NUM, "0");
                add_field(ctx, "汇节点", "", CN_FIELD_NUM, "3");
                add_field(ctx, "边数m", "0..24", CN_FIELD_NUM, "4");
            }
            m = f_int(ctx, 3);
            if (m < 0) m = 0;
            if (m > CN_MAX_EDGES) m = CN_MAX_EDGES;
            for (e = 0; e < m; ++e) {
                cn_sb_t l, h, d;
                /* defaults chain node 0→1→2→3→0 so the example is solvable */
                char defaults[CN_FIELD_TEXT];
                cn_sb_init(&d, defaults, sizeof(defaults));
                cn_sb_int(&d, e % 4);
                cn_sb_ch(&d, '/');
                cn_sb_int(&d, (e + 1) % 4);
                cn_sb_text(&d, e%4==3?"/-1":"/1");
                cn_sb_init(&l, label, sizeof(label));
                cn_sb_init(&h, hint, sizeof(hint));
                cn_sb_text(&l, "边"); cn_sb_int(&l, e + 1);
                cn_sb_text(&l, "起/终/增益");
                cn_sb_text(&h, "编号从0起，三数以/分隔");
                add_field(ctx, label, hint, CN_FIELD_LIST, defaults);
            }
        } else if (ctx->type_index == 1) {
            add_field(ctx, "G1", "前向", CN_FIELD_NUM, "1");
            add_field(ctx, "G2", "前向", CN_FIELD_NUM, "1");
            add_field(ctx, "H1", "反馈", CN_FIELD_NUM, "1");
            add_field(ctx, "H2", "反馈", CN_FIELD_NUM, "1");
            add_field(ctx, "G3", "前向", CN_FIELD_NUM, "1");
            add_field(ctx, "H3", "反馈", CN_FIELD_NUM, "1");
        } else {
            int nd, dd;
            if (ctx->field_count == 0) {
                add_field(ctx, "分子次数", "0..8；先定结构", CN_FIELD_NUM, "0");
                add_field(ctx, "分母次数", "1..8；零初始条件", CN_FIELD_NUM, "2");
            }
            nd = f_int(ctx, 0); dd = f_int(ctx, 1);
            if (nd < 0 || nd > 8) nd = 0;
            if (dd < 1 || dd > 8) dd = 2;
            add_poly_fields(ctx, "分子", nd + 1, 0, "s");
            add_poly_fields(ctx, "分母", dd + 1, 0, "s");
        }
        break;
    case 6: /* state space */
    default: {
        int n = f_int(ctx, 0);
        int r;
        if (n < 1) n = 2;
        if (n > CN_MAX_N) n = CN_MAX_N;
        if (ctx->field_count == 0) {
            add_field(ctx, "阶数n", "1..4", CN_FIELD_NUM, "2");
        }
        for (r = 0; r < n*n; ++r) {
            char label[CN_FIELD_LABEL];cn_sb_t l;
            cn_sb_init(&l,label,sizeof(label));cn_sb_text(&l,"A[");
            cn_sb_int(&l,r/n+1);cn_sb_ch(&l,',');cn_sb_int(&l,r%n+1);cn_sb_ch(&l,']');
            if(ctx->type_index==2&&r/n==r%n) {
                char initial[16];cn_sb_t value;cn_sb_init(&value,initial,sizeof(initial));cn_sb_int(&value,-(r/n+1));
                add_field(ctx,label,"状态矩阵；CALC求未知",CN_FIELD_NUM,initial);
            } else add_field(ctx,label,"状态矩阵；CALC求未知",CN_FIELD_NUM,
                r/n==r%n?"-1":r%n==r/n+1?"1":"0");
        }
        if (ctx->type_index == 0 || ctx->type_index == 3) {
            int k;for(k=0;k<n;++k){char label[16];cn_sb_t s;
                cn_sb_init(&s,label,sizeof(label));cn_sb_text(&s,"B[");cn_sb_int(&s,k+1);cn_sb_ch(&s,']');
                add_field(ctx,label,"输入矩阵；CALC求未知",CN_FIELD_NUM,k==n-1?"1":"0");}
        }
        if (ctx->type_index == 1 || ctx->type_index == 3)
        {
            int k;for(k=0;k<n;++k){char label[16];cn_sb_t s;
                cn_sb_init(&s,label,sizeof(label));cn_sb_text(&s,"C[");cn_sb_int(&s,k+1);cn_sb_ch(&s,']');
                add_field(ctx,label,"输出矩阵；CALC求未知",CN_FIELD_NUM,k==0?"1":"0");}
        }
        if (ctx->type_index == 3) add_field(ctx, "d", "直接传递", CN_FIELD_NUM, "0");
        break;
    }
    }
}

/* ------------------------------------------------------------------ */
/* document builders                                                   */
/* ------------------------------------------------------------------ */
/* Mapping table: problem type -> document lines (mirrors the STM32 VM
 * extension reference, extension_sdk/examples/ControlHomework/
 * control_results.asm).  Chinese sentences are reused verbatim; only
 * the numeric values differ.  All "解："/"答：" sentences come from
 * app_result_* labels in that file.
 *
 * Routh stability : 解：列劳斯表： / LaTeX \begin{array}{c|...} table
 *                   (derived first-column cells as \frac{}{}) /
 *                   劳斯表第一列元素为： / 均为正，无符号变化。 or
 *                   首列有符号变化，共N次。 / 由劳斯判据可知，该系统稳定。
 *                   (该系统不稳定。) / 答案：系统稳定。(系统不稳定。)
 * Routh K range   : 解：令各系数ai=miK+bi / K稳定区间： x 至 y /
 *                   答：上述K范围内系统稳定。
 * Routh critical  : 解：令劳斯表首列项为0 / K= w= /
 *                   答：系统临界稳定，频率如上。
 * Routh cubic     : 解：列三阶含参劳斯表。 / symbolic array / a_2a_1= /
 *                   系统稳定当且仅当 0<K<v / 答：上述K范围内系统稳定。
 * Time forward    : 解：由二阶系统时域指标公式 / zeta= wn= sigma= ts= /
 *                   答：超调量和调节时间如上。
 * Time inverse    : 解：由超调量反求阻尼比 / zeta= /
 *                   答：阻尼比下限如上。
 * Time poles      : 解：由共轭主导极点 / zeta= wn= ... /
 *                   答：阻尼比和自然频率如上。
 * Time feedback   : 解：配平闭环二阶特征式 / wn= tau= /
 *                   答：测速反馈系数如上。
 * Steady state    : 解：由终值定理计算稳态误差 / 系统型别= / Kp= Kv=
 *                   Ka= / e_ss= / 答：稳态误差如上。
 *                   (答：稳态误差为无穷大。 when it diverges)
 * Root asymptote  : 解：按极点零点和计算渐近线 / 渐近线条数= /
 *                   渐近线交点= / 渐近线序号= 角度= /
 *                   答：渐近线条数=N.
 * Root breakaway  : 解：令增益K对s的导数为0 / d= K= /
 *                   答：分离点和对应增益如上。
 * Root crossing   : 解：令s=jω并分离实虚部 / K= w= /
 *                   答：临界增益和穿越频率如上。
 * Root angle      : 解：应用根轨迹相角条件 / 角度= /
 *                   答：所求根轨迹角度如上。
 * Margin gain     : 解：先求相角穿越频率 / wc= h= hDB= /
 *                   答：幅值裕度如上。
 * Margin phase    : 解：先求幅值穿越频率 / wc= gamma= /
 *                   答：相角裕度如上。
 * Margin inverse  : 解：由目标相角裕度反求K / Kmax= wc= /
 *                   答：允许的最大增益如上。
 * Margin lead     : 解：使用超前校正网络公式 / wm= phim= / 答案：
 * Mason           : 解：由梅森增益公式 / per path 解：计算前向通路项
 *                   通路序号= 通路增益= Delta_k= / 解：识别独立回路
 *                   回路序号= 回路增益= / 解：计算互不接触回路组合
 *                   组合阶数= 项数= 乘积和= / Delta= / 答：G=<value>
 * Mason nested    : 解：按先内环、后外环的顺序化简。 / 答：G=<value>
 * State transfer  : 解：由状态方程消去状态变量 / per 系数序号=
 *                   分母系数= 分子系数= / 答：传递函数如上。
 * State control   : 解：构造可控性矩阵并计算秩 / 矩阵秩= /
 *                   答：系统完全可控。(答：系统不完全可控。)
 * State observe   : 解：构造可观性矩阵并计算秩 / 矩阵秩= /
 *                   答：系统完全可观。(答：系统不完全可观。)
 * State eigen     : 解：求特征值和特征向量 / per 特征值序号= 实部=
 *                   虚部= / 特征向量P元素 行= 列= 实部= 虚部= /
 *                   答：A可按上述特征向量对角化。
 */


static void doc_num_line(cn_context_t *ctx, const char *label, double v)
{
    cn_sb_t sb;
    cn_sb_init(&sb, ctx->fmt_a, CN_DOC_LINE);
    cn_sb_text(&sb, label);
    cn_sb_num(&sb, v);
    doc_line(ctx, sb.buf);
}



/* Step marks: the page numbers its own steps so a student can follow the
 * argument instead of facing a wall of results.  Built from "(1)".."(9)"
 * rather than a table, so a longer derivation cannot index past the end. */







unsigned cn_routh_array_source(const cn_context_t *ctx, char *buffer,
                               unsigned capacity)
{
    if (ctx->type_index == 1) {
        return (unsigned)cn_rust_routh_parameter_array_source(ctx->parameter_routh.constant,
            ctx->parameter_routh.slope, ctx->parameter_routh.order,
            ctx->course_tool_origin == 13, buffer, capacity);
    }
    uint8_t kind = ctx->type_index == 3 ? 3u : 1u;
    return (unsigned)cn_rust_routh_array_source(&ctx->routh, ctx->routh.order, kind, buffer, capacity);
}

unsigned cn_doc_array_source(const cn_context_t *ctx, uint8_t kind,
                             char *buffer, unsigned capacity)
{
    if(kind==CN_DOC_ITEM_TABLE)return cn_routh_array_source(ctx,buffer,capacity);
    return (unsigned)cn_rust_routh_array_source(NULL,0,kind,buffer,capacity);
}

/* Split polynomials into individual terms rather than truncate a long model. */




/* ------------------------------------------------------------------ */

/* 文档槽位总是指向上下文里的 doc 数组:没有拷贝,也没有分配。 */
static void cn_sink_init(cn_doc_sink_t *sink, cn_context_t *ctx)
{
    sink->text = &ctx->doc[0][0];
    sink->height = ctx->doc_height;
    sink->width = ctx->doc_width;
    sink->kind = ctx->doc_kind;
    sink->line_bytes = CN_DOC_LINE;
    sink->max_lines = CN_DOC_LINES;
    sink->count = (uint16_t)ctx->doc_count;
    sink->overflow = ctx->doc_overflow ? 1u : 0u;
    sink->plot_request = 0;
    sink->plot_zeta = 0.0;
    sink->plot_wn = 0.0;
}

static void cn_sink_done(cn_doc_sink_t *sink, cn_context_t *ctx)
{
    ctx->doc_count = sink->count;
    if (sink->overflow) ctx->doc_overflow = true;
}

void cn_course_range_document(cn_context_t *ctx, int question, double gain)
{
    cn_doc_sink_t sink;
    cn_sink_init(&sink,ctx);
    (void)cn_rust_doc_course_range(question,gain,&ctx->routh,&sink);
    cn_sink_done(&sink,ctx);
}
void cn_course_conversion_document(cn_context_t *ctx)
{
    cn_doc_sink_t sink;
    cn_sink_init(&sink,ctx);
    (void)cn_rust_doc_conversion(&sink);
    cn_sink_done(&sink,ctx);
}

int cn_course_frequency_document(cn_context_t *ctx,int question,double omega)
{
    cn_doc_sink_t sink;int status;
    cn_sink_init(&sink,ctx);
    status=cn_rust_course_frequency_document(question,ctx->plot_num,ctx->plot_nd,
        ctx->plot_den,ctx->plot_dd,omega,&sink);
    cn_sink_done(&sink,ctx);
    return status;
}

void cn_course_guide_document(cn_context_t *ctx)
{
    cn_doc_sink_t sink;cn_sink_init(&sink,ctx);
    (void)cn_rust_course_guide(ctx->type_index+1,&sink);
    cn_sink_done(&sink,ctx);
}

void cn_course_calculate_document(cn_context_t *ctx)
{
    cn_doc_sink_t sink;double values[4]={0};int status,q=ctx->type_index+1;
    cn_sink_init(&sink,ctx);
    if(q==6) {
        int n=f_list(ctx,0,ctx->plot_num,13),d=f_list(ctx,1,ctx->plot_den,13);
        while(n>1 && ctx->plot_num[n-1]==0)--n;
        while(d>1 && ctx->plot_den[d-1]==0)--d;
        values[0]=f_num(ctx,2);values[1]=f_num(ctx,3);values[2]=n-1;values[3]=d-1;
        ctx->plot_nd=n-1;ctx->plot_dd=d-1;
    } else for(int i=0;i<ctx->field_count && i<4;++i)values[i]=f_num(ctx,i);
    status=cn_rust_course_calculate(q,values,ctx->plot_num,ctx->plot_den,&sink);
    cn_sink_done(&sink,ctx);
    if(sink.plot_request){
        cn_prepare_step(ctx,sink.plot_zeta,sink.plot_wn);
        if(ctx->course_tool_origin>=0)cn_course_line(ctx,
            ctx->course_tool_origin==1?"=看归一化响应":"=看归一化阶跃响应");
    }
    else if(q==6 && status==CLIB_STATUS_OK) {
        ctx->plot_ready=true;ctx->plot_kind=0;ctx->plot_lo=.001;ctx->plot_hi=1000;
        ctx->plot_omega=ctx->plot_omega_doc=1;ctx->plot_span=ctx->plot_home_span=3;
        ctx->plot_center=ctx->plot_home_center=-.5;
        if(ctx->course_tool_origin>=0)cn_course_line(ctx,"=看频率轨迹");
    }
    if(ctx->plot_ready&&ctx->plot_kind==3&&ctx->plot_readout!=2)cn_bode_autofit(ctx);
}

static void build_routh(cn_context_t *ctx)
{
    cn_routh_input_t input;
    cn_doc_sink_t sink;
    int n = f_int(ctx, 0), fi = 1;
    memset(&input, 0, sizeof(input));
    if (n < 1) n = 1;
    if (n > CLIB_MAX_ORDER) n = CLIB_MAX_ORDER;
    input.order = n;
    if (ctx->type_index == 0) {
        (void)f_poly(ctx, 1, input.constant, n + 1);
    } else if (ctx->type_index == 3) {
        input.a = f_num(ctx, 0);
        input.b = f_num(ctx, 1);
    } else if (ctx->type_index == 1) {
        /* One polynomial plus "where K sits": no separate A/B arrays. */
        int power;
        (void)f_poly(ctx, fi, input.constant, n + 1);
        fi += n + 1;
        power = f_int(ctx, fi);
        if (power < 0) power = 0;
        if (power > n) power = n;
        input.slope[n - power] = f_num(ctx, fi + 1);
        ctx->parameter_routh.order = input.order;
        memcpy(ctx->parameter_routh.constant, input.constant, sizeof(ctx->parameter_routh.constant));
        memcpy(ctx->parameter_routh.slope, input.slope, sizeof(ctx->parameter_routh.slope));
    } else {
        (void)f_poly(ctx, fi, input.constant, n + 1);
        fi += n + 1;
        (void)f_poly(ctx, fi, input.slope, n + 1);
        fi += n + 1;
        input.k_lo = f_num(ctx, fi);
        input.k_hi = f_num(ctx, fi + 1);
        input.w_lo = f_num(ctx, fi + 2);
        input.w_hi = f_num(ctx, fi + 3);
    }
    /* 取值留在 C(f_poly/f_num 解析字段文本),编排交给 Rust;
       文档槽位直接指向上下文里的数组,没有拷贝也没有分配。 */
    if (ctx->type_index != 1) input.routh = &ctx->routh;
    cn_sink_init(&sink, ctx);
    if(ctx->course_tool_origin==12||ctx->course_tool_origin==13)
        (void)cn_rust_doc_routh_course(&input,ctx->type_index,
            ctx->course_tool_origin+1,&sink);
    else
        (void)cn_rust_doc_routh(&input, ctx->type_index, &sink);
    cn_sink_done(&sink, ctx);
}
static void build_time(cn_context_t *ctx)
{
    cn_time_input_t input;
    cn_doc_sink_t sink;
    memset(&input, 0, sizeof(input));
    switch (ctx->type_index) {
    case 0:
        input.zeta = f_num(ctx, 0);
        input.wn = f_num(ctx, 1);
        break;
    case 1:
        input.mp = f_num(ctx, 0);
        break;
    case 2:
        input.a = f_num(ctx, 0);
        input.b = f_num(ctx, 1);
        break;
    case 3:
        input.sigma = f_num(ctx, 0);
        input.wd = f_num(ctx, 1);
        break;
    default:
        input.gain = f_num(ctx, 0);
        input.pole = f_num(ctx, 1);
        input.target_zeta = f_num(ctx, 2);
        break;
    }
    cn_sink_init(&sink, ctx);
    if(ctx->course_tool_origin==14 && ctx->type_index==2)
        (void)cn_rust_doc_time_course(&input,ctx->type_index,&sink);
    else
        (void)cn_rust_doc_time(&input, ctx->type_index, &sink);
    cn_sink_done(&sink, ctx);
    /* 绘图参数留在 C:它是画布状态,不是文档内容。 */
    if (sink.plot_request) {
        cn_prepare_step(ctx, sink.plot_zeta, sink.plot_wn);
        if(ctx->course_tool_origin==14)cn_course_line(ctx,"=看归一化阶跃响应");
    }
}
/* Rough pixel width of a document string: Han and full-width punctuation are
 * 11 px (9 px ink + 2 px spacing), everything else 6 px.  Only used to decide
 * where a known-values row may break, so an estimate is enough and it costs
 * no font lookup. */

/* The problem statement as the form holds it: as few rows as the width allows,
 * breaking only between fields.  Builders that restate the data in their own
 * "题" line skip this, so a page never repeats the same numbers twice. */


static void build_steady(cn_context_t *ctx)
{
    cn_steady_input_t input;
    cn_doc_sink_t sink;
    memset(&input, 0, sizeof(input));
    if (ctx->type_index <= 1) {
        input.num_deg = f_list(ctx, 0, input.num, CLIB_MAX_DEG + 1) - 1;
        input.den_deg = f_list(ctx, 1, input.den, CLIB_MAX_DEG + 1) - 1;
        if (ctx->type_index == 0) {
            input.signal = f_int(ctx, 2);
            input.amp = f_num(ctx, 3);
        } else if(ctx->course_tool_origin==3||ctx->course_tool_origin==4||
                  ctx->course_tool_origin==6||ctx->course_tool_origin==7||
                  ctx->course_tool_origin==8) {
            input.a0=0.0;input.a1=0.0;input.a2=0.0;
            if(ctx->course_tool_origin==4||ctx->course_tool_origin==7)
                input.a1=f_num(ctx,2);
            else if(ctx->course_tool_origin==6){
                input.a0=f_num(ctx,2);input.a1=f_num(ctx,3);
            }else if(ctx->course_tool_origin==8){
                input.a0=f_num(ctx,2);input.a1=f_num(ctx,3);input.a2=f_num(ctx,4);
            }
        } else {
            input.a0 = f_num(ctx, 2);
            input.a1 = f_num(ctx, 3);
            input.a2 = f_num(ctx, 4);
        }
    } else if (ctx->type_index <= 3) {
        input.num_deg = f_list(ctx, 0, input.num, CLIB_MAX_DEG + 1) - 1;
        input.den_deg = f_list(ctx, 1, input.den, CLIB_MAX_DEG + 1) - 1;
        input.h_num_deg = f_list(ctx, 2, input.h_num, CLIB_MAX_DEG + 1) - 1;
        input.h_den_deg = f_list(ctx, 3, input.h_den, CLIB_MAX_DEG + 1) - 1;
        input.reference = f_int(ctx, 4);
        input.dist_signal = f_int(ctx, 5);
        input.amp = f_num(ctx, 6);
    } else {
        input.a = f_num(ctx, 0);
        input.amp = f_num(ctx, 1);
        input.target = f_num(ctx, 2);
    }
    input.routh = &ctx->routh;
    input.steady = &ctx->steady;
    cn_sink_init(&sink, ctx);
    if(ctx->course_tool_origin==3||ctx->course_tool_origin==4||
       ctx->course_tool_origin==6||ctx->course_tool_origin==7||ctx->course_tool_origin==8) {
        int status=cn_rust_doc_steady_course(&input,ctx->type_index,
            ctx->course_tool_origin+1,&sink);
        if(status==CLIB_STATUS_INVALID||status==CLIB_STATUS_OVERFLOW)
            ctx->field_cursor=1; /* AC returns directly to D(s). */
    }else
        (void)cn_rust_doc_steady(&input, ctx->type_index, &sink);
    cn_sink_done(&sink, ctx);
}
static int prepare_pz(cn_context_t *ctx,const clib_cplx_t *p,int np,
    const clib_cplx_t *z,int nz,double gain,int kind)
{
    int i;
    if(np<1||np>12||nz<0||nz>12||!isfinite(gain))return 0;
    if(clib_pz_polynomial(p,np,ctx->plot_den)!=CLIB_STATUS_OK ||
        clib_pz_polynomial(z,nz,ctx->plot_num)!=CLIB_STATUS_OK) {
        doc_line(ctx,"复数极点与零点须成共轭对");return 0;
    }
    for(i=0;i<=nz;++i)ctx->plot_num[i]*=gain;
    if(kind==2) {
        memcpy(ctx->plot_poles,p,(size_t)np*sizeof(*p));
        memcpy(ctx->plot_zeros,z,(size_t)nz*sizeof(*z));
    }
    ctx->plot_nd=nz;ctx->plot_dd=np;ctx->plot_kind=kind;ctx->plot_ready=true;
    ctx->plot_lo=0.001;ctx->plot_hi=1000;ctx->plot_omega=ctx->plot_omega_doc=1;
    ctx->plot_center=ctx->plot_home_center=kind==2?-1:-0.5;
    ctx->plot_span=ctx->plot_home_span=kind==2?8:3;
    ctx->plot_readout=0;ctx->plot_pan=false;ctx->plot_y_center=0;
    if(kind==3)cn_bode_autofit(ctx);
    return 1;
}

static void build_root_locus(cn_context_t *ctx)
{
    cn_root_input_t input;
    cn_doc_sink_t sink;
    clib_root_breakaway_t br;
    clib_root_crossing_t cr;
    clib_root_angle_t ang;
    clib_root_three_real_t tr;
    int np, nz, status;
    memset(&input, 0, sizeof(input));
    np = f_cplx(ctx, 0, input.poles, CN_MAX_PZ_ENTRIES);
    nz = f_cplx(ctx, 1, input.zeros, CN_MAX_PZ_ENTRIES);
    input.pole_count = np;
    input.zero_count = nz;
    /* 绘图准备留在这里:它写的是画布状态,不是文档内容。 */
    if (ctx->type_index < 4 &&
        !prepare_pz(ctx, input.poles, np, input.zeros, nz, 1.0, 2))
        return;
    if (np > 6) ctx->plot_ready = false;
    if (ctx->type_index == 4) {
        /* 三实极点页的字段是 a、b 本身;其余页是搜索区间。 */
        input.a = f_num(ctx, 0);
        input.b = f_num(ctx, 1);
    } else {
        input.a = f_num(ctx, 2);
        input.b = f_num(ctx, 3);
    }
    input.selected = f_int(ctx, 2);
    input.kind = f_int(ctx, 3);
    input.asym = &ctx->asym;
    input.br = &br;
    input.cr = &cr;
    input.ang = &ang;
    input.tr = &tr;
    cn_sink_init(&sink, ctx);
    status = cn_rust_doc_root(&input, ctx->type_index, &sink);
    cn_sink_done(&sink, ctx);
    if (ctx->type_index == 4 && status == CLIB_STATUS_OK) {
        clib_cplx_t three[3];
        three[0].re = 0.0;
        three[1].re = -f_num(ctx, 0);
        three[2].re = -f_num(ctx, 1);
        three[0].im = three[1].im = three[2].im = 0.0;
        (void)prepare_pz(ctx, three, 3, input.zeros, 0, 1, 2);
    }
}
static void build_margin(cn_context_t *ctx)
{
    cn_margin_input_t input;
    cn_doc_sink_t sink;
    int np, nz, status;
    memset(&input, 0, sizeof(input));
    np = ctx->type_index < 3 ? f_cplx(ctx, 0, input.poles, CN_MAX_PZ_ENTRIES) : 0;
    nz = ctx->type_index < 2 ? f_cplx(ctx, 1, input.zeros, CN_MAX_PZ_ENTRIES) : 0;
    input.pole_count = np;
    input.zero_count = nz;
    /* 绘图准备留在这里:它写画布参数,同时决定这一页有没有图。 */
    if (ctx->type_index < 3 &&
        !prepare_pz(ctx, input.poles, np, input.zeros, nz,
                    ctx->type_index < 2 ? f_num(ctx, 2) : 1, 3))
        return;
    if (ctx->type_index < 3) {
        ctx->plot_lo = f_num(ctx, ctx->type_index < 2 ? 3 : 2);
        ctx->plot_hi = f_num(ctx, ctx->type_index < 2 ? 4 : 3);
    }
    switch (ctx->type_index) {
    case 0:
    case 1:
        input.gain = f_num(ctx, 2);
        input.lo = f_num(ctx, 3);
        input.hi = f_num(ctx, 4);
        break;
    case 2:
        input.target = f_num(ctx, 1);
        input.lo = f_num(ctx, 2);
        input.hi = f_num(ctx, 3);
        break;
    default:
        input.a = f_num(ctx, 0);
        input.b = f_num(ctx, 1);
        break;
    }
    cn_sink_init(&sink, ctx);
    status = cn_rust_doc_margin(&input, ctx->type_index, &sink);
    cn_sink_done(&sink, ctx);
    if (status != CLIB_STATUS_OK) return;
    if (ctx->type_index == 2) {
        int i;
        for (i = 0; i <= ctx->plot_nd; ++i) ctx->plot_num[i] *= input.plot_gain;
    } else if (ctx->type_index == 3) {
        ctx->plot_num[0] = f_num(ctx, 0);
        ctx->plot_den[0] = 0;
        ctx->plot_den[1] = f_num(ctx, 1);
        ctx->plot_den[2] = 1;
        ctx->plot_nd = 0;
        ctx->plot_dd = 2;
        ctx->plot_ready = true;
        ctx->plot_kind = 3;
    } else if (ctx->type_index == 4) {
        ctx->plot_num[0] = 1;
        ctx->plot_num[1] = f_num(ctx, 0) * f_num(ctx, 1);
        ctx->plot_den[0] = 1;
        ctx->plot_den[1] = f_num(ctx, 1);
        ctx->plot_nd = ctx->plot_dd = 1;
        ctx->plot_ready = true;
        ctx->plot_kind = 3;
    }
    if (ctx->type_index >= 3 && ctx->plot_ready) {
        ctx->plot_lo = 0.001;
        ctx->plot_hi = 1000;
        ctx->plot_omega = ctx->plot_omega_doc = 1;
        ctx->plot_center = ctx->plot_home_center = -0.5;
        ctx->plot_span = ctx->plot_home_span = 3;
        cn_bode_autofit(ctx);
    }
}
static void build_mason(cn_context_t *ctx)
{
    cn_mason_input_t input;
    cn_doc_sink_t sink;
    int status = CLIB_STATUS_OK;
    memset(&input, 0, sizeof(input));
    if (ctx->type_index == 2) {
        int nd = f_int(ctx, 0), dd = f_int(ctx, 1), i;
        if (nd < 0 || nd >= CN_DOC_MAX_POLY || dd < 0 || dd >= CN_DOC_MAX_POLY) {
            doc_line(ctx, "【答】分子或分母阶次超出范围");
            return;
        }
        /* 绘图数组是画布状态,先按字段填好,再交给 Rust 出文字。 */
        for (i = 0; i <= nd; ++i) ctx->plot_num[nd - i] = f_num(ctx, 2 + i);
        for (i = 0; i <= dd; ++i) ctx->plot_den[dd - i] = f_num(ctx, 3 + nd + i);
        input.num_degree = nd;
        input.den_degree = dd;
        memcpy(input.num, ctx->plot_num, sizeof(input.num));
        memcpy(input.den, ctx->plot_den, sizeof(input.den));
    } else if (ctx->type_index == 0) {
        int n = f_int(ctx, 0), src = f_int(ctx, 1), sink_node = f_int(ctx, 2);
        int m = f_int(ctx, 3), e, base = 4;
        input.node_count = n;
        input.source = src;
        input.sink_node = sink_node;
        input.edge_count = m;
        if (n < 2 || n > CLIB_MAX_NODES || m < 0 || m > CN_MAX_EDGES ||
            f_num(ctx, 0) != n || f_num(ctx, 1) != src ||
            f_num(ctx, 2) != sink_node || f_num(ctx, 3) != m) {
            input.input_error = 1;
        } else {
            for (e = 0; e < m; ++e) {
                double values[4] = {0.0, 0.0, 0.0, 0.0};
                int count = f_list(ctx, base + e, values, 4);
                if (count != 3 || values[0] < 0 || values[0] >= n ||
                    values[1] < 0 || values[1] >= n ||
                    values[0] != floor(values[0]) || values[1] != floor(values[1])) {
                    input.input_error = 2;
                    break;
                }
                input.edges[e].from = (int)values[0];
                input.edges[e].to = (int)values[1];
                input.edges[e].gain = values[2];
            }
        }
    } else {
        int i;
        for (i = 0; i < 6; ++i) input.nested[i] = f_num(ctx, i);
    }
    input.mason = &ctx->mason;
    cn_sink_init(&sink, ctx);
    status = cn_rust_doc_mason(&input, ctx->type_index, &sink);
    cn_sink_done(&sink, ctx);
    if (ctx->type_index != 2 || status != CLIB_STATUS_OK || !input.plot_ok) return;
    /* 传递函数页的伯德图:画布参数按阶次直接取自字段。 */
    ctx->plot_nd = input.num_degree;
    ctx->plot_dd = input.den_degree;
    ctx->plot_kind = 3;
    ctx->plot_ready = true;
    ctx->plot_lo = 0.01;
    ctx->plot_hi = 100;
    ctx->plot_omega = 1;
    ctx->plot_center = ctx->plot_home_center = -0.5;
    ctx->plot_span = ctx->plot_home_span = 3;
    ctx->plot_omega_doc = 1;
    ctx->plot_readout = 0;
    cn_bode_autofit(ctx);
}
static void build_state(cn_context_t *ctx)
{
    cn_state_input_t input;
    cn_doc_sink_t sink;
    clib_ctrl_result_t ctrl;
    clib_obs_result_t obs;
    clib_transfer_result_t tf;
    int n = f_int(ctx, 0), r, k, base = 1, status;
    memset(&input, 0, sizeof(input));
    if (n < 1) n = 1;
    if (n > CN_MAX_N) n = CN_MAX_N;
    input.order = n;
    for (r = 0; r < n * n; ++r) input.a[r] = f_num(ctx, base + r);
    base += n * n;
    if (ctx->type_index == 0) {
        for (k = 0; k < n; ++k) input.b[k] = f_num(ctx, base + k);
    } else if (ctx->type_index == 1) {
        for (k = 0; k < n; ++k) input.c[k] = f_num(ctx, base + k);
    } else if (ctx->type_index == 3) {
        for (k = 0; k < n; ++k) {
            input.b[k] = f_num(ctx, base + k);
            input.c[k] = f_num(ctx, base + n + k);
        }
        input.d = f_num(ctx, base + 2 * n);
    }
    input.ctrl = &ctrl;
    input.obs = &obs;
    /* 特征值结果留在上下文里:看特征向量的视图还要用。 */
    input.eigen = &ctx->eigen;
    input.tf = &tf;
    cn_sink_init(&sink, ctx);
    status = cn_rust_doc_state(&input, ctx->type_index, &sink);
    cn_sink_done(&sink, ctx);
    if (ctx->type_index != 3 || status != CLIB_STATUS_OK || !input.plot_ok) return;
    for (k = 0; k <= n; ++k) {
        ctx->plot_num[k] = tf.num_desc[n - k];
        ctx->plot_den[k] = tf.den_desc[n - k];
    }
    ctx->plot_nd = n;
    ctx->plot_dd = n;
    ctx->plot_kind = 3;
    ctx->plot_ready = true;
    ctx->plot_lo = 0.01;
    ctx->plot_hi = 100;
    ctx->plot_omega = ctx->plot_omega_doc = 1;
    ctx->plot_span = ctx->plot_home_span = 3;
    ctx->plot_center = ctx->plot_home_center = -0.5;
    ctx->plot_readout = 0;
    cn_bode_autofit(ctx);
}
bool cn_check_field(cn_context_t *ctx, int index)
{
    if(index<0||index>=ctx->field_count)return false;
    const cn_field_t *field = &ctx->fields[index];
    bool syntax = valid_field(field);
    bool range = true;
    if (syntax && index < cn_structural_field_count(ctx)) {
        double value = f_num(ctx, index);
        double low = 1.0, high = ctx->class_index == 0 ? CLIB_MAX_ORDER : CN_MAX_N;
        if(ctx->class_index==CN_COURSE_CLASS){low=0.0;high=12.0;}
        if (ctx->class_index == 5) {
            if(ctx->type_index==2){low=index==0?0:1;high=8;}
            else {
                low = index == 0 ? 2.0 : 0.0;
                high = index == 0 ? CLIB_MAX_NODES :
                       index == 3 ? CN_MAX_EDGES : f_num(ctx, 0) - 1.0;
            }
        }
        if (ctx->class_index == 0 && ctx->type_index == 1) high = 4;
        if (ctx->class_index == 0 && ctx->type_index == 2) low = 2;
        range = value == floor(value) && value >= low && value <= high;
    }
    if(syntax && ctx->class_index!=CN_COURSE_CLASS) {
        if(field->kind==CN_FIELD_LIST) {
            double values[CN_LIST_VALUES];int count=parse_list(field->text,values,CN_LIST_VALUES);
            range=count>0;
            if(ctx->class_index==6)range=count==f_int(ctx,0);
            if(ctx->class_index==2)range=count>0&&count<=CLIB_MAX_DEG+1;
            if(ctx->class_index==5&&ctx->type_index==0)range=count==3;
        }
        if(field->kind==CN_FIELD_CPLX) {
            clib_cplx_t values[CN_MAX_PZ_ENTRIES];
            int count=parse_cplx(field->text,values,CN_MAX_PZ_ENTRIES);
            range=count>=0 && (index!=0||count>0);
        }
        if(ctx->class_index==2) {
            int choice=(ctx->type_index==0&&index==2)?2:
                (ctx->type_index==2||ctx->type_index==3)&&index==4?1:
                ctx->type_index==2&&index==5?2:ctx->type_index==3&&index==5?1:-1;
            if(choice>=0){double v=f_num(ctx,index);range=v==floor(v)&&v>=0&&v<=choice;}
        }
        if(ctx->class_index==0&&ctx->type_index==1){
            int n=f_int(ctx,0);
            if(n<1)n=1;
            if(n>CLIB_MAX_ORDER)n=CLIB_MAX_ORDER;
            if(index==n+2){double v=f_num(ctx,index);range=v==floor(v)&&v>=0&&v<=n;}
        }
        if(ctx->class_index==3&&ctx->type_index==3&&index>=2){
            double v=f_num(ctx,index);range=v==floor(v)&&v>=0;
            if(index==3)range=range&&v<=1;
        }
    }
    if (syntax && range) return true;
    ctx->doc_count = 0;
    ctx->doc_top = 0;
    ctx->doc_x = 0;
    ctx->plot_kind = 0;
    ctx->plot_ready = false;
    ctx->field_cursor = index;
    doc_line(ctx, syntax ? "请输入范围内的整数" : "参数格式错误：");
    doc_line(ctx, field->label);
    doc_line(ctx, syntax ? field->hint : "请输入完整的有限数值");
    doc_line(ctx, "AC返回修改参数");
    return false;
}

static void build_document(cn_context_t *ctx);
void cn_build_document(cn_context_t *ctx)
{
    uint32_t start = cn_profile_begin(ctx);
    build_document(ctx);
    cn_profile_end(ctx,CN_PHASE_DOCUMENT,start);
}

static void build_document(cn_context_t *ctx)
{
#ifdef CN_TEST_DEBUG
    {
        int di;
        printf("doc dbg class=%d type=%d fields=%d:", ctx->class_index,
               ctx->type_index, ctx->field_count);
        for (di = 0; di < ctx->field_count; ++di)
            printf(" [%d]%s=%s", di, ctx->fields[di].label,
                   ctx->fields[di].text);
        printf("\n");
    }
#endif
    ctx->doc_count = 0;
    ctx->doc_top = 0;
    ctx->plot_ready = false;
    ctx->doc_x=0;ctx->plot_kind=0;ctx->plot_readout=0;
    ctx->plot_pan=true;ctx->plot_y_center=0;ctx->plot_home_lo=ctx->plot_home_hi=0;
    ctx->bode_mag_center=ctx->bode_mag_home=0;
    ctx->bode_phase_center=ctx->bode_phase_home=-180;
    ctx->plot_cart_span=ctx->plot_cart_home=3;
    ctx->doc_overflow=false;
    {
        int i;
        for (i = 0; i < ctx->field_count; ++i) {
            if (!cn_check_field(ctx, i)) { cn_layout_document(ctx); return; }
        }
    }
    if (ctx->class_index == CN_COURSE_CLASS) {
        cn_course_document(ctx);
        if(ctx->doc_overflow){
            ctx->doc_count=0;
            doc_line(ctx,"【答】完整过程超出容量，请简化");
            ctx->plot_ready=false;
        }
        cn_layout_document(ctx);
        return;
    }
    cn_parameter_document(ctx);
    /* Classes 2 and 3 restate their data in the "题" line: G(s), poles and zeros. */
    /* Each statement line names its own data ("由 $ζ=0.5$、$ω_n=2$ 求…"), so a
       generic field dump would only repeat it as a label table. */
    switch (ctx->class_index) {
    case CN_QUICK_CLASS:
    case CN_CONCEPT_CLASS: {
        cn_doc_sink_t sink;
        cn_sink_init(&sink, ctx);
        if (ctx->class_index == CN_CONCEPT_CLASS)
            cn_rust_concept_document(ctx->type_index, &sink);
        else
            cn_rust_quick_document(ctx->type_index, &sink);
        cn_sink_done(&sink, ctx);
        break;
    }
    case 0: build_routh(ctx); break;
    case 1: build_time(ctx); break;
    case 2: build_steady(ctx); break;
    case 3: build_root_locus(ctx); break;
    case 4: build_margin(ctx); break;
    case 5: build_mason(ctx); break;
    default: build_state(ctx); break;
    }
    if (ctx->doc_count == 0) doc_line(ctx, "(空文档)");
    if(ctx->plot_ready){
        doc_line(ctx,"等号看图，DEL复位");
    }
    if(ctx->doc_overflow){
        /* Rust can report a byte overflow before the document is full.  The
           error must be inside doc_count and replace the incomplete answer. */
        ctx->doc_count=0;
        doc_line(ctx,"【答】完整过程超出容量，请简化");
        ctx->plot_ready=false;
    }
    cn_layout_document(ctx);
}

void cn_course_field(cn_context_t *ctx, const char *label, const char *hint,
                     int kind, const char *initial)
{ add_field(ctx, label, hint, kind, initial); }
void cn_course_field_tag(cn_context_t *ctx, const char *label,
                         const char *hint, int kind, const char *initial,
                         int tag)
{ add_field_tag(ctx, label, hint, kind, initial, tag); }
void cn_course_line(cn_context_t *ctx, const char *line) { doc_line(ctx, line); }
void cn_course_number(cn_context_t *ctx, const char *label, double value)
{ doc_num_line(ctx, label, value); }






















