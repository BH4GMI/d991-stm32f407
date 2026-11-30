#include "calculator_ui_render.h"

#include "calculator_extension_menu_backgrounds_generated.h"
#include "calculator_extension_menu_icons_generated.h"
#include "calculator_formula.h"
#include "calculator_engine.h"
#include "calculator_ui_zh_font.h"
#include "calculator_ui_view.h"
#include "d991_ui_cell.h"
#include "d991_ui_table.h"

#include <stdio.h>
#include <string.h>

#define MENU_TILE_HEIGHT   23u
/* Rows kept free between the sequence glyph ink and the tile's last row: the
   notch artwork has its own border there, so a digit that touches the edge
   reads as hanging out of the tile. */
#define MENU_NUMBER_INSET  3u

static bool render_formula_expression(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                      const calculator_ui_font_provider_t *font);
static bool render_formula_result(d991_lcd_t *lcd, const char *result,
                                  bool large_font,
                                  const calculator_ui_font_provider_t *font);
static bool render_table_formula(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                 const calculator_ui_font_provider_t *font);
static bool render_formula_line(d991_lcd_t *lcd, const char *line, int16_t left,
    int16_t top, uint8_t region_height, bool right_aligned, bool large_font,
    const calculator_ui_font_provider_t *font);
static bool render_inline_formula(d991_lcd_t *lcd, const char *expression,
    calculator_ui_rect_t area, const calculator_ui_font_provider_t *font);
static const char *polynomial_model(uint8_t degree);
static const char *inequality_relation_text(uint8_t relation);
static void draw_large_numeric_value(d991_lcd_t *lcd, calculator_ui_rect_t area,
    const char *text, const calculator_ui_font_provider_t *font);
static uint8_t line_mode_total_rows(const calculator_ui_t *ui);
static uint8_t line_mode_pitch(const calculator_ui_t *ui);
static uint8_t line_mode_result_rows(const calculator_ui_t *ui);
static uint8_t line_mode_input_rows(const calculator_ui_t *ui);
static calculator_ui_text_font_t line_mode_font(const calculator_ui_t *ui);
static int16_t line_mode_baseline(const calculator_ui_t *ui, uint8_t row,
    const char *text, const calculator_ui_font_provider_t *font);
static void render_tool_rows(d991_lcd_t *lcd,const calculator_ui_font_provider_t *font,
    const char *title,const char *badge,const char *const *items,unsigned count);
static calculator_formula_t formula_workspace;
/* A formula is one visual run.  Keep its font decision across parser nodes. */
static bool formula_mixed_text;
static bool formula_compact_override;
static bool formula_large_font;
static bool formula_script_font;
static bool frame_has_blinking_caret;
static bool render_english;
/* Set while drawing a name that an extension package supplied: that text is
   package metadata, not UI chrome, so it is drawn unchanged in both languages. */
static bool render_external_text;

/* English mode must never draw Chinese UI text.  Every label that falls back
   to its Chinese source is recorded so the host preview and automated tests can
   report the missing translation instead of shipping a mixed frame.  The pool
   exists only in the preview build; firmware links the no-op variant so the
   RAM budget is untouched. */
#ifdef D991_UI_I18N_TRACK
#define RENDER_UNTRANSLATED_CAPACITY 128u
#define RENDER_UNTRANSLATED_LENGTH 48u
static char untranslated_text[RENDER_UNTRANSLATED_CAPACITY][RENDER_UNTRANSLATED_LENGTH];
static uint8_t untranslated_text_count;
static bool untranslated_text_overflow;

/* Only Han text needs a translation: values, formulas and symbols such as
   "x1=1∠90" or "x≤-3, 1≤x" are computed results and are identical in both
   languages, so they must not be reported as missing labels. */
static bool text_has_han(const char *text)
{
    const unsigned char *cursor = (const unsigned char *)text;
    while (*cursor != '\0') {
        uint32_t code_point;
        size_t length;
        if (cursor[0] < 0x80u) {
            ++cursor;
            continue;
        }
        if ((cursor[0] & 0xe0u) == 0xc0u) length = 2u;
        else if ((cursor[0] & 0xf0u) == 0xe0u) length = 3u;
        else if ((cursor[0] & 0xf8u) == 0xf0u) length = 4u;
        else return true;   /* malformed byte: report it rather than hide it */
        if (length == 2u) {
            code_point = ((uint32_t)(cursor[0] & 0x1fu) << 6) |
                         (uint32_t)(cursor[1] & 0x3fu);
        } else if (length == 3u) {
            code_point = ((uint32_t)(cursor[0] & 0x0fu) << 12) |
                         ((uint32_t)(cursor[1] & 0x3fu) << 6) |
                         (uint32_t)(cursor[2] & 0x3fu);
        } else {
            code_point = ((uint32_t)(cursor[0] & 0x07u) << 18) |
                         ((uint32_t)(cursor[1] & 0x3fu) << 12) |
                         ((uint32_t)(cursor[2] & 0x3fu) << 6) |
                         (uint32_t)(cursor[3] & 0x3fu);
        }
        if (code_point >= 0x4e00u && code_point <= 0x9fffu) return true;
        cursor += length;
    }
    return false;
}

static void record_untranslated(const char *text)
{
    uint8_t index;
    size_t length;
    if (text == NULL || !text_has_han(text)) return;
    for (index = 0u; index < untranslated_text_count; ++index) {
        if (strcmp(untranslated_text[index], text) == 0) return;
    }
    if (untranslated_text_count >= RENDER_UNTRANSLATED_CAPACITY) {
        /* Never let the cap hide a missing translation from the gate. */
        untranslated_text_overflow = true;
        return;
    }
    length = strlen(text);
    if (length >= RENDER_UNTRANSLATED_LENGTH) length = RENDER_UNTRANSLATED_LENGTH - 1u;
    memcpy(untranslated_text[untranslated_text_count], text, length);
    untranslated_text[untranslated_text_count][length] = '\0';
    ++untranslated_text_count;
}

uint8_t calculator_ui_render_untranslated_count(void)
{
    return untranslated_text_count;
}

bool calculator_ui_render_untranslated_overflow(void)
{
    return untranslated_text_overflow;
}

const char *calculator_ui_render_untranslated_text(uint8_t index)
{
    return index < untranslated_text_count ? untranslated_text[index] : NULL;
}
#else
static void record_untranslated(const char *text) { (void)text; }
uint8_t calculator_ui_render_untranslated_count(void) { return 0u; }
bool calculator_ui_render_untranslated_overflow(void) { return false; }
const char *calculator_ui_render_untranslated_text(uint8_t index)
{
    (void)index;
    return NULL;
}
#endif

typedef struct {
    const char *zh;
    const char *en;
} ui_translation_t;

/* Chinese label -> English label, keyed by the exact Chinese text or by a
   formatting template ("Mat%c 操作"); see localized_text(). */
static const ui_translation_t ui_translations[] = {
        /* Settings and application names. */
        {"设置", "Settings"},
        {"计算设置", "Calculation Settings"},
        {"系统设置", "System Settings"},
        {"复位", "Reset"},
        {"计算", "Calculate"},
        {"统计", "Statistics"},
        {"表格", "Table"},
        {"方程", "Equation"},
        {"不等式", "Inequality"},
        {"复数", "Complex"},
        {"基数", "Base-N"},
        {"矩阵", "Matrix"},
        {"向量", "Vector"},
        {"比例", "Ratio"},
        {"D991扩展", "D991 Extensions"},
        {"设备工具", "Device Tools"},
        {"D991设备工具", "D991 Device Tools"},
        {"频率设置", "Clock Settings"},
        {"功能目录", "Catalog"},
        {"函数与分析", "Functions & Analysis"},
        {"其他", "Other"},
        {"概率", "Probability"},
        {"算术运算", "Arithmetic"},
        {"角度/坐标转换/六十进制", "Angle / Coordinates / DMS"},
        {"双曲线/三角函数", "Hyperbolic / Trig"},
        {"科学常数 SI", "Scientific Constants"},
        {"单位换算", "Unit Conversion"},
        {"结果格式", "Result Format"},
        {"变量", "Variables"},
        {"统计变量", "Statistics Variables"},
        {"向量目录", "Vector Catalog"},
        {"基数目录", "Base-N Catalog"},
        {"工具", "Tools"},
        {"=执行", "= runs"},
        {"无可用项目", "No Items Available"},
        {"函数", "Function"},
        {"多语句/赋值", "Statements / Assign"},
        {"运算验证", "Verify"},
        {"工程符号目录", "Engineering Symbols"},
        {"工程符号", "Engineering Symbols"},
        {"通用常数", "General Constants"},
        {"电磁常数", "Electromagnetic"},
        {"原子与核常数", "Atomic & Nuclear"},
        {"物理与化学常数", "Physical & Chemical"},
        {"采用值", "Adopted Values"},
        {"长度", "Length"},
        {"面积", "Area"},
        {"体积", "Volume"},
        {"质量", "Mass"},
        {"速度", "Speed"},
        {"压强", "Pressure"},
        {"能量", "Energy"},
        {"功率", "Power"},
        {"温度", "Temperature"},
        {"小数", "Decimal"},
        {"标准", "Standard"},
        {"科学常数", "Scientific Constants"},
        {"调用", "Recall"},
        {"赋值", "Store"},
        {"清空", "Clear"},
        {"撤消", "Undo"},
        {"插入", "Insert"},
        {"删除", "Delete"},
        {"运算验证开启", "Verify On"},
        {"运算验证关闭", "Verify Off"},
        {"运算验证开/关", "Verify On/Off"},
        {"化简 自动/手动", "Simplify Auto/Manual"},
        {"化简 手动", "Simplify Manual"},
        {"化简 自动", "Simplify Auto"},
        {"x估值(", "x estimate("},
        {"y估值(", "y estimate("},
        {"x1估值(", "x1 estimate("},
        {"x2估值(", "x2 estimate("},
        {"x平均值", "Mean x"},
        {"y平均值", "Mean y"},
        {"单位向量(", "Unit Vector("},
        {"向量模长(", "Vector Norm("},
        {"向量夹角(", "Vector Angle("},
        {"向量积(", "Cross Product("},
        {"数量积(", "Dot Product("},
        {"毫 (m)", "Milli (m)"},
        {"微 (μ)", "Micro (μ)"},
        {"纳 (n)", "Nano (n)"},
        {"皮 (p)", "Pico (p)"},
        {"飞 (f)", "Femto (f)"},
        {"千 (k)", "Kilo (k)"},
        {"兆 (M)", "Mega (M)"},
        {"吉 (G)", "Giga (G)"},
        {"太 (T)", "Tera (T)"},
        {"拍 (P)", "Peta (P)"},
        {"艾 (E)", "Exa (E)"},
        {"质因数分解", "Prime Factorization"},
        {"代数形式(a+bi)", "Rectangular (a+bi)"},
        {"极坐标形式(r∠θ)", "Polar (r∠θ)"},
        {"假分数", "Improper Fraction"},
        {"带分数", "Mixed Fraction"},
        {"工程记数法", "Engineering Notation"},
        {"六十进制", "Sexagesimal"},
        {"单变量结果", "1-Variable Results"},
        {"双变量结果", "2-Variable Results"},
        {"统计计算", "Statistics Calculation"},
        {"回归计算结果", "Regression Results"},
        {"统计结果", "Statistics Results"},
        {"统计计算结果", "Statistics Calculation"},
        {"数表工具", "Table Tools"},
        {"表格工具", "Table Tools"},
        {"表格范围", "Table Range"},
        {"表格类型", "Table Type"},
        {"重新计算", "Recalculate"},
        {"编辑工具菜单", "Edit Tools"},
        {"编辑x", "Edit x"},
        {"全部删除", "Delete All"},
        {"清除全部数据", "Clear All Data"},
        {"返回工具菜单", "Back to Tools"},
        {"无数表数据", "No Table Data"},
        {"CALC工具可重新生成", "Use CALC Tools to Rebuild"},
        {"选择统计类型", "Select Statistics Type"},
        {"选择回归类型", "Select Regression Type"},
        {"回归类型", "Regression Type"},
        {"单变量统计", "1-Variable Statistics"},
        {"双变量统计", "2-Variable Statistics"},
        {"矩阵菜单  按数字选择", "Matrix Menu: Choose Number"},
        {"矩阵变量  按数字插入", "Matrix Variables: Insert Number"},
        {"更多运算  按数字插入", "More Operations: Insert Number"},
        {"矩阵绝对值  选择矩阵", "Matrix Absolute: Select Matrix"},
        {"行列式  选择矩阵", "Determinant: Select Matrix"},
        {"逆矩阵  选择矩阵", "Inverse: Select Matrix"},
        {"转置  选择矩阵", "Transpose: Select Matrix"},
        {"定义", "Define"},
        {"按数字插入", "Choose Number to Insert"},
        {"选择矩阵", "Select Matrix"},
        {"返回", "Back"},
        {"新建", "New"},
        {"编辑", "Edit"},
        {"删除", "Delete"},
        {"复制", "Copy"},
        {"插入行", "Insert Row"},
        {"删除行", "Delete Row"},
        {"全部删除", "Delete All"},
        {"排序", "Sort"},
        {"频数", "Frequency"},
        {"输入", "Input"},
        {"输出", "Output"},
        {"确认", "Confirm"},
        {"选择", "Select"},
        {"下一页", "Next Page"},
        {"上一页", "Previous Page"},
        {"页", "Page"},
        {"范围", "Range"},
        {"类型", "Type"},
        {"清除", "Clear"},
        {"开始", "Start"},
        {"结束", "End"},
        {"步长", "Step"},
        {"方程", "Equation"},
        {"多项式", "Polynomial"},
        {"未知数", "Unknowns"},
        {"系数", "Coefficients"},
        {"式1", "Eq. 1"},
        {"式2", "Eq. 2"},
        {"式3", "Eq. 3"},
        {"式4", "Eq. 4"},
        {"无解", "No Solution"},
        {"未收敛", "Not Converged"},
        {"参数错误", "Argument Error"},
        {"语法错误", "Syntax Error"},
        {"数学错误", "Math Error"},
        {"除数为零", "Division by Zero"},
        {"数值溢出", "Overflow"},
        {"矩阵奇异", "Singular Matrix"},
        {"容量不足", "Out of Memory"},
        {"维数错误", "Dimension Error"},
        {"输入已满", "Input Full"},
        {"结果溢出", "Result Overflow"},
        {"回归类型无效", "Invalid Regression Type"},
        {"没有统计数据", "No Statistics Data"},
        {"统计结果无效", "Invalid Statistics Result"},
        {"矩阵编号错误", "Invalid Matrix Index"},
        {"矩阵尺寸错误", "Invalid Matrix Size"},
        {"矩阵元素无效", "Invalid Matrix Element"},
        {"矩阵元素溢出", "Matrix Element Overflow"},
        {"向量编号错误", "Invalid Vector Index"},
        {"向量维数错误", "Invalid Vector Dimension"},
        {"向量元素溢出", "Vector Element Overflow"},
        {"无此变量", "Variable Not Defined"},
        {"仅手动化简可用", "Only Available in Manual Simplify"},
        {"复制源无效", "Invalid Copy Source"},
        {"复制源未定义", "Copy Source Not Defined"},
        {"设备工具", "Device Tools"},
        {"存储管理", "Storage Management"},
        {"频率设置", "Clock Settings"},
        {"频率", "Frequency"},
        {"上下选择  =确定  AC返回", "UP/DN Select  = Confirm  AC Back"},
        {"上下选择  =启动  菜单/AC返回", "UP/DN Select  = Run  MENU/AC Back"},
        {"上下选择  =运行  AC返回", "UP/DN Select  = Run  AC Back"},
        {"按数字选择", "Choose Number"},
        {"输入/输出", "Input/Output"},
        {"角度单位", "Angle Unit"},
        {"显示格式", "Number Format"},
        {"1 位数 (Fix)", "1 Fixed (Fix)"},
        {"2 科学 (Sci)", "2 Scientific (Sci)"},
        {"3 常规 (Norm)", "3 Normal (Norm)"},
        {"工程符号", "Engineering Symbols"},
        {"分数结果", "Fraction Result"},
        {"复数结果", "Complex Result"},
        {"数字分隔", "Digit Separator"},
        {"小数点显示", "Decimal Point"},
        {"对比度", "Contrast"},
        {"多行字体", "Multi-line Font"},
        {"数学字体", "Math Font"},
        {"大字", "Large"},
        {"语言", "Language"},
        {"存储管理", "Storage Management"},
        {"频率", "Frequency"},
        {"自动关机", "Auto Power Off"},
        {"中文", "Chinese"},
        {"开", "On"},
        {"关", "Off"},
        {"度(D)", "Degree (D)"},
        {"弧度(R)", "Radian (R)"},
        {"百分度(G)", "Gradian (G)"},
        {"带分数", "Mixed Fraction"},
        {"假分数", "Improper Fraction"},
        {"逗点 (,)", "Comma (,)"},
        {"句点 (.)", "Period (.)"},
        {"普通字体(最多4行)", "Normal Font (4 lines max)"},
        {"小字体(最多6行)", "Small Font (6 lines max)"},
        {"AC返回 =确定", "AC: Back   =: Select"},
        {"上下选择  =确定  AC返回", "UP/DN  = Enter  AC Back"},
        {"3 统计编辑器", "3 Data Editor"},
        {"统计计算菜单", "Statistics Tools"},
        {"2 统计编辑器", "2 Data Editor"},
        {"数字选择  AC返回", "Choose Number  AC Back"},
        {"求解方程", "Solve Equation"},
        {"统计计算  双变量", "Statistics  2-Variable"},
        {"统计计算  单变量", "Statistics  1-Variable"},
        {"公式过长", "Expression Too Long"},
        {"已取消", "Cancelled"},
        {"正在求解...", "Solving..."},
        {"AC取消", "AC: Cancel"},
        {"积分", "Integral"},
        {"微分", "Derivative"},
        {"求和", "Summation"},
        {"求积", "Product"},
        {"正在计算...", "Calculating..."},
        {"错误", "Error"},
        {"结果无法排版", "Cannot Format Result"},
        {"1 d 十进制", "1 d Decimal"},
        {"2 h 十六进制", "2 h Hexadecimal"},
        {"3 b 二进制", "3 b Binary"},
        {"4 o 八进制", "4 o Octal"},
        {"位运算 1/2", "Bitwise Ops 1/2"},
        {"进制前缀 2/2", "Base Prefixes 2/2"},
        {"4逆矩  5转置  6更多", "4 Inv  5 Transpose  6 More"},
        {"1 A^2  2 A^3  3单位", "1 A^2  2 A^3  3 Identity"},
        {"4 A+B  5 A-B  6绝对值", "4 A+B  5 A-B  6 Abs"},
        {"无法收敛", "Not Converged"},
        {"继续", "Continue"},
        {"退出", "Exit"},
        {"方向选择  =确认", "Arrows Select  = Confirm"},
        {"AC初值  SHIFT+=选变量", "AC: Initial  SHIFT+=: Variable"},
        {"正确答案", "Correct Answer"},
        {"=显示解  AC返回", "=: Show Solution  AC: Back"},
        {"1 清除 f/g 列", "1 Clear f/g Columns"},
        {"3 关闭运算验证", "3 Turn Verify Off"},
        {"3 开启运算验证", "3 Turn Verify On"},
        {"=继续  AC重试", "=: Continue  AC: Retry"},
        {"=重试  AC返回", "=: Retry  AC: Back"},
        {"数表", "Table"},
        {"方程运算验证", "Equation Verify"},
        {"2 统计计算", "2 Statistics"},
        {"3 统计计算", "3 Statistics"},
        {"选择统计操作", "Select Statistics Action"},
        {"1 x升序", "1 x Ascending"},
        {"2 x降序", "2 x Descending"},
        {"3 y升序", "3 y Ascending"},
        {"4 y降序", "4 y Descending"},
        {"5 Freq升序", "5 Freq Ascending"},
        {"6 Freq降序", "6 Freq Descending"},
        {"7 单变量 8 双变量", "7 1-Var  8 2-Var"},
        {"4 编辑数据 5 排序", "4 Edit Data  5 Sort"},
        {"6 清除全部 3 回归 >", "6 Clear All  3 Regression >"},
        {"7 线性回归", "7 Linear Regression"},
        {"8 二次回归", "8 Quadratic Regression"},
        {"9 对数回归", "9 Logarithmic Regression"},
        {"4 e指数回归", "4 Exponential Regression"},
        {"5 ab指数回归", "5 ab Exponential Regression"},
        {"6 乘方回归", "6 Power Regression"},
        {"1 逆回归", "1 Inverse Regression"},
        {"统计工具", "Statistics Tools"},
        {"回归类型 2/3 ↓", "Regression Types 2/3 v"},
        {"回归类型 3/3 ↑", "Regression Types 3/3 ^"},
        {"OPTN目录 CALC工具", "OPTN: Catalog  CALC: Tools"},
        {"线性方程组", "Simultaneous Equations"},
        {"2个未知数", "2 Unknowns"},
        {"3个未知数", "3 Unknowns"},
        {"4个未知数", "4 Unknowns"},
        {"二次方程", "Quadratic Equation"},
        {"三次方程", "Cubic Equation"},
        {"四次方程", "Quartic Equation"},
        {"二次不等式", "Quadratic Inequality"},
        {"三次不等式", "Cubic Inequality"},
        {"四次不等式", "Quartic Inequality"},
        {"方向/2-4选择  =确定", "Arrows/2-4 Select  = Confirm"},
        {"选择关系", "Select Relation"},
        {"方向选择  =确定", "Arrows Select  = Confirm"},
        {"比例形式", "Ratio Form"},
        {"1/2选择  =确定", "Select 1/2  = Confirm"},
        {"=下一格/求解  AC全清", "=: Next/Solve  AC: Clear All"},
        {"无", "Empty"},
        {"Mat%c 操作", "Mat%c Actions"},
        {"操作", "Actions"},
        {"向量维数", "Vector Dimension"},
        {"维数", "Dimension"},
        {"仅支持二维/三维", "2D or 3D Only"},
        {"Vct%c 操作", "Vct%c Actions"},
        {"矩阵尺寸", "Matrix Size"},
        {"行数", "Rows"},
        {"列数", "Columns"},
        {"行", "Rows"},
        {"列", "Columns"},
        {"初始值", "Initial Value"},
        {"执行", "Run"},
        {"初始值", "Initial"},
        {"选择目标变量", "Select Variable"},
        {"方向选择  =确定  AC返回", "Arrows Select  = Confirm  AC Back"},
        {"计算数据 清除", "Calculator Data: Clear"},
        {"全部数据 清除", "All Data: Clear"},
        {"计算数据:无", "Calc Data: None"},
        {"计算数据:有", "Calc Data: Present"},
        {"内置Flash:正常", "Internal Flash: OK"},
        {"存储不可用", "Storage Unavailable"},
        {"再次按=确认", "Press = Again to Confirm"},
        {"设置 & 数据", "Settings & Data"},
        {"变量存储器", "Variable Memory"},
        {"全部初始化", "Initialize All"},
        {"再次按=确认  AC取消", "Press = Again  AC: Cancel"},
        {"空闲:", "Idle:"},
        {"静置:", "Quiet:"},
        {"交互:", "Interactive:"},
        {"静置", "Quiet"},
        {"交互", "Interactive"},
        {"性能测试", "Benchmark"},
        {"=重测  AC返回", "=Retry  AC Back"},
        {"测试中...", "Running..."},
        {"测试失败  =重测", "Test failed  =Retry"},
        {"=开始  AC返回", "=Start  AC Back"},
        {"计算:", "Compute:"},
        {"MatAns只读", "MatAns is Read-only"},
        {"数学输入/数学输出", "Math Input/Math Output"},
        {"线性输入/线性输出", "Line Input/Line Output"},
        {"数学输入/小数输出", "Math Input/Decimal Output"},
        {"线性输入/小数输出", "Line Input/Decimal Output"},
        {"上下选择", "UP/DN Select"},
        {"菜单/AC返回", "MENU/AC Back"},
        {"选择关系", "Select Relation"},
        {"1 双变量结果", "1 2-Variable Results"},
        {"2 回归计算结果", "2 Regression Results"},
        {"1 单变量结果", "1 1-Variable Results"},
        {"1定义  2变量  3Det", "1 Define  2 Vars  3 Det"},
        {"4 MatD  5 MatAns  6返回", "4 MatD  5 MatAns  6 Back"},
        {"=确认  AC返回", "=: Confirm  AC: Back"},
        {"数表工具 1/2 ↓", "Table Tools 1/2 v"},
        {"1 表格范围", "1 Table Range"},
        {"2 表格类型", "2 Table Type"},
        {"3 重新计算", "3 Recalculate"},
        {"4 编辑x 5插入 6删除", "4 Edit x  5 Insert  6 Delete"},
        {"数表工具 2/2 ↑", "Table Tools 2/2 ^"},
        {"1 清除全部数据", "1 Clear All Data"},
        {"2 返回工具菜单", "2 Back to Tools"},
        {"1 插入行", "1 Insert Row"},
        {"2 删除行", "2 Delete Row"},
        {"3 全部删除", "3 Delete All"},
        {"4 返回", "4 Back"},
        {"9 频数 开/关", "9 Frequency On/Off"},
        {"Mat%c  无", "Mat%c  Empty"},
        {"Vct%c  无", "Vct%c  Empty"},
        {"编辑 Vct%c", "Edit Vct%c"},
        {"编辑 Mat%c", "Edit Mat%c"},
        {"%c初始值", "%c Initial"},
        {"↑↓选择  =确认", "UP/DN Select  = Confirm"},
        {"空闲:", "Idle:"},
        {"计算:", "Compute:"},
        {"=播放  菜单/AC返回", "=: Play  MENU/AC Back"},
        {"电磁常数", "Electromagnetic Constants"},
        {"原子与核常数", "Atomic and Nuclear Constants"},
        {"物理与化学常数", "Physics and Chemistry Constants"},
        {"采用值", "Adopted Value"},
        {"长度", "Length"},
        {"面积", "Area"},
        {"体积", "Volume"},
        {"质量", "Mass"},
        {"速度", "Speed"},
        {"压强", "Pressure"},
        {"能量", "Energy"},
        {"功率", "Power"},
        {"温度", "Temperature"},
        {"调用", "Recall"},
        {"赋值", "Assign"},
        {"清空", "Clear"},
        {"撤消", "Undo"},
        {"插入", "Insert"},
        {"删除", "Delete"},
        {"运算验证开启", "Verify On"},
        {"运算验证关闭", "Verify Off"},
        {"运算验证开/关", "Verify On/Off"},
        {"化简 自动/手动", "Simplify Auto/Manual"},
        {"化简 手动", "Simplify Manual"},
        {"化简 自动", "Simplify Auto"},
        {"x估值(", "x Estimate("},
        {"y估值(", "y Estimate("},
        {"x1估值(", "x1 Estimate("},
        {"x2估值(", "x2 Estimate("},
        {"x平均值", "x Mean"},
        {"y平均值", "y Mean"},
        {"单位向量(", "Unit Vector("},
        {"向量模长(", "Vector Magnitude("},
        {"向量夹角(", "Vector Angle("},
        {"向量积(", "Cross Product("},
        {"数量积(", "Dot Product("},
        {"毫 (m)", "milli (m)"},
        {"微 (μ)", "micro (μ)"},
        {"纳 (n)", "nano (n)"},
        {"皮 (p)", "pico (p)"},
        {"飞 (f)", "femto (f)"},
        {"千 (k)", "kilo (k)"},
        {"兆 (M)", "mega (M)"},
        {"吉 (G)", "giga (G)"},
        {"太 (T)", "tera (T)"},
        {"拍 (P)", "peta (P)"},
        {"艾 (E)", "exa (E)"},
        {"质因数分解", "Prime Factorization"},
        {"代数形式(a+bi)", "Rectangular (a+bi)"},
        {"极坐标形式(r∠θ)", "Polar (r∠θ)"},
        {"工程记数法", "Engineering Notation"},
        {"六十进制", "Sexagesimal"},
        {"单变量结果", "1-Variable Results"},
        {"双变量结果", "2-Variable Results"},
        {"回归计算结果", "Regression Results"},
        {"统计编辑", "Statistics Editor"},
        {"统计排序", "Statistics Sort"},
        {"编辑数据", "Edit Data"},
        {"选择统计操作", "Select Statistics Action"},
        {"解", "Solution"},
        {"最大值", "Maximum"},
        {"最小值", "Minimum"},
        {"所有实数", "All Real Numbers"},
        {"无数解", "Infinite Solutions"},
        {"无实数解", "No Real Solution"},
        {"运算验证不可用", "Verification Unavailable"},
        {"输入解\n无解\n无数解", "Enter Solution\nNo Solution\nInfinite Solutions"},
        {"表达式为空", "Expression Is Empty"},
        {"公式未完成", "Incomplete Expression"},
        {"向量元素无效", "Invalid Vector Element"},
        {"行数超出范围", "Row Limit Exceeded"},
        {"单元格数值无效", "Invalid Cell Value"},
        {"频数需为非负整数", "Freq: integer >= 0"},
        {"统计列无效", "Invalid Statistics Column"},
        {"验证模式不支持 SOLVE", "SOLVE Unavailable in Verify Mode"},
        {"维数无效", "Invalid Dimension"},
        {"不等式设置无效", "Invalid Inequality Setup"},
        {"比例形式无效", "Invalid Ratio Form"},
        {"没有可求解变量", "No Solvable Variable"},
        {"无法收敛\n当前近似值 %s", "Not Converged\nCurrent Estimate %s"},
        {"数据行已满", "Statistics Data Full"},
        {"没有可删除的数据行", "No Statistics Row to Delete"},
        {"输入值无效", "Invalid Input Value"},
        {"x值无效", "Invalid x Value"},
        {"步长不可用", "Step Size Unavailable"},
        {"数表行已满", "Table Rows Full"},
        {"没有可删除的数表行", "No Table Row to Delete"},
        /* Labels reachable only through the catalog tables, or composed with a
           number / page counter before reaching the renderer. */
        {"极坐标形式", "Polar"},
        {"多项式方程", "Polynomial"},
        {"不等式系数", "Inequality Coeff."},
        {"比例输入", "Ratio Input"},
        {"定义矩阵", "Define Matrix"},
        {"编辑矩阵", "Edit Matrix"},
        {"定义向量", "Define Vector"},
        {"编辑向量", "Edit Vector"},
        {"统计类型", "Statistics Type"},
        {"1 选择类型", "1 Select Type"},
        {"2 单变量结果", "2 1-Variable Results"},
        {"2 双变量结果", "2 2-Variable Results"},
        {"3 回归结果", "3 Regression Results"},
        {"3 数据", "3 Data"},
        {"4 数据", "4 Data"},
        {"向量变量", "Vector Variables"},
        {"方程/函数", "Equation/Func"},
        {"输入解", "Enter Solution"},
        {"近似值", "Est."},
        {"使用教程  选择分类", "Tutorial  Category"},
        {"基础输入", "Basic Input"},
        {"分数与公式", "Fractions & Formulas"},
        {"矩阵操作", "Matrix Operations"},
        {"方程与扩展", "Equations & Extensions"},
        {"快捷键", "Shortcuts"},
        {"分数模板", "Fraction Templates"},
        {"幂与根式", "Powers & Radicals"},
        {"括号", "Parentheses"},
        {"菜单", "Menu"},
        {"系统控制", "System Control"},
        {"基本输入", "Basic Entry"},
        {"数字输入，运算符组成算式", "Digits + operators build it"},
        {"按=计算，AC清除", "= runs, AC clears"},
        {"光标编辑", "Cursor Editing"},
        {"←/→移动光标", "←/→ move the cursor"},
        {"DEL删除光标左侧字符", "DEL deletes the char left"},
        {"Ans接续", "Ans Chaining"},
        {"结果后按运算符继续计算", "Operator continues from Ans"},
        {"按数字或函数开始新算式", "Digit or function starts new"},
        {"按分数键建立上下输入框", "Fraction key opens two slots"},
        {"↑↓切换，右键退出分数", "UP/DOWN switch, right leaves"},
        {"SHIFT键插入幂或根式", "SHIFT inserts power or root"},
        {"上下键进入对应输入框", "UP/DOWN switch the slots"},
        {"括号只显示实际输入的一侧", "Only the typed side is drawn"},
        {"右键可移出当前结构", "Right arrow leaves the block"},
        {"OPTN→1，选择MatA-D", "OPTN 1 picks MatA to D"},
        {"输入行列后逐格按=确认", "Enter size, then = per cell"},
        {"调用变量", "Recall Variables"},
        {"OPTN→2，数字键选择矩阵", "OPTN 2, digit picks matrix"},
        {"再输入运算符组成表达式", "Add operators to form a term"},
        {"结果查看", "View Result"},
        {"=查看结果，方向键移动", "= shows it, arrows move"},
        {"MatAns只读，避免误写源矩阵", "MatAns is read-only, safe"},
        {"MENU→方程，输入参数", "MENU Equation, enter values"},
        {"按=求解并查看结果", "= solves, shows the result"},
        {"扩展程序", "Extensions"},
        {"依次按ALPHA、SHIFT、=", "Press ALPHA, SHIFT, then ="},
        {"进入控制工程", "Open Control Engineering"},
        {"长按输入", "Long Press"},
        {"扩展收到按下和释放事件", "Extensions get press/release"},
        {"用事件时间戳判断长按", "Time the press for long hold"},
        {"MENU打开，数字键直接选择", "MENU opens, digits select"},
        {"SHIFT+MENU打开设置", "SHIFT+MENU opens settings"},
        {"方向键浏览，=切换选项", "Arrows browse, = switches"},
        {"SHIFT+AC关机，SHIFT+9复位", "SHIFT+AC off, SHIFT+9 reset"},
        {"扩展运行时仍由系统优先处理", "System keys win while running"}
    };
