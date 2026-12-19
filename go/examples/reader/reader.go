package main

import (
	"fmt"
	"os"

	"github.com/dasimagin/tape/go"
)

func check(err error) {
	if err != nil {
		panic(err)
	}
}

func main() {
	path := os.Args[1]
	reader, err := tape.Open(path, nil)
	check(err)
	defer reader.Close()

	// Restrict the query to one topic.
	for message, err := range reader.Read(tape.Query{Topics: []string{"/imu"}}) {
		check(err)
		fmt.Println(message.PublishTS, message.Payload)
	}
}
