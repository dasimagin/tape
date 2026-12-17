use std::{env, io, path::PathBuf};
use tape::{Reader, Timeline, Topic, Writer};

fn main() -> io::Result<()> {
    let path = PathBuf::from(env::args_os().nth(1).expect("missing recording path"));
    let mut writer = Writer::create(&path, tape::generate_uuid()?, Default::default())?;
    let imu = writer.add_topic(Topic {
        name: "/imu",
        message_type: "robot.Imu",
        ..Default::default()
    })?;
    writer.write(imu, &[1, 2, 3], 100, 80)?;
    writer.close()?;

    let reader = Reader::open(&path)?;
    let mut query = reader.query(Some(&[imu]), Timeline::Publish, 0..=u64::MAX)?;
    while let Some(message) = query.next_message()? {
        println!("{} {:?}", message.publish_ts, message.payload);
    }
    Ok(())
}
