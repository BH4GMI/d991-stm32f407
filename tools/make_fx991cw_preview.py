"""Render the real firmware UI on the host and assemble a comparison sheet.

Run tools/d991.ps1 preflight first. This tool only runs the host renderer.
"""
from pathlib import Path
import argparse
import subprocess
from PIL import Image, ImageDraw, ImageFont


def main() -> None:
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-directory", type=Path,
                        default=root / "ui_previews" / "fx991cw")
    args = parser.parse_args()
    directory = args.output_directory.resolve()
    directory.mkdir(parents=True, exist_ok=True)
    executable = root / "driver" / "tests" / "build_windows" / "render_ui_preview.exe"
    subprocess.run([str(executable)], cwd=directory, check=True)
    examples = [
        ("Natural formula with compact integral limits", "ui_calculate.bmp"),
        ("Summation with compact upper and lower limits", "ui_cw_sum_limits_typography.bmp"),
        ("Product with compact upper and lower limits", "ui_cw_product_limits_typography.bmp"),
        ("Summation lower-limit cursor", "ui_cw_sum_lower_limit_cursor.bmp"),
        ("Summation upper-limit cursor", "ui_cw_sum_upper_limit_cursor.bmp"),
        ("Natural fraction / pi", "ui_cw_pi.bmp"),
        ("Simplified radicals", "ui_cw_radical.bmp"),
        ("Logarithm with a base", "ui_cw_log.bmp"),
        ("Summation template", "ui_cw_sum.bmp"),
        ("Derivative template", "ui_cw_derivative.bmp"),
        ("Function table", "ui_cw_table.bmp"),
        ("Function table scientific x edit", "ui_cw_table_cell_scientific.bmp"),
        ("Table tools", "ui_cw_table_tools.bmp"),
        ("English table tools", "ui_cw_table_tools_en.bmp"),
        ("Table verification tools", "ui_cw_table_tools_verify.bmp"),
        ("Table verification cells", "ui_cw_table_verify.bmp"),
        ("Table verification result", "ui_cw_table_verify_feedback.bmp"),
        ("Table type", "ui_cw_table_type.bmp"),
        ("Table range", "ui_cw_table_range.bmp"),
        ("Chinese catalog", "ui_cw_catalog.bmp"),
        ("Catalog with available result format", "ui_cw_catalog_result.bmp"),
        ("Function categories: Chinese", "ui_cw_function_categories_cn.bmp"),
        ("Function categories: English", "ui_cw_function_categories_en.bmp"),
        ("Function catalog: Chinese", "ui_cw_functions_cn.bmp"),
        ("Function catalog: English", "ui_cw_functions_en.bmp"),
        ("Scientific constant categories", "ui_cw_constants.bmp"),
        ("General constants", "ui_cw_constants_general.bmp"),
        ("Unit conversion categories", "ui_cw_conversion_categories.bmp"),
        ("Temperature conversions", "ui_cw_conversions.bmp"),
        ("Complex polar output", "ui_cw_complex_polar_result.bmp"),
        ("D991 extension launcher", "ui_d991_extensions.bmp"),
        ("D991 tools entry", "ui_d991_extensions_tools_entry.bmp"),
        ("D991 tools", "ui_d991_tools.bmp"),
        ("English catalog", "ui_cw_catalog_en.bmp"),
        ("English tools catalog", "ui_cw_tools_catalog_en.bmp"),
        ("Base-N bitwise catalog", "ui_cw_base_logic_menu.bmp"),
        ("Base-N radix prefixes", "ui_cw_base_prefix_menu.bmp"),
        ("Engineering symbols", "ui_cw_engineering_symbols.bmp"),
        ("Engineering catalog entry", "ui_cw_engineering_catalog_entry.bmp"),
        ("Engineering prefix input", "ui_cw_engineering_prefix_expression.bmp"),
        ("Result format menu", "ui_cw_format.bmp"),
        ("Statistics editor", "ui_cw_statistics_editor.bmp"),
        ("English statistics frequency error", "ui_cw_statistics_frequency_error_en.bmp"),
        ("Statistics scientific cell edit", "ui_cw_statistics_cell_scientific.bmp"),
        ("Statistics editor scrolling", "ui_cw_statistics_editor_scrolled.bmp"),
        ("Statistics editor last row", "ui_cw_statistics_editor_last_page.bmp"),
        ("Statistics actions", "ui_cw_statistics_actions.bmp"),
        ("Statistics tools", "ui_cw_statistics_options.bmp"),
        ("Statistics edit tools", "ui_cw_statistics_edit_tools.bmp"),
        ("English statistics editor actions", "ui_cw_statistics_actions_en.bmp"),
        ("English statistics calculation actions", "ui_cw_statistics_calc_actions_en.bmp"),
        ("Statistics sort tools", "ui_cw_statistics_sort_tools.bmp"),
        ("Regression options 1", "ui_cw_statistics_regression_1.bmp"),
        ("Regression options 2", "ui_cw_statistics_regression_2.bmp"),
        ("Statistics calculation", "ui_cw_statistics_calc.bmp"),
        ("Statistics calculation menu", "ui_cw_statistics_calc_actions.bmp"),
        ("Calculation regression selector 1", "ui_cw_statistics_calc_regression_1.bmp"),
        ("Calculation regression selector 2", "ui_cw_statistics_calc_regression_2.bmp"),
        ("Statistics catalog", "ui_cw_statistics_catalog.bmp"),
        ("Regression estimates", "ui_cw_statistics_estimate.bmp"),
        ("Regression results", "ui_cw_statistics_regression_result.bmp"),
        ("Statistics summary", "ui_cw_statistics_summary.bmp"),
        ("Statistics variance", "ui_cw_statistics_summary_variance.bmp"),
        ("Matrix variables", "ui_cw_matrix_targets.bmp"),
        ("Matrix actions", "ui_cw_matrix_target_options.bmp"),
        ("Matrix dimensions", "ui_cw_matrix_dimensions.bmp"),
        ("Matrix editor", "ui_cw_matrix_editor.bmp"),
        ("Matrix scientific cell edit", "ui_cw_matrix_editor_scientific.bmp"),
        ("MatAns viewer", "ui_cw_matans_viewer.bmp"),
        ("Matrix menu", "ui_cw_matrix_menu.bmp"),
        ("English matrix menu", "ui_cw_matrix_menu_en.bmp"),
        ("Matrix Abs menu", "ui_cw_matrix_abs_menu.bmp"),
        ("Vector variables", "ui_cw_vector_targets.bmp"),
        ("English vector variables", "ui_cw_vector_targets_en.bmp"),
        ("Vector target options", "ui_cw_vector_target_options.bmp"),
        ("English vector target options", "ui_cw_vector_target_options_en.bmp"),
        ("Vector dimensions", "ui_cw_vector_dimensions.bmp"),
        ("English vector dimensions", "ui_cw_vector_dimensions_en.bmp"),
        ("Vector editor", "ui_cw_vector_editor.bmp"),
        ("English vector editor", "ui_cw_vector_editor_en.bmp"),
        ("VctAns viewer", "ui_cw_vector_ans.bmp"),
        ("Vector catalog", "ui_cw_vector_catalog.bmp"),
        ("Equation SOLVE target variable", "ui_cw_equation_solve_target.bmp"),
        ("Equation SOLVE initial value", "ui_cw_equation_solve_initial.bmp"),
        ("Equation SOLVE result and residual", "ui_cw_equation_solve_result.bmp"),
        ("Equation SOLVE running", "ui_cw_equation_solve_running.bmp"),
        ("English Equation SOLVE running", "ui_cw_equation_solve_running_en.bmp"),
        ("Integral running", "ui_cw_integral_running.bmp"),
        ("Derivative running", "ui_cw_derivative_running.bmp"),
        ("English derivative running", "ui_cw_derivative_running_en.bmp"),
        ("Summation running", "ui_cw_sum_running.bmp"),
        ("Product running", "ui_cw_product_running.bmp"),
        ("English summation running", "ui_cw_sum_running_en.bmp"),
        ("English product running", "ui_cw_product_running_en.bmp"),
        ("Nested calculus unavailable", "ui_cw_calculus_combination_error.bmp"),
        ("English nested calculus unavailable", "ui_cw_calculus_combination_error_en.bmp"),
        ("Unsupported calculation error", "ui_cw_unsupported_operation_error.bmp"),
        ("English unsupported calculation error", "ui_cw_unsupported_operation_error_en.bmp"),
        ("Equation SOLVE continue prompt", "ui_cw_equation_solve_continue.bmp"),
        ("Equation system size menu", "ui_cw_equation_size_linear.bmp"),
        ("English equation type menu", "ui_cw_equation_type_system_en.bmp"),
        ("Linear equation coefficient editor", "ui_cw_equation_coefficients_linear.bmp"),
        ("Linear system: four unknowns", "ui_cw_equation_coefficients_linear_4unknown.bmp"),
        ("Polynomial coefficient editor", "ui_cw_equation_coefficients_polynomial.bmp"),
        ("Equation coefficient scientific edit", "ui_cw_equation_coefficient_scientific.bmp"),
        ("Inequality degree menu", "ui_cw_inequality_degree.bmp"),
        ("Inequality relation menu", "ui_cw_inequality_relation.bmp"),
        ("Inequality coefficient editor", "ui_cw_inequality_coefficients.bmp"),
        ("Inequality intervals", "ui_cw_inequality_result.bmp"),
        ("Ratio form selector", "ui_cw_ratio_type.bmp"),
        ("Ratio A:B=X:D entries", "ui_cw_ratio_x_over_d.bmp"),
        ("Ratio A:B=C:X entries", "ui_cw_ratio_c_over_x.bmp"),
        ("Ratio solution", "ui_cw_ratio_result.bmp"),
        ("Equation complex roots", "ui_cw_equation_complex_roots.bmp"),
        ("Equation root format menu", "ui_cw_equation_format.bmp"),
        ("Equation verification menu", "ui_cw_equation_verify_menu.bmp"),
        ("Equation verification input", "ui_cw_equation_verify_input.bmp"),
        ("Equation verification result", "ui_cw_equation_verify_feedback.bmp"),
        ("Equation verified answer", "ui_cw_equation_verify_answer.bmp"),
        ("Confirmed equation solution", "ui_cw_equation_verify_solved.bmp"),
        ("Settings root", "ui_cw_setup_root.bmp"),
        ("Calculation settings", "ui_cw_calc_settings.bmp"),
        ("Complex result setting", "ui_cw_complex_result_setting.bmp"),
        ("System settings", "ui_cw_system_settings.bmp"),
        ("Settings root: English", "ui_cw_setup_root_en.bmp"),
        ("Language setting: English", "ui_cw_language_en.bmp"),
        ("Settings: reset entry", "ui_cw_setup_reset.bmp"),
        ("Settings: multiline font", "ui_cw_multiline_font_setting.bmp"),
        ("Reset choices", "ui_cw_reset_options.bmp"),
        ("Reset confirmation", "ui_cw_reset_confirm.bmp"),
        ("Calculate tools", "ui_cw_calculate_tools.bmp"),
        ("Manual fraction", "ui_cw_manual_fraction.bmp"),
        ("Manual Simp result", "ui_cw_manual_simp.bmp"),
        ("Line input: normal font", "ui_cw_multiline_normal.bmp"),
        ("Line input: small font", "ui_cw_multiline_small.bmp"),
    ]
    panels = [(label, Image.open(directory / filename).convert("RGB"))
              for label, filename in examples]
    width, height = panels[0][1].size
    margin, caption, gap = 20, 34, 18
    rows = (len(panels) + 1) // 2
    sheet = Image.new("RGB", (width * 2 + margin * 2 + gap,
                               (height + caption + gap) * rows + margin * 2), "#f5f5f2")
    draw = ImageDraw.Draw(sheet)
    try:
        font = ImageFont.truetype("C:/Windows/Fonts/arial.ttf", 22)
    except OSError:
        font = ImageFont.load_default()
    for index, (label, panel) in enumerate(panels):
        x = margin + (index % 2) * (width + gap)
        y = margin + (index // 2) * (height + caption + gap)
        draw.text((x, y), label, fill="#222222", font=font)
        sheet.paste(panel, (x, y + caption))
    output = directory / "fx991cw_overview.png"
    sheet.save(output)
    print(output)


if __name__ == "__main__":
    main()
