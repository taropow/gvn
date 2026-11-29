use std::ffi::c_void;

const SVG_NS: &str = "http://www.w3.org/2000/svg";
const IMAGEGEN_NS: &str = "https://github.com/amenohimo/imagegen/ns/generation";
const JSON_LIMIT: usize = 1024 * 1024;
const GIF_APPLICATION: &[u8; 11] = b"IMAGEGEN001";

#[repr(u32)]
pub enum Status {
    Valid = 0,
    Duplicate,
    TooLarge,
    Invalid,
    Unsupported,
    Dtd,
}

pub type Receive = unsafe extern "C" fn(
    *mut c_void,
    Status,
    *const u8,
    usize,
    *const u8,
    usize,
);

type Record = (Status, String, String);

fn issue(status: Status) -> Record {
    (status, String::new(), String::new())
}

pub fn from_document(xml: &roxmltree::Document<'_>) -> Option<Record> {
    let root = xml.root_element();
    if !root.has_tag_name((SVG_NS, "svg")) {
        return None;
    }
    let mut records = root
        .children()
        .filter(|node| node.has_tag_name((SVG_NS, "metadata")))
        .flat_map(|node| node.children())
        .filter(|node| node.has_tag_name((IMAGEGEN_NS, "record")));
    let record = records.next()?;
    if records.next().is_some() {
        return Some(issue(Status::Duplicate));
    }
    let mut raw = String::new();
    for child in record.children() {
        if child.is_element() {
            return Some(issue(Status::Invalid));
        }
        if child.is_text() {
            let text = child.text()?;
            if text.len() > JSON_LIMIT - raw.len() {
                return Some(issue(Status::TooLarge));
            }
            raw.push_str(text);
        }
    }
    Some(from_json(raw))
}

fn from_json(raw: String) -> Record {
    let (status, prompt) = match serde_json::from_str::<serde_json::Value>(&raw) {
        Ok(value) => match value.get("schema_version").and_then(serde_json::Value::as_i64) {
            Some(1) => match value.get("prompt").and_then(serde_json::Value::as_str) {
                Some(prompt) => (Status::Valid, prompt.to_owned()),
                None => (Status::Invalid, String::new()),
            },
            Some(_) => (Status::Unsupported, String::new()),
            None => (Status::Invalid, String::new()),
        },
        Err(_) => (Status::Invalid, String::new()),
    };
    (status, raw, prompt)
}

fn take<'a>(bytes: &mut &'a [u8], size: usize) -> Result<&'a [u8], Status> {
    let (head, tail) = bytes.split_at_checked(size).ok_or(Status::Invalid)?;
    *bytes = tail;
    Ok(head)
}

fn block<'a>(bytes: &mut &'a [u8]) -> Result<&'a [u8], Status> {
    let size = take(bytes, 1)?[0] as usize;
    take(bytes, size)
}

fn skip_palette(bytes: &mut &[u8], flags: u8) -> Result<(), Status> {
    if flags & 0x80 != 0 {
        take(bytes, 6 << (flags & 7))?;
    }
    Ok(())
}

fn gif_payload(mut bytes: &[u8]) -> Result<Option<Vec<u8>>, Status> {
    let header = take(&mut bytes, 13)?;
    if !matches!(&header[..6], b"GIF89a" | b"GIF87a") {
        return Ok(None);
    }
    skip_palette(&mut bytes, header[10])?;
    let mut record = None;
    loop {
        let collect = match take(&mut bytes, 1)?[0] {
            0x3b => return Ok(record),
            0x2c => {
                let descriptor = take(&mut bytes, 9)?;
                skip_palette(&mut bytes, descriptor[8])?;
                take(&mut bytes, 1)?; // LZW code size.
                false
            }
            0x21 => {
                let label = take(&mut bytes, 1)?[0];
                let first = block(&mut bytes)?;
                if first.is_empty() {
                    continue;
                }
                let collect = label == 0xff && first == GIF_APPLICATION;
                if collect && record.replace(Vec::new()).is_some() {
                    return Err(Status::Duplicate);
                }
                collect
            }
            _ => return Err(Status::Invalid),
        };
        loop {
            let data = block(&mut bytes)?;
            if data.is_empty() {
                break;
            }
            if let Some(raw) = record.as_mut().filter(|_| collect) {
                if data.len() > JSON_LIMIT - raw.len() {
                    return Err(Status::TooLarge);
                }
                raw.extend_from_slice(data);
            }
        }
    }
}

/// The caller keeps the GIF input and the callback context alive until return.
#[no_mangle]
pub unsafe extern "C" fn gvn_gif_prompt(
    data: *const u8,
    len: usize,
    receive: Receive,
    context: *mut c_void,
) {
    if data.is_null() || len == 0 || len > 128 * 1024 * 1024 {
        return;
    }
    let _ = std::panic::catch_unwind(|| {
        let (status, raw, prompt) = match gif_payload(unsafe { std::slice::from_raw_parts(data, len) }) {
            Ok(Some(raw)) => String::from_utf8(raw)
                .map(from_json)
                .unwrap_or_else(|_| issue(Status::Invalid)),
            Ok(None) => return,
            Err(status) => issue(status),
        };
        unsafe { receive(context, status, raw.as_ptr(), raw.len(), prompt.as_ptr(), prompt.len()) };
    });
}
