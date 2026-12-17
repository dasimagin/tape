import sys

import tape

path = sys.argv[1]
with tape.Writer(path) as writer:
    imu = writer.topics.add("/imu", "robot.Imu")
    writer.write(imu, b"\x01\x02\x03", publish_ts=100, source_ts=80)

with tape.Reader(path) as reader:
    for message in reader.read(topics=["/imu"]):
        print(message.publish_ts, list(message.payload))
