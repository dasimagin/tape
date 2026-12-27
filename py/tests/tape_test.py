import json
import os
import unittest
from pathlib import Path
from uuid import UUID

import tape

SAMPLES = Path("data/tests")


class WriterTest(unittest.TestCase):
    def check(self, name):
        sample = json.loads((SAMPLES / name / "tape.json").read_text())
        path = Path(os.environ["TEST_TMPDIR"]) / name
        # The samples have two messages per chunk.
        with tape.Writer(path, uuid=UUID(sample["uuid"]), chunk_messages=2) as writer:
            types = {}
            for t in sample["types"]:
                types[t["name"]] = writer.add_type(t["name"], t["encoding"], t["schema"].encode())
            topics = {}
            for t in sample["topics"]:
                compression = tape.Compression[t["compression"].upper()]
                topics[t["name"]] = writer.add_topic(t["name"], types[t["type"]], compression)
            for m in sample["messages"]:
                writer.write(topics[m["topic"]], m["payload"].encode(),
                             m["publish_ts"], m["source_ts"])
        for file in ("meta", "index", "data"):
            self.assertEqual((path / file).read_bytes(), (SAMPLES / name / file).read_bytes())

    def test_empty(self):
        self.check("empty")

    def test_basic(self):
        self.check("basic")

    def test_complex(self):
        self.check("complex")


class ReaderTest(unittest.TestCase):
    def check(self, name):
        sample = json.loads((SAMPLES / name / "tape.json").read_text())
        with tape.Reader(SAMPLES / name) as reader:
            types = {t.id: t.name for t in reader.types}
            topics = {t.id: t.name for t in reader.topics}
            actual = {
                "uuid": reader.uuid.hex,
                "types": [
                    {"name": t.name, "encoding": t.encoding, "schema": (t.schema or b"").decode()}
                    for t in reader.types
                ],
                "topics": [
                    {
                        "name": t.name,
                        "type": types[t.type_id],
                        "compression": t.compression.name.lower(),
                    }
                    for t in reader.topics
                ],
                "messages": [
                    {
                        "topic": topics[m.topic_id],
                        "publish_ts": m.publish_ts,
                        "source_ts": m.source_ts,
                        "payload": m.payload.decode(),
                    }
                    for m in reader.query()
                ],
            }
        # Messages with equal times are ordered by topic.
        order = [t["name"] for t in sample["topics"]]
        sample["messages"].sort(key=lambda m: (m["publish_ts"], order.index(m["topic"])))
        self.assertEqual(actual, sample)

    def test_empty(self):
        self.check("empty")

    def test_basic(self):
        self.check("basic")

    def test_complex(self):
        self.check("complex")

    def test_stats(self):
        with tape.Reader(SAMPLES / "basic") as reader:
            self.assertEqual(
                reader.stats.total,
                tape.TopicStat(tape.TimeRange(1, 2**64 - 1), tape.TimeRange(0, 4), 6))
            self.assertEqual(
                reader.stats.topic(1),
                tape.TopicStat(tape.TimeRange(3, 5), tape.TimeRange(0, 2), 2))
            self.assertIsNone(reader.stats.topic(3))


class QueryTest(unittest.TestCase):
    # Publish times are unique in the basic sample and identify the messages.
    def check(self, expected, **options):
        with tape.Reader(SAMPLES / "basic") as reader:
            self.assertEqual([m.publish_ts for m in reader.query(**options)], expected)

    def test_sort_by_publish_time(self):
        self.check([1, 2, 3, 4, 5, 2**64 - 1])

    # The first two messages of the log have equal source times.
    def test_sort_by_source_time(self):
        self.check([3, 4, 5, 1, 2, 2**64 - 1], timeline=tape.Timeline.SOURCE)

    def test_filter_by_time(self):
        self.check([2, 3, 4], time=tape.TimeRange(2, 4))

    def test_filter_by_topic(self):
        self.check([1, 2, 4, 2**64 - 1], topics=["log", "target"])

    def test_include_previous(self):
        self.check([2, 3, 4, 5], time=tape.TimeRange(4, 5), include_previous=True)


if __name__ == "__main__":
    unittest.main()
