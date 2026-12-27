package main

import (
	"bytes"
	"encoding/binary"
	"fmt"
	"path"
	"sort"
	"strings"
)

const (
	mainEntries    = 10000
	enemyEntries   = 801
	groupEmpireMap = 47
	empireWidth    = 2000
	empireHeight   = 1000

	numGroups       = 300
	numBitmaps      = 100
	sg2EntriesStart = 20680
	sg2EntrySize    = 64
)

var (
	mainFiles  = []string{"c3", "c3_north", "c3_south"}
	enemyFiles = []string{"goths", "etruscan", "carthage", "greek", "egyptians", "persians",
		"phoenician", "celts", "gaul", "north african"}
	requiredFiles  = []string{"c3.eng", "c3_mm.eng", "c3_model.txt", "mission1.pak"}
	copyExtensions = map[string]bool{
		".eng": true, ".emp": true, ".map": true, ".sav": true, ".pak": true, ".inf": true, ".smk": true}
	le = binary.LittleEndian
)

// part returns data[from:to], limited to the available data
func part(data []byte, from, to int) []byte {
	from = max(0, min(from, len(data)))
	to = max(from, min(to, len(data)))
	return data[from:to]
}

// appendPixels converts RGB555 to the BGR555 of the PS2, clearing the unused bit 15
func appendPixels(out []uint16, data []byte) []uint16 {
	for i := 0; i+1 < len(data); i += 2 {
		c := le.Uint16(data[i:])
		out = append(out, c>>10&0x1f|c&0x3e0|c&0x1f<<10)
	}
	return out
}

// appendCompressed converts the run-length encoding to 16-bit tokens, see DRAW_SPANS in graphics/image.c
func appendCompressed(out []uint16, data []byte, width int) []uint16 {
	x, skip := 0, 0
	for pos := 0; pos < len(data); {
		control := int(data[pos])
		pos++
		if control == 255 {
			if pos >= len(data) {
				break
			}
			amount := int(data[pos])
			pos++
			if skip+amount > 255 {
				out = append(out, uint16(skip<<8))
				skip = 0
			}
			skip += amount
			x += amount
			if x >= width {
				out = append(out, uint16(skip<<8))
				skip, x = 0, 0
			}
		} else if control > 0 {
			out = append(out, uint16(skip<<8|control))
			skip = 0
			out = appendPixels(out, part(data, pos, pos+2*control))
			pos += 2 * control
			x += control
			if x >= width {
				x = 0
			}
		}
	}
	if skip > 0 {
		out = append(out, uint16(skip<<8))
	}
	return out
}

func pixelBytes(pixels []uint16) []byte {
	out := make([]byte, 0, 2*len(pixels))
	for _, p := range pixels {
		out = le.AppendUint16(out, p)
	}
	return out
}

type externalKey struct {
	bitmap         string
	offset, length int
	compressed     bool
}

type externalImage struct {
	number, size int
}

type convertedImages struct {
	name   string
	groups []byte
	index  []byte
	pixels []uint16
}

type converter struct {
	game      *gameFiles
	archive   *archive
	externals map[externalKey]externalImage
	log       func(format string, args ...any)
}

// external adds an image from a separate file
func (c *converter) external(bitmap string, offset, length, width int, compressed bool) (externalImage, error) {
	key := externalKey{bitmap, offset, length, compressed}
	if ext, ok := c.externals[key]; ok {
		return ext, nil
	}
	data, err := c.game.read(bitmap)
	if err != nil || len(data) == 0 {
		data, _ = c.game.read("555/" + bitmap)
	}
	data = part(data, offset, offset+length)
	if len(data) != length || length == 0 {
		c.log("  Warning: missing image in %s", bitmap)
		c.externals[key] = externalImage{}
		return externalImage{}, nil
	}
	var pixels []uint16
	if compressed {
		pixels = appendCompressed(nil, data, width)
	} else {
		pixels = appendPixels(nil, data)
	}
	ext := externalImage{len(c.externals) + 1, len(pixels)}
	c.externals[key] = ext
	return ext, c.archive.addData(fmt.Sprintf("ext/%d", ext.number), pixelBytes(pixels))
}

