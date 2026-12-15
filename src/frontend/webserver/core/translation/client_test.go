package translation

import (
	"context"
	"crypto/x509"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync/atomic"
	"testing"
	"time"
)

const testBearer = "backend-capability-token-0123456789"

func TestClientUsesVerifiedTLSAndOnlyFixedRoutes(t *testing.T) {
	var requests atomic.Int32
	server := httptest.NewTLSServer(http.HandlerFunc(func(writer http.ResponseWriter, request *http.Request) {
		requests.Add(1)
		if request.TLS == nil {
			t.Error("backend request did not use TLS")
		}
		if got := request.Header.Get("Authorization"); got != "Bearer "+testBearer {
			t.Errorf("Authorization = %q", got)
		}
		switch request.URL.Path {
		case StatePath:
			if request.Method != http.MethodGet {
				t.Errorf("state method = %s", request.Method)
			}
			writer.Header().Set("Content-Type", "application/json")
			_, _ = writer.Write([]byte(`{"connected":true}`))
		case EventsPath:
			if request.Method != http.MethodGet || request.Header.Get("Accept") != "text/event-stream" {
				t.Errorf("events request = %s %q", request.Method, request.Header.Get("Accept"))
			}
			writer.Header().Set("Content-Type", "text/event-stream")
			_, _ = writer.Write([]byte("data: ready\n\n"))
		case MutationPath:
			if request.Method != http.MethodPost || request.Header.Get("Content-Type") != "application/json" {
				t.Errorf("mutation request = %s %q", request.Method, request.Header.Get("Content-Type"))
			}
			var got Mutation
			if err := json.NewDecoder(request.Body).Decode(&got); err != nil {
				t.Errorf("decode backend mutation: %v", err)
			}
			writer.Header().Set("Content-Type", "application/json")
			_, _ = writer.Write([]byte(`{"applied":true}`))
		default:
			http.Error(writer, "not found", http.StatusNotFound)
		}
	}))
	defer server.Close()

	roots := x509.NewCertPool()
	roots.AddCert(server.Certificate())
	client, err := New(Config{
		BaseURL:     server.URL,
		RootCAs:     roots,
		BearerToken: []byte(testBearer),
	})
	if err != nil {
		t.Fatalf("New() error = %v", err)
	}

	state, err := client.State(context.Background())
	if err != nil {
		t.Fatalf("State() error = %v", err)
	}
	if string(state) != `{"connected":true}` {
		t.Fatalf("State() = %q", state)
	}

	events, err := client.Events(context.Background())
	if err != nil {
		t.Fatalf("Events() error = %v", err)
	}
	event, err := io.ReadAll(events)
	_ = events.Close()
	if err != nil {
		t.Fatalf("read events: %v", err)
	}
	if string(event) != "data: ready\n\n" {
		t.Fatalf("event = %q", event)
	}

	result, err := client.Mutate(context.Background(), Mutation{
		Kind:   MutationCard,
		CardID: "quick-mode-switcher",
		ItemID: "cache",
	})
	if err != nil {
		t.Fatalf("Mutate() error = %v", err)
	}
	if !json.Valid(result) {
		t.Fatalf("Mutate() result is invalid JSON: %q", result)
	}
	if requests.Load() != 3 {
		t.Fatalf("backend requests = %d, want 3", requests.Load())
	}
}

