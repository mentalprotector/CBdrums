use ncw::{NcwReader, SampleFormat};
use std::io::Cursor;

// The callback borrows the decoded samples only for the duration of this call.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn decode_ncw_pcm(
    bytes: *const u8, len: usize, owner: *mut std::ffi::c_void,
    store: extern "C" fn(*mut std::ffi::c_void, *const i32, usize, u32, u32, u32) -> bool,
) -> bool {
    std::panic::catch_unwind(|| {
        let data = unsafe { std::slice::from_raw_parts(bytes, len) };
        let Ok(mut reader) = NcwReader::read(Cursor::new(data)) else { return false };
        let channels = reader.header.channels as u32;
        let rate = reader.header.sample_rate as u32;
        let bits = reader.header.bits_per_sample as u32;
        if !(1..=2).contains(&channels) || !(8000..=384000).contains(&rate)
            || !(8..=32).contains(&bits) { return false }
        let Ok(pcm) = reader.decode_samples() else { return false };
        if pcm.is_empty() || pcm.len() % channels as usize != 0 { return false }
        let depth = match reader.sample_format {
            SampleFormat::Pcm => bits,
            SampleFormat::Float => 0,
        };
        store(owner, pcm.as_ptr(), pcm.len(), channels, rate, depth)
    }).unwrap_or(false)
}
