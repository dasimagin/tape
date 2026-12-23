import struct
import tempfile
import unittest
from pathlib import Path

import tape


class TapeTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / "tape"

    def test_intervals(self):
        with tape.Writer(self.path) as w:
            imu = w.topics.add("/imu", "robot.Imu", encoding="fbs",
                               compression=tape.Compression.ZSTD, schema=b"a\0b")
            cam = w.topics.add("/cam", "image/jpeg")
            with self.assertRaises(ValueError):
                w.topics.add("/cam", "duplicate")
            data = bytearray(b"first")
            w.write(imu, data, 110, 99)
            data[:] = b"other"
            w.write(imu, b"second", 80, 100)
            w.write(cam, b"image", 100)
            w.write(imu, b"third", 110, 100)
        with tape.Reader(self.path) as r:
            self.assertEqual(list(r.topics), [imu, cam])
            self.assertEqual(cam.encoding, "raw")
            self.assertEqual(r.topics["/imu"].schema, b"a\0b")
            self.assertEqual(list(r.read([])), [])
            self.assertEqual([m.payload for m in r.read("/imu", start=100)],
                             [b"first", b"third"])
            selected = r.read([r.topics["/imu"]], start=100, end=100,
                              timeline=tape.Timeline.SOURCE)
            other = r.read()
            self.assertIs(iter(other), other)
            first = next(other)
            self.assertEqual([m.payload for m in selected], [b"second", b"third"])
            self.assertEqual([m.publish_ts for m in other], [80, 100, 110])
            self.assertIs(first.topic, r.topics["/imu"])
            with self.assertRaises(ValueError):
                r.read(imu)
            with self.assertRaises(ValueError):
                r.read(start=2, end=1)
        self.assertEqual(first.payload, b"first")
        with self.assertRaises(FileExistsError):
            tape.Writer(self.path)

    def test_flush_and_segments(self):
        with tape.Writer(self.path, chunk_messages=2, segment_entries=2) as w:
            t = w.topics.add("a", "bytes", compression=tape.Compression.LZ4)
            for i in range(2):
                w.write(t, b"abc", i)
            self.assertEqual((self.path / "index").stat().st_size, 16 + 60)
            before = (self.path / "meta").stat().st_size
            w.write(t, b"c", 2)
            w.write(t, b"d", 3)
            self.assertEqual((self.path / "meta").stat().st_size - before, 57)
            w.write(t, b"e", 4)
            w.flush()
            self.assertEqual((self.path / "index").stat().st_size, 16 + 3 * 60)
        with tape.Reader(self.path) as r:
            self.assertEqual([m.publish_ts for m in r.read(start=3)], [3, 4])
        self.assertEqual((self.path / "index").stat().st_size, 16 + 3 * 60)

    def test_limits(self):
        with tape.Writer(self.path, chunk_bytes=50, segment_entries=0) as w:
            t = w.topics.add("x", "bytes")
            w.flush()
            before = (self.path / "meta").stat().st_size
            for item in [b"x", b"y", b"a" * 60, b""]:
                w.write(t, item, 0)
        self.assertEqual((self.path / "meta").stat().st_size, before)
        index = (self.path / "index").read_bytes()
        self.assertEqual(len(index), 16 + 3 * 60)
        self.assertEqual(struct.unpack_from("<Q", index, 16 + 52)[0], 2)
        with tape.Reader(self.path) as r:
            self.assertEqual(len(list(r.read())), 4)
            it = r.read()
        with self.assertRaises(ValueError):
            next(it)

    def test_empty_recording(self):
        with tape.Writer(self.path) as w:
            w.flush()
            w.close()
            w.close()
        for name in ("meta", "index", "data"):
            self.assertEqual((self.path / name).stat().st_size, 16)
        with tape.Reader(self.path) as r:
            self.assertEqual(list(r.read()), [])

    def test_truncated_record(self):
        with tape.Writer(self.path) as w:
            w.write(w.topics.add("a", "bytes"), b"ok", 0)
        for name in ("meta", "index"):
            with self.subTest(name=name):
                path = self.path / name
                raw = path.read_bytes()
                path.write_bytes(raw[:-1])
                with self.assertRaisesRegex(ValueError, "Truncated tape"):
                    tape.Reader(self.path)
                path.write_bytes(raw)
        with tape.Reader(self.path) as r:
            self.assertEqual([m.payload for m in r.read()], [b"ok"])


if __name__ == "__main__":
    unittest.main()
