import { Reader, Writer } from "./tape.mjs";

const writer = await Writer.create();
const imu = writer.addTopic("/imu", "robot.Imu");
writer.write(imu, new Uint8Array([1, 2, 3]), 100n, 80n);
const reader = await Reader.open(writer.close());

try {
    for await (const message of reader.read({ topics: ["/imu"] })) {
        console.log(message.publishTs, Array.from(message.payload));
    }
} finally {
    reader.close();
}
