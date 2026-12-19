// Package tape reads and writes Tape recording directories.
package tape

/*
#include <stdlib.h>
#include <stdio.h>
#include <tape/tape.h>

static size_t sink_write(void *f, const uint8_t *data, size_t n) {
    return fwrite(data, 1, n, f);
}

static bool sink_flush(void *f) {
    return fflush(f) == 0;
}

static tape_sink file_sink(FILE *f) {
    return (tape_sink){f, sink_write, sink_flush};
}

static FILE *create_file(const char *path) {
    return fopen(path, "wbx");
}

static tape_status add_topic(tape_writer *w, tape_string_view name, tape_string_view type,
                             tape_string_view encoding, uint16_t compression, tape_bytes_view schema,
                             tape_topic_id *id) {
    tape_type_id type_id;
    tape_status status = tape_writer_add_type(w, type, encoding, schema, &type_id);
    if (status != TAPE_OK && status != TAPE_ALREADY_EXISTS) {
        return status;
    }
    return tape_writer_add_topic(w, name, type_id, compression, id);
}
*/
import "C"

import (
	"context"
	"errors"
	"fmt"
	"iter"
	"math"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"syscall"
	"time"
	"unicode/utf8"
	"unsafe"
)

type Compression uint16

const (
	None Compression = C.TAPE_COMPRESSION_NONE
	LZ4  Compression = C.TAPE_COMPRESSION_LZ4
	ZSTD Compression = C.TAPE_COMPRESSION_ZSTD
)

type Timeline uint32

const (
	Publish Timeline = C.TAPE_PUBLISH_TIME
	Source  Timeline = C.TAPE_SOURCE_TIME
)

type Topic struct {
	Name, MessageType string
	Encoding          string
	Compression       Compression
	Schema            []byte
}

type Message struct {
	Topic               *Topic
	PublishTS, SourceTS uint64
	Payload             []byte
}

type WriterOptions struct {
	ChunkBytes, ChunkMessages, SegmentEntries int
}

type Writer struct {
	ptr   *C.tape_writer
	files [3]*C.FILE
	ids   map[*Topic]C.tape_topic_id
}

func check(status C.tape_status) error {
	switch status {
	case C.TAPE_OK:
		return nil
	case C.TAPE_INVALID:
		return errors.New("tape: invalid recording or argument")
	case C.TAPE_TRUNCATED:
		return errors.New("tape: truncated recording")
	case C.TAPE_NO_SPACE:
		return errors.New("tape: chunk exceeds body limit")
	case C.TAPE_OVERFLOW:
		return errors.New("tape: size overflow")
	case C.TAPE_IO_ERROR:
		return errors.New("tape: I/O failure")
	case C.TAPE_NO_MEMORY:
		return errors.New("tape: out of memory")
	}
	return fmt.Errorf("tape: unexpected status %d", status)
}

func view(data []byte) C.tape_bytes_view {
	return C.tape_bytes_view{data: (*C.uint8_t)(unsafe.Pointer(unsafe.SliceData(data))), size: C.size_t(len(data))}
}

func copyBytes(b C.tape_bytes_view) []byte {
	return slices.Clone(unsafe.Slice((*byte)(unsafe.Pointer(b.data)), int(b.size)))
}

func nameView(name string) C.tape_string_view {
	return C.tape_string_view{data: (*C.char)(unsafe.Pointer(unsafe.StringData(name))), size: C.size_t(len(name))}
}

func nameString(s C.tape_string_view) string {
	return string(unsafe.Slice((*byte)(unsafe.Pointer(s.data)), int(s.size)))
}

var names = [...]string{"meta", "index", "data"}

func Create(path string, options *WriterOptions) (*Writer, error) {
	opts := WriterOptions{SegmentEntries: 256}
	if options != nil {
		opts = *options
	}
	if opts.ChunkBytes == 0 {
		opts.ChunkBytes = 1 << 20
	}
	if opts.ChunkBytes < 0 || opts.ChunkMessages < 0 || opts.SegmentEntries < 0 {
		return nil, os.ErrInvalid
	}
	var id C.tape_uuid
	if err := check(C.tape_uuid_generate(&id)); err != nil {
		return nil, err
	}
	if err := os.Mkdir(path, 0755); err != nil {
		return nil, err
	}
	w := &Writer{ids: make(map[*Topic]C.tape_topic_id)}
	for i, name := range names {
		file := filepath.Join(path, name)
		p := C.CString(file)
		f, err := C.create_file(p)
		C.free(unsafe.Pointer(p))
		if f == nil {
			w.closeFiles()
			return nil, &os.PathError{Op: "create", Path: file, Err: err}
		}
		w.files[i] = f
	}
	limits := C.tape_writer_options{
		chunk:   C.tape_block_limits{bytes: C.size_t(opts.ChunkBytes), count: C.size_t(opts.ChunkMessages)},
		segment: C.tape_block_limits{count: C.size_t(opts.SegmentEntries)},
	}
	err := check(C.tape_writer_open(id, C.file_sink(w.files[0]), C.file_sink(w.files[1]), C.file_sink(w.files[2]), limits, &w.ptr))
	if err != nil {
		w.closeFiles()
		return nil, err
	}
	return w, nil
}

