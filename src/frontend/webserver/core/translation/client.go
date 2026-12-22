package translation

import (
	"bytes"
	"context"
	"crypto/sha256"
	"crypto/subtle"
	"crypto/tls"
	"crypto/x509"
	"encoding/json"
	"encoding/pem"
	"errors"
	"fmt"
	"io"
	"mime"
	"net"
	"net/http"
	"net/url"
	"os"
	"strings"
	"time"
)

const (
	StatePath    = "/api/v1/state"
	EventsPath   = "/api/v1/events"
	MutationPath = "/api/v1/mutations"

	defaultDialTimeout   = 3 * time.Second
	defaultTLSHandshake  = 3 * time.Second
	defaultHeaderTimeout = 3 * time.Second
	defaultBodyTimeout   = 8 * time.Second
	maxStateBody         = 128 << 10
	maxMutationBody      = 32 << 10
	maxTrustFile         = 1 << 20
)

// Config describes the one embedded backend permitted by a web UI process.
type Config struct {
	BaseURL string

	RootCAs           *x509.CertPool
	PinnedCertificate *x509.Certificate
	CACertificateFile string
	PinnedCertFile    string

	BearerToken []byte

	DialTimeout         time.Duration
	TLSHandshakeTimeout time.Duration
	HeaderTimeout       time.Duration
	BodyTimeout         time.Duration
}

// Client is a fixed-route HTTPS translation client.
type Client struct {
	base        url.URL
	httpClient  *http.Client
	eventClient *http.Client
	bearerToken []byte
}

type eventStream struct {
	io.ReadCloser
	stop func() bool
}

func (stream *eventStream) Close() error {
	stream.stop()
	return stream.ReadCloser.Close()
}

// BackendStatusError is a definite backend rejection.
type BackendStatusError struct {
	Operation string
	Status    int
}

func (err *BackendStatusError) Error() string {
	return fmt.Sprintf("%s backend returned status %d", err.Operation, err.Status)
}

// OutcomeUncertainError marks a mutation that was sent but whose final outcome
// could not be established. Callers must not replay it.
type OutcomeUncertainError struct {
	Cause error
}

func (err *OutcomeUncertainError) Error() string {
	return "mutation outcome is uncertain; it was not replayed"
}

func (err *OutcomeUncertainError) Unwrap() error {
	return err.Cause
}

// IsOutcomeUncertain reports whether an error represents an uncertain write.
func IsOutcomeUncertain(err error) bool {
	var uncertain *OutcomeUncertainError
	return errors.As(err, &uncertain)
}

// New builds a fail-closed TLS client for fixed backend routes.
func New(config Config) (*Client, error) {
	base, err := parseBaseURL(config.BaseURL)
	if err != nil {
		return nil, err
	}
	if len(config.BearerToken) == 0 {
		return nil, fmt.Errorf("backend bearer token is required")
	}

	roots, pin, err := trustMaterial(config)
	if err != nil {
		return nil, err
	}
	applyTimeoutDefaults(&config)

	tlsConfig := &tls.Config{
		MinVersion: tls.VersionTLS12,
		RootCAs:    roots,
	}
	if pin != nil {
		expected := sha256.Sum256(pin.Raw)
		tlsConfig.VerifyConnection = func(state tls.ConnectionState) error {
			if len(state.VerifiedChains) == 0 || len(state.VerifiedChains[0]) == 0 {
				return fmt.Errorf("backend certificate chain was not verified")
			}
			actual := sha256.Sum256(state.VerifiedChains[0][0].Raw)
			if subtle.ConstantTimeCompare(expected[:], actual[:]) != 1 {
				return fmt.Errorf("backend certificate pin did not match")
			}
			return nil
		}
	}

	transport := http.DefaultTransport.(*http.Transport).Clone()
	transport.Proxy = nil
	transport.DisableKeepAlives = true
	transport.ForceAttemptHTTP2 = false
	transport.DialContext = (&net.Dialer{
		Timeout:   config.DialTimeout,
		KeepAlive: -1,
	}).DialContext
	transport.TLSClientConfig = tlsConfig
	transport.TLSHandshakeTimeout = config.TLSHandshakeTimeout
	transport.ResponseHeaderTimeout = config.HeaderTimeout
	transport.MaxConnsPerHost = 1

	eventTransport := transport.Clone()
	eventTransport.MaxConnsPerHost = 2

	return &Client{
		base: *base,
		httpClient: &http.Client{
			Transport: transport,
			Timeout:   config.BodyTimeout,
			CheckRedirect: func(_ *http.Request, _ []*http.Request) error {
				return http.ErrUseLastResponse
			},
		},
		eventClient: &http.Client{
			Transport: eventTransport,
			CheckRedirect: func(_ *http.Request, _ []*http.Request) error {
				return http.ErrUseLastResponse
			},
		},
		bearerToken: append([]byte(nil), config.BearerToken...),
	}, nil
}

