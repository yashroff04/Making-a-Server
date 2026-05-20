const BROKER_HOST = location.hostname || "localhost";
const BROKER_WS_PORT = 9001;

const TOPIC_RE = /^iot\/([^/]+)\/(.+)$/;

const devicesEl       = document.getElementById("devices");
const emptyStateEl    = document.getElementById("empty-state");
const deviceCountEl   = document.getElementById("device-count");
const brokerStatusEl  = document.getElementById("broker-status");
const brokerStatusTxt = document.getElementById("broker-status-text");
const template        = document.getElementById("device-card-template");

const devices = new Map();

function setBrokerStatus(online, text) {
  brokerStatusEl.classList.toggle("pill--online",  online);
  brokerStatusEl.classList.toggle("pill--offline", !online);
  brokerStatusTxt.textContent = text;
}

function updateDeviceCount() {
  const online = [...devices.values()].filter((d) => d.online).length;
  deviceCountEl.textContent = `${online} device${online === 1 ? "" : "s"}`;
  emptyStateEl.hidden = devices.size > 0;
}

function createCard(deviceId) {
  const node = template.content.firstElementChild.cloneNode(true);
  const refs = {
    root:        node,
    id:          node.querySelector(".device-card__id"),
    statusPill:  node.querySelector(".device-card__status"),
    statusText:  node.querySelector(".device-card__status-text"),
    text:        node.querySelector(".device-card__text"),
    press:       node.querySelector(".device-card__press"),
    temp:        node.querySelector(".device-card__temp"),
    hum:         node.querySelector(".device-card__hum"),
    ledCurrent:  node.querySelector(".device-card__led-current"),
    modeButtons: node.querySelectorAll(".btn--mode"),
    freq:        node.querySelector(".device-card__freq"),
    freqLabel:   node.querySelector(".device-card__freq-label"),
    ms:          node.querySelector(".device-card__ms"),
    msLabel:     node.querySelector(".device-card__ms-label"),
    buzz:        node.querySelector(".device-card__buzz"),
  };
  refs.id.textContent = deviceId;

  refs.press.addEventListener("click", () => {
    if (!devices.get(deviceId)?.online) return;
    client.publish(`iot/${deviceId}/button/press`, "");
  });

  refs.modeButtons.forEach((b) => {
    b.addEventListener("click", () => {
      if (!devices.get(deviceId)?.online) return;
      client.publish(`iot/${deviceId}/led/set`, JSON.stringify({ mode: b.dataset.mode }));
    });
  });

  refs.freq.addEventListener("input", () => { refs.freqLabel.textContent = refs.freq.value; });
  refs.ms  .addEventListener("input", () => { refs.msLabel  .textContent = refs.ms  .value; });

  refs.buzz.addEventListener("click", () => {
    if (!devices.get(deviceId)?.online) return;
    client.publish(
      `iot/${deviceId}/buzzer/set`,
      JSON.stringify({ freq: Number(refs.freq.value), ms: Number(refs.ms.value) })
    );
  });

  return { element: node, refs, online: false };
}

function ensureDevice(deviceId) {
  let device = devices.get(deviceId);
  if (device) return device;
  device = createCard(deviceId);
  devices.set(deviceId, device);
  insertSorted(device.element, deviceId);
  updateDeviceCount();
  return device;
}

function insertSorted(node, deviceId) {
  const siblings = [...devicesEl.querySelectorAll(".device-card")];
  const after = siblings.find((s) => s.querySelector(".device-card__id").textContent.localeCompare(deviceId) > 0);
  if (after) devicesEl.insertBefore(node, after);
  else devicesEl.appendChild(node);
}

function setDeviceOnline(deviceId, online) {
  const device = ensureDevice(deviceId);
  device.online = online;
  device.refs.statusPill.classList.toggle("pill--online",  online);
  device.refs.statusPill.classList.toggle("pill--offline", !online);
  device.refs.statusText.textContent = online ? "online" : "offline";
  device.refs.root.classList.toggle("card--disabled", !online);
  updateDeviceCount();
}

const url = `ws://${BROKER_HOST}:${BROKER_WS_PORT}`;
console.log("[mqtt] connecting", url);
const client = mqtt.connect(url, {
  clientId: "dashboard-" + Math.random().toString(16).slice(2, 8),
  reconnectPeriod: 2000,
});

client.on("connect", () => {
  console.log("[mqtt] connected");
  setBrokerStatus(true, "broker connected");
  client.subscribe([
    "iot/+/status",
    "iot/+/text/state",
    "iot/+/led/state",
    "iot/+/sensor/temperature",
    "iot/+/sensor/humidity",
  ], (err) => { if (err) console.error("[mqtt] subscribe error", err); });
});

client.on("reconnect", () => setBrokerStatus(false, "reconnecting…"));
client.on("close",     () => setBrokerStatus(false, "broker disconnected"));
client.on("error",     (err) => console.error("[mqtt] error", err));

client.on("message", (topic, payload) => {
  const m = TOPIC_RE.exec(topic);
  if (!m) return;
  const [, deviceId, suffix] = m;
  const msg = payload.toString();
  const device = ensureDevice(deviceId);

  switch (suffix) {
    case "status":
      setDeviceOnline(deviceId, msg === "online");
      break;
    case "text/state":
      device.refs.text.textContent = msg;
      break;
    case "led/state":
      try {
        const obj = JSON.parse(msg);
        device.refs.ledCurrent.textContent = obj.mode ?? "—";
        device.refs.modeButtons.forEach((b) => {
          b.classList.toggle("btn--active", b.dataset.mode === obj.mode);
        });
      } catch {
        console.warn("[led/state] bad JSON", msg);
      }
      break;
    case "sensor/temperature":
      device.refs.temp.textContent = msg;
      break;
    case "sensor/humidity":
      device.refs.hum.textContent = msg;
      break;
  }
});

setBrokerStatus(false, "connecting…");
updateDeviceCount();