func (w *Writer) closeFiles() error {
	var err error
	for i, f := range w.files {
		if f != nil {
			if rc, e := C.fclose(f); rc != 0 {
				err = errors.Join(err, e)
			}
			w.files[i] = nil
		}
	}
	return err
}

func (w *Writer) Close() error {
	if w.ptr == nil {
		return nil
	}
	err := check(C.tape_writer_close(w.ptr))
	w.ptr = nil
	return errors.Join(err, w.closeFiles())
}

func (w *Writer) Flush() error {
	if w.ptr == nil {
		return os.ErrClosed
	}
	return check(C.tape_writer_flush(w.ptr))
}

func (w *Writer) AddTopic(t Topic) (*Topic, error) {
	if w.ptr == nil {
		return nil, os.ErrClosed
	}
	if t.Encoding == "" {
		t.Encoding = "raw"
	}
	for _, s := range []string{t.Name, t.MessageType, t.Encoding} {
		if s == "" || strings.IndexByte(s, 0) >= 0 || !utf8.ValidString(s) {
			return nil, os.ErrInvalid
		}
	}
	var id C.tape_topic_id
	err := check(C.add_topic(w.ptr, nameView(t.Name), nameView(t.MessageType), nameView(t.Encoding), C.uint16_t(t.Compression), view(t.Schema), &id))
	if err != nil {
		return nil, err
	}
	t.Schema = slices.Clone(t.Schema)
	w.ids[&t] = id
	return &t, nil
}

// Write copies the payload before returning. Source time defaults to publish time.
func (w *Writer) Write(topic *Topic, payload []byte, publish uint64, source ...uint64) error {
	if w.ptr == nil {
		return os.ErrClosed
	}
	id, ok := w.ids[topic]
	if !ok || len(source) > 1 {
		return os.ErrInvalid
	}
	ts := publish
	if len(source) == 1 {
		ts = source[0]
	}
	return check(C.tape_writer_write(w.ptr, id, C.tape_message{publish_ts: C.uint64_t(publish), source_ts: C.uint64_t(ts), payload: view(payload)}))
}

type ReaderOptions struct {
	MaxBodySize  int
	PollInterval time.Duration
}

type Query struct {
	Topics   []string
	Timeline Timeline
	Start    uint64
	End      *uint64
}

type snapshot struct {
	ptr    *C.tape_reader
	files  [3][]byte
	topics map[C.tape_topic_id]*Topic
	ids    map[string]C.tape_topic_id
	refs   int
}

type Reader struct {
	path string
	opts ReaderOptions
	snap *snapshot
}

func mapFile(path string) ([]byte, error) {
	f, err := os.Open(path)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	info, err := f.Stat()
	if err != nil {
		return nil, err
	}
	if info.Size() < 16 || info.Size() > math.MaxInt {
		return nil, fmt.Errorf("tape: invalid file size for %s", path)
	}
	return syscall.Mmap(int(f.Fd()), 0, int(info.Size()), syscall.PROT_READ, syscall.MAP_SHARED)
}

func (s *snapshot) release() error {
	s.refs--
	if s.refs > 0 {
		return nil
	}
	C.tape_reader_close(s.ptr)
	var err error
	for _, b := range s.files {
		if b != nil {
			err = errors.Join(err, syscall.Munmap(b))
		}
	}
	return err
}

func (r *Reader) snapshot() (*snapshot, error) {
	s := &snapshot{refs: 1, topics: make(map[C.tape_topic_id]*Topic), ids: make(map[string]C.tape_topic_id)}
	// Capture index first so every committed chunk is visible in data.
	for _, i := range []int{1, 0, 2} {
		data, err := mapFile(filepath.Join(r.path, names[i]))
		if err != nil {
			s.release()
			return nil, err
		}
		s.files[i] = data
	}
	err := check(C.tape_reader_open(view(s.files[0]), view(s.files[1]), view(s.files[2]), C.size_t(r.opts.MaxBodySize), &s.ptr))
	if err != nil {
		s.release()
		return nil, err
	}
	topicView := C.tape_reader_topics(s.ptr)
	typeView := C.tape_reader_types(s.ptr)
	types := make(map[C.tape_type_id]C.tape_type_descriptor)
	for _, d := range unsafe.Slice(typeView.data, int(typeView.size)) {
		types[d.id] = d
	}
	for _, t := range unsafe.Slice(topicView.data, int(topicView.size)) {
		d, ok := types[t.type_id]
		if !ok {
			s.release()
			return nil, os.ErrInvalid
		}
		topic := &Topic{Name: nameString(t.name), MessageType: nameString(d.name), Encoding: nameString(d.encoding), Compression: Compression(t.compression), Schema: copyBytes(d.schema)}
		s.topics[t.id] = topic
		s.ids[topic.Name] = t.id
	}
	return s, nil
}

