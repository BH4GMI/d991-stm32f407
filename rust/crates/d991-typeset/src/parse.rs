//! `$...$` 内容的解析器。
//!
//! 逐行对照 `driver/calculator_ui_latex.c` 的 `parse_*` 系列:命令表、判定
//! 顺序和"第一个错误优先"的语义都保持不变。顺序有语义 —— 例如 `\le` 必须
//! 让位于 `\leftarrow`,`\in` 必须让位于 `\infty`,`\int`,靠的是"命令名后面
//! 不允许紧跟小写字母"这条规则,而不是表的排列顺序。
//!
//! 解析不递归进栈:调用深度等于花括号嵌套层数,和 C 基线一致。

use crate::arena::{
    Array, Document, MAX_ARRAYS, MAX_COLUMNS, MAX_INPUT, MAX_NODES, MAX_ROWS, MAX_TEXT, NODE_ARRAY,
    NODE_FRACTION, NODE_ROOT, NODE_ROW, NODE_SCRIPT, NODE_TEXT, NODE_DOTS, NONE, STATUS_CAPACITY, STATUS_OK,
    STATUS_SYNTAX, STATUS_UNSUPPORTED,
};

const SCRIPT_BOTH: u8 = 2;

/// 命令到字符的映射。字符一律用 UTF-8 字面量写,与 C 表里的 `\xNN` 逐字节
/// 相同(C 用转义只是为了让源码全是 ASCII)。
const SYMBOLS: &[(&[u8], &[u8])] = &[
    (b"times", "×".as_bytes()),
    (b"cdot", "·".as_bytes()),
    (b"le", "≤".as_bytes()),
    (b"ge", "≥".as_bytes()),
    (b"neq", "≠".as_bytes()),
    (b"pi", "π".as_bytes()),
    (b"omega", "ω".as_bytes()),
    (b"alpha", "α".as_bytes()),
    (b"beta", "β".as_bytes()),
    (b"gamma", "γ".as_bytes()),
    (b"delta", "δ".as_bytes()),
    (b"epsilon", "ε".as_bytes()),
    (b"zeta", "ζ".as_bytes()),
    (b"eta", "η".as_bytes()),
    (b"theta", "θ".as_bytes()),
    (b"lambda", "λ".as_bytes()),
    (b"mu", "μ".as_bytes()),
    (b"nu", "ν".as_bytes()),
    (b"xi", "ξ".as_bytes()),
    (b"rho", "ρ".as_bytes()),
    (b"sigma", "σ".as_bytes()),
    (b"tau", "τ".as_bytes()),
    (b"upsilon", "υ".as_bytes()),
    (b"phi", "φ".as_bytes()),
    (b"chi", "χ".as_bytes()),
    (b"psi", "ψ".as_bytes()),
    (b"Gamma", "Γ".as_bytes()),
    (b"Delta", "Δ".as_bytes()),
    (b"Theta", "Θ".as_bytes()),
    (b"Lambda", "Λ".as_bytes()),
    (b"Xi", "Ξ".as_bytes()),
    (b"Pi", "Π".as_bytes()),
    (b"Sigma", "Σ".as_bytes()),
    (b"Phi", "Φ".as_bytes()),
    (b"Psi", "Ψ".as_bytes()),
    (b"Omega", "Ω".as_bytes()),
    (b"pm", "±".as_bytes()),
    (b"mp", "∓".as_bytes()),
    (b"div", "÷".as_bytes()),
    (b"approx", "≈".as_bytes()),
    (b"equiv", "≡".as_bytes()),
    (b"propto", "∝".as_bytes()),
    (b"infty", "∞".as_bytes()),
    (b"leq", "≤".as_bytes()),
    (b"geq", "≥".as_bytes()),
    (b"ne", "≠".as_bytes()),
    (b"angle", "∠".as_bytes()),
    (b"sum", "∑".as_bytes()),
    (b"prod", "∏".as_bytes()),
    (b"int", "∫".as_bytes()),
    (b"partial", "∂".as_bytes()),
    (b"nabla", "∇".as_bytes()),
    (b"in", "∈".as_bytes()),
    (b"cap", "∩".as_bytes()),
    (b"cup", "∪".as_bytes()),
    (b"land", "∧".as_bytes()),
    (b"lor", "∨".as_bytes()),
    (b"therefore", "∴".as_bytes()),
    (b"because", "∵".as_bytes()),
    (b"leftarrow", "←".as_bytes()),
    (b"rightarrow", "→".as_bytes()),
    (b"uparrow", "↑".as_bytes()),
    (b"downarrow", "↓".as_bytes()),
    (b"leftrightarrow", "↔".as_bytes()),
    (b"Leftarrow", "⇐".as_bytes()),
    (b"Rightarrow", "⇒".as_bytes()),
    (b"Leftrightarrow", "⇔".as_bytes()),
    (b"ldots", "…".as_bytes()),
    (b"cdots", "⋯".as_bytes()),
];