func TestClientRejectsUntrustedBackendAndInvalidConfiguration(t *testing.T) {
	server := httptest.NewTLSServer(http.HandlerFunc(func(writer http.ResponseWriter, _ *http.Request) {
		writer.Header().Set("Content-Type", "application/json")
		_, _ = writer.Write([]byte(`{}`))
	}))
	defer server.Close()

	trusted := x509.NewCertPool()
	trusted.AddCert(server.Certificate())
	valid := Config{BaseURL: server.URL, RootCAs: trusted, BearerToken: []byte(testBearer)}
	if _, err := New(valid); err != nil {
		t.Fatalf("New(valid) error = %v", err)
	}

	wrongRoots := x509.NewCertPool()
	client, err := New(Config{
		BaseURL:     server.URL,
		RootCAs:     wrongRoots,
		BearerToken: []byte(testBearer),
	})
	if err != nil {
		t.Fatalf("New(untrusted root) error = %v", err)
	}
	if _, err := client.State(context.Background()); err == nil {
		t.Fatal("State() accepted an untrusted backend certificate")
	}

	other := httptest.NewTLSServer(http.NotFoundHandler())
	defer other.Close()
	pinnedClient, err := New(Config{
		BaseURL:           other.URL,
		PinnedCertificate: server.Certificate(),
		BearerToken:       []byte(testBearer),
	})
	if err != nil {
		t.Fatalf("New(wrong pin) error = %v", err)
	}
	if _, err := pinnedClient.State(context.Background()); err == nil {
		t.Fatal("State() accepted a backend with the wrong certificate pin")
	}

	invalid := []Config{
		{BaseURL: server.URL, BearerToken: []byte(testBearer)},
		{BaseURL: server.URL, RootCAs: trusted},
		{BaseURL: "http" + "://127.0.0.1:9370", RootCAs: trusted, BearerToken: []byte(testBearer)},
		{BaseURL: server.URL + "/api", RootCAs: trusted, BearerToken: []byte(testBearer)},
		{BaseURL: server.URL + "?upstream=other", RootCAs: trusted, BearerToken: []byte(testBearer)},
		{BaseURL: "https://example.invalid:9370", RootCAs: trusted, BearerToken: []byte(testBearer)},
		{BaseURL: server.URL, RootCAs: trusted, PinnedCertificate: server.Certificate(), BearerToken: []byte(testBearer)},
	}
	for index, config := range invalid {
		if _, err := New(config); err == nil {
			t.Errorf("New(invalid[%d]) unexpectedly succeeded", index)
		}
	}
}

func TestClientAcceptsExactPinnedCertificate(t *testing.T) {
	server := httptest.NewTLSServer(http.HandlerFunc(func(writer http.ResponseWriter, _ *http.Request) {
		writer.Header().Set("Content-Type", "application/json")
		_, _ = writer.Write([]byte(`{"ok":true}`))
	}))
	defer server.Close()

	client, err := New(Config{
		BaseURL:           server.URL,
		PinnedCertificate: server.Certificate(),
		BearerToken:       []byte(testBearer),
	})
	if err != nil {
		t.Fatalf("New() error = %v", err)
	}
	if _, err := client.State(context.Background()); err != nil {
		t.Fatalf("State() with exact pin error = %v", err)
	}
}

func TestClientBoundsBackendResponsesAndDeadlines(t *testing.T) {
	server := httptest.NewTLSServer(http.HandlerFunc(func(writer http.ResponseWriter, request *http.Request) {
		switch request.URL.Path {
		case StatePath:
			writer.Header().Set("Content-Type", "application/json")
			_, _ = fmt.Fprintf(writer, `{"data":"%s"}`, strings.Repeat("x", maxStateBody))
		case EventsPath:
			writer.Header().Set("Content-Type", "text/event-stream")
			writer.WriteHeader(http.StatusOK)
			if flusher, ok := writer.(http.Flusher); ok {
				flusher.Flush()
			}
			<-request.Context().Done()
		default:
			http.NotFound(writer, request)
		}
	}))
	defer server.Close()

	roots := x509.NewCertPool()
	roots.AddCert(server.Certificate())
	client, err := New(Config{
		BaseURL:       server.URL,
		RootCAs:       roots,
		BearerToken:   []byte(testBearer),
		HeaderTimeout: 20 * time.Millisecond,
		BodyTimeout:   35 * time.Millisecond,
		DialTimeout:   20 * time.Millisecond,
	})
	if err != nil {
		t.Fatalf("New() error = %v", err)
	}
	if _, err := client.State(context.Background()); err == nil || !strings.Contains(err.Error(), "exceeds") {
		t.Fatalf("State() oversized error = %v", err)
	}

	eventsContext, cancelEvents := context.WithTimeout(context.Background(),
		100*time.Millisecond)
	defer cancelEvents()
	events, err := client.Events(eventsContext)
	if err != nil {
		t.Fatalf("Events() error = %v", err)
	}
	started := time.Now()
	_, err = io.ReadAll(events)
	_ = events.Close()
	if err == nil {
		t.Fatal("SSE body was not deadline bounded")
	}
	if elapsed := time.Since(started); elapsed > time.Second {
		t.Fatalf("SSE deadline took %v", elapsed)
	}
}