// State fetches bounded JSON from the single fixed state endpoint.
func (client *Client) State(ctx context.Context) ([]byte, error) {
	response, err := client.do(ctx, http.MethodGet, StatePath, nil, "application/json")
	if err != nil {
		return nil, fmt.Errorf("fetch backend state: %w", err)
	}
	defer response.Body.Close()

	if response.StatusCode != http.StatusOK {
		return nil, &BackendStatusError{Operation: "state", Status: response.StatusCode}
	}
	if !mediaTypeIs(response.Header.Get("Content-Type"), "application/json") {
		return nil, fmt.Errorf("state backend returned an invalid content type")
	}
	body, err := readAtMost(response.Body, maxStateBody)
	if err != nil {
		return nil, err
	}
	if !json.Valid(body) {
		return nil, fmt.Errorf("state backend returned invalid JSON")
	}
	return body, nil
}

// Events opens the one fixed bounded SSE endpoint.
func (client *Client) Events(ctx context.Context) (io.ReadCloser, error) {
	response, err := client.doWithClient(
		ctx, client.eventClient, http.MethodGet, EventsPath, nil,
		"text/event-stream")
	if err != nil {
		return nil, fmt.Errorf("open backend events: %w", err)
	}
	if response.StatusCode != http.StatusOK {
		response.Body.Close()
		return nil, &BackendStatusError{Operation: "events", Status: response.StatusCode}
	}
	if !mediaTypeIs(response.Header.Get("Content-Type"), "text/event-stream") {
		response.Body.Close()
		return nil, fmt.Errorf("events backend returned an invalid content type")
	}
	return &eventStream{
		ReadCloser: response.Body,
		stop:       context.AfterFunc(ctx, func() { _ = response.Body.Close() }),
	}, nil
}

// Mutate sends exactly one validated, enumerated payload.
func (client *Client) Mutate(ctx context.Context, mutation Mutation) ([]byte, error) {
	if err := mutation.Validate(); err != nil {
		return nil, err
	}
	body, err := json.Marshal(mutation)
	if err != nil {
		return nil, fmt.Errorf("encode mutation: %w", err)
	}

	response, err := client.do(ctx, http.MethodPost, MutationPath, bytes.NewReader(body), "application/json")
	if err != nil {
		return nil, &OutcomeUncertainError{Cause: err}
	}
	defer response.Body.Close()

	switch response.StatusCode {
	case http.StatusOK:
		result, readErr := readAtMost(response.Body, maxMutationBody)
		if readErr != nil {
			return nil, &OutcomeUncertainError{Cause: readErr}
		}
		if !mediaTypeIs(response.Header.Get("Content-Type"), "application/json") || !json.Valid(result) {
			return nil, &OutcomeUncertainError{
				Cause: errors.New("invalid mutation acknowledgement"),
			}
		}
		return result, nil
	case http.StatusNoContent:
		return []byte(`{"applied":true}`), nil
	case http.StatusAccepted:
		return nil, &OutcomeUncertainError{
			Cause: errors.New("backend returned an asynchronous acceptance"),
		}
	default:
		return nil, &BackendStatusError{Operation: "mutation", Status: response.StatusCode}
	}
}

func (client *Client) do(ctx context.Context, method, path string, body io.Reader, accept string) (*http.Response, error) {
	return client.doWithClient(ctx, client.httpClient, method, path, body, accept)
}

func (client *Client) doWithClient(
	ctx context.Context,
	clientHTTP *http.Client,
	method, path string,
	body io.Reader,
	accept string,
) (*http.Response, error) {
	endpoint := client.base
	endpoint.Path = path
	endpoint.RawPath = ""
	request, err := http.NewRequestWithContext(ctx, method, endpoint.String(), body)
	if err != nil {
		return nil, fmt.Errorf("create backend request: %w", err)
	}
	request.GetBody = nil
	request.Header.Set("Accept", accept)
	request.Header.Set("Authorization", "Bearer "+string(client.bearerToken))
	if method == http.MethodPost {
		request.Header.Set("Content-Type", "application/json")
	}
	return clientHTTP.Do(request)
}