/// 直立多字母标签:`\mathrm{Im}`、`\operatorname{sgn}`。
const UPRIGHT: &[&[u8]] = &[b"operatorname", b"mathrm"];

/// TeX 间距命令:em quad 两个字形推进,thin space 一个。
const SPACING: &[(&[u8], u8)] = &[(b"qquad", 4), (b"quad", 2), (b",", 1), (b";", 2), (b":", 1)];

/// 函数名不是特殊字形,只是一串必须按单词读的字母。
const FUNCTIONS: &[&[u8]] = &[
    b"arcsin", b"arccos", b"arctan", b"sinh", b"cosh", b"tanh", b"lim", b"lg", b"log", b"ln",
    b"arg", b"sin", b"cos", b"tan", b"exp", b"max", b"min", b"det", b"sgn",
];

pub struct Parser<'a> {
    doc: &'a mut Document,
    src: &'a [u8],
    pos: usize,
    status: u8,
    /// 第一个错误发生的字节位置,回填到 C 的 calculator_ui_latex_error_t。
    fail_offset: usize,
}

impl<'a> Parser<'a> {
    /// 解析一份公式源码。返回状态码(`STATUS_*`),结果留在 `doc` 内。
    pub fn parse(doc: &'a mut Document, src: &'a [u8]) -> u8 {
        Parser::parse_detailed(doc, src).0
    }

    /// 同 [`Parser::parse`],额外返回第一个错误的字节偏移(回填给 C 的诊断)。
    pub fn parse_detailed(doc: &'a mut Document, src: &'a [u8]) -> (u8, u16) {
        if src.is_empty() {
            return (STATUS_SYNTAX, 0);
        }
        if src.len() > MAX_INPUT {
            return (STATUS_CAPACITY, 0);
        }
        doc.reset();
        let mut parser = Parser {
            doc,
            src,
            pos: 0,
            status: STATUS_OK,
            fail_offset: 0,
        };
        let root = parser.parse_sequence(false, false);
        parser.doc.root = root;
        if parser.status == STATUS_OK && parser.pos != parser.src.len() {
            parser.fail(STATUS_SYNTAX);
        }
        let offset = parser.fail_offset.min(u16::MAX as usize) as u16;
        (parser.status, offset)
    }

    #[inline]
    fn at(&self, index: usize) -> u8 {
        self.src.get(index).copied().unwrap_or(0)
    }

    #[inline]
    fn starts_with(&self, value: &[u8]) -> bool {
        self.src[self.pos.min(self.src.len())..].starts_with(value)
    }

    /// 第一个错误优先:后续失败不覆盖已经记录的状态。
    fn fail(&mut self, status: u8) {
        if self.status == STATUS_OK {
            self.status = status;
            self.fail_offset = self.pos;
        }
    }

    fn allocate_node(&mut self, kind: u8) -> u16 {
        if self.doc.node_count as usize >= MAX_NODES {
            self.fail(STATUS_CAPACITY);
            return NONE;
        }
        let index = self.doc.node_count;
        self.doc.node_count += 1;
        let node = &mut self.doc.nodes[index as usize];
        node.first = NONE;
        node.second = NONE;
        node.next = NONE;
        node.text_offset = 0;
        node.metrics = Default::default();
        node.node_type = kind;
        node.option = 0;
        index
    }

    fn add_text_lit(&mut self, bytes: &[u8]) -> u16 {
        let used = self.doc.text_used as usize;
        if bytes.len() + 1 > MAX_TEXT - used {
            self.fail(STATUS_CAPACITY);
            return NONE;
        }
        let index = self.allocate_node(NODE_TEXT);
        if index == NONE {
            return NONE;
        }
        self.doc.text[used..used + bytes.len()].copy_from_slice(bytes);
        self.doc.text[used + bytes.len()] = 0;
        self.doc.text_used = (used + bytes.len() + 1) as u16;
        self.doc.node_mut(index).text_offset = used as u16;
        index
    }

