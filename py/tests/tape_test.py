import asyncio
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

    def test_flush_and_snapshot(self):
        with tape.Writer(self.path, chunk_messages=2, segment_entries=2) as w:
            t = w.topics.add("a", "bytes", compression=tape.Compression.LZ4)
            for i in range(2):
                w.write(t, b"abc", i)
            self.assertEqual((self.path / "index").stat().st_size, 16 + 60)
            before = (self.path / "meta").stat().st_size
            with tape.Reader(self.path) as snapshot:
                self.assertFalse(snapshot.finished)
                w.write(t, b"c", 2)
                w.write(t, b"d", 3)
                self.assertEqual((self.path / "meta").stat().st_size - before, 57)
                w.write(t, b"e", 4)
                w.flush()
                self.assertEqual([m.publish_ts for m in snapshot.read()], [0, 1])
                self.assertEqual([m.publish_ts for m in snapshot.read()], [0, 1])
        with tape.Reader(self.path) as r:
            self.assertTrue(r.finished)
            self.assertEqual([m.publish_ts for m in r.read(start=3)], [3, 4])
        self.assertEqual((self.path / "index").stat().st_size, 16 + 4 * 60)

    def test_limits_and_tail(self):
        with tape.Writer(self.path, chunk_bytes=50, segment_entries=0) as w:
            t = w.topics.add("x", "bytes")
            w.flush()
            before = (self.path / "meta").stat().st_size
            for item in [b"x", b"y", b"a" * 60, b""]:
                w.write(t, item, 0)
        self.assertEqual((self.path / "meta").stat().st_size, before)
        index = (self.path / "index").read_bytes()
        self.assertEqual(len(index), 16 + 4 * 60)
        self.assertEqual(struct.unpack_from("<Q", index, 16 + 52)[0], 2)
        (self.path / "index").write_bytes(index[:-7])
        with tape.Reader(self.path) as r:
            self.assertFalse(r.finished)
            self.assertEqual(len(list(r.read())), 4)
            it = r.read()
        with self.assertRaises(ValueError):
            next(it)


class StreamTest(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / "tape"

    async def test_live(self):
        with tape.Writer(self.path, chunk_messages=1, segment_entries=2) as w:
            a = w.topics.add("a", "bytes", compression=tape.Compression.ZSTD)
            w.write(a, b"first", 4)
            with tape.Reader(self.path) as r:
                async with asyncio.timeout(5):
                    stream = r.stream(poll_interval=0.001)
                    self.assertEqual((await anext(stream)).payload, b"first")
                    pending = asyncio.create_task(anext(stream))
                    await asyncio.sleep(0.02)
                    self.assertFalse(pending.done())
                    w.write(a, b"second", 4)
                    self.assertEqual((await pending).payload, b"second")
                    b = w.topics.add("b", "bytes")
                    w.write(b, b"third", 1)
                    w.close()
                    remaining = [m async for m in stream]
                    self.assertEqual([m.topic.name for m in remaining], ["b"])
                    self.assertEqual([m.payload for m in r.read()], [b"first"])
                    self.assertFalse(r.finished)
                    selected = r.stream("a", start=4, end=4)
                    self.assertEqual([m.payload async for m in selected], [b"first", b"second"])

    async def test_empty_and_cancel(self):
        with tape.Writer(self.path) as w, tape.Reader(self.path) as r:
            w.flush()
            with self.assertRaises(TimeoutError):
                await asyncio.wait_for(anext(r.stream()), 0.03)
            w.close()
            w.close()
            async with asyncio.timeout(5):
                self.assertEqual([m async for m in r.stream()], [])
        self.assertEqual((self.path / "meta").stat().st_size, 16)
        self.assertEqual((self.path / "index").stat().st_size, 76)
        with tape.Reader(self.path) as r:
            self.assertTrue(r.finished)
            with self.assertRaises(ValueError):
                await anext(r.stream(poll_interval=0))

    async def test_partial_tail(self):
        with tape.Writer(self.path) as w:
            w.write(w.topics.add("a", "bytes"), b"ok", 0)
        index = self.path / "index"
        raw = index.read_bytes()
        index.write_bytes(raw[:29])
        with tape.Reader(self.path) as r:
            self.assertFalse(r.finished)
            with index.open("ab") as f:
                f.write(raw[29:])
            async with asyncio.timeout(5):
                self.assertEqual([m.payload async for m in r.stream()], [b"ok"])


if __name__ == "__main__":
    unittest.main()
