import init, { type Native } from "./native.mjs";

export enum Encoding { RAW, FBS, PBF }
export enum Compression { NONE, LZ4, ZSTD }
export enum Timeline { PUBLISH, SOURCE }

export interface Topic {
    readonly id: number;
    readonly name: string;
    readonly messageType: string;
    readonly encoding: Encoding;
    readonly compression: Compression;
    readonly schema: Uint8Array;
}

export interface Message {
    topic: Topic;
    publishTs: bigint;
    sourceTs: bigint;
    payload: Uint8Array;
}

export interface Query {
    topics?: readonly (string | Topic)[];
    start?: bigint;
    end?: bigint;
    timeline?: Timeline;
    signal?: AbortSignal;
}

export type ReadRange = (offset: bigint, length: number, signal?: AbortSignal) => Promise<Uint8Array>;
type Bytes = Blob | Uint8Array;
export interface Files { meta: Bytes; index: Bytes; data: Bytes | ReadRange }
export interface Recording { meta: Blob; index: Blob; data: Blob }
export interface WriterOptions { chunkBytes?: number; chunkMessages?: number; segmentEntries?: number }
export interface TopicOptions { encoding?: Encoding; compression?: Compression; schema?: Uint8Array }

const maxTime = (1n << 64n) - 1n;
const text = new TextEncoder();

function timestamp(t: bigint) {
    if (typeof t !== "bigint" || t < 0n || t > maxTime) throw new RangeError("Expected a u64 bigint");
    return t;
}

function size(n: number, min = 0, max = 0x7fffffff) {
    if (!Number.isInteger(n) || n < min || n > max) throw new RangeError("Invalid size or option");
    return n;
}

