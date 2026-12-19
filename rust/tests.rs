use std::{env, fs, io, path::PathBuf};
use tape::{Compression, Reader, Timeline, Topic, Writer, WriterOptions};

const UUID: [u8; 16] = [1, 2, 3, 4, 5, 6, 0x70, 8, 0x80, 10, 11, 12, 13, 14, 15, 16];

fn path(name: &str) -> PathBuf {
    PathBuf::from(env::var_os("TEST_TMPDIR").unwrap()).join(name)
}

#[test]
fn round_trip() -> io::Result<()> {
    for compression in [Compression::None, Compression::Lz4, Compression::Zstd] {
        let dir = path(&format!("{compression:?}"));
        let mut w = Writer::create(
            &dir,
            UUID,
            WriterOptions {
                chunk_messages: 2,
                segment_entries: 1,
                ..Default::default()
            },
        )?;
        let imu = Topic {
            name: "/imu",
            message_type: "robot.Imu",
            encoding: "fbs",
            schema: b"\0schema",
            compression,
        };
        let cam = Topic {
            name: "/cam",
            message_type: "jpeg",
            ..Default::default()
        };
        let a = w.add_topic(imu)?;
        assert_eq!(w.add_topic(imu).unwrap_err().kind(), io::ErrorKind::AlreadyExists);
        let b = w.add_topic(cam)?;
        w.write(a, b"abc", 10, 2)?;
        w.write(a, b"", 11, 1)?;
        w.write(b, b"skip", 12, 2)?;
        w.write(a, &[42; 8192], u64::MAX, 2)?;
        w.close()?;

        let r = Reader::open(&dir)?;
        assert_eq!(r.uuid(), UUID);
        assert_eq!(r.topics()?, [(a, imu), (b, cam)]);
        assert!(r.finished());
        let mut q = r.query(Some(&[a]), Timeline::Source, 2..=2)?;
        let mut other = r.query(None, Timeline::Publish, 11..=12)?;
        assert_eq!(q.next_message()?.unwrap().payload, b"abc");
        assert_eq!(other.next_message()?.unwrap().payload, b"");
        let m = q.next_message()?.unwrap();
        assert_eq!((m.topic, m.publish_ts, m.source_ts), (a, u64::MAX, 2));
        assert_eq!(m.payload, &[42; 8192]);
        assert_eq!(other.next_message()?.unwrap().topic, b);
        assert!(q.next_message()?.is_none());
        assert!(other.next_message()?.is_none());
        assert!(
            r.query(Some(&[]), Timeline::Publish, 0..=u64::MAX)?
                .next_message()?
                .is_none()
        );
    }
    Ok(())
}

#[test]
fn fixed_snapshot() -> io::Result<()> {
    let dir = path("live");
    let mut w = Writer::create(&dir, UUID, Default::default())?;
    let id = w.add_topic(Topic {
        name: "/log",
        message_type: "text",
        ..Default::default()
    })?;
    w.write(id, b"first", 1, 0)?;
    w.flush()?;
    let first = Reader::open(&dir)?;
    assert!(!first.finished());
    let mut q = first.query(None, Timeline::Publish, 0..=u64::MAX)?;
    assert_eq!(q.next_message()?.unwrap().payload, b"first");
    assert!(q.next_message()?.is_none());
    w.write(id, b"next", 2, 1)?;
    w.close()?;
    let last = Reader::open(&dir)?;
    assert!(last.finished());
    assert!(q.next_message()?.is_none());
    let mut tail = last.query(None, Timeline::Publish, 2..=u64::MAX)?;
    assert_eq!(tail.next_message()?.unwrap().payload, b"next");
    assert!(tail.next_message()?.is_none());
    Ok(())
}

#[test]
fn errors_and_drop() -> io::Result<()> {
    let dir = path("errors");
    assert!(Writer::create(&dir, [0; 16], Default::default()).is_err());
    let mut w = Writer::create(&dir, UUID, Default::default())?;
    assert!(Writer::create(&dir, UUID, Default::default()).is_err());
    let id = w.add_topic(Topic {
        name: "/test",
        message_type: "bytes",
        ..Default::default()
    })?;
    w.write(id, b"payload", 1, 2)?;
    drop(w);
    let r = Reader::open_with_limit(&dir, 1)?;
    assert!(r.finished());
    assert!(r.query(Some(&[99]), Timeline::Publish, 0..=2).is_err());
    assert!(
        r.query(None, Timeline::Publish, 0..=2)?
            .next_message()
            .is_err()
    );
    fs::write(dir.join("data"), UUID)?;
    let r = Reader::open(&dir)?;
    assert_eq!(
        r.query(None, Timeline::Publish, 0..=2)?
            .next_message()
            .unwrap_err()
            .kind(),
        io::ErrorKind::UnexpectedEof
    );
    Ok(())
}
