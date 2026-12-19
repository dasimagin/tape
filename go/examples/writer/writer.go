package main

import (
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

	// Register the topic before writing its first message.
	imu, err := writer.AddTopic(tape.Topic{Name: "/imu", MessageType: "robot.Imu"})
	check(err)
	check(writer.Write(imu, []byte{1, 2, 3}, 100, 80))
	check(writer.Close())
}
