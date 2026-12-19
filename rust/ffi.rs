// Private declarations matching core/include/tape. Keep C enum values as integers.
use std::ffi::{c_int, c_void};

pub type Handle = *mut c_void;
pub type Status = c_int;
pub const EOF: Status = 7;
pub const ALREADY_EXISTS: Status = 9;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Bytes {
    pub data: *const u8,
    pub size: usize,
}

impl Bytes {
    pub fn new(bytes: &[u8]) -> Self {
        Self {
            data: bytes.as_ptr(),
            size: bytes.len(),
        }
    }

    // The caller must keep the backing allocation alive and immutable for 'a.
    pub unsafe fn slice<'a>(self) -> &'a [u8] {
        if self.size == 0 {
            &[]
        } else {
            unsafe { std::slice::from_raw_parts(self.data, self.size) }
        }
    }
}

#[repr(C)]
pub struct Uuid(pub [u8; 16]);

#[repr(C)]
pub struct Sink {
    pub context: Handle,
    pub write: unsafe extern "C" fn(Handle, *const u8, usize) -> usize,
    pub flush: unsafe extern "C" fn(Handle) -> bool,
}

#[repr(C)]
pub struct Type {
    pub id: u32,
    pub name: Bytes,
    pub encoding: Bytes,
    pub schema: Bytes,
}

#[repr(C)]
pub struct Topic {
    pub id: u32,
    pub name: Bytes,
    pub type_id: u32,
    pub compression: u16,
}

#[repr(C)]
pub struct View<T> {
    pub data: *const T,
    pub size: usize,
}

#[repr(C)]
pub struct Message {
    pub publish_ts: u64,
    pub source_ts: u64,
    pub payload: Bytes,
}

#[repr(C)]
pub struct Range {
    pub min: u64,
    pub max: u64,
}

#[repr(C)]
#[derive(Default)]
pub struct BlockLimits {
    pub bytes: usize,
    pub count: usize,
    pub duration_ns: u64,
}

#[repr(C)]
pub struct WriterOptions {
    pub chunk: BlockLimits,
    pub segment: BlockLimits,
}

unsafe extern "C" {
    pub fn tape_uuid_generate(out: *mut Uuid) -> Status;
    pub fn tape_writer_open(
        uuid: Uuid,
        meta: Sink,
        index: Sink,
        data: Sink,
        options: WriterOptions,
        out: *mut Handle,
    ) -> Status;
    pub fn tape_writer_add_type(
        writer: Handle,
        name: Bytes,
        encoding: Bytes,
        schema: Bytes,
        id: *mut u32,
    ) -> Status;
    pub fn tape_writer_add_topic(
        writer: Handle,
        name: Bytes,
        type_id: u32,
        compression: u16,
        id: *mut u32,
    ) -> Status;
    pub fn tape_writer_write(writer: Handle, topic: u32, message: Message) -> Status;
    pub fn tape_writer_flush(writer: Handle) -> Status;
    pub fn tape_writer_close(writer: Handle) -> Status;

    pub fn tape_reader_open(
        meta: Bytes,
        index: Bytes,
        data: Bytes,
        limit: usize,
        out: *mut Handle,
    ) -> Status;
    pub fn tape_reader_uuid(reader: Handle) -> Uuid;
    pub fn tape_reader_topics(reader: Handle) -> View<Topic>;
    pub fn tape_reader_types(reader: Handle) -> View<Type>;
    pub fn tape_reader_finished(reader: Handle) -> bool;
    pub fn tape_reader_close(reader: Handle);
    pub fn tape_reader_query(
        reader: Handle,
        topics: *const u32,
        count: usize,
        timeline: c_int,
        time: Range,
        out: *mut Handle,
    ) -> Status;
    pub fn tape_reader_resume(reader: Handle, previous: Handle, out: *mut Handle) -> Status;
    pub fn tape_query_range(query: Handle, offset: *mut u64, length: *mut usize) -> Status;
    pub fn tape_query_supply(query: Handle, bytes: Bytes) -> Status;
    pub fn tape_query_message(query: Handle, topic: *mut u32, message: *mut Message) -> Status;
    pub fn tape_query_close(query: Handle);
}