function check(status: number) {
    if (!status) return;
    const errors = ["", "Invalid data or argument", "Truncated recording", "Chunk exceeds limit",
        "Size overflow", "Out of memory", "I/O error", "Unexpected EOF", "Index checksum mismatch"];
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
        const uuid = crypto.getRandomValues(new Uint8Array(16));
        uuid[6] = (uuid[6] & 15) | 64;
        uuid[8] = (uuid[8] & 63) | 128;
        this.#handle = withBytes(m, uuid, p => m._create(p, size(opts.chunkBytes ?? 1 << 20, 1),
            size(opts.chunkMessages ?? 0), size(opts.segmentEntries ?? 256)));
        if (!this.#handle) throw new Error("Cannot create writer");
    }

    static async create(options: WriterOptions = {}) { return new Writer(await init(), options); }

    addTopic(name: string, messageType: string, options: TopicOptions = {}): Topic {
        if (!this.#handle) throw new Error("Writer closed");
        if (!name || !messageType || name.includes("\0") || messageType.includes("\0") ||
            this.#topics.has(name)) throw new Error("Invalid or duplicate topic");
        const { encoding = Encoding.RAW, compression = Compression.NONE, schema = new Uint8Array() } = options;
        const m = this.#m;
        const id = Number(withBytes(m, text.encode(name + "\0"), n =>
            withBytes(m, text.encode(messageType + "\0"), t =>
                withBytes(m, schema, s => m._add(this.#handle, n, t, size(encoding, 0, 2),
                    size(compression, 0, 2), s, schema.length)))));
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

    flush() {
        if (!this.#handle) throw new Error("Writer closed");
        check(this.#m._tape_writer_flush(this.#handle));
    }

    snapshot(): Recording {
        // Reuse immutable Blob prefixes across snapshots of a growing tape.
        const [meta, index, data] = this.#parts.map(parts => {
            if (parts.length === 1 && parts[0] instanceof Blob) return parts[0];
            const file = new Blob(parts);
            parts.length = 0;
            parts.push(file);
            return file;
        });
        return { meta, index, data };
    }

    close(): Recording {
        if (this.#handle) {
            const status = this.#m._tape_writer_close(this.#handle);
            this.#handle = 0;
            check(status);
        }
        return this.snapshot();
    }
}

async function bytes(value: Bytes) {
    return value instanceof Blob ? new Uint8Array(await value.arrayBuffer()) : value;
}

async function range(data: Files["data"], offset: bigint, length: number, signal?: AbortSignal) {
    signal?.throwIfAborted();
    const chunk = typeof data === "function" ? await data(offset, length, signal)
        : await bytes(data.slice(Number(offset), Number(offset) + length));
    signal?.throwIfAborted();
    if (chunk.length !== length) throw new Error("Truncated data range");
    return chunk;
}

async function snapshot(m: Native, files: Files, limit: number, signal?: AbortSignal) {
    const [index, meta, header] = await Promise.all([bytes(files.index), bytes(files.meta),
        range(files.data, 0n, 16, signal)]);
    const topics = new Map<number, Topic>();
    m.topic = (id, name, messageType, encoding, compression, schema) =>
        topics.set(id >>> 0, Object.freeze({ id: id >>> 0, name, messageType, encoding, compression, schema }));
    const owned: number[] = [];
    let handle = 0;
    function release() {
        if (handle) m._tape_reader_close(handle);
        for (const ptr of owned) m._free(ptr);
    }
    try {
        for (const b of [meta, index, header]) owned.push(copy(m, b));
        handle = m._open_reader(owned[0], meta.length, owned[1], index.length, owned[2], limit);
        if (!handle) throw new Error("Invalid tape header or metadata");
        return { handle, topics, indexSize: index.length, finished: !!m._tape_reader_finished(handle),
            data: files.data, release };
    } catch (err) {
        release();
        throw err;
    }
}

type Snapshot = Awaited<ReturnType<typeof snapshot>>;

function delay(ms: number, signal?: AbortSignal) {
    signal?.throwIfAborted();
    return new Promise<void>((resolve, reject) => {
        const timer = setTimeout(() => {
            signal?.removeEventListener("abort", abort);
            resolve();
        }, ms);
        function abort() {
            clearTimeout(timer);
            reject(signal?.reason);
        }
        signal?.addEventListener("abort", abort, { once: true });
    });
}

export class Reader {
    #m: Native;
    #initial: Snapshot;
    #limit: number;
    #closed = false;
    #active = 0;

    private constructor(m: Native, initial: Snapshot, limit: number) {
        this.#m = m;
        this.#initial = initial;
        this.#limit = limit;
    }

    static async open(files: Files, options: { maxBodySize?: number; signal?: AbortSignal } = {}) {
        const m = await init();
        const limit = size(options.maxBodySize ?? 256 << 20, 1);
        return new Reader(m, await snapshot(m, files, limit, options.signal), limit);
    }

    get topics(): readonly Topic[] { return [...this.#initial.topics.values()]; }
    get finished() { return this.#initial.finished; }

    close() {
        if (this.#closed) return;
        this.#closed = true;
        if (!this.#active) this.#initial.release();
    }

    read(query: Query = {}) { return this.#iterate(query); }

    stream(refresh: () => Files | Promise<Files>, query: Query & { pollIntervalMs?: number } = {}) {
        return this.#iterate(query, refresh, size(query.pollIntervalMs ?? 50, 1));
    }

    #cursor(q: Query) {
        const start = timestamp(q.start ?? 0n);
        const end = timestamp(q.end ?? maxTime);
        if (start > end) throw new RangeError("Invalid time interval");
        const ids = q.topics?.map(t => {
            const topic = typeof t === "string" ? this.topics.find(x => x.name === t) : t;
            if (!topic || this.#initial.topics.get(topic.id) !== topic) throw new Error("Unknown topic");
            return topic.id;
        });
        const create = (p: number) => this.#m._query(this.#initial.handle, p, ids?.length ?? 0,
            size(q.timeline ?? Timeline.PUBLISH, 0, 1), start, end, 0);
        return ids ? withBytes(this.#m, new Uint8Array(new Uint32Array(ids).buffer), create) : create(0);
    }

    async *#iterate(q: Query, refresh?: () => Files | Promise<Files>, ms = 50): AsyncGenerator<Message, void, void> {
        const m = this.#m;
        const ensureOpen = () => {
            if (this.#closed) throw new Error("Reader closed");
            q.signal?.throwIfAborted();
        };
        ensureOpen();
        let current = this.#initial;
        let cursor = this.#cursor(q);
        if (!cursor) throw new Error("Cannot open query");
        this.#active++;
        let offset!: bigint, length!: number, item!: Message;
        try {
            while (true) {
                ensureOpen();
                // Install the callback immediately before each synchronous WASM call.
                m.request = (off, len) => { offset = BigInt.asUintN(64, off); length = len; };
                const status = m._next_range(cursor);
                if (status === -1) {
                    if (current.finished || !refresh) return;
                    const files = await refresh();
                    ensureOpen();
                    const n = files.index instanceof Blob ? files.index.size : files.index.length;
                    if (n === current.indexSize) {
                        await delay(ms, q.signal);
                        continue;
                    }
                    const next = await snapshot(m, files, this.#limit, q.signal);
                    const resumed = m._query(next.handle, 0, 0, 0, 0n, 0n, cursor);
                    if (!resumed) {
                        next.release();
                        throw new Error("Recording replaced or truncated");
                    }
                    m._tape_query_close(cursor);
                    if (current !== this.#initial) current.release();
                    current = next;
                    cursor = resumed;
                    continue;
                }
                check(status);
                const chunk = await range(current.data, offset, length, q.signal);
                ensureOpen();
                const p = copy(m, chunk);
                try {
                    check(m._supply(cursor, p, length));
                    const receive: Native["message"] = (id, pub, src, payload) => {
                        item = { topic: current.topics.get(id >>> 0)!, publishTs: BigInt.asUintN(64, pub),
                            sourceTs: BigInt.asUintN(64, src), payload };
                    };
                    while (true) {
                        ensureOpen();
                        m.message = receive;
                        const code = m._next_message(cursor);
                        if (code === -1) break;
                        check(code);
                        yield item;
                    }
                } finally {
                    m._free(p);
                }
            }
        } finally {
            m._tape_query_close(cursor);
            if (current !== this.#initial) current.release();
            if (!--this.#active && this.#closed) this.#initial.release();
        }
    }
}
