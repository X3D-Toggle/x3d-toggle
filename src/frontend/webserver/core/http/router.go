package http

import (
	"context"
	"crypto/sha256"
	"crypto/subtle"
	"fmt"
	"io"
	"net"
	stdhttp "net/http"
	"net/url"
	"strconv"
	"strings"
	"time"

	"github.com/pyrotiger/x3d-toggle/webserver/core"
	"github.com/pyrotiger/x3d-toggle/webserver/core/translation"
	"github.com/pyrotiger/x3d-toggle/webserver/web"
)

const (
	defaultHost          = "127.0.0.1:9371"
	defaultRequestBody   = 8 << 10
	defaultStateTimeout  = 4 * time.Second
	defaultMutateTimeout = 5 * time.Second
	defaultSSETimeout    = 15 * time.Second
	maxStateResult       = 128 << 10
	maxMutationResult    = 32 << 10
	maxAuthorization     = 4 << 10
)

// Backend is the narrow translation surface exposed to the router.
type Backend interface {
	State(context.Context) ([]byte, error)
	Events(context.Context) (io.ReadCloser, error)
	Mutate(context.Context, translation.Mutation) ([]byte, error)
}

// Config controls the router's closed API and resource ceilings.
type Config struct {
	Backend Backend
	Token   []byte

	AllowedHost string

	RequestBodyLimit int64
	StateTimeout     time.Duration
	MutationTimeout  time.Duration
	SSETimeout       time.Duration
}

// Router serves only the embedded UI and three fixed API routes.
type Router struct {
	backend          Backend
	credentialHash   [sha256.Size]byte
	allowedHost      string
	allowedOrigin    string
	requestBodyLimit int64
	stateTimeout     time.Duration
	mutationTimeout  time.Duration
	sseTimeout       time.Duration
	indexHTML        []byte
	stylesheet       []byte
	javascript       []byte
	designTokens     []byte
}

// NewRouter creates a strict HTTPS request handler.
func NewRouter(config Config) (*Router, error) {
	if config.Backend == nil {
		return nil, fmt.Errorf("backend is required")
	}
	if len(config.Token) == 0 {
		return nil, fmt.Errorf("bearer token is required")
	}
	if config.AllowedHost == "" {
		config.AllowedHost = defaultHost
	}
	host, err := canonicalHost(config.AllowedHost)
	if err != nil {
		return nil, err
	}

	indexHTML, err := web.Read("index.html")
	if err != nil {
		return nil, fmt.Errorf("embed index: %w", err)
	}
	stylesheet, err := web.Read("app.css")
	if err != nil {
		return nil, fmt.Errorf("embed stylesheet: %w", err)
	}
	javascript, err := web.Read("app.js")
	if err != nil {
		return nil, fmt.Errorf("embed javascript: %w", err)
	}
	if !core.XUITokensValid() {
		return nil, fmt.Errorf("embedded XUI tokens are invalid")
	}

	if config.RequestBodyLimit <= 0 {
		config.RequestBodyLimit = defaultRequestBody
	}
	if config.StateTimeout <= 0 {
		config.StateTimeout = defaultStateTimeout
	}
	if config.MutationTimeout <= 0 {
		config.MutationTimeout = defaultMutateTimeout
	}
	if config.SSETimeout <= 0 {
		config.SSETimeout = defaultSSETimeout
	}

	return &Router{
		backend:          config.Backend,
		credentialHash:   sha256.Sum256(config.Token),
		allowedHost:      host,
		allowedOrigin:    "https://" + host,
		requestBodyLimit: config.RequestBodyLimit,
		stateTimeout:     config.StateTimeout,
		mutationTimeout:  config.MutationTimeout,
		sseTimeout:       config.SSETimeout,
		indexHTML:        indexHTML,
		stylesheet:       stylesheet,
		javascript:       javascript,
		designTokens:     core.XUITokens(),
	}, nil
}

