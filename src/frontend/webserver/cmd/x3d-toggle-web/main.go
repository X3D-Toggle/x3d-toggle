package main

import (
	"context"
	"crypto/tls"
	"errors"
	"flag"
	"fmt"
	"log"
	"net"
	"net/http"
	"os"
	"os/signal"
	"strings"
	"syscall"
	"time"

	"github.com/pyrotiger/x3d-toggle/webserver/core"
	corehttp "github.com/pyrotiger/x3d-toggle/webserver/core/http"
	"github.com/pyrotiger/x3d-toggle/webserver/core/translation"
)

const (
	defaultListenAddress = "127.0.0.1:9371"
	shutdownTimeout      = 5 * time.Second
)

type applicationConfig struct {
	listen            string
	publicHost        string
	tlsCertFile       string
	tlsKeyFile        string
	tokenFile         string
	backendTokenFile  string
	backendURL        string
	backendCAFile     string
	backendPinnedCert string
}

func main() {
	if len(os.Args) == 2 && os.Args[1] == "--version" {
		fmt.Println("2.2.0")
		return
	}
	logger := log.New(os.Stderr, "x3d-toggle-web: ", log.LstdFlags)
	if err := run(context.Background(), os.Args[1:], logger); err != nil {
		logger.Printf("startup or runtime failure: %v", err)
		os.Exit(1)
	}
}

func run(parent context.Context, arguments []string, logger *log.Logger) error {
	config, err := parseFlags(arguments)
	if errors.Is(err, flag.ErrHelp) {
		return nil
	}
	if err != nil {
		return err
	}

	token, err := core.LoadBearerToken(config.tokenFile)
	if err != nil {
		return fmt.Errorf("load UI bearer credential: %w", err)
	}
	backendTokenFile := config.backendTokenFile
	backendToken := token
	if backendTokenFile != "" {
		backendToken, err = core.LoadBearerToken(backendTokenFile)
		if err != nil {
			return fmt.Errorf("load backend bearer credential: %w", err)
		}
	}

	backend, err := translation.New(translation.Config{
		BaseURL:           config.backendURL,
		BearerToken:       backendToken,
		CACertificateFile: config.backendCAFile,
		PinnedCertFile:    config.backendPinnedCert,
	})
	if err != nil {
		return fmt.Errorf("configure backend translation: %w", err)
	}
	router, err := corehttp.NewRouter(corehttp.Config{
		Backend:     backend,
		Token:       token,
		AllowedHost: config.publicHost,
	})
	if err != nil {
		return fmt.Errorf("configure HTTPS router: %w", err)
	}

	certificate, err := tls.LoadX509KeyPair(config.tlsCertFile, config.tlsKeyFile)
	if err != nil {
		return fmt.Errorf("load UI TLS key pair: %w", err)
	}
	tlsConfig := &tls.Config{
		MinVersion:   tls.VersionTLS12,
		Certificates: []tls.Certificate{certificate},
		NextProtos:   []string{"http/1.1"},
	}

	server := &http.Server{
		Addr:              config.listen,
		Handler:           router,
		ReadHeaderTimeout: 3 * time.Second,
		ReadTimeout:       8 * time.Second,
		WriteTimeout:      20 * time.Second,
		IdleTimeout:       20 * time.Second,
		MaxHeaderBytes:    8 << 10,
		TLSConfig:         tlsConfig,
	}
	listener, err := net.Listen("tcp", config.listen)
	if err != nil {
		return fmt.Errorf("listen on configured address: %w", err)
	}
	tlsListener := tls.NewListener(listener, tlsConfig)

	ctx, stop := signal.NotifyContext(parent, syscall.SIGINT, syscall.SIGTERM)
	defer stop()
	serveResult := make(chan error, 1)
	go func() {
		serveResult <- server.Serve(tlsListener)
	}()

	logger.Printf("serving HTTPS on %s", config.publicHost)
	select {
	case err := <-serveResult:
		if errors.Is(err, http.ErrServerClosed) {
			return nil
		}
		return fmt.Errorf("serve HTTPS: %w", err)
	case <-ctx.Done():
		shutdownCtx, cancel := context.WithTimeout(context.Background(), shutdownTimeout)
		defer cancel()
		if err := server.Shutdown(shutdownCtx); err != nil {
			_ = server.Close()
			return fmt.Errorf("graceful shutdown: %w", err)
		}
		err := <-serveResult
		if err != nil && !errors.Is(err, http.ErrServerClosed) {
			return fmt.Errorf("serve HTTPS after shutdown: %w", err)
		}
		return nil
	}
}

