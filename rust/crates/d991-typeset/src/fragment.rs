//! Preserve UTF-8 and atomic-$...$ wrapping. Complete fitting short lines
//! need one measurement: plain-text prefix widths never shrink, while closed
//! math runs are indivisible. Unclosed/empty runs use the historical scan.
use crate::{arena::Document, capi::{FontProvider,TextFont}, line::line_width};

fn unit_end(text:&[u8], start:usize)->usize {
    let mut next=start+1;
    while next<text.len() && text[next]&0xc0==0x80 {next+=1;}
    if text[start]==b'$' {
        if let Some(offset)=text[start+1..].iter().position(|&v|v==b'$') {
            let close=start+1+offset;
            if close>start+1 {next=close+1;}
        }
    }
    next
}

fn complete_runs(text:&[u8])->bool {
    if core::str::from_utf8(text).is_err() {return false;}
    let mut i=0;
    while i<text.len() {
        if text[i]==b'$' {
            let Some(n)=text[i+1..].iter().position(|&v|v==b'$') else {return false;};
            if n==0 {return false;}
            i+=n+2;
        } else {i+=1;}
    }
    true
}

pub fn fragment(text:&[u8],font:*const FontProvider,style:TextFont,han:bool,
    scratch:&mut Document,output:&mut [u8],width:u16)->usize {
    if output.is_empty() {return 0;}
    if text.len()<output.len() && text.len()<128 && complete_runs(text)
        && line_width(text,font,style,han,scratch)<=width {
        output[..text.len()].copy_from_slice(text);output[text.len()]=0;
        return text.len();
    }
    let (mut end,mut fit)=(0,0);
    while end<text.len() {
        let next=unit_end(text,end);
        if next>=output.len() {break;}
        output[..next].copy_from_slice(&text[..next]);output[next]=0;
        if line_width(&text[..next],font,style,han,scratch)>width {break;}
        fit=next;end=next;
    }
    if fit==0 && !text.is_empty() {
        let first=unit_end(text,0);
        if first<output.len() {fit=first;}
    }
    output[..fit].copy_from_slice(&text[..fit]);output[fit]=0;
    fit
}
