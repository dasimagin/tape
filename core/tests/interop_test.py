import subprocess
import sys
import tempfile
import unittest
import uuid
from time import time_ns
from pathlib import Path

import tape


class InteropTest(unittest.TestCase):
    def test_round_trip(self):
        for codec in tape.Compression:
            with self.subTest(codec=codec), tempfile.TemporaryDirectory() as tmp:
                src, dst = Path(tmp) / "source", Path(tmp) / "copy"
                start = time_ns() // 1_000_000
                with tape.Writer(src, chunk_messages=1, segment_entries=1) as w:
                    topic = w.topics.add("/imu", "robot.Imu", encoding=tape.Encoding.FBS,
                                         compression=codec, schema=b"\x00schema")
                    w.write(topic, b"\x00sample" * 1024, 2**64 - 1, 1)
                    w.write(topic, b"", 0, 2**63)
                subprocess.run([sys.argv[1], src, dst], check=True)
                end = time_ns() // 1_000_000
                for path in (src, dst):
                    with (path / "meta").open("rb") as f:
                        uid = uuid.UUID(bytes=f.read(16))
                    self.assertEqual(uid.version, 7)
                    self.assertLessEqual(start, uid.time)
                    self.assertLessEqual(uid.time, end)
                with tape.Reader(src) as a, tape.Reader(dst) as b:
                    self.assertTrue(b.finished)
                    self.assertEqual(list(a.topics), list(b.topics))
                    self.assertEqual(list(a.read()), list(b.read()))


if __name__ == "__main__":
    unittest.main(argv=sys.argv[:1])