    fn add_text_src(&mut self, start: usize, len: usize) -> u16 {
        if len == 0 {
            self.fail(STATUS_SYNTAX);
            return NONE;
        }
        let used = self.doc.text_used as usize;
        if len + 1 > MAX_TEXT - used {
            self.fail(STATUS_CAPACITY);
            return NONE;
        }
        let index = self.allocate_node(NODE_TEXT);
        if index == NONE {
            return NONE;
        }
        self.doc.text[used..used + len].copy_from_slice(&self.src[start..start + len]);
        self.doc.text[used + len] = 0;
        self.doc.text_used = (used + len + 1) as u16;
        self.doc.node_mut(index).text_offset = used as u16;
        index
    }

    fn parse_required_group(&mut self) -> u16 {
        if self.at(self.pos) != b'{' {
            self.fail(STATUS_SYNTAX);
            return NONE;
        }
        self.pos += 1;
        let result = self.parse_sequence(true, false);
        if self.status != STATUS_OK {
            return NONE;
        }
        if self.at(self.pos) != b'}' {
            self.fail(STATUS_SYNTAX);
            return NONE;
        }
        self.pos += 1;
        result
    }

    fn parse_alignment(&mut self, array: usize) -> bool {
        let mut have_column = false;
        if self.at(self.pos) != b'{' {
            return false;
        }
        self.pos += 1;
        while self.at(self.pos) != 0 && self.at(self.pos) != b'}' {
            let value = self.at(self.pos);
            self.pos += 1;
            if value == b'|' {
                if !have_column {
                    return false;
                }
                let columns = self.doc.arrays[array].columns;
                self.doc.arrays[array].rules_after |= 1u8 << (columns - 1);
                continue;
            }
            if value != b'l' && value != b'c' && value != b'r' {
                return false;
            }
            if self.doc.arrays[array].columns as usize >= MAX_COLUMNS {
                return false;
            }
            let columns = self.doc.arrays[array].columns as usize;
            self.doc.arrays[array].alignment[columns] = value;
            self.doc.arrays[array].columns += 1;
            have_column = true;
        }
        if self.at(self.pos) != b'}' || self.doc.arrays[array].columns == 0 {
            return false;
        }
        self.pos += 1;
        true
    }

    fn parse_array(&mut self) -> u16 {
        if !self.starts_with(b"{array}") {
            self.fail(STATUS_UNSUPPORTED);
            return NONE;
        }
        self.pos += 7;
        if self.doc.array_count as usize >= MAX_ARRAYS {
            self.fail(STATUS_CAPACITY);
            return NONE;
        }
        let array = self.doc.array_count as usize;
        self.doc.arrays[array] = Array {
            cells: [[NONE; MAX_COLUMNS]; MAX_ROWS],
            column_widths: [0; MAX_COLUMNS],
            row_heights: [0; MAX_ROWS],
            row_baselines: [0; MAX_ROWS],
            alignment: [0; MAX_COLUMNS],
            rows: 0,
            columns: 0,
            rules_after: 0,
            row_rules: 0,
        };
        if !self.parse_alignment(array) {
            self.fail(STATUS_SYNTAX);
            return NONE;
        }
        let node_index = self.allocate_node(NODE_ARRAY);
        if node_index == NONE {
            return NONE;
        }
        self.doc.node_mut(node_index).option = self.doc.array_count;
        self.doc.array_count += 1;
        let mut row = 0u8;
        let mut column = 0u8;
        while self.status == STATUS_OK {
            if row as usize > MAX_ROWS {
                self.fail(STATUS_CAPACITY);
                break;
            }
            if column == 0 && self.starts_with(b"\\hline") {
                self.doc.arrays[array].row_rules |= 1 << row;
                self.pos += 6;
                while self.at(self.pos).is_ascii_whitespace() {
                    self.pos += 1;
                }
                continue;
            }
            // A final row separator followed by a rule/end does not add a blank row.
            if column == 0 && row > 0 && self.starts_with(b"\\end{array}") {
                self.pos += 11;
                self.doc.arrays[array].rows = row;
                return node_index;
            }
            if row as usize >= MAX_ROWS || column >= self.doc.arrays[array].columns {
                self.fail(STATUS_CAPACITY);
                break;
            }
            let cell = self.parse_sequence(false, true);
            if cell == NONE {
                break;
            }
            self.doc.arrays[array].cells[row as usize][column as usize] = cell;
            if self.at(self.pos) == b'&' {
                self.pos += 1;
                column += 1;
                continue;
            }
            if self.starts_with(b"\\\\") {
                self.pos += 2;
                row += 1;
                column = 0;
                continue;
            }
            if self.starts_with(b"\\end{array}") {
                self.pos += 11;
                self.doc.arrays[array].rows = row + 1;
                return node_index;
            }
            self.fail(STATUS_SYNTAX);
        }
        NONE
    }

