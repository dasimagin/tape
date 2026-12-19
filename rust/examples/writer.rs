use std::{env, io, path::PathBuf};
use tape::{Topic, Writer};

fn main() -> io::Result<()> {
    let path = PathBuf::from(env::args_os().nth(1).expect("missing recording path"));
    let mut writer = Writer::create(&path, tape::generate_uuid()?, Default::default())?;

    // Register the topic before writing its first message.
    let imu = writer.add_topic(Topic {
        name: "/imu",
        message_type: "robot.Imu",
        ..Default::default()
    })?;
    writer.write(imu, &[1, 2, 3], 100, 80)?;
    writer.close()?;
    Ok(())
}