#define UI_TEMPLATE_SEGMENTS 6u

typedef struct {
    const char *text[UI_TEMPLATE_SEGMENTS + 1u];
    size_t length[UI_TEMPLATE_SEGMENTS + 1u];
    size_t conversions;
} ui_template_t;

/* Split a label around its printf conversions.  Only the conversions the UI
   actually formats (%u, %c, %s) are accepted; any other entry is treated as
   unusable instead of being mis-parsed. */
static bool ui_template_split(const char *format, ui_template_t *parts)
{
    const char *start = format;
    const char *cursor = format;
    parts->conversions = 0u;
    while (*cursor != '\0') {
        if (*cursor != '%') {
            ++cursor;
            continue;
        }
        if (cursor[1] != 'u' && cursor[1] != 'c' && cursor[1] != 's') return false;
        if (parts->conversions >= UI_TEMPLATE_SEGMENTS) return false;
        parts->text[parts->conversions] = start;
        parts->length[parts->conversions] = (size_t)(cursor - start);
        ++parts->conversions;
        cursor += 2;
        start = cursor;
    }
    parts->text[parts->conversions] = start;
    parts->length[parts->conversions] = (size_t)(cursor - start);
    return true;
}

/* Match `text` against a split template and return the formatted value that
   each conversion produced. */
static bool ui_template_match(const ui_template_t *key, const char *text,
                              const char **values, size_t *value_lengths)
{
    const char *cursor = text;
    size_t index;
    if (strncmp(cursor, key->text[0], key->length[0]) != 0) return false;
    cursor += key->length[0];
    for (index = 0u; index < key->conversions; ++index) {
        const char *mark = key->text[index + 1u];
        size_t mark_length = key->length[index + 1u];
        const char *found = mark_length == 0u ? cursor + strlen(cursor) :
                            strstr(cursor, mark);
        if (found == NULL) return false;
        if (index + 1u == key->conversions && found[mark_length] != '\0')
            return false;
        values[index] = cursor;
        value_lengths[index] = (size_t)(found - cursor);
        if (index + 1u == key->conversions) break;
        cursor = found + mark_length;
    }
    return true;
}

/* Whole-label translation.  Substring replacement is deliberately avoided: it
   produced mixed output such as "Continue求Solution" when a short key happened
   to occur inside a longer phrase.  Labels built with snprintf() are covered by
   matching the template's literal segments and copying the formatted value
   through unchanged. */
static const char *localized_text(const char *text)
{
    static char buffer[128];
    const ui_translation_t *best = NULL;
    const char *values[UI_TEMPLATE_SEGMENTS];
    size_t value_lengths[UI_TEMPLATE_SEGMENTS];
    ui_template_t key_parts;
    ui_template_t value_parts;
    size_t best_literal = 0u;
    size_t index;
    size_t output = 0u;
    if (!render_english || text == NULL || render_external_text) return text;
    for (index = 0u; index < sizeof(ui_translations) / sizeof(ui_translations[0]);
         ++index) {
        if (strcmp(text, ui_translations[index].zh) == 0)
            return ui_translations[index].en;
    }
    /* Composed labels: prefer the entry whose literal text explains most of the
       string, so "MatA 操作" cannot be captured by a shorter fragment. */
    for (index = 0u; index < sizeof(ui_translations) / sizeof(ui_translations[0]);
         ++index) {
        size_t literal = 0u;
        size_t part;
        if (strchr(ui_translations[index].zh, '%') == NULL) continue;
        if (!ui_template_split(ui_translations[index].zh, &key_parts) ||
            key_parts.conversions == 0u) continue;
        if (!ui_template_match(&key_parts, text, values, value_lengths))
            continue;
        for (part = 0u; part <= key_parts.conversions; ++part)
            literal += key_parts.length[part];
        if (literal < best_literal) continue;
        best_literal = literal;
        best = &ui_translations[index];
    }
    if (best == NULL) {
        record_untranslated(text);
        return text;
    }
    if (!ui_template_split(best->zh, &key_parts) ||
        !ui_template_split(best->en, &value_parts) ||
        value_parts.conversions != key_parts.conversions ||
        !ui_template_match(&key_parts, text, values, value_lengths)) {
        record_untranslated(text);
        return text;
    }
    for (index = 0u; index < value_parts.conversions; ++index) {
        size_t length = value_parts.length[index];
        if (output + length + 1u >= sizeof(buffer)) return text;
        memcpy(buffer + output, value_parts.text[index], length);
        output += length;
        length = value_lengths[index];
        if (output + length + 1u >= sizeof(buffer)) return text;
        memcpy(buffer + output, values[index], length);
        output += length;
    }
    {
        size_t length = value_parts.length[value_parts.conversions];
        if (output + length + 1u > sizeof(buffer)) return text;
        memcpy(buffer + output, value_parts.text[value_parts.conversions], length);
        output += length;
    }
    buffer[output] = '\0';
    return buffer;
}

/* Composed labels must translate their text first: the table keys on whole
   strings, so "1  函数" or "功能目录  1/8" would never match and the page would
   come out half translated.  One helper per composition shape keeps that rule
   in a single place instead of in a dozen snprintf formats. */
static void format_numbered_label(char *out, size_t size, unsigned number,
                                  const char *label)
{
    (void)snprintf(out, size, "%u %s", number, localized_text(label));
}

static void format_index_label(char *out, size_t size, unsigned index,
                               const char *label)
{
    (void)snprintf(out, size, "%u: %s", index, localized_text(label));
}

static void format_page_title(char *out, size_t size, const char *label,
                              const char *separator, unsigned page,
                              unsigned total)
{
    (void)snprintf(out, size, "%s%s%u/%u", localized_text(label), separator,
                   page, total);
}

/* Built-in application names are UI chrome and follow the language; names that
   an extension package reports are data and are returned unchanged. */
static const char *localized_app_name(calculator_ui_t *ui, uint32_t app)
{
    if (app >= CALCULATOR_UI_BUILTIN_APP_COUNT)
        return calculator_ui_app_name(ui, app);
    return localized_text(calculator_ui_app_name(ui, app));
}

static const char *ui_message_text(const calculator_ui_t *ui)
{
    if (ui == NULL) return "";
    if (ui->message_id != CALCULATOR_UI_MESSAGE_NONE) {
        return calculator_ui_message_id_text(
            (calculator_ui_message_id_t)ui->message_id, render_english);
    }
    return ui->message;
}

static void pixel(d991_lcd_t *lcd, int16_t x, int16_t y, bool black)
{
    if (x >= 0 && x < (int16_t)D991_LCD_WIDTH &&
        y >= 0 && y < (int16_t)D991_LCD_GRAPHICS_HEIGHT) {
        (void)d991_lcd_set_graphics_pixel(lcd, (uint16_t)x, (uint8_t)y, black);
    }
}

static void frame(d991_lcd_t *lcd, int16_t x, int16_t y,
                  uint16_t width, uint16_t height, bool black)
{
    d991_lcd_draw_line(lcd, x, y, (int16_t)(x + width - 1u), y, black);
    d991_lcd_draw_line(lcd, x, (int16_t)(y + height - 1u),
                      (int16_t)(x + width - 1u), (int16_t)(y + height - 1u), black);
    d991_lcd_draw_line(lcd, x, y, x, (int16_t)(y + height - 1u), black);
    d991_lcd_draw_line(lcd, (int16_t)(x + width - 1u), y,
                      (int16_t)(x + width - 1u), (int16_t)(y + height - 1u), black);
}

/* Keep this shared path out of page callers: -O3 otherwise duplicates font
 * selection and edge alignment across many specialised render functions. */
static __attribute__((noinline)) void draw_utf8_mode(d991_lcd_t *lcd, int16_t x, int16_t baseline,
                           const char *text, const calculator_ui_font_provider_t *font,
                           calculator_ui_text_font_t mode, bool black, bool opaque)
{
    int16_t top = 0, bottom = 0;
    text = localized_text(text);
    /* Built-in UI labels must not depend on an optional TF font. */
    if (calculator_ui_text_contains_non_ascii(text))
        font = calculator_ui_builtin_zh_font();
    (void)calculator_ui_text_vertical_bounds(text, font, mode, &top, &bottom);
    if (baseline + top < 0) baseline = (int16_t)-top;
    if (baseline + bottom >= (int)D991_LCD_GRAPHICS_HEIGHT)
        baseline = (int16_t)(D991_LCD_GRAPHICS_HEIGHT - 1 - bottom);
    if (opaque)
        calculator_ui_text_draw(lcd, x, baseline, text, font, mode, false, black, true);
    else
        calculator_ui_text_draw_clipped(lcd, x, baseline, text, font, mode, false, black);
}

static void draw_utf8(d991_lcd_t *lcd, int16_t x, int16_t baseline,
                      const char *text, const calculator_ui_font_provider_t *font,
                      bool black, bool opaque)
{
    draw_utf8_mode(lcd, x, baseline, text, font, formula_mixed_text ?
        CALCULATOR_UI_TEXT_FONT_MIXED : CALCULATOR_UI_TEXT_FONT_AUTO, black, opaque);
}

static void draw_utf8_compact(d991_lcd_t *lcd, int16_t x, int16_t baseline,
                              const char *text, const calculator_ui_font_provider_t *font,
                              bool black, bool opaque)
{
    draw_utf8_mode(lcd, x, baseline, text, font,
                   CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, black, opaque);
}

/* A selection band is always the glyph ink plus one blank row above and one
   below; the label baseline then sits exactly one row below the band top.
   Pages used to pick their own band heights (11/12/13/14), which is why some
   screens showed the text glued to the band edge while others had a one row
   gap at the bottom only. */
#define LIST_BAND_PAD 1u

static uint8_t list_row_band_height(const char *text,
                                    const calculator_ui_font_provider_t *font,
                                    calculator_ui_text_font_t text_font)
{
    if(calculator_ui_text_contains_non_ascii(localized_text(text)))font=calculator_ui_builtin_zh_font();
    uint8_t ink = calculator_ui_text_ink_height(localized_text(text), font,
                                                text_font);
    if (ink == 0u) ink = 8u;
    return (uint8_t)(ink + 2u * LIST_BAND_PAD);
}

/* Baseline that centres the measured glyph ink inside a list band. */
static int16_t list_row_baseline(int16_t top, uint16_t height, const char *text,
                                 const calculator_ui_font_provider_t *font,
                                 calculator_ui_text_font_t text_font)
{
    const char *shown = localized_text(text);
    if(calculator_ui_text_contains_non_ascii(shown))font=calculator_ui_builtin_zh_font();
    return calculator_ui_view_text_baseline(calculator_ui_rect(0,top,192,height),shown,font,text_font);
}

/* One selectable list row: the highlight band plus its label, with the
   baseline derived from the measured glyph height instead of a per-page
   constant.  Pages used to pass baselines tuned for 8px Latin text, which put
   the top rows of a 12px Han glyph outside the band: unselected rows painted
   them onto the row above and selected rows painted them white on white, so
   the strokes looked cut. */
static void draw_list_row(d991_lcd_t *lcd, int16_t left, int16_t top,
                          uint16_t width, int16_t text_x,
                          const char *text,
                          const calculator_ui_font_provider_t *font,
                          calculator_ui_text_font_t text_font, bool selected)
{
    if(calculator_ui_text_contains_non_ascii(localized_text(text)))font=calculator_ui_builtin_zh_font();
    uint8_t height = list_row_band_height(text, font, text_font);
    int16_t baseline = list_row_baseline(top, height, text, font, text_font);
    d991_lcd_fill_rect(lcd, left, top, width, height, selected);
    calculator_ui_text_draw_region(lcd,text_x,baseline,localized_text(text),font,text_font,
        false,!selected,left,top,width,height);
}

/* Vertical rhythm of a page line.  Two rules decided every list layout:
   plain text lines keep at least one blank scan row between their ink, and an
   inverted selection band keeps two, so the band edge never looks glued to the
   line above or below.  Pages used to pick their own pitch (12/13/15/16), and
   a 12 px pitch on 12 px Han ink produced zero or negative spacing. */
#define LIST_TEXT_GAP 1u
#define LIST_BAND_GAP 2u

/* Distance between the tops of two consecutive banded rows. */
static uint16_t list_row_pitch(const char *text,
                               const calculator_ui_font_provider_t *font,
                               calculator_ui_text_font_t text_font)
{
    return (uint16_t)(list_row_band_height(text, font, text_font) +
                      LIST_BAND_GAP);
}

/* Top row of band `index` for a list whose first band starts at `top`. */
static int16_t list_row_top(int16_t top, uint8_t index, const char *text,
                            const calculator_ui_font_provider_t *font,
                            calculator_ui_text_font_t text_font)
{
    return (int16_t)(top + (int16_t)index *
                           (int16_t)list_row_pitch(text, font, text_font));
}

void calculator_ui_draw_text(d991_lcd_t *lcd, int16_t x, int16_t y,
                             const char *text,
                             const calculator_ui_font_provider_t *font,
                             bool black, bool opaque)
{
    if (lcd == NULL || text == NULL) return;
    calculator_ui_text_draw(lcd, x, y, text, font,
                            CALCULATOR_UI_TEXT_FONT_AUTO, false,
                            black, opaque);
}

void calculator_ui_draw_extension_text(
    d991_lcd_t *lcd, int16_t x, int16_t y, const char *text,
    const calculator_ui_font_provider_t *font, bool black, bool opaque)
{
    calculator_ui_draw_extension_text_mode(
        lcd, x, y, text, font, CALCULATOR_UI_TEXT_FONT_AUTO, black, opaque);
}

void calculator_ui_draw_extension_text_mode(
    d991_lcd_t *lcd, int16_t x, int16_t y, const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool black, bool opaque)
{
    if (lcd == NULL || text == NULL) return;
    calculator_ui_text_draw(lcd, x, y, text, font, text_font, true,
                            black, opaque);
}

static uint16_t font_text_width(const char *text,
                                const calculator_ui_font_provider_t *font)
{
    calculator_ui_text_metrics_t metrics;
    calculator_ui_text_font_t mode = formula_mixed_text ?
        CALCULATOR_UI_TEXT_FONT_MIXED : CALCULATOR_UI_TEXT_FONT_AUTO;
    text = localized_text(text);
    if(calculator_ui_text_contains_non_ascii(text))font=calculator_ui_builtin_zh_font();
    return calculator_ui_text_measure(text, font, mode, false, &metrics) ?
           metrics.width : 0u;
}

static uint16_t compact_text_width(const char *text,
                                  const calculator_ui_font_provider_t *font)
{
    calculator_ui_text_metrics_t metrics;
    text = localized_text(text);
    if (calculator_ui_text_contains_non_ascii(text))
        font = calculator_ui_builtin_zh_font();
    return calculator_ui_text_measure(text, font,
        CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, false, &metrics) ?
        metrics.width : 0u;
}

/* Fixed-width cell text ----------------------------------------------------
   The 192-pixel screen forces several values onto one row (matrix grid,
   statistics table, equation coefficients).  The text engine only clips at
   the LCD edge, so a value wider than its own column runs into the
   neighbouring cell.  `draw_cell_text()` keeps a value inside its column and
   marks every shortened side with three baseline dots, so a cut value can
   never be mistaken for a complete one.  Three ways to shorten it:
     PREFIX  head only      "-1.2345..."  the usual reading of a value
     TAIL    sign + tail    "-...8901"    the digits currently being typed
     MIDDLE  head, dots, exponent  "-9.87...e+12"
   MIDDLE is used only for a value with an exponent that would otherwise lose
   its magnitude; narrow or exponent-free cells fall back to PREFIX. */

static const calculator_ui_font_provider_t *cell_text_font(
    const char *text, const calculator_ui_font_provider_t *font)
{
    return calculator_ui_text_contains_non_ascii(text) ?
        calculator_ui_builtin_zh_font() : font;
}

static uint16_t cell_advance(const char *text, size_t bytes,
                             const calculator_ui_font_provider_t *font,
                             calculator_ui_text_font_t mode)
{
    if (bytes > 0xffffu) bytes = 0xffffu;
    return calculator_ui_text_prefix_advance(text, (uint16_t)bytes,
                                             cell_text_font(text, font),
                                             mode, false);
}

static size_t cell_prefix_bytes(const char *text, size_t bytes,
                                uint16_t width,
                                const calculator_ui_font_provider_t *font,
                                calculator_ui_text_font_t mode)
{
    size_t index;
    size_t fit = 0u;
    for (index = 1u; index <= bytes; ++index) {
        /* Only cut on a UTF-8 boundary; a lead byte never follows a
           continuation byte, so skipping those indexes is enough. */
        if (index < bytes &&
            ((unsigned char)text[index] & 0xc0u) == 0x80u) continue;
        if (cell_advance(text, index, font, mode) > width) break;
        fit = index;
    }
    return fit;
}

static size_t cell_suffix_start(const char *text, size_t bytes,
                                uint16_t width,
                                const calculator_ui_font_provider_t *font,
                                calculator_ui_text_font_t mode)
{
    size_t start = bytes;
    while (start > 0u) {
        size_t candidate = start - 1u;
        while (candidate > 0u &&
               ((unsigned char)text[candidate] & 0xc0u) == 0x80u) --candidate;
        if (cell_advance(text + candidate, bytes - candidate,
                         font, mode) > width) break;
        start = candidate;
    }
    return start;
}

/* How a value that is wider than its column is shortened.
   PREFIX keeps the leading glyphs (labels, words), TAIL keeps the trailing
   digits (the part being typed), MIDDLE keeps both ends and drops the middle:
   for a numeric cell that is the only way to keep the sign, the leading
   mantissa digits and the whole exponent visible at once. */
typedef enum {
    CELL_OVERFLOW_PREFIX = 0,
    CELL_OVERFLOW_TAIL,
    CELL_OVERFLOW_MIDDLE
} cell_overflow_t;

static void draw_cell_run(d991_lcd_t *lcd,int16_t x,int16_t baseline,const char *text,
    const calculator_ui_font_provider_t *font,calculator_ui_text_font_t mode,
    bool spacing,bool black,bool opaque)
{
    if(opaque) {
        calculator_ui_text_metrics_t m;
        int16_t top=0,bottom=0;
        if(calculator_ui_text_measure(text,font,mode,spacing,&m)&&
           calculator_ui_text_vertical_bounds(text,font,mode,&top,&bottom))
            d991_lcd_fill_rect(lcd,x,(int16_t)(baseline+top),m.width,(uint16_t)(bottom-top+1),!black);
    }
    calculator_ui_text_draw_clipped(lcd,x,baseline,text,font,mode,spacing,black);
}

static void draw_cell_text(d991_lcd_t *lcd, int16_t x, int16_t baseline,
                           const char *text, uint16_t width,
                           const calculator_ui_font_provider_t *font,
                           calculator_ui_text_font_t mode,
                           bool foreground_black, bool opaque,
                           cell_overflow_t overflow)
{
    /* A truncated value must not look like a complete one: three hand-drawn
       baseline dots (5 px) mark the elided side, the same weight as the
       hand-drawn middle-line arithmetic symbols. */
    enum { CELL_ELLIPSIS_WIDTH = 5, CELL_ELLIPSIS_GAP = 1 };
    const calculator_ui_font_provider_t *selected;
    char buffer[128];
    size_t bytes;
    size_t piece;
    uint16_t advance;
    uint16_t budget;
    if (lcd == NULL || text == NULL || width == 0u) return;
    text = localized_text(text);
    selected = cell_text_font(text, font);
    bytes = strlen(text);
    advance = cell_advance(text, bytes, font, mode);
    if (advance <= width) {
        draw_cell_run(lcd, x, baseline, text, selected, mode, false,
                                foreground_black, opaque);
        return;
    }
    if (width <= CELL_ELLIPSIS_WIDTH + CELL_ELLIPSIS_GAP + 1u) {
        /* Too narrow for text plus a marker: draw the fitted slice only. */
        budget = width;
    } else {
        /* Head marker tail: 1 px gap, 5 px dots, 1 px gap. */
        budget = (uint16_t)(width - CELL_ELLIPSIS_WIDTH - 2 * CELL_ELLIPSIS_GAP);
    }
    /* A cell only needs the middle form when it holds a value with an
       exponent: then the head alone would lose the magnitude ("-9.87654e+…"
       says nothing about 10^12).  Everything else reads best from the head
       ("-1.2345…" is the conventional way to shorten a value), so narrow or
       exponent-free cells fall back to the prefix form. */
    if (overflow == CELL_OVERFLOW_MIDDLE) {
        bool has_exponent = false;
        size_t scan;
        for (scan = 1u; scan + 1u < strlen(text); ++scan) {
            char current = text[scan];
            char next = text[scan + 1u];
            if ((current == 'e' || current == 'E') &&
                ((next >= '0' && next <= '9') || next == '+' || next == '-')) {
                has_exponent = true;
                break;
            }
        }
        if (!has_exponent || width < 56u) overflow = CELL_OVERFLOW_PREFIX;
    }
    if (overflow == CELL_OVERFLOW_MIDDLE) {
        /* Numeric cells: keep the head, the exponent and a gap marker.  The
           exponent decides the magnitude, the head carries the sign and the
           leading digits, so the exponent is reserved first and the head only
           gets what is left.  A value without an exponent (or a column too
           narrow for both ends) falls back to a proportional split. */
        size_t marker = 0u;
        size_t index;
        uint16_t half;
        size_t prefix;
        size_t start_index;
        uint16_t prefix_width;
        uint16_t tail_width;
        int16_t dots_x;
        int16_t tail_x;
        for (index = 1u; index + 1u < bytes; ++index) {
            char current = text[index];
            char next = text[index + 1u];
            if ((current == 'e' || current == 'E') &&
                ((next >= '0' && next <= '9') || next == '+' || next == '-')) {
                marker = index;
                break;
            }
        }
        half = (uint16_t)((budget * 2u) / 5u);
        prefix = cell_prefix_bytes(text, bytes, half, font, mode);
        start_index = 0u;
        if (marker > 0u) {
            uint16_t marker_width = cell_advance(text + marker, bytes - marker,
                                                 font, mode);
            if (marker_width + 18u <= budget) {
                /* Three head glyphs stay visible next to the exponent. */
                size_t limit = (size_t)(budget - marker_width);
                prefix = cell_prefix_bytes(text, marker, (uint16_t)limit,
                                           font, mode);
                start_index = marker;
            }
        }
        if (start_index == 0u)
            start_index = cell_suffix_start(text, bytes,
                (uint16_t)(budget - cell_advance(text, prefix, font, mode)),
                font, mode);
        prefix_width = cell_advance(text, prefix, font, mode);
        if (prefix == 0u || start_index <= prefix) {
            /* Nothing left to elide between the two ends: keep the tail. */
            start_index = cell_suffix_start(text, bytes, budget, font, mode);
            if (start_index == 0u || bytes - start_index >= sizeof(buffer)) return;
            memcpy(buffer, text + start_index, bytes - start_index);
            buffer[bytes - start_index] = '\0';
            tail_width = cell_advance(buffer, bytes - start_index, font, mode);
            if (tail_width < width) x = (int16_t)(x + (width - tail_width));
            draw_cell_run(lcd, x, baseline, buffer, selected, mode,
                                    false, foreground_black, opaque);
            return;
        }
        memcpy(buffer, text, prefix);
        buffer[prefix] = '\0';
        draw_cell_run(lcd, x, baseline, buffer, selected, mode, false,
                                foreground_black, opaque);
        dots_x = (int16_t)(x + prefix_width + CELL_ELLIPSIS_GAP);
        if (dots_x >= 0 && dots_x + 4 < (int16_t)D991_LCD_WIDTH) {
            pixel(lcd, dots_x, (int16_t)(baseline - 1), foreground_black);
            pixel(lcd, (int16_t)(dots_x + 2), (int16_t)(baseline - 1),
                  foreground_black);
            pixel(lcd, (int16_t)(dots_x + 4), (int16_t)(baseline - 1),
                  foreground_black);
        }
        tail_x = (int16_t)(dots_x + CELL_ELLIPSIS_WIDTH + CELL_ELLIPSIS_GAP);
        memcpy(buffer, text + start_index, bytes - start_index);
        buffer[bytes - start_index] = '\0';
        draw_cell_run(lcd, tail_x, baseline, buffer, selected, mode,
                                false, foreground_black, opaque);
        return;
    }
    if (overflow == CELL_OVERFLOW_TAIL) {
        /* Trailing digits are what the user is typing, but a leading sign must
           survive: "-1.2345678901" in a 30 px cell may show "…901", never
           "…901" without the minus, or the value looks positive. */
        size_t start = 0u;
        size_t piece;
        uint16_t head_width = 0u;
        uint16_t piece_advance;
        uint16_t tail_budget;
        if (bytes > 1u && (text[0] == '-' || text[0] == '+'))
            head_width = cell_advance(text, 1u, font, mode);
        if (head_width > 0u && head_width + 10u >= width) head_width = 0u;
        tail_budget = (uint16_t)(width - head_width -
                                 (head_width > 0u ? 7u : 6u));
        start = cell_suffix_start(text, bytes, tail_budget, font, mode);
        if (start == 0u) {
            /* The whole value fits once the marker is not needed. */
            start = cell_suffix_start(text, bytes, width, font, mode);
        }
        piece = bytes - start;
        if (piece == 0u || piece >= sizeof(buffer)) return;
        memcpy(buffer, text + start, piece);
        buffer[piece] = '\0';
        piece_advance = cell_advance(buffer, piece, font, mode);
        if (head_width > 0u) {
            char sign[2];
            int16_t dots_x = (int16_t)(x + head_width + CELL_ELLIPSIS_GAP);
            sign[0] = text[0];
            sign[1] = '\0';
            draw_cell_run(lcd, x, baseline, sign, selected, mode, false,
                                    foreground_black, opaque);
            if (dots_x >= 0 && dots_x + 4 < (int16_t)D991_LCD_WIDTH) {
                pixel(lcd, dots_x, (int16_t)(baseline - 1), foreground_black);
                pixel(lcd, (int16_t)(dots_x + 2), (int16_t)(baseline - 1),
                      foreground_black);
                pixel(lcd, (int16_t)(dots_x + 4), (int16_t)(baseline - 1),
                      foreground_black);
            }
            x = (int16_t)(dots_x + CELL_ELLIPSIS_WIDTH + CELL_ELLIPSIS_GAP);
        } else {
            int16_t dots_x;
            if (piece_advance < width)
                x = (int16_t)(x + (width - piece_advance));
            if (start > 0u) {
                dots_x = (int16_t)(x - CELL_ELLIPSIS_WIDTH - CELL_ELLIPSIS_GAP);
                if (dots_x >= 0) {
                    pixel(lcd, dots_x, (int16_t)(baseline - 1), foreground_black);
                    pixel(lcd, (int16_t)(dots_x + 2), (int16_t)(baseline - 1),
                          foreground_black);
                    pixel(lcd, (int16_t)(dots_x + 4), (int16_t)(baseline - 1),
                          foreground_black);
                }
            }
        }
    } else {
        uint16_t used;
        piece = cell_prefix_bytes(text, bytes, budget, font, mode);
        if (piece == 0u || piece >= sizeof(buffer)) return;
        memcpy(buffer, text, piece);
        buffer[piece] = '\0';
        used = cell_advance(buffer, piece, font, mode);
        if (budget != width) {
            int16_t dots_x = (int16_t)(x + used + CELL_ELLIPSIS_GAP);
            int16_t limit = (int16_t)(x + width - CELL_ELLIPSIS_WIDTH);
            if (dots_x > limit) dots_x = limit;
            pixel(lcd, dots_x, (int16_t)(baseline - 1), foreground_black);
            pixel(lcd, (int16_t)(dots_x + 2), (int16_t)(baseline - 1),
                  foreground_black);
            pixel(lcd, (int16_t)(dots_x + 4), (int16_t)(baseline - 1),
                  foreground_black);
        }
    }
    draw_cell_run(lcd, x, baseline, buffer, selected, mode, false,
                            foreground_black, opaque);
}

