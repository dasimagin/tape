package tape

import (
	"errors"
	"os"
	"path/filepath"
	"testing"
)

func must(t *testing.T, err error) {
	t.Helper()
	if err != nil {
		t.Fatal(err)
	}
}

func TestRoundTrip(t *testing.T) {
	for _, codec := range []Compression{None, LZ4, ZSTD} {
		path := filepath.Join(t.TempDir(), "recording")
		w, err := Create(path, &WriterOptions{ChunkMessages: 2, SegmentEntries: 1})
		must(t, err)
		defer w.Close()
		a, err := w.AddTopic(Topic{Name: "a", MessageType: "robot.Imu", Encoding: "fbs", Compression: codec, Schema: []byte{1, 0, 2}})
		must(t, err)
		if _, err := w.AddTopic(*a); !errors.Is(err, os.ErrExist) {
			t.Fatalf("duplicate topic: got %v, want os.ErrExist", err)
		}
		b, err := w.AddTopic(Topic{Name: "b", MessageType: "bytes"})
		must(t, err)
		if err := w.Write(&Topic{}, nil, 0); err == nil {
			t.Fatal("foreign topic")
		}
		payload := []byte("abc")
		must(t, w.Write(a, payload, 10, 0))
		payload[0] = 'z'
		must(t, w.Write(a, payload, 9, 1))
		must(t, w.Write(b, nil, 0))
		must(t, w.Write(a, nil, 10, 2))
		must(t, w.Close())
		must(t, w.Close())
		if !errors.Is(w.Flush(), os.ErrClosed) {
			t.Fatal("flush after close")
		}
		r, err := Open(path, nil)
		must(t, err)
		if !r.Finished() || len(r.Topics()) != 2 {
			t.Fatal("bad snapshot")
		}
		end := uint64(1)
		var got []Message
		for m, err := range r.Read(Query{Topics: []string{"a"}, Timeline: Source, End: &end}) {
			must(t, err)
			got = append(got, m)
		}
		for _, err := range r.Read(Query{Topics: []string{}}) {
			t.Fatalf("empty filter: %v", err)
		}
		n := 0
		for m, err := range r.Read(Query{}) {
			must(t, err)
			if m.Topic.Name == "b" && m.SourceTS != m.PublishTS {
				t.Fatal("default source")
			}
			n++
		}
		must(t, r.Close())
		if n != 4 || len(got) != 2 || string(got[0].Payload) != "abc" || string(got[1].Payload) != "zbc" || got[0].Topic.Compression != codec || string(got[0].Topic.Schema) != "\x01\x00\x02" {
			t.Fatalf("bad round trip: %v", got)
		}
	}
}

func TestSnapshot(t *testing.T) {
	path := filepath.Join(t.TempDir(), "recording")
	w, err := Create(path, nil)
	must(t, err)
	defer w.Close()
	a, err := w.AddTopic(Topic{Name: "a", MessageType: "bytes"})
	must(t, err)
	must(t, w.Write(a, nil, 7))
	must(t, w.Flush())
	r, err := Open(path, nil)
	must(t, err)
	defer r.Close()
	if r.Finished() {
		t.Fatal("flush wrote stop")
	}
	must(t, w.Write(a, nil, 7))
	must(t, w.Close())
	n := 0
	for _, err := range r.Read(Query{}) {
		must(t, err)
		n++
	}
	if n != 1 || r.Finished() {
		t.Fatal("snapshot changed")
	}
}

func TestInterrupted(t *testing.T) {
	path := filepath.Join(t.TempDir(), "recording")
	w, err := Create(path, nil)
	must(t, err)
	must(t, w.Close())
	must(t, os.Truncate(filepath.Join(path, "index"), 75))
	r, err := Open(path, nil)
	must(t, err)
	defer r.Close()
	if r.Finished() {
		t.Fatal("partial stop")
	}
	for _, err := range r.Read(Query{}) {
		must(t, err)
		t.Fatal("unexpected message")
	}
}
