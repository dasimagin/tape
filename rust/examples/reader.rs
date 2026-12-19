use std::{env, io, path::PathBuf};
use tape::{Reader, Timeline};

fn main() -> io::Result<()> {
    let path = PathBuf::from(env::args_os().nth(1).expect("missing recording path"));
    let reader = Reader::open(&path)?;

    // Resolve the topic ID from the recording.
    let (imu, _) = reader
        .topics()?
        .into_iter()
        .find(|(_, topic)| topic.name == "/imu")
        .ok_or_else(|| io::Error::new(io::ErrorKind::NotFound, "missing /imu"))?;
    let mut query = reader.query(Some(&[imu]), Timeline::Publish, 0..=u64::MAX)?;
    while let Some(message) = query.next_message()? {
        println!("{} {:?}", message.publish_ts, message.payload);
    }
    Ok(())
}