/* A live cell caret is a pixel primitive, never an underscore in source text.
   Reserve it even while invisible so blinking cannot move or shorten content. */
static void draw_numeric_cell_in_font(d991_lcd_t *lcd,calculator_ui_rect_t area,const char *text,
    const calculator_ui_font_provider_t *font,bool black,bool editable,bool visible,bool right,
    const char *caret_source, calculator_ui_text_font_t mode)
{
    calculator_ui_text_metrics_t m={0};
    d991_ui_cell_input_t input={0};
    d991_ui_cell_geometry_t g={0};
    input.width=area.width;input.height=area.height;input.editable=editable;input.align_right=right;
    (void)calculator_ui_text_measure(text,font,mode,false,&m);
    input.text_advance=m.advance;
    (void)calculator_ui_text_vertical_bounds(*text?text:"8",font,mode,&input.ink_top,&input.ink_bottom);
    /* Fixed labels may share the display line, but never select the caret's glyph. */
    if(!caret_source)caret_source=text;
    (void)calculator_ui_text_caret_bounds(caret_source,(uint16_t)strlen(caret_source),font,mode,&input.caret_top,&input.caret_bottom);
    d991_ui_cell_geometry(&input,&g);
    if(g.text_width)draw_cell_text(lcd,(int16_t)(area.x+g.text_x),(int16_t)(area.y+g.baseline),
        text,g.text_width,font,mode,black,false,editable?CELL_OVERFLOW_TAIL:CELL_OVERFLOW_MIDDLE);
    if (g.draw_caret) {
        frame_has_blinking_caret = true;
        if (visible)
            d991_lcd_fill_rect(lcd, (int16_t)(area.x+g.caret_x),
                              (int16_t)(area.y+g.caret_y), 2, g.caret_height, black);
    }
}

static void draw_numeric_cell(d991_lcd_t *lcd,calculator_ui_rect_t area,const char *text,
    const calculator_ui_font_provider_t *font,bool black,bool editable,bool visible,bool right,
    const char *caret_source)
{
    draw_numeric_cell_in_font(lcd, area, text, font, black, editable, visible, right,
                              caret_source, CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII);
}

/* Table rules, header text, selection and values consume one shared grid. */
static calculator_ui_rect_t numeric_grid_cell_with_pitch(uint16_t top,uint16_t pitch,
    uint16_t columns,uint16_t row,uint16_t column)
{
    d991_ui_table_input_t input={192,63,top,pitch,24,columns,row,column};
    d991_ui_table_cell_t cell={0};
    d991_ui_table_cell(&input,&cell);
    return calculator_ui_rect((int16_t)cell.x,(int16_t)cell.y,cell.width,cell.height);
}

static calculator_ui_rect_t numeric_grid_cell(uint16_t top,uint16_t columns,
    uint16_t row,uint16_t column)
{
    return numeric_grid_cell_with_pitch(top, 12u, columns, row, column);
}

static void numeric_grid_header(d991_lcd_t *lcd,calculator_ui_rect_t cell,
    const char *label,const calculator_ui_font_provider_t *font)
{
    calculator_ui_text_run_t run={label,font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,0};
    (void)calculator_ui_view_runs(lcd,cell,&run,1,1,true);
}

static void set_status_icons(d991_lcd_t *lcd, const calculator_ui_t *ui)
{
    unsigned icon;
    bool history_supported = ui->screen == CALCULATOR_UI_SCREEN_CALCULATE &&
        (ui->app == CALCULATOR_UI_APP_CALCULATE ||
         ui->app == CALCULATOR_UI_APP_COMPLEX ||
         ui->app == CALCULATOR_UI_APP_BASE_N);
    bool history_has_older = false;
    bool history_has_newer = ui->history_position != 0u;
    if (history_supported && ui->history_count != 0u) {
        if (ui->history_position == 0u) {
            bool showing_latest = ui->result_valid &&
                strcmp(ui->history[0], ui->expression) == 0;
            history_has_older = showing_latest ? ui->history_count > 1u : true;
        } else {
            history_has_older = ui->history_position < ui->history_count;
        }
    } else {
        history_has_newer = false;
    }
    for (icon = 0u; icon < D991_LCD_ICON_COUNT; ++icon) {
        (void)d991_lcd_set_icon(lcd, (d991_lcd_icon_t)icon, false);
    }
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_SHIFT, ui->shift);
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_ALPHA, ui->alpha);
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_DEGREE,
                            ui->angle == CALCULATOR_UI_ANGLE_DEG);
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_RADIAN,
                            ui->angle == CALCULATOR_UI_ANGLE_RAD);
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_GRADIAN,
                            ui->angle == CALCULATOR_UI_ANGLE_GRA);
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_UP, history_has_older);
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_DOWN, history_has_newer);
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_SOLAR, true);
    /* The remaining indicators follow their original meaning on the panel
       (Casio "指示符" table): FIX/SCI report the display format, M reports
       that the ninth register (z, shared with D991's M) holds a value, the
       radical-shaped indicator is the MathI/MathO input mode, and i / i∠ is
       the complex result setting.  Indicators whose state does not exist in
       this firmware (ALPHA letter layer) stay dark instead of being faked. */
    {
        bool memory_has_value = false;
        if (ui->variable_value != NULL) {
            char memory_text[24];
            if (ui->variable_value(ui->variable_value_context, 8u, memory_text,
                                   sizeof(memory_text))) {
                memory_has_value = memory_text[0] != '\0' &&
                                   strcmp(memory_text, "0") != 0;
            }
        }
        (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_MEMORY, memory_has_value);
    }
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_FIX,
                            ui->number_format >= 1u && ui->number_format <= 9u);
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_SCI,
                            ui->number_format >= 10u && ui->number_format <= 20u);
    /* MathI/MathO input is the only input mode this firmware offers. */
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_ROOT, true);
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_I_PROMPT,
                            ui->app == CALCULATOR_UI_APP_COMPLEX &&
                            !calculator_ui_complex_polar(ui));
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_IMAGINARY,
                            ui->app == CALCULATOR_UI_APP_COMPLEX &&
                            calculator_ui_complex_polar(ui));
}

static void localize_decimal_point(const calculator_ui_t *ui, char *text)
{
    size_t index;
    if (ui == NULL || text == NULL || !ui->decimal_comma) return;
    for (index = 1u; text[index] != '\0'; ++index) {
        if (text[index] == '.' && text[index - 1u] >= '0' &&
            text[index - 1u] <= '9' && text[index + 1u] != '\0' &&
            text[index + 1u] >= '0' &&
            text[index + 1u] <= '9') text[index] = ',';
    }
}

static const char *complex_angle_display_text(const calculator_ui_t *ui,
                                              const char *text,
                                              char *buffer,
                                              size_t capacity)
{
    size_t input = 0u;
    size_t output = 0u;
    bool complex_context = ui->app == CALCULATOR_UI_APP_COMPLEX ||
        (ui->app == CALCULATOR_UI_APP_EQUATION && ui->equation_roots_valid);
    if (!complex_context || text == NULL || strchr(text, '<') == NULL)
        return text;
    while (text[input] != '\0') {
        if (text[input] == '<') {
            static const char angle[] = "∠";
            if (output + sizeof(angle) > capacity) return text;
            memcpy(buffer + output, angle, sizeof(angle) - 1u);
            output += sizeof(angle) - 1u;
            ++input;
        } else {
            if (output + 1u >= capacity) return text;
            buffer[output++] = text[input++];
        }
    }
    buffer[output] = '\0';
    return buffer;
}

static const char *result_display_text(const calculator_ui_t *ui, char *buffer, size_t capacity)
{
    size_t start=ui->result[0] == '-' ? 1u : 0u;
    size_t end=start;
    size_t source,used=0u;
    bool linear=ui->output == CALCULATOR_UI_OUTPUT_LINEAR || ui->output == CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL;
    if ((ui->app == CALCULATOR_UI_APP_COMPLEX ||
         (ui->app == CALCULATOR_UI_APP_EQUATION && ui->equation_roots_valid)) &&
        strchr(ui->result, '<') != NULL) {
        const char *angle_text = complex_angle_display_text(ui, ui->result,
                                                            buffer, capacity);
        if (angle_text == buffer) localize_decimal_point(ui, buffer);
        return angle_text;
    }
    if (linear) {
        for (source=0u;ui->result[source] != '\0' && used+1u<capacity;++source) {
            if (ui->result[source] != CALCULATOR_FORMULA_GROUP_OPEN && ui->result[source] != CALCULATOR_FORMULA_GROUP_CLOSE) buffer[used++]=ui->result[source];
        }
        buffer[used]='\0';
        localize_decimal_point(ui, buffer);
        return buffer;
    }
    if (!ui->digit_separator && !ui->decimal_comma) return ui->result;
    if (!ui->digit_separator || strspn(ui->result,"-+0123456789.eE") != strlen(ui->result)) {
        (void)snprintf(buffer, capacity, "%s", ui->result);
        localize_decimal_point(ui, buffer);
        return buffer;
    }
    while (ui->result[end] >= '0' && ui->result[end] <= '9') ++end;
    if (end-start <= 3u) {
        (void)snprintf(buffer, capacity, "%s", ui->result);
        localize_decimal_point(ui, buffer);
        return buffer;
    }
    for (source=0u;ui->result[source] != '\0';++source) {
        if (source>start && source<end && (end-source)%3u == 0u) {
            if (used+1u >= capacity) return ui->result;
            buffer[used++]=' ';
        }
        if (used+1u >= capacity) return ui->result;
        buffer[used++]=ui->result[source];
    }
    buffer[used]='\0';
    localize_decimal_point(ui, buffer);
    return buffer;
}

static void render_statistics_cnx_options(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                          const calculator_ui_font_provider_t *font)
{
    static const char *const single[] = {"1 选择类型", "2 单变量结果", "3 数据"};
    static const char *const paired[] = {"1 选择类型", "2 双变量结果", "3 回归结果", "4 数据"};
    static const char *const edit_single[] = {"1 选择类型", "2 编辑", "3 单变量结果"};
    static const char *const edit_paired[] = {"1 选择类型", "2 编辑", "3 双变量结果", "4 回归结果"};
    bool editor = ui->screen == CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
    const char *const *items = ui->statistics_paired ? (editor ? edit_paired : paired) :
                                                       (editor ? edit_single : single);
    render_tool_rows(lcd, font, "统计工具", "", items,
                     ui->statistics_paired ? 4u : 3u);
}

static void render_array_options(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                 const calculator_ui_font_provider_t *font)
{
    static const char *const labels[2][2][6] = {
        {{"定义矩阵", "编辑矩阵", "MatA", "MatB", "MatC", "MatD"},
         {"MatAns", "行列式", "转置", "单位矩阵"}},
        {{"定义向量", "编辑向量", "VctA", "VctB", "VctC", "VctD"},
         {"VctAns", "点积", "夹角", "单位向量", "叉积"}}
    };
    bool vector = ui->app == CALCULATOR_UI_APP_VECTOR;
    bool second = ui->matrix_options_page != 0u;
    const char *const *items = labels[vector][second];
    uint8_t count = second ? (vector ? 5u : 4u) : 6u;
    draw_utf8_compact(lcd, 162, 11, second ? "2/2 ↑" : "1/2 ↓", font, true, false);
    for (uint8_t i = 0u; i < count; ++i) {
        char label[24];
        int16_t x = i < 2u ? 4 : (int16_t)(4u + (i % 2u) * 92u);
        int16_t y = i < 2u ? (int16_t)(12u + i * 15u) : (int16_t)(42u + (i - 2u) / 2u * 15u);
        format_numbered_label(label, sizeof(label), i + 1u, items[i]);
        draw_utf8_compact(lcd, x, y, label, font, true, false);
    }
}

static void render_calculate(d991_lcd_t *lcd, const calculator_ui_t *ui,
                             const calculator_ui_font_provider_t *font)
{
    if (ui->matrix_options && ui->matrix_options_stage == CALCULATOR_UI_ARRAY_OPTIONS_CNX) {
        render_array_options(lcd, ui, font);
        return;
    }
    if (ui->app == CALCULATOR_UI_APP_STATISTICS && ui->statistics_options &&
        ui->statistics_options_page == CALCULATOR_UI_STATISTICS_OPTIONS_CNX) {
        render_statistics_cnx_options(lcd, ui, font);
        return;
    }
    const char *message;
    if (ui->app == CALCULATOR_UI_APP_STATISTICS &&
        ui->statistics_calculation && ui->statistics_action_menu) {
        if (ui->statistics_paired) {
            static const char *const items[] = {
                "1 双变量结果", "2 回归计算结果", "3 统计编辑器"
            };
            render_tool_rows(lcd,font,"统计计算菜单","",items,3);
        } else {
            static const char *const items[] = {"1 单变量结果", "2 统计编辑器"};
            render_tool_rows(lcd,font,"统计计算菜单","",items,2);
        }
        return;
    }
    /* The expression/result canvas owns the whole screen. Application names
       belong to menus/forms, not on top of an editable expression. */
    /* The base-n options panel is modal: the input line underneath would
       otherwise leave the top rows of its glyphs peeking between the base
       label and the panel border. */
    if (ui->app != CALCULATOR_UI_APP_BASE_N || !ui->base_options) {
        if (!render_formula_expression(lcd, ui, font)) {
            draw_utf8(lcd, 3, 21, "公式过长", font, true, false);
        }
    }

    if (ui->error) {
        message = ui->message[0] == '\0' ? "错误" : ui_message_text(ui);
        if (ui->output == CALCULATOR_UI_OUTPUT_LINEAR ||
            ui->output == CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL) {
            calculator_ui_text_font_t text_font = line_mode_font(ui);
            const char *label = localized_text(message);
            calculator_ui_text_draw(lcd, 3,
                line_mode_baseline(ui, line_mode_input_rows(ui), label, font),
                label, font, text_font, false, true, false);
        } else {
            draw_utf8(lcd, 3, 53, message, font, true, false);
        }
    } else if (ui->result_valid) {
        char buffer[CALCULATOR_UI_RESULT_CAPACITY];
        const char *result=result_display_text(ui,buffer,sizeof(buffer));
        if (ui->app == CALCULATOR_UI_APP_BASE_N && ui->base == 2u &&
            strlen(ui->result) == 32u) {
            for (uint8_t row = 0u; row < 2u; ++row) {
                const char *bits = ui->result + 16u * row;
                char grouped[20];
                (void)snprintf(grouped, sizeof(grouped), "%.4s %.4s %.4s %.4s",
                    bits, bits + 4u, bits + 8u, bits + 12u);
                if (ui->large_formula_font && !ui->small_multiline_font) {
                    draw_large_numeric_value(lcd,
                        calculator_ui_rect(2, (int16_t)(34 + row * 15), 188, 14),
                        grouped, font);
                } else {
                    draw_utf8_compact(lcd, (int16_t)(189u - compact_text_width(grouped, font)),
                        (int16_t)(46u + row * 13u), grouped, font, true, false);
                }
            }
        } else if (ui->output == CALCULATOR_UI_OUTPUT_LINEAR ||
            ui->output == CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL) {
            calculator_ui_text_font_t text_font = line_mode_font(ui);
            const char *position = result;
            uint8_t row = line_mode_input_rows(ui);
            uint8_t rows = line_mode_result_rows(ui);
            uint8_t shown = 0u;
            while (*position != '\0' && shown < rows &&
                   row < line_mode_total_rows(ui)) {
                const char *end = strchr(position, '\n');
                size_t length = end == NULL ? strlen(position) :
                                (size_t)(end - position);
                char result_line[CALCULATOR_UI_RESULT_CAPACITY];
                calculator_ui_text_metrics_t metrics;
                if (length >= sizeof(result_line)) length = sizeof(result_line) - 1u;
                memcpy(result_line, position, length);
                result_line[length] = '\0';
                if (calculator_ui_text_measure(result_line, font, text_font,
                                               false, &metrics)) {
                    int16_t x = metrics.advance < 188u ?
                        (int16_t)(190u - metrics.advance) : 1;
                    /* A value wider than the result area keeps its least
                       significant digits instead of being cut by the LCD
                       edge in the middle of a glyph. */
                    draw_cell_text(lcd, x,
                        line_mode_baseline(ui, row, result_line, font),
                        result_line, (uint16_t)(190 - x), font, text_font,
                        true, false, CELL_OVERFLOW_TAIL);
                }
                ++shown;
                ++row;
                if (end == NULL) break;
                position = end + 1;
            }
        } else if (!render_formula_result(lcd, result, ui->large_formula_font, font)) {
            draw_utf8(lcd, 3, 55, "结果无法排版", font, true, false);
        }
    }
    if (ui->app == CALCULATOR_UI_APP_CALCULATE &&
        ui->fraction_simplification_manual)
        draw_utf8(lcd, 166, 10, "S", font, true, false);
    if (ui->verify_enabled) draw_utf8(lcd,180,10,"V",font,true,false);
    if (ui->app == CALCULATOR_UI_APP_BASE_N) {
        const char *base_name = ui->base == 2u ? "BIN" : ui->base == 8u ? "OCT" :
                                ui->base == 16u ? "HEX" : "DEC";
        char base_label[6] = {'[', base_name[0], base_name[1], base_name[2], ']', '\0'};
        /* The base indicator uses the large mixed-mode ASCII set like the
           input line; the hand-drawn large brackets keep [ ] symmetric. */
        calculator_ui_text_draw(lcd, 1, 10, base_label, font,
                                CALCULATOR_UI_TEXT_FONT_MIXED, false,
                                true, false);
        if (ui->base_options) {
            static const char *const options[6] = {
                "1 and", "2 or", "3 xor", "4 xnor", "5 Not", "6 Neg"
            };
            static const char *const prefixes[6] = {
                "1 d 十进制", "2 h 十六进制", "3 b 二进制", "4 o 八进制", "", ""
            };
            const char *const *labels = ui->base_options_page == 0u ?
                options : prefixes;
            const char *title = ui->base_options_page == 0u ?
                "位运算 1/2" : "进制前缀 2/2";
            uint8_t index;
            /* The frame used to start on row 25 while the mixed-mode title's
               Han ink reaches four rows above its baseline, so the border ran
               straight through "位运算": every cell label is compact ASCII and
               the title uses the same face, which keeps the ink inside 28..39
               with the border on 26. */
            d991_lcd_fill_rect(lcd, 0, 26, 192u, 38u, false);
            frame(lcd, 0, 26, 192u, 38u, true);
            draw_utf8_compact(lcd, 7, 40, title, font, true, false);
            if (ui->base_options_page == 0u) {
                for (index = 0u; index < 6u; ++index) {
                    draw_utf8_compact(lcd, (int16_t)(7 + (index % 3u) * 63u),
                                      (int16_t)(51 + (index / 3u) * 11u),
                                      labels[index], font, true, false);
                }
            } else {
                for (index = 0u; index < 4u; ++index) {
                    draw_utf8_compact(lcd, (int16_t)(7 + (index % 2u) * 95u),
                                      (int16_t)(51 + (index / 2u) * 11u),
                                      labels[index], font, true, false);
                }
            }
        }
    }
    if (ui->app == CALCULATOR_UI_APP_MATRIX && ui->matrix_options) {
        const char *title;
        const char *line_one;
        const char *line_two;
        d991_lcd_fill_rect(lcd, 0, 25, 192u, 39u, false);
        if (ui->matrix_options_stage == 0u) {
            title = "矩阵菜单  按数字选择";
            line_one = "1定义  2变量  3Det";
            line_two = "4逆矩  5转置  6更多";
        } else if (ui->matrix_options_stage == 1u) {
            title = "矩阵变量  按数字插入";
            line_one = "1 MatA  2 MatB  3 MatC";
            line_two = "4 MatD  5 MatAns  6返回";
        } else if (ui->matrix_options_stage == 2u) {
            title = "更多运算  按数字插入";
            line_one = "1 A^2  2 A^3  3单位";
            line_two = "4 A+B  5 A-B  6绝对值";
        } else if (ui->matrix_options_stage == 7u) {
            title = "矩阵绝对值  选择矩阵";
            line_one = "1 MatA  2 MatB  3 MatC";
            line_two = "4 MatD  5 MatAns  6返回";
        } else {
            title = ui->matrix_options_stage == 4u ? "行列式  选择矩阵" :
                    ui->matrix_options_stage == 5u ? "逆矩阵  选择矩阵" : "转置  选择矩阵";
            line_one = "1 MatA  2 MatB  3 MatC";
            line_two = "4 MatD  5 MatAns  6返回";
        }
        draw_utf8(lcd, 2, 37, title, font, true, false);
        draw_utf8(lcd, 2, 50, line_one, font, true, false);
        draw_utf8(lcd, 2, 62, line_two, font, true, false);
    }
}

static void render_catalog(d991_lcd_t *lcd, const calculator_ui_t *ui,
                            const calculator_ui_font_provider_t *font)
{
    static const char *const titles[] = {
        "功能目录", "函数", "科学常数 SI", "单位换算", "结果格式", "变量",
        "f(x) / g(x)", "变量", "多语句/赋值", "运算验证", "统计变量", "向量目录",
        "工具", "基数目录", "工程符号", "函数与分析", "概率", "算术运算",
        "角度/坐标转换/六十进制", "双曲线/三角函数", "其他", "通用常数",
        "电磁常数", "原子与核常数", "物理与化学常数", "采用值", "其他",
        "长度", "面积", "体积", "质量", "速度", "压强", "能量", "功率", "温度", "复数"
    };
    bool complex_options = ui->catalog_kind == CALCULATOR_UI_CATALOG_COMPLEX;
    uint8_t page_rows = complex_options ? CALCULATOR_UI_COMPLEX_CATALOG_ROWS :
        CALCULATOR_UI_CATALOG_PAGE_ROWS;
    uint8_t first = (uint8_t)(ui->catalog_index / page_rows * page_rows);
    uint8_t count = calculator_ui_catalog_visible_count(ui);
    uint8_t row;
    char line[64];
    if (count == 0u) {
        /* Opening an empty category is already refused by the state machine;
           if a state ever reaches here anyway, say it is empty instead of
           printing a 1/0 counter over a blank body. */
        draw_utf8(lcd, 2, 10, localized_text(titles[ui->catalog_kind <
                   (sizeof(titles) / sizeof(titles[0])) ? ui->catalog_kind : 0u]),
                  font, true, false);
        d991_lcd_draw_line(lcd, 0, 18, 191, 18, true);
        draw_utf8(lcd, 2, 34, localized_text("无可用项目"), font, true, false);
        return;
    }
    if (!complex_options) {
        format_page_title(line, sizeof(line),
            titles[ui->catalog_kind < (sizeof(titles) / sizeof(titles[0])) ?
                   ui->catalog_kind : 0u], "  ",
            (unsigned)ui->catalog_index + 1u, (unsigned)count);
        draw_utf8(lcd, 2, 10, line, font, true, false);
    }
    /* Rows sit on a 14 px pitch: a 13 px highlight band plus a blank scan
       line, so two blank lines separate the ink of neighbouring Han labels.
       The header keeps its own top-clamped baseline; the first band starts
       below its last ink row. */
    for (row = 0u; row < page_rows && first + row < count; ++row) {
        bool selected = first + row == ui->catalog_index;
        int16_t y = complex_options ? (int16_t)(2u + row * 15u) :
                                      (int16_t)(16u + row * 16u);
        uint8_t item = (uint8_t)(first + row);
        uint8_t catalog_item = calculator_ui_catalog_item(ui, item);
        const char *label = calculator_ui_catalog_label_language(ui->catalog_kind,
            catalog_item, calculator_ui_is_english(ui));
        if (complex_options && render_english) {
            static const char *const english[] = {"Argument", "Conjugate", "Real part", "Imaginary part"};
            label = english[catalog_item];
        }
        if (ui->catalog_kind == 12u && catalog_item == 1u)
            label = ui->verify_enabled ? "运算验证关闭" : "运算验证开启";
        else if (ui->catalog_kind == 12u && catalog_item == 2u)
            label = ui->fraction_simplification_manual ? "化简 手动" : "化简 自动";
        if (ui->catalog_kind == 5u) {
            char value[CALCULATOR_UI_MATRIX_CELL_CAPACITY];
            const char *shown_value = ui->matrix_snapshot[item];
            if (ui->variable_value != NULL &&
                ui->variable_value(ui->variable_value_context, item, value,
                                   sizeof(value))) shown_value = value;
            (void)snprintf(line, sizeof(line), "%s=%s",
                calculator_ui_catalog_label_language(5u, item,
                    calculator_ui_is_english(ui)), shown_value);
        } else format_numbered_label(line, sizeof(line), (unsigned)row + 1u,
                                     label);
        draw_list_row(lcd, 0, y, 192u, 2, line, font,
                      CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, selected);
    }
}

