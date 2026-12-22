"use strict";

const authPanel = document.querySelector("#auth-panel");
const authForm = document.querySelector("#auth-form");
const tokenInput = document.querySelector("#token");
const dashboard = document.querySelector("#dashboard");
const connectionStatus = document.querySelector("#connection-status");
const stateView = document.querySelector("#state");
const eventsView = document.querySelector("#events");
const toast = document.querySelector("#toast");
const refreshButton = document.querySelector("#refresh");
const resetButton = document.querySelector("#reset");
const modeActions = document.querySelector("#mode-actions");

let bearerToken = "";
let eventAbort = null;
let eventReconnectTimer = null;
let eventReconnectResolve = null;
let toastTimer = null;

function notify(message) {
  toast.textContent = message;
  toast.classList.add("visible");
  window.clearTimeout(toastTimer);
  toastTimer = window.setTimeout(() => toast.classList.remove("visible"), 4200);
}

function headers(json = false) {
  const result = {
    Accept: json ? "application/json" : "*/*",
    Authorization: `Bearer ${bearerToken}`,
  };
  if (json) {
    result["Content-Type"] = "application/json";
  }
  return result;
}

function requireResponse(response) {
  if (response.status === 401) {
    disconnect("Authentication was rejected.");
    throw new Error("authentication rejected");
  }
  if (!response.ok) {
    throw new Error(`Request failed with status ${response.status}`);
  }
  return response;
}

function setConnected(connected) {
  connectionStatus.textContent = connected ? "Connected" : "Locked";
  connectionStatus.classList.toggle("connected", connected);
  authPanel.hidden = connected;
  dashboard.hidden = !connected;
}

function disconnect(message) {
  if (eventAbort) {
    eventAbort.abort();
    eventAbort = null;
  }
  window.clearTimeout(eventReconnectTimer);
  eventReconnectTimer = null;
  if (eventReconnectResolve) {
    eventReconnectResolve();
    eventReconnectResolve = null;
  }
  bearerToken = "";
  tokenInput.value = "";
  setConnected(false);
  if (message) {
    notify(message);
  }
}

async function loadTokens() {
  const response = await fetch("/xui.json", {
    cache: "no-store",
    credentials: "omit",
  });
  if (!response.ok) {
    return;
  }
  const tokens = await response.json();
  const colors = tokens.colors || {};
  const style = document.documentElement.style;
  const mapping = {
    background: "--bg",
    surface: "--surface",
    surfaceElevated: "--surface-raised",
    border: "--border",
    text: "--text",
    muted: "--muted",
    accent: "--accent",
    danger: "--danger",
    warning: "--warning",
  };
  for (const [token, variable] of Object.entries(mapping)) {
    if (typeof colors[token] === "string" && /^#[0-9a-f]{6}$/i.test(colors[token])) {
      style.setProperty(variable, colors[token]);
    }
  }
}

async function refreshState() {
  refreshButton.disabled = true;
  try {
    const response = await fetch("/api/v1/state", {
      headers: headers(),
      cache: "no-store",
      credentials: "omit",
    });
    requireResponse(response);
    const state = await response.json();
    stateView.textContent = JSON.stringify(state, null, 2);
  } finally {
    refreshButton.disabled = false;
  }
}

function appendEvent(data) {
  const item = document.createElement("li");
  item.textContent = data;
  eventsView.prepend(item);
  while (eventsView.children.length > 50) {
    eventsView.lastElementChild.remove();
  }
}

function parseEventBlock(block) {
  const data = [];
  for (const line of block.split("\n")) {
    if (line.startsWith("data:")) {
      data.push(line.slice(5).replace(/^ /, ""));
    }
  }
  return data.join("\n");
}

async function openEvents() {
  if (eventAbort) {
    eventAbort.abort();
  }
  eventAbort = new AbortController();
  const response = await fetch("/api/v1/events", {
    headers: {
      Authorization: `Bearer ${bearerToken}`,
      Accept: "text/event-stream",
    },
    cache: "no-store",
    credentials: "omit",
    signal: eventAbort.signal,
  });
  requireResponse(response);
  const reader = response.body.getReader();
  const decoder = new TextDecoder();
  let pending = "";
  let consumed = 0;
  while (true) {
    const chunk = await reader.read();
    if (chunk.done) {
      break;
    }
    consumed += chunk.value.byteLength;
    if (consumed > 262144) {
      eventAbort.abort();
      throw new Error("event stream limit reached");
    }
    pending += decoder.decode(chunk.value, { stream: true });
    let boundary = pending.indexOf("\n\n");
    while (boundary >= 0) {
      const block = pending.slice(0, boundary);
      pending = pending.slice(boundary + 2);
      const data = parseEventBlock(block.replaceAll("\r", ""));
      if (data) {
        appendEvent(data);
      }
      boundary = pending.indexOf("\n\n");
    }
  }
}

async function maintainEvents() {
  const credential = bearerToken;
  while (bearerToken && bearerToken === credential) {
    try {
      await openEvents();
    } catch (error) {
      if (error.name === "AbortError") {
        return;
      }
      appendEvent("Stream ended; reconnecting.");
    }
    if (!bearerToken || bearerToken !== credential) {
      return;
    }
    await new Promise((resolve) => {
      eventReconnectResolve = resolve;
      eventReconnectTimer = window.setTimeout(() => {
        eventReconnectResolve = null;
        resolve();
      }, 3000);
    });
    eventReconnectTimer = null;
  }
}

async function sendMutation(payload, control) {
  control.disabled = true;
  try {
    const response = await fetch("/api/v1/mutations", {
      method: "POST",
      headers: headers(true),
      body: JSON.stringify(payload),
      cache: "no-store",
      credentials: "omit",
      redirect: "error",
    });
    requireResponse(response);
    notify("Mutation completed.");
    await refreshState();
  } catch (error) {
    notify(error.message === "authentication rejected"
      ? "Authentication was rejected."
      : "Mutation outcome is uncertain; no retry was attempted.");
    throw error;
  } finally {
    control.disabled = false;
  }
}

authForm.addEventListener("submit", async (event) => {
  event.preventDefault();
  bearerToken = tokenInput.value;
  tokenInput.value = "";
  setConnected(true);
  try {
    await refreshState();
    maintainEvents().catch(() => {});
  } catch {
    disconnect("Unable to authenticate or contact the backend.");
  }
});

refreshButton.addEventListener("click", () => {
  refreshState().catch(() => notify("State refresh failed."));
});

modeActions.addEventListener("click", (event) => {
  const button = event.target.closest("button[data-card-id]");
  if (!button) {
    return;
  }
  sendMutation({
    kind: "card",
    card_id: button.dataset.cardId,
    item_id: button.dataset.itemId,
  }, button).catch(() => {});
});

resetButton.addEventListener("click", () => {
  if (!window.confirm("Restore runtime defaults? This is sent once only.")) {
    return;
  }
  sendMutation({
    kind: "button",
    button_id: "reset",
    confirmed: true,
  }, resetButton).catch(() => {});
});

window.addEventListener("beforeunload", () => {
  bearerToken = "";
  if (eventAbort) {
    eventAbort.abort();
  }
  window.clearTimeout(eventReconnectTimer);
  if (eventReconnectResolve) {
    eventReconnectResolve();
    eventReconnectResolve = null;
  }
});

loadTokens().catch(() => {});