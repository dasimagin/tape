import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { test } from "node:test";
import { pathToFileURL } from "node:url";

const { Compression, Reader, Timeline, Writer } = await import(pathToFileURL(process.argv[2]));

const samples = "data/tests";
const maxTs = 2n ** 64n - 1n;
const text = new TextEncoder();
const utf8 = new TextDecoder();

async function loadSample(name) {
    const json = await readFile(`${samples}/${name}/tape.json`, "utf8");
    // A number cannot hold every timestamp, so take its digits from the source.
    return JSON.parse(json, (key, value, { source }) => key.endsWith("_ts") ? BigInt(source) : value);
}

async function openSample(name) {
    const load = async file => new Blob([await readFile(`${samples}/${name}/${file}`)]);
    return Reader.open({ meta: await load("meta"), index: await load("index"), data: await load("data") });
}

async function checkRecording(reader, sample) {
    const types = new Map(reader.types.map(t => [t.id, t.name]));
    const topics = new Map(reader.topics.map(t => [t.id, t.name]));
    assert.deepEqual(
        reader.types.map(t => ({ name: t.name, encoding: t.encoding, schema: utf8.decode(t.schema) })),
        sample.types);
    assert.deepEqual(
        reader.topics.map(t => ({
            name: t.name, type: types.get(t.typeId), compression: Compression[t.compression].toLowerCase(),
        })),
        sample.topics);
    // Messages with equal times are ordered by topic.
    const order = sample.topics.map(t => t.name);
    const messages = sample.messages.toSorted((a, b) =>
        Number(a.publish_ts - b.publish_ts) || order.indexOf(a.topic) - order.indexOf(b.topic));
    assert.deepEqual(
        (await reader.query()).map(m => ({
            topic: topics.get(m.topicId), publish_ts: m.publishTs, source_ts: m.sourceTs,
            payload: utf8.decode(m.payload),
        })),
        messages);
}

for (const name of ["empty", "basic", "complex"]) {
    test(`write ${name}`, async () => {
        const sample = await loadSample(name);
        const writer = await Writer.create({ chunkMessages: 2 });
        for (const t of sample.topics) {
            const type = sample.types.find(x => x.name === t.type);
            writer.addTopic(t.name, type.name, {
                encoding: type.encoding,
                schema: text.encode(type.schema),
                compression: Compression[t.compression.toUpperCase()],
            });
        }
        for (const m of sample.messages) {
            writer.write(m.topic, text.encode(m.payload), m.publish_ts, m.source_ts);
        }
        const reader = await Reader.open(writer.close());
        await checkRecording(reader, sample);
        reader.close();
    });

    test(`read ${name}`, async () => {
        const sample = await loadSample(name);
        const reader = await openSample(name);
        assert.equal(reader.uuid.replaceAll("-", ""), sample.uuid);
        await checkRecording(reader, sample);
        reader.close();
    });
}

test("stats", async () => {
    const reader = await openSample("basic");
    assert.deepEqual(reader.stats.total, {
        publish: { min: 1n, max: maxTs }, source: { min: 0n, max: 4n }, messageCount: 6,
    });
    assert.deepEqual(reader.stats.topic(1), {
        publish: { min: 3n, max: 5n }, source: { min: 0n, max: 2n }, messageCount: 2,
    });
    assert.equal(reader.stats.topic(3), undefined);
    reader.close();
});

// Publish times are unique in the basic sample and identify the messages.
async function checkQuery(expected, options) {
    const reader = await openSample("basic");
    assert.deepEqual((await reader.query(options)).map(m => m.publishTs), expected);
    reader.close();
}

test("sort by publish time", () => checkQuery([1n, 2n, 3n, 4n, 5n, maxTs]));

// The first two messages of the log have equal source times.
test("sort by source time", () =>
    checkQuery([3n, 4n, 5n, 1n, 2n, maxTs], { timeline: Timeline.SOURCE }));

test("filter by time", () => checkQuery([2n, 3n, 4n], { time: { min: 2n, max: 4n } }));

test("filter by topic", () => checkQuery([1n, 2n, 4n, maxTs], { topics: ["log", "target"] }));

test("include previous", () =>
    checkQuery([2n, 3n, 4n, 5n], { time: { min: 4n, max: 5n }, includePrevious: true }));
