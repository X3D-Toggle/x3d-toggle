package translation

import (
	"encoding/json"
	"fmt"
	"io"
	"strings"
	"unicode/utf8"
)

const (
	MutationCard        = "card"
	MutationButton      = "button"
	MutationProfile     = "profile"
	MutationProcessRule = "process_rule"
	MutationFloor       = "floor"
	MutationDryRun      = "dry_run"
	maxMutationID       = 64
	maxValue            = 128
)

// Mutation is a closed, enumerated API payload. It deliberately has no command,
// URL, executable, or filesystem fields.
type Mutation struct {
	Kind      string `json:"kind"`
	CardID    string `json:"card_id,omitempty"`
	ItemID    string `json:"item_id,omitempty"`
	ButtonID  string `json:"button_id,omitempty"`
	Value     string `json:"value,omitempty"`
	Enabled   *bool  `json:"enabled,omitempty"`
	Confirmed bool   `json:"confirmed,omitempty"`
	Action    string `json:"action,omitempty"`
	Name      string `json:"name,omitempty"`
	Process   string `json:"process,omitempty"`
	Route     string `json:"route,omitempty"`
	CPU       string `json:"cpu,omitempty"`
	Khz       int    `json:"khz,omitempty"`
	Target    string `json:"target,omitempty"`
}

type itemPolicy struct {
	requiresValue   bool
	requiresEnabled bool
	confirmation    bool
	allowSpace      bool
}

var allowedCardItems = map[string]map[string]itemPolicy{
	"quick-mode-switcher": actionItems("cache", "frequency", "dual", "default", "auto"),
	"system-profile": {
		"driver":      {requiresValue: true},
		"governor":    {requiresValue: true},
		"epp":         {requiresValue: true},
		"dynamic-epp": {requiresValue: true},
		"boost":       {requiresValue: true},
	},
	"load-hysteresis": valueItems(
		"start-stop", "bearing", "up-threshold", "down-threshold",
		"cooldown", "sample-window",
	),
	"network-settings": valueItems(
		"qdisc", "tcp-congestion", "buffer-preset", "fastopen",
		"slow-start-idle", "tcp-ecn", "5g-keepalive", "nic-coalescing",
		"rp-filter", "source-route",
	),
	"kernel-settings": valueItems(
		"sched-bore", "burst-penalty-offset", "burst-inheritance",
		"cfs-slice", "vm-max-map", "split-lock", "nmi-watchdog",
		"pcie-aspm", "cpu-dma-latency", "thp",
	),
	"irq-vectors": combinePolicies(
		valueItems("irq-enable", "irq-gpu", "irq-nvme", "irq-usb",
			"irq-nic", "irq-audio"),
		actionItems("irq-apply", "irq-reset"),
	),
	"irq-affinity-topology": valueItems(
		"affinity-level", "cache-mask", "frequency-mask",
	),
	"desktop-options": valueItems(
		"pin-desktop", "plasma-widget", "sni-enabled", "sni-style",
		"sni-theme-mode", "sni-badge", "sni-tooltip",
	),
	"journal-audits": {
		"debug-logging": {requiresValue: true},
		"journal-keep":  {requiresValue: true},
		"journal-size":  {requiresValue: true},
		"latency-timer": {requiresValue: true},
	},
	"process-policies": valueItems("default-policy", "global-mode", "no-irq"),
	"hardware-modes":   actionItems("mode-cache", "mode-cache-no-irq", "mode-frequency", "mode-dual", "mode-default", "mode-auto"),
	"service-behavior": valueItems(
		"polling-interval", "load-threshold", "irq-watch", "detection-level",
		"fallback-profile", "runtime-state", "ebpf",
	),
	"lifecycle-modes": combinePolicies(
		actionItems("wake", "suspend", "disable"),
		valueItems("advanced-options"),
	),
}

