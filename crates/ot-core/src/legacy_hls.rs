//! Serve live segments over loopback as MPEG-TS for webOS 3's HLS player.

use std::collections::VecDeque;
use std::ffi::{c_int, c_void};

#[link(name = "octane_remux", kind = "static")]
#[link(name = "avformat", kind = "static")]
#[link(name = "avcodec", kind = "static")]
#[link(name = "avutil", kind = "static")]
extern "C" {
    fn octane_remux(data: *const u8, size: c_int, result: *mut *mut u8) -> c_int;
    fn av_free(data: *mut c_void);
}

#[derive(Clone, PartialEq, Eq)]
pub(crate) struct Source {
    pub uri: String,
    pub init: Option<String>,
}

#[derive(Default)]
pub(crate) struct Segments {
    next_id: u64,
    recent: VecDeque<(u64, Source)>,
}

impl Segments {
    pub fn get(&self, id: u64) -> Option<Source> {
        self.recent.iter().find(|(key, _)| *key == id).map(|(_, source)| source.clone())
    }

    pub fn rewrite(&mut self, playlist: &str, port: u16) -> String {
        let mut init = None;
        let mut output = String::with_capacity(playlist.len());
        for line in playlist.lines() {
            if let Some(map) = line.strip_prefix("#EXT-X-MAP:") {
                init = map.split("URI=\"").nth(1)
                    .and_then(|value| value.split_once('"'))
                    .map(|(uri, _)| uri.to_owned());
            } else if line.starts_with("https://") {
                let source = Source { uri: line.to_owned(), init: init.clone() };
                let id = match self.recent.iter().find(|(_, existing)| *existing == source) {
                    Some((id, _)) => *id,
                    None => {
                        self.next_id += 1;
                        self.recent.push_back((self.next_id, source));
                        if self.recent.len() > 48 {
                            self.recent.pop_front();
                        }
                        self.next_id
                    }
                };
                use std::fmt::Write as _;
                writeln!(output, "http://127.0.0.1:{port}/segment/{id}.ts").unwrap();
            } else {
                if line == "#EXT-X-DISCONTINUITY" {
                    init = None;
                }
                output.push_str(line);
                output.push('\n');
            }
        }
        output
    }
}

impl Source {
    pub fn mpeg_ts(self, agent: &ureq::Agent) -> anyhow::Result<Vec<u8>> {
        let data = crate::http::get_bytes(agent, &self.uri)?;
        let Some(init) = self.init else { return Ok(data) };
        let mut input = crate::http::get_bytes(agent, &init)?;
        input.extend(data);
        let len = c_int::try_from(input.len())?;
        let mut bytes = std::ptr::null_mut();
        // FFmpeg allocates the result with av_malloc. Free it after copying to a Rust buffer.
        let length = unsafe { octane_remux(input.as_ptr(), len, &mut bytes) };
        anyhow::ensure!(length > 0 && !bytes.is_null(), "MPEG-TS conversion failed ({length})");
        let output = unsafe {
            let output = std::slice::from_raw_parts(bytes, length as usize).to_vec();
            av_free(bytes.cast());
            output
        };
        Ok(output)
    }
}
