package core

import (
	"os"
	"path/filepath"
	"testing"
)

func TestLoadBearerTokenRequiresPrivateRegularFile(t *testing.T) {
	directory := t.TempDir()
	path := filepath.Join(directory, "token")
	value := []byte("0123456789abcdef0123456789abcdef")
	if err := os.WriteFile(path, value, 0o600); err != nil {
		t.Fatal(err)
	}
	loaded, err := LoadBearerToken(path)
	if err != nil {
		t.Fatal(err)
	}
	if string(loaded) != string(value) {
		t.Fatalf("LoadBearerToken() = %q", loaded)
	}

	if err := os.Chmod(path, 0o640); err != nil {
		t.Fatal(err)
	}
	if _, err := LoadBearerToken(path); err == nil {
		t.Fatal("LoadBearerToken() accepted group-readable credential")
	}

	symlink := filepath.Join(directory, "token-link")
	if err := os.Symlink(path, symlink); err != nil {
		t.Fatal(err)
	}
	if _, err := LoadBearerToken(symlink); err == nil {
		t.Fatal("LoadBearerToken() accepted symlink credential")
	}
}

func TestLoadBearerTokenAcceptsSystemdCredentialDirectory(t *testing.T) {
	parent := t.TempDir()
	credDir := filepath.Join(parent, "creds")
	if err := os.Mkdir(credDir, 0o700); err != nil {
		t.Fatal(err)
	}
	path := filepath.Join(credDir, "token")
	value := []byte("0123456789abcdef0123456789abcdef")
	if err := os.WriteFile(path, value, 0o440); err != nil {
		t.Fatal(err)
	}
	if err := os.Chmod(credDir, 0o500); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = os.Chmod(credDir, 0o700) })

	t.Setenv("CREDENTIALS_DIRECTORY", credDir)
	loaded, err := LoadBearerToken(path)
	if err != nil {
		t.Fatalf("LoadBearerToken() rejected systemd credential: %v", err)
	}
	if string(loaded) != string(value) {
		t.Fatalf("LoadBearerToken() = %q", loaded)
	}

	// World-accessible directory must still be rejected.
	if err := os.Chmod(credDir, 0o755); err != nil {
		t.Fatal(err)
	}
	if _, err := LoadBearerToken(path); err == nil {
		t.Fatal("LoadBearerToken() accepted credential in world-accessible CREDENTIALS_DIRECTORY")
	}
}
