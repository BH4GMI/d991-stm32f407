#include "d991_sim_core.h"

#include <inttypes.h>
#include <string.h>

static const char *json_bool(bool value)
{
    return value ? "true" : "false";
}

static void json_string(FILE *stream, const char *text)
{
    fputc('"', stream);
    for (const unsigned char *p = (const unsigned char *)text; *p != '\0'; ++p) {
        if (*p == '"' || *p == '\\') fprintf(stream, "\\%c", *p);
        else if (*p < 0x20u) fprintf(stream, "\\u%04x", (unsigned)*p);
        else fputc(*p, stream);
    }
    fputc('"', stream);
}

static void json_matrix_event(FILE *stream, uint32_t code)
{
    fprintf(stream, "{\"row\":%u,\"column\":%u,\"pressed\":%s}",
            (unsigned)((code >> 8u) & 0xffu), (unsigned)(code & 0xffu),
            json_bool((code & 0x10000u) != 0u));
}

static void write_internal(FILE *stream, const d991_sim_observation_t *out)
{
    const d991_sim_snapshot_t *s = &out->screen;
    fprintf(stream, ",\"internal\":{\"boot\":%" PRIu32 ",\"frame\":%" PRIu32
            ",\"sample_age_ms\":%" PRIu64 ",\"connected\":%s,\"powered_off\":%s,"
            "\"native_active\":%s,\"stack_overflow\":%s,\"last_input\":",
            s->boot_sequence, s->frame_sequence, out->age_ms, json_bool(s->connected),
            json_bool(s->powered_off), json_bool(s->native_active),
            json_bool(s->stack_overflow || strstr(out->fault, "|stack_overflow|") != NULL));
    json_string(stream, out->last_input);
    fputs(",\"fault\":", stream);
    json_string(stream, out->fault[0] != '\0' ? out->fault : s->last_error);
    fprintf(stream, ",\"matrix_event_count\":%" PRIu32 ",\"last_matrix_event\":",
            s->matrix_event_count);
    if (s->matrix_event_count == 0u) fputs("null", stream);
    else json_matrix_event(stream, s->matrix_last_event);
    fputs(",\"last_matrix_press\":", stream);
    if (s->matrix_last_press == 0u) fputs("null", stream);
    else json_matrix_event(stream, s->matrix_last_press);
    fputs(",\"fault_last_matrix_press\":", stream);
    if (out->fault_last_matrix_press == 0u) fputs("null", stream);
    else json_matrix_event(stream, out->fault_last_matrix_press);
    fprintf(stream, ",\"queues\":{\"input\":%" PRIu32 ",\"input_dropped\":%" PRIu32
            ",\"vm\":%" PRIu32 "},\"pool_bytes\":{\"internal_used\":%" PRIu32
            ",\"internal_peak\":%" PRIu32 ",\"external_used\":%" PRIu32
            ",\"external_peak\":%" PRIu32 "},\"stack_words\":{"
            "\"free\":%" PRIu32 ",\"reserved\":%" PRIu32 ",\"used\":%" PRIu32 "}",
            s->input_queue_depth, s->input_queue_dropped, s->extension_queue_depth,
            s->pool_internal_used, s->pool_internal_high_water,
            s->pool_external_used, s->pool_external_high_water,
            s->stack_free_words, s->stack_reserved_words, s->stack_used_words);
    fputc('}', stream);
}

static void write_control(FILE *stream, const d991_sim_observation_t *out)
{
    fputs(",\"control\":", stream);
    if (!out->control_active) {
        fputs("null", stream);
        return;
    }
    const d991_sim_control_state_t *c = &out->control;
    static const char *const modes[] = {"category", "problem", "form", "result", "help", "plot", "parameter_solver", "concept_menu"};
    const char *mode = (unsigned)c->mode < sizeof(modes) / sizeof(modes[0]) ?
        modes[c->mode] : "unknown";
    fprintf(stream, "{\"page\":\"%s\",\"category_index\":%d,\"problem_index\":%d,"
            "\"problem_cursor\":%d,\"field_cursor\":%d,\"result_scroll\":%d,"
            "\"result_lines\":%d,\"fields\":[",
            mode, c->class_index, c->type_index, c->type_cursor, c->field_cursor,
            c->doc_top, c->doc_count);
    for (size_t i = 0u; i < c->field_count; ++i) {
        fputs(i == 0u ? "{\"label\":" : ",{\"label\":", stream);
        json_string(stream, c->fields[i].label);
        fputs(",\"value\":", stream);
        json_string(stream, c->fields[i].value);
        fputc('}', stream);
    }
    fputs("]}", stream);
}

void d991_sim_write_json(FILE *stream, const d991_sim_observation_t *out,
                        const char *key, unsigned step, const char *bmp)
{
    const d991_sim_snapshot_t *s = &out->screen;
    fputc('{', stream);
    if (key != NULL) {
        fprintf(stream, "\"step\":%u,\"key\":", step);
        json_string(stream, key);
        fputc(',', stream);
    }
    fprintf(stream, "\"lcd\":{\"width\":192,\"height\":64,\"on\":%s,"
            "\"screen\":%" PRIu32 ",\"app\":%" PRIu32 ",\"extension_active\":%s,"
            "\"menu_index\":%" PRIu32 ",\"base\":%" PRIu32 ",\"shift\":%s,\"expression\":",
            json_bool(s->display_enabled), s->screen, s->app, json_bool(out->extension_active),
            out->menu_index, s->base, json_bool(s->shift));
    if (out->extension_active) fputs("null,\"result_valid\":false,\"result\":null", stream);
    else {
        json_string(stream, s->expression);
        fprintf(stream, ",\"result_valid\":%s,\"result\":", json_bool(s->result_valid));
        json_string(stream, s->result);
    }
    fprintf(stream, ",\"text_truncated\":%s,\"children\":[", json_bool(out->truncated));
    for (size_t i = 0u; i < out->row_count; ++i) {
        const d991_sim_text_row_t *row = &out->rows[i];
        fprintf(stream, "%s{\"role\":\"text\",\"x\":%d,\"baseline\":%d,\"ink\":\"%s\",\"text\":",
                i == 0u ? "" : ",", row->x, row->baseline, row->black ? "black" : "white");
        json_string(stream, row->text);
        fputc('}', stream);
    }
    fputs("]}", stream);
    write_internal(stream, out);
    write_control(stream, out);
    if (bmp != NULL) {
        fputs(",\"bmp\":", stream);
        json_string(stream, bmp);
    }
    fputs("}\n", stream);
}
