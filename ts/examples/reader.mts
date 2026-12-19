import { Reader } from "./tape.mjs";
import { load } from "./files.mjs";

const reader = await Reader.open(await load());
try {
    // Restrict the query to one topic.
    for await (const message of reader.read({ topics: ["/imu"] })) {
        console.log(message.publishTs, Array.from(message.payload));
    }
} finally {
    reader.close();
}
