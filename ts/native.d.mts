export interface Native {
    HEAPU8: Uint8Array;
    _malloc(size: number): number;
    _free(ptr: number): void;
    emit(file: number, data: Uint8Array): void;
    topic(id: number, name: string, type: string, encoding: number, compression: number, schema: Uint8Array): void;
    message(id: number, pub: bigint, src: bigint, payload: Uint8Array): void;
    request(offset: bigint, size: number): void;
    _create(uuid: number, bytes: number, messages: number, segments: number): number;
    _add(w: number, name: number, type: number, encoding: number, compression: number, schema: number, size: number): bigint;
    _put(w: number, id: number, payload: number, size: number, pub: bigint, src: bigint): number;
    _tape_writer_flush(w: number): number;
    _tape_writer_close(w: number): number;
    _open_reader(meta: number, m: number, index: number, i: number, header: number, limit: number): number;
    _tape_reader_close(r: number): void;
    _tape_reader_finished(r: number): number;
    _query(r: number, ids: number, count: number, timeline: number, start: bigint, end: bigint, prev: number): number;
    _next_range(q: number): number;
    _supply(q: number, data: number, length: number): number;
    _next_message(q: number): number;
    _tape_query_close(q: number): void;
}
export default function init(): Promise<Native>;
