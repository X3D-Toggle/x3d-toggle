package http

import (
	"bytes"
	"context"
	"io"
	"net"
	stdhttp "net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"github.com/pyrotiger/x3d-toggle/webserver/core/translation"
)

type fakeBackend struct {
	mutations int
}

func (backend *fakeBackend) State(context.Context) ([]byte, error) {
	return []byte(`{"connected":true}`), nil
}

func (backend *fakeBackend) Events(context.Context) (io.ReadCloser, error) {
	return io.NopCloser(strings.NewReader("event: status\ndata: {}\n\n")), nil
}

func (backend *fakeBackend) Mutate(context.Context, translation.Mutation) ([]byte, error) {
	backend.mutations++
	return []byte(`{"applied":true}`), nil
}

func TestRouterRequiresHTTPSIdentityAndToken(t *testing.T) {
	listener, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	backend := &fakeBackend{}
	token := []byte("0123456789abcdef0123456789abcdef")
	router, err := NewRouter(Config{
		Backend:     backend,
		Token:       token,
		AllowedHost: listener.Addr().String(),
	})
	if err != nil {
		t.Fatal(err)
	}
	server := httptest.NewUnstartedServer(router)
	_ = server.Listener.Close()
	server.Listener = listener
	server.StartTLS()
	defer server.Close()

	client := server.Client()
	request, err := stdhttp.NewRequest(stdhttp.MethodGet,
		server.URL+translation.StatePath, nil)
	if err != nil {
		t.Fatal(err)
	}
	request.Header.Set("Authorization", "Bearer "+string(token))
	response, err := client.Do(request)
	if err != nil {
		t.Fatal(err)
	}
	_ = response.Body.Close()
	if response.StatusCode != stdhttp.StatusOK {
		t.Fatalf("state status = %d", response.StatusCode)
	}

	mutation := []byte(`{"kind":"card","card_id":"quick-mode-switcher","item_id":"cache"}`)
	request, err = stdhttp.NewRequest(stdhttp.MethodPost,
		server.URL+translation.MutationPath, bytes.NewReader(mutation))
	if err != nil {
		t.Fatal(err)
	}
	request.Header.Set("Authorization", "Bearer "+string(token))
	request.Header.Set("Content-Type", "application/json")
	request.Header.Set("Origin", server.URL)
	response, err = client.Do(request)
	if err != nil {
		t.Fatal(err)
	}
	_ = response.Body.Close()
	if response.StatusCode != stdhttp.StatusOK || backend.mutations != 1 {
		t.Fatalf("mutation status = %d, mutations = %d",
			response.StatusCode, backend.mutations)
	}

	request, err = stdhttp.NewRequest(stdhttp.MethodPost,
		server.URL+translation.MutationPath, bytes.NewReader(mutation))
	if err != nil {
		t.Fatal(err)
	}
	request.Header.Set("Authorization", "Bearer "+string(token))
	request.Header.Set("Content-Type", "application/json")
	request.Header.Set("Origin", "https://example.invalid")
	response, err = client.Do(request)
	if err != nil {
		t.Fatal(err)
	}
	_ = response.Body.Close()
	if response.StatusCode != stdhttp.StatusForbidden {
		t.Fatalf("wrong-origin status = %d", response.StatusCode)
	}
}
