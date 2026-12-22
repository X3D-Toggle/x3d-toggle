package translation

import (
	"reflect"
	"strings"
	"testing"
)

func TestDecodeMutationAllowlist(t *testing.T) {
	tests := []struct {
		name string
		json string
		want Mutation
	}{
		{
			name: "quick mode action",
			json: `{"kind":"card","card_id":"quick-mode-switcher","item_id":"cache"}`,
			want: Mutation{Kind: MutationCard, CardID: "quick-mode-switcher", ItemID: "cache"},
		},
		{
			name: "bounded value",
			json: `{"kind":"card","card_id":"system-profile","item_id":"epp","value":"balance_power"}`,
			want: Mutation{Kind: MutationCard, CardID: "system-profile", ItemID: "epp", Value: "balance_power"},
		},
		{
			name: "confirmed button",
			json: `{"kind":"button","button_id":"reset","confirmed":true}`,
			want: Mutation{Kind: MutationButton, ButtonID: "reset", Confirmed: true},
		},
		{
			name: "toggle button",
			json: `{"kind":"button","button_id":"advanced","enabled":true}`,
			want: func() Mutation {
				enabled := true
				return Mutation{
					Kind: MutationButton, ButtonID: "advanced", Enabled: &enabled,
				}
			}(),
		},
		{
			name: "phase nine floor command",
			json: `{"kind":"floor","cpu":"all","khz":3000000}`,
			want: Mutation{Kind: MutationFloor, CPU: "all", Khz: 3000000},
		},
		{
			name: "structured profile",
			json: `{"kind":"profile","action":"save","name":"balanced-game"}`,
			want: Mutation{Kind: MutationProfile, Action: "save", Name: "balanced-game"},
		},
		{
			name: "structured process rule",
			json: `{"kind":"process_rule","action":"add","process":"game.exe","route":"frequency"}`,
			want: Mutation{Kind: MutationProcessRule, Action: "add", Process: "game.exe", Route: "frequency"},
		},
		{
			name: "structured dry run",
			json: `{"kind":"dry_run","target":"mode dual"}`,
			want: Mutation{Kind: MutationDryRun, Target: "mode dual"},
		},
		{
			name: "phase nine desktop policy",
			json: `{"kind":"card","card_id":"desktop-options","item_id":"sni-enabled","value":"1"}`,
			want: Mutation{Kind: MutationCard, CardID: "desktop-options", ItemID: "sni-enabled", Value: "1"},
		},
		{
			name: "service boot toggle",
			json: `{"kind":"button","button_id":"service-boot","enabled":true}`,
			want: func() Mutation {
				enabled := true
				return Mutation{Kind: MutationButton, ButtonID: "service-boot", Enabled: &enabled}
			}(),
		},
	}

	for _, test := range tests {
		t.Run(test.name, func(t *testing.T) {
			got, err := Decode(strings.NewReader(test.json))
			if err != nil {
				t.Fatalf("Decode() error = %v", err)
			}
			if !reflect.DeepEqual(got, test.want) {
				t.Fatalf("Decode() = %#v, want %#v", got, test.want)
			}
		})
	}
}

func TestDecodeMutationRejectsOpenEndedPayloads(t *testing.T) {
	tests := []struct {
		name string
		json string
	}{
		{"non-object", `[]`},
		{"unknown field", `{"kind":"card","card_id":"quick-mode-switcher","item_id":"cache","command":"SET_MODE cache"}`},
		{"duplicate field", `{"kind":"card","kind":"card","card_id":"quick-mode-switcher","item_id":"cache"}`},
		{"trailing object", `{"kind":"button","button_id":"reset","confirmed":true}{}`},
		{"arbitrary card", `{"kind":"card","card_id":"custom","item_id":"run"}`},
		{"arbitrary item", `{"kind":"card","card_id":"quick-mode-switcher","item_id":"arbitrary"}`},
		{"arbitrary button", `{"kind":"button","button_id":"shell"}`},
		{"missing value", `{"kind":"card","card_id":"system-profile","item_id":"epp"}`},
		{"unexpected value", `{"kind":"card","card_id":"quick-mode-switcher","item_id":"cache","value":"1"}`},
		{"unsafe value", `{"kind":"card","card_id":"system-profile","item_id":"epp","value":"power;id"}`},
		{"danger without confirmation", `{"kind":"button","button_id":"reset"}`},
		{"confirmation on safe target", `{"kind":"card","card_id":"quick-mode-switcher","item_id":"cache","confirmed":true}`},
		{"wrong shape", `{"kind":"button","card_id":"quick-mode-switcher","button_id":"reset","confirmed":true}`},
		{"too large value", `{"kind":"card","card_id":"system-profile","item_id":"epp","value":"` + strings.Repeat("a", maxValue+1) + `"}`},
	}

	for _, test := range tests {
		t.Run(test.name, func(t *testing.T) {
			if _, err := Decode(strings.NewReader(test.json)); err == nil {
				t.Fatal("Decode() accepted an unsafe mutation")
			}
		})
	}
}

func TestMutationValidateRejectsTargetsOutsidePhaseNine(t *testing.T) {
	guesses := []Mutation{
		{Kind: MutationCard, CardID: "aod-controls", ItemID: "ppt", Value: "50"},
		{Kind: MutationCard, CardID: "desktop-options", ItemID: "configure-widgets"},
		{Kind: MutationCard, CardID: "network-settings", ItemID: "server-address", Value: "0.0.0.0"},
		{Kind: MutationCard, CardID: "system-profile", ItemID: "floor-frequency", Value: "all 3000000"},
		{Kind: MutationProfile, Action: "load", Name: "../escape"},
		{Kind: MutationProcessRule, Action: "add", Process: "game", Route: "cache /bin/sh"},
		{Kind: MutationFloor, CPU: "../0", Khz: 3000000},
		{Kind: MutationDryRun, Target: "/bin/sh -c id"},
		{Kind: MutationButton, ButtonID: "shell", Confirmed: true},
	}
	for _, mutation := range guesses {
		if err := mutation.Validate(); err == nil {
			t.Fatalf("Validate() accepted unsupported target %#v", mutation)
		}
	}
}
