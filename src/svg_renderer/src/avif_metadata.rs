use std::{ffi::c_void, slice, str};

type Entry = unsafe extern "C" fn(*mut c_void, *const u8, usize, *const u8, usize) -> bool;
const LIMIT: usize = 2 * 1024 * 1024;

/// The caller owns the input and copies borrowed entry strings before the callback returns.
#[no_mangle]
pub unsafe extern "C" fn gvn_avif_prompt_entries(
    data: *const u8,
    size: usize,
    entry: Entry,
    context: *mut c_void,
) -> bool {
    if data.is_null() || size > LIMIT * 8 {
        return false;
    }
    let Ok(xml) = str::from_utf8(slice::from_raw_parts(data, size)) else {
        return true;
    };
    let Ok(doc) = roxmltree::Document::parse(xml.trim_end_matches('\0')) else {
        return true;
    };
    let Some(node) = doc.descendants().find(|n| {
        n.has_tag_name((
            "https://github.com/amenohimo/Aigle/ns/generation/1.0/",
            "generation",
        ))
    }) else {
        return true;
    };
    let raw = node.text().unwrap_or("");
    if raw.len() > LIMIT {
        return false;
    }
    let Ok(value) = serde_json::from_str::<serde_json::Value>(raw) else {
        return false;
    };
    let Some(fields) = value["text"].as_object() else {
        return false;
    };
    let send = |k: &str, v: &str| entry(context, k.as_ptr(), k.len(), v.as_ptr(), v.len());
    for (key, val) in fields {
        let Some(text) = val.as_str() else {
            return false;
        };
        if !send(key, text) {
            return false;
        }
    }
    if let Some(original) = value["original_json"].as_str() {
        if !send("ImageGen JSON", original) {
            return false;
        }
    }
    true
}
