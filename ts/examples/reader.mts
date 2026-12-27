import { Reader } from "./tape.mjs";
import { load } from "./files.mjs";

const reader = await Reader.open(await load());
// Restrict the query to one topic.
for (const message of await reader.query({ topics: ["/imu"] })) {
    console.log(message.publishTs, Array.from(message.payload));
}
reader.close();