func Open(path string, options *ReaderOptions) (*Reader, error) {
	root, err := filepath.Abs(path)
	if err != nil {
		return nil, err
	}
	r := &Reader{path: root}
	if options != nil {
		r.opts = *options
	}
	if r.opts.MaxBodySize == 0 {
		r.opts.MaxBodySize = 256 << 20
	}
	if r.opts.PollInterval == 0 {
		r.opts.PollInterval = 50 * time.Millisecond
	}
	if r.opts.MaxBodySize < 0 || r.opts.PollInterval < 0 {
		return nil, os.ErrInvalid
	}
	r.snap, err = r.snapshot()
	if err != nil {
		return nil, err
	}
	return r, nil
}

func (r *Reader) Close() error {
	if r.snap == nil {
		return nil
	}
	s := r.snap
	r.snap = nil
	return s.release()
}

func (r *Reader) Finished() bool {
	return r.snap != nil && bool(C.tape_reader_finished(r.snap.ptr))
}

func (r *Reader) Topics() map[string]*Topic {
	result := make(map[string]*Topic)
	if r.snap != nil {
		for name, id := range r.snap.ids {
			result[name] = r.snap.topics[id]
		}
	}
	return result
}

func (s *snapshot) query(q Query) (*C.tape_query, error) {
	var ids []C.tape_topic_id
	if q.Topics != nil {
		ids = make([]C.tape_topic_id, 0, len(q.Topics)+1)
		for _, name := range q.Topics {
			id, ok := s.ids[name]
			if !ok {
				return nil, fmt.Errorf("tape: unknown topic %q", name)
			}
			ids = append(ids, id)
		}
	}
	bounds := C.tape_time_range{min: C.uint64_t(q.Start), max: math.MaxUint64}
	if q.End != nil {
		bounds.max = C.uint64_t(*q.End)
	}
	var cursor *C.tape_query
	err := check(C.tape_reader_query(s.ptr, unsafe.SliceData(ids), C.size_t(len(ids)), C.tape_timeline(q.Timeline), bounds, &cursor))
	return cursor, err
}

func (r *Reader) Read(q Query) iter.Seq2[Message, error] { return r.iterate(nil, q) }
func (r *Reader) Stream(ctx context.Context, q Query) iter.Seq2[Message, error] {
	return r.iterate(ctx, q)
}

func (r *Reader) wait(ctx context.Context, size int) error {
	for {
		info, err := os.Stat(filepath.Join(r.path, "index"))
		if err != nil {
			return err
		}
		if info.Size() != int64(size) {
			return nil
		}
		select {
		case <-ctx.Done():
			return ctx.Err()
		case <-time.After(r.opts.PollInterval):
		}
	}
}

func (r *Reader) iterate(ctx context.Context, q Query) iter.Seq2[Message, error] {
	return func(yield func(Message, error) bool) {
		s := r.snap
		if s == nil {
			yield(Message{}, os.ErrClosed)
			return
		}
		cursor, err := s.query(q)
		if err != nil {
			yield(Message{}, err)
			return
		}
		// A callback may close the reader while a cursor still borrows its maps.
		s.refs++
		defer func() { C.tape_query_close(cursor); s.release() }()
		var id C.tape_topic_id
		var msg C.tape_message
		for {
			if r.snap == nil {
				yield(Message{}, os.ErrClosed)
				return
			}
			if ctx != nil && ctx.Err() != nil {
				yield(Message{}, ctx.Err())
				return
			}
			status := C.tape_query_next(cursor, &id, &msg)
			if status == C.TAPE_EOF {
				if ctx == nil || bool(C.tape_reader_finished(s.ptr)) {
					return
				}
				if err := r.wait(ctx, len(s.files[1])); err != nil {
					yield(Message{}, err)
					return
				}
				next, err := r.snapshot()
				if err != nil {
					yield(Message{}, err)
					return
				}
				var resumed *C.tape_query
				if err := check(C.tape_reader_resume(next.ptr, cursor, &resumed)); err != nil {
					next.release()
					yield(Message{}, err)
					return
				}
				C.tape_query_close(cursor)
				s.release()
				s, cursor = next, resumed
				continue
			}
			if err := check(status); err != nil {
				yield(Message{}, err)
				return
			}
			if !yield(Message{s.topics[id], uint64(msg.publish_ts), uint64(msg.source_ts), copyBytes(msg.payload)}, nil) {
				return
			}
		}
	}
}
