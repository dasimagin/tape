import subprocess
import sys
import tempfile
from pathlib import Path

import tape

node, test, sdk = sys.argv[1:]
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    with tape.Writer(root / "input", chunk_messages=1, segment_entries=1) as writer:
        for codec in tape.Compression:
            topic = writer.topics.add(codec.name, "robot.Imu", encoding=tape.Encoding.FBS,
                                      compression=codec, schema=b"a\0b")
            writer.write(topic, b"payload", 2**64 - 1, 0)
            writer.write(topic, b"", 2, 2**63)
    subprocess.run([node, test, str(Path(sdk).resolve()), tmp], check=True, timeout=30)
    with tape.Reader(root / "input") as a, tape.Reader(root / "output") as b:
        assert b.finished
        assert list(a.topics) == list(b.topics)
        assert list(a.read()) == list(b.read())
