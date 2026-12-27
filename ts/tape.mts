import init, { type Native } from "./native.mjs";

export enum Compression { NONE, LZ4, ZSTD }
export enum Timeline { PUBLISH, SOURCE }

export interface Topic {
    readonly id: number;
    readonly name: string;
    readonly messageType: string;
    readonly encoding: string;
    readonly compression: Compression;
    readonly schema: Uint8Array;
}

export interface Recording { meta: Blob; index: Blob; data: Blob }
export interface WriterOptions { chunkBytes?: number; chunkMessages?: number }
export interface TopicOptions { encoding?: string; compression?: Compression; schema?: Uint8Array }

export interface TypeDescriptor {
    readonly id: number;
    readonly name: string;
    readonly encoding: string;
    readonly schema?: Uint8Array;
}

export interface TopicDescriptor {
    readonly id: number;
    readonly name: string;
    readonly typeId: number;
    readonly compression: Compression;
}

export interface Message {
    readonly topicId: number;
    readonly publishTs: bigint;
    readonly sourceTs: bigint;
    readonly payload: Uint8Array<ArrayBuffer>;
}

// Both bounds are inclusive.
export interface TimeRange { readonly min: bigint; readonly max: bigint }

// Ranges are zero if there are no messages.
export interface TopicStat {
    readonly publish: TimeRange;
    readonly source: TimeRange;
    readonly messageCount: number;
}

export interface TopicStats {
    readonly total: TopicStat;
    topic(topicId: number): TopicStat | undefined;
}

export interface Source { meta: Blob; index: Blob; data: Blob }
export interface ReaderOptions { maxChunkBytes?: number; maxCacheBytes?: number }

export interface QueryOptions {
    topics?: readonly string[]; // empty selects all
    timeline?: Timeline;
    time?: TimeRange;
    includePrevious?: boolean; // add the last message before time.min from each topic
}

const maxU64 = (1n << 64n) - 1n;
const text = new TextEncoder();
const utf8 = new TextDecoder();

function timestamp(t: bigint) {
    if (typeof t !== "bigint" || t < 0n || t > maxU64) throw new RangeError("Expected a u64 bigint");
    return t;
}

function size(n: number, min = 0, max = 0x7fffffff) {
    if (!Number.isInteger(n) || n < min || n > max) throw new RangeError("Invalid size or option");
    return n;
}

function check(status: number) {
    if (!status) return;
    const errors = ["", "Invalid argument", "Corrupted recording", "Chunk exceeds limit",
        "Out of memory", "I/O error", "Unexpected EOF", "Name already registered",
        "Unsupported format version"];
    throw new Error(errors[status] ?? "Tape error " + status);
}

function copy(m: Native, bytes: Uint8Array) {
    const p = m._malloc(size(bytes.byteLength) || 1);
    if (!p) throw new Error("WASM allocation failed");
    m.HEAPU8.set(bytes, p);
    return p;
}

function withBytes<T>(m: Native, bytes: Uint8Array, use: (p: number) => T): T {
    const p = copy(m, bytes);
    try { return use(p); } finally { m._free(p); }
}

export class Writer {
    #parts: BlobPart[][] = [[], [], []];
    #topics = new Map<string, Topic>();
    #handle: number;
    #m: Native;

    private constructor(m: Native, opts: WriterOptions) {
        this.#m = m;
        m.emit = (i, bytes) => this.#parts[i].push(bytes as Uint8Array<ArrayBuffer>);
        this.#handle = m._create(size(opts.chunkBytes ?? 1 << 20, 1),
            size(opts.chunkMessages ?? 0));
        if (!this.#handle) throw new Error("Cannot create writer");
    }

    static async create(options: WriterOptions = {}) { return new Writer(await init(), options); }

