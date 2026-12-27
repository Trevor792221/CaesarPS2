package main

import "math"

// The files the PS2 browser needs to show the saved games on the memory card

const iconSize = 128

type rgb [3]uint8

// loadBMP reads a 24-bit BMP file scaled to 128x128
func loadBMP(data []byte) ([]rgb, bool) {
	if len(data) < 54 || string(data[:2]) != "BM" {
		return nil, false
	}
	offset := int(le.Uint32(data[10:]))
	width, height := int(int32(le.Uint32(data[18:]))), int(int32(le.Uint32(data[22:])))
	if le.Uint16(data[28:]) != 24 || le.Uint32(data[30:]) != 0 || width <= 0 || height == 0 {
		return nil, false
	}
	bottomUp := height > 0
	if !bottomUp {
		height = -height
	}
	pitch := (width*3 + 3) &^ 3
	if width > 1<<15 || height > 1<<15 || offset+pitch*height > len(data) {
		return nil, false
	}
	var pixels []rgb
	for y := 0; y < iconSize; y++ {
		sourceY := y * height / iconSize
		if bottomUp {
			sourceY = height - 1 - sourceY
		}
		for x := 0; x < iconSize; x++ {
			p := data[offset+sourceY*pitch+x*width/iconSize*3:]
			pixels = append(pixels, rgb{p[2], p[1], p[0]})
		}
	}
	return pixels, true
}

func appendFloats(out []byte, values ...float32) []byte {
	for _, v := range values {
		out = le.AppendUint32(out, math.Float32bits(v))
	}
	return out
}

func appendInts(out []byte, values ...uint32) []byte {
	for _, v := range values {
		out = le.AppendUint32(out, v)
	}
	return out
}

func createIcon(bmp []byte) []byte {
	pixels, ok := loadBMP(bmp)
	if !ok {
		pixels = make([]rgb, iconSize*iconSize)
		for i := range pixels {
			pixels[i] = rgb{150, 20, 20}
		}
	}

	// A thin box: front and back show the picture
	type vec3 [3]float64
	type vec2 [2]float64
	const s, t, top, bottom = 2.2, 0.15, -4.6, -0.2
	full := [4]vec2{{0, 0}, {1, 0}, {1, 1}, {0, 1}}
	edge := [4]vec2{{0, 0}, {0.02, 0}, {0.02, 0.02}, {0, 0.02}}
	quads := []struct {
		corners [4]vec3
		normal  vec3
		coords  [4]vec2
	}{
		{[4]vec3{{-s, top, -t}, {s, top, -t}, {s, bottom, -t}, {-s, bottom, -t}}, vec3{0, 0, -1}, full},
		{[4]vec3{{s, top, t}, {-s, top, t}, {-s, bottom, t}, {s, bottom, t}}, vec3{0, 0, 1}, full},
		{[4]vec3{{-s, top, t}, {-s, top, -t}, {-s, bottom, -t}, {-s, bottom, t}}, vec3{-1, 0, 0}, edge},
		{[4]vec3{{s, top, -t}, {s, top, t}, {s, bottom, t}, {s, bottom, -t}}, vec3{1, 0, 0}, edge},
		{[4]vec3{{-s, top, t}, {s, top, t}, {s, top, -t}, {-s, top, -t}}, vec3{0, -1, 0}, edge},
		{[4]vec3{{-s, bottom, -t}, {s, bottom, -t}, {s, bottom, t}, {-s, bottom, t}}, vec3{0, 1, 0}, edge},
	}

	fixed := func(out []byte, v vec3, scale float64, last uint16) []byte {
		for _, c := range v {
			out = le.AppendUint16(out, uint16(int16(c*scale)))
		}
		return le.AppendUint16(out, last)
	}
	out := appendFloats(appendInts(nil, 0x010000, 1, 7), 1)
	out = appendInts(out, uint32(6*len(quads)))
	for _, q := range quads {
		for _, i := range []int{0, 1, 2, 0, 2, 3} {
			out = fixed(out, q.corners[i], 1024, 1024)
			out = fixed(out, q.normal, 4096, 0)
			out = le.AppendUint16(out, uint16(q.coords[i][0]*4095))
			out = le.AppendUint16(out, uint16(q.coords[i][1]*4095))
			out = append(out, 128, 128, 128, 128)
		}
	}
	out = appendFloats(appendInts(out, 1, 1), 1)
	out = appendInts(out, 0, 1, 0, 1)
	out = appendFloats(out, 1, 1)
	for _, p := range pixels {
		out = le.AppendUint16(out, 0x8000|uint16(p[0]>>3)|uint16(p[1]>>3)<<5|uint16(p[2]>>3)<<10)
	}
	return out
}

func createIconSys() []byte {
	// "Caesar 3" in full-width Shift-JIS characters
	title := []byte("\x82\x62\x82\x81\x82\x85\x82\x93\x82\x81\x82\x92\x81\x40\x82\x52")
	out := append([]byte("PS2D"), 0, 0)
	out = le.AppendUint16(out, uint16(len(title)))
	out = appendInts(out, 0, 0x40)
	out = appendInts(out, 90, 20, 20, 0, 90, 20, 20, 0, 20, 5, 5, 0, 20, 5, 5, 0)   // background
	out = appendFloats(out, 0.5, 0.5, 0.5, 0, 0, -0.4, -0.1, 0, -0.5, -0.5, 0.5, 0) // light directions
	for i := 0; i < 3; i++ {
		out = appendFloats(out, 0.5, 0.5, 0.5, 0) // light colors
	}
	out = appendFloats(out, 0.6, 0.6, 0.6, 0) // ambient light
	out = append(out, append(title, make([]byte, 68-len(title))...)...)
	for i := 0; i < 3; i++ {
		name := make([]byte, 64)
		copy(name, "icon.icn")
		out = append(out, name...)
	}
	return append(out, make([]byte, 964-len(out))...)
}
