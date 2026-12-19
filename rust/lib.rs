//! Safe recording and snapshot queries backed by the Tape C core.
mod ffi;

use ffi::{Bytes, Handle};
use std::fs::{self, File};
use std::io::{self, BufWriter, Read, Seek, SeekFrom, Write};
use std::ops::RangeInclusive;
use std::path::Path;
use std::ptr;

fn check(status: ffi::Status) -> io::Result<()> {
    use io::ErrorKind::*;
    let (kind, reason) = match status {
        0 => return Ok(()),
        1 => (InvalidData, "invalid Tape input"),
        2 => (UnexpectedEof, "truncated tape"),
        3 => (InvalidData, "Tape buffer limit exceeded"),
        4 => (InvalidData, "Tape size overflow"),
        5 => (OutOfMemory, "Tape allocation failed"),
        6 => (Other, "Tape I/O error"),
        _ => (Other, "unexpected Tape status"),
    };
    Err(io::Error::new(kind, reason))
}

#[repr(u16)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Compression {
    #[default]
    None,
    Lz4,
    Zstd,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Topic<'a> {
    pub name: &'a str,
    pub message_type: &'a str,
    pub encoding: &'a str,
    pub schema: &'a [u8],
    pub compression: Compression,
}

impl Default for Topic<'_> {
    fn default() -> Self {
        Self {
            name: "",
            message_type: "",
            encoding: "raw",
            schema: &[],
            compression: Compression::None,
        }
    }
}

#[derive(Clone, Copy, Debug)]
pub enum Timeline {
    Publish,
    Source,
}

#[derive(Debug, PartialEq, Eq)]
pub struct Message<'a> {
    pub topic: u32,
    pub publish_ts: u64,
    pub source_ts: u64,
    pub payload: &'a [u8],
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct WriterOptions {
    pub chunk_bytes: usize,
    pub chunk_messages: usize,
    pub segment_entries: usize,
}

impl Default for WriterOptions {
    fn default() -> Self {
        Self {
            chunk_bytes: 1 << 20,
            chunk_messages: 0,
            segment_entries: 256,
        }
    }
}

// Each sink owns a stable address for synchronous C callbacks until close.
struct Output(*mut BufWriter<File>);

impl Output {
    fn create(path: &Path) -> io::Result<Self> {
        let file = File::create_new(path)?;
        Ok(Self(Box::into_raw(Box::new(BufWriter::new(file)))))
    }

    fn sink(&self) -> ffi::Sink {
        unsafe extern "C" fn write(ctx: Handle, data: *const u8, size: usize) -> usize {
            if size == 0 {
                return 0;
            }
            let file = unsafe { &mut *ctx.cast::<BufWriter<File>>() };
            let bytes = unsafe { std::slice::from_raw_parts(data, size) };
            if file.write_all(bytes).is_ok() {
                size
            } else {
                usize::MAX
            }
        }
        unsafe extern "C" fn flush(ctx: Handle) -> bool {
            unsafe { &mut *ctx.cast::<BufWriter<File>>() }
                .flush()
                .is_ok()
        }
        ffi::Sink {
            context: self.0.cast(),
            write,
            flush,
        }
    }
}

impl Drop for Output {
    fn drop(&mut self) {
        unsafe { drop(Box::from_raw(self.0)) }
    }
}

/// Generate an RFC 9562 UUIDv7 for a new recording.
pub fn generate_uuid() -> io::Result<[u8; 16]> {
    let mut id = ffi::Uuid([0; 16]);
    check(unsafe { ffi::tape_uuid_generate(&mut id) })?;
    Ok(id.0)
}

pub struct Writer {
    raw: Handle,
    _outputs: [Output; 3],
}

