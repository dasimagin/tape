// Copy the single-topic Python fixture through the Rust API.
use std::{env, io};
use tape::{Reader, Timeline, Writer};

fn main() -> io::Result<()> {
    let args: Vec<_> = env::args_os().collect();
    let reader = Reader::open(&args[1])?;
    assert!(reader.finished());
    let mut uuid = reader.uuid();
    uuid[0] ^= 1;
    let mut writer = Writer::create(&args[2], uuid, Default::default())?;
    let topics = reader.topics()?;
    assert_eq!(topics.len(), 1);
    let id = writer.add_topic(topics[0].1)?;
    let mut query = reader.query(None, Timeline::Publish, 0..=u64::MAX)?;
    while let Some(m) = query.next_message()? {
        writer.write(id, m.payload, m.publish_ts, m.source_ts)?;
    }
    writer.close()
}
