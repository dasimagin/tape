import sys

import tape

path = sys.argv[1]
with tape.Writer(path) as writer:
    imu = writer.topics.add("/imu", "robot.Imu")
    # Both timestamps are in nanoseconds.
    writer.write(imu, b"\x01\x02\x03", publish_ts=100, source_ts=80)
