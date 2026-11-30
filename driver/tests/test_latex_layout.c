#include "calculator_ui_latex.h"
#include "calculator_ui_symbol_font.h"
#include "calculator_ui_zh9_font.h"
#include "calculator_ui_zh_font.h"
#include "../../assets/fonts/d991_symbols_10px.h"
#include "../../assets/fonts/d991_script_4x5.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static d991_lcd_t first, second;

static calculator_ui_latex_metrics_t paint(calculator_ui_latex_t *doc,
    const char *source, d991_lcd_t *lcd)
{
    calculator_ui_latex_metrics_t m;
    assert(calculator_ui_latex_parse(doc,source,NULL)==CALCULATOR_UI_LATEX_OK);
    assert(calculator_ui_latex_measure(doc,NULL,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,&m)==CALCULATOR_UI_LATEX_OK);
    d991_lcd_clear_buffer(lcd,false);
    calculator_ui_latex_draw(lcd,2,(int16_t)(m.height-1),doc,NULL,
        CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,true);
    return m;
}

static void save_preview(const d991_lcd_t *lcd,const char *directory,unsigned index)
{
    char path[512];
    unsigned x,y;
    FILE *file;
    snprintf(path,sizeof(path),"%s/math_%02u.pgm",directory,index);
    file=fopen(path,"wb");assert(file);
    fprintf(file,"P5\n192 64\n255\n");
    for(y=0;y<64;++y)for(x=0;x<192;++x)
        fputc(d991_lcd_get_raw_pixel(lcd,x,y)?0:255,file);
    fclose(file);
}

static void assert_ink_center(const d991_lcd_t *lcd,calculator_ui_rect_t box)
{
    int left=192,right=-1,top=64,bottom=-1;unsigned x,y;
    for(y=0;y<64;++y)for(x=0;x<192;++x)if(d991_lcd_get_raw_pixel(lcd,x,y)) {
        int graphics_y=(int)y-1;
        assert((int)x>=box.x&&(int)x<box.x+box.width&&graphics_y>=box.y&&graphics_y<box.y+box.height);
        if((int)x<left)left=(int)x;
        if((int)x>right)right=(int)x;
        if(graphics_y<top)top=graphics_y;
        if(graphics_y>bottom)bottom=graphics_y;
    }
    assert(right>=left&&bottom>=top);
    {int dx=(left-box.x)-(box.x+box.width-1-right);
     int dy=(top-box.y)-(box.y+box.height-1-bottom);
     assert(dx>=-1&&dx<=1&&dy>=-1&&dy<=1);}
}

static void test_label_fragment_centres(int argc,char **argv)
{
    calculator_ui_text_run_t runs[]={
        {"OPTN",NULL,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,0},
        {"目录",calculator_ui_builtin_zh_font(),CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,0},
        {" CALC",NULL,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,0},
        {"工具",calculator_ui_builtin_zh_font(),CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,0}
    };
    calculator_ui_rect_t box=calculator_ui_rect(9,6,174,16);
    unsigned i,x,y,expected=0,advance=0;
    int16_t origin=0;
    d991_lcd_clear_buffer(&first,false);
    assert(calculator_ui_view_labels(&first,box,runs,4,0,true));
    for(i=0;i<4;++i) {
        calculator_ui_ink_bounds_t b;int top=64,bottom=-1;
        assert(calculator_ui_text_ink_bounds(runs[i].text,runs[i].font,runs[i].mode,false,&b));
        if(i==0)origin=(int16_t)(box.x-b.left);
        for(y=0;y<64;++y)for(x=(unsigned)(origin+advance);x<(unsigned)(origin+advance+b.advance);++x)
            if(d991_lcd_get_raw_pixel(&first,x,y)) {
                if((int)y-1<top)top=(int)y-1;
                if((int)y-1>bottom)bottom=(int)y-1;
            }
        assert(bottom>=top);
        {int dy=(top-box.y)-(box.y+box.height-1-bottom);assert(dy>=-1&&dy<=1);}
        d991_lcd_clear_buffer(&second,false);
        calculator_ui_text_draw_clipped(&second,2,35,runs[i].text,runs[i].font,runs[i].mode,false,true);
        expected+=d991_lcd_count_on_pixels(&second);advance+=b.advance;
    }
    assert(d991_lcd_count_on_pixels(&first)==expected);
    if(argc>1)save_preview(&first,argv[1],16);
    /* An English word retains its own baseline, including its descender and
       trailing punctuation; individual letters are not separately centred. */
    runs[0].text="Hgyp.";runs[1].text="目录，";
    d991_lcd_clear_buffer(&first,false);d991_lcd_clear_buffer(&second,false);
    assert(calculator_ui_view_labels(&first,box,runs,2,1,true));
    {
        calculator_ui_text_run_t reference[2]={runs[0],runs[1]};
        int16_t t0,b0,t1,b1;
        assert(calculator_ui_text_vertical_bounds(runs[0].text,runs[0].font,runs[0].mode,&t0,&b0));
        assert(calculator_ui_text_vertical_bounds(runs[1].text,runs[1].font,runs[1].mode,&t1,&b1));
        reference[0].baseline_shift=(int16_t)((t1+b1-t0-b0)/2);
        assert(calculator_ui_view_runs(&second,box,reference,2,1,true));
        assert(memcmp(first.framebuffer,second.framebuffer,sizeof(first.framebuffer))==0);
    }
    if(argc>1)save_preview(&first,argv[1],17);
    d991_lcd_clear_buffer(&first,false);
    assert(!calculator_ui_view_labels(&first,calculator_ui_rect(0,0,192,4),runs,2,1,true));
    assert(d991_lcd_count_on_pixels(&first)==0);
    runs[0].baseline_shift=-6;
    assert(!calculator_ui_view_labels(&first,box,runs,2,1,true));
    assert(d991_lcd_count_on_pixels(&first)==0);
}

