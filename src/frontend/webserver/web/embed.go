package web

import (
	"embed"
	"io/fs"
)

//go:embed index.html app.css app.js
var assets embed.FS

// Files exposes a read-only view of the embedded frontend.
func Files() fs.FS {
	return assets
}

// Read returns one embedded asset by its fixed relative name.
func Read(name string) ([]byte, error) {
	return fs.ReadFile(assets, name)
}
