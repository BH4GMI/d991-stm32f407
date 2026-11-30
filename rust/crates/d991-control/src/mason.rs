//! Mason 增益公式:前向通路与规范回路的 DFS 枚举、互不接触回路集合
//! 展开、Δ = 1 - ΣL + ΣLL - ...、分子 Σ Pk Δk(直译 control_lib 的 mason.c)。

use crate::types::*;

use core::ffi::c_int;

/* --- 前向通路(简单路径 source -> sink) --- */
#[allow(clippy::too_many_arguments)]
fn dfs_paths(
    edges: &[ClbEdge],
    sink: usize,
    out: &mut ClbMasonResult,
    overflow: &mut bool,
    node: usize,
    visited: u32,
    gain: f64,
    nodes: &mut [c_int],
    depth: usize,
    edges_used: &mut [c_int],
    edge_depth: usize,
) {
    if *overflow {
        return;
    }
    if node == sink {
        if out.path_count as usize >= CLIB_MAX_PATHS {
            *overflow = true;
            return;
        }
        let p = &mut out.paths[out.path_count as usize];
        out.path_count += 1;
        p.gain = gain;
        p.node_count = depth as c_int;
        p.edge_count = edge_depth as c_int;
        p.node_mask = visited;
        p.nodes[..depth].copy_from_slice(&nodes[..depth]);
        p.edges[..edge_depth].copy_from_slice(&edges_used[..edge_depth]);
        return;
    }
    for (i, edge) in edges.iter().enumerate() {
        if edge.from as usize != node {
            continue;
        }
        let to = edge.to as u32 as usize;
        if (visited & (1u32 << to)) != 0 {
            continue;
        }
        nodes[depth] = to as c_int;
        edges_used[edge_depth] = i as c_int;
        dfs_paths(
            edges,
            sink,
            out,
            overflow,
            to,
            visited | (1u32 << to),
            gain * edge.gain,
            nodes,
            depth + 1,
            edges_used,
            edge_depth + 1,
        );
    }
}

/* --- 回路(规范起点 = 最小节点) --- */
fn dfs_loops(
    edges: &[ClbEdge],
    out: &mut ClbMasonResult,
    overflow: &mut bool,
    start: usize,
    node: usize,
    visited: u32,
    gain: f64,
    nodes: &mut [c_int],
    depth: usize,
) {
    for edge in edges.iter() {
        if edge.from as usize != node {
            continue;
        }
        let to = edge.to as u32 as usize;
        if to == start {
            if out.loop_count as usize >= CLIB_MAX_LOOPS {
                *overflow = true;
                return;
            }
            let l = &mut out.loops[out.loop_count as usize];
            out.loop_count += 1;
            l.gain = gain * edge.gain;
            l.node_count = depth as c_int;
            l.node_mask = visited;
            l.nodes[..depth].copy_from_slice(&nodes[..depth]);
        } else if to > start && (visited & (1u32 << to)) == 0 {
            nodes[depth] = to as c_int;
            dfs_loops(
                edges,
                out,
                overflow,
                start,
                to,
                visited | (1u32 << to),
                gain * edge.gain,
                nodes,
                depth + 1,
            );
        }
    }
}

/* --- 非接触回路子集展开 --- */
/// `loops` 是 out.loops[..loop_count] 的切片;`terms`/`term_count` 分离
/// 借用 out 的对应字段。
#[allow(clippy::too_many_arguments)]
fn subsets_rec(
    loops: &[ClbMasonLoop],
    exclude: &[u32],
    record_terms: bool,
    total: &mut f64,
    terms: &mut [ClbMasonTerm],
    term_count: &mut usize,
    chosen: &mut [usize; CLIB_MAX_NT_ORDER + 1],
    start_idx: usize,
    acc: f64,
    order: usize,
) {
    if order >= 1 {
        let sign = if order % 2 == 1 { -1.0 } else { 1.0 };
        if record_terms {
            if *term_count >= CLIB_MAX_TERMS {
                return;
            }
            let t = &mut terms[*term_count];
            *term_count += 1;
            t.order = order as c_int;
            t.product = acc;
            for i in 0..order {
                t.loop_idx[i] = chosen[i] as c_int;
            }
        }
        *total += sign * acc;
    }
    if order >= CLIB_MAX_NT_ORDER {
        return;
    }
    for i in start_idx..loops.len() {
        let mask = loops[i].node_mask;
        let mut touching = false;
        for j in 0..order {
            if (loops[chosen[j]].node_mask & mask) != 0 {
                touching = true;
                break;
            }
        }
        if touching {
            continue;
        }
        for &e in exclude.iter() {
            if (e & mask) != 0 {
                touching = true;
                break;
            }
        }
        if touching {
            continue;
        }
        chosen[order] = i;
        subsets_rec(
            loops,
            exclude,
            record_terms,
            total,
            terms,
            term_count,
            chosen,
            i + 1,
            acc * loops[i].gain,
            order + 1,
        );
    }
}

