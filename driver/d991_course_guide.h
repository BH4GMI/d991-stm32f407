#ifndef D991_COURSE_GUIDE_H
#define D991_COURSE_GUIDE_H
#include <stdint.h>
#include "d991_control_doc.h"
/* Q01..Q17 are type guides. Figures use fixed ROM geometry in graphic rows;
 * op=1 line endpoints, op=2 rectangle size, op=3 text at a shared baseline.
 * A zero op ends iteration. Returned labels are immutable NUL-terminated ROM. */
int32_t cn_rust_course_guide(int32_t question,cn_doc_sink_t *sink);
uint16_t cn_rust_course_figure_height(uint8_t kind);
uint8_t cn_rust_course_figure_op(uint8_t kind,uint32_t index,int16_t coordinates[4],const char **label);
/* Generic optional tools: values[4]; num/den[13] receive the actual model.
 * Q02 m,c,k; Q16/17 a,b,c,target for a*s²+b*s+c*K.
 * Q06 uses num/den as the coefficient arrays of L0 and values as A,ess,nd,dd. */
int32_t cn_rust_course_calculate(int32_t question,const double values[4],
    double num[13],double den[13],cn_doc_sink_t *sink);
#endif
