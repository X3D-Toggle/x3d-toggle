package core

import (
	_ "embed"
	"encoding/json"
	"fmt"
	"io"
	"os"
	"path/filepath"
)

const maxTokenBytes = 4096

//go:embed xui.json
var xuiJSON []byte

// XUITokens returns an independent copy of the embedded design tokens.
func XUITokens() []byte {
	return append([]byte(nil), xuiJSON...)
}

// XUITokensValid verifies that the embedded token document is well formed.
func XUITokensValid() bool {
	return json.Valid(xuiJSON)
}

func isSystemdCredentialFile(path string, fileInfo os.FileInfo) bool {
	credDir := os.Getenv("CREDENTIALS_DIRECTORY")
	if credDir == "" {
		return false
	}
	cleanDir := filepath.Clean(credDir)
	if !filepath.IsAbs(cleanDir) || filepath.Clean(filepath.Dir(path)) != cleanDir {
		return false
	}
	dirInfo, err := os.Stat(cleanDir)
	if err != nil || !dirInfo.IsDir() {
		return false
	}
	// Systemd mounts $CREDENTIALS_DIRECTORY privately (no world access) and
	// exposes LoadCredential files read-only for DynamicUser services.
	if dirInfo.Mode().Perm()&0o007 != 0 {
		return false
	}
	return fileInfo.Mode().Perm()&0o222 == 0
}

// LoadBearerToken reads a capability from a bounded credential file.
func LoadBearerToken(path string) ([]byte, error) {
	if path == "" {
		return nil, fmt.Errorf("credential file is required")
	}
	pathInfo, err := os.Lstat(path)
	if err != nil {
		return nil, fmt.Errorf("inspect credential: %w", err)
	}
	if !pathInfo.Mode().IsRegular() {
		return nil, fmt.Errorf("credential must be a regular file")
	}
	file, err := os.Open(path)
	if err != nil {
		return nil, fmt.Errorf("open credential: %w", err)
	}
	defer file.Close()
	fileInfo, err := file.Stat()
	if err != nil {
		return nil, fmt.Errorf("inspect opened credential: %w", err)
	}
	if !os.SameFile(pathInfo, fileInfo) {
		return nil, fmt.Errorf("credential changed while opening")
	}
	if fileInfo.Mode().Perm()&0o077 != 0 && !isSystemdCredentialFile(path, fileInfo) {
		return nil, fmt.Errorf("credential must not be accessible by group or other users")
	}

	token, err := io.ReadAll(io.LimitReader(file, maxTokenBytes+1))
	if err != nil {
		return nil, fmt.Errorf("read credential: %w", err)
	}
	if len(token) > maxTokenBytes {
		return nil, fmt.Errorf("credential exceeds %d bytes", maxTokenBytes)
	}
	for len(token) > 0 && (token[len(token)-1] == '\n' || token[len(token)-1] == '\r') {
		token = token[:len(token)-1]
	}
	if len(token) < 32 {
		return nil, fmt.Errorf("credential must contain at least 32 bytes")
	}
	for _, char := range token {
		if char <= 0x20 || char == 0x7f {
			return nil, fmt.Errorf("credential contains a forbidden byte")
		}
	}
	return append([]byte(nil), token...), nil
}
