export interface Native {
    HEAPU8: Uint8Array;
    _malloc(size: number): number;
    _free(ptr: number): void;
    emit(file: number, data: Uint8Array): void;
    topic(id: number, name: string, type: string, encoding: string, compression: number, schema: Uint8Array): void;
    message(id: number, pub: bigint, src: bigint, payload: Uint8Array): boolean;
    read(file: number, offset: bigint, ptr: number, size: number): Promise<number>;
    _create(bytes: number, messages: number, segments: number): number;
    _add(w: number, name: number, type: number, encoding: number, compression: number, schema: number, size: number): bigint;
    _put(w: number, id: number, payload: number, size: number, pub: bigint, src: bigint): number;
    _tape_writer_flush(w: number): number;
    _tape_writer_close(w: number): number;
    _open_reader(metaSize: bigint, indexSize: bigint, dataSize: bigint, limit: number): Promise<number>;
    _tape_reader_close(r: number): void;
    _query(r: number, ids: number, count: number, timeline: number, start: bigint, end: bigint): number;
    deliver(): Promise<boolean>;
    _read_query(q: number): Promise<number>;
    _tape_query_close(q: number): void;
}
export default function init(): Promise<Native>;
