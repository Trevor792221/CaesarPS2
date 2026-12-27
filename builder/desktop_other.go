//go:build !windows

package main

import (
	"fmt"
	"io"
	"os"
	"os/exec"
	"strings"
)

var windowTitle = "--title=Caesar 3 for PlayStation 2 - " + version

// desktop uses zenity when it is installed, the program is started from a file manager and has no terminal
type desktop struct {
	zenity   string
	progress *exec.Cmd
	pipe     io.WriteCloser
}

func (d *desktop) detect() bool {
	info, err := os.Stdin.Stat()
	isTerminal := err == nil && info.Mode()&os.ModeCharDevice != 0 && os.Getenv("TERM") != "" &&
		os.Getenv("TERM") != "dumb"
	if isTerminal || (os.Getenv("DISPLAY") == "" && os.Getenv("WAYLAND_DISPLAY") == "") {
		return false
	}
	if output, err := os.Stdout.Stat(); err == nil && output.Mode()&os.ModeNamedPipe != 0 {
		return false // used in a script
	}
	d.zenity, _ = exec.LookPath("zenity")
	return d.zenity != ""
}

func (d *desktop) showChooser(title string) (string, bool) {
	output, err := exec.Command(d.zenity, "--file-selection", "--directory", "--title="+title).Output()
	if err != nil {
		if exit, ok := err.(*exec.ExitError); ok && exit.ExitCode() == 1 {
			return "", true // canceled
		}
		return "", false
	}
	return strings.TrimSuffix(string(output), "\n"), true
}

func (d *desktop) showStatus(message string) {
	if d.zenity == "" {
		return
	}
	if d.progress == nil {
		d.progress = exec.Command(d.zenity, "--progress", "--no-cancel", "--auto-close", "--width=400", windowTitle)
		pipe, err := d.progress.StdinPipe()
		if err != nil || d.progress.Start() != nil {
			return
		}
		d.pipe = pipe
	}
	if d.pipe != nil {
		fmt.Fprintf(d.pipe, "# %s\n", message)
	}
}

func (d *desktop) showProgress(percentage int) {
	if d.pipe != nil {
		fmt.Fprintln(d.pipe, percentage)
	}
}

func (d *desktop) showMessage(message string, isError bool) {
	if d.zenity == "" {
		return
	}
	if d.pipe != nil {
		fmt.Fprintln(d.pipe, 100)
		d.pipe.Close()
		d.progress.Wait()
	}
	kind := "--info"
	if isError {
		kind = "--error"
	}
	exec.Command(d.zenity, kind, "--no-markup", "--width=400", windowTitle, "--text="+message).Run()
}
