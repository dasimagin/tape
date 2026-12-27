---
title: TypeScript
weight: 5
---

Write one message to `/imu` and read it back from a new recording.
The examples use Node.js to save and load the three files.

```sh
bazel build //ts/examples:examples
recording="$(mktemp -d)/recording"
node bazel-bin/ts/examples/dist/writer.mjs "$recording"
node bazel-bin/ts/examples/dist/reader.mjs "$recording"
```

## Writer

{{< example "ts/examples/writer.mts" "typescript" >}}

## Reader

`Reader.open()` takes the three files of a recording as blobs. Open a
complete recording and keep its files unchanged while reading.

```ts
interface Source {
    meta: Blob;
    index: Blob;
    data: Blob;
}

class Reader {
    static open(source: Source, options?: ReaderOptions): Promise<Reader>;

    readonly uuid: string; // such as "01234567-89ab-7cde-8f10-32547698badc"
    readonly types: readonly TypeDescriptor[];
    readonly topics: readonly TopicDescriptor[];
    readonly stats: TopicStats;

    query(options?: QueryOptions): Promise<Message[]>;

    close(): void;
}
```

In a browser, a file selected by the user is already a blob. This example
opens a recording from `<input type="file" multiple>` and expects the user to
select `meta`, `index` and `data`.

```ts
const input = document.querySelector<HTMLInputElement>("input[type=file]")!;
const files = new Map([...input.files!].map(file => [file.name, file]));
const reader = await Reader.open({
    meta: files.get("meta")!,
    index: files.get("index")!,
    data: files.get("data")!,
});
```

Call `close()` to release the memory of the reader. It rejects queries that
have not finished.

### Types and topics

Several topics can share the same type.

```ts
interface TypeDescriptor {
    readonly id: number;
    readonly name: string;
    readonly encoding: string;
    readonly schema?: Uint8Array;
}

enum Compression { NONE, LZ4, ZSTD }

interface TopicDescriptor {
    readonly id: number;
    readonly name: string;
    readonly typeId: number;
    readonly compression: Compression;
}
```

### Memory limits

```ts
interface ReaderOptions {
    maxChunkBytes?: number;
    maxCacheBytes?: number;
}
```

- **`maxChunkBytes`** limits the size of a single chunk, both compressed and
  uncompressed. Reading a larger chunk rejects the query.
- **`maxCacheBytes`** limits the uncompressed chunks kept in memory, so that
  queries over the same time do not read them again. Chunks in use by
  unfinished queries stay in memory even above the limit. Set it to zero to
  keep only them.

Both limits are 256 MiB by default.

### Statistics

Get the time ranges on both timelines and the number of messages without
reading `data`. Timestamps are in nanoseconds.

```ts
interface TimeRange {
    readonly min: bigint;
    readonly max: bigint;
}

interface TopicStat {
    readonly publish: TimeRange;
    readonly source: TimeRange;
    readonly messageCount: number;
}

interface TopicStats {
    readonly total: TopicStat;
    topic(topicId: number): TopicStat | undefined;
}
```

`total` covers all topics. `topic()` returns `undefined` if there is no such
topic. The ranges are zero if there are no messages.

### Queries

Select messages by topic name and time. An empty topic list selects all
topics. Omit `time` to select the whole recording. Both time bounds are
inclusive.

```ts
enum Timeline { PUBLISH, SOURCE }

interface QueryOptions {
    topics?: readonly string[];
    timeline?: Timeline;
    time?: TimeRange;
    includePrevious?: boolean;
}

interface Message {
    readonly topicId: number;
    readonly publishTs: bigint;
    readonly sourceTs: bigint;
    readonly payload: Uint8Array<ArrayBuffer>;
}
```

`query()` returns all matching messages in time order on the selected
timeline, `PUBLISH` by default. Messages of one topic with equal timestamps
keep their write order. An unknown topic name rejects the query.

Set `includePrevious` to also get the last message before `time.min` from each
selected topic that has one. Use it to restore the state of all topics at the
start of the range. For example, a map written once at the start of
a recording is returned for any later range.

The whole result stays in memory, so read a large recording in parts by time.
Several queries can run at the same time.

Payloads remain valid after the reader closes. They can share one
`ArrayBuffer`. Copy a payload with `slice()` to keep it without the others.

### Example

{{< example "ts/examples/reader.mts" "typescript" >}}

## Node.js file helpers

{{< example "ts/examples/files.mjs" "javascript" >}}
