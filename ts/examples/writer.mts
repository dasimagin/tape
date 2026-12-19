import { Writer } from "./tape.mjs";
import { save } from "./files.mjs";

const writer = await Writer.create();
const imu = writer.addTopic("/imu", "robot.Imu");
writer.write(imu, new Uint8Array([1, 2, 3]), 100n, 80n);

// Save the three blobs returned by close().
await save(writer.close());