func parseFlags(arguments []string) (applicationConfig, error) {
	var config applicationConfig
	flags := flag.NewFlagSet("x3d-toggle-web", flag.ContinueOnError)
	flags.SetOutput(os.Stderr)
	flags.StringVar(&config.listen, "listen", environmentDefault("X3D_WEB_LISTEN", defaultListenAddress), "loopback HTTPS listen address")
	flags.StringVar(&config.publicHost, "public-host", os.Getenv("X3D_WEB_PUBLIC_HOST"), "Host header accepted by this service")
	flags.StringVar(&config.tlsCertFile, "tls-cert", os.Getenv("X3D_WEB_TLS_CERT"), "server TLS certificate file")
	flags.StringVar(&config.tlsKeyFile, "tls-key", os.Getenv("X3D_WEB_TLS_KEY"), "server TLS private key file")
	flags.StringVar(&config.tokenFile, "token-file", os.Getenv("X3D_WEB_TOKEN_FILE"), "UI bearer capability file")
	flags.StringVar(&config.backendTokenFile, "backend-token-file", os.Getenv("X3D_WEB_BACKEND_TOKEN_FILE"), "optional distinct backend capability file")
	flags.StringVar(&config.backendURL, "backend-url", os.Getenv("X3D_WEB_BACKEND_URL"), "embedded backend origin")
	flags.StringVar(&config.backendCAFile, "backend-ca", os.Getenv("X3D_WEB_BACKEND_CA"), "backend CA PEM file")
	flags.StringVar(&config.backendPinnedCert, "backend-cert-pin", os.Getenv("X3D_WEB_BACKEND_CERT_PIN"), "single backend certificate PEM pin")
	if err := flags.Parse(arguments); err != nil {
		return applicationConfig{}, err
	}
	if flags.NArg() != 0 {
		return applicationConfig{}, fmt.Errorf("positional arguments are not permitted")
	}

	host, _, err := net.SplitHostPort(config.listen)
	if err != nil || host == "" {
		return applicationConfig{}, fmt.Errorf("listen address must include a host and port")
	}
	if config.publicHost == "" {
		if !isLoopbackName(host) {
			return applicationConfig{}, fmt.Errorf("non-loopback binding requires an explicit public host")
		}
		config.publicHost = config.listen
	}
	if config.tlsCertFile == "" || config.tlsKeyFile == "" {
		return applicationConfig{}, fmt.Errorf("both TLS certificate and key files are required")
	}
	if config.tokenFile == "" {
		return applicationConfig{}, fmt.Errorf("UI bearer token file is required")
	}
	if config.backendURL == "" {
		return applicationConfig{}, fmt.Errorf("backend HTTPS origin is required")
	}
	trustSources := 0
	if config.backendCAFile != "" {
		trustSources++
	}
	if config.backendPinnedCert != "" {
		trustSources++
	}
	if trustSources != 1 {
		return applicationConfig{}, fmt.Errorf("exactly one backend CA or certificate pin is required")
	}
	return config, nil
}

func environmentDefault(name, fallback string) string {
	if value := os.Getenv(name); value != "" {
		return value
	}
	return fallback
}

func isLoopbackName(host string) bool {
	if strings.EqualFold(host, "localhost") {
		return true
	}
	address := net.ParseIP(strings.Trim(host, "[]"))
	return address != nil && address.IsLoopback()
}