var allowedButtons = map[string]itemPolicy{
	"reset":              {confirmation: true},
	"advanced":           {requiresEnabled: true},
	"developer":          {requiresEnabled: true},
	"force-unsupported":  {requiresEnabled: true},
	"service-boot":       {requiresEnabled: true},
	"emergency-override": {confirmation: true},
}

// Decode reads one strict JSON object and rejects duplicate or unknown fields.
func Decode(reader io.Reader) (Mutation, error) {
	decoder := json.NewDecoder(reader)
	token, err := decoder.Token()
	if err != nil {
		return Mutation{}, fmt.Errorf("decode mutation: %w", err)
	}
	delimiter, ok := token.(json.Delim)
	if !ok || delimiter != '{' {
		return Mutation{}, fmt.Errorf("mutation must be a JSON object")
	}

	seen := make(map[string]struct{}, 16)
	var mutation Mutation
	for decoder.More() {
		token, err = decoder.Token()
		if err != nil {
			return Mutation{}, fmt.Errorf("decode mutation field: %w", err)
		}
		field, ok := token.(string)
		if !ok {
			return Mutation{}, fmt.Errorf("mutation field name is invalid")
		}
		if _, duplicate := seen[field]; duplicate {
			return Mutation{}, fmt.Errorf("mutation field %q is duplicated", field)
		}
		seen[field] = struct{}{}

		switch field {
		case "kind":
			err = decoder.Decode(&mutation.Kind)
		case "card_id":
			err = decoder.Decode(&mutation.CardID)
		case "item_id":
			err = decoder.Decode(&mutation.ItemID)
		case "button_id":
			err = decoder.Decode(&mutation.ButtonID)
		case "value":
			err = decoder.Decode(&mutation.Value)
		case "enabled":
			var enabled bool
			err = decoder.Decode(&enabled)
			mutation.Enabled = &enabled
		case "confirmed":
			err = decoder.Decode(&mutation.Confirmed)
		case "action":
			err = decoder.Decode(&mutation.Action)
		case "name":
			err = decoder.Decode(&mutation.Name)
		case "process":
			err = decoder.Decode(&mutation.Process)
		case "route":
			err = decoder.Decode(&mutation.Route)
		case "cpu":
			err = decoder.Decode(&mutation.CPU)
		case "khz":
			err = decoder.Decode(&mutation.Khz)
		case "target":
			err = decoder.Decode(&mutation.Target)
		default:
			return Mutation{}, fmt.Errorf("mutation field %q is not permitted", field)
		}
		if err != nil {
			return Mutation{}, fmt.Errorf("decode mutation field %q: %w", field, err)
		}
	}

	token, err = decoder.Token()
	if err != nil {
		return Mutation{}, fmt.Errorf("close mutation object: %w", err)
	}
	if delimiter, ok = token.(json.Delim); !ok || delimiter != '}' {
		return Mutation{}, fmt.Errorf("mutation object is invalid")
	}
	if token, err = decoder.Token(); err != io.EOF {
		if err == nil {
			return Mutation{}, fmt.Errorf("mutation has trailing data")
		}
		return Mutation{}, fmt.Errorf("decode mutation trailer: %w", err)
	}
	return mutation, mutation.Validate()
}

