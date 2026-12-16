// Copy a single-topic Python fixture through the Go reader and writer.
package main

import (
	"github.com/dasimagin/tape/go"
	"os"
)

func check(err error) {
	if err != nil {
		panic(err)
	}
}

func main() {
	r, err := tape.Open(os.Args[1], nil)
	check(err)
	defer r.Close()
	if !r.Finished() {
		panic("missing stop token")
	}
	w, err := tape.Create(os.Args[2], nil)
	check(err)
	defer w.Close()
	topic, err := w.AddTopic(*r.Topics()["/imu"])
	check(err)
	for m, err := range r.Read(tape.Query{}) {
		check(err)
		check(w.Write(topic, m.Payload, m.PublishTS, m.SourceTS))
	}
	check(w.Close())
}