static void test_mixed_runs_boundary_conditions(void)
{
    static const char *const texts[]={
        "1","-4.5","-1E+99","0.000000001","gjpq","()[]",
        "中A1，。","ω=1.23","  =READ  ","1\x1d+2"
    };
    unsigned c;
    for(c=0;c<sizeof(texts)/sizeof(texts[0])+1u;++c) {
        calculator_ui_text_run_t runs[]={
            {c<sizeof(texts)/sizeof(texts[0])?texts[c]:"变量",calculator_ui_builtin_zh_font(),CALCULATOR_UI_TEXT_FONT_AUTO,0},
            {"",NULL,CALCULATOR_UI_TEXT_FONT_SCRIPT,-6},
            {"",NULL,CALCULATOR_UI_TEXT_FONT_SCRIPT,4}
        };
        unsigned x,y,ink,left=192,right=0,top=64,bottom=0,wi,hi,corner;
        unsigned widths[5],heights[4];
        if(c==sizeof(texts)/sizeof(texts[0])) {runs[1].text="12";runs[2].text="n";}
        d991_lcd_clear_buffer(&first,false);
        assert(calculator_ui_view_runs(&first,calculator_ui_rect(0,0,192,63),runs,3,1,true));
        ink=d991_lcd_count_on_pixels(&first);assert(ink);
        for(y=1;y<64;++y)for(x=0;x<192;++x)if(d991_lcd_get_raw_pixel(&first,x,y)) {
            if(x<left)left=x;
            if(x>right)right=x;
            if(y-1<top)top=y-1;
            if(y-1>bottom)bottom=y-1;
        }
        widths[0]=right-left;widths[1]=widths[0]+1;widths[2]=widths[1]+1;widths[3]=191;widths[4]=192;
        heights[0]=bottom-top;heights[1]=heights[0]+1;heights[2]=heights[1]+1;heights[3]=63;
        for(wi=0;wi<5;++wi)for(hi=0;hi<4;++hi)for(corner=0;corner<4;++corner) {
            calculator_ui_rect_t box=calculator_ui_rect(
                (int16_t)((corner&1u)?192-widths[wi]:0),
                (int16_t)((corner&2u)?63-heights[hi]:0),
                (uint16_t)widths[wi],(uint16_t)heights[hi]);
            bool fits=wi!=0&&hi!=0;
            d991_lcd_clear_buffer(&first,false);
            assert(calculator_ui_view_runs(&first,box,runs,3,1,true)==fits);
            assert(d991_lcd_count_on_pixels(&first)==(fits?ink:0));
            if(fits)assert_ink_center(&first,box);
            /* White selected text must have exactly the same geometry. */
            d991_lcd_clear_buffer(&second,true);
            assert(calculator_ui_view_runs(&second,box,runs,3,1,false)==fits);
            for(y=0;y<64;++y)for(x=0;x<192;++x)
                assert(d991_lcd_get_raw_pixel(&first,x,y)!=d991_lcd_get_raw_pixel(&second,x,y));
        }
    }
}