func parseBaseURL(raw string) (*url.URL, error) {
	parsed, err := url.Parse(raw)
	if err != nil {
		return nil, fmt.Errorf("parse backend URL: %w", err)
	}
	if parsed.Scheme != "https" || parsed.Host == "" || parsed.Hostname() == "" {
		return nil, fmt.Errorf("backend URL must use HTTPS and include a host")
	}
	backendHost := parsed.Hostname()
	if !strings.EqualFold(backendHost, "localhost") {
		address := net.ParseIP(strings.Trim(backendHost, "[]"))
		if address == nil || !address.IsLoopback() {
			return nil, fmt.Errorf("backend URL must address the embedded loopback backend")
		}
	}
	if parsed.User != nil || parsed.RawQuery != "" || parsed.Fragment != "" ||
		parsed.ForceQuery || parsed.Opaque != "" || (parsed.Path != "" && parsed.Path != "/") {
		return nil, fmt.Errorf("backend URL may not contain credentials, paths, queries, or fragments")
	}
	parsed.Path = ""
	return parsed, nil
}

func trustMaterial(config Config) (*x509.CertPool, *x509.Certificate, error) {
	trustSources := 0
	if config.CACertificateFile != "" {
		trustSources++
	}
	if config.PinnedCertFile != "" {
		trustSources++
	}
	if config.RootCAs != nil {
		trustSources++
	}
	if config.PinnedCertificate != nil {
		trustSources++
	}
	if trustSources != 1 {
		return nil, nil, fmt.Errorf("configure exactly one backend CA or pinned certificate")
	}

	if config.RootCAs != nil {
		return config.RootCAs, nil, nil
	}
	if config.PinnedCertificate != nil {
		roots := x509.NewCertPool()
		roots.AddCert(config.PinnedCertificate)
		return roots, config.PinnedCertificate, nil
	}
	if config.CACertificateFile != "" {
		contents, err := readTrustFile(config.CACertificateFile)
		if err != nil {
			return nil, nil, err
		}
		roots := x509.NewCertPool()
		if !roots.AppendCertsFromPEM(contents) {
			return nil, nil, fmt.Errorf("backend CA file contains no certificates")
		}
		return roots, nil, nil
	}

	contents, err := readTrustFile(config.PinnedCertFile)
	if err != nil {
		return nil, nil, err
	}
	block, rest := pem.Decode(contents)
	if block == nil || block.Type != "CERTIFICATE" || len(bytes.TrimSpace(rest)) != 0 {
		return nil, nil, fmt.Errorf("pinned certificate file must contain one PEM certificate")
	}
	certificate, err := x509.ParseCertificate(block.Bytes)
	if err != nil {
		return nil, nil, fmt.Errorf("parse pinned certificate: %w", err)
	}
	roots := x509.NewCertPool()
	roots.AddCert(certificate)
	return roots, certificate, nil
}

func readTrustFile(path string) ([]byte, error) {
	file, err := os.Open(path)
	if err != nil {
		return nil, fmt.Errorf("open backend trust file: %w", err)
	}
	defer file.Close()
	data, err := readAtMost(file, maxTrustFile)
	if err != nil {
		return nil, fmt.Errorf("read backend trust file: %w", err)
	}
	return data, nil
}

func applyTimeoutDefaults(config *Config) {
	if config.DialTimeout <= 0 {
		config.DialTimeout = defaultDialTimeout
	}
	if config.TLSHandshakeTimeout <= 0 {
		config.TLSHandshakeTimeout = defaultTLSHandshake
	}
	if config.HeaderTimeout <= 0 {
		config.HeaderTimeout = defaultHeaderTimeout
	}
	if config.BodyTimeout <= 0 {
		config.BodyTimeout = defaultBodyTimeout
	}
}

func readAtMost(reader io.Reader, limit int64) ([]byte, error) {
	data, err := io.ReadAll(io.LimitReader(reader, limit+1))
	if err != nil {
		return nil, fmt.Errorf("read backend response: %w", err)
	}
	if int64(len(data)) > limit {
		return nil, fmt.Errorf("backend response exceeds %d bytes", limit)
	}
	return data, nil
}

func mediaTypeIs(value, expected string) bool {
	media, _, err := mime.ParseMediaType(value)
	return err == nil && strings.EqualFold(media, expected)
}
