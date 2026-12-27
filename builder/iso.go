package main

import (
	"bytes"
	"encoding/binary"
	"io"
	"time"
)

// isoFile is a file in the root directory of the disc. The name includes the version: "NAME.EXT;1"
type isoFile struct {
	name  string
	size  int64
	write func(w io.Writer) error
}

const (
	descriptorSector    = 16
	pathTableSector     = 18
	rootDirectorySector = 20
	firstFileSector     = 21
	paddingSectors      = 150 // some drives have trouble reading the very end of a disc
)

func bothEndian16(b []byte, value uint16) {
	binary.LittleEndian.PutUint16(b, value)
	binary.BigEndian.PutUint16(b[2:], value)
}

func bothEndian32(b []byte, value uint32) {
	binary.LittleEndian.PutUint32(b, value)
	binary.BigEndian.PutUint32(b[4:], value)
}

func directoryRecord(name string, sector, size int64, isDirectory bool, now time.Time) []byte {
	record := make([]byte, (33+len(name)+1)&^1)
	record[0] = byte(len(record))
	bothEndian32(record[2:], uint32(sector))
	bothEndian32(record[10:], uint32(size))
	copy(record[18:], []byte{byte(now.Year() - 1900), byte(now.Month()), byte(now.Day()),
		byte(now.Hour()), byte(now.Minute()), byte(now.Second()), 0})
	if isDirectory {
		record[25] = 2
	}
	bothEndian16(record[28:], 1)
	record[32] = byte(len(name))
	copy(record[33:], name)
	return record
}

func fill(b []byte, text string) {
	for i := range b {
		b[i] = ' '
	}
	copy(b, text)
}

// writeISO creates an ISO 9660 image. The files must be sorted by name in 'directory',
// they are stored on the disc in the order of 'files'
func writeISO(w io.Writer, files []isoFile, directory []string, now time.Time) error {
	now = now.UTC()
	start := map[string]int64{}
	size := map[string]int64{}
	next := int64(firstFileSector)
	for _, f := range files {
		start[f.name], size[f.name] = next, f.size
		next += sectors(f.size)
	}
	volumeSectors := next + paddingSectors

	system := make([]byte, firstFileSector*sectorSize)
	sector := func(n int) []byte { return system[n*sectorSize:][:sectorSize] }

	root := func(name string) []byte { return directoryRecord(name, rootDirectorySector, sectorSize, true, now) }
	pvd := sector(descriptorSector)
	pvd[0] = 1
	copy(pvd[1:], "CD001\x01")
	fill(pvd[8:40], "PLAYSTATION")
	fill(pvd[40:72], "CAESAR3")
	bothEndian32(pvd[80:], uint32(volumeSectors))
	bothEndian16(pvd[120:], 1)
	bothEndian16(pvd[124:], 1)
	bothEndian16(pvd[128:], sectorSize)
	bothEndian32(pvd[132:], 10) // size of the path table
	binary.LittleEndian.PutUint32(pvd[140:], pathTableSector)
	binary.BigEndian.PutUint32(pvd[148:], pathTableSector+1)
	copy(pvd[156:190], root("\x00"))
	fill(pvd[190:813], "")
	fill(pvd[574:702], "PLAYSTATION") // application
	date := now.Format("20060102150405") + "00\x00"
	noDate := "0000000000000000\x00"
	copy(pvd[813:], date+date+noDate+noDate)
	pvd[881] = 1

	terminator := sector(descriptorSector + 1)
	terminator[0] = 255
	copy(terminator[1:], "CD001\x01")

	// Path tables with only the root directory
	copy(sector(pathTableSector), []byte{1, 0, rootDirectorySector, 0, 0, 0, 1, 0, 0, 0})
	copy(sector(pathTableSector+1), []byte{1, 0, 0, 0, 0, rootDirectorySector, 0, 1, 0, 0})

	records := append(root("\x00"), root("\x01")...)
	for _, name := range directory {
		records = append(records, directoryRecord(name, start[name], size[name], false, now)...)
	}
	copy(sector(rootDirectorySector), records)

	if _, err := w.Write(system); err != nil {
		return err
	}
	for _, f := range files {
		if err := f.write(w); err != nil {
			return err
		}
		if _, err := w.Write(make([]byte, sectors(f.size)*sectorSize-f.size)); err != nil {
			return err
		}
	}
	_, err := w.Write(make([]byte, paddingSectors*sectorSize))
	return err
}

func dataFile(name string, data []byte) isoFile {
	return isoFile{name, int64(len(data)), func(w io.Writer) error {
		_, err := io.Copy(w, bytes.NewReader(data))
		return err
	}}
}