static void render_tool_rows(d991_lcd_t *lcd,const calculator_ui_font_provider_t *font,
    const char *title,const char *badge,const char *const *items,unsigned count)
{
    font=calculator_ui_builtin_zh_font();
    calculator_ui_flow_t flow;
    calculator_ui_rect_t r;
    unsigned i;
    bool header=count<=3;
    calculator_ui_flow_init(&flow,calculator_ui_rect(2,0,188,63));
    if(header&&calculator_ui_flow_take(&flow,12,1,&r))
        (void)calculator_ui_view_text(lcd,r,localized_text(title),font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,true,false);
    for(i=0;i<count;++i)if(calculator_ui_flow_take(&flow,14,1,&r)) {
        calculator_ui_rect_t label=r;
        if(!header&&i==0&&badge[0])label.width=140;
        (void)calculator_ui_view_text(lcd,label,localized_text(items[i]),font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,true,false);
        if(!header&&i==0&&badge[0]) {
            r.x=148;r.width=42;
            (void)calculator_ui_view_text(lcd,r,badge,font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,true,false);
        }
    }
}

static void render_solution_value(d991_lcd_t *lcd, const calculator_ui_t *ui,
    const char *value, const calculator_ui_font_provider_t *font)
{
    char localized[80];
    const char *display = complex_angle_display_text(ui, value, localized, sizeof(localized));
    if (!render_formula_line(lcd, display, 2, 38, 25, true, ui->large_formula_font, font))
        draw_cell_text(lcd, 2, 61, display, 188u, font,
                       CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, true, false, CELL_OVERFLOW_TAIL);
}

static void render_polynomial_result(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                     const calculator_ui_font_provider_t *font)
{
    char root_number[2] = {(char)('1' + ui->equation_root_index), '\0'};
    char title[34];
    char shown[80];
    const char *entry = ui->advanced_result;
    const char *end;
    uint8_t root_index = ui->equation_root_index;
    if (root_index >= CALCULATOR_UI_EQUATION_ROOT_CAPACITY) return;
    for (uint8_t i = 0u; i < root_index; ++i) {
        entry = strchr(entry, '\n');
        if (entry == NULL) return;
        ++entry;
    }
    entry = strchr(entry, '=');
    if (entry == NULL) return;
    ++entry;
    end = strchr(entry, '\n');
    size_t length = end == NULL ? strlen(entry) : (size_t)(end - entry);
    if (length >= sizeof(shown)) return;
    memcpy(shown, entry, length);
    shown[length] = '\0';
    (void)snprintf(title, sizeof(title), "%s=0", polynomial_model(ui->equation_size));
    draw_utf8_compact(lcd, 2, 13, title, font, true, false);
    draw_utf8_compact(lcd, 2, 29, "x", font, true, false);
    calculator_ui_text_draw(lcd, 8, 31, root_number, font,
                            CALCULATOR_UI_TEXT_FONT_SCRIPT, false, true, false);
    draw_utf8_compact(lcd, 13, 29, "=", font, true, false);
    render_solution_value(lcd, ui, shown, font);
}

static const char *statistics_model(uint8_t model)
{
    static const char *const expressions[] = {
        "单变量统计", "y=ax+b", "y=ax²+bx+c", "y=a+b·ln(x)",
        "y=a·e^(bx)", "y=a·b^x", "y=a·x^b", "y=a+b/x"
    };
    return model < sizeof(expressions) / sizeof(expressions[0]) ?
        expressions[model] : "";
}

static void render_advanced_result(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                    const calculator_ui_font_provider_t *font)
{
    const char *position = ui->advanced_result;
    int16_t result_next_top = 14;
    uint8_t skipped = 0u;
    uint8_t row;
    char line[80];
    if (ui->calculus_job_running) {
        const char *title = ui->calculus_job_kind == 1u ? "积分" :
            ui->calculus_job_kind == 2u ? "微分" :
            ui->calculus_job_kind == 3u ? "求和" : "求积";
        draw_utf8(lcd, 2, 11, title, font, true, false);
        draw_utf8(lcd, 3, 31, "正在计算...", font, true, false);
        draw_utf8(lcd, 2, 62, "AC取消", font, true, false);
        return;
    }
    if (ui->error) {
        const char *title = ui->app == CALCULATOR_UI_APP_EQUATION &&
            ui->verify_enabled ? "方程运算验证" :
            ui->statistics_summary_result ? "统计结果" :
            localized_app_name((calculator_ui_t *)ui, ui->app);
        draw_utf8(lcd, 2, 11, title, font, true, false);
        d991_lcd_draw_line(lcd, 0, 15, 191, 15, true);
        draw_utf8_compact(lcd, 3, 36, ui_message_text(ui), font, true, false);
        draw_utf8_compact(lcd, 3, 62, render_english ? "AC Back" : "AC返回",
                          font, true, false);
        return;
    }
    if (ui->app == CALCULATOR_UI_APP_EQUATION && ui->equation_roots_valid &&
        ui->equation_roots_from_advanced && ui->equation_coefficients_active && !ui->verify_enabled) {
        render_polynomial_result(lcd, ui, font);
        return;
    }
    if (ui->app == CALCULATOR_UI_APP_RATIO && ui->advanced_result_valid &&
        strncmp(position, "X=", 2u) == 0) {
        draw_utf8_compact(lcd, 2, 13, "X=", font, true, false);
        render_solution_value(lcd, ui, position + 2, font);
        return;
    }
    if (ui->app == CALCULATOR_UI_APP_INEQUALITY && ui->advanced_result_valid &&
        ui->output == CALCULATOR_UI_OUTPUT_MATH && strchr(position, '\n') == NULL) {
        (void)snprintf(line, sizeof(line), "%s%s", polynomial_model(ui->equation_size),
                       inequality_relation_text(ui->advanced_operation));
        draw_utf8_compact(lcd, 2, 13, line, font, true, false);
        draw_large_numeric_value(lcd, calculator_ui_rect(2, 45, 188, 18), position, font);
        return;
    }
    if (ui->direct_solve || (ui->app == CALCULATOR_UI_APP_EQUATION &&
        ui->advanced_operation == 2u && !ui->verify_enabled)) {
        draw_utf8(lcd, 2, 11, ui->direct_solve ? "SOLVE" : "求解方程", font, true, false);
        if (ui->direct_solve) {
            char formula[CALCULATOR_UI_EXPRESSION_CAPACITY];
            if (calculator_formula_export_expression(ui->expression, formula, sizeof(formula)))
                draw_cell_text(lcd, 38, 11, formula, 150u, font,
                               CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, true, false,
                               CELL_OVERFLOW_PREFIX);
        }
        if (ui->equation_solve_running) {
            draw_utf8(lcd, 3, 31, "正在求解...", font, true, false);
            draw_utf8(lcd, 2, 62, "AC取消", font, true, false);
            return;
        }
        if (ui->equation_solve_continue_prompt) {
            const char *separator = strchr(ui->advanced_result, '\n');
            bool continue_selected = ui->format_selection == 0u;
            const char *failure = render_english ? "Not converged" : "无法收敛";
            const char *estimate = separator == NULL ? NULL : separator + 1;
            const char *choice = render_english ?
                (continue_selected ? "Continue solving" : "Return to edit") :
                (continue_selected ? "继续求解" : "返回修改");
            const char *hint = render_english ? "UP/DOWN Select  = Confirm" :
                "方向选择  =确认";

            if (estimate != NULL && *estimate != '\0') {
                const char *value = strrchr(estimate, ' ');
                value = value == NULL ? estimate : value + 1;
                (void)snprintf(line, sizeof(line), "%s  %s %s", failure,
                               localized_text("近似值"), value);
            } else {
                (void)snprintf(line, sizeof(line), "%s", failure);
            }
            draw_utf8_compact(lcd, 3, 31, line, font, true, false);
            {
                /* Same band rule as every list row: ink + one blank row on
                   each side.  The hand-written 12 px band left the glyphs
                   touching its bottom edge, and the 63 baseline hint used to
                   fall outside the panel entirely. */
                uint8_t band = list_row_band_height(choice, font,
                                                    CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII);
                /* Band 36..49 keeps row 50 blank before the 51..62 hint. */
                int16_t top = 36;
                int16_t baseline = list_row_baseline(top, band, choice, font,
                    CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII);
                d991_lcd_fill_rect(lcd, 2, top, 188u, band, true);
                draw_utf8_compact(lcd, 5, baseline, choice, font, false, false);
            }
            draw_utf8_compact(lcd, 2, 62, hint, font, true, false);
            return;
        }
        for (row = 0u; row < 3u && *position != '\0'; ++row) {
            const char *end = strchr(position, '\n');
            size_t length = end == NULL ? strlen(position) :
                            (size_t)(end - position);
            if (length >= sizeof(line)) length = sizeof(line) - 1u;
            memcpy(line, position, length);
            line[length] = '\0';
            char angle_line[80];
            const char *display_line = complex_angle_display_text(ui, line,
                angle_line, sizeof(angle_line));
            draw_utf8(lcd, 3, (int16_t)(29u + row * 12u), display_line, font,
                      true, false);
            if (end == NULL) break;
            position = end + 1;
        }
        draw_utf8(lcd, 2, 62, ui->direct_solve ? "AC返回" :
                  "AC初值  SHIFT+=选变量", font, true, false);
        return;
    }
    if (ui->app == CALCULATOR_UI_APP_EQUATION && ui->verify_enabled &&
        ui->table_tools_page == CALCULATOR_UI_EQ_VERIFY_FEEDBACK) {
        draw_utf8(lcd, 2, 11, "运算验证", font, true, false);
        draw_utf8(lcd, 3, 32,
                  ui->result_valid ? ui->result : "", font, true, false);
        draw_utf8(lcd, 3, 57, "=确认  AC返回", font, true, false);
        return;
    }
    if (ui->app == CALCULATOR_UI_APP_EQUATION && ui->verify_enabled &&
        ui->table_tools_page == CALCULATOR_UI_EQ_VERIFY_ANSWER) {
        const char *separator = strchr(ui->advanced_result, '\n');
        draw_utf8(lcd, 2, 11, "正确答案", font, true, false);
        if (separator != NULL) {
            char first[80];
            size_t length = (size_t)(separator - ui->advanced_result);
            if (length >= sizeof(first)) length = sizeof(first) - 1u;
            memcpy(first, ui->advanced_result, length);
            first[length] = '\0';
            draw_utf8(lcd, 3, 31, first, font, true, false);
            draw_utf8(lcd, 3, 44, separator + 1u, font, true, false);
        } else {
            draw_utf8(lcd, 3, 36, ui->advanced_result, font, true, false);
        }
        draw_utf8(lcd, 3, 58, "=显示解  AC返回", font, true, false);
        return;
    }
    if (ui->app == CALCULATOR_UI_APP_TABLE) {
        if (ui->table_type_menu) {
            draw_utf8(lcd, 2, 11, "表格类型", font, true, false);
            draw_utf8(lcd, 3, 25, "1 f(x)", font, true, false);
            draw_utf8(lcd, 3, 38, "2 f(x),g(x)", font, true, false);
            draw_utf8(lcd, 3, 51, "3 g(x)", font, true, false);
            return;
        }
        if (ui->table_tools) {
            if (ui->table_tools_page == 0u) {
                static const char *const items[]={"1 表格范围","2 表格类型","3 重新计算","4 编辑x 5插入 6删除"};
                render_tool_rows(lcd,font,"数表工具 1/2 ↓","1/2 ↓",items,4);
            } else {
                const char *items[]={ui->verify_enabled?"1 清除 f/g 列":"1 清除全部数据",
                    "2 返回工具菜单",ui->verify_enabled?"3 关闭运算验证":"3 开启运算验证"};
                render_tool_rows(lcd,font,"数表工具 2/2 ↑","2/2 ↑",items,3);
            }
            return;
        }
        if (ui->verify_enabled && ui->table_tools_page == 2u) {
            draw_utf8(lcd, 2, 11, "运算验证", font, true, false);
            draw_utf8(lcd, 3, 30, ui->error ? ui_message_text(ui) :
                      ui->result_valid ? ui->result : "", font, true, false);
            draw_utf8(lcd, 3, 54, ui->result_valid &&
                      strcmp(ui->result, "True") == 0 ?
                      "=继续  AC重试" : "=重试  AC返回",
                      font, true, false);
            return;
        }
        if (ui->table_count == 0u) {
            draw_utf8(lcd, 2, 11, "数表", font, true, false);
            d991_lcd_draw_line(lcd, 0, 14, 191, 14, true);
            draw_utf8(lcd, 3, 32, "无数表数据", font, true, false);
            draw_utf8(lcd, 3, 58, "CALC工具可重新生成", font, true, false);
            return;
        }
        if (ui->verify_enabled) {
            format_page_title(line, sizeof(line),
                localized_app_name((calculator_ui_t *)ui, ui->app), " ",
                (unsigned)ui->table_row + 1u, (unsigned)ui->table_count);
            draw_utf8(lcd, 2, 10, line, font, true, false);
        }
        {
            uint16_t top = ui->verify_enabled ? 15u : 0u;
            uint16_t pitch = ui->verify_enabled ? 12u : 10u;
            uint8_t visible = ui->verify_enabled ? CALCULATOR_UI_RESULT_ROWS :
                                                 CALCULATOR_UI_TABLE_VISIBLE_ROWS;
            int16_t bottom = (int16_t)(top + pitch * (visible + 1u) - 1u);
            char selected_value[80] = "";
            bool has_g = ui->table_type == 1u &&
                (ui->advanced_fields[1][0] != '\0' || ui->verify_enabled);
            uint8_t columns = has_g ? 3u : 2u;
            uint8_t column;
            /* Header and body share rule-defined interior rectangles. */
            for (column = 0u; column < columns; ++column) {
                const char *label = column == 0u ? "x" : column == 1u ?
                    ui->table_type == 2u ? "g(x)" : "f(x)" : "g(x)";
                calculator_ui_rect_t cell=numeric_grid_cell_with_pitch(top,pitch,columns,0,column+1);
                numeric_grid_header(lcd,cell,label,font);
                d991_lcd_draw_line(lcd,(int16_t)(cell.x-1),(int16_t)top,(int16_t)(cell.x-1),bottom,true);
            }
            {
                calculator_ui_rect_t header=numeric_grid_cell_with_pitch(top,pitch,columns,0,0);
                d991_lcd_draw_line(lcd,0,(int16_t)(header.y-1),191,(int16_t)(header.y-1),true);
                for(row=0;row<=visible;++row) {
                    calculator_ui_rect_t cell=numeric_grid_cell_with_pitch(top,pitch,columns,row,0);
                    int16_t rule=(int16_t)(cell.y+cell.height);
                    if(rule<(int16_t)D991_LCD_GRAPHICS_HEIGHT)d991_lcd_draw_line(lcd,0,rule,191,rule,true);
                }
            }
            for (row = 0u; row < visible && *position != '\0'; ++row) {
                const char *end = strchr(position,'\n');
                const char *part = position;
                calculator_ui_rect_t index_cell=numeric_grid_cell_with_pitch(top,pitch,columns,row+1,0);
                size_t remaining = end == NULL ? strlen(position) : (size_t)(end-position);
                (void)snprintf(line,sizeof(line),"%u",(unsigned)ui->table_row+row+1u);
                numeric_grid_header(lcd,index_cell,line,font);
                for (column = 0u; column < columns; ++column) {
                    const char *separator = column == 0u ? memchr(part,':',remaining) : memchr(part,',',remaining);
                    size_t length = separator == NULL ? remaining : (size_t)(separator-part);
                    calculator_ui_rect_t cell=numeric_grid_cell_with_pitch(top,pitch,columns,row+1,column+1);
                    bool selected = row == 0u &&
                        (ui->verify_enabled ?
                         ui->format_selection == column : column == 0u);
                    if (length >= sizeof(line)) length=sizeof(line)-1u;
                    memcpy(line,part,length); line[length]='\0';
                    if (ui->table_cell_editing && row == 0u && selected)
                        (void)snprintf(line, sizeof(line), "%s", ui->table_cell_input);
                    localize_decimal_point(ui, line);
                    if (selected && !ui->verify_enabled)
                        (void)snprintf(selected_value, sizeof(selected_value), "%s", line);
                    if (selected)
                        d991_lcd_fill_rect(lcd,cell.x,cell.y,cell.width,cell.height,true);
                    draw_numeric_cell(lcd,cell,line,font,!selected,
                        ui->table_cell_editing&&row==0&&selected,ui->cursor_visible,true,NULL);
                    if (separator == NULL) break;
                    remaining -= (size_t)(separator-part)+1u; part=separator+1;
                }
                if (end == NULL) break;
                position=end+1;
            }
            if (selected_value[0] != '\0')
                draw_large_numeric_value(lcd, calculator_ui_rect(2, 51, 188, 12), selected_value, font);
        }
        return;
    } else if (ui->app == CALCULATOR_UI_APP_EQUATION &&
               ui->verify_enabled &&
               (ui->table_tools_page == CALCULATOR_UI_EQ_VERIFY_SYSTEM_MENU ||
                ui->table_tools_page == CALCULATOR_UI_EQ_VERIFY_POLY_MENU ||
                ui->table_tools_page == CALCULATOR_UI_EQ_VERIFY_POLY_ROOT_COUNT)) {
        draw_utf8(lcd, 2, 10, "方程运算验证", font, true, false);
    } else if (ui->app == CALCULATOR_UI_APP_STATISTICS) {
        int16_t statistics_result_y_offset =
            ui->statistics_summary_result ? 3 : 0;
        if (ui->statistics_summary_result) {
            format_page_title(line, sizeof(line),
                ui->statistics_paired ? "双变量结果" : "单变量结果", " ",
                (unsigned)ui->statistics_result_page + 1u,
                (unsigned)(ui->statistics_paired ? 6u : 4u));
        } else if (ui->advanced_operation == 0u) {
            /* Legacy one-variable aggregates are not regression type zero. */
            (void)snprintf(line,sizeof(line),"%s",localized_text("统计结果"));
        } else {
            (void)snprintf(line, sizeof(line), "%s", statistics_model(ui->advanced_operation));
        }
        draw_utf8(lcd, 2,
                  (int16_t)(10 + statistics_result_y_offset +
                      (ui->statistics_summary_result ? 1 : 0)),
                  line, font, true, false);
    } else draw_utf8(lcd, 2, 10, localized_app_name((calculator_ui_t *)ui, ui->app), font, true, false);
    while (skipped < ui->result_scroll && strchr(position, '\n') != NULL) {
        position = strchr(position, '\n') + 1;
        ++skipped;
    }
    uint8_t visible_rows = ui->app == CALCULATOR_UI_APP_EQUATION &&
        ui->equation_coefficients_active && ui->advanced_operation == 0u &&
        !ui->verify_enabled ? 1u : CALCULATOR_UI_RESULT_ROWS;
    for (row = 0u; row < visible_rows && *position != '\0'; ++row) {
        const char *end = strchr(position, '\n');
        size_t length = end == NULL ? strlen(position) : (size_t)(end - position);
        bool verify_menu = ui->app == CALCULATOR_UI_APP_EQUATION &&
            ui->verify_enabled &&
            (ui->table_tools_page == CALCULATOR_UI_EQ_VERIFY_SYSTEM_MENU ||
             ui->table_tools_page == CALCULATOR_UI_EQ_VERIFY_POLY_MENU ||
             ui->table_tools_page == CALCULATOR_UI_EQ_VERIFY_POLY_ROOT_COUNT);
        bool selected = verify_menu ?
                        (uint8_t)(skipped + row) == ui->format_selection :
                        ui->app == CALCULATOR_UI_APP_EQUATION &&
                        ui->equation_roots_valid &&
                        (uint8_t)(skipped + row) == ui->equation_root_index;
        /* Three banded rows on the shared 16 px list pitch; the statistics
           summary header sits one band lower, so its list starts three rows
           further down. */
        int16_t top,baseline;
        uint8_t band;
        char angle_line[80];
        const char *display_line;
        if (length >= sizeof(line)) length = sizeof(line) - 1u;
        memcpy(line, position, length);
        line[length] = '\0';
        localize_decimal_point(ui, line);
        display_line = complex_angle_display_text(ui, line, angle_line,
                                                  sizeof(angle_line));
        if(row==0 && ui->app==CALCULATOR_UI_APP_STATISTICS && ui->statistics_summary_result)
            result_next_top+=3;
        top=result_next_top;
        band=list_row_band_height(display_line,font,CALCULATOR_UI_TEXT_FONT_AUTO);
        baseline=list_row_baseline(top,band,display_line,font,CALCULATOR_UI_TEXT_FONT_AUTO);
        result_next_top=(int16_t)(top+band+LIST_BAND_GAP);
        if(top+band>(int)D991_LCD_GRAPHICS_HEIGHT)break;
        if (selected)
            d991_lcd_fill_rect(lcd, 0, top, 192u, band, true);
        if (ui->app == CALCULATOR_UI_APP_INEQUALITY &&
            ui->output != CALCULATOR_UI_OUTPUT_MATH && !selected) {
            char *assignment = strchr(line, '=');
            if (assignment != NULL) {
                char label[8];
                size_t label_length = (size_t)(assignment - line) + 1u;
                const char *value = assignment + 1u;
                if (label_length >= sizeof(label)) label_length = sizeof(label) - 1u;
                memcpy(label, line, label_length);
                label[label_length] = '\0';
                draw_utf8_compact(lcd, 2, baseline, label, font, true, false);
                draw_utf8_compact(lcd,
                    (int16_t)(189 - compact_text_width(value, font)),
                    baseline, value, font, true, false);
            } else {
                draw_utf8(lcd, 2, baseline, display_line, font, true, false);
            }
        } else {
            draw_utf8(lcd, 2, baseline, display_line, font, !selected, false);
        }
        if (end == NULL) break;
        position = end + 1;
    }
}

static void render_statistics_editor(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                     const calculator_ui_font_provider_t *font)
{
    static const char *const headers[3] = {"x", "y", "Freq"};
    const calc_statistics_t *statistics = ui->statistics_model;
    uint8_t visible_rows = ui->error ? 2u :
        ui->statistics_visible_rows == 0u ? 3u : ui->statistics_visible_rows;
    uint8_t row_limit = calculator_ui_stats_row_limit(ui);
    uint8_t first = ui->statistics_row >= visible_rows ?
        (uint8_t)(ui->statistics_row - visible_rows + 1u) : 0u;
    uint8_t row;
    uint8_t columns = ui->statistics_columns;
    char text[24];
    if (row_limit > visible_rows && first > row_limit - visible_rows)
        first = (uint8_t)(row_limit - visible_rows);
    if (ui->statistics_action_menu) {
        static const char *const single_actions[] = {"1 单变量结果", "2 统计计算"};
        static const char *const paired_actions[] = {
            "1 双变量结果", "2 回归计算结果", "3 统计计算"
        };
        const char *const *items = ui->statistics_paired ? paired_actions : single_actions;
        uint8_t count = ui->statistics_paired ? 3u : 2u;
        render_tool_rows(lcd,font,"选择统计操作","",items,count);
        return;
    }
    if (ui->statistics_edit_menu) {
        static const char *const items[] = {"1 插入行", "2 删除行", "3 全部删除", "4 返回"};
        static const char *const cnx_items[] = {"1 插入行", "2 全部删除"};
        bool cnx = ui->statistics_options_page == CALCULATOR_UI_STATISTICS_OPTIONS_CNX;
        render_tool_rows(lcd,font,"统计编辑","",cnx ? cnx_items : items,cnx ? 2u : 4u);
        return;
    }
    if (ui->statistics_sort_menu) {
        static const char *const items[] = {
            "1 x升序", "2 x降序", "3 y升序", "4 y降序", "5 Freq升序", "6 Freq降序"
        };
        draw_utf8(lcd, 2, 11, "统计排序", font, true, false);
        draw_utf8(lcd, 3, 23, items[0], font, true, false);
        draw_utf8(lcd, 82, 23, items[1], font, true, false);
        if (ui->statistics_paired) {
            draw_utf8(lcd, 3, 36, items[2], font, true, false);
            draw_utf8(lcd, 82, 36, items[3], font, true, false);
        }
        if (ui->statistics_frequency_enabled) {
            draw_utf8(lcd, 3, 49, items[4], font, true, false);
            draw_utf8(lcd, 82, 49, items[5], font, true, false);
        }
        return;
    }
    if (ui->statistics_options) {
        if (ui->statistics_options_page == CALCULATOR_UI_STATISTICS_OPTIONS_CNX) {
            render_statistics_cnx_options(lcd, ui, font);
            return;
        }
        uint8_t options_page = ui->statistics_options_page >= 3u ?
            (uint8_t)(ui->statistics_options_page - 2u) : ui->statistics_options_page;
        static const char *const single_page[] = {
            "7 单变量 8 双变量", "9 频数 开/关",
            "4 编辑数据 5 排序", "6 清除全部 3 回归 >"
        };
        static const char *const regression_page_one[] = {
            "7 线性回归", "8 二次回归", "9 对数回归", "4 e指数回归"
        };
        static const char *const regression_page_two[] = {
            "5 ab指数回归", "6 乘方回归", "1 逆回归"
        };
        const char *const *items = options_page == 0u ?
            single_page : options_page == 1u ?
            regression_page_one : regression_page_two;
        uint8_t count = options_page == 0u ? 4u : options_page == 1u ? 4u : 3u;
        render_tool_rows(lcd,font,options_page==0?"统计工具":options_page==1?
            "回归类型 2/3 ↓":"回归类型 3/3 ↑",options_page==1?"2/3 ↓":"",items,count);
        return;
    }
    formula_mixed_text = false;
    {
        const calculator_ui_font_provider_t *header_font=calculator_ui_builtin_zh_font();
        calculator_ui_text_run_t title={render_english?
            (ui->statistics_paired?"2-Var Stats":"1-Var Stats"):
            (ui->statistics_paired?"双变量统计":"单变量统计"),
            header_font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,0};
        calculator_ui_text_run_t hint[]={
            {render_english?"OPTN/CALC":"OPTN",header_font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,0},
            {"目录",header_font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,0},
            {" CALC",header_font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,0},
            {"工具",header_font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,0}
        };
        (void)calculator_ui_view_labels(lcd,calculator_ui_rect(2,2,80,12),&title,1,0,true);
        (void)calculator_ui_view_labels(lcd,calculator_ui_rect(0,2,190,12),hint,
            render_english?1u:4u,2,true);
    }
    for(uint8_t column=0;column<columns;++column) {
        unsigned label=column==0?0:ui->statistics_paired&&column==1?1:2;
        numeric_grid_header(lcd,numeric_grid_cell(14,columns,0,column+1),headers[label],font);
    }
    {
        calculator_ui_rect_t header=numeric_grid_cell(14,columns,0,0);
        int16_t rule=(int16_t)(header.y+header.height);
        d991_lcd_draw_line(lcd,0,rule,191,rule,true);
    }
    for (row = 0u; row < visible_rows; ++row) {
        uint8_t absolute_row = (uint8_t)(first + row);
        calculator_ui_rect_t index_cell=numeric_grid_cell(14,columns,row+1,0);
        bool selected_row = absolute_row == ui->statistics_row;
        if(!index_cell.height)break;
        d991_lcd_draw_line(lcd,0,(int16_t)(index_cell.y+index_cell.height),191,
            (int16_t)(index_cell.y+index_cell.height),true);
        (void)snprintf(text, sizeof(text), "%u", (unsigned)(absolute_row + 1u));
        numeric_grid_header(lcd,index_cell,text,font);
        for (uint8_t column = 0u; column < columns; ++column) {
            char value[24] = "";
            calculator_ui_rect_t cell=numeric_grid_cell(14,columns,row+1,column+1);
            bool selected_cell = selected_row && column == ui->statistics_column;
            if (column == (ui->statistics_paired ? 2u : 1u) &&
                ui->statistics_frequency_enabled) {
                if (statistics != NULL && absolute_row < statistics->count)
                    (void)snprintf(value, sizeof(value), "%u",
                        (unsigned)statistics->frequency[absolute_row]);
            } else if (statistics != NULL && absolute_row < statistics->count) {
                double number = column == 0u ? statistics->x[absolute_row] :
                                statistics->y[absolute_row];
                (void)snprintf(value, sizeof(value), "%.6g", number);
            }
            if (selected_cell && ui->statistics_cell_input[0] != '\0') {
                (void)snprintf(value, sizeof(value), "%s", ui->statistics_cell_input);
            }
            if (selected_cell)
                d991_lcd_fill_rect(lcd,cell.x,cell.y,cell.width,cell.height,true);
            localize_decimal_point(ui, value);
            draw_numeric_cell(lcd,cell,
                value,font,!selected_cell,selected_cell&&ui->statistics_cell_input[0],ui->cursor_visible,false,NULL);
        }
    }
    if (ui->error) {
        draw_utf8(lcd, 2, 62, ui_message_text(ui), font, true, false);
    }
}

