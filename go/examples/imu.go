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
	writer, err := tape.Create(path, nil)
	check(err)
	defer writer.Close()
	imu, err := writer.AddTopic(tape.Topic{Name: "/imu", MessageType: "robot.Imu"})
	check(err)
	check(writer.Write(imu, []byte{1, 2, 3}, 100, 80))
	check(writer.Close())

	reader, err := tape.Open(path, nil)
	check(err)
	defer reader.Close()
	for message, err := range reader.Read(tape.Query{Topics: []string{"/imu"}}) {
		check(err)
		fmt.Println(message.PublishTS, message.Payload)
	}
}