impl Writer {
    pub fn create(
        path: impl AsRef<Path>,
        uuid: [u8; 16],
        options: WriterOptions,
    ) -> io::Result<Self> {
        let path = path.as_ref();
        if uuid[6] >> 4 != 7 || uuid[8] >> 6 != 2 || options.chunk_bytes == 0 {
            return Err(io::Error::new(
                io::ErrorKind::InvalidInput,
                "expected UUIDv7 and positive chunk_bytes",
            ));
        }
        fs::create_dir(path)?;
        let outputs = [
            Output::create(&path.join("meta"))?,
            Output::create(&path.join("index"))?,
            Output::create(&path.join("data"))?,
        ];
        let mut raw = ptr::null_mut();
        check(unsafe {
            ffi::tape_writer_open(
                ffi::Uuid(uuid),
                outputs[0].sink(),
                outputs[1].sink(),
                outputs[2].sink(),
                ffi::WriterOptions {
                    chunk: ffi::BlockLimits {
                        bytes: options.chunk_bytes,
                        count: options.chunk_messages,
                        ..Default::default()
                    },
                    segment: ffi::BlockLimits {
                        count: options.segment_entries,
                        ..Default::default()
                    },
                },
                &mut raw,
            )
        })?;
        Ok(Self {
            raw,
            _outputs: outputs,
        })
    }

    pub fn add_topic(&mut self, topic: Topic<'_>) -> io::Result<u32> {
        let mut type_id = 0;
        let status = unsafe {
            ffi::tape_writer_add_type(
                self.raw,
                Bytes::new(topic.message_type.as_bytes()),
                Bytes::new(topic.encoding.as_bytes()),
                Bytes::new(topic.schema),
                &mut type_id,
            )
        };
        if status != ffi::ALREADY_EXISTS {
            check(status)?;
        }
        let mut id = 0;
        check(unsafe {
            ffi::tape_writer_add_topic(
                self.raw,
                Bytes::new(topic.name.as_bytes()),
                type_id,
                topic.compression as u16,
                &mut id,
            )
        })?;
        Ok(id)
    }

    pub fn write(
        &mut self,
        topic: u32,
        payload: &[u8],
        publish_ts: u64,
        source_ts: u64,
    ) -> io::Result<()> {
        let msg = ffi::Message {
            publish_ts,
            source_ts,
            payload: Bytes::new(payload),
        };
        check(unsafe { ffi::tape_writer_write(self.raw, topic, msg) })
    }

    pub fn flush(&mut self) -> io::Result<()> {
        check(unsafe { ffi::tape_writer_flush(self.raw) })
    }

    pub fn close(mut self) -> io::Result<()> {
        self.finish()
    }

    fn finish(&mut self) -> io::Result<()> {
        let raw = std::mem::replace(&mut self.raw, ptr::null_mut());
        if raw.is_null() {
            return Ok(());
        }
        check(unsafe { ffi::tape_writer_close(raw) })
    }
}

impl Drop for Writer {
    fn drop(&mut self) {
        let _ = self.finish();
    }
}

pub struct Reader {
    raw: Handle,
    // C borrows these allocations until tape_reader_close.
    _buffers: [Vec<u8>; 3],
    data: File,
}

impl Reader {
    pub fn open(path: impl AsRef<Path>) -> io::Result<Self> {
        Self::open_with_limit(path, 256 << 20)
    }

    pub fn open_with_limit(path: impl AsRef<Path>, max_body_size: usize) -> io::Result<Self> {
        let path = path.as_ref();
        // Snapshot the commit log first so metadata covers every visible entry.
        let index = fs::read(path.join("index"))?;
        let meta = fs::read(path.join("meta"))?;
        let mut data = File::open(path.join("data"))?;
        let mut header = vec![0; 16];
        data.read_exact(&mut header)?;
        let mut raw = ptr::null_mut();
        check(unsafe {
            ffi::tape_reader_open(
                Bytes::new(&meta),
                Bytes::new(&index),
                Bytes::new(&header),
                max_body_size,
                &mut raw,
            )
        })?;
        Ok(Self {
            raw,
            _buffers: [meta, index, header],
            data,
        })
    }

    pub fn uuid(&self) -> [u8; 16] {
        unsafe { ffi::tape_reader_uuid(self.raw).0 }
    }

    pub fn finished(&self) -> bool {
        unsafe { ffi::tape_reader_finished(self.raw) }
    }

