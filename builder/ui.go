package main

import (
	"bufio"
	"fmt"
	"os"
	"strings"
)

// userInterface is a console, with native dialogs where the desktop has them
type userInterface struct {
	fromDesktop bool // started from a file manager instead of a terminal
	percentage  int
	desktop
}

func newUserInterface() *userInterface {
	ui := &userInterface{percentage: -1}
	ui.fromDesktop = ui.detect()
	return ui
}

func (ui *userInterface) log(format string, args ...any) {
	message := fmt.Sprintf(format, args...)
	fmt.Println(message)
	ui.showStatus(message)
}

func (ui *userInterface) progress(done, total int64) {
	percentage := int(done * 100 / total)
	if percentage == ui.percentage {
		return
	}
	ui.percentage = percentage
	fmt.Printf("\r%3d%%", percentage)
	if percentage == 100 {
		fmt.Println()
	}
	ui.showProgress(percentage)
}

func (ui *userInterface) chooseGame() (string, error) {
	if ui.fromDesktop {
		if path, shown := ui.showChooser("Choose the C3 folder in steamapps/common/Caesar 3"); shown {
			return path, nil
		}
	}
	fmt.Print("Path of the C3 folder in steamapps/common/Caesar 3, or a zip file of it: ")
	line, err := bufio.NewReader(os.Stdin).ReadString('\n')
	if err != nil && strings.TrimSpace(line) == "" {
		return "", fmt.Errorf("no game was chosen")
	}
	return line, nil
}

func (ui *userInterface) finish(message string) {
	fmt.Println("\n" + message)
	ui.showMessage(message, false)
}

func (ui *userInterface) fail(err error) {
	message := "Error: " + err.Error()
	fmt.Fprintln(os.Stderr, "\n"+message)
	ui.showMessage(message, true)
}