static void render_statistics_type(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                   const calculator_ui_font_provider_t *font)
{
    uint8_t first = (uint8_t)(ui->statistics_type_focus & 4u);
    draw_utf8_compact(lcd, 2, 11, localized_text("统计类型"), font, true, false);
    draw_utf8_compact(lcd, 158, 11, first == 0u ? "1/2 ↓" : "2/2 ↑", font, true, false);
    for (uint8_t index = 0u; index < 4u; ++index) {
        char line[36];
        int16_t top = (int16_t)(13u + index * 12u);
        bool selected = index + first == ui->statistics_type_focus;
        if (selected) d991_lcd_fill_rect(lcd, 2, top, 188u, 12u, true);
        format_numbered_label(line, sizeof(line), index + 1u,
            index + first == 0u && render_english ? "1-Variable" : statistics_model((uint8_t)(index + first)));
        draw_utf8_compact(lcd, 5, (int16_t)(top + 10), line, font, !selected, false);
    }
}

static void render_equation_type(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                 const calculator_ui_font_provider_t *font)
{
    static const char *const options[] = {
        "线性方程组", "多项式方程", "求解方程"
    };
    uint8_t count = ui->verify_enabled ? 2u : 3u;
    uint8_t row;
    draw_utf8(lcd, 2, 12, "方程", font, true, false);
    draw_utf8(lcd, 166, 12, "=", font, true, false);
    d991_lcd_draw_line(lcd, 0, 20, 191, 20, true);
    /* Band = 12 px ink + one blank row top and bottom; 14 px bands sit back
       to back and still leave two blank rows between the glyph inks. */
    for (row = 0u; row < count; ++row) {
        char label[32];
        int16_t y = (int16_t)(22u + row * 14u);
        bool selected = row == ui->advanced_operation;
        if (selected)
            d991_lcd_fill_rect(lcd, 0, y, 192u, 14u, true);
        format_numbered_label(label, sizeof(label), row + 1u, localized_text(options[row]));
        draw_utf8(lcd, 5, (int16_t)(y + 12u), label, font,
                  !selected, false);
    }
}

static void render_equation_size(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                const calculator_ui_font_provider_t *font)
{
    static const char *const linear[] = {
        "2个未知数", "3个未知数", "4个未知数"
    };
    static const char *const polynomial[] = {"二次方程", "三次方程", "四次方程"};
    static const char *const inequalities[] = {"二次不等式", "三次不等式", "四次不等式"};
    uint8_t option;
    bool inequality = ui->app == CALCULATOR_UI_APP_INEQUALITY;
    bool polynomial_mode = ui->app == CALCULATOR_UI_APP_EQUATION &&
                           ui->advanced_operation == 1u;
    draw_utf8(lcd, 2, 12, inequality ? "不等式" :
              polynomial_mode ? "多项式方程" : "线性方程组",
              font, true, false);
    draw_utf8(lcd, 166, 12, "=", font, true, false);
    d991_lcd_draw_line(lcd, 0, 20, 191, 20, true);
    for (option = 0u; option < 3u; ++option) {
        int16_t y = (int16_t)(22u + option * 14u);
        bool selected = ui->equation_size == option + 2u;
        if (selected) d991_lcd_fill_rect(lcd, 0, y, 192u, 14u, true);
        draw_utf8(lcd, 5, (int16_t)(y + 12u),
            inequality ? inequalities[option] :
            polynomial_mode ? polynomial[option] : linear[option],
            font, !selected, false);
    }
    /* Three 14 px bands reach row 63, so the old bottom hint (ink 51..62)
       covered the third option.  Errors still take that line, drawn opaque so
       they stay readable over the band. */
    if (ui->error)
        draw_utf8(lcd, 2, 62, ui_message_text(ui), font, true, true);
}

static const char *polynomial_model(uint8_t degree)
{
    static const char *const models[] = {"ax²+bx+c", "ax³+bx²+cx+d", "ax⁴+bx³+cx²+dx+e"};
    return models[degree <= 2u ? 0u : degree >= 4u ? 2u : 1u];
}

static const char *inequality_relation_text(uint8_t relation)
{
    static const char *const relations[] = {"<0", "≤0", ">0", "≥0"};
    return relation <= CALC_RELATION_GREATER_EQUAL ? relations[relation] : "";
}

static void render_inequality_relation(d991_lcd_t *lcd,
    const calculator_ui_t *ui, const calculator_ui_font_provider_t *font)
{
    static const char *const formula[] = {
        "ax^2+bx+c", "ax^3+bx^2+cx+d", "ax^4+bx^3+cx^2+dx+e"
    };
    static const char *const relation[] = {
        "1 > 0", "2 < 0", "3 ≥ 0", "4 ≤ 0"
    };
    uint8_t index;
    uint8_t degree_index = ui->equation_size <= 2u ? 0u :
                           ui->equation_size >= 4u ? 2u : 1u;
    calculator_ui_flow_t flow;
    calculator_ui_rect_t area,grid;
    const calculator_ui_layout_node_t *root;
    calculator_ui_document_metrics_t size;
    uint16_t height;
    if(!calculator_formula_parse(&formula_workspace,formula[degree_index]))return;
    root=calculator_formula_root(&formula_workspace);
    if(!calculator_ui_document_measure(root,font,CALCULATOR_UI_TEXT_FONT_MIXED,&size))return;
    height=size.height;
    calculator_ui_flow_init(&flow,calculator_ui_rect(2,1,188,62));
    if(!calculator_ui_flow_take(&flow,height,2,&area))return;
    calculator_ui_document_draw(lcd,area.x,(int16_t)(area.y+height-1),root,font,
        CALCULATOR_UI_TEXT_FONT_MIXED,true);
    height=calculator_ui_view_text_height(localized_text("选择关系"),font,CALCULATOR_UI_TEXT_FONT_AUTO);
    if(!calculator_ui_flow_take(&flow,height,2,&area))return;
    (void)calculator_ui_view_text(lcd,area,localized_text("选择关系"),font,CALCULATOR_UI_TEXT_FONT_AUTO,true,false);
    if(!calculator_ui_flow_take(&flow,20,1,&grid))return;
    for (index = 0u; index < 4u; ++index) {
        bool selected = calculator_ui_inequality_relation_option(index) == ui->advanced_operation;
        area=calculator_ui_grid_cell(grid,2,2,index/2,index%2);
        area.width-=2;
        (void)calculator_ui_view_text(lcd,area,relation[index],font,
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,!selected,selected);
    }
    height=calculator_ui_view_text_height(localized_text("方向选择  =确定"),font,CALCULATOR_UI_TEXT_FONT_AUTO);
    if(calculator_ui_flow_take(&flow,height,0,&area))
        (void)calculator_ui_view_text(lcd,area,localized_text("方向选择  =确定"),font,CALCULATOR_UI_TEXT_FONT_AUTO,true,false);
}

static void render_ratio_type(d991_lcd_t *lcd, const calculator_ui_t *ui,
    const calculator_ui_font_provider_t *font)
{
    static const char *const options[] = {"A:B=X:D", "A:B=C:X"};
    uint8_t index;
    draw_utf8(lcd, 2, 12, "比例形式", font, true, false);
    d991_lcd_draw_line(lcd, 0, 20, 191, 20, true);
    for (index = 0u; index < 2u; ++index) {
        char label[18];
        int16_t y = (int16_t)(22u + index * 14u);
        bool selected = index == ui->advanced_operation;
        if (selected) d991_lcd_fill_rect(lcd, 0, y, 192u, 14u, true);
        format_numbered_label(label, sizeof(label), index + 1u, options[index]);
        draw_utf8(lcd, 5, (int16_t)(y + 12u), label, font,
                  !selected, false);
    }
}

static void draw_large_numeric_value(d991_lcd_t *lcd, calculator_ui_rect_t area,
    const char *text, const calculator_ui_font_provider_t *font)
{
    calculator_ui_text_run_t run = {text, font, CALCULATOR_UI_TEXT_FONT_FORMULA_LARGE, 0};
    if (!calculator_ui_view_runs(lcd, area, &run, 1u, 2u, true))
        draw_numeric_cell(lcd, area, text, font, true, false, false, true, NULL);
}

static void render_coefficient_footer(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                      const calculator_ui_font_provider_t *font)
{
    char value[sizeof(ui->equation_coefficient_input)] = "0";
    if (ui->error && ui->message[0] != '\0') {
        draw_utf8_compact(lcd, 2, 61, ui_message_text(ui), font, true, true);
        return;
    }
    if (ui->equation_coefficient_editing) {
        draw_numeric_cell_in_font(lcd, calculator_ui_rect(2, 49, 188, 14),
            ui->equation_coefficient_input, font, true, true, ui->cursor_visible, false, NULL,
            ui->large_formula_font ? CALCULATOR_UI_TEXT_FONT_FORMULA_LARGE :
                                     CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII);
        return;
    }
    (void)calculator_ui_equation_coefficient_committed_value(ui, ui->equation_coefficient_row,
        ui->equation_coefficient_column, value, sizeof(value));
    draw_large_numeric_value(lcd, calculator_ui_rect(2, 50, 188, 13), value, font);
}

static void render_coefficient_slot(d991_lcd_t *lcd, calculator_ui_rect_t cell,
    const char *value, bool selected, const calculator_ui_font_provider_t *font)
{
    if (selected) d991_lcd_fill_rect(lcd, cell.x, cell.y, cell.width, cell.height, true);
    draw_numeric_cell(lcd, cell, value, font, !selected, false, false, true, NULL);
}

static void render_polynomial_coefficients(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                            const calculator_ui_font_provider_t *font)
{
    static const char *const powers[] = {"", "x", "x²", "x³", "x⁴"};
    unsigned degree = ui->equation_size;
    char model[34];
    bool inequality = ui->app == CALCULATOR_UI_APP_INEQUALITY;
    const char *relation = inequality ? inequality_relation_text(ui->advanced_operation) : "=0";
    (void)snprintf(model, sizeof(model), "%s%s", polynomial_model(ui->equation_size), relation);
    draw_utf8_compact(lcd, 2, 13, model, font, true, false);
    if (degree < 2u || degree > 4u) return;
    for (unsigned i = 0u; i <= degree; ++i) {
        char value[sizeof(ui->equation_coefficient_input)] = "0";
        calculator_ui_rect_t term = calculator_ui_grid_cell(calculator_ui_rect(2, 22, 188, 15),
                                                           1u, degree + 1u, 0u, i);
        const char *suffix = inequality && i == degree ? relation : powers[degree - i];
        bool selected = i == ui->equation_coefficient_column;
        int16_t right = (int16_t)(term.x + term.width);
        uint16_t suffix_width = compact_text_width(suffix, font);
        (void)calculator_ui_equation_coefficient_committed_value(ui, 0u, (uint8_t)i, value, sizeof(value));
        if (i != 0u && value[0] != '-') draw_utf8_compact(lcd, term.x, 33, "+", font, true, false);
        if (i != 0u) { term.x += 7; term.width -= 7u; }
        term.width = (uint16_t)(term.width - suffix_width - 3u);
        render_coefficient_slot(lcd, term, value, selected, font);
        draw_utf8_compact(lcd, (int16_t)(right - suffix_width - 2u), 33, suffix, font, true, false);
    }
    render_coefficient_footer(lcd, ui, font);
}

static void render_ratio_coefficients(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                       const calculator_ui_font_provider_t *font)
{
    static const char *const separator[] = {":", "=", ":"};
    for (uint8_t i = 0u; i < 4u; ++i) {
        char value[sizeof(ui->equation_coefficient_input)] = "0";
        calculator_ui_rect_t cell = calculator_ui_grid_cell(calculator_ui_rect(2, 22, 188, 15),
                                                            1u, 4u, 0u, i);
        (void)calculator_ui_equation_coefficient_committed_value(ui, 0u, i, value, sizeof(value));
        if (i < 3u) {
            cell.width -= 9u;
            draw_utf8_compact(lcd, (int16_t)(cell.x + cell.width + 2u), 33,
                              separator[i], font, true, false);
        }
        bool unknown = value[0] == '\0';
        render_coefficient_slot(lcd, cell, unknown ? "X" : value,
                                !unknown && i == ui->equation_coefficient_column, font);
    }
    render_coefficient_footer(lcd, ui, font);
}

static void render_equation_coefficients(
    d991_lcd_t *lcd, const calculator_ui_t *ui,
    const calculator_ui_font_provider_t *font)
{
    font=calculator_ui_builtin_zh_font();
    static const char variables[] = "xyzw";
    if (ui->app == CALCULATOR_UI_APP_RATIO) {
        render_ratio_coefficients(lcd, ui, font);
        return;
    }
    if (ui->app == CALCULATOR_UI_APP_INEQUALITY || ui->advanced_operation == 1u) {
        render_polynomial_coefficients(lcd, ui, font);
        return;
    }
    unsigned rows = ui->equation_size;
    unsigned columns = (unsigned)ui->equation_size + 1u, row, column;
    const char *title = ui->error && ui->message[0] ? ui_message_text(ui) : "线性方程组";
    calculator_ui_flow_t flow;
    calculator_ui_rect_t headers,grid,box;
    formula_mixed_text=false;
    calculator_ui_flow_init(&flow,calculator_ui_rect(2,0,188,63));
    /* Four equations use the full screen. Fewer rows keep a separate title. */
    if(rows<4 && calculator_ui_flow_take(&flow,13,1,&box))
        draw_cell_text(lcd,box.x,calculator_ui_view_text_baseline(box,localized_text(title),font,
            CALCULATOR_UI_TEXT_FONT_AUTO),title,box.width,font,CALCULATOR_UI_TEXT_FONT_AUTO,
            true,false,CELL_OVERFLOW_PREFIX);
    if(!calculator_ui_flow_take(&flow,10,1,&headers) ||
       !calculator_ui_flow_take(&flow,(uint16_t)(rows*12u),1,&grid))return;
    for(column=0;column<columns;++column) {
        char text[2]={0,0};
        calculator_ui_text_metrics_t m;
        box=calculator_ui_grid_cell(headers,1,columns,0,column);
        text[0] = column + 1u == columns ? '=' : variables[column];
        (void)calculator_ui_text_measure(text,font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,false,&m);
        box.x=(int16_t)(box.x+((int)box.width-m.width)/2);box.width=m.width;
        (void)calculator_ui_view_text(lcd,box,text,font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,true,false);
    }
    for(row=0;row<rows;++row)for(column=0;column<columns;++column) {
        char value[16]="0";
        bool selected=row==ui->equation_coefficient_row&&column==ui->equation_coefficient_column;
        calculator_ui_rect_t cell=calculator_ui_grid_cell(grid,rows,columns,row,column);
        (void)calculator_ui_equation_coefficient_value(ui,(uint8_t)row,(uint8_t)column,value,sizeof(value));
        cell.width=(uint16_t)(cell.width-1);cell.height=11;
        if(selected)d991_lcd_fill_rect(lcd,cell.x,cell.y,cell.width,cell.height,true);
        box=cell;box.x+=2;box.width=(uint16_t)(box.width-4);
        {
            calculator_ui_text_metrics_t m;
            if(calculator_ui_text_measure(value,font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,false,&m) && m.width<=box.width) {
                box.x=(int16_t)(cell.x+((int)cell.width-m.width)/2);
                box.width=m.width;
            }
        }
        draw_cell_text(lcd,box.x,calculator_ui_view_text_baseline(box,value,font,
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII),value,box.width,font,
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,!selected,false,
            selected?CELL_OVERFLOW_TAIL:CELL_OVERFLOW_MIDDLE);
    }
    if(rows<=2 && calculator_ui_flow_take(&flow,12,0,&box))
        (void)calculator_ui_view_text(lcd,box,localized_text("=下一格/求解  AC全清"),font,
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,true,false);
    formula_mixed_text=false;
}

static void draw_matrix_brackets(d991_lcd_t *lcd, int16_t x, int16_t y,
                                 uint16_t width, uint16_t height)
{
    int16_t right = (int16_t)(x + width - 1u);
    int16_t bottom = (int16_t)(y + height - 1u);
    d991_lcd_fill_rect(lcd, x, y, 2u, height + 1u, true);
    d991_lcd_fill_rect(lcd, right, y, 2u, height + 1u, true);
    d991_lcd_fill_rect(lcd, x, y, 3u, 2u, true);
    d991_lcd_fill_rect(lcd, x, bottom, 3u, 2u, true);
    d991_lcd_fill_rect(lcd, right - 1, y, 3u, 2u, true);
    d991_lcd_fill_rect(lcd, right - 1, bottom, 3u, 2u, true);
}

static void render_array_target(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                const calculator_ui_font_provider_t *font)
{
    bool vector = ui->app == CALCULATOR_UI_APP_VECTOR;
    bool manage = ui->array_target_action == CALCULATOR_UI_ARRAY_MANAGE;
    bool edit = ui->array_target_action == CALCULATOR_UI_ARRAY_EDIT;
    const char *title = vector ? (edit ? "编辑向量" : manage ? "向量变量" : "定义向量") :
                                (edit ? "编辑矩阵" : "定义矩阵");
    draw_utf8(lcd, 2, 12, title, font, true, false);
    for (uint8_t index = 0u; index < 4u; ++index) {
        char label[20];
        int16_t x = (int16_t)(8u + (index % 2u) * 92u);
        int16_t y = (int16_t)(17u + (index / 2u) * 19u);
        bool selected = index == ui->matrix_target;
        uint8_t dimensions = vector ? ui->vector_dimensions[index] : ui->matrix_target_dimensions[index];
        if (!manage && !edit) dimensions = 0u;
        if (dimensions == 0u)
            (void)snprintf(label, sizeof(label), "%s%c", vector ? "Vct" : "Mat", 'A' + index);
        else if (vector)
            (void)snprintf(label, sizeof(label), "Vct%c  %uD", 'A' + index, (unsigned)dimensions);
        else
            (void)snprintf(label, sizeof(label), "Mat%c  %ux%u", 'A' + index,
                           (unsigned)(dimensions >> 4), (unsigned)(dimensions & 0x0fu));
        d991_lcd_fill_rect(lcd, x - 3, y - 1, manage ? 78u : 86u, 14u, selected);
        if (!manage) {
            char numbered[26];
            format_numbered_label(numbered, sizeof(numbered), index + 1u, label);
            draw_utf8_compact(lcd, x, (int16_t)(y + 11), numbered, font, !selected, false);
        } else draw_utf8(lcd, x, (int16_t)(y + 11), label, font, !selected, false);
    }
}

static void render_target_options(d991_lcd_t *lcd, const char *prefix,
                                   uint8_t target, uint8_t option,
                                   const calculator_ui_font_provider_t *font)
{
    static const char *const options[] = {"新建", "编辑", "删除", "复制"};
    uint8_t index;
    char title[24];
    char line[24];
    (void)snprintf(title, sizeof(title), "%s%c 操作", prefix, (char)('A' + target));
    draw_utf8(lcd, 2, 12, title, font, true, false);
    for (index = 0u; index < 4u; ++index) {
        int16_t x = (int16_t)(8u + (index % 2u) * 94u);
        int16_t y = (int16_t)(34u + (index / 2u) * 22u);
        bool selected = index == option;
        format_numbered_label(line, sizeof(line), (unsigned)index + 1u,
                              options[index]);
        d991_lcd_fill_rect(lcd, (int16_t)(x - 3), (int16_t)(y - 12), 88u, 14u,
                           selected);
        draw_utf8(lcd, x, y, line, font, !selected, false);
    }
}

static void render_array_dimensions(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                    const calculator_ui_font_provider_t *font)
{
    bool vector = ui->screen == CALCULATOR_UI_SCREEN_VECTOR_DIMENSIONS;
    bool column = !vector && ui->matrix_dimension_field != 0u;
    char text[12];
    (void)snprintf(text, sizeof(text), "%s%c", vector ? "Vct" : "Mat", (char)('A' + ui->matrix_target));
    draw_utf8(lcd, 2, 12, text, font, true, false);
    draw_utf8(lcd, 2, 30, vector ? "维数" : column ? "列数" : "行数", font, true, false);
    (void)snprintf(text, sizeof(text), "%u", (unsigned)(column ? ui->matrix_columns : ui->matrix_rows));
    d991_lcd_fill_rect(lcd, 92, 17, 28u, 17u, true);
    draw_utf8(lcd, 102, 30, text, font, false, false);
    draw_utf8(lcd, 2, 59, vector ? "2-3" : "1-4", font, true, false);
}

typedef struct {
    uint8_t rows;
    uint8_t columns;
    uint8_t selected_row;
    uint8_t selected_column;
} array_grid_t;

static array_grid_t array_grid(const calculator_ui_t *ui)
{
    uint8_t rows = ui->matrix_snapshot_rows ? ui->matrix_snapshot_rows : ui->matrix_rows;
    uint8_t columns = ui->matrix_snapshot_columns ?
        ui->matrix_snapshot_columns : ui->matrix_columns;
    if (ui->app == CALCULATOR_UI_APP_VECTOR) {
        /* Vectors share the row-major storage with matrices, but display as columns. */
        return (array_grid_t){columns, 1u, ui->matrix_column, 0u};
    }
    return (array_grid_t){rows, columns, ui->matrix_row, ui->matrix_column};
}

static const char *array_cell_value(const calculator_ui_t *ui, const array_grid_t *grid,
                                    uint8_t row, uint8_t column)
{
    size_t index = (size_t)row * grid->columns + column;
    if (row >= grid->rows || column >= grid->columns ||
        index >= CALCULATOR_UI_MATRIX_CELL_COUNT || ui->matrix_snapshot[index][0] == '\0')
        return "0";
    return ui->matrix_snapshot[index];
}

static void render_array_grid(d991_lcd_t *lcd, const calculator_ui_t *ui,
                              const array_grid_t *grid, int16_t top,
                              const calculator_ui_font_provider_t *font)
{
    if (grid->rows == 0u || grid->columns == 0u) return;
    uint8_t rows = grid->rows;
    uint8_t columns = grid->columns;
    uint16_t cell_width = 42u;
    uint16_t widest = 0u;
    for (uint8_t row = 0u; row < rows; ++row) {
        for (uint8_t column = 0u; column < columns; ++column) {
            const char *value = array_cell_value(ui, grid, row, column);
            uint16_t digits = compact_text_width(value, font);
            if (digits > widest) widest = digits;
        }
    }
    if (widest + 2u > cell_width) cell_width = (uint16_t)(184u / columns);
    uint16_t width = (uint16_t)(columns * cell_width + 6u);
    int16_t left = (int16_t)(96 - width / 2u);
    if (left > 10) left = 10;
    if (left < 3) left = 3;
    draw_matrix_brackets(lcd, left - 3, top, width, (uint16_t)(rows * 12u));

    for (uint8_t row = 0u; row < rows; ++row) {
        for (uint8_t column = 0u; column < columns; ++column) {
            bool selected = row == grid->selected_row && column == grid->selected_column;
            char value[CALCULATOR_UI_MATRIX_CELL_CAPACITY];
            int16_t cell_x = (int16_t)(left + column * cell_width);
            int16_t cell_y = (int16_t)(top + row * 12u);
            (void)snprintf(value, sizeof(value), "%s",
                           array_cell_value(ui, grid, row, column));
            localize_decimal_point(ui, value);
            if (selected) d991_lcd_fill_rect(lcd, cell_x, cell_y, cell_width, 11u, true);
            draw_numeric_cell(lcd,calculator_ui_rect((int16_t)(cell_x+1),cell_y,
                (uint16_t)(cell_width-2u),11),value,font,!selected,false,false,true,NULL);
        }
    }
}

static void render_array(d991_lcd_t *lcd, const calculator_ui_t *ui,
                         const calculator_ui_font_provider_t *font, bool editable)
{
    const array_grid_t grid = array_grid(ui);
    const bool dense = grid.rows >= 4u;
    const uint8_t target = editable ? ui->matrix_target : ui->matrix_view_target;
    const char *prefix = ui->app == CALCULATOR_UI_APP_VECTOR ? "Vct" : "Mat";
    char title[8];
    char value[CALCULATOR_UI_MATRIX_CELL_CAPACITY];
    const char *text;
    if (target == CALCULATOR_UI_MATRIX_ANSWER_TARGET)
        (void)snprintf(title, sizeof(title), "%sAns=", prefix);
    else
        (void)snprintf(title, sizeof(title), "%s%c=", prefix, (char)('A' + target));

    draw_utf8(lcd, 2, dense ? 61 : 11, title, font, true, false);
    render_array_grid(lcd, ui, &grid, dense ? 1 : grid.rows == 3u ? 13 : 15, font);
    int16_t value_x = dense ? (int16_t)(6 + compact_text_width(title, font)) : 2;
    calculator_ui_rect_t value_area = calculator_ui_rect(value_x, 50,
                                                         (uint16_t)(190 - value_x), 13);
    if (editable && (ui->matrix_cell_input_dirty || ui->matrix_cell_input[0] == '\0')) {
        draw_numeric_cell_in_font(lcd, value_area, ui->matrix_cell_input, font, true,
            true, ui->cursor_visible, false, NULL, ui->large_formula_font ?
            CALCULATOR_UI_TEXT_FONT_FORMULA_LARGE : CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII);
        return;
    }
    text = array_cell_value(ui, &grid, grid.selected_row, grid.selected_column);
    (void)snprintf(value, sizeof(value), "%s", text);
    localize_decimal_point(ui, value);
    draw_large_numeric_value(lcd, value_area, value, font);
}

static bool advanced_render_has_operation(const calculator_ui_t *ui)
{
    return ui->app == CALCULATOR_UI_APP_VECTOR ||
           ui->app == CALCULATOR_UI_APP_STATISTICS ||
           ui->app == CALCULATOR_UI_APP_INEQUALITY ||
           ui->app == CALCULATOR_UI_APP_RATIO;
}

static const char *advanced_operation_label(const calculator_ui_t *ui)
{
    static const char *const vector[] = {
        "A+B", "A-B", "A.B", "A x B", "|A|", "unit(A)", "angle"
    };
    static const char *const statistics[] = {"单变量统计", "y=ax+b", "y=ax^2+bx+c", "y=a+b*ln(x)", "y=a*e^(bx)", "y=a*b^x", "y=a*x^b", "y=a+b/x", "双变量统计"};
    static const char *const inequality[] = {"<", "<=", ">", ">="};
    static const char *const ratio[] = {"A:B=X:D", "A:B=C:X"};
    const char *const *labels = NULL;
    uint8_t count = 0u;
    if (ui->app == CALCULATOR_UI_APP_VECTOR) {
        labels = vector;
        count = (uint8_t)(sizeof(vector) / sizeof(vector[0]));
    } else if (ui->app == CALCULATOR_UI_APP_STATISTICS) {
        labels = statistics;
        count = (uint8_t)(sizeof(statistics) / sizeof(statistics[0]));
    } else if (ui->app == CALCULATOR_UI_APP_INEQUALITY) {
        labels = inequality;
        count = (uint8_t)(sizeof(inequality) / sizeof(inequality[0]));
    } else if (ui->app == CALCULATOR_UI_APP_RATIO) {
        labels = ratio;
        count = (uint8_t)(sizeof(ratio) / sizeof(ratio[0]));
    }
    return labels != NULL && ui->advanced_operation < count ?
           labels[ui->advanced_operation] : "";
}

static const char *advanced_field_label(const calculator_ui_t *ui, uint8_t field)
{
    if (ui->app == CALCULATOR_UI_APP_VECTOR) return field == 0u ? "A" : field == 1u ? "B" : "op";
    if (ui->app == CALCULATOR_UI_APP_STATISTICS) return field == 0u ? "data" : field == 1u ? "freq" : field == 2u ? "predict x" : field == 3u ? "predict y" : "fit";
    if (ui->app == CALCULATOR_UI_APP_SPREADSHEET || ui->app == CALCULATOR_UI_APP_TABLE) {
        return field == 0u ? "f(x)" : field == 1u ? "g(x)" : field == 2u ? "start" : field == 3u ? "end" : "step";
    }
    if (ui->app == CALCULATOR_UI_APP_EQUATION) {
        if (ui->verify_enabled &&
            ui->table_tools_page == CALCULATOR_UI_EQ_VERIFY_SYSTEM_INPUT)
            return field == 3u ? "x" : field == 4u ? "y" : "";
        if (ui->verify_enabled &&
            ui->table_tools_page == CALCULATOR_UI_EQ_VERIFY_POLY_ROOTS)
            return field == 2u ? "x1" : field == 3u ? "x2" : "";
        if (ui->verify_enabled &&
            ui->table_tools_page == CALCULATOR_UI_EQ_VERIFY_POLY_EXTREMA)
            return field == 2u ? "x" : field == 3u ? "y" : "";
        if (ui->advanced_operation == 2u)
            return field == 0u ? "初始值" : "执行";
        if (ui->advanced_operation == 1u) return field == 0u ? "多项式" : "系数";
        return field == 0u ? "未知数" :
               field == 1u ? "式1" : field == 2u ? "式2" :
               field == 3u ? "式3" : "式4";
    }
    if (ui->app == CALCULATOR_UI_APP_INEQUALITY) return field == 0u ? "coeff" : "rel";
    if (ui->app == CALCULATOR_UI_APP_RATIO) return field == 0u ? "A" : field == 1u ? "B" : field == 2u ? "C" : field == 3u ? "D" : "mode";
    return "input";
}