    addTopic(name: string, messageType: string, options: TopicOptions = {}): Topic {
        if (!this.#handle) throw new Error("Writer closed");
        if (!name || !messageType || name.includes("\0") || messageType.includes("\0") ||
            this.#topics.has(name)) throw new Error("Invalid or duplicate topic");
        const encoding = options.encoding || "raw";
        if (encoding.includes("\0")) throw new Error("Invalid encoding");
        const { compression = Compression.NONE, schema = new Uint8Array() } = options;
        const m = this.#m;
        const id = Number(withBytes(m, text.encode(name + "\0"), n =>
            withBytes(m, text.encode(messageType + "\0"), t =>
                withBytes(m, text.encode(encoding + "\0"), e =>
                    withBytes(m, schema, s => m._add(this.#handle, n, t, e,
                        size(compression, 0, 2), s, schema.length))))));
        if (id < 0) check(-id);
        const topic = Object.freeze({ id, name, messageType, encoding, compression, schema: schema.slice() });
        this.#topics.set(name, topic);
        return topic;
    }

    write(topic: Topic | string, payload: Uint8Array, publishTs: bigint, sourceTs = publishTs) {
        if (!this.#handle) throw new Error("Writer closed");
        const t = typeof topic === "string" ? this.#topics.get(topic) : topic;
        if (!t || this.#topics.get(t.name) !== t) throw new Error("Unknown topic");
        withBytes(this.#m, payload, p => check(this.#m._put(this.#handle, t.id, p, payload.length,
            timestamp(publishTs), timestamp(sourceTs))));
    }

    close(): Recording {
        if (this.#handle) {
            const status = this.#m._tape_writer_close(this.#handle);
            this.#handle = 0;
            check(status);
        }
        const [meta, index, data] = this.#parts.map(parts => new Blob(parts));
        return { meta, index, data };
    }
}

// Statuses of a query, see tape_status.
const statusOk = 0, statusEof = 6, statusNeedChunk = 9;

const headerSize = 32;
const partSize = 1 << 20; // meta and index are read in parts

async function readPart(file: Blob, offset: number, length: number) {
    return new Uint8Array(await file.slice(offset, offset + length).arrayBuffer());
}

async function readContents(m: Native, file: Blob, push: (p: number, length: number) => number) {
    for (let offset = headerSize; offset < file.size; offset += partSize) {
        const bytes = await readPart(file, offset, partSize);
        withBytes(m, bytes, p => check(push(p, bytes.length)));
    }
}

function withIds<T>(m: Native, ids: readonly number[], use: (p: number) => T): T {
    return withBytes(m, new Uint8Array(new Uint32Array(ids).buffer), use);
}

function getUuid(m: Native, reader: number) {
    const p = m._get_uuid(reader);
    const hex = Array.from(m.HEAPU8.subarray(p, p + 16), byte => byte.toString(16).padStart(2, "0")).join("");
    return hex.replace(/^(.{8})(.{4})(.{4})(.{4})/, "$1-$2-$3-$4-");
}

// No IDs select all topics.
function getStat(m: Native, reader: number, ids: readonly number[]): TopicStat {
    const p = withIds(m, ids, topics => m._read_stats(reader, topics, ids.length));
    if (!p) throw new Error("Cannot read statistics");
    const [publishMin, publishMax, sourceMin, sourceMax, count] = new BigUint64Array(m.HEAPU8.buffer, p, 5);
    return {
        publish: { min: publishMin, max: publishMax },
        source: { min: sourceMin, max: sourceMax },
        messageCount: Number(count),
    };
}

// Append the messages of the current batch, see batch_message in bridge.c.
function takeBatch(m: Native, query: number, messages: Message[]) {
    const table = m._get_messages(query);
    const count = m._get_messages_size(query) / 32;
    const times = new BigUint64Array(m.HEAPU8.buffer, table, count * 4);
    const fields = new Uint32Array(m.HEAPU8.buffer, table, count * 8);
    const start = m._get_payloads(query);
    const payloads = m.HEAPU8.slice(start, start + m._get_payloads_size(query));
    for (let i = 0; i < count; ++i) {
        const offset = fields[i * 8 + 5];
        messages.push({
            topicId: fields[i * 8 + 4],
            publishTs: times[i * 4],
            sourceTs: times[i * 4 + 1],
            payload: payloads.subarray(offset, offset + fields[i * 8 + 6]),
        });
    }
}

export class Reader {
    readonly uuid: string;
    readonly types: readonly TypeDescriptor[];
    readonly topics: readonly TopicDescriptor[];
    readonly stats: TopicStats;

    #m: Native | undefined; // undefined after close
    #handle: number;
    #data: Blob;
    #queries = new Set<number>();

    private constructor(m: Native, handle: number, data: Blob) {
        this.#m = m;
        this.#handle = handle;
        this.#data = data;

        const types: TypeDescriptor[] = [];
        const topics: TopicDescriptor[] = [];
        m.addType = (id, name, encoding, schema) => types.push({
            id, name: utf8.decode(name), encoding: utf8.decode(encoding),
            schema: schema.length ? schema : undefined,
        });
        m.addTopic = (id, name, typeId, compression) => topics.push({
            id, name: utf8.decode(name), typeId, compression,
        });
        m._list_topics(handle);

        const stats = new Map(topics.map(t => [t.id, getStat(m, handle, [t.id])]));
        this.uuid = getUuid(m, handle);
        this.types = types;
        this.topics = topics;
        this.stats = { total: getStat(m, handle, []), topic: id => stats.get(id) };
    }

    static async open(source: Source, options: ReaderOptions = {}): Promise<Reader> {
        const maxChunkBytes = size(options.maxChunkBytes ?? 256 << 20, 1);
        const maxCacheBytes = size(options.maxCacheBytes ?? 256 << 20);
        const m = await init();
        const handle = m._open_reader(maxChunkBytes, maxCacheBytes);
        if (!handle) throw new Error("Cannot create reader");
        try {
            for (const [type, file] of [source.meta, source.index, source.data].entries()) {
                const header = await readPart(file, 0, headerSize);
                withBytes(m, header, p => check(m._read_header(handle, type, p, header.length)));
            }
            await readContents(m, source.meta, (p, length) => m._push_meta(handle, p, length));
            check(m._finish_meta(handle));
            await readContents(m, source.index, (p, length) => m._push_index(handle, p, length));
            check(m._finish_index(handle));
            return new Reader(m, handle, source.data);
        } catch (error) {
            m._close_reader(handle);
            throw error;
        }
    }

    // Return all matching messages in time order.
    async query(options: QueryOptions = {}): Promise<Message[]> {
        const m = this.#m;
        if (!m) throw new Error("Reader closed");
        const ids = (options.topics ?? []).map(name => {
            const topic = this.topics.find(t => t.name === name);
            if (!topic) throw new Error("Unknown topic: " + name);
            return topic.id;
        });
        const timeline = size(options.timeline ?? Timeline.PUBLISH, 0, 1);
        const { min, max } = options.time ?? { min: 0n, max: maxU64 };
        if (timestamp(min) > timestamp(max)) throw new RangeError("Invalid time range");

        const query = withIds(m, ids, topics =>
            m._open_query(this.#handle, topics, ids.length, timeline, min, max,
                options.includePrevious ?? false));
        if (!query) throw new Error("Cannot create query");
        this.#queries.add(query);
        try {
            const messages: Message[] = [];
            while (true) {
                const status = m._read_batch(query);
                if (status !== statusOk && status !== statusNeedChunk && status !== statusEof) check(status);
                takeBatch(m, query, messages);
                if (status === statusEof) return messages;
                if (status === statusNeedChunk) {
                    const offset = Number(BigInt.asUintN(64, m._get_needed_offset(query)));
                    const chunk = await readPart(this.#data, offset, m._get_needed_size(query));
                    // The reader could be closed while the file was read.
                    if (!this.#m) throw new Error("Reader closed");
                    withBytes(m, chunk, p => check(m._add_chunk(query, p, chunk.length)));
                }
            }
        } finally {
            if (this.#queries.delete(query)) m._close_query(query);
        }
    }

    close(): void {
        const m = this.#m;
        if (!m) return;
        for (const query of this.#queries) m._close_query(query);
        this.#queries.clear();
        m._close_reader(this.#handle);
        this.#m = undefined;
    }
}