// ServeHTTP enforces transport, request, and authentication policy before
// dispatching to one of the fixed routes.
func (router *Router) ServeHTTP(writer stdhttp.ResponseWriter, request *stdhttp.Request) {
	setSecurityHeaders(writer)

	if request.TLS == nil {
		writeError(writer, stdhttp.StatusBadRequest, "https_required")
		return
	}
	if canonicalRequestHost(request.Host) != router.allowedHost {
		writeError(writer, stdhttp.StatusMisdirectedRequest, "host_not_allowed")
		return
	}
	if request.URL.RawQuery != "" || request.URL.ForceQuery {
		writeError(writer, stdhttp.StatusBadRequest, "query_not_permitted")
		return
	}
	if !router.validOrigin(request) {
		writeError(writer, stdhttp.StatusForbidden, "origin_not_allowed")
		return
	}

	switch request.URL.Path {
	case "/", "/index.html":
		router.serveAsset(writer, request, "index")
	case "/app.css":
		router.serveAsset(writer, request, "stylesheet")
	case "/app.js":
		router.serveAsset(writer, request, "javascript")
	case "/xui.json":
		router.serveAsset(writer, request, "tokens")
	case translation.StatePath:
		router.serveAPI(writer, request, router.serveState)
	case translation.MutationPath:
		router.serveAPI(writer, request, router.serveMutation)
	case translation.EventsPath:
		router.serveAPI(writer, request, router.serveEvents)
	default:
		writeError(writer, stdhttp.StatusNotFound, "not_found")
	}
}

func (router *Router) serveAPI(
	writer stdhttp.ResponseWriter,
	request *stdhttp.Request,
	handler func(stdhttp.ResponseWriter, *stdhttp.Request),
) {
	if !router.authorized(request) {
		writer.Header().Set("WWW-Authenticate", "Bearer")
		writeError(writer, stdhttp.StatusUnauthorized, "authentication_required")
		return
	}
	handler(writer, request)
}

func (router *Router) validOrigin(request *stdhttp.Request) bool {
	values := request.Header.Values("Origin")
	if len(values) > 1 {
		return false
	}
	origin := request.Header.Get("Origin")
	unsafe := request.Method != stdhttp.MethodGet && request.Method != stdhttp.MethodHead
	if origin == "" {
		return !unsafe
	}

	parsed, err := url.Parse(origin)
	if err != nil || parsed.Scheme != "https" || parsed.User != nil ||
		parsed.RawQuery != "" || parsed.Fragment != "" || parsed.Opaque != "" ||
		(parsed.Path != "" && parsed.Path != "/") {
		return false
	}
	if parsed.Path == "/" {
		return false
	}
	return canonicalRequestHost(parsed.Host) == router.allowedHost && origin == router.allowedOrigin
}

func (router *Router) authorized(request *stdhttp.Request) bool {
	values := request.Header.Values("Authorization")
	if len(values) != 1 || len(values[0]) > maxAuthorization {
		return false
	}
	const prefix = "Bearer "
	header := values[0]
	if !strings.HasPrefix(header, prefix) || len(header) == len(prefix) {
		return false
	}
	presented := sha256.Sum256([]byte(header[len(prefix):]))
	return subtle.ConstantTimeCompare(presented[:], router.credentialHash[:]) == 1
}

func canonicalHost(raw string) (string, error) {
	parsed, err := url.Parse("https://" + raw)
	if err != nil || parsed.Host == "" || parsed.User != nil || parsed.Path != "" ||
		parsed.RawQuery != "" || parsed.Fragment != "" || parsed.Opaque != "" {
		return "", fmt.Errorf("allowed host is invalid")
	}
	host, port, err := net.SplitHostPort(parsed.Host)
	if err != nil || host == "" || port == "" {
		return "", fmt.Errorf("allowed host must include a host and port")
	}
	number, err := strconv.Atoi(port)
	if err != nil || number < 1 || number > 65535 {
		return "", fmt.Errorf("allowed host port is invalid")
	}
	return strings.ToLower(parsed.Host), nil
}

func canonicalRequestHost(raw string) string {
	host, err := canonicalHost(raw)
	if err != nil {
		return ""
	}
	return host
}

func setSecurityHeaders(writer stdhttp.ResponseWriter) {
	headers := writer.Header()
	headers.Set("Cache-Control", "no-store")
	headers.Set("Content-Security-Policy", "default-src 'none'; script-src 'self'; style-src 'self'; connect-src 'self'; img-src 'self' data:; font-src 'self'; base-uri 'none'; form-action 'self'; frame-ancestors 'none'")
	headers.Set("Cross-Origin-Resource-Policy", "same-origin")
	headers.Set("Permissions-Policy", "camera=(), microphone=(), geolocation=(), payment=(), usb=()")
	headers.Set("Referrer-Policy", "no-referrer")
	headers.Set("X-Content-Type-Options", "nosniff")
	headers.Set("X-Frame-Options", "DENY")
}