static void render_solve_form(d991_lcd_t *lcd,const calculator_ui_t *ui,
    const calculator_ui_font_provider_t *font)
{
    font=calculator_ui_builtin_zh_font();
    calculator_ui_flow_t flow;calculator_ui_rect_t r;unsigned row;
    char line[80];
    calculator_ui_flow_init(&flow,calculator_ui_rect(2,0,188,63));
    if(calculator_ui_flow_take(&flow,12,1,&r))
        (void)calculator_ui_view_text(lcd,r,localized_text("求解方程"),font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,true,false);
    if(calculator_ui_flow_take(&flow,10,2,&r))
        draw_cell_text(lcd,r.x,calculator_ui_view_text_baseline(r,ui->expression,font,
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII),ui->expression,r.width,font,
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,true,false,CELL_OVERFLOW_PREFIX);
    for(row=0;row<2;++row) {
        unsigned field=ui->advanced_scroll+row;
        bool selected=field==ui->advanced_field;
        if(field>=ui->advanced_field_count||!calculator_ui_flow_take(&flow,14,2,&r))break;
        if(field==0)(void)snprintf(line,sizeof(line),"%c%s  %s",ui->equation_solve_variable,
            localized_text("初始值"),ui->advanced_fields[field]);
        else(void)snprintf(line,sizeof(line),"%s",localized_text("执行"));
        if(selected)d991_lcd_fill_rect(lcd,r.x,r.y,r.width,r.height,true);
        r.x+=2;r.width=(uint16_t)(r.width-4);
        draw_cell_text(lcd,r.x,calculator_ui_view_text_baseline(r,line,font,
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII),line,r.width,font,
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,!selected,false,CELL_OVERFLOW_TAIL);
    }
}

static void render_table_entry(d991_lcd_t *lcd, const calculator_ui_t *ui,
                               const calculator_ui_font_provider_t *font)
{
    uint8_t field = ui->advanced_field;
    if (field < 2u) {
        if (!render_table_formula(lcd, ui, font)) {
            draw_utf8_compact(lcd, 2, 16, field == 0u ? "f(x) =" : "g(x) =", font, true, false);
            draw_numeric_cell(lcd, calculator_ui_rect(39, 5, 151, 16),
                ui->advanced_fields[field], font, true, true, ui->cursor_visible, false, NULL);
        }
        if (ui->error)
            draw_utf8_compact(lcd, 2, 61, ui_message_text(ui), font, true, false);
        return;
    }
    static const char *const labels[] = {"开始值", "结束值", "步长"};
    static const char *const english[] = {"Start", "End", "Step"};
    draw_utf8_compact(lcd, 2, 11, localized_text("表格范围"), font, true, false);
    for (uint8_t index = 0u; index < 3u; ++index) {
        int16_t top = (int16_t)(15u + index * 15u);
        bool selected = field == index + 2u;
        if (selected) d991_lcd_fill_rect(lcd, 2, top, 188u, 14u, true);
        draw_utf8_compact(lcd, 5, (int16_t)(top + 11),
            render_english ? english[index] : labels[index], font, !selected, false);
        draw_numeric_cell_in_font(lcd, calculator_ui_rect(55, top, 131, 14),
            ui->advanced_fields[index + 2u], font, !selected,
            selected && ui->table_range_value_editing, ui->cursor_visible, true, NULL,
            ui->large_formula_font ? CALCULATOR_UI_TEXT_FONT_FORMULA_LARGE :
                                     CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII);
    }
    if (ui->error) draw_utf8(lcd, 2, 62, ui_message_text(ui), font, true, true);
}

static void render_advanced(d991_lcd_t *lcd, const calculator_ui_t *ui,
                            const calculator_ui_font_provider_t *font)
{
    uint8_t row;
    char line[80];
    bool equation_verify = ui->verify_enabled &&
        ui->app == CALCULATOR_UI_APP_EQUATION;
    const char *title = ui->verify_enabled &&
        ui->app == CALCULATOR_UI_APP_EQUATION ? "方程运算验证" :
        ui->app == CALCULATOR_UI_APP_EQUATION &&
        ui->advanced_operation == 2u ? "求解方程" :
        localized_app_name((calculator_ui_t *)ui, ui->app);
    formula_mixed_text = false;
    if(ui->app==CALCULATOR_UI_APP_EQUATION&&ui->advanced_operation==2u&&
       !ui->verify_enabled&&!ui->advanced_result_valid&&!ui->error) {
        render_solve_form(lcd,ui,font);return;
    }
    draw_cell_text(lcd, 2, 11, title, 186u, font,
                   CALCULATOR_UI_TEXT_FONT_AUTO, true, false,
                   CELL_OVERFLOW_PREFIX);
    if (ui->app == CALCULATOR_UI_APP_EQUATION &&
        ui->advanced_operation == 2u) {
        /* The equation shares the title row (compact, right-aligned): five
           12 px blocks plus gaps do not fit, and the bottom row stays free for
           the key hint. */
        formula_mixed_text = false;
        draw_utf8_compact(lcd,
                          (int16_t)(189 - compact_text_width(ui->expression, font)),
                          11, ui->expression, font, true, false);
        formula_mixed_text = true;
    } else {
        (void)snprintf(line, sizeof(line), "%u/%u",
            (unsigned)(ui->advanced_field + 1u),
            (unsigned)ui->advanced_field_count);
        /* Compact font, right-anchored: the large mixed digits ran to the edge. */
        formula_mixed_text = false;
        draw_utf8_compact(lcd, (int16_t)(189 - compact_text_width(line, font)),
                          11, line, font, true, false);
        formula_mixed_text = false;
    }
    /* The solve page keeps its expression line under the two field bands, so it
       shows two bands as well; every other page draws the full window. */
    bool solve_page = ui->app == CALCULATOR_UI_APP_EQUATION &&
                      ui->advanced_operation == 2u;
    /* A result panel owns rows 50..62, so while one is shown only two bands are
       drawn; the scroll window still covers three fields, and editing clears the
       result so the third band comes back. */
    uint8_t visible_rows = (ui->advanced_result_valid || ui->error || solve_page) ?
                           2u : CALCULATOR_UI_ADVANCED_ROWS;
    int16_t list_start = solve_page ? 13 : 14;
    for (row = 0u; row < visible_rows; ++row) {
        uint8_t field = (uint8_t)(ui->advanced_scroll + row);
        /* 12 px pitch with a 12 px band left the rows touching; the shared list
           pitch needs 16 px, so the visible window is three fields. */
        int16_t top = list_row_top(list_start, row, "执行", font,
                                   CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII);
        uint8_t band = list_row_band_height("执行", font,
                                            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII);
        int16_t baseline = list_row_baseline(top, band, "执行", font,
                                             CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII);
        bool selected;
        if (field >= ui->advanced_field_count) break;
        selected = field == ui->advanced_field;
        d991_lcd_fill_rect(lcd, 0, top, 192u, band, selected);
        if (ui->app == CALCULATOR_UI_APP_EQUATION &&
            ui->advanced_operation == 2u && field == 0u) {
            (void)snprintf(line, sizeof(line), "%c%s  %s",
                ui->equation_solve_variable, localized_text("初始值"),
                ui->advanced_fields[field]);
        } else if (ui->app == CALCULATOR_UI_APP_EQUATION &&
                   ui->advanced_operation == 2u) {
            (void)snprintf(line, sizeof(line), "执行");
        } else if (advanced_render_has_operation(ui) &&
            field + 1u == ui->advanced_field_count) {
            (void)snprintf(line, sizeof(line), "%s  %s", advanced_field_label(ui, field),
                           advanced_operation_label(ui));
        } else {
            (void)snprintf(line, sizeof(line), "%s  %s", advanced_field_label(ui, field),
                           ui->advanced_fields[field]);
        }
        draw_cell_text(lcd, 3, baseline, line, 186u, font,
                       CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,
                       !selected, false,
                       selected ? CELL_OVERFLOW_TAIL : CELL_OVERFLOW_PREFIX);
    }
    if (ui->error) {
        draw_utf8(lcd, 2, 57, ui->message[0] == '\0' ? "error" : ui_message_text(ui),
                  font, true, false);
    } else if (ui->advanced_result_valid) {
        const char *separator = strchr(ui->advanced_result, '\n');
        if (separator != NULL) {
            char first[80];
            size_t length = (size_t)(separator - ui->advanced_result);
            if (length >= sizeof(first)) length = sizeof(first) - 1u;
            memcpy(first, ui->advanced_result, length);
            first[length] = '\0';
            /* Two 12 px Han lines need baselines 50 and 62 to stay inside the
               panel without touching; 52/63 lost the second line entirely. */
            draw_utf8(lcd, 2, 50, first, font, true, false);
            draw_utf8(lcd, 2, 62, separator + 1, font, true, false);
        } else {
            draw_utf8(lcd, 2, 57, ui->advanced_result, font, true, false);
        }
    } else if (solve_page) {
        draw_utf8(lcd, 2, 62, "↑↓选择  =确认", font, true, false);
    } else if (!equation_verify && ui->advanced_field_count <= 3u) {
        draw_utf8(lcd, 2, 62, "up/down field  = run", font, true, false);
    }
    formula_mixed_text = false;
}

/*
 * The menu artwork on the original ClassWiz is a small, fixed LCD bitmap.
 * Keeping the artwork as rows of pixels (rather than composing text glyphs
 * and anti-aliased-looking lines) keeps the PC preview and GD32 firmware
 * identical.  A '#' is a foreground LCD dot; spaces are left untouched so
 * the selected-cell inversion remains visible behind the icon.
 */
static void draw_icon_bitmap(d991_lcd_t *lcd, int16_t x, int16_t y,
                             const char *const *rows, uint8_t height,
                             bool black)
{
    uint8_t row;
    for (row = 0u; row < height; ++row) {
        const char *p = rows[row];
        uint8_t column = 0u;
        while (*p != '\0') {
            if (*p == '#' && column < 24u) {
                pixel(lcd, (int16_t)(x + column), (int16_t)(y + row), black);
            }
            ++column;
            ++p;
        }
    }
}

static void render_equation_solve_target(
    d991_lcd_t *lcd, const calculator_ui_t *ui,
    const calculator_ui_font_provider_t *font)
{
    size_t count = strlen(ui->equation_solve_variables);
    size_t index;
    draw_utf8(lcd, 2, 12, "选择目标变量", font, true, false);
    d991_lcd_draw_line(lcd, 0, 20, 191, 20, true);
    for (index = 0u; index < count; ++index) {
        int16_t x = (int16_t)(18u + (index % 3u) * 58u);
        int16_t y = (int16_t)(29u + (index / 3u) * 13u);
        char label[3] = {ui->equation_solve_variables[index], '\0', '\0'};
        bool selected = index == ui->equation_solve_variable_index;
        d991_lcd_fill_rect(lcd, (int16_t)(x - 7), (int16_t)(y - 11),
                           43u, 14u, selected);
        draw_utf8(lcd, x, y, label, font, !selected, false);
    }
    draw_utf8(lcd, 2, 62, "方向选择  =确定  AC返回", font, true, false);
}

static void draw_packed_icon(d991_lcd_t *lcd, int16_t x, int16_t y,
                             const uint8_t *pixels, uint8_t width,
                             uint8_t height, uint8_t stride, bool black)
{
    uint8_t row;
    uint8_t column;
    if (pixels == NULL || width == 0u || height == 0u || stride == 0u) return;
    for (row = 0u; row < height; ++row) {
        for (column = 0u; column < width; ++column) {
            bool source_black =
                (pixels[(size_t)row * stride + (column >> 3u)] &
                 (uint8_t)(0x80u >> (column & 7u))) != 0u;
            /* Extension icon bitmaps are masks: zero pixels are transparent
               so the tile background remains visible below the icon. */
            if (source_black) {
                pixel(lcd, (int16_t)(x + column), (int16_t)(y + row), black);
            }
        }
    }
}

/* Position the visible mask, rather than its file rectangle.  The supplied
   artwork has intentionally different crops; centering the set-pixel mass
   keeps sparse/asymmetric glyphs optically aligned in the common tile. */
static void draw_centered_packed_icon(d991_lcd_t *lcd, int16_t tile_x,
                                      int16_t tile_y, const uint8_t *pixels,
                                      uint8_t width, uint8_t height,
                                      uint8_t stride, bool black)
{
    uint8_t row;
    uint8_t column;
    uint8_t min_x = width;
    uint8_t min_y = height;
    uint8_t max_x = 0u;
    uint8_t max_y = 0u;
    uint32_t count = 0u;
    uint32_t sum_x = 0u;
    uint32_t sum_y = 0u;
    int16_t draw_x;
    int16_t draw_y;
    if (pixels == NULL || width == 0u || height == 0u || stride == 0u ||
        stride > 6u || (size_t)stride * height > 192u) return;
    for (row = 0u; row < height; ++row) {
        for (column = 0u; column < width; ++column) {
            if ((pixels[(size_t)row * stride + (column >> 3u)] &
                 (uint8_t)(0x80u >> (column & 7u))) == 0u) continue;
            if (column < min_x) min_x = column;
            if (column > max_x) max_x = column;
            if (row < min_y) min_y = row;
            if (row > max_y) max_y = row;
            sum_x += column;
            sum_y += row;
            ++count;
        }
    }
    if (count == 0u) return;
    /* A one-pixel downward optical bias leaves room for the lower-right
       sequence while matching the visual center of the reference tiles. */
    draw_x = (int16_t)(tile_x + 23 - (int16_t)(sum_x / count) - 1);
    draw_y = (int16_t)(tile_y + 10 - (int16_t)(sum_y / count));
    if (draw_x + (int16_t)max_x - (int16_t)min_x >= tile_x + 46) {
        draw_x = (int16_t)(tile_x + 45 - max_x);
    }
    if (draw_x + (int16_t)min_x < tile_x) draw_x = (int16_t)(tile_x - min_x);
    if (draw_y + (int16_t)max_y - (int16_t)min_y >= tile_y + 22) {
        draw_y = (int16_t)(tile_y + 21 - max_y);
    }
    if (draw_y + (int16_t)min_y < tile_y) draw_y = (int16_t)(tile_y - min_y);
    draw_packed_icon(lcd, draw_x, draw_y, pixels, width, height, stride,
                     black);
}

static void draw_extension_menu_background(d991_lcd_t *lcd,
                                           int16_t x, int16_t y,
                                           bool selected)
{
    const calculator_extension_menu_background_t *background =
        &calculator_extension_menu_backgrounds[selected ? 0u : 1u];
    draw_packed_icon(lcd, x, y, background->pixels, background->width,
                     background->height, background->stride, true);
}

static void draw_app_icon(d991_lcd_t *lcd, uint32_t app, int16_t x, int16_t y,
                          const calculator_ui_font_provider_t *font, bool black)
{
    static const char *const extension[] = {
        "......................", ".#####..................", "#.....#.................",
        "#.....#..+.............", "#.....#.................", ".#####..................",
        "......................", "......................", "......................",
        "......................", "......................", "......................",
        "......................", "......................", "......................",
        "......................", "......................"
    };
    static const char *const inequality[] = {
        "......................", "..#####...............", ".#....................",
        "..####................", "......#...............", "..#####...............",
        "......................", "......................", "......................",
        "......................", "......................", "......................",
        "......................", "......................", "......................",
        "......................", "......................"
    };
    static const char *const ratio[] = {
        "......................", "..###.....###.........", ".#...#...#...#........",
        ".#...#...#...#........", "..###.....###.........", "......:...............",
        "......................", "......................", "......................",
        "......................", "......................", "......................",
        "......................", "......................", "......................",
        "......................", "......................"
    };
    const char *const *bitmap = app == CALCULATOR_UI_APP_INEQUALITY ? inequality :
                                app == CALCULATOR_UI_APP_RATIO ? ratio : extension;
    (void)font;
    draw_icon_bitmap(lcd, x, y, bitmap, 17u, black);
}

static void draw_extension_app_icon(d991_lcd_t *lcd,
                                    const calculator_ui_t *ui,
                                    uint32_t extension_index,
                                    int16_t x, int16_t y,
                                    const calculator_ui_font_provider_t *font,
                                    bool black)
{
    uint8_t pixels[192u];
    uint8_t width = 0u;
    uint8_t height = 0u;
    uint8_t stride = 0u;
    (void)font;
    if (ui != NULL && ui->extension_icon != NULL &&
        ui->extension_icon(ui->extension_icon_context, extension_index,
                           pixels, sizeof(pixels), &width, &height, &stride)) {
        if (width == 0u || height == 0u) return;
        if (width <= 48u && height <= 23u && stride <= 6u &&
            (size_t)stride * height <= sizeof(pixels)) {
            draw_centered_packed_icon(lcd, x, y, pixels, width, height, stride,
                                      black);
            return;
        }
    }
    draw_app_icon(lcd, extension_index, x, y, font, black);
}

static uint8_t format_menu_number(uint32_t item, char number[12])
{
    static const char digits[] = "0123456789ABCDEF";
    char reverse[8];
    uint32_t value = item + 1u;
    uint8_t count = 0u;
    uint8_t index;
    do { reverse[count++] = digits[value & 0x0fu]; value >>= 4u; }
    while (value != 0u && count < sizeof(reverse));
    for (index = 0u; index < count; ++index) number[index] = reverse[count - index - 1u];
    number[count] = '\0';
    return count;
}

static void render_menu(d991_lcd_t *lcd, const calculator_ui_t *ui,
                        const calculator_ui_font_provider_t *font)
{
    /* The launcher uses an overlapping two-row window. Moving down advances
       one row (four entries), preserving the previous row as context. */
    /* The launcher window is tracked in ui->menu_page and only moves once
       the cursor leaves the displayed two-row window (menu_keep_visible);
       re-apply the tail clamp here in case app_count changed since. */
    uint32_t page = ui->menu_page;
    uint32_t first = page * 4u;
    const uint32_t item_count = CALCULATOR_UI_BUILTIN_APP_COUNT;
    if (item_count > 8u && first + 8u > item_count) {
        /* Keep row alignment so the final window starts on a new row. */
        first = ((item_count - 1u) / 4u - 1u) * 4u;
        page = first / 4u;
    }
    uint8_t slot;
    for (slot = 0u; slot < 8u; ++slot) {
        uint32_t item = first + slot;
        int16_t cell_x = (int16_t)((slot % 4u) * 48u);
        int16_t cell_y = (int16_t)((slot / 4u) * MENU_TILE_HEIGHT);
        bool selected = item == ui->menu_index;
        char number[12];
        int16_t number_x, number_top, number_bottom, number_baseline;
        calculator_ui_text_font_t number_font = formula_mixed_text ?
            CALCULATOR_UI_TEXT_FONT_MIXED : CALCULATOR_UI_TEXT_FONT_AUTO;
        if (item >= item_count) {
            continue;
        }
        (void)format_menu_number(item, number);
        /* Every tile uses the supplied background first.  Built-in and
           extension icons are then composited from white-pixel masks. */
        draw_extension_menu_background(lcd, cell_x, cell_y, selected);
        if (item < CALCULATOR_EXTENSION_MENU_ICON_COUNT - 1u) {
            const calculator_extension_menu_icon_t *icon =
                &calculator_extension_menu_icons[item];
            draw_centered_packed_icon(lcd, (int16_t)(cell_x - 2), cell_y,
                                      icon->pixels,
                                      icon->width, icon->height, icon->stride,
                                      !selected);
        } else if (item < CALCULATOR_UI_BUILTIN_APP_COUNT) {
            draw_app_icon(lcd, item, (int16_t)(cell_x - 2), cell_y, font,
                          !selected);
        } else {
            draw_extension_app_icon(lcd, ui,
                                    item - CALCULATOR_UI_BUILTIN_APP_COUNT,
                                    (int16_t)(cell_x - 2), cell_y, font,
                                    !selected);
        }
        /* Keep the serial one physical LCD pixel inside the supplied notch;
           the glyph itself remains an integer-pixel bitmap. */
        number_x = (int16_t)(cell_x + 45 - font_text_width(number, font));
        if (number_x < cell_x + 2) number_x = (int16_t)(cell_x + 2);
        /* The supplied background reserves its lower-right notch for the
           sequence: selected artwork has a light notch, unselected artwork
           has a dark notch, so the number follows the selected polarity.
           Sit the glyph ink one row above the tile's last row: the notch has
           a border row, and a number whose ink touches it reads as hanging
           out of the tile.  The baseline is derived from the measured ink
           extent instead of a fixed offset so a font change cannot push the
           digit out again. */
        number_baseline = (int16_t)(cell_y + (int16_t)MENU_TILE_HEIGHT - MENU_NUMBER_INSET);
        if (calculator_ui_text_vertical_bounds(number, font, number_font,
                                               &number_top, &number_bottom)) {
            number_baseline = (int16_t)(number_baseline - number_bottom);
        }
        draw_utf8(lcd, number_x, number_baseline, number, font, selected, false);
    }
    {
        char number[13];
        uint8_t number_length = format_menu_number(ui->menu_index, number);
        int16_t name_x;
        number[number_length] = ':';
        number[number_length + 1u] = '\0';
        formula_mixed_text = true;
        draw_utf8(lcd, 3, 56, number, font, true, false);
        name_x = (int16_t)(3 + font_text_width(number, font) + 2u);
        draw_cell_text(lcd, name_x, render_english ? 56 : 57,
                       localized_app_name((calculator_ui_t *)ui, ui->menu_index),
                       (uint16_t)(189 - name_x), font,
                       CALCULATOR_UI_TEXT_FONT_MIXED, true, false,
                       CELL_OVERFLOW_PREFIX);
        formula_mixed_text = false;
    }
    if (page == 0u) {
        d991_lcd_draw_line(lcd, 94, 47, 97, 50, true);
        d991_lcd_draw_line(lcd, 97, 50, 100, 47, true);
    } else {
        d991_lcd_draw_line(lcd, 94, 61, 97, 58, true);
        d991_lcd_draw_line(lcd, 97, 58, 100, 61, true);
    }
}

static void render_d991_tools(d991_lcd_t *lcd, const calculator_ui_t *ui,
                              const calculator_ui_font_provider_t *font)
{
    static const char *const tools[] = {"存储管理", "频率设置", "性能测试"};
    uint8_t row;
    const unsigned count = sizeof(tools) / sizeof(tools[0]);
    d991_lcd_fill_rect(lcd, 0, 0, 192u, 64u, false);
    if (ui->benchmark_state != 0u) {
        draw_utf8(lcd, 2, 11, "性能测试", font, true, false);
        if (ui->benchmark_state == 3u) {
            static const char *const scenes[] = {"静置", "交互", "计算"};
            for (row = 0; row < 3; ++row) {
                char line[40];
                snprintf(line, sizeof(line), "%s %uMHz %lums %lu", localized_text(scenes[row]),
                    (unsigned)ui->benchmark_mhz[row], (unsigned long)ui->benchmark_ms[row],
                    (unsigned long)((1000u * ui->benchmark_ms[0]) / ui->benchmark_ms[row]));
                draw_utf8(lcd, 2, (int16_t)(24 + 12 * row), line, font, true, false);
            }
            draw_utf8(lcd, 2, 62, "=重测  AC返回", font, true, false);
        } else {
            const char *status = ui->benchmark_state == 2u ? "测试中..." :
                                 ui->benchmark_state == 4u ? "测试失败  =重测" : "=开始  AC返回";
            draw_utf8(lcd, 2, 33, status, font, true, false);
        }
        return;
    }
    draw_utf8(lcd, 2, 12, "D991设备工具", font, true, false);
    d991_lcd_draw_line(lcd, 0, 17, 191, 17, true);
    for (row = 0u; row < count; ++row) {
        int16_t y = (int16_t)(15u + row * 16u);
        bool selected = row == calculator_ui_d991_tool_index(ui);
        char line[24];
        format_numbered_label(line, sizeof(line), (unsigned)row + 1u,
                              tools[row]);
        draw_list_row(lcd, 0, y, 191u, 3, line, font,
                      CALCULATOR_UI_TEXT_FONT_AUTO, selected);
    }
    /* The third row ends at 56; the previous bottom hint started at 51 and
       would have covered it, so the page relies on the shared list keys. */
}

static void render_setup(d991_lcd_t *lcd, const calculator_ui_t *ui,
                         const calculator_ui_font_provider_t *font)
{
    static const char *const labels[] = {
        "输入/输出", "角度单位", "显示格式", "工程符号",
        "分数结果", "数字分隔", "对比度", "自动关机",
        "存储管理", "频率", "小数点显示", "复位", "多行字体", "语言",
        "复数结果", "数学字体", "设备工具"
    };
    uint8_t items = calculator_ui_setup_item_count(ui);
    uint8_t first_item = ui->setup_scroll;
    uint8_t row;
    uint8_t thumb_y = items <= 4u ? 5u :
                      (uint8_t)(5u + (uint16_t)first_item * 34u /
                                      (items - 4u));
    formula_mixed_text = true;
    for (row = 0u; row < 4u; ++row) {
        uint8_t item = (uint8_t)(first_item + row);
        /* Full-height list: four 14 px bands on the 16 px list pitch fill the
           screen with two blank rows between bands. */
        int16_t y = list_row_top(0, row, labels[0], font,
                                 CALCULATOR_UI_TEXT_FONT_AUTO);
        uint8_t band = list_row_band_height(labels[0], font,
                                            CALCULATOR_UI_TEXT_FONT_AUTO);
        int16_t baseline = list_row_baseline(y, band, labels[0], font,
                                             CALCULATOR_UI_TEXT_FONT_AUTO);
        char number[5];
        bool selected;
        if (item >= items) {
            break;
        }
        selected = item == ui->setup_index;
        (void)snprintf(number, sizeof(number), "%u:", (unsigned)(item + 1u));
        d991_lcd_fill_rect(lcd, 0, y, 186u, band, selected);
        draw_utf8(lcd, 2, baseline, number, font, !selected, false);
        /* Large mixed-mode digits make "N:" wider than the old fixed 14 px;
           place the label just past the measured prefix instead. */
        draw_utf8(lcd, (int16_t)(2 + font_text_width(number, font) + 4),
                  baseline,
                  labels[calculator_ui_setup_setting_index(ui, item)],
                  font, !selected, false);
    }
    d991_lcd_draw_line(lcd, 190, 4, 190, 58, true);
    d991_lcd_fill_rect(lcd, 188, thumb_y, 4u, 19u, true);
    formula_mixed_text = false;
}

static void render_setup_root(d991_lcd_t *lcd, const calculator_ui_t *ui,
                              const calculator_ui_font_provider_t *font)
{
    static const char *const labels[] = {"计算设置", "系统设置", "复位"};
    bool previous_mixed = formula_mixed_text;
    uint8_t row;
    if (render_english) formula_mixed_text = false;
    d991_lcd_fill_rect(lcd, 0, 0, 192u, 64u, false);
    draw_utf8(lcd, 2, 12, "设置", font, true, false);
    d991_lcd_draw_line(lcd, 0, 17, 191, 17, true);
    for (row = 0u; row < 3u; ++row) {
        int16_t y = (int16_t)(16u + row * 16u);
        uint8_t row_height = list_row_band_height(labels[row], font,
                                                  CALCULATOR_UI_TEXT_FONT_AUTO);
        bool selected = row == ui->setup_root_index;
        char number[4];
        int16_t baseline;
        (void)snprintf(number, sizeof(number), "%u", (unsigned)(row + 1u));
        d991_lcd_fill_rect(lcd, 0, y, 191u, row_height, selected);
        baseline = list_row_baseline(y, row_height, labels[row], font,
                                     CALCULATOR_UI_TEXT_FONT_AUTO);
        draw_utf8(lcd, 3, baseline, number, font, !selected, false);
        draw_utf8(lcd, 18, baseline, labels[row], font, !selected, false);
    }
    /* No bottom hint line: the third 13 px band reaches row 56 and a 12 px
       Han hint would start at 51, covering it.  The keys match every other
       list page, which no longer prints the redundant hint either. */
    formula_mixed_text = previous_mixed;
}

