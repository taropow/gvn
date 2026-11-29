mod avif_metadata;
mod generation;

use resvg::{tiny_skia, usvg};
use std::{
    ffi::c_void,
    panic::{catch_unwind, AssertUnwindSafe},
    ptr, slice,
    sync::{Arc, OnceLock},
};

fn without_doctype(text: &str) -> Option<String> {
    use quick_xml::events::Event;
    let mut reader = quick_xml::Reader::from_str(text);
    loop {
        let start = reader.buffer_position() as usize;
        match reader.read_event().ok()? {
            Event::DocType(_) => {
                let end = reader.buffer_position() as usize;
                return Some([text.get(..start)?, text.get(end..)?].concat());
            }
            Event::Start(_) | Event::Empty(_) | Event::Eof => return None,
            _ => {}
        }
    }
}

fn parse(
    bytes: &[u8],
    receive: generation::Receive,
    context: *mut c_void,
) -> Option<usvg::Tree> {
    let utf16 = |bytes: &[u8], decode: fn([u8; 2]) -> u16| {
        if bytes.len() % 2 != 0 {
            return None;
        }
        char::decode_utf16(bytes.chunks_exact(2).map(|pair| decode([pair[0], pair[1]])))
            .collect::<Result<String, _>>().ok()
    };
    let decoded;
    let text = if let Some(bytes) = bytes.strip_prefix(&[0xff, 0xfe]) {
        decoded = utf16(bytes, u16::from_le_bytes)?;
        &decoded
    } else if let Some(bytes) = bytes.strip_prefix(&[0xfe, 0xff]) {
        decoded = utf16(bytes, u16::from_be_bytes)?;
        &decoded
    } else {
        std::str::from_utf8(bytes.strip_prefix(&[0xef, 0xbb, 0xbf]).unwrap_or(bytes)).ok()?
    };
    static FONTS: OnceLock<Arc<usvg::fontdb::Database>> = OnceLock::new();
    let fonts = FONTS.get_or_init(|| {
        let mut fonts = usvg::fontdb::Database::new();
        fonts.load_system_fonts();
        Arc::new(fonts)
    });
    let mut options = usvg::Options { fontdb: fonts.clone(), ..Default::default() };
    // Allow embedded data, but never load files referenced by imported SVG.
    options.image_href_resolver.resolve_string = Box::new(|_, _| None);
    let document = match roxmltree::Document::parse_with_options(
        text,
        roxmltree::ParsingOptions { allow_dtd: false, ..Default::default() },
    ) {
        Ok(document) => document,
        Err(roxmltree::Error::DtdDetected) => {
            // Render independent shapes in older SVGs with a doctype without
            // resolving its external subset or the entities it declares.
            let stripped = without_doctype(text)?;
            let document = roxmltree::Document::parse(&stripped).ok()?;
            unsafe { receive(context, generation::Status::Dtd, ptr::null(), 0, ptr::null(), 0) };
            return usvg::Tree::from_xmltree(&document, &options).ok();
        }
        Err(_) => return None,
    };
    if let Some((status, raw, prompt)) = generation::from_document(&document) {
        // Borrow both strings only during this call. The native viewer copies
        // them into the immutable PromptSource used for ordinary PNG text.
        unsafe { receive(context, status, raw.as_ptr(), raw.len(), prompt.as_ptr(), prompt.len()) };
    }
    usvg::Tree::from_xmltree(&document, &options).ok()
}

/// The caller holds the input slice and both writable size pointers until return.
#[no_mangle]
pub unsafe extern "C" fn gvn_svg_parse(
    data: *const u8, len: usize, width: *mut f32, height: *mut f32,
    receive: generation::Receive, context: *mut c_void,
) -> *mut usvg::Tree {
    if data.is_null() || width.is_null() || height.is_null() || len == 0 || len > isize::MAX as usize {
        return ptr::null_mut();
    }
    catch_unwind(|| {
        let Some(tree) = parse(unsafe { slice::from_raw_parts(data, len) }, receive, context) else {
            return ptr::null_mut();
        };
        unsafe {
            *width = tree.size().width();
            *height = tree.size().height();
        }
        Box::into_raw(Box::new(tree))
    }).unwrap_or(ptr::null_mut())
}

/// The caller releases the handle once, after all renders have finished.
#[no_mangle]
pub unsafe extern "C" fn gvn_svg_free(tree: *mut usvg::Tree) {
    if !tree.is_null() {
        drop(unsafe { Box::from_raw(tree) });
    }
}

/// The caller supplies a zeroed RGBA buffer and keeps the document alive.
#[no_mangle]
pub unsafe extern "C" fn gvn_svg_render(
    tree: *const usvg::Tree, data: *mut u8, width: u32, height: u32,
    sx: f32, ky: f32, kx: f32, sy: f32, tx: f32, ty: f32,
) -> bool {
    let len = u64::from(width) * u64::from(height);
    if tree.is_null() || data.is_null() || len == 0 || len > 64 * 1024 * 1024 ||
        ![sx, ky, kx, sy, tx, ty].iter().all(|value| value.is_finite()) {
        return false;
    }
    catch_unwind(AssertUnwindSafe(|| {
        let pixels = unsafe { slice::from_raw_parts_mut(data, len as usize * 4) };
        let Some(mut pixmap) = tiny_skia::PixmapMut::from_bytes(pixels, width, height) else {
            return false;
        };
        let transform = tiny_skia::Transform::from_row(sx, ky, kx, sy, tx, ty);
        resvg::render(unsafe { &*tree }, transform, &mut pixmap);
        true
    })).unwrap_or(false)
}
