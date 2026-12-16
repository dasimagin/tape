# Tape for Go

Import `github.com/dasimagin/tape/go` as `tape`. Build with Bazel and cgo.
The C core owns the format, compression, indexing and query logic.

```go
w, err := tape.Create("recording", nil)
if err != nil { return err }
defer w.Close()
imu, err := w.AddTopic(tape.Topic{Name: "/imu", MessageType: "robot.Imu",
    Encoding: tape.FBS, Compression: tape.ZSTD})
if err != nil { return err }
if err := w.Write(imu, payload, 100, 80); err != nil { return err }
if err := w.Close(); err != nil { return err }

r, err := tape.Open("recording", nil)
if err != nil { return err }
defer r.Close()
for msg, err := range r.Read(tape.Query{Topics: []string{"/imu"}}) {
    if err != nil { return err }
    fmt.Println(msg.PublishTS, msg.Payload)
}
```

- Create requires a new directory. Nil options use 1 MiB chunks and
  256 entries per segment. Explicit zero message or segment limits disable
  those limits. Write accepts an optional source time, defaulting to publish time.
  Flush commits pending chunks. Close also appends the index stop token.
- Open maps the recording and defaults to a 256 MiB chunk body limit.
  Read returns a finite snapshot. A nil topic list selects all topics.
  Bounds are inclusive. A nil End leaves the upper bound open.
- Stream(ctx, query) follows commits from the beginning until stop or
  cancellation. The original snapshot stays fixed. Messages own their payloads.
  Use handles from one goroutine at a time. Close each handle after use.