/// 计算 Δ(可选记录非接触子集项),排除与 exclude[] 任一掩码接触的回路。
fn compute_delta(
    out: &mut ClbMasonResult,
    exclude: &[u32],
    record_terms: bool,
) -> f64 {
    let mut total = 1.0f64;
    let mut chosen = [0usize; CLIB_MAX_NT_ORDER + 1];
    let loop_count = out.loop_count as usize;
    // 分离借用:loops 只读,terms/term_count 只写。
    let ClbMasonResult {
        loops,
        terms,
        term_count,
        ..
    } = out;
    let mut term_idx = *term_count as usize;
    subsets_rec(
        &loops[..loop_count],
        exclude,
        record_terms,
        &mut total,
        terms,
        &mut term_idx,
        &mut chosen,
        0,
        1.0,
        0,
    );
    if record_terms {
        *term_count = term_idx as c_int;
    }
    total
}

#[no_mangle]
pub unsafe extern "C" fn clib_mason(
    node_count: c_int,
    source: c_int,
    sink: c_int,
    edges: *const ClbEdge,
    edge_count: c_int,
    out: *mut ClbMasonResult,
) -> c_int {
    if out.is_null() || edges.is_null() {
        return CLIB_STATUS_INVALID;
    }
    if node_count < 2
        || node_count as usize > CLIB_MAX_NODES
        || edge_count < 1
        || edge_count as usize > CLIB_MAX_EDGES
    {
        return CLIB_STATUS_INVALID;
    }
    let node_count = node_count as usize;
    let source = source as usize;
    let sink = sink as usize;
    if source >= node_count || sink >= node_count || source == sink {
        return CLIB_STATUS_INVALID;
    }
    let edges = core::slice::from_raw_parts(edges, edge_count as usize);
    for edge in edges.iter() {
        if edge.from < 0
            || edge.from as usize >= node_count
            || edge.to < 0
            || edge.to as usize >= node_count
        {
            return CLIB_STATUS_INVALID;
        }
    }
    let out = &mut *out;

    out.path_count = 0;
    out.loop_count = 0;
    out.term_count = 0;
    let mut overflow = false;
    let mut nodes = [0 as c_int; CLIB_MAX_NODES + 1];
    let mut edges_used = [0 as c_int; CLIB_MAX_NODES + 1];
    nodes[0] = source as c_int;
    dfs_paths(
        edges,
        sink,
        out,
        &mut overflow,
        source,
        1u32 << source,
        1.0,
        &mut nodes,
        1,
        &mut edges_used,
        0,
    );
    for i in 0..node_count {
        if overflow {
            break;
        }
        dfs_loops(
            edges,
            out,
            &mut overflow,
            i,
            i,
            1u32 << i,
            1.0,
            &mut nodes,
            1,
        );
    }
    if overflow {
        return CLIB_STATUS_OVERFLOW;
    }
    out.delta = compute_delta(out, &[], true);
    out.numerator = 0.0;
    for i in 0..out.path_count as usize {
        let excl = [out.paths[i].node_mask];
        let delta_k = compute_delta(out, &excl, false);
        out.paths[i].delta_k = delta_k;
        out.numerator += out.paths[i].gain * delta_k;
    }
    if out.delta != 0.0 {
        out.transfer = out.numerator / out.delta;
        out.has_transfer = 1;
    } else {
        out.transfer = 0.0;
        out.has_transfer = 0;
    }
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_mason_nested(
    g1: f64,
    g2: f64,
    h1: f64,
    h2: f64,
    g3: f64,
    h3: f64,
    out: *mut ClbMasonNested,
) -> c_int {
    if out.is_null() {
        return CLIB_STATUS_INVALID;
    }
    let out = &mut *out;
    out.inner = h2 + h1 * h3;
    out.o1 = g1 * h1;
    out.o2 = g2 + out.inner;
    out.o3 = g2 * out.inner + g3 * out.o1;
    CLIB_STATUS_OK
}
