#include "calculator_ui_latex.h"

#include <assert.h>
#include <stdio.h>

int main(void)
{
    calculator_ui_latex_t document;
    calculator_ui_latex_error_t error;
    calculator_ui_latex_metrics_t metrics;

    assert(calculator_ui_latex_parse(&document, "s^3", &error) ==
           CALCULATOR_UI_LATEX_OK);
    assert(calculator_ui_latex_measure(
               &document, NULL, CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,
               &metrics) == CALCULATOR_UI_LATEX_OK);
    assert(metrics.width != 0u && metrics.height != 0u);
    assert(calculator_ui_latex_parse(&document, "\\frac{1}{2}", &error) ==
           CALCULATOR_UI_LATEX_OK);
    assert(calculator_ui_latex_parse(&document, "\\unknown{x}", &error) ==
           CALCULATOR_UI_LATEX_ERROR_UNSUPPORTED);
    assert(error.byte_offset == 1u);
    puts("latex layout tests passed");
    return 0;
}