// Validate rejects fields and targets outside the fixed frontend vocabulary.
func (mutation Mutation) Validate() error {
	if !validID(mutation.Kind) {
		return fmt.Errorf("mutation kind is invalid")
	}
	switch mutation.Kind {
	case MutationCard:
		if mutation.CardID == "" || mutation.ItemID == "" || mutation.ButtonID != "" ||
			mutation.Action != "" || mutation.Name != "" ||
			mutation.Process != "" || mutation.Route != "" ||
			mutation.CPU != "" || mutation.Khz != 0 || mutation.Target != "" {
			return fmt.Errorf("card mutation fields are invalid")
		}
		items, allowed := allowedCardItems[mutation.CardID]
		if !allowed {
			return fmt.Errorf("card ID is not permitted")
		}
		policy, allowed := items[mutation.ItemID]
		if !allowed {
			return fmt.Errorf("card item ID is not permitted")
		}
		if mutation.CardID == "network-settings" &&
			mutation.ItemID == "buffer-preset" &&
			mutation.Value == "custom" {
			return fmt.Errorf("custom is policy state, not a preset mutation")
		}
		return validatePolicy(mutation.Value, mutation.Enabled,
			mutation.Confirmed, policy)
	case MutationButton:
		if mutation.ButtonID == "" || mutation.CardID != "" || mutation.ItemID != "" ||
			mutation.Action != "" || mutation.Name != "" ||
			mutation.Process != "" || mutation.Route != "" ||
			mutation.CPU != "" || mutation.Khz != 0 || mutation.Target != "" {
			return fmt.Errorf("button mutation fields are invalid")
		}
		policy, allowed := allowedButtons[mutation.ButtonID]
		if !allowed {
			return fmt.Errorf("button ID is not permitted")
		}
		return validatePolicy(mutation.Value, mutation.Enabled, mutation.Confirmed, policy)
	case MutationProfile:
		if mutation.CardID != "" || mutation.ItemID != "" ||
			mutation.ButtonID != "" || mutation.Value != "" ||
			mutation.Enabled != nil || mutation.Confirmed ||
			mutation.Process != "" || mutation.Route != "" ||
			mutation.CPU != "" || mutation.Khz != 0 || mutation.Target != "" {
			return fmt.Errorf("profile mutation fields are invalid")
		}
		switch mutation.Action {
		case "purge":
			if mutation.Name != "" {
				return fmt.Errorf("profile purge does not accept a name")
			}
		case "save", "load", "delete", "overwrite", "backup":
			if !validProfileName(mutation.Name) {
				return fmt.Errorf("profile name is invalid")
			}
		default:
			return fmt.Errorf("profile action is not permitted")
		}
		return nil
	case MutationProcessRule:
		if mutation.CardID != "" || mutation.ItemID != "" ||
			mutation.ButtonID != "" || mutation.Value != "" ||
			mutation.Enabled != nil || mutation.Confirmed ||
			mutation.Name != "" || mutation.CPU != "" || mutation.Khz != 0 ||
			mutation.Target != "" || !validProcessName(mutation.Process) {
			return fmt.Errorf("process-rule mutation fields are invalid")
		}
		switch mutation.Action {
		case "add":
			if mutation.Route != "cache" && mutation.Route != "frequency" {
				return fmt.Errorf("process-rule route is invalid")
			}
		case "remove":
			if mutation.Route != "" {
				return fmt.Errorf("process-rule removal does not accept a route")
			}
		default:
			return fmt.Errorf("process-rule action is not permitted")
		}
		return nil
	case MutationFloor:
		if mutation.CardID != "" || mutation.ItemID != "" ||
			mutation.ButtonID != "" || mutation.Value != "" ||
			mutation.Enabled != nil || mutation.Confirmed ||
			mutation.Action != "" || mutation.Name != "" ||
			mutation.Process != "" || mutation.Route != "" ||
			mutation.Target != "" || !validCPU(mutation.CPU) ||
			mutation.Khz < 1 || mutation.Khz > 10_000_000 {
			return fmt.Errorf("floor mutation fields are invalid")
		}
		return nil
	case MutationDryRun:
		if mutation.CardID != "" || mutation.ItemID != "" ||
			mutation.ButtonID != "" || mutation.Value != "" ||
			mutation.Enabled != nil || mutation.Confirmed ||
			mutation.Action != "" || mutation.Name != "" ||
			mutation.Process != "" || mutation.Route != "" ||
			mutation.CPU != "" || mutation.Khz != 0 ||
			!validDryRunTarget(mutation.Target) {
			return fmt.Errorf("dry-run mutation fields are invalid")
		}
		return nil
	default:
		return fmt.Errorf("mutation kind is not permitted")
	}
}

