/* 行内排版引擎(Rust)—— C 侧契约。
 *
 * 接管 `calculator_ui_latex.c` 的解析、度量、绘制与 `calculator_ui_math_text.c`
 * 的行内混排:一段 `$...$` 公式由 Rust 排版,文字段仍交给 C 的文字引擎
 * (`calculator_ui_text_measure`/`_vertical_bounds`/`_draw_region`),因此字体
 * 数据只有一份,不跨语言复制。
 *
 * 三条约定:
 *
 * 1. **工作区由调用方提供**。解析结果(节点表、文本池、数组表)直接写进调用方
 *    的 `calculator_ui_latex_t`:两者布局相同,引擎不做任何堆分配,也不额外占
 *    RAM。`d991_ts_scratch_bytes()` 给出所需字节数,`typeset_parity_tests`
 *    断言 `calculator_ui_latex_t` 放得下。
 * 2. **错误码与 `text_font` 都是 `uint8_t`**,不用 C 枚举类型:arm-none-eabi 的
 *    `-fshort-enums` 与主机的 `int` 宽度不同,跨语言的整数宽度不能依赖它。
 * 3. **输出必须逐像素等于冻结的 C 基线**。`driver/tests/test_typeset_parity.c`
 *    对拍全部解答页的每一行、每条公式和整帧位平面;不一致时先查 Rust。
 */
#ifndef D991_TYPESET_H
#define D991_TYPESET_H

#include "calculator_ui_font.h"
#include "calculator_ui_latex.h"
#include "calculator_ui_view.h"

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 工作区就是调用方的 `calculator_ui_latex_t`:Rust 的解析结果与它布局相同
   (节点 16 字节、数组 290 字节、对齐 2、总计 9 360 字节),所以不需要另一种
   缓冲区类型,也不增加 RAM。下面这个函数只用来断言"放得下"。 */

/* 状态码。0 为成功,其余与 `CALCULATOR_UI_LATEX_ERROR_*` 逐一对应。 */
#define D991_TS_OK                  0u
#define D991_TS_ERROR_ARGUMENT      1u
#define D991_TS_ERROR_SYNTAX        2u
#define D991_TS_ERROR_UNSUPPORTED   3u
#define D991_TS_ERROR_CAPACITY      4u
#define D991_TS_ERROR_GLYPH         5u

/* 一整行:宽度,墨迹相对基线的上界(负或零)与下界(零或正)。 */
typedef struct {
    uint16_t width;
    int16_t top;
    int16_t bottom;
    uint8_t has_math;
    uint8_t status;
} d991_ts_line_metrics_t;

/* 一整块公式(不含 `$` 定界符)。`baseline` 是盒子顶部到基线的行数。 */
typedef struct {
    uint16_t width;
    uint16_t height;
    uint16_t baseline;
    uint8_t status;
} d991_ts_latex_metrics_t;

/* 绘制上下文:画到哪、文字怎么画。
   `surface` 与 `calculator_ui_surface_t` 逐字段相同(直接赋值即可);
   `lcd`/`font`/`text_font` 只在 TEXT 节点上用到,转交给 C 的文字引擎。 */
typedef struct {
    calculator_ui_surface_t surface;
    void *lcd;
    const calculator_ui_font_provider_t *font;
    uint8_t text_font;
    uint8_t black;
} d991_ts_draw_context_t;

/* Rust 侧解析结果所需字节数;`calculator_ui_latex_t` 必须不小于它。 */
uint32_t d991_ts_scratch_bytes(void);

/* 度量一行中文与 `$...$` 混排的文字。
   `text_font` 取 `CALCULATOR_UI_TEXT_FONT_*` 的数值,`han_spacing` 非零表示
   相邻汉字之间加一个像素。返回状态码,同时写入 `metrics->status`。 */
uint8_t d991_ts_measure_line(const char *text,
    const calculator_ui_font_provider_t *font, uint8_t text_font,
    uint8_t han_spacing, calculator_ui_latex_t *scratch,
    d991_ts_line_metrics_t *metrics);

/* 度量一整块公式源码(如劳斯表 `\begin{array}{lrr}...`)。 */
uint8_t d991_ts_measure_latex(const char *source,
    const calculator_ui_font_provider_t *font, uint8_t text_font,
    calculator_ui_latex_t *scratch, d991_ts_latex_metrics_t *metrics);

/* ABI 常量探针,写入 10 个字(容量、尺寸、对齐),返回写入个数。 */
uint32_t d991_ts_abi_probe(uint32_t *values);

/* --- 就地接口:直接使用调用方的 `calculator_ui_latex_t` ---
 *
 * Rust 的解析结果与 `calculator_ui_latex_t` 布局相同(节点 16 字节、数组
 * 290 字节、对齐 2、总计 9 360 字节),所以排版工作区就是现有的静态区,
 * 切换到 Rust 不增加 RAM。`calculator_ui_latex.c` 现在只是这几个函数的
 * C 名字转发,产品代码(caller)完全不知道引擎换了语言。
 */

/* 解析 `source`(不含 `$`),结果写进 `document`。
   返回状态码;失败时 `error_offset` 收到第一个错误的字节位置。 */
uint8_t d991_ts_parse(calculator_ui_latex_t *document, const char *source,
    uint16_t *error_offset);

/* 度量 `document` 里已经解析好的树,回填根节点整体度量。 */
uint8_t d991_ts_measure(calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font, uint8_t text_font,
    d991_ts_latex_metrics_t *metrics);

/* 画到 `context->surface`:`lower_left_y` 是盒子左下角。
   `pixels`/`stride`/`origin_y`/`clip` 与 `calculator_ui_surface_t` 相同,
   引擎自己写位平面,文字段仍走 `calculator_ui_text_draw_region`。 */
uint8_t d991_ts_draw(const d991_ts_draw_context_t *context, int16_t x,
    int16_t lower_left_y, const calculator_ui_latex_t *document);

/* 画一整行中文与 `$...$` 混排,`baseline_y` 是整行共用的基线(文字绘制坐标)。
   `han_spacing` 非零表示相邻汉字之间加一个像素。 */
uint8_t d991_ts_draw_line(const d991_ts_draw_context_t *context, int16_t x,
    int16_t baseline_y, const char *text,
    const calculator_ui_font_provider_t *font, uint8_t text_font,
    uint8_t han_spacing, calculator_ui_latex_t *scratch);

/* Width-only path skips text ink-height scans; same width/fallback semantics. */
uint16_t d991_ts_line_width(const char *text,
    const calculator_ui_font_provider_t *font, uint8_t text_font,
    uint8_t han_spacing, calculator_ui_latex_t *scratch);
/* Fit UTF-8 glyphs and indivisible $...$ runs. Capacity includes trailing NUL.
 * A too-wide first unit stays whole for horizontal panning, as before. */
size_t d991_ts_fragment_line(const char *text,
    const calculator_ui_font_provider_t *font, uint8_t text_font,
    uint8_t han_spacing, calculator_ui_latex_t *scratch,
    char *output, size_t capacity, uint16_t width);

#ifdef __cplusplus
}
#endif

#endif