func (c *converter) convertImages(name string, numImages int) (*convertedImages, error) {
	sg2, err := c.game.read(name + ".sg2")
	if err != nil {
		return nil, fmt.Errorf("missing graphics: %w", err)
	}
	bmp, err := c.game.read(name + ".555")
	if err != nil {
		return nil, fmt.Errorf("missing graphics: %w", err)
	}
	if len(sg2) < sg2EntriesStart+numImages*sg2EntrySize {
		return nil, fmt.Errorf("%s.sg2 is damaged: it is too small", name)
	}
	c.log("Converting %s", name)
	result := &convertedImages{name: name, groups: sg2[80 : 80+2*numGroups]}
	pixels := make([]uint16, 2, len(bmp)/2+len(bmp)/8) // starts with 2 pixels: offsets must be above 0
	sourceOffset := 4
	for i := 0; i < numImages; i++ {
		entry := sg2[sg2EntriesStart+sg2EntrySize*i:][:sg2EntrySize]
		offset := int(int32(le.Uint32(entry)))
		length := int(int32(le.Uint32(entry[4:])))
		uncompressedLength := int(int32(le.Uint32(entry[8:])))
		width, height := int(le.Uint16(entry[20:])), int(le.Uint16(entry[22:]))
		imageType, fullyCompressed, isExternal, compressedPart := entry[50], entry[51], entry[52], entry[53]
		if length < 0 || uncompressedLength < 0 {
			return nil, fmt.Errorf("%s.sg2 is damaged: image %d", name, i)
		}

		if isExternal != 0 {
			var ext externalImage
			if numImages == mainEntries && i == int(le.Uint16(result.groups[2*groupEmpireMap:])) {
				ext, err = c.external("the_empire.555", 0, 2*empireWidth*empireHeight, empireWidth, false)
				width, height, fullyCompressed = empireWidth, empireHeight, 0
			} else {
				bitmapID := int(entry[56])
				if bitmapID >= numBitmaps {
					return nil, fmt.Errorf("%s.sg2 is damaged: image %d", name, i)
				}
				bitmap, _, _ := bytes.Cut(sg2[680+200*bitmapID:][:65], []byte{0})
				file := strings.ToLower(string(bitmap))
				file = strings.TrimSuffix(file, path.Ext(file)) + ".555"
				ext, err = c.external(file, max(offset, 1)-1, length, width, fullyCompressed != 0)
			}
			if err != nil {
				return nil, err
			}
			offset, length, uncompressedLength = ext.number, ext.size, 0
		} else {
			var data []byte
			if i > 0 {
				data = part(bmp, sourceOffset, sourceOffset+length)
				sourceOffset += length
			}
			offset = len(pixels)
			if fullyCompressed != 0 {
				pixels = appendCompressed(pixels, data, width)
			} else if compressedPart != 0 { // isometric tile: uncompressed footprint, compressed top
				pixels = appendPixels(pixels, part(data, 0, uncompressedLength))
				pixels = appendCompressed(pixels, part(data, uncompressedLength, len(data)), width)
			} else {
				pixels = appendPixels(pixels, data)
			}
			length = len(pixels) - offset
			uncompressedLength /= 2
		}

		// The memory layout of 'image' in core/image.h
		out := result.index
		out = le.AppendUint16(out, uint16(width))
		out = le.AppendUint16(out, uint16(height))
		out = append(out, entry[34:38]...) // sprite offset x, y
		out = append(out, entry[30:32]...) // number of sprites
		out = append(out, entry[48], entry[58], imageType, fullyCompressed, isExternal, compressedPart)
		out = le.AppendUint32(out, uint32(offset))
		out = le.AppendUint32(out, uint32(length))
		result.index = le.AppendUint32(out, uint32(uncompressedLength))
	}
	result.pixels = pixels
	return result, nil
}

