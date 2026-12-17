# Tape for Rust

Build with `bazel build //rust:tape` and test with `bazel test //rust:tests`.
The Rust API owns file I/O and wraps the C core for serialization, compression
and queries. It requires no Cargo dependencies.

- Create a fresh directory with a UUIDv7 from `tape::generate_uuid()`. Call `close` to
  observe flush errors. Dropping the writer closes it on a best-effort basis.
- Open a snapshot of the index and metadata. Queries read matching chunks
  from the data file on demand. Time bounds are inclusive.
- Each message borrows its payload from the query until the next read.
  Copy it with `to_vec()` to retain it.

```rust
use tape::{Compression, Reader, Timeline, Topic, Writer};

fn record(path: &std::path::Path) -> std::io::Result<()> {
    let mut writer = Writer::create(path, tape::generate_uuid()?, Default::default())?;
    let imu = writer.add_topic(Topic {
        name: "/imu",
        message_type: "robot.Imu",
        compression: Compression::Zstd,
        ..Default::default()
    })?;
    writer.write(imu, &[1, 2, 3], 100, 80)?;
    writer.close()?;

    let reader = Reader::open(path)?;
    let mut query = reader.query(Some(&[imu]), Timeline::Source, 75..=85)?;
    while let Some(message) = query.next_message()? {
        println!("{}: {:?}", message.source_ts, message.payload);
    }
    Ok(())
}
```

Use `None` to select all topics. The default body limit is 256 MiB per chunk.
Use `Reader::open_with_limit` to change it. After a query returns `None`,
open a new snapshot and call `new_reader.resume(&query)` to read later
commits. Check `new_reader.finished()` for a clean end of recording.
