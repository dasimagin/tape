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

const writer = await Writer.create();
const t = writer.addTopic("a", "bytes", { compression: Compression.LZ4 });
writer.write(t, new Uint8Array([1]), 8n);
writer.flush();
writer.write(t, new Uint8Array([2]), 8n);
writer.flush();
writer.write(writer.addTopic("b", "bytes"), new Uint8Array(), 1n);
const recording = writer.close();
assert.equal(recording.index.size, 16 + 3 * 60);
const reader = await Reader.open(recording);
const messages = await collect(reader.read());
assert.equal(messages[0].publishTs, 8n);
assert.equal(messages[2].topic.name, "b");
const abort = new AbortController();
abort.abort();
await assert.rejects(collect(reader.read({ signal: abort.signal })), { name: "AbortError" });
reader.close();
await assert.rejects(collect(reader.read()));
await assert.rejects(Reader.open({ ...files, data: new Uint8Array(16) }));

// Exercise multiple batches within one chunk and a second chunk on demand.
const many = await Writer.create();
const stream = many.addTopic("samples", "bytes", { compression: Compression.ZSTD });
for (let i = 0; i < 300; ++i) many.write(stream, new Uint8Array([i]), BigInt(i));
many.flush();
many.write(stream, new Uint8Array([7]), 300n);
const sample = many.close();
const ranges = [];
const failure = new Error("Read failed");
let fail = false;
const samples = await Reader.open({ ...sample, data: async (offset, length, signal) => {
    ranges.push(offset);
    if (fail) throw failure;
    const bytes = await sample.data.slice(Number(offset), Number(offset) + length).arrayBuffer();
    signal?.throwIfAborted();
    return new Uint8Array(bytes);
}});
for await (const msg of samples.read()) {
    assert.equal(msg.publishTs, 0n);
    break;
}
assert.deepEqual(ranges, [0n, 16n]);
const first = samples.read();
assert.equal((await first.next()).value.publishTs, 0n);
const last = await collect(samples.read({ start: 300n }));
assert.equal(last.length, 1);
assert.equal(last[0].topic, samples.topics[0]);
assert.equal((await first.next()).value.publishTs, 1n);
await first.return();
fail = true;
await assert.rejects(collect(samples.read()), err => err === failure);
fail = false;
const all = await collect(samples.read());
assert.equal(all.length, 301);
for (let i = 0; i < 300; ++i) {
    assert.equal(all[i].publishTs, BigInt(i));
    assert.equal(all[i].payload[0], i & 255);
}
const interrupted = samples.read();
await interrupted.next();
samples.close();
await assert.rejects(interrupted.next(), /Reader closed/);

const controller = new AbortController();
const cancellable = await Reader.open({ ...files, data: async (offset, n, signal) => {
    if (offset > 0n && signal) {
        assert.equal(signal, controller.signal);
        controller.abort();
    }
    return files.data.subarray(Number(offset), Number(offset) + n);
}});
await assert.rejects(collect(cancellable.read({ signal: controller.signal })), { name: "AbortError" });
assert.equal((await collect(cancellable.read())).length, 6);
cancellable.close();
