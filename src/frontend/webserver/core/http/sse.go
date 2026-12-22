package http

import (
	"bufio"
	"context"
	stdhttp "net/http"
)

const (
	maxSSELine  = 8 << 10
	maxSSEBytes = 256 << 10
	maxSSEvents = 512
)

func (router *Router) serveEvents(writer stdhttp.ResponseWriter, request *stdhttp.Request) {
	if request.Method != stdhttp.MethodGet {
		writer.Header().Set("Allow", "GET")
		writeError(writer, stdhttp.StatusMethodNotAllowed, "method_not_allowed")
		return
	}

	ctx, cancel := context.WithTimeout(request.Context(), router.sseTimeout)
	defer cancel()
	stream, err := router.backend.Events(ctx)
	if err != nil {
		writeError(writer, stdhttp.StatusBadGateway, "backend_unavailable")
		return
	}
	defer stream.Close()
	stopClose := context.AfterFunc(ctx, func() {
		_ = stream.Close()
	})
	defer stopClose()

	writer.Header().Set("Content-Type", "text/event-stream; charset=utf-8")
	writer.Header().Set("Cache-Control", "no-cache, no-store")
	writer.Header().Set("X-Accel-Buffering", "no")
	writer.WriteHeader(stdhttp.StatusOK)

	controller := stdhttp.NewResponseController(writer)
	_ = controller.Flush()
	scanner := bufio.NewScanner(stream)
	scanner.Buffer(make([]byte, 1024), maxSSELine)
	bytesWritten := 0
	eventsWritten := 0
	for scanner.Scan() {
		line := scanner.Bytes()
		next := bytesWritten + len(line) + 1
		if next > maxSSEBytes {
			return
		}
		for _, char := range line {
			if char == 0 {
				return
			}
		}
		if len(line) == 0 {
			eventsWritten++
			if eventsWritten > maxSSEvents {
				return
			}
		}
		if _, err := writer.Write(line); err != nil {
			return
		}
		if _, err := writer.Write([]byte{'\n'}); err != nil {
			return
		}
		bytesWritten = next
		if len(line) == 0 {
			_ = controller.Flush()
		}
	}
}