static void render_setup_detail(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                const calculator_ui_font_provider_t *font)
{
    static const char *const labels[] = {
        "输入/输出", "角度单位", "显示格式", "工程符号",
        "分数结果", "数字分隔", "对比度", "自动关机",
        "存储管理", "频率", "小数点显示", "复位", "多行字体", "语言",
        "复数结果", "数学字体", "设备工具"
    };
    const char *value = "---";
    char text[32];
    if (ui->setup_index >= calculator_ui_setup_item_count(ui)) {
        return;
    }
    uint8_t setting = calculator_ui_setup_setting_index(ui, ui->setup_index);
    if (ui->setup_group == CALCULATOR_UI_SETUP_GROUP_CALC && setting <= 3u) {
        static const char *const output[] = {"1 数学输入/数学输出", "2 数学输入/小数输出",
            "3 线性输入/线性输出", "4 线性输入/小数输出"};
        static const char *const angles[] = {"1 度(D)", "2 弧度(R)", "3 百分度(G)"};
        static const char *const formats[] = {"1 位数 (Fix)", "2 科学 (Sci)", "3 常规 (Norm)"};
        static const char *const norms[] = {"1 Norm 1", "2 Norm 2"};
        static const char *const engineering[] = {"1 开", "2 关"};
        if (setting == 2u && (ui->storage_index == 1u || ui->storage_index == 2u)) {
            draw_utf8_compact(lcd, 2, 11, ui->storage_index == 1u ? "Fix" : "Sci", font, true, false);
            draw_utf8_compact(lcd, 2, 34, "选择位数 0-9", font, true, false);
        } else if (setting == 0u) render_tool_rows(lcd, font, labels[setting], "", output, 4);
        else if (setting == 1u) render_tool_rows(lcd, font, labels[setting], "", angles, 3);
        else if (setting == 2u && ui->storage_index == 3u)
            render_tool_rows(lcd, font, "Norm", "", norms, 2);
        else if (setting == 2u) render_tool_rows(lcd, font, labels[setting], "", formats, 3);
        else render_tool_rows(lcd, font, labels[setting], "", engineering, 2);
        return;
    }
    draw_utf8(lcd, 2, 12, labels[setting], font, true, false);
    const int16_t separator = setting == CALCULATOR_UI_SETUP_FREQUENCY_INDEX ? 13 : 18;
    d991_lcd_draw_line(lcd, 0, separator, 191, separator, true);
    if (setting == CALCULATOR_UI_SETUP_FREQUENCY_INDEX) {
        static const char *const scene[] = {"交互:", "计算:", "静置:"};
        const uint8_t rates[] = {ui->idle_frequency_mhz, ui->compute_frequency_mhz,
                                 ui->quiet_frequency_mhz};
        for (unsigned i = 0; i < 3; ++i) {
            const int16_t y = (int16_t)(14 + 12 * i);
            const bool selected = ui->frequency_field == i;
            const bool editing = selected && ui->frequency_editing;
            const char *name = localized_text(scene[i]);
            d991_lcd_fill_rect(lcd,0,y,192,12,selected);
            (void)calculator_ui_view_text(lcd,calculator_ui_rect(2,y,91,12),name,font,
                CALCULATOR_UI_TEXT_FONT_AUTO,!selected,false);
            if (!editing) snprintf(text,sizeof(text),"%u",(unsigned)rates[i]);
            draw_numeric_cell(lcd,calculator_ui_rect(95,y,60,12),
                editing ? ui->frequency_input : text,font,!selected,editing,
                editing && ui->cursor_visible,false,NULL);
            (void)calculator_ui_view_text(lcd,calculator_ui_rect(160,y,29,12),
                "MHz",font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,!selected,false);
        }
        draw_utf8(lcd, 2, 62, "AC返回 =确定", font, true, false);
        return;
    }
    if (setting == CALCULATOR_UI_SETUP_LANGUAGE_INDEX) {
        const char *const choices[] = {
            "English", render_english ? "Chinese" : "中文"
        };
        uint8_t choice;
        for (choice = 0u; choice < 2u; ++choice) {
            /* Two bands on the shared 16 px list pitch: bands at 18 and 34 end
               on row 47, so the 50..62 hint keeps two blank rows below it. */
            int16_t top = list_row_top(18, choice, choices[0], font,
                                       CALCULATOR_UI_TEXT_FONT_AUTO);
            uint8_t band = list_row_band_height(choices[0], font,
                                                CALCULATOR_UI_TEXT_FONT_AUTO);
            int16_t baseline = list_row_baseline(top, band, choices[0], font,
                                                 CALCULATOR_UI_TEXT_FONT_AUTO);
            bool selected = choice == ui->storage_index;
            char line[20];
            format_numbered_label(line, sizeof(line),
                                  (unsigned)choice + 1u, choices[choice]);
            d991_lcd_fill_rect(lcd, 0, top, 191u, band, selected);
            draw_utf8(lcd, 4, baseline, line, font, !selected, false);
        }
        draw_utf8(lcd, 2, 62, "AC返回 =确定", font, true, false);
        return;
    }
    if (setting == CALCULATOR_UI_SETUP_COMPLEX_RESULT_INDEX) {
        static const char *const choices[] = {"a+bi", "r∠θ"};
        uint8_t choice;
        for (choice = 0u; choice < 2u; ++choice) {
            /* Two bands on the shared 16 px list pitch: bands at 18 and 34 end
               on row 47, so the 50..62 hint keeps two blank rows below it. */
            int16_t top = list_row_top(18, choice, choices[0], font,
                                       CALCULATOR_UI_TEXT_FONT_AUTO);
            uint8_t band = list_row_band_height(choices[0], font,
                                                CALCULATOR_UI_TEXT_FONT_AUTO);
            int16_t baseline = list_row_baseline(top, band, choices[0], font,
                                                 CALCULATOR_UI_TEXT_FONT_AUTO);
            bool selected = choice == ui->storage_index;
            char line[12];
            format_numbered_label(line, sizeof(line),
                                  (unsigned)choice + 1u, choices[choice]);
            d991_lcd_fill_rect(lcd, 0, top, 191u, band, selected);
            draw_utf8(lcd, 4, baseline, line, font, !selected, false);
        }
        draw_utf8(lcd, 2, 62, "AC返回 =确定", font, true, false);
        return;
    }
    switch (setting) {
    case 0u:
        value = ui->output == CALCULATOR_UI_OUTPUT_MATH ? "数学输入/数学输出" :
                ui->output == CALCULATOR_UI_OUTPUT_LINEAR ? "线性输入/线性输出" :
                ui->output == CALCULATOR_UI_OUTPUT_MATH_DECIMAL ? "数学输入/小数输出" : "线性输入/小数输出";
        break;
    case 1u:
        value = ui->angle == CALCULATOR_UI_ANGLE_DEG ? "度(D)" :
                ui->angle == CALCULATOR_UI_ANGLE_RAD ? "弧度(R)" : "百分度(G)";
        break;
    case 2u:
        calculator_ui_number_format_label(ui, text, sizeof(text));
        value = text;
        break;
    case 3u:
        value = ui->engineering_symbols ? "开" : "关";
        break;
    case 4u:
        value = ui->fraction_format ? "带分数" : "假分数";
        break;
    case 5u:
        value = ui->digit_separator ? "开" : "关";
        break;
    case CALCULATOR_UI_SETUP_DECIMAL_POINT_INDEX:
        value = ui->decimal_comma ? "逗点 (,)" : "句点 (.)";
        break;
    case CALCULATOR_UI_SETUP_CONTRAST_INDEX:
        (void)snprintf(text, sizeof(text), "%u", (unsigned)ui->contrast);
        value = text;
        break;
    case CALCULATOR_UI_SETUP_MULTILINE_FONT_INDEX:
        value = ui->small_multiline_font ? "小字体(最多6行)" : "普通字体(最多4行)";
        break;
    case CALCULATOR_UI_SETUP_FORMULA_FONT_INDEX:
        draw_utf8(lcd, 2, 35, ui->large_formula_font ? "大字" : "标准", font, true, false);
        draw_utf8(lcd, 2, 55, render_english ? "1 Standard  2 Large" : "1 标准  2 大字",
                  font, true, false);
        return;
    default:
        break;
    }
    draw_utf8(lcd, 2, 35, value, font, true, false);
    draw_utf8(lcd, 2, 55, "AC返回 =确定", font, true, false);
}

static void render_storage(d991_lcd_t *lcd, const calculator_ui_t *ui,
                           const calculator_ui_font_provider_t *font)
{
    static const char *const actions[3] = {
        "计算数据 清除", "全部数据 清除", "返回"
    };
    static const char *const calc_state[2] = {"计算数据:无", "计算数据:有"};
    const char *status = ui->storage_message[0] != '\0' ? ui->storage_message :
                         (ui->storage_present ? "内置Flash:正常" : "存储不可用");
    uint8_t index;
    draw_cell_text(lcd, 2, 12, status, 188u, font,
                   CALCULATOR_UI_TEXT_FONT_AUTO, true, false,
                   CELL_OVERFLOW_PREFIX);
    draw_utf8(lcd, 2, 27, calc_state[ui->storage_calculator_data ? 1u : 0u],
              font, true, false);
    index = ui->storage_index < 3u ? ui->storage_index : 2u;
    d991_lcd_fill_rect(lcd, 0, 44, 192u, 16u, index == 2u ? false : true);
    draw_utf8(lcd, 2, 57, ui->storage_confirm ? "再次按=确认" : actions[index],
              font, index == 2u, false);
}

static void render_reset(d991_lcd_t *lcd, const calculator_ui_t *ui,
                         const calculator_ui_font_provider_t *font)
{
    static const char *const options[3] = {
        "设置 & 数据", "变量存储器", "全部初始化"
    };
    uint8_t index = ui->storage_index < 3u ? ui->storage_index : 0u;
    uint8_t row;
    draw_utf8(lcd, 2, 12, "复位", font, true, false);
    d991_lcd_draw_line(lcd, 0, 17, 191, 17, true);
    if (ui->storage_confirm) {
        d991_lcd_fill_rect(lcd, 0, 23, 191u, 14u, true);
        draw_utf8(lcd, 3, 35, options[index], font, false, false);
        draw_utf8(lcd, 2, 61, "再次按=确认  AC取消", font, true, false);
    } else {
        for (row = 0u; row < 3u; ++row) {
            /* Was a 13 px pitch with a 14 px band: consecutive bands overlapped
               by one row.  The shared list pitch keeps two blank rows. */
            int16_t top = list_row_top(17, row, options[0], font,
                                       CALCULATOR_UI_TEXT_FONT_AUTO);
            uint8_t band = list_row_band_height(options[0], font,
                                                CALCULATOR_UI_TEXT_FONT_AUTO);
            int16_t baseline = list_row_baseline(top, band, options[0], font,
                                                 CALCULATOR_UI_TEXT_FONT_AUTO);
            bool selected = row == index;
            d991_lcd_fill_rect(lcd, 0, top, 191u, band, selected);
            draw_utf8(lcd, 3, baseline, options[row], font, !selected, false);
        }
    }
}

typedef calculator_ui_document_metrics_t layout_size_t;

static uint16_t maximum_width(uint16_t first, uint16_t second)
{
    return first > second ? first : second;
}

static calculator_ui_text_font_t formula_text_font_mode(void)
{
    if (formula_script_font)
        return CALCULATOR_UI_TEXT_FONT_SCRIPT;
    if (formula_compact_override)
        return CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII;
    if (formula_large_font)
        return CALCULATOR_UI_TEXT_FONT_FORMULA_LARGE;
    return formula_mixed_text ? CALCULATOR_UI_TEXT_FONT_MIXED :
                                CALCULATOR_UI_TEXT_FONT_AUTO;
}

static layout_size_t measure_layout(const calculator_ui_layout_node_t *node,
                                    const calculator_ui_font_provider_t *font)
{
    layout_size_t size = {0};
    calculator_ui_text_font_t text_font = formula_text_font_mode();
    (void)calculator_ui_document_measure(node, font, text_font, &size);
    return size;
}

static bool layout_contains_non_ascii(const calculator_ui_layout_node_t *node)
{
    return calculator_ui_document_contains_non_ascii(node);
}

static void draw_layout(d991_lcd_t *lcd, const calculator_ui_layout_node_t *node,
                        int16_t x, int16_t lower_left_y,
                        const calculator_ui_font_provider_t *font)
{
    calculator_ui_text_font_t text_font = formula_text_font_mode();
    calculator_ui_document_draw(lcd, x, lower_left_y, node, font, text_font,
                                true);
}

typedef struct {
    int16_t x;
    int16_t y;
    uint8_t height;
    /* The caret sits inside an empty slot box; draw the box inverted
       (FX-style) instead of overlapping a bar with it. */
    bool placeholder_box;
} formula_cursor_t;

static uint16_t text_prefix_width(const char *text, uint16_t byte_count,
                                  const calculator_ui_font_provider_t *font)
{
    return calculator_ui_text_prefix_advance(
        text, byte_count, font,
        formula_text_font_mode(),
        false);
}

static bool locate_formula_cursor(const calculator_ui_layout_node_t *node,
                                  uint16_t cursor, int16_t x, int16_t y,
                                  const calculator_ui_font_provider_t *font,
                                  formula_cursor_t *position)
{
    const calculator_formula_node_t *meta;
    const calculator_formula_node_t *first_meta;
    const calculator_formula_node_t *second_meta;
    const calculator_formula_node_t *third_meta;
    layout_size_t size;
    layout_size_t first;
    layout_size_t second;
    int16_t child_x;
    if (node == NULL || position == NULL) return false;
    meta = calculator_formula_node(node);
    if (cursor < meta->source_start || cursor > meta->source_end) return false;
    size = measure_layout(node, font);
    switch (node->type) {
    case CALCULATOR_UI_LAYOUT_TEXT: {
        uint16_t source_length = (uint16_t)(meta->source_end - meta->source_start);
        uint16_t text_length = (uint16_t)strlen(node->text);
        uint16_t offset = cursor <= meta->source_start ? 0u :
                          cursor >= meta->source_end ? text_length :
                          (source_length == text_length ?
                           (uint16_t)(cursor - meta->source_start) : 0u);
        position->x = (int16_t)(x + text_prefix_width(node->text, offset, font));
        position->y = y;
        position->height = size.height;
        {
            int16_t run_top,run_bottom,ink_top,ink_bottom;
            if(calculator_ui_text_vertical_bounds(node->text,font,formula_text_font_mode(),&run_top,&run_bottom) &&
               calculator_ui_text_caret_bounds(node->text,offset,font,formula_text_font_mode(),&ink_top,&ink_bottom)) {
                position->y=(int16_t)(y-run_top+ink_top);
                position->height=(uint8_t)(ink_bottom-ink_top+1);
            }
        }
        return true;
    }
    case CALCULATOR_UI_LAYOUT_ROW: {
        calculator_ui_text_font_t mode = formula_text_font_mode();
        first = measure_layout(node->first, font);
        second = measure_layout(node->second, font);
        first_meta = calculator_formula_node(node->first);
        second_meta = calculator_formula_node(node->second);
        if (cursor <= first_meta->source_end &&
            locate_formula_cursor(node->first, cursor, x,
                (int16_t)(y + calculator_ui_document_row_child_y(size, first, mode)),
                font, position)) return true;
        if (cursor >= second_meta->source_start &&
            locate_formula_cursor(node->second, cursor,
                (int16_t)(x + first.width + 1u),
                (int16_t)(y + calculator_ui_document_row_child_y(size, second, mode)),
                font, position)) return true;
        /* draw_layout inserts one pixel between row children.  Keep the
           insertion cursor on the same physical column as the next child,
           with a character-height caret instead of the full row height. */
        position->x = (int16_t)(x + first.width + 1u);
        position->height = size.height > 12u ? 12u : size.height;
        position->y = (int16_t)(y + (size.height - position->height) / 2u);
        return true;
    }
    case CALCULATOR_UI_LAYOUT_FRACTION:
        first = measure_layout(node->first, font);
        second = measure_layout(node->second, font);
        first_meta = calculator_formula_node(node->first);
        second_meta = calculator_formula_node(node->second);
        if (cursor == meta->source_start) {
            position->x = x;
            position->y = y;
            position->height = size.height;
            return true;
        }
        if (cursor == meta->source_end) {
            position->x = (int16_t)(x + size.width);
            position->y = y;
            position->height = size.height;
            return true;
        }
        child_x = (int16_t)(x + (size.width - first.width) / 2u);
        if (cursor <= first_meta->source_end &&
            locate_formula_cursor(node->first, cursor, child_x, y, font, position)) return true;
        child_x = (int16_t)(x + (size.width - second.width) / 2u);
        if (cursor >= second_meta->source_start &&
            locate_formula_cursor(node->second, cursor, child_x,
                (int16_t)(y + first.height + 3u), font, position)) return true;
        position->x = child_x;
        position->y = (int16_t)(y + first.height + 3u);
        position->height = second.height;
        return true;
    case CALCULATOR_UI_LAYOUT_POWER:
    case CALCULATOR_UI_LAYOUT_SUBSCRIPT: {
        calculator_ui_script_geometry_t g;
        calculator_ui_script_geometry(node, font, formula_text_font_mode(), &g);
        first_meta = calculator_formula_node(node->first);
        second_meta = calculator_formula_node(node->second);
        if (cursor <= first_meta->source_end &&
            locate_formula_cursor(node->first, cursor, x, (int16_t)(y + g.base_y),
                                  font, position)) return true;
        if (cursor >= second_meta->source_start && cursor <= second_meta->source_end) {
            position->x = (int16_t)(x + g.script_x);
            position->y = (int16_t)(y + g.script_y);
            if (g.placeholder) {
                position->height = 7u;
                position->placeholder_box = true;
                return true;
            }
            if (g.numeric) {
                const calculator_formula_node_t *script_meta = calculator_formula_node(g.script);
                uint16_t count = cursor <= script_meta->source_start ? 0u :
                    cursor >= script_meta->source_end ? (uint16_t)strlen(g.script->text) :
                    (uint16_t)(cursor - script_meta->source_start);
                position->x = (int16_t)(position->x +
                    calculator_ui_script_prefix_advance(g.script->text, count));
                position->height = 8u;
                return true;
            }
            bool previous_script = formula_script_font;
            formula_script_font = g.script_font == CALCULATOR_UI_TEXT_FONT_SCRIPT;
            bool found = locate_formula_cursor(node->second, cursor, position->x, position->y,
                                               font, position);
            formula_script_font = previous_script;
            if (found) return true;
        }
        position->x = (int16_t)(x + size.width);
        position->height = node->type == CALCULATOR_UI_LAYOUT_POWER && size.height > 11u ?
            11u : size.height;
        position->y = (int16_t)(y + (size.height - position->height) / 2u);
        return true;
    }
    case CALCULATOR_UI_LAYOUT_INTEGRAL:
        first = measure_layout(node->first, font);
        {
            layout_size_t third;
            uint16_t limit_width;
            bool previous_compact = formula_compact_override;
            bool located;
            first_meta = calculator_formula_node(node->first);
            second_meta = calculator_formula_node(node->second);
            third_meta = calculator_formula_node(node->third);
            if (cursor == meta->source_start) {
                position->x = x;
                position->y = (int16_t)(y + (size.height - 12u) / 2u);
                position->height = 12u;
                return true;
            }
            if (cursor == meta->source_end) {
                position->x = (int16_t)(x + size.width);
                position->y = (int16_t)(y + (size.height - 12u) / 2u);
                position->height = 12u;
                return true;
            }
            if (cursor < first_meta->source_start) {
                /* Cursors over the "int(" name and opening parenthesis stay
                   on the integral sign instead of drifting into the graphic
                   symbol's letters or the integrand slot. */
                position->x = x;
                position->y = (int16_t)(y + (size.height - 12u) / 2u);
                position->height = 12u;
                return true;
            }
            formula_compact_override = true;
            second = measure_layout(node->second, font);
            third = measure_layout(node->third, font);
            formula_compact_override = previous_compact;
            limit_width = maximum_width(second.width, third.width);
            child_x = (int16_t)(x + 7u + limit_width - third.width);
            formula_compact_override = true;
            located = node->third != NULL && cursor >= third_meta->source_start &&
                cursor <= third_meta->source_end &&
                locate_formula_cursor(node->third, cursor, child_x, y, font, position);
            formula_compact_override = previous_compact;
            if (located) {
                return true;
            }
            child_x = (int16_t)(x + 7u + limit_width - second.width);
            formula_compact_override = true;
            located = node->second != NULL && cursor >= second_meta->source_start &&
                cursor <= second_meta->source_end &&
                locate_formula_cursor(node->second, cursor, child_x, y + 19, font, position);
            formula_compact_override = previous_compact;
            if (located) {
                return true;
            }
            child_x = (int16_t)(x + limit_width + 13u);
            if (node->first != NULL && cursor >= first_meta->source_start &&
                cursor <= first_meta->source_end &&
                locate_formula_cursor(node->first, cursor, child_x,
                    (int16_t)(y + (size.height - first.height) / 2u), font, position)) {
                return true;
            }
            position->x = child_x;
            position->y = (int16_t)(y + (size.height - 12u) / 2u);
            position->height = 12u;
            return true;
        }
    case CALCULATOR_UI_LAYOUT_SUM:
    case CALCULATOR_UI_LAYOUT_PRODUCT: {
        layout_size_t third;
        uint16_t limit_width;
        bool previous_compact = formula_compact_override;
        bool located;
        first=measure_layout(node->first,font);
        formula_compact_override = true;
        second=measure_layout(node->second,font);
        third=measure_layout(node->third,font);
        formula_compact_override = previous_compact;
        first_meta=calculator_formula_node(node->first);
        second_meta=calculator_formula_node(node->second);
        third_meta=calculator_formula_node(node->third);
        limit_width=maximum_width((uint16_t)(second.width+16u),third.width);
        if (cursor == meta->source_end) { position->x=(int16_t)(x+size.width); position->y=y; position->height=12u; return true; }
        if (cursor >= first_meta->source_start && cursor <= first_meta->source_end)
            return locate_formula_cursor(node->first,cursor,(int16_t)(x+6u+limit_width),(int16_t)(y+(size.height-first.height)/2u),font,position);
        formula_compact_override = true;
        located = cursor >= second_meta->source_start &&
            cursor <= second_meta->source_end &&
            locate_formula_cursor(node->second,cursor,
                (int16_t)(x+(limit_width-second.width-16u)/2u+16u),
                y+23,font,position);
        formula_compact_override = previous_compact;
        if (located) return true;
        formula_compact_override = true;
        located = cursor >= third_meta->source_start &&
            cursor <= third_meta->source_end &&
            locate_formula_cursor(node->third,cursor,
                (int16_t)(x+(limit_width-third.width)/2u),y,font,position);
        formula_compact_override = previous_compact;
        if (located) return true;
        position->x=x; position->y=y+8; position->height=14u; return true;
    }
    case CALCULATOR_UI_LAYOUT_DERIVATIVE: {
        calculator_ui_derivative_geometry_t geometry;
        bool previous_compact = formula_compact_override;
        bool located;
        calculator_ui_derivative_geometry(node,font,formula_text_font_mode(),&geometry);
        first_meta=calculator_formula_node(node->first);
        second_meta=calculator_formula_node(node->second);
        if (cursor == meta->source_end) { position->x=(int16_t)(x+size.width); position->y=y; position->height=12u; return true; }
        if (cursor >= first_meta->source_start && cursor <= first_meta->source_end)
            return locate_formula_cursor(node->first,cursor,x+geometry.function_x,y+geometry.function_y,font,position);
        if (cursor >= second_meta->source_start && cursor <= second_meta->source_end) {
            formula_compact_override = true;
            located = locate_formula_cursor(node->second,cursor,x+geometry.point_x,
                y+geometry.point_y,font,position);
            formula_compact_override = previous_compact;
            return located;
        }
        position->x=x;position->y=y;position->height=size.height;return true;
    }
    case CALCULATOR_UI_LAYOUT_ROOT:
        first = measure_layout(node->first, font);
        first_meta = calculator_formula_node(node->first);
        child_x = node->second == NULL ? x : (int16_t)(x + 4);
        if (node->second != NULL) {
            second_meta = calculator_formula_node(node->second);
            if (cursor >= second_meta->source_start && cursor <= second_meta->source_end &&
                locate_formula_cursor(node->second, cursor, x, y, font, position)) return true;
        }
        if (cursor >= first_meta->source_start && cursor <= first_meta->source_end &&
            locate_formula_cursor(node->first, cursor, child_x + 6,
                                  (int16_t)(y + 3), font, position)) return true;
        if (cursor == meta->source_end) {
            /* Past the closing ')': the caret sits after the whole radical,
               and typing continues outside it.  Its height spans the root. */
            position->x = (int16_t)(x + size.width);
            position->y = y;
            position->height = size.height;
            return true;
        }
        /* On the closing ')': still inside the radical, right after its
           content, with the caret as tall as that content. */
        position->x = (int16_t)(child_x + 6 + first.width);
        position->y = (int16_t)(y + 3);
        position->height = first.height;
        return true;
    case CALCULATOR_UI_LAYOUT_PARENTHESES:
        first = measure_layout(node->first, font);
        first_meta = calculator_formula_node(node->first);
        if (cursor >= first_meta->source_start && cursor <= first_meta->source_end &&
            locate_formula_cursor(node->first, cursor, x + 4, y + 1,
                                  font, position)) return true;
        if (cursor <= meta->source_start + 1u) {
            position->x = (int16_t)(x + 4);
        } else if (cursor >= meta->source_end) {
            /* A closed pair owns the trailing ')' byte.  At source_end the
               insertion point is after that glyph, not on top of it. */
            position->x = (int16_t)(x + first.width + 8u);
        } else {
            position->x = (int16_t)(x + first.width + 4u);
        }
        position->y = (int16_t)(y + 1);
        position->height = first.height;
        return true;
    case CALCULATOR_UI_LAYOUT_OPEN_PARENTHESIS:
        first = measure_layout(node->first, font);
        first_meta = calculator_formula_node(node->first);
        if (cursor >= first_meta->source_start && cursor <= first_meta->source_end &&
            locate_formula_cursor(node->first, cursor, x + 4, y + 1,
                                  font, position)) return true;
        position->x = (int16_t)(x + first.width + 4u);
        position->y = (int16_t)(y + 1);
        position->height = first.height;
        return true;
    case CALCULATOR_UI_LAYOUT_GROUP:
        first = measure_layout(node->first, font);
        first_meta = calculator_formula_node(node->first);
        if (cursor >= first_meta->source_start && cursor <= first_meta->source_end &&
            locate_formula_cursor(node->first, cursor, x, y, font, position)) return true;
        position->x = cursor <= meta->source_start ? x : (int16_t)(x + first.width);
        position->y = y;
        position->height = first.height;
        return true;
    case CALCULATOR_UI_LAYOUT_PLACEHOLDER:
        position->x = x;
        position->y = y;
        position->height = 11u;
        position->placeholder_box = true;
        return true;
    default:
        position->x = (int16_t)(x + size.width);
        position->y = y;
        position->height = size.height;
        return true;
    }
}

static uint8_t line_mode_total_rows(const calculator_ui_t *ui)
{
    uint8_t rows = ui->small_multiline_font ? 6u : 4u;
    return ui->app == CALCULATOR_UI_APP_BASE_N ? (uint8_t)(rows - 1u) : rows;
}

static calculator_ui_text_font_t line_mode_font(const calculator_ui_t *ui)
{
    if (ui->small_multiline_font) return CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII;
    return ui->large_formula_font ? CALCULATOR_UI_TEXT_FONT_FORMULA_LARGE :
                                   CALCULATOR_UI_TEXT_FONT_MIXED;
}

static uint8_t line_mode_pitch(const calculator_ui_t *ui)
{
    if (ui->small_multiline_font) return 10u;
    return ui->large_formula_font ? 15u : 13u;
}

static int16_t line_mode_baseline(const calculator_ui_t *ui, uint8_t row,
    const char *text, const calculator_ui_font_provider_t *font)
{
    if (ui->app == CALCULATOR_UI_APP_BASE_N) ++row;
    int16_t top = (int16_t)(1 + row * line_mode_pitch(ui));
    int16_t ink_top, ink_bottom;
    if (calculator_ui_text_vertical_bounds(text, font, line_mode_font(ui),
            &ink_top, &ink_bottom)) {
        int16_t padding = (int16_t)(line_mode_pitch(ui) - (ink_bottom - ink_top + 1));
        return (int16_t)(top + (padding > 0 ? padding / 2 : 0) - ink_top);
    }
    return (int16_t)(top + line_mode_pitch(ui) - 2u);
}