func TestClientSSEUsesRequestContextInsteadOfBodyTimeout(t *testing.T) {
	server := httptest.NewTLSServer(http.HandlerFunc(func(writer http.ResponseWriter, request *http.Request) {
		writer.Header().Set("Content-Type", "text/event-stream")
		writer.WriteHeader(http.StatusOK)
		writer.(http.Flusher).Flush()
		time.Sleep(50 * time.Millisecond)
		_, _ = writer.Write([]byte("data: alive\n\n"))
		writer.(http.Flusher).Flush()
	}))
	defer server.Close()

	roots := x509.NewCertPool()
	roots.AddCert(server.Certificate())
	client, err := New(Config{
		BaseURL:     server.URL,
		RootCAs:     roots,
		BearerToken: []byte(testBearer),
		BodyTimeout: 10 * time.Millisecond,
	})
	if err != nil {
		t.Fatal(err)
	}
	ctx, cancel := context.WithTimeout(context.Background(), time.Second)
	defer cancel()
	stream, err := client.Events(ctx)
	if err != nil {
		t.Fatal(err)
	}
	defer stream.Close()
	body, err := io.ReadAll(stream)
	if err != nil {
		t.Fatal(err)
	}
	if string(body) != "data: alive\n\n" {
		t.Fatalf("Events() body = %q", body)
	}
}

func TestClientKeepsStateConnectionIndependentOfSSE(t *testing.T) {
	server := httptest.NewTLSServer(http.HandlerFunc(func(writer http.ResponseWriter, request *http.Request) {
		switch request.URL.Path {
		case StatePath:
			writer.Header().Set("Content-Type", "application/json")
			_, _ = writer.Write([]byte(`{"ok":true}`))
		case EventsPath:
			writer.Header().Set("Content-Type", "text/event-stream")
			writer.WriteHeader(http.StatusOK)
			writer.(http.Flusher).Flush()
			<-request.Context().Done()
		default:
			http.NotFound(writer, request)
		}
	}))
	defer server.Close()

	roots := x509.NewCertPool()
	roots.AddCert(server.Certificate())
	client, err := New(Config{
		BaseURL:     server.URL,
		RootCAs:     roots,
		BearerToken: []byte(testBearer),
		BodyTimeout: 500 * time.Millisecond,
	})
	if err != nil {
		t.Fatal(err)
	}
	events, err := client.Events(context.Background())
	if err != nil {
		t.Fatal(err)
	}
	defer events.Close()

	ctx, cancel := context.WithTimeout(context.Background(), 400*time.Millisecond)
	defer cancel()
	if _, err := client.State(ctx); err != nil {
		t.Fatalf("State() starved behind SSE: %v", err)
	}
}

func TestClientMarksAcceptedMutationUncertainWithoutRetry(t *testing.T) {
	var requests atomic.Int32
	server := httptest.NewTLSServer(http.HandlerFunc(func(writer http.ResponseWriter, _ *http.Request) {
		requests.Add(1)
		writer.WriteHeader(http.StatusAccepted)
	}))
	defer server.Close()

	roots := x509.NewCertPool()
	roots.AddCert(server.Certificate())
	client, err := New(Config{
		BaseURL:     server.URL,
		RootCAs:     roots,
		BearerToken: []byte(testBearer),
	})
	if err != nil {
		t.Fatalf("New() error = %v", err)
	}
	_, err = client.Mutate(context.Background(), Mutation{
		Kind:      MutationButton,
		ButtonID:  "reset",
		Confirmed: true,
	})
	if err == nil || !IsOutcomeUncertain(err) {
		t.Fatalf("Mutate() error = %v, want outcome uncertain", err)
	}
	if requests.Load() != 1 {
		t.Fatalf("mutation request count = %d, want 1", requests.Load())
	}
}