    fn parse_command(&mut self) -> u16 {
        self.pos += 1;
        for (name,count) in [(b"dddot" as &[u8],3),(b"ddot",2),(b"dot",1)] {
            if self.starts_with(name) {
                self.pos+=name.len();
                let index=self.allocate_node(NODE_DOTS);
                if index==NONE {return NONE;}
                let base=self.parse_required_group();
                self.doc.node_mut(index).first=base;
                self.doc.node_mut(index).option=count;
                return if self.status==STATUS_OK {index} else {NONE};
            }
        }
        if self.starts_with(b"frac") {
            self.pos += 4;
            let node_index = self.allocate_node(NODE_FRACTION);
            if node_index == NONE {
                return NONE;
            }
            let numerator = self.parse_required_group();
            let denominator = self.parse_required_group();
            self.doc.node_mut(node_index).first = numerator;
            self.doc.node_mut(node_index).second = denominator;
            return if self.status == STATUS_OK {
                node_index
            } else {
                NONE
            };
        }
        if self.starts_with(b"sqrt") {
            self.pos += 4;
            let node_index = self.allocate_node(NODE_ROOT);
            if node_index == NONE {
                return NONE;
            }
            let radicand = self.parse_required_group();
            self.doc.node_mut(node_index).first = radicand;
            return if self.status == STATUS_OK {
                node_index
            } else {
                NONE
            };
        }
        if self.starts_with(b"begin") {
            self.pos += 5;
            return self.parse_array();
        }
        for name in UPRIGHT {
            if !self.starts_with(name) {
                continue;
            }
            self.pos += name.len();
            if self.at(self.pos) != b'{' {
                self.fail(STATUS_UNSUPPORTED);
                return NONE;
            }
            self.pos += 1;
            let start = self.pos;
            while self.at(self.pos) != 0 && self.at(self.pos) != b'}' {
                self.pos += 1;
            }
            if self.at(self.pos) != b'}' {
                self.fail(STATUS_UNSUPPORTED);
                return NONE;
            }
            let body = self.pos - start;
            self.pos += 1;
            return self.add_text_src(start, body);
        }
        for (command, spaces) in SPACING {
            if !self.starts_with(command) {
                continue;
            }
            if command[0].is_ascii_lowercase()
                && self.at(self.pos + command.len()).is_ascii_lowercase()
            {
                continue; /* 不要吃掉更长命令名的前缀 */
            }
            self.pos += command.len();
            return self.add_text_lit(&b"        "[..*spaces as usize]);
        }
        for (command, text) in SYMBOLS {
            if !self.starts_with(command) {
                continue;
            }
            if command[0].is_ascii_lowercase()
                && self.at(self.pos + command.len()).is_ascii_lowercase()
            {
                continue;
            }
            self.pos += command.len();
            return self.add_text_lit(text);
        }
        let escaped = self.at(self.pos);
        if escaped == b'{'
            || escaped == b'}'
            || escaped == b'_'
            || escaped == b'^'
            || escaped == b'&'
            || escaped == b'\\'
        {
            self.pos += 1;
            return self.add_text_lit(&[escaped][..1]);
        }
        for name in FUNCTIONS {
            if !self.starts_with(name) {
                continue;
            }
            if self.at(self.pos + name.len()).is_ascii_lowercase() {
                continue; /* 更长的命令名从这里开始 */
            }
            self.pos += name.len();
            return self.add_text_lit(name);
        }
        self.fail(STATUS_UNSUPPORTED);
        NONE
    }

