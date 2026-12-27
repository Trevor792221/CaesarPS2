package main

import (
	"bytes"
	"encoding/binary"
	"io"
	"reflect"
	"testing"
	"time"
)

func TestAppendCompressed(t *testing.T) {
	// 2 pixels, skip 2 (end of row of 4), skip 1, 1 pixel
	data := []byte{2, 0x1f, 0, 0, 0x7c, 255, 2, 255, 1, 1, 0xe0, 0x83}
	expected := []uint16{2, 0x7c00, 0x001f, 2 << 8, 1<<8 | 1, 0x03e0}
	if result := appendCompressed(nil, data, 4); !reflect.DeepEqual(result, expected) {
		t.Errorf("got %x, expected %x", result, expected)
	}
	// Damaged data must not crash
	for i := range data {
		appendCompressed(nil, data[:i], 4)
	}
}

func TestISO(t *testing.T) {
	contents := map[string][]byte{"B;1": []byte("first"), "A.X;1": bytes.Repeat([]byte{7}, 5000)}
	var out bytes.Buffer
	files := []isoFile{dataFile("B;1", contents["B;1"]), dataFile("A.X;1", contents["A.X;1"])}
	if err := writeISO(&out, files, []string{"A.X;1", "B;1"}, time.Now()); err != nil {
		t.Fatal(err)
	}
	image := out.Bytes()
	pvd := image[16*sectorSize:]
	if size := int(binary.LittleEndian.Uint32(pvd[80:])) * sectorSize; size != len(image) {
		t.Errorf("volume size %d, image size %d", size, len(image))
	}
	directory := image[int(binary.LittleEndian.Uint32(pvd[158:]))*sectorSize:]
	found := 0
	for directory[0] != 0 {
		name := string(directory[33:][:directory[32]])
		start := int(binary.LittleEndian.Uint32(directory[2:])) * sectorSize
		size := int(binary.LittleEndian.Uint32(directory[10:]))
		if data, ok := contents[name]; ok {
			found++
			if !bytes.Equal(image[start:start+size], data) {
				t.Errorf("wrong contents of %s", name)
			}
		}
		directory = directory[directory[0]:]
	}
	if found != 2 {
		t.Errorf("%d files found", found)
	}
}

func TestArchiveDetectsChangedFile(t *testing.T) {
	a := &archive{map[string]*archiveFile{}}
	a.add(&archiveFile{name: "x", size: 3, load: func() ([]byte, error) { return []byte("four"), nil }})
	if err := a.write(io.Discard, func(done, total int64) {}); err == nil {
		t.Error("expected an error")
	}
}