func (c *converter) addImages(names []string, numImages int) error {
	var all []*convertedImages
	maxSize := 0
	for _, name := range names {
		images, err := c.convertImages(name, numImages)
		if err != nil {
			return err
		}
		all = append(all, images)
		maxSize = max(maxSize, 2*len(images.pixels))
	}
	for _, images := range all {
		header := []byte("IMG1")
		header = le.AppendUint32(header, uint32(numImages))
		header = le.AppendUint32(header, uint32(2*len(images.pixels)))
		header = le.AppendUint32(header, uint32(maxSize))
		header = append(header, images.groups...)
		header = append(header, images.index...)
		header = append(header, make([]byte, sectors(int64(len(header)))*sectorSize-int64(len(header)))...)
		if err := c.archive.addData(images.name+".img", append(header, pixelBytes(images.pixels)...)); err != nil {
			return err
		}
	}
	return nil
}

// findWavData returns the samples in a WAV file. The game supports uncompressed files only
func findWavData(data []byte) (f archiveFile, samples []byte, ok bool) {
	if len(data) < 12 || string(data[:4]) != "RIFF" || string(data[8:12]) != "WAVE" {
		return f, nil, false
	}
	for pos := 12; pos+8 <= len(data); {
		size := int(le.Uint32(data[pos+4:]))
		content := part(data, pos+8, pos+8+size)
		switch string(data[pos : pos+4]) {
		case "fmt ":
			if len(content) < 16 || le.Uint16(content) != 1 {
				return f, nil, false
			}
			f.channels = uint8(le.Uint16(content[2:]))
			f.rate = le.Uint32(content[4:])
			f.bits = uint8(le.Uint16(content[14:]))
		case "data":
			ok = (f.bits == 8 || f.bits == 16) && (f.channels == 1 || f.channels == 2) &&
				f.rate > 0 && f.rate <= 0xffff
			return f, content, ok
		}
		pos += 8 + size + size&1
	}
	return f, nil, false
}

func (c *converter) addWav(name string) error {
	data, err := c.game.read(name)
	if err != nil {
		return err
	}
	f, samples, ok := findWavData(data)
	if !ok {
		c.log("  Warning: skipping sound in unknown format: %s", name)
		return nil
	}
	f.name = name
	f.size = int64(len(samples))
	f.load = func() ([]byte, error) {
		data, err := c.game.read(name)
		if err != nil {
			return nil, err
		}
		_, samples, _ := findWavData(data)
		return samples, nil
	}
	return c.archive.add(&f)
}

func (c *converter) addFiles() error {
	var names []string
	for name := range c.game.paths {
		names = append(names, name)
	}
	sort.Strings(names)
	for _, name := range names {
		isWav := path.Ext(name) == ".wav"
		if !isWav && !copyExtensions[path.Ext(name)] && name != "c3_model.txt" {
			continue
		}
		if len(name) > maxNameLength {
			c.log("  Warning: skipping file with a long name: %s", name)
			continue
		}
		var err error
		if isWav {
			err = c.addWav(name)
		} else {
			f := &archiveFile{name: name, load: func() ([]byte, error) { return c.game.read(name) }}
			if f.size, err = c.game.size(name); err == nil {
				err = c.archive.add(f)
			}
		}
		if err != nil {
			return err
		}
	}
	return nil
}

// convert creates the archive with everything the PS2 version needs
func convert(game *gameFiles, log func(format string, args ...any)) (*archive, error) {
	var missing []string
	for _, name := range requiredFiles {
		if !game.has(name) {
			missing = append(missing, name)
		}
	}
	if len(missing) > 0 {
		return nil, fmt.Errorf("this copy of Caesar 3 is not complete, missing: %s", strings.Join(missing, ", "))
	}
	c := &converter{game, &archive{map[string]*archiveFile{}}, map[externalKey]externalImage{}, log}
	if err := c.addImages(mainFiles, mainEntries); err != nil {
		return nil, err
	}
	if err := c.addImages(enemyFiles, enemyEntries); err != nil {
		return nil, err
	}
	log("Reading sounds and videos")
	if err := c.addFiles(); err != nil {
		return nil, err
	}
	if err := c.archive.addData("ps2/icon.sys", createIconSys()); err != nil {
		return nil, err
	}
	return c.archive, c.archive.addData("ps2/icon.icn", createIcon(game.readGameArt()))
}
