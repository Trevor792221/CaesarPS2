// Creates a PlayStation 2 disc image from an installed copy of Caesar 3.
package main

import (
	"bufio"
	_ "embed"
	"errors"
	"flag"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strings"
	"time"
)

const (
	defaultOutput = "Caesar3-PS2.iso"
	gameID        = "SLUS_999.03"
)

// The PS2 program, created by build.sh
//
//go:embed julius.elf
var program []byte

// Set by build.sh
var version = "dev"

const usage = `Creates a PlayStation 2 disc image from an installed copy of Caesar 3.

Usage: %s [-o output.iso] [game]

  game   the C3 folder of the Steam version (steamapps/common/Caesar 3/C3), or a zip file of it.
         Without it, you are asked to choose.

Based on Julius, https://github.com/bvschaik/julius. Licensed under the AGPL version 3.

`

func build(input, output string, ui *userInterface) error {
	game, err := openGame(input)
	if err != nil {
		return err
	}
	defer game.close()
	ui.log("Game found: %s", filepath.Join(input, filepath.FromSlash(game.root)))

	pak, err := convert(game, ui.log)
	if err != nil {
		return err
	}

	// Write to a temporary file first: never leave an incomplete image behind
	file, err := os.CreateTemp(filepath.Dir(output), ".caesar3-*.part")
	if err != nil {
		return fmt.Errorf("cannot write to %s: %w", filepath.Dir(output), err)
	}
	defer os.Remove(file.Name())
	defer file.Close()

	ui.log("Writing the disc image")
	config := fmt.Sprintf("BOOT2 = cdrom0:\\%s;1\r\nVER = 1.00\r\nVMODE = NTSC\r\n", gameID)
	files := []isoFile{
		dataFile("SYSTEM.CNF;1", []byte(config)),
		dataFile(gameID+";1", program),
		{"C3DATA.PAK;1", pak.size(), func(w io.Writer) error { return pak.write(w, ui.progress) }},
	}
	w := bufio.NewWriterSize(file, 1<<20)
	err = writeISO(w, files, []string{"C3DATA.PAK;1", gameID + ";1", "SYSTEM.CNF;1"}, time.Now())
	if err == nil {
		err = w.Flush()
	}
	if err == nil {
		err = file.Chmod(0o644)
	}
	if closeErr := file.Close(); err == nil {
		err = closeErr
	}
	if err != nil {
		return fmt.Errorf("cannot create the disc image: %w", err)
	}
	if err := os.Rename(file.Name(), output); err != nil {
		return fmt.Errorf("cannot create %s: %w", output, err)
	}
	return nil
}

// chooseOutput returns the file to create: next to this program when it was started from a file manager,
// because then the current directory can be anything
func chooseOutput(ui *userInterface) string {
	if ui.fromDesktop {
		if exe, err := os.Executable(); err == nil {
			if f, err := os.CreateTemp(filepath.Dir(exe), ".caesar3-*.part"); err == nil {
				f.Close()
				os.Remove(f.Name())
				return filepath.Join(filepath.Dir(exe), defaultOutput)
			}
		}
		if home, err := os.UserHomeDir(); err == nil {
			return filepath.Join(home, defaultOutput)
		}
	}
	return defaultOutput
}

func run(ui *userInterface, input, output string) error {
	if input == "" {
		var err error
		if input, err = ui.chooseGame(); err != nil {
			return err
		}
	}
	input = strings.Trim(strings.TrimSpace(input), `"'`)
	if input == "" {
		return errors.New("no game was chosen")
	}
	if output == "" {
		output = chooseOutput(ui)
	}
	output, err := filepath.Abs(output)
	if err != nil {
		return err
	}
	if info, err := os.Stat(output); err == nil && info.IsDir() {
		output = filepath.Join(output, defaultOutput)
	}
	if err := build(input, output, ui); err != nil {
		return err
	}
	ui.finish("The disc image is ready:\n" + output)
	return nil
}

func main() {
	output := flag.String("o", "", "the disc image to create (default "+defaultOutput+")")
	showVersion := flag.Bool("version", false, "show the version")
	flag.Usage = func() {
		fmt.Fprintf(flag.CommandLine.Output(), usage, filepath.Base(os.Args[0]))
		flag.PrintDefaults()
	}
	flag.Parse()
	title := "Caesar 3 for PlayStation 2, disc image builder " + version
	if *showVersion {
		fmt.Println(title)
		return
	}
	if flag.NArg() > 1 {
		flag.Usage()
		os.Exit(2)
	}
	fmt.Println(title)
	ui := newUserInterface()
	if err := run(ui, flag.Arg(0), *output); err != nil {
		ui.fail(err)
		os.Exit(1)
	}
}
