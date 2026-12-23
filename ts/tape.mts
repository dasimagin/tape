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
export interface TopicOptions { encoding?: string; compression?: Compression; schema?: Uint8Array }

const maxU64 = (1n << 64n) - 1n;
const text = new TextEncoder();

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
    const errors = ["", "Invalid data or argument", "Truncated recording", "Chunk exceeds limit",
        "Size overflow", "Out of memory", "I/O error", "Unexpected EOF"];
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
            size(opts.chunkMessages ?? 0), size(opts.segmentEntries ?? 256));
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

function byteLength(input: Files["data"]) {
    // Range callbacks report truncation on read. Their total size is unknown.
    if (typeof input === "function") return maxU64;
    return BigInt(input instanceof Blob ? input.size : input.byteLength);
}

async function openReader(files: Files, limit: number, signal?: AbortSignal, topics = new Map<number, Topic>()) {
    const m = await init();
    const inputs = [files.meta, files.index, files.data];
    const state = { signal, error: undefined as unknown };
    const batch: Message[] = [];
    m.read = async (file, off, ptr, size) => {
        try {
            // Let the iterator consume the current chunk before fetching the next.
            if (batch.length && !(await m.deliver())) return -1;
            state.signal?.throwIfAborted();
            const source = inputs[file];
            const offset = BigInt.asUintN(64, off);
            const start = Number(offset);
            const bytes = typeof source === "function" ? await source(offset, size, state.signal)
                : source instanceof Blob ? new Uint8Array(await source.slice(start, start + size).arrayBuffer())
                : source.subarray(start, start + size);
            state.signal?.throwIfAborted();
            if (bytes.byteLength !== size) throw new Error("Truncated data range");
            m.HEAPU8.set(bytes, ptr);
            return size;
        } catch (error) {
            // Let C unwind normally and release its allocations before rethrowing.
            state.error = error;
            return -1;
        }
    };
    m.topic = (id, name, messageType, encoding, compression, schema) => {
        id >>>= 0;
        if (!topics.has(id)) topics.set(id, Object.freeze({ id, name, messageType, encoding, compression, schema }));
    };
    m.message = (id, pub, src, payload) => {
        batch.push({ topic: topics.get(id >>> 0)!, publishTs: BigInt.asUintN(64, pub),
            sourceTs: BigInt.asUintN(64, src), payload });
        return batch.length === 128;
    };
    const handle = await m._open_reader(byteLength(files.meta), byteLength(files.index),
        byteLength(files.data), limit);
    if (!handle) throw state.error ?? new Error("Invalid tape header or metadata");
    state.signal = undefined;
    return { m, handle, topics, state, batch };
}

type Session = Awaited<ReturnType<typeof openReader>>;

export class Reader {
    #closed = false;
    #busy = false;
    #initial: Session;
    #files: Files;
    #limit: number;

    private constructor(initial: Session, files: Files, limit: number) {
        this.#initial = initial;
        this.#files = files;
        this.#limit = limit;
    }

    static async open(files: Files, options: { maxBodySize?: number; signal?: AbortSignal } = {}) {
        const limit = size(options.maxBodySize ?? 256 << 20, 1);
        return new Reader(await openReader(files, limit, options.signal), files, limit);
    }

    get topics(): readonly Topic[] { return [...this.#initial.topics.values()]; }

    close() {
        if (this.#closed) return;
        this.#closed = true;
        if (!this.#busy) this.#initial.m._tape_reader_close(this.#initial.handle);
    }

    #cursor({ m, handle }: Session, q: Query) {
        const start = timestamp(q.start ?? 0n);
        const end = timestamp(q.end ?? maxU64);
        if (start > end) throw new RangeError("Invalid time interval");
        const ids = q.topics?.map(t => {
            const topic = typeof t === "string" ? this.topics.find(x => x.name === t) : t;
            if (!topic || this.#initial.topics.get(topic.id) !== topic) throw new Error("Unknown topic");
            return topic.id;
        });
        const create = (p: number) => m._query(handle, p, ids?.length ?? 0,
            size(q.timeline ?? Timeline.PUBLISH, 0, 1), start, end);
        return ids ? withBytes(m, new Uint8Array(new Uint32Array(ids).buffer), create) : create(0);
    }

    async *read(q: Query = {}): AsyncGenerator<Message, void, void> {
        const ensureOpen = () => {
            if (this.#closed) throw new Error("Reader closed");
            q.signal?.throwIfAborted();
        };
        ensureOpen();
        // Overlapping iterators need independent C stacks while suspended.
        const session = this.#busy
            ? await openReader(this.#files, this.#limit, q.signal, this.#initial.topics) : this.#initial;
        const { m, handle, state, batch } = session;
        if (session === this.#initial) this.#busy = true;
        let cursor = 0;
        try {
            ensureOpen();
            cursor = this.#cursor(session, q);
            if (!cursor) throw new Error("Cannot open query");
            state.signal = q.signal;

            // Suspend the producer at a full batch or before the next input read.
            let ready!: () => void;
            let resume: ((proceed: boolean) => void) | undefined;
            m.deliver = () => new Promise(resolve => {
                resume = resolve;
                ready();
            });
            let available = new Promise<void>(resolve => { ready = resolve; });
            const done = m._read_query(cursor);
            done.then(() => ready(), () => ready());
            try {
                while (true) {
                    await available;
                    for (const message of batch) {
                        ensureOpen();
                        yield message;
                    }
                    if (!resume) break;
                    ensureOpen();
                    batch.length = 0;
                    available = new Promise<void>(resolve => { ready = resolve; });
                    resume(true);
                    resume = undefined;
                }
                const status = await done;
                ensureOpen();
                if (state.error !== undefined) throw state.error;
                check(status);
            } finally {
                // A break or abort must unwind WASM before freeing the cursor.
                if (resume) {
                    resume(false);
                    await done;
                }
            }
        } finally {
            batch.length = 0;
            state.signal = undefined;
            state.error = undefined;
            if (cursor) m._tape_query_close(cursor);
            if (session === this.#initial) this.#busy = false;
            if (session !== this.#initial || this.#closed) m._tape_reader_close(handle);
        }
    }
}
