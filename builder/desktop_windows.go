package main

import (
	"runtime"
	"syscall"
	"unsafe"
)

var (
	kernel32 = syscall.NewLazyDLL("kernel32.dll")
	user32   = syscall.NewLazyDLL("user32.dll")
	shell32  = syscall.NewLazyDLL("shell32.dll")
	ole32    = syscall.NewLazyDLL("ole32.dll")

	getConsoleProcessList = kernel32.NewProc("GetConsoleProcessList")
	messageBox            = user32.NewProc("MessageBoxW")
	browseForFolder       = shell32.NewProc("SHBrowseForFolderW")
	getPathFromIDList     = shell32.NewProc("SHGetPathFromIDListW")
	coInitialize          = ole32.NewProc("CoInitialize")
	coTaskMemFree         = ole32.NewProc("CoTaskMemFree")
)

type browseInfo struct {
	owner       uintptr
	root        uintptr
	displayName *uint16
	title       *uint16
	flags       uint32
	callback    uintptr
	param       uintptr
	image       int32
}

const (
	bifReturnOnlyFSDirs   = 0x0001
	bifNewDialogStyle     = 0x0040
	bifNoNewFolderButton  = 0x0200
	bifBrowseIncludeFiles = 0x4000

	mbIconError       = 0x10
	mbIconInformation = 0x40
	mbSetForeground   = 0x10000
)

type desktop struct {
	active bool
}

func (d *desktop) detect() bool {
	// Started by double click or by dropping a file: the console is only for this program
	var processes [2]uint32
	count, _, _ := getConsoleProcessList.Call(uintptr(unsafe.Pointer(&processes[0])), uintptr(len(processes)))
	d.active = count == 1
	return d.active
}

func (d *desktop) showChooser(title string) (string, bool) {
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	coInitialize.Call(0)

	var path [syscall.MAX_PATH]uint16
	titlePointer, err := syscall.UTF16PtrFromString(title + "\nChoose the folder, or a zip file of it.")
	if err != nil {
		return "", false
	}
	info := browseInfo{
		displayName: &path[0],
		title:       titlePointer,
		flags:       bifReturnOnlyFSDirs | bifNewDialogStyle | bifNoNewFolderButton | bifBrowseIncludeFiles,
	}
	list, _, _ := browseForFolder.Call(uintptr(unsafe.Pointer(&info)))
	if list == 0 {
		return "", true // canceled
	}
	defer coTaskMemFree.Call(list)
	if ok, _, _ := getPathFromIDList.Call(list, uintptr(unsafe.Pointer(&path[0]))); ok == 0 {
		return "", false
	}
	return syscall.UTF16ToString(path[:]), true
}

func (d *desktop) showStatus(string) {}

func (d *desktop) showProgress(int) {}

func (d *desktop) showMessage(message string, isError bool) {
	if !d.active {
		return
	}
	text, err := syscall.UTF16PtrFromString(message)
	if err != nil {
		return
	}
	title, _ := syscall.UTF16PtrFromString("Caesar 3 for PlayStation 2 - " + version)
	flags := uintptr(mbIconInformation | mbSetForeground)
	if isError {
		flags = mbIconError | mbSetForeground
	}
	messageBox.Call(0, uintptr(unsafe.Pointer(text)), uintptr(unsafe.Pointer(title)), flags)
}