func validatePolicy(value string, enabled *bool, confirmed bool, policy itemPolicy) error {
	if policy.confirmation && !confirmed {
		return fmt.Errorf("dangerous mutation requires confirmation")
	}
	if !policy.confirmation && confirmed {
		return fmt.Errorf("confirmation is not permitted for this target")
	}
	if policy.requiresValue {
		if enabled != nil {
			return fmt.Errorf("enabled is not permitted for this target")
		}
		if value == "" {
			return fmt.Errorf("mutation value is required")
		}
		if len(value) > maxValue || !utf8.ValidString(value) {
			return fmt.Errorf("mutation value is invalid")
		}
		for _, char := range value {
			if !(char >= 'a' && char <= 'z') &&
				!(char >= 'A' && char <= 'Z') &&
				!(char >= '0' && char <= '9') &&
				!(policy.allowSpace && char == ' ') &&
				!strings.ContainsRune("-_.:,+%", char) {
				return fmt.Errorf("mutation value contains a forbidden character")
			}
		}
		return nil
	}
	if value != "" {
		return fmt.Errorf("this mutation does not accept a value")
	}
	if policy.requiresEnabled {
		if enabled == nil {
			return fmt.Errorf("mutation enabled flag is required")
		}
		return nil
	}
	if enabled != nil {
		return fmt.Errorf("enabled is not permitted for this target")
	}
	return nil
}

func validID(value string) bool {
	return value != "" && len(value) <= maxMutationID && utf8.ValidString(value)
}

func validProfileName(value string) bool {
	if value == "" || len(value) >= 64 || !isNameInitial(value[0]) {
		return false
	}
	for index := 1; index < len(value); index++ {
		if !isNameInitial(value[index]) && value[index] != '.' &&
			value[index] != '_' && value[index] != '-' {
			return false
		}
	}
	return true
}

func isNameInitial(value byte) bool {
	return value >= 'a' && value <= 'z' ||
		value >= 'A' && value <= 'Z' ||
		value >= '0' && value <= '9'
}

func validProcessName(value string) bool {
	if value == "" || len(value) >= 96 {
		return false
	}
	for index := 0; index < len(value); index++ {
		char := value[index]
		if !isNameInitial(char) && char != '.' && char != '_' && char != '-' {
			return false
		}
	}
	return true
}

func validCPU(value string) bool {
	if value == "all" {
		return true
	}
	if value == "" || len(value) > 4 {
		return false
	}
	number := 0
	for index := range value {
		char := value[index]
		if char < '0' || char > '9' {
			return false
		}
		number = number*10 + int(char-'0')
	}
	return number >= 0 && number <= 2047
}

func validDryRunTarget(value string) bool {
	switch value {
	case "NET_APPLY_PRESET stock", "NET_APPLY_PRESET balanced",
		"NET_APPLY_PRESET throughput", "SET_DYNAMIC_EPP 0",
		"SET_DYNAMIC_EPP 1", "SET_DMA_LATENCY 0", "SET_DMA_LATENCY 1",
		"UNIT_BOOT_ENABLE 0", "UNIT_BOOT_ENABLE 1", "mode cache",
		"mode frequency", "mode dual", "mode reset", "PROFILE load",
		"PROC_RULE apply", "EMERGENCY OVERRIDE":
		return true
	default:
		return false
	}
}

func actionItems(items ...string) map[string]itemPolicy {
	result := make(map[string]itemPolicy, len(items))
	for _, item := range items {
		result[item] = itemPolicy{}
	}
	return result
}

func valueItems(items ...string) map[string]itemPolicy {
	result := make(map[string]itemPolicy, len(items))
	for _, item := range items {
		result[item] = itemPolicy{requiresValue: true}
	}
	return result
}

func combinePolicies(policies ...map[string]itemPolicy) map[string]itemPolicy {
	size := 0
	for _, policy := range policies {
		size += len(policy)
	}
	result := make(map[string]itemPolicy, size)
	for _, policy := range policies {
		for item, definition := range policy {
			result[item] = definition
		}
	}
	return result
}
