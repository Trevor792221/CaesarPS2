package main

import (
	"bytes"
	"encoding/binary"
	"fmt"
	"io"
	"sort"
	"strings"
)

const (
	sectorSize    = 2048
	maxNameLength = 43
)

// archiveFile is one file in C3DATA.PAK. The data is only loaded when it is written
type archiveFile struct {
	name     string
	size     int64
	load     func() ([]byte, error)
	rate     uint32
	channels uint8
	bits     uint8
}

type archive struct {
	files map[string]*archiveFile
}

func (a *archive) add(f *archiveFile) error {
	f.name = strings.ToLower(f.name)
	if len(f.name) > maxNameLength {
		return fmt.Errorf("file name is too long: %s", f.name)
	}
	a.files[f.name] = f
	return nil
}

func (a *archive) addData(name string, data []byte) error {
	return a.add(&archiveFile{name: name, size: int64(len(data)), load: func() ([]byte, error) { return data, nil }})
}

func sectors(size int64) int64 {
	return (size + sectorSize - 1) / sectorSize
}

func (a *archive) directorySectors() int64 {
	return sectors(16 + 64*int64(len(a.files)))
}

func (a *archive) size() int64 {
	total := a.directorySectors()
	for _, f := range a.files {
		total += sectors(f.size)
	}
	return total * sectorSize
}

// write stores the archive. The format is read by ps2/src/pack.c
func (a *archive) write(w io.Writer, progress func(done, total int64)) error {
	var sorted []*archiveFile
	for _, f := range a.files {
		sorted = append(sorted, f)
	}
	// The game uses a binary search
	sort.Slice(sorted, func(i, j int) bool { return sorted[i].name < sorted[j].name })

	le := binary.LittleEndian
	header := make([]byte, a.directorySectors()*sectorSize)
	copy(header, "C3PK")
	le.PutUint32(header[4:], uint32(len(sorted)))
	sector := a.directorySectors()
	for i, f := range sorted {
		entry := header[16+64*i:]
		copy(entry[:maxNameLength], f.name)
		le.PutUint32(entry[44:], uint32(sector))
		le.PutUint32(entry[48:], uint32(f.size))
		le.PutUint16(entry[52:], uint16(f.rate))
		entry[54] = f.channels
		entry[55] = f.bits
		sector += sectors(f.size)
	}
	if _, err := w.Write(header); err != nil {
		return err
	}
	done, total := int64(len(header)), a.size()
	for _, f := range sorted {
		data, err := f.load()
		if err != nil {
			return fmt.Errorf("cannot read %s: %w", f.name, err)
		}
		if int64(len(data)) != f.size {
			return fmt.Errorf("%s changed while building", f.name)
		}
		if _, err := w.Write(data); err != nil {
			return err
		}
		padding := sectors(f.size)*sectorSize - f.size
		if _, err := w.Write(bytes.Repeat([]byte{0}, int(padding))); err != nil {
			return err
		}
		done += f.size + padding
		progress(done, total)
	}
	return nil
}
