//! Tiny ROM diagrams, drawn only when the document viewport changes.
//! Coordinates and shared text baselines are independent of any textbook values.
#[derive(Clone,Copy)]
struct Op { kind:u8, p:[i16;4], text:&'static [u8] }
const fn l(x:i16,y:i16,u:i16,v:i16)->Op {Op{kind:1,p:[x,y,u,v],text:b"\0"}}
const fn r(x:i16,y:i16,w:i16,h:i16)->Op {Op{kind:2,p:[x,y,w,h],text:b"\0"}}
const fn t(x:i16,y:i16,s:&'static [u8])->Op {Op{kind:3,p:[x,y,0,0],text:s}}
const fn c(x:i16,y:i16,w:i16,h:i16,s:&'static [u8])->Op {Op{kind:4,p:[x,y,w,h],text:s}}
const Q04_TABLE:&[Op]=&[
 l(28,0,28,41),l(80,0,80,41),l(132,0,132,41),l(0,10,185,10),
 c(2,0,26,10,"型别\0".as_bytes()),c(29,0,51,10,"阶跃\0".as_bytes()),
 c(81,0,51,10,"斜坡\0".as_bytes()),c(133,0,55,10,"二次\0".as_bytes()),
 c(2,12,26,10,"0型\0".as_bytes()),c(29,12,51,10,"有限\0".as_bytes()),c(81,12,51,10,"∞\0".as_bytes()),c(133,12,55,10,"∞\0".as_bytes()),
 c(2,22,26,10,"1型\0".as_bytes()),c(29,22,51,10,b"0\0"),c(81,22,51,10,"有限\0".as_bytes()),c(133,22,55,10,"∞\0".as_bytes()),
 c(2,32,26,10,"2型\0".as_bytes()),c(29,32,51,10,b"0\0"),c(81,32,51,10,b"0\0"),c(133,32,55,10,"有限\0".as_bytes())
];
const Q15_RESPONSE:&[Op]=&[
 l(10,1,10,25),l(10,25,181,25),t(1,8,b"y\0"),t(182,26,b"t\0"),
 l(10,25,24,20),l(24,20,37,8),l(37,8,50,2),l(50,2,64,8),
 l(64,8,78,13),l(78,13,96,16),l(96,16,118,14),l(118,14,142,13),l(142,13,181,13),
 l(50,2,50,24),l(146,13,146,24),t(54,20,b"tp\0"),t(72,8,b"Mp\0"),t(130,8,b"ts\0"),t(158,8,"示意\0".as_bytes())
];
pub(crate) const FEEDBACK_SIMPLE_KIND: u8 = 42;
const FEEDBACK_SIMPLE:&[Op]=&[
 t(0,9,b"R\0"),l(7,11,18,11),r(18,8,8,8),t(20,14,b"+\0"),
 l(26,11,58,11),r(58,4,48,15),t(75,14,b"G(s)\0"),
 l(106,11,177,11),l(155,11,155,26),l(155,26,22,26),l(22,26,22,16),
 t(112,22,b"H(s)\0"),t(25,23,b"-\0"),l(21,20,22,16),l(23,20,22,16),
 l(173,8,177,11),l(173,14,177,11),t(181,15,b"Y\0")
];
const MECHANICAL_COMPACT:&[Op]=&[
 l(4,0,4,25),l(5,6,22,6),l(22,6,27,3),l(27,3,33,9),l(33,9,39,3),
 l(39,3,45,9),l(45,9,51,6),l(51,6,62,6),l(62,6,72,6),
 r(72,3,34,18),t(84,16,b"m\0"),
 l(5,23,22,23),r(22,19,18,7),l(40,23,62,23),l(62,23,72,17),
 t(31,16,b"k\0"),t(52,18,b"c\0"),
 l(106,12,128,12),l(123,9,128,12),l(123,15,128,12),t(111,9,b"F\0"),
 l(126,25,158,25),l(154,22,158,25),l(154,27,158,25),t(161,27,b"x\0")
];
const BODE_Q12:&[Op]=&[
 l(12,0,12,20),l(12,20,182,20),
 l(16,5,55,11),l(55,11,96,11),l(96,11,132,14),l(132,14,172,18),
 t(18,18,b"-20\0"),t(74,8,b"0\0"),t(98,8,b"-20\0"),t(140,8,b"-40\0"),
 t(55,29,b"w1\0"),t(96,29,b"w2\0"),t(132,29,b"w3\0")
];
const PHASOR:&[Op]=&[
 l(18,22,86,22),l(18,22,18,0),l(18,22,68,3),
 l(63,4,68,3),l(65,8,68,3),
 t(90,26,b"Re\0"),t(22,8,b"Im\0"),t(40,10,b"A\0"),
 t(112,12,"|L|：长度\0".as_bytes()),t(112,23,"φ：方向\0".as_bytes())
];
const SHIFT_COMPACT:&[Op]=&[
 l(5,13,184,13),l(128,0,128,24),l(72,8,72,16),
 t(132,8,b"Im\0"),t(174,25,b"Re\0"),
 t(65,25,"-α\0".as_bytes()),t(5,25,"稳定区\0".as_bytes())
];
pub(crate) const NYQUIST_ENCIRCLEMENT_KIND: u8 = 47;
const NYQUIST_ENCIRCLEMENT: &[Op] = &[
    // Axes, origin, and the point whose encirclement is counted.
    l(14, 19, 148, 19), l(143, 16, 148, 19), l(143, 22, 148, 19),
    l(120, 1, 120, 35), l(117, 5, 120, 1), l(123, 5, 120, 1),
    t(152, 22, b"Re\0"), t(125, 10, b"Im\0"), t(123, 30, b"0\0"),
    r(68, 18, 2, 2), t(63, 31, b"-1\0"),
    // The arrow on the upper branch points clockwise around (-1, 0).
    l(36, 19, 40, 11), l(40, 11, 51, 5), l(51, 5, 69, 3),
    l(69, 3, 87, 5), l(87, 5, 98, 11), l(98, 11, 102, 19),
    l(91, 11, 98, 11), l(98, 5, 98, 11),
    l(102, 19, 98, 27), l(98, 27, 87, 33), l(87, 33, 69, 35),
    l(69, 35, 51, 33), l(51, 33, 40, 27), l(40, 27, 36, 19),
    t(144, 35, "顺时针\0".as_bytes()),
];
fn ops(kind:u8)->&'static [Op] {match kind {40=>Q04_TABLE,41=>Q15_RESPONSE,FEEDBACK_SIMPLE_KIND=>FEEDBACK_SIMPLE,43=>MECHANICAL_COMPACT,44=>BODE_Q12,45=>PHASOR,46=>SHIFT_COMPACT,NYQUIST_ENCIRCLEMENT_KIND=>NYQUIST_ENCIRCLEMENT,_=>&[]}}
#[no_mangle]
pub extern "C" fn cn_rust_course_figure_height(kind:u8)->u16 {match kind {FEEDBACK_SIMPLE_KIND|43|45=>28,44=>30,46=>26,40=>42,41=>28,NYQUIST_ENCIRCLEMENT_KIND=>39,_=>0}}
#[no_mangle]
pub unsafe extern "C" fn cn_rust_course_figure_op(kind:u8,index:u32,p:*mut i16,label:*mut *const u8)->u8 {
    let Some(op)=ops(kind).get(index as usize) else {return 0;};
    if p.is_null() || label.is_null() {return 0;}
    core::ptr::copy_nonoverlapping(op.p.as_ptr(),p,4);*label=op.text.as_ptr();op.kind
}
