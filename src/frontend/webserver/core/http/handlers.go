package http

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"mime"
	stdhttp "net/http"
	"strings"

	"github.com/pyrotiger/x3d-toggle/webserver/core/translation"
)

type apiError struct {
	Error string `json:"error"`
	Retry *bool  `json:"retry,omitempty"`
}

func (router *Router) serveAsset(
	writer stdhttp.ResponseWriter,
	request *stdhttp.Request,
	asset string,
) {
	if request.Method != stdhttp.MethodGet && request.Method != stdhttp.MethodHead {
		writer.Header().Set("Allow", "GET, HEAD")
		writeError(writer, stdhttp.StatusMethodNotAllowed, "method_not_allowed")
		return
	}

	var contentType string
	var body []byte
	switch asset {
	case "index":
		contentType = "text/html; charset=utf-8"
		body = router.indexHTML
	case "stylesheet":
		contentType = "text/css; charset=utf-8"
		body = router.stylesheet
	case "javascript":
		contentType = "text/javascript; charset=utf-8"
		body = router.javascript
	case "tokens":
		contentType = "application/json; charset=utf-8"
		body = router.designTokens
	default:
		writeError(writer, stdhttp.StatusNotFound, "not_found")
		return
	}

	writer.Header().Set("Content-Type", contentType)
	writer.Header().Set("Content-Length", fmt.Sprint(len(body)))
	writer.WriteHeader(stdhttp.StatusOK)
	if request.Method != stdhttp.MethodHead {
		_, _ = writer.Write(body)
	}
}

func (router *Router) serveState(writer stdhttp.ResponseWriter, request *stdhttp.Request) {
	if request.Method != stdhttp.MethodGet {
		writer.Header().Set("Allow", "GET")
		writeError(writer, stdhttp.StatusMethodNotAllowed, "method_not_allowed")
		return
	}

	ctx, cancel := context.WithTimeout(request.Context(), router.stateTimeout)
	defer cancel()
	state, err := router.backend.State(ctx)
	if err != nil {
		writeError(writer, stdhttp.StatusBadGateway, "backend_unavailable")
		return
	}
	if len(state) > maxStateResult || !json.Valid(state) {
		writeError(writer, stdhttp.StatusBadGateway, "invalid_backend_response")
		return
	}
	writer.Header().Set("Content-Type", "application/json; charset=utf-8")
	writer.WriteHeader(stdhttp.StatusOK)
	_, _ = writer.Write(state)
}

func (router *Router) serveMutation(writer stdhttp.ResponseWriter, request *stdhttp.Request) {
	if request.Method != stdhttp.MethodPost {
		writer.Header().Set("Allow", "POST")
		writeError(writer, stdhttp.StatusMethodNotAllowed, "method_not_allowed")
		return
	}
	if request.Header.Get("Content-Encoding") != "" {
		writeError(writer, stdhttp.StatusUnsupportedMediaType, "encoded_body_not_allowed")
		return
	}
	mediaType, parameters, err := mime.ParseMediaType(request.Header.Get("Content-Type"))
	if err != nil || !strings.EqualFold(mediaType, "application/json") {
		writeError(writer, stdhttp.StatusUnsupportedMediaType, "json_content_type_required")
		return
	}
	for key, value := range parameters {
		if !strings.EqualFold(key, "charset") || !strings.EqualFold(value, "utf-8") {
			writeError(writer, stdhttp.StatusUnsupportedMediaType, "json_content_type_required")
			return
		}
	}
	if request.ContentLength > router.requestBodyLimit {
		writeError(writer, stdhttp.StatusRequestEntityTooLarge, "body_too_large")
		return
	}

	request.Body = stdhttp.MaxBytesReader(writer, request.Body, router.requestBodyLimit)
	mutation, err := translation.Decode(request.Body)
	if err != nil {
		var maxBytes *stdhttp.MaxBytesError
		if errors.As(err, &maxBytes) {
			writeError(writer, stdhttp.StatusRequestEntityTooLarge, "body_too_large")
			return
		}
		writeError(writer, stdhttp.StatusUnprocessableEntity, "mutation_not_permitted")
		return
	}

	ctx, cancel := context.WithTimeout(request.Context(), router.mutationTimeout)
	defer cancel()
	result, err := router.backend.Mutate(ctx, mutation)
	if err != nil {
		var statusError *translation.BackendStatusError
		switch {
		case errors.As(err, &statusError):
			writeError(writer, stdhttp.StatusBadGateway, "mutation_rejected")
		case translation.IsOutcomeUncertain(err):
			noRetry := false
			writeJSON(writer, stdhttp.StatusBadGateway, apiError{
				Error: "mutation_outcome_uncertain",
				Retry: &noRetry,
			})
		default:
			noRetry := false
			writeJSON(writer, stdhttp.StatusBadGateway, apiError{
				Error: "mutation_outcome_uncertain",
				Retry: &noRetry,
			})
		}
		return
	}
	if len(result) > maxMutationResult || !json.Valid(result) {
		noRetry := false
		writeJSON(writer, stdhttp.StatusBadGateway, apiError{
			Error: "mutation_outcome_uncertain",
			Retry: &noRetry,
		})
		return
	}
	writer.Header().Set("Content-Type", "application/json; charset=utf-8")
	writer.WriteHeader(stdhttp.StatusOK)
	_, _ = writer.Write(result)
}

func writeError(writer stdhttp.ResponseWriter, status int, code string) {
	writeJSON(writer, status, apiError{Error: code})
}

func writeJSON(writer stdhttp.ResponseWriter, status int, value any) {
	writer.Header().Set("Content-Type", "application/json; charset=utf-8")
	writer.WriteHeader(status)
	_ = json.NewEncoder(writer).Encode(value)
}