int main(int argc,char **argv)
{
    calculator_ui_latex_t document;
    calculator_ui_latex_error_t error;
    calculator_ui_latex_metrics_t metrics;

    test_mixed_runs_boundary_conditions();
    test_label_fragment_centres(argc,argv);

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
    assert(calculator_ui_latex_parse(&document,"x_{ss}=e^{\\frac{-1}{2}}",&error)==CALCULATOR_UI_LATEX_OK);
    assert(calculator_ui_latex_measure(&document,NULL,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,&metrics)==CALCULATOR_UI_LATEX_OK);
    assert(metrics.height>15&&metrics.height<64);
    {
        calculator_ui_latex_metrics_t upper=paint(&document,"x^2",&first);
        calculator_ui_latex_metrics_t pair=paint(&document,"x_n^2",&first);
        calculator_ui_latex_metrics_t reverse=paint(&document,"x^2_n",&second);
        /* Same base, shared script column, independent of source order. */
        assert(pair.width==upper.width && pair.baseline==upper.baseline);
        assert(pair.height>upper.height && pair.height<=upper.height+4);
        assert(memcmp(&pair,&reverse,sizeof(pair))==0);
        assert(memcmp(first.framebuffer,second.framebuffer,sizeof(first.framebuffer))==0);
        assert(calculator_ui_latex_parse(&document,"x^2^3",NULL)==CALCULATOR_UI_LATEX_ERROR_SYNTAX);
    }
    {
        unsigned x,y;
        bool first_row=false;
        metrics=paint(&document,"s^2+1",&first);
        /* Top-aligned formula nodes must not be moved by the text margin. */
        for(x=0;x<192;++x)if(d991_lcd_get_raw_pixel(&first,x,1))first_row=true;
        assert(first_row);
        for(y=metrics.height+1;y<64;++y)for(x=0;x<192;++x)
            assert(!d991_lcd_get_raw_pixel(&first,x,y));
    }
    {
        unsigned y,x,runs=0;
        bool previous=false;
        (void)paint(&document,"=",&first);
        for(y=0;y<64;++y) {
            bool ink=false;
            for(x=0;x<192;++x)if(d991_lcd_get_raw_pixel(&first,x,y))ink=true;
            if(ink&&!previous)++runs;
            previous=ink;
        }
        assert(runs==2); /* equals must never look like a minus sign */
    }
    {
        size_t i;
        for(i=0;i<sizeof(d991_symbol_glyphs)/sizeof(d991_symbol_glyphs[0]);++i) {
            const calculator_ui_small_glyph_t *g=calculator_ui_symbol_glyph(d991_symbol_glyphs[i].codepoint);
            unsigned row,ink=0;
            assert(g && g->height==10 && g->width>0 && g->width<=10);
            for(row=0;row<g->height;++row) {
                assert(g->rows[row]<(1u<<g->width));
                ink|=g->rows[row];
            }
            assert(ink);
        }
        for(i=32;i<127;++i) {
            char text[2]={(char)i,0};
            const calculator_ui_small_glyph_t *g=calculator_ui_small_ascii_glyph((uint32_t)i);
            calculator_ui_text_diagnostics_t d;
            if(g) {
                unsigned row;
                for(row=0;row<g->height;++row)assert(g->rows[row]<(1u<<g->width));
            }
            assert(calculator_ui_text_diagnose(text,NULL,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,&d));
            assert(d.missing_glyph_count==0);
        }
        (void)paint(&document,"\\alpha+\\beta\\leq\\infty",&first);
        (void)paint(&document,"\\sum_{i=0}^{n}x_i",&first);
        (void)paint(&document,"\\frac{\\omega_n^2}{s^2+2\\zeta\\omega_ns+\\omega_n^2}",&first);
    }
    {
        calculator_ui_flow_t flow;
        calculator_ui_rect_t header,body,old,screen=calculator_ui_rect(0,0,192,63);
        unsigned row,column;
        calculator_ui_flow_init(&flow,screen);
        assert(calculator_ui_flow_take(&flow,12,1,&header));
        old=flow.remaining;
        assert(!calculator_ui_flow_take(&flow,51,0,&body));
        assert(memcmp(&old,&flow.remaining,sizeof(old))==0);
        assert(calculator_ui_flow_take(&flow,50,0,&body));
        assert(header.y+header.height<body.y && body.y+body.height==63);
        for(row=0;row<4;++row)for(column=0;column<5;++column) {
            calculator_ui_rect_t a=calculator_ui_grid_cell(body,4,5,row,column);
            assert(calculator_ui_rect_contains(body,a));
            if(column<4) {
                calculator_ui_rect_t b=calculator_ui_grid_cell(body,4,5,row,column+1);
                assert(a.x+a.width==b.x);
            }
        }
    }
    {
        calculator_ui_rect_t box=calculator_ui_rect(10,18,90,12);
        unsigned x,y,ink=0;
        d991_lcd_clear_buffer(&first,false);
        assert(calculator_ui_view_text(&first,box,"123",NULL,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,true,false));
        for(y=0;y<64;++y)for(x=0;x<192;++x)if(d991_lcd_get_raw_pixel(&first,x,y)) {
            ++ink;
            assert(x>=10 && x<100 && y>18 && y<31);
        }
        assert(ink>0);ink=0;
        /* Fractions, scripts and radical rules obey the same component clip. */
        (void)paint(&document,"\\frac{x_n^2}{\\sqrt{1+s^2}}",&first);
        d991_lcd_clear_buffer(&first,false);
        box=calculator_ui_rect(20,12,30,20);
        calculator_ui_latex_draw_region(&first,2,40,&document,NULL,
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,true,box);
        for(y=0;y<64;++y)for(x=0;x<192;++x)if(d991_lcd_get_raw_pixel(&first,x,y)) {
            ++ink;
            assert(x>=20 && x<50 && y>=13 && y<33);
        }
        assert(ink>0);
    }
    {
        calculator_ui_surface_t surface=calculator_ui_surface_lcd(&first);
        unsigned x;
        d991_lcd_clear_buffer(&first,false);
        calculator_ui_surface_line(&surface,0,62,191,62,true);
        for(x=0;x<192;++x) {
            assert(d991_lcd_get_raw_pixel(&first,x,63));
            assert(!d991_lcd_get_raw_pixel(&first,x,0));
        }
        surface.clip=calculator_ui_rect(50,20,10,10);
        d991_lcd_clear_buffer(&first,false);
        calculator_ui_surface_line(&surface,-20,25,230,25,true);
        for(x=0;x<192;++x)assert(d991_lcd_get_raw_pixel(&first,x,26)==(x>=50&&x<60));
    }
    {
        calculator_ui_layout_node_t x = {.type=CALCULATOR_UI_LAYOUT_TEXT, .text="x"};
        calculator_ui_layout_node_t digit = {.type=CALCULATOR_UI_LAYOUT_TEXT, .text="3"};
        calculator_ui_layout_node_t power = {.type=CALCULATOR_UI_LAYOUT_POWER, .first=&x, .second=&digit};
        calculator_ui_layout_node_t point = {.type=CALCULATOR_UI_LAYOUT_TEXT, .text="-12.5"};
        calculator_ui_layout_node_t fraction = {.type=CALCULATOR_UI_LAYOUT_FRACTION, .first=&power, .second=&digit};
        calculator_ui_layout_node_t derivative = {.type=CALCULATOR_UI_LAYOUT_DERIVATIVE, .first=&power, .second=&point};
        unsigned variant, px, py;
        for (variant=0; variant<2; ++variant) {
            calculator_ui_derivative_geometry_t g;
            calculator_ui_document_metrics_t size;
            unsigned ink=0;
            if (variant) derivative.first=&fraction;
            calculator_ui_derivative_geometry(&derivative,NULL,CALCULATOR_UI_TEXT_FONT_MIXED,&g);
            assert(calculator_ui_document_measure(&derivative,NULL,CALCULATOR_UI_TEXT_FONT_MIXED,&size));
            assert(size.width==g.size.width && size.height==g.size.height);
            assert(g.function_x>g.operator_width && g.point_x>g.bar_x+2u);
            assert(g.bracket_bottom<size.height && g.point_y>=g.bracket_top);
            d991_lcd_clear_buffer(&first,false);
            calculator_ui_document_draw(&first,2,(int16_t)(size.height+2u),&derivative,NULL,
                CALCULATOR_UI_TEXT_FONT_MIXED,true);
            for(py=0;py<64;++py) for(px=0;px<192;++px)
                if(d991_lcd_get_raw_pixel(&first,px,py)) {
                    ++ink;
                    assert(px>=2 && px<2u+size.width && py>=4 && py<4u+size.height);
                }
            assert(ink>0);
        }
    }
    {
        calculator_ui_latex_metrics_t plain=paint(&document,
            "\\begin{array}{lrr}s^2&1&2\\\\s^1&3&0\\\\s^0&2&0\\end{array}",&first);
        calculator_ui_latex_metrics_t ruled=paint(&document,
            "\\begin{array}{l|rr}\\hline s^2&1&2\\\\s^1&3&0\\\\\\hline s^0&2&0\\\\\\hline\\end{array}",&second);
        const calculator_ui_latex_array_t *a=&document.arrays[0];
        unsigned x,y,rule_x=2u+a->column_widths[0]+4u;
        unsigned middle_y=5u+a->row_heights[0]+a->row_heights[1];
        assert(a->rows==3 && a->row_rules==((1u<<0)|(1u<<2)|(1u<<3)));
        assert(a->rules_after==1u);
        assert(ruled.height==plain.height+9u && ruled.width==plain.width+3u);
        for(x=2;x<2u+ruled.width;++x) {
            assert(d991_lcd_get_raw_pixel(&second,x,2));
            assert(d991_lcd_get_raw_pixel(&second,x,middle_y));
            assert(d991_lcd_get_raw_pixel(&second,x,ruled.height-1u));
        }
        for(y=1;y<=ruled.height;++y)assert(d991_lcd_get_raw_pixel(&second,rule_x,y));
        d991_lcd_clear_buffer(&second,false);
        calculator_ui_latex_draw_region(&second,2,(int16_t)(ruled.height-1u),&document,NULL,
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,true,calculator_ui_rect(10,5,12,10));
        for(y=0;y<64;++y)for(x=0;x<192;++x)if(d991_lcd_get_raw_pixel(&second,x,y))
            assert(x>=10&&x<22&&y>=6&&y<16);
    }
    {
        /* A comma or Unicode in a compound script must never restore body size. */
        unsigned i;
        bool checked=false;
        (void)paint(&document,"r_{3,1}",&first);
        for(i=0;i<document.node_count;++i)if(document.nodes[i].type==CALCULATOR_UI_LATEX_NODE_SCRIPT) {
            const calculator_ui_latex_node_t *script=&document.nodes[document.nodes[i].second];
            assert(script->metrics.height==5 && script->metrics.width==13);
            checked=true;
        }
        assert(checked);
        (void)paint(&document,"\\lim_{s→0}G(s)",&first);
        (void)paint(&document,"x_{α,2}^{\\frac{1}{2}}+\\sqrt{x_n}",&first);
    }
    {
        /* Both equals strokes straddle the fraction rule; side bearings isolate ink. */
        const calculator_ui_latex_node_t *row,*left,*fraction;
        unsigned axis,y;
        metrics=paint(&document,"=\\frac{1}{2}=",&first);
        row=&document.nodes[document.root];left=&document.nodes[row->first];
        fraction=&document.nodes[left->next];
        assert(fraction->type==CALCULATOR_UI_LATEX_NODE_FRACTION);
        axis=metrics.baseline-D991_MATH_AXIS+1u; /* raw LCD includes icon row */
        assert(d991_lcd_get_raw_pixel(&first,3,axis-1));
        assert(d991_lcd_get_raw_pixel(&first,3,axis+1));
        assert(!d991_lcd_get_raw_pixel(&first,3,axis));
        assert(d991_lcd_get_raw_pixel(&first,2+left->metrics.width,axis));
        for(y=1;y<=metrics.height;++y)
            assert(!d991_lcd_get_raw_pixel(&first,1+left->metrics.width,y));
        assert(!d991_lcd_get_raw_pixel(&first,2+left->metrics.width+fraction->metrics.width,axis));
    }
    {
        /* Script ink and a following plus are separated even at the exponent height. */
        unsigned x,y;
        const calculator_ui_latex_node_t *power;
        metrics=paint(&document,"s^2+5",&first);
        power=&document.nodes[document.nodes[document.root].first];
        assert(power->type==CALCULATOR_UI_LATEX_NODE_SCRIPT);
        x=1+power->metrics.width;
        for(y=1;y<=metrics.height;++y)assert(!d991_lcd_get_raw_pixel(&first,x,y));
    }
    {
        /* Read every declared script bitmap, including punctuation and Greek. */
        unsigned i,row;
        for(i=0;i<sizeof(d991_script_extra)/sizeof(d991_script_extra[0]);++i) {
            calculator_ui_glyph_t g;
            assert(calculator_ui_math_glyph_read(d991_script_extra[i].cp,true,&g));
            assert(g.height==5 && g.width==d991_script_extra[i].width);
            for(row=0;row<5;++row)assert(!(g.rows[row]&((1u<<(16-g.width))-1u)));
        }
        for(i=0;i<2;++i) {
            calculator_ui_glyph_t g;
            assert(calculator_ui_math_glyph_read(i?'(':')',false,&g));
            assert(g.width==3 && g.advance==4);
        }
        for(i=0;i<2;++i) {
            calculator_ui_glyph_t g;
            assert(calculator_ui_math_glyph_read(i?0x2192:0x2190,true,&g));
            assert(g.width==5 && g.rows[0] && g.rows[4]);
        }
    }
    {
        /* Center alignment is checked against separately rendered cells, not hashes. */
        const calculator_ui_latex_array_t *a;
        unsigned x,y;
        metrics=paint(&document,"\\begin{array}{c}1\\\\4.5\\\\0\\end{array}",&first);
        a=&document.arrays[0];
        assert(a->column_widths[0]==18);
        (void)paint(&document,"1",&second);
        for(y=1;y<=8;++y)for(x=0;x<6;++x)
            assert(d991_lcd_get_raw_pixel(&first,8+x,y)==d991_lcd_get_raw_pixel(&second,2+x,y));
    }
    {
        calculator_ui_text_run_t runs[]={
            {"变量",calculator_ui_builtin_zh_font(),CALCULATOR_UI_TEXT_FONT_AUTO,0},
            {"9+X",NULL,CALCULATOR_UI_TEXT_FONT_MATH,0},
            {"12",NULL,CALCULATOR_UI_TEXT_FONT_SCRIPT,-6},
            {"输出",calculator_ui_builtin_zh9_font(),CALCULATOR_UI_TEXT_FONT_AUTO,0}
        };
        calculator_ui_rect_t box=calculator_ui_rect(8,7,176,40);
        unsigned variant,i;
        for(variant=0;variant<6;++variant) {
            unsigned expected=0;
            if(variant==1)runs[0].font=calculator_ui_builtin_zh9_font();
            if(variant==2) {runs[0].text="";runs[1].text="=MOVE";runs[2].text="";runs[3].text="";}
            if(variant==3)runs[1].text="  =MOVE  ";
            if(variant==4)runs[1].text="1";
            if(variant==5)runs[1].text="ωn=1";
            for(i=0;i<4;++i) {
                d991_lcd_clear_buffer(&second,false);
                calculator_ui_text_draw_clipped(&second,2,35,runs[i].text,runs[i].font,runs[i].mode,false,true);
                expected+=d991_lcd_count_on_pixels(&second);
            }
            d991_lcd_clear_buffer(&first,false);
            assert(calculator_ui_view_runs(&first,box,runs,4,1,true));
            assert_ink_center(&first,box);
            assert(d991_lcd_count_on_pixels(&first)==expected);
            if(argc>1)save_preview(&first,argv[1],10+variant);
            if(variant==2)memcpy(second.framebuffer,first.framebuffer,sizeof(first.framebuffer));
            if(variant==3) {
                /* Adding blank margins must not shift the visible centered text. */
                calculator_ui_text_run_t single={"=MOVE",NULL,CALCULATOR_UI_TEXT_FONT_MATH,0};
                d991_lcd_clear_buffer(&second,false);
                assert(calculator_ui_view_runs(&second,box,&single,1,1,true));
                assert(memcmp(first.framebuffer,second.framebuffer,sizeof(first.framebuffer))==0);
            }
        }
        d991_lcd_clear_buffer(&first,false);
        assert(!calculator_ui_view_runs(&first,calculator_ui_rect(1,1,2,2),runs,4,1,true));
        assert(d991_lcd_count_on_pixels(&first)==0);
    }
    if(argc>1) {
        static const char *cases[]={
            "r_{3,1}=\\frac{4×5-1×2}{4}=4.5",
            "s^2+5s+2=0",
            "(2)\\quad \\frac{s^2+1}{s+2}=2",
            "\\begin{array}{l|cc}\\hline s^3&1&5\\\\s^2&4&2\\\\\\hline s^1&4.5&0\\\\s^0&2&0\\\\\\hline\\end{array}",
            "\\lim_{s→0}\\frac{s}{s+1}=0",
            "x_{α,2}^{\\frac{1}{2}}+\\sqrt{x_n}"
        };
        unsigned i;
        for(i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
            (void)paint(&document,cases[i],&first);
            save_preview(&first,argv[1],i);
        }
    }
    puts("latex layout tests passed");
    return 0;
}