static uint8_t line_mode_result_rows(const calculator_ui_t *ui)
{
    const char *position;
    uint8_t rows = 1u;
    uint8_t maximum = line_mode_total_rows(ui);
    if (ui->error) return 1u;
    if (!ui->result_valid) return 0u;
    if (ui->app == CALCULATOR_UI_APP_BASE_N && ui->base == 2u &&
        strlen(ui->result) == 32u) return 2u;
    for (position = ui->result; *position != '\0'; ++position) {
        if (*position == '\n' && rows < maximum) ++rows;
    }
    if (rows >= maximum) rows = (uint8_t)(maximum - 1u);
    return rows;
}

static uint8_t line_mode_input_rows(const calculator_ui_t *ui)
{
    uint8_t total = line_mode_total_rows(ui);
    uint8_t result = line_mode_result_rows(ui);
    return result >= total ? 1u : (uint8_t)(total - result);
}

static bool render_formula_expression(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                      const calculator_ui_font_provider_t *font)
{
    const calculator_ui_layout_node_t *root;
    layout_size_t size;
    formula_cursor_t cursor = {0, 0, 0, false};
    int16_t x = 4;
    int16_t y = 1;
    /* fx-991CN CW II：EXE 出结果后进入结果模式，表达式行不画光标（右上▲回放符），
       按键回到编辑态才恢复光标。此前结果态仍画 2px 光标块，紧贴右括号，观感不合格。 */
    const bool editing = !ui->result_valid;
    const bool show_caret = ui->cursor_visible && editing;

    if (ui->output == CALCULATOR_UI_OUTPUT_LINEAR || ui->output == CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL) {
        frame_has_blinking_caret |= editing;
        char line[CALCULATOR_UI_EXPRESSION_CAPACITY];
        char segment[CALCULATOR_UI_EXPRESSION_CAPACITY];
        uint16_t line_start[CALCULATOR_UI_EXPRESSION_CAPACITY];
        uint16_t line_end[CALCULATOR_UI_EXPRESSION_CAPACITY];
        size_t source;
        size_t used = 0u;
        size_t caret = 0u;
        uint8_t line_count = 0u;
        uint8_t visible_rows = line_mode_input_rows(ui);
        calculator_ui_text_font_t text_font = line_mode_font(ui);
        for (source = 0u; ui->expression[source] != '\0'; ++source) {
            if (source == ui->cursor) caret = used;
            if (ui->expression[source] == CALCULATOR_FORMULA_GROUP_OPEN) line[used++] = '(';
            else if (ui->expression[source] == CALCULATOR_FORMULA_GROUP_CLOSE) line[used++] = ')';
            else line[used++] = ui->expression[source];
        }
        if (source == ui->cursor) caret = used;
        line[used] = '\0';
        if (used == 0u) {
            if (show_caret) {
                int16_t ink_top, ink_bottom;
                (void)calculator_ui_text_caret_bounds("8", 0u, font, text_font,
                                                      &ink_top, &ink_bottom);
                d991_lcd_fill_rect(lcd, 4,
                    (int16_t)(line_mode_baseline(ui, 0u, "8", font) + ink_top),
                    2u, (uint16_t)(ink_bottom - ink_top + 1), true);
            }
            return true;
        }
        {
            size_t position = 0u;
            uint8_t caret_line = 0u;
            const bool ascii = !calculator_ui_text_contains_non_ascii(line);
            while (position < used && line_count < CALCULATOR_UI_EXPRESSION_CAPACITY) {
                size_t start = position;
                uint16_t fit = ascii ? calculator_ui_text_fit_ascii(
                    line + start, 184u, font, text_font) : 0u;
                if (fit != 0u) {
                    position += fit;
                } else {
                    while (position < used) {
                        uint16_t advance = calculator_ui_text_prefix_advance(
                            line + start, (uint16_t)(position + 1u - start),
                            font, text_font, false);
                        if (advance > 184u && position > start) break;
                        ++position;
                        if (advance > 184u) break;
                    }
                }
                size_t end = position;
                line_start[line_count] = (uint16_t)start;
                line_end[line_count] = (uint16_t)end;
                if (caret >= start && caret <= end) caret_line = line_count;
                ++line_count;
            }
            if (line_count == 0u) {
                line_start[0] = 0u;
                line_end[0] = 0u;
                line_count = 1u;
            }
            {
                uint8_t last_start = line_count > visible_rows ?
                    (uint8_t)(line_count - visible_rows) : 0u;
                uint8_t first_line = 0u;
                if (caret_line >= visible_rows)
                    first_line = (uint8_t)(caret_line - visible_rows + 1u);
                if (first_line > last_start) first_line = last_start;
                for (uint8_t row = 0u; row < visible_rows &&
                     (uint8_t)(first_line + row) < line_count; ++row) {
                    uint8_t index = (uint8_t)(first_line + row);
                    size_t start = line_start[index];
                    size_t end = line_end[index];
                    size_t length = end - start;
                    if (length >= sizeof(segment)) length = sizeof(segment) - 1u;
                    memcpy(segment, line + start, length);
                    segment[length] = '\0';
                    int16_t baseline = line_mode_baseline(ui, row, segment, font);
                    calculator_ui_text_draw_clipped(lcd, 4, baseline, segment, font,
                        text_font, false, true);
                    if (show_caret && caret_line == index &&
                        caret >= start && caret <= end) {
                        uint16_t caret_advance = calculator_ui_text_prefix_advance(
                            segment, (uint16_t)(caret - start), font,
                            text_font, false);
                        int16_t ink_top,ink_bottom;
                        (void)calculator_ui_text_caret_bounds(segment,(uint16_t)(caret-start),font,text_font,&ink_top,&ink_bottom);
                        uint8_t height = (uint8_t)(ink_bottom-ink_top+1);
                        d991_lcd_fill_rect(lcd,
                            (int16_t)(4 + caret_advance),
                            (int16_t)(baseline+ink_top),
                            2u, height, true);
                    }
                }
            }
        }
        return true;
    }

    /* In the base-n app the [DEC]-style indicator owns the top line, so the
       input line (and its caret) runs below it starting at the left edge. */
    if (ui->app == CALCULATOR_UI_APP_BASE_N) {
        x = 0;
        y = 15;
    }

    /* Keep an empty editor visibly anchored at the first input column. */
    if (ui->expression[0] == '\0') {
        formula_mixed_text = false;
        frame_has_blinking_caret |= editing;
        if (show_caret) {
            /* Graphics rows 1..12 display 2..13, the same band as the large
               glyph cells (and the base-n [DEC] indicator). */
            d991_lcd_fill_rect(lcd, x, y, 2u, ui->large_formula_font ? 10u : 8u, true);
        }
        return true;
    }

    /* Mixed formula layout retains the larger letters and punctuation;
       numbers and numeric exponents share the primary 5x8 face. */
    formula_mixed_text = true;
    if (!calculator_formula_parse(&formula_workspace, ui->expression)) {
        formula_mixed_text = false;
        return false;
    }
    root = calculator_formula_root(&formula_workspace);
    formula_large_font = ui->large_formula_font;
    size = measure_layout(root, font);
    if (formula_large_font && y + size.height > (ui->result_valid ? 34 : (int)D991_LCD_GRAPHICS_HEIGHT)) {
        formula_large_font = false;
        size = measure_layout(root, font);
    }
    if (locate_formula_cursor(root, ui->cursor, 0, y, font, &cursor)) {
        frame_has_blinking_caret |= editing;
        if (cursor.x > 184) x = (int16_t)(184 - cursor.x);
    }
    draw_layout(lcd, root, x, (int16_t)(y + size.height - 1u), font);
    if (show_caret &&
        locate_formula_cursor(root, ui->cursor, x, y, font, &cursor)) {
        if (cursor.placeholder_box) {
            /* Empty slot: the 1px frame stays; the blinking caret is a 2px
               bar exactly as tall as the box, inside it. */
            uint8_t box_height = cursor.height == 0u ? 11u : cursor.height;
            d991_lcd_fill_rect(lcd, (int16_t)(cursor.x + 1), cursor.y,
                               2u, box_height, true);
        } else {
            /* Recompute from the current character/component on every frame. */
            uint8_t caret_height = cursor.height ? cursor.height : 8u;
            int16_t bottom = (int16_t)(cursor.y + caret_height - 1u);
            if (bottom >= (int16_t)D991_LCD_GRAPHICS_HEIGHT) {
                bottom = (int16_t)D991_LCD_GRAPHICS_HEIGHT - 1;
            }
            if (cursor.x >= 0 && cursor.x + 1 < (int16_t)D991_LCD_WIDTH &&
                cursor.y >= 0 && cursor.y <= bottom) {
                /* Two-pixel thick caret. */
                d991_lcd_draw_line(lcd, cursor.x, cursor.y, cursor.x, bottom, true);
                d991_lcd_draw_line(lcd, (int16_t)(cursor.x + 1), cursor.y,
                                   (int16_t)(cursor.x + 1), bottom, true);
            }
        }
    }
    formula_large_font = false;
    formula_mixed_text = false;
    return true;
}

/* S<=>D fraction results arrive as plain "p/q"; wrap them in formula groups
   so the renderer stacks them, while typed division stays a division sign. */
static bool line_is_plain_fraction(const char *line)
{
    size_t index = 0u;
    size_t slash;
    bool digits_before = false;
    bool digits_after = false;
    if (line == NULL || line[0] == '\0') return false;
    if (line[index] == '-') ++index;
    while (line[index] >= '0' && line[index] <= '9') { ++index; digits_before = true; }
    if (line[index] != '/') return false;
    slash = index++;
    while (line[index] >= '0' && line[index] <= '9') { ++index; digits_after = true; }
    (void)slash;
    return digits_before && digits_after && line[index] == '\0';
}

/* Draw a parsed formula inside a [top, top + region_height) band. Result
   areas right-align against the 192 px screen edge; inline help text passes
   right_aligned = false and an explicit left margin. */
static bool render_formula_line(d991_lcd_t *lcd, const char *line, int16_t left,
                                int16_t top, uint8_t region_height,
                                bool right_aligned, bool large_font,
                                const calculator_ui_font_provider_t *font)
{
    const calculator_ui_layout_node_t *root;
    layout_size_t size;
    int16_t x;
    int16_t y;
    char wrapped[CALCULATOR_UI_RESULT_CAPACITY];
    size_t index;
    bool overflow = false;
    if (line_is_plain_fraction(line)) {
        size_t used = 0u;
        wrapped[used++] = CALCULATOR_FORMULA_GROUP_OPEN;
        for (index = 0u; line[index] != '\0' && !overflow; ++index) {
            if (line[index] == '/') {
                wrapped[used++] = CALCULATOR_FORMULA_GROUP_CLOSE;
                wrapped[used++] = '/';
                wrapped[used++] = CALCULATOR_FORMULA_GROUP_OPEN;
            } else if (used + 1u < sizeof(wrapped)) {
                wrapped[used++] = line[index];
            } else {
                overflow = true;
            }
        }
        if (!overflow && used + 2u < sizeof(wrapped)) {
            wrapped[used++] = CALCULATOR_FORMULA_GROUP_CLOSE;
            wrapped[used] = '\0';
            line = wrapped;
        }
    }
    formula_mixed_text = true;
    if (!calculator_formula_parse(&formula_workspace, line)) {
        formula_mixed_text = false;
        return false;
    }
    root = calculator_formula_root(&formula_workspace);
    formula_large_font = large_font;
    size = measure_layout(root, font);
    if (formula_large_font && (size.width > 189u || size.height > region_height)) {
        formula_large_font = false;
        size = measure_layout(root, font);
    }
    x = right_aligned ? (size.width >= 190u ? 1 : (int16_t)(190u - size.width))
                      : left;
    y = size.height >= region_height ? top :
        (int16_t)(top + (region_height - size.height) / 2u);
    draw_layout(lcd, root, x, (int16_t)(y + size.height - 1u), font);
    formula_large_font = false;
    formula_mixed_text = false;
    return true;
}

static bool render_table_formula(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                 const calculator_ui_font_provider_t *font)
{
    const char *expression = ui->advanced_fields[ui->advanced_field];
    const calculator_ui_rect_t area = calculator_ui_rect(39, 2, 151, 26);
    if (expression[0] == '\0' || ui->output == CALCULATOR_UI_OUTPUT_LINEAR ||
        ui->output == CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL ||
        !calculator_formula_parse(&formula_workspace, expression)) return false;
    const calculator_ui_layout_node_t *root = calculator_formula_root(&formula_workspace);
    formula_mixed_text = true;
    formula_large_font = ui->large_formula_font;
    layout_size_t size = measure_layout(root, font);
    if (formula_large_font && (size.width + 2u > area.width || size.height > area.height)) {
        formula_large_font = false;
        size = measure_layout(root, font);
    }
    bool fits = size.width + 2u <= area.width && size.height <= area.height;
    if (fits) {
        int16_t baseline = (int16_t)(area.y + (area.height + size.height) / 2u - 1u);
        formula_cursor_t caret = {(int16_t)(area.x + size.width),
                                  (int16_t)(baseline - 7), 8u, false};
        draw_utf8_compact(lcd, 2, baseline, ui->advanced_field == 0u ? "f(x) =" : "g(x) =",
                          font, true, false);
        draw_layout(lcd, root, area.x, baseline, font);
        frame_has_blinking_caret = true;
        if (ui->cursor_visible) {
            (void)locate_formula_cursor(root, ui->cursor, area.x,
                                        (int16_t)(baseline - size.height + 1u), font, &caret);
            d991_lcd_fill_rect(lcd, caret.x, caret.y, 2u, caret.height, true);
        }
    }
    formula_large_font = false;
    formula_mixed_text = false;
    return fits;
}

static bool render_formula_result_line(d991_lcd_t *lcd, const char *line,
                                       int16_t top, uint8_t region_height, bool large_font,
                                       const calculator_ui_font_provider_t *font)
{
    return render_formula_line(lcd, line, 0, top, region_height, true, large_font, font);
}

static bool render_inline_formula(d991_lcd_t *lcd, const char *expression,
    calculator_ui_rect_t area, const calculator_ui_font_provider_t *font)
{
    const calculator_ui_text_font_t style = CALCULATOR_UI_TEXT_FONT_MIXED;
    calculator_ui_document_metrics_t size;
    if (!calculator_formula_parse(&formula_workspace, expression)) return false;
    const calculator_ui_layout_node_t *root = calculator_formula_root(&formula_workspace);
    if (!calculator_ui_document_measure(root, font, style, &size) ||
        size.width > area.width || size.height > area.height) return false;
    calculator_ui_document_draw(lcd, area.x,
        (int16_t)(area.y + (area.height + size.height) / 2u - 1u), root, font, style, true);
    return true;
}

static bool render_formula_result(d991_lcd_t *lcd, const char *result,
                                  bool large_font,
                                  const calculator_ui_font_provider_t *font)
{
    const char *separator = strchr(result, '\n');
    char first[CALCULATOR_UI_RESULT_CAPACITY];
    if (separator == NULL) {
        return render_formula_result_line(lcd, result, 34, 29u, large_font, font);
    }
    if ((size_t)(separator - result) >= sizeof(first)) return false;
    memcpy(first, result, (size_t)(separator - result));
    first[separator - result] = '\0';
    return render_formula_result_line(lcd, first, 34, 14u, large_font, font) &&
           render_formula_result_line(lcd, separator + 1, 49, 14u, large_font, font);
}

typedef struct {
    const char *title;
    const char *line_one;
    const char *line_two;
    const char *formula;
} tutorial_topic_t;

static const char *const tutorial_categories[5] = {
    "基础输入", "分数与公式", "矩阵操作", "方程与扩展", "快捷键"
};

static const tutorial_topic_t tutorial_topics[5][3] = {
    {
        {"基本输入", "数字输入，运算符组成算式", "按=计算，AC清除", ""},
        {"光标编辑", "←/→移动光标", "DEL删除光标左侧字符", ""},
        {"Ans接续", "结果后按运算符继续计算", "按数字或函数开始新算式", "Ans+1"}
    },
    {
        {"分数模板", "按分数键建立上下输入框", "↑↓切换，右键退出分数", "8/3"},
        {"幂与根式", "SHIFT键插入幂或根式", "上下键进入对应输入框", "x^2"},
        {"括号", "括号只显示实际输入的一侧", "右键可移出当前结构", "(a+b)c"}
    },
    {
        {"定义矩阵", "OPTN→1，选择MatA-D", "输入行列后逐格按=确认", ""},
        {"调用变量", "OPTN→2，数字键选择矩阵", "再输入运算符组成表达式", "MatA+MatB"},
        {"结果查看", "=查看结果，方向键移动", "MatAns只读，避免误写源矩阵", "Det(MatA)"}
    },
    {
        {"方程", "MENU→方程，输入参数", "按=求解并查看结果", "a*x+b=0"},
        {"扩展程序", "依次按ALPHA、SHIFT、=", "进入控制工程", ""},
        {"长按输入", "扩展收到按下和释放事件", "用事件时间戳判断长按", ""}
    },
    {
        {"菜单", "MENU打开，数字键直接选择", "", ""},
        {"设置", "SHIFT+MENU打开设置", "方向键浏览，=切换选项", ""},
        {"系统控制", "SHIFT+AC关机，SHIFT+9复位", "扩展运行时仍由系统优先处理", ""}
    }
};

static void render_tutorial(d991_lcd_t *lcd, const calculator_ui_t *ui,
                            const calculator_ui_font_provider_t *font)
{
    char label[32];
    uint16_t indicator_width;
    formula_mixed_text = true;
    if (ui->tutorial_level == 0u) {
        /* Three categories per page on the shared 14 px list pitch; the old
           9 px pitch overlapped the 12 px Han glyphs and left no room for a
           bottom hint. */
        uint8_t first = (uint8_t)(ui->tutorial_category / 3u * 3u);
        uint8_t index;
        /* The top-right slot belongs to the page indicator; the header is bound
           to the space left of it instead of running underneath it. */
        indicator_width = compact_text_width("1-5", font);
        draw_cell_text(lcd, 2, 12, "使用教程  选择分类",
                       (uint16_t)(186 - indicator_width - 4), font,
                       CALCULATOR_UI_TEXT_FONT_AUTO, true, false,
                       CELL_OVERFLOW_PREFIX);
        draw_utf8_compact(lcd, (int16_t)(189 - indicator_width), 11, "1-5",
                          font, true, false);
        for (index = 0u; index < 3u && first + index < 5u; ++index) {
            uint8_t item = (uint8_t)(first + index);
            int16_t y = (int16_t)(16u + index * 16u);
            bool selected = item == ui->tutorial_category;
            format_index_label(label, sizeof(label), (unsigned)(item + 1u),
                               tutorial_categories[item]);
            draw_list_row(lcd, 0, y, 192u, 3, label, font,
                          CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, selected);
        }
        formula_mixed_text = false;
        return;
    }
    if (ui->tutorial_level == 1u) {
        uint8_t index;
        char counter[8];
        (void)snprintf(counter, sizeof(counter), "%u/3",
                       (unsigned)ui->tutorial_topic + 1u);
        indicator_width = compact_text_width(counter, font);
        draw_cell_text(lcd, 2, 12, tutorial_categories[ui->tutorial_category],
                       (uint16_t)(186 - indicator_width - 4), font,
                       CALCULATOR_UI_TEXT_FONT_AUTO, true, false,
                       CELL_OVERFLOW_PREFIX);
        draw_utf8_compact(lcd, (int16_t)(189 - indicator_width), 11, counter,
                          font, true, false);
        for (index = 0u; index < 3u; ++index) {
            int16_t y = (int16_t)(16u + index * 16u);
            bool selected = index == ui->tutorial_topic;
            format_index_label(label, sizeof(label), (unsigned)(index + 1u),
                               tutorial_topics[ui->tutorial_category][index].title);
            draw_list_row(lcd, 0, y, 192u, 3, label, font,
                          CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, selected);
        }
        formula_mixed_text = false;
        return;
    }
    {
        const tutorial_topic_t *topic =
            &tutorial_topics[ui->tutorial_category][ui->tutorial_topic];
        draw_utf8(lcd, 2, 12, topic->title, font, true, false);
        (void)snprintf(label, sizeof(label), "%u/%u", (unsigned)(ui->tutorial_page + 1u), 2u);
        formula_mixed_text = false;
        draw_utf8(lcd, (int16_t)(189 - font_text_width(label, font)), 12, label,
                  font, true, false);
        formula_mixed_text = true;
        if (ui->tutorial_page == 0u) {
            /* Body lines are data driven like the titles above, so they are
               bounded as well; a longer wording ellipsizes instead of running
               into the next column. */
            draw_cell_text(lcd, 3, 28, topic->line_one, 186u, font,
                           CALCULATOR_UI_TEXT_FONT_AUTO, true, false,
                           CELL_OVERFLOW_PREFIX);
            draw_cell_text(lcd, 3, 42, topic->line_two, 186u, font,
                           CALCULATOR_UI_TEXT_FONT_AUTO, true, false,
                           CELL_OVERFLOW_PREFIX);
            if (topic->formula[0] != '\0' &&
                !render_formula_line(lcd, topic->formula, 3, 43, 20u, false, false, font)) {
                draw_utf8(lcd, 3, 56, topic->formula, font, true, false);
            }
        } else {
            draw_utf8(lcd, 3, 28, "操作提示", font, true, false);
            draw_utf8(lcd, 3, 42, "←返回条目  →/=/↓下一页", font, true, false);
            draw_utf8(lcd, 3, 56, "按AC退出教程", font, true, false);
        }
    }
    formula_mixed_text = false;
}

bool calculator_ui_render_with_font(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                    const calculator_ui_font_provider_t *font)
{
    formula_compact_override = false;
    frame_has_blinking_caret = false;
    if (lcd == NULL || ui == NULL) {
        return false;
    }
    render_english = calculator_ui_is_english(ui);
    d991_lcd_clear_buffer(lcd, false);
    if (!ui->display_enabled) {
        return false;
    }
    /* Render pages independently; font-mode changes made while drawing a
       previous page must not alter glyphs in the next frame. */
    formula_mixed_text = false;
    set_status_icons(lcd, ui);
    if (ui->screen == CALCULATOR_UI_SCREEN_MENU) {
        render_menu(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_D991_TOOLS) {
        render_d991_tools(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_CATALOG) {
        render_catalog(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_CALC_VALUES) {
        char formula[CALCULATOR_UI_EXPRESSION_CAPACITY];
        char entry[CALCULATOR_UI_EXPRESSION_CAPACITY];
        char label[6];
        static const char names[] = "ABCDEFxyz";
        const bool editing = ui->expression[0] != '\0';
        const bool show_formula = calculator_formula_export_expression(
            ui->history_draft, formula, sizeof(formula));
        const char *value = editing ? ui->expression : ui->result;
        if (editing && calculator_formula_export_expression(ui->expression, entry,
                                                             sizeof(entry))) value = entry;
        (void)snprintf(label, sizeof(label), "%c =", names[ui->calc_variable_index]);
        if (ui->direct_solve) {
            int16_t top = ui->error ? 30 : 46;
            uint16_t width = 164u;
            if (show_formula && !render_inline_formula(lcd, ui->history_draft,
                    calculator_ui_rect(2, 1, 188, 26), font))
                draw_cell_text(lcd, 2, 13, formula, 188u, font,
                               CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, true, false,
                               CELL_OVERFLOW_PREFIX);
            if (!editing) {
                uint16_t measured = (uint16_t)(compact_text_width(value, font) + 6u);
                if (measured < width) width = measured;
                d991_lcd_fill_rect(lcd, 2, top, (uint16_t)(width + 24u), 16u, true);
            }
            draw_utf8_compact(lcd, 5, (int16_t)(top + 11), label, font, editing, false);
            draw_numeric_cell(lcd, calculator_ui_rect(26, top, width, 16), value, font,
                              editing, editing, ui->cursor_visible, false, value);
        } else {
            draw_utf8_compact(lcd, 2, 10, "CALC", font, true, false);
            if (show_formula && !render_inline_formula(lcd, formula,
                    calculator_ui_rect(2, 12, 188, 16), font))
                draw_cell_text(lcd, 2, 24, formula, 188u, font,
                               CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, true, false,
                               CELL_OVERFLOW_PREFIX);
            d991_lcd_draw_line(lcd, 2, 28, 189, 28, true);
            draw_utf8_compact(lcd, 2, 43, label, font, true, false);
            draw_numeric_cell(lcd, calculator_ui_rect(26, 30, 164, 16), value, font,
                              true, true, ui->cursor_visible, false, value);
        }
        if (ui->error) draw_utf8_compact(lcd, 2, 61, ui_message_text(ui), font, true, false);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT) {
        render_advanced_result(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_STATISTICS_EDITOR) {
        render_statistics_editor(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_STATISTICS_TYPE) {
        render_statistics_type(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_EQUATION_TYPE) {
        render_equation_type(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_EQUATION_SIZE) {
        render_equation_size(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS) {
        render_equation_coefficients(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_INEQUALITY_RELATION) {
        render_inequality_relation(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_RATIO_TYPE) {
        render_ratio_type(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET) {
        render_equation_solve_target(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_SETUP) {
        render_setup(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_SETUP_ROOT) {
        render_setup_root(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_SETUP_DETAIL) {
        render_setup_detail(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_STORAGE) {
        render_storage(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_RESET) {
        render_reset(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET ||
               ui->screen == CALCULATOR_UI_SCREEN_VECTOR_TARGET) {
        render_array_target(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET_OPTIONS) {
        render_target_options(lcd, "Mat", ui->matrix_target, ui->matrix_target_option, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_VECTOR_TARGET_OPTIONS) {
        render_target_options(lcd, "Vct", ui->matrix_target, ui->vector_target_option, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS ||
               ui->screen == CALCULATOR_UI_SCREEN_VECTOR_DIMENSIONS) {
        render_array_dimensions(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_EDITOR ||
               ui->screen == CALCULATOR_UI_SCREEN_VECTOR_EDITOR) {
        render_array(lcd, ui, font, true);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER ||
               ui->screen == CALCULATOR_UI_SCREEN_VECTOR_VIEWER) {
        render_array(lcd, ui, font, false);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_ADVANCED) {
        if (ui->app == CALCULATOR_UI_APP_TABLE) render_table_entry(lcd, ui, font);
        else render_advanced(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_TUTORIAL) {
        render_tutorial(lcd, ui, font);
    } else {
        render_calculate(lcd, ui, font);
    }
    return frame_has_blinking_caret;
}

void calculator_ui_render(d991_lcd_t *lcd, const calculator_ui_t *ui)
{
    calculator_ui_render_with_font(lcd, ui, calculator_ui_builtin_zh_font());
}

void calculator_ui_render_natural(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                  const calculator_ui_layout_node_t *expression,
                                  const calculator_ui_layout_node_t *result,
                                  const calculator_ui_layout_node_t *decimal_result)
{
    calculator_ui_render_natural_with_font(lcd, ui, expression, result,
                                           decimal_result,
                                           calculator_ui_builtin_zh_font());
}

void calculator_ui_render_natural_with_font(
    d991_lcd_t *lcd, const calculator_ui_t *ui,
    const calculator_ui_layout_node_t *expression,
    const calculator_ui_layout_node_t *result,
    const calculator_ui_layout_node_t *decimal_result,
    const calculator_ui_font_provider_t *font)
{
    layout_size_t expression_size;
    layout_size_t result_size;
    layout_size_t decimal_size;
    int16_t expression_y;
    formula_compact_override = false;
    if (lcd == NULL || ui == NULL) {
        return;
    }
    d991_lcd_clear_buffer(lcd, false);
    if (!ui->display_enabled) {
        return;
    }
    set_status_icons(lcd, ui);
    formula_mixed_text = layout_contains_non_ascii(expression);
    expression_size = measure_layout(expression, font);
    formula_mixed_text = layout_contains_non_ascii(result);
    result_size = measure_layout(result, font);
    formula_mixed_text = layout_contains_non_ascii(decimal_result);
    decimal_size = measure_layout(decimal_result, font);
    formula_mixed_text = layout_contains_non_ascii(expression);
    expression_y = expression_size.height >= 38u ? 9 :
                   (int16_t)(9u + (38u - expression_size.height) / 2u);
    draw_layout(lcd, expression, 4,
                (int16_t)(expression_y + expression_size.height - 1u), font);
    formula_mixed_text = layout_contains_non_ascii(result);
    if (result_size.width < 188u) {
        draw_layout(lcd, result, (int16_t)(188u - result_size.width),
                    (int16_t)(12u + (31u - result_size.height) / 2u +
                              result_size.height - 1u),
                    font);
    }
    formula_mixed_text = layout_contains_non_ascii(decimal_result);
    if (decimal_size.width < 188u) {
        draw_layout(lcd, decimal_result, (int16_t)(188u - decimal_size.width),
                    (int16_t)(49u + decimal_size.height - 1u),
                    font);
    }
    formula_mixed_text = false;
}
