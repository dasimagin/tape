export interface Native {
    HEAPU8: Uint8Array;
    _malloc(size: number): number;
    _free(ptr: number): void;

    emit(file: number, data: Uint8Array): void;
    _create(bytes: number, messages: number): number;
    _add(w: number, name: number, type: number, encoding: number, compression: number, schema: number, size: number): bigint;
    _put(w: number, id: number, payload: number, size: number, pub: bigint, src: bigint): number;
    _tape_writer_close(w: number): number;

    _open_reader(maxChunkBytes: number, maxCacheBytes: number): number;
    _read_header(r: number, type: number, bytes: number, size: number): number;
    _push_meta(r: number, bytes: number, size: number): number;
    _finish_meta(r: number): number;
    _push_index(r: number, bytes: number, size: number): number;
    _finish_index(r: number): number;
    _get_uuid(r: number): number;
    addType(id: number, name: Uint8Array, encoding: Uint8Array, schema: Uint8Array): void;
    addTopic(id: number, name: Uint8Array, typeId: number, compression: number): void;
    _list_topics(r: number): void;
    _read_stats(r: number, topics: number, count: number): number;
    _close_reader(r: number): void;

    _open_query(r: number, topics: number, count: number, timeline: number, min: bigint, max: bigint, includePrevious: boolean): number;
    _read_batch(q: number): number;
    _get_messages(q: number): number;
    _get_messages_size(q: number): number;
    _get_payloads(q: number): number;
    _get_payloads_size(q: number): number;
    _get_needed_offset(q: number): bigint;
    _get_needed_size(q: number): number;
    _add_chunk(q: number, bytes: number, size: number): number;
    _close_query(q: number): void;
}
export default function init(): Promise<Native>;