    pub fn topics(&self) -> io::Result<Vec<(u32, Topic<'_>)>> {
        let topics = unsafe { ffi::tape_reader_topics(self.raw) };
        let types = unsafe { ffi::tape_reader_types(self.raw) };
        let invalid = || io::Error::new(io::ErrorKind::InvalidData, "invalid topic descriptor");
        let mut result = Vec::with_capacity(topics.size);
        // Both descriptor arrays and their views are owned by this snapshot.
        for i in 0..topics.size {
            let topic = unsafe { &*topics.data.add(i) };
            let ty = (0..types.size)
                .map(|j| unsafe { &*types.data.add(j) })
                .find(|t| t.id == topic.type_id)
                .ok_or_else(invalid)?;
            let name = std::str::from_utf8(unsafe { topic.name.slice() }).map_err(|_| invalid())?;
            let message_type =
                std::str::from_utf8(unsafe { ty.name.slice() }).map_err(|_| invalid())?;
            let encoding =
                std::str::from_utf8(unsafe { ty.encoding.slice() }).map_err(|_| invalid())?;
            let compression = match topic.compression {
                0 => Compression::None,
                1 => Compression::Lz4,
                2 => Compression::Zstd,
                _ => return Err(invalid()),
            };
            result.push((
                topic.id,
                Topic {
                    name,
                    message_type,
                    encoding,
                    compression,
                    schema: unsafe { ty.schema.slice() },
                },
            ));
        }
        Ok(result)
    }

    /// None selects every topic. Some(&[]) selects none.
    pub fn query(
        &self,
        topics: Option<&[u32]>,
        timeline: Timeline,
        time: RangeInclusive<u64>,
    ) -> io::Result<Query<'_>> {
        let (ids, count) = topics.map_or((ptr::null(), 0), |ids| (ids.as_ptr(), ids.len()));
        let (min, max) = time.into_inner();
        let mut raw = ptr::null_mut();
        check(unsafe {
            ffi::tape_reader_query(
                self.raw,
                ids,
                count,
                timeline as i32,
                ffi::Range { min, max },
                &mut raw,
            )
        })?;
        Ok(Query::new(raw, self))
    }

    /// Continue an exhausted query on a newer snapshot of the same tape.
    pub fn resume(&self, previous: &Query<'_>) -> io::Result<Query<'_>> {
        let mut raw = ptr::null_mut();
        check(unsafe { ffi::tape_reader_resume(self.raw, previous.raw, &mut raw) })?;
        Ok(Query::new(raw, self))
    }
}

impl Drop for Reader {
    fn drop(&mut self) {
        unsafe { ffi::tape_reader_close(self.raw) }
    }
}

pub struct Query<'a> {
    raw: Handle,
    reader: &'a Reader,
    buffer: Vec<u8>,
    supplied: bool,
}

impl<'a> Query<'a> {
    fn new(raw: Handle, reader: &'a Reader) -> Self {
        Self {
            raw,
            reader,
            buffer: Vec::new(),
            supplied: false,
        }
    }

    /// The returned payload borrows this cursor, including its decompression buffer.
    pub fn next_message(&mut self) -> io::Result<Option<Message<'_>>> {
        loop {
            if !self.supplied {
                let (mut offset, mut length) = (0, 0);
                let status = unsafe { ffi::tape_query_range(self.raw, &mut offset, &mut length) };
                if status == ffi::EOF {
                    return Ok(None);
                }
                check(status)?;
                self.buffer.resize(length, 0);
                let mut file = &self.reader.data;
                file.seek(SeekFrom::Start(offset))?;
                file.read_exact(&mut self.buffer)?;
                check(unsafe { ffi::tape_query_supply(self.raw, Bytes::new(&self.buffer)) })?;
                self.supplied = true;
            }
            let mut topic = 0;
            let mut msg = std::mem::MaybeUninit::uninit();
            let status = unsafe { ffi::tape_query_message(self.raw, &mut topic, msg.as_mut_ptr()) };
            if status == ffi::EOF {
                self.supplied = false;
                continue;
            }
            check(status)?;
            let msg = unsafe { msg.assume_init() };
            return Ok(Some(Message {
                topic,
                publish_ts: msg.publish_ts,
                source_ts: msg.source_ts,
                payload: unsafe { msg.payload.slice() },
            }));
        }
    }
}

impl Drop for Query<'_> {
    fn drop(&mut self) {
        unsafe { ffi::tape_query_close(self.raw) }
    }
}
