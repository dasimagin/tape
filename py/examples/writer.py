import sys

import tape

path = sys.argv[1]
with tape.Writer(path) as writer:
    imu_type = writer.add_type("robot.Imu")
    imu = writer.add_topic("/imu", imu_type)
    # Both timestamps are in nanoseconds.
    writer.write(imu, b"\x01\x02\x03", publish_ts=100, source_ts=80)
