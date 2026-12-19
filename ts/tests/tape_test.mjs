import assert from "node:assert/strict";
import { mkdir, readFile, writeFile } from "node:fs/promises";
import { pathToFileURL } from "node:url";

const [, , sdk, dir] = process.argv;
const { Reader, Writer, Timeline, Compression } = await import(pathToFileURL(sdk));
const files = {};
for (const k of ["meta", "index", "data"]) files[k] = await readFile(dir + "/input/" + k);
const calls = [];
const r = await Reader.open({ ...files, data: async (offset, n) => {
    calls.push([offset, n]);
    return files.data.subarray(Number(offset), Number(offset) + n);
}});
assert.equal(r.finished, true);
assert.equal(r.topics.length, 3);
async function collect(iter) {
    const result = [];
    for await (const item of iter) result.push(item);
    return result;
}
const selected = await collect(r.read({ topics: ["ZSTD"], timeline: Timeline.SOURCE, end: 0n }));
assert.equal(selected.length, 1);
assert.equal(selected[0].publishTs, 2n ** 64n - 1n);
assert.equal(calls.length, 2);
assert.deepEqual(calls[0], [0n, 16]);
assert.ok(calls[1][0] > 16n);
assert.deepEqual(await collect(r.read({ topics: [] })), []);
await assert.rejects(collect(r.read({ topics: ["missing"] })));
await assert.rejects(collect(r.read({ start: 2n, end: 1n })));
const [a, b] = await Promise.all(r.topics.slice(0, 2).map(t => collect(r.read({ topics: [t] }))));
assert.equal(a[0].topic.name, "NONE");
assert.equal(b[0].topic.name, "LZ4");

const w = await Writer.create({ chunkMessages: 2, segmentEntries: 1 });
for (const t of r.topics) w.addTopic(t.name, t.messageType, t);
for await (const msg of r.read()) w.write(msg.topic.name, msg.payload, msg.publishTs, msg.sourceTs);
r.close();
assert.equal(new TextDecoder().decode(selected[0].payload), "payload");
await mkdir(dir + "/output");
for (const [k, blob] of Object.entries(w.close())) {
    const bytes = new Uint8Array(await blob.arrayBuffer());
    assert.equal(bytes[6] >> 4, 7);
    assert.equal(bytes[8] >> 6, 2);
    await writeFile(dir + "/output/" + k, bytes);
}

const live = await Writer.create();
const t = live.addTopic("a", "bytes", { compression: Compression.LZ4 });
live.write(t, new Uint8Array([1]), 8n);
live.flush();
const reader = await Reader.open(live.snapshot());
assert.equal(reader.finished, false);
assert.equal((await collect(reader.read()))[0].publishTs, 8n);
live.write(t, new Uint8Array([2]), 8n);
live.flush();
const abort = new AbortController();
abort.abort();
await assert.rejects(collect(reader.read({ signal: abort.signal })), { name: "AbortError" });
live.write(live.addTopic("b", "bytes"), new Uint8Array(), 1n);
const reopened = await Reader.open(live.close());
assert.equal(reopened.finished, true);
assert.equal((await collect(reopened.read()))[2].topic.name, "b");
reopened.close();
assert.equal(reader.finished, false);
assert.equal((await collect(reader.read())).length, 1);
reader.close();
await assert.rejects(collect(reader.read()));
await assert.rejects(Reader.open({ ...files, data: new Uint8Array(16) }));
