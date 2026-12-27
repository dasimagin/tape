import { mkdir, readFile, writeFile } from "node:fs/promises";
import { join } from "node:path";

const path = process.argv[2];

export async function save(recording) {
    await mkdir(path);
    for (const [name, blob] of Object.entries(recording)) {
        await writeFile(join(path, name), new Uint8Array(await blob.arrayBuffer()));
    }
}

export async function load() {
    return {
        meta: new Blob([await readFile(join(path, "meta"))]),
        index: new Blob([await readFile(join(path, "index"))]),
        data: new Blob([await readFile(join(path, "data"))]),
    };
}
