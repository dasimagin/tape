import sys

import tape

path = sys.argv[1]
with tape.Reader(path) as reader:
    # Restrict the query to one topic.
    for message in reader.query(topics=["/imu"]):
        print(message.publish_ts, list(message.payload))
