package main

import (
	"archive/zip"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path"
	"path/filepath"
	"strings"
)

// gameFiles gives case-insensitive access to the files of an installed copy of Caesar 3
type gameFiles struct {
	fsys   fs.FS
	root   string
	parent string            // directory above fsys, empty for a zip file
	paths  map[string]string // lower case name relative to root -> path in fsys
	closer io.Closer
}

// openGame accepts the game directory, any directory or zip file that contains it, or a file inside it
func openGame(input string) (*gameFiles, error) {
	info, err := os.Stat(input)
	if err != nil {
		return nil, fmt.Errorf("cannot open %s: %w", input, err)
	}
	g := &gameFiles{}
	directory := input
	switch {
	case info.IsDir():
		g.fsys = os.DirFS(input)
	case strings.EqualFold(filepath.Ext(input), ".zip") || isZip(input):
		z, err := zip.OpenReader(input)
		if err != nil {
			return nil, fmt.Errorf("cannot read %s: %w", input, err)
		}
		g.fsys, g.closer = z, z
	default: // for example c3.exe
		directory = filepath.Dir(input)
		g.fsys = os.DirFS(directory)
	}
	if g.closer == nil {
		if absolute, err := filepath.Abs(directory); err == nil {
			g.parent = filepath.Dir(absolute)
		}
	}
	if err := g.findRoot(input); err != nil {
		g.close()
		return nil, err
	}
	return g, nil
}

func isZip(filename string) bool {
	f, err := os.Open(filename)
	if err != nil {
		return false
	}
	defer f.Close()
	magic := make([]byte, 4)
	_, err = io.ReadFull(f, magic)
	return err == nil && string(magic) == "PK\x03\x04"
}

func (g *gameFiles) findRoot(input string) error {
	var all []string
	err := fs.WalkDir(g.fsys, ".", func(p string, d fs.DirEntry, err error) error {
		if err != nil {
			if p == "." {
				return err
			}
			return nil // for example a directory without read permission
		}
		if !d.IsDir() {
			all = append(all, p)
		}
		return nil
	})
	if err != nil {
		return fmt.Errorf("cannot read %s: %w", input, err)
	}
	// The game is in the directory with c3.eng. Prefer the least nested one
	found := false
	for _, p := range all {
		if strings.EqualFold(path.Base(p), "c3.eng") {
			dir := path.Dir(p)
			if !found || strings.Count(dir, "/") < strings.Count(g.root, "/") || dir == "." {
				g.root, found = dir, true
			}
		}
	}
	if !found {
		return errors.New("no installed copy of Caesar 3 was found in " + input + " (looking for c3.eng)")
	}
	g.paths = map[string]string{}
	for _, p := range all {
		if g.root == "." {
			g.paths[strings.ToLower(p)] = p
		} else if strings.HasPrefix(p, g.root+"/") {
			g.paths[strings.ToLower(p[len(g.root)+1:])] = p
		}
	}
	return nil
}

func (g *gameFiles) has(name string) bool {
	_, ok := g.paths[strings.ToLower(name)]
	return ok
}

func (g *gameFiles) read(name string) ([]byte, error) {
	p, ok := g.paths[strings.ToLower(name)]
	if !ok {
		return nil, fmt.Errorf("%s: %w", name, fs.ErrNotExist)
	}
	return fs.ReadFile(g.fsys, p)
}

func (g *gameFiles) size(name string) (int64, error) {
	info, err := fs.Stat(g.fsys, g.paths[strings.ToLower(name)])
	if err != nil {
		return 0, err
	}
	return info.Size(), nil
}

// readGameArt returns the cover that digital versions have, in or above the game directory
func (g *gameFiles) readGameArt() []byte {
	if g.root != "." {
		if data, err := fs.ReadFile(g.fsys, path.Join(path.Dir(g.root), "gameart.bmp")); err == nil {
			return data
		}
	} else if g.parent != "" {
		if data, err := os.ReadFile(filepath.Join(g.parent, "gameart.bmp")); err == nil {
			return data
		}
	}
	data, _ := g.read("gameart.bmp")
	return data
}

func (g *gameFiles) close() {
	if g.closer != nil {
		g.closer.Close()
	}
}