    /// 多字节字符长度由首字节决定,后续字节必须都是 0x80..0xBF。
    fn utf8_fits(&self, start: usize, length: usize) -> bool {
        for index in 1..length {
            let byte = self.at(start + index);
            if byte < 0x80 || (byte & 0xc0) != 0x80 {
                return false;
            }
        }
        true
    }

    fn parse_atom(&mut self) -> u16 {
        let current = self.at(self.pos);
        if current == b'{' {
            return self.parse_required_group();
        }
        if current == b'\\' {
            return self.parse_command();
        }
        if current == 0 || current == b'}' || current == b'&' || current == b'^' || current == b'_'
        {
            self.fail(STATUS_SYNTAX);
            return NONE;
        }
        let start = self.pos;
        loop {
            let byte = self.at(self.pos);
            if byte == 0
                || byte == b'{'
                || byte == b'}'
                || byte == b'\\'
                || byte == b'&'
                || byte == b'^'
                || byte == b'_'
            {
                break;
            }
            if byte < 0x80 {
                self.pos += 1;
            } else {
                let length = if byte < 0xe0 {
                    2
                } else if byte < 0xf0 {
                    3
                } else {
                    4
                };
                if !self.utf8_fits(self.pos, length) {
                    self.fail(STATUS_SYNTAX);
                    return NONE;
                }
                self.pos += length;
            }
        }
        self.add_text_src(start, self.pos - start)
    }

    fn parse_script_atom(&mut self) -> u16 {
        let current = self.at(self.pos);
        if current == b'{' {
            return self.parse_required_group();
        }
        if current == b'\\' {
            return self.parse_command();
        }
        if current == 0 || current == b'}' || current == b'&' || current == b'^' || current == b'_'
        {
            self.fail(STATUS_SYNTAX);
            return NONE;
        }
        let length = if current < 0x80 {
            1
        } else if current < 0xe0 {
            2
        } else if current < 0xf0 {
            3
        } else {
            4
        };
        if current >= 0x80 && !self.utf8_fits(self.pos, length) {
            self.fail(STATUS_SYNTAX);
            return NONE;
        }
        let start = self.pos;
        self.pos += length;
        self.add_text_src(start, length)
    }

    fn parse_sequence(&mut self, grouped: bool, array_cell: bool) -> u16 {
        let row_index = self.allocate_node(NODE_ROW);
        if row_index == NONE {
            return NONE;
        }
        let mut tail = NONE;
        while self.status == STATUS_OK {
            let current = self.at(self.pos);
            if current == 0
                || (grouped && current == b'}')
                || (array_cell
                    && (current == b'&'
                        || self.starts_with(b"\\\\")
                        || self.starts_with(b"\\end{array}")))
            {
                break;
            }
            let mut atom = self.parse_atom();
            if atom == NONE {
                break;
            }
            if self.at(self.pos) == b'^' || self.at(self.pos) == b'_' {
                let mut upper = NONE;
                let mut lower = NONE;
                while self.at(self.pos) == b'^' || self.at(self.pos) == b'_' {
                    let is_upper = self.at(self.pos) == b'^';
                    self.pos += 1;
                    if (is_upper && upper != NONE) || (!is_upper && lower != NONE) {
                        self.fail(STATUS_SYNTAX);
                        return NONE;
                    }
                    let script = self.parse_script_atom();
                    if script == NONE {
                        return NONE;
                    }
                    if is_upper {
                        upper = script;
                    } else {
                        lower = script;
                    }
                }
                let script_node = self.allocate_node(NODE_SCRIPT);
                if script_node == NONE {
                    return NONE;
                }
                let option = if upper == NONE {
                    0
                } else if lower == NONE {
                    1
                } else {
                    SCRIPT_BOTH
                };
                {
                    let node = self.doc.node_mut(script_node);
                    node.first = atom;
                    node.second = if upper != NONE { upper } else { lower };
                    node.option = option;
                    /* 下标槽单独存:两个脚本都要绘制时 `second` 只放得下一个。 */
                    node.text_offset = lower;
                }
                atom = script_node;
            }
            if tail == NONE {
                self.doc.node_mut(row_index).first = atom;
            } else {
                self.doc.node_mut(tail).next = atom;
            }
            tail = atom;
        }
        if self.doc.node(row_index).first == NONE {
            return self.add_text_lit(b" ");
        }
        row_index
    }
}
