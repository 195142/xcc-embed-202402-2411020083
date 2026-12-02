/* 实验7 网页端：每秒 GET /api/data 渲染缓存快照，点击按钮 POST /api/sync 排队校时。 */
"use strict";

const $ = (id) => document.getElementById(id);

const UI = {
  dot: $("dot"),
  mode: $("mode"),
  addr: $("addr"),
  banner: $("banner"),
  clock: $("clock"),
  link: $("link"),
  temp: $("temp"),
  humi: $("humi"),
  tempRange: $("temp-range"),
  humiRange: $("humi-range"),
  samples: $("samples"),
  chart: $("chart"),
  axisStart: $("axis-start"),
  axisEnd: $("axis-end"),
  recv: $("recv"),
  seq: $("seq"),
  devclock: $("devclock"),
  sensor: $("sensor"),
  age: $("age"),
  syncBtn: $("sync-btn"),
  syncMsg: $("sync-msg"),
  syncSub: $("sync-sub"),
  stats: $("stats"),
  baud: $("baud"),
  toast: $("toast"),
};

const STATE_LABEL = {
  ok: "采集正常",
  error: "传感器异常",
  stale: "数据过期",
  offline: "未连接",
};

const POLL_MS = 1000;
let latest = null;
let syncBusy = false;
let syncWatchdog = null;
let toastTimer = null;
let pollTimer = null;
let failures = 0;

function toast(text) {
  UI.toast.textContent = text;
  UI.toast.hidden = false;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => { UI.toast.hidden = true; }, 3200);
}

function banner(text, bad) {
  if (!text) { UI.banner.hidden = true; return; }
  UI.banner.textContent = text;
  UI.banner.classList.toggle("bad", !!bad);
  UI.banner.hidden = false;
}

function fmtClock(ts) {
  if (!ts) return "—";
  const d = new Date(ts);
  const p = (n) => String(n).padStart(2, "0");
  return `${p(d.getHours())}:${p(d.getMinutes())}:${p(d.getSeconds())}`;
}

function ageText(ms) {
  if (ms == null) return "—";
  if (ms < 1000) return "刚刚";
  if (ms < 60000) return `${Math.round(ms / 1000)} 秒前`;
  return `${Math.round(ms / 60000)} 分前`;
}

function drawSpark(canvas, values, color) {
  const dpr = window.devicePixelRatio || 1;
  const w = canvas.clientWidth || 160;
  const h = canvas.clientHeight || 58;
  canvas.width = w * dpr;
  canvas.height = h * dpr;
  const ctx = canvas.getContext("2d");
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, w, h);
  if (values.length < 2) return;

  const min = Math.min(...values);
  const max = Math.max(...values);
  const span = Math.max(0.4, max - min);
  const pad = 6;
  const x = (i) => (i / (values.length - 1)) * (w - pad * 2) + pad;
  const y = (v) => h - pad - ((v - min) / span) * (h - pad * 2);

  const grad = ctx.createLinearGradient(0, 0, 0, h);
  grad.addColorStop(0, color + "33");
  grad.addColorStop(1, color + "00");
  ctx.beginPath();
  ctx.moveTo(x(0), h);
  values.forEach((v, i) => ctx.lineTo(x(i), y(v)));
  ctx.lineTo(x(values.length - 1), h);
  ctx.closePath();
  ctx.fillStyle = grad;
  ctx.fill();

  ctx.beginPath();
  values.forEach((v, i) => (i ? ctx.lineTo(x(i), y(v)) : ctx.moveTo(x(i), y(v))));
  ctx.strokeStyle = color;
  ctx.lineWidth = 1.6;
  ctx.lineJoin = "round";
  ctx.stroke();
}

function drawChart(history, emptyHint) {
  const canvas = UI.chart;
  const dpr = window.devicePixelRatio || 1;
  const w = canvas.clientWidth || 640;
  const h = canvas.clientHeight || 240;
  canvas.width = w * dpr;
  canvas.height = h * dpr;
  const ctx = canvas.getContext("2d");
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, w, h);

  const padL = 4, padR = 4, padT = 12, padB = 8;
  const iw = w - padL - padR;
  const ih = h - padT - padB;

  ctx.strokeStyle = "rgba(150, 180, 220, 0.10)";
  ctx.lineWidth = 1;
  ctx.setLineDash([3, 6]);
  for (let i = 0; i <= 4; i++) {
    const y = padT + (ih / 4) * i;
    ctx.beginPath();
    ctx.moveTo(padL, y);
    ctx.lineTo(w - padR, y);
    ctx.stroke();
  }
  ctx.setLineDash([]);

  if (history.length === 0) {
    ctx.textAlign = "center";
    ctx.fillStyle = "rgba(150, 180, 220, 0.55)";
    ctx.font = "14px 'Microsoft YaHei', 'PingFang SC', sans-serif";
    ctx.fillText(emptyHint || "等待开发板上报第一帧 ENV…", w / 2, padT + ih / 2 - 6);
    ctx.fillStyle = "rgba(150, 180, 220, 0.35)";
    ctx.font = "12px 'Microsoft YaHei', 'PingFang SC', sans-serif";
    ctx.fillText("串口 115200 bps · 帧头 A5 01", w / 2, padT + ih / 2 + 18);
    return;
  }

  if (history.length === 1) {
    const p0 = history[0];
    ctx.beginPath();
    ctx.arc(padL + iw / 2, padT + ih / 2, 3, 0, Math.PI * 2);
    ctx.fillStyle = "#8fe4c4";
    ctx.fill();
    return;
  }

  const series = (key) => {
    const vals = history.map((p) => p[key]);
    const min = Math.min(...vals);
    const max = Math.max(...vals);
    return { vals, min, span: Math.max(0.6, max - min) };
  };

  const drawSeries = (ser, color, fill) => {
    const n = ser.vals.length;
    const x = (i) => padL + (i / (n - 1)) * iw;
    const y = (v) => padT + ih - ((v - ser.min) / ser.span) * ih;
    if (fill) {
      const grad = ctx.createLinearGradient(0, padT, 0, padT + ih);
      grad.addColorStop(0, color + "2e");
      grad.addColorStop(1, color + "00");
      ctx.beginPath();
      ctx.moveTo(x(0), padT + ih);
      ser.vals.forEach((v, i) => ctx.lineTo(x(i), y(v)));
      ctx.lineTo(x(n - 1), padT + ih);
      ctx.closePath();
      ctx.fillStyle = grad;
      ctx.fill();
    }
    ctx.beginPath();
    ser.vals.forEach((v, i) => (i ? ctx.lineTo(x(i), y(v)) : ctx.moveTo(x(i), y(v))));
    ctx.strokeStyle = color;
    ctx.lineWidth = 1.8;
    ctx.lineJoin = "round";
    ctx.stroke();

    ctx.beginPath();
    ctx.arc(x(n - 1), y(ser.vals[n - 1]), 3, 0, Math.PI * 2);
    ctx.fillStyle = color;
    ctx.fill();
  };

  drawSeries(series("humi"), "#9cc4ff", true);
  drawSeries(series("temp"), "#8fe4c4", false);
}

function stateBanner(data) {
  const st = data.stats || {};
  if (!data.device || !data.device.online) {
    return { text: "开发板未连接：请检查 USB 串口或 gateway.py 的 --port 参数。页面不会保留“正常”状态。", bad: true };
  }
  if (data.sensor_state === "error") {
    const why = data.sensor_error_text || "未知错误";
    if (!data.sample) {
      return { text: `传感器上报错误（${why}）：上电后还没有成功采到温湿度，已收到 ${st.err || 0} 帧错误上报。请检查 DHT11 的 VCC/GND/DATA 接线，恢复后页面会自动更新。`, bad: true };
    }
    return { text: `传感器上报错误（${why}）：数值停在上次成功采集的时刻，已收到 ${st.err || 0} 帧错误上报。`, bad: true };
  }
  if (data.sensor_state === "stale") {
    return { text: "数据已超过 7 秒没有更新：下面显示的是旧样本，只用于观察最后一次有效读数。", bad: true };
  }
  if (!data.sample) {
    return { text: "串口已打开，正在等待开发板上报第一帧 ENV…", bad: false };
  }
  return { text: "", bad: false };
}

function render(data) {
  latest = data;
  const dev = data.device || {};
  const sb = stateBanner(data);
  banner(sb.text, sb.bad);
  UI.dot.classList.toggle("on", !!dev.online);
  UI.mode.hidden = dev.mode !== "sim";
  UI.addr.textContent = location.host;
  UI.clock.textContent = `电脑时间 ${data.server_time || "—"}`;
  UI.link.textContent = dev.online
    ? `串口 ${dev.port || ""} 在线`
    : `串口 ${dev.port || ""} 断开`;
  UI.baud.textContent = String(dev.baud || 115200);
  UI.devclock.textContent = dev.clock || "—";
  const st = data.stats || { frames: 0, crc_errors: 0 };
  UI.stats.textContent = `FRAMES ${st.frames} · CRC ${st.crc_errors}`;

  const sample = data.sample;
  if (sample) {
    UI.temp.textContent = sample.temp.toFixed(1);
    UI.humi.textContent = sample.humi.toFixed(1);
    UI.recv.textContent = sample.received_at_str ? sample.received_at_str.slice(11) : "—";
    UI.seq.textContent = String(sample.seq);
  } else {
    UI.temp.textContent = "--";
    UI.humi.textContent = "--";
    UI.recv.textContent = "—";
    UI.seq.textContent = "—";
  }

  const history = data.history || [];
  UI.samples.textContent = `${history.length} SAMPLES`;
  if (history.length) {
    const temps = history.map((p) => p.temp);
    const humis = history.map((p) => p.humi);
    UI.tempRange.textContent = `MIN ${Math.min(...temps).toFixed(1)} / MAX ${Math.max(...temps).toFixed(1)}`;
    UI.humiRange.textContent = `MIN ${Math.min(...humis).toFixed(1)} / MAX ${Math.max(...humis).toFixed(1)}`;
    UI.axisStart.textContent = fmtClock(history[0].t);
    UI.axisEnd.textContent = fmtClock(history[history.length - 1].t);
  } else {
    UI.tempRange.textContent = "MIN -- / MAX --";
    UI.humiRange.textContent = "MIN -- / MAX --";
    UI.axisStart.textContent = "—";
    UI.axisEnd.textContent = "—";
  }

  drawSpark($("spark-temp"), history.slice(-40).map((p) => p.temp), "#8fe4c4");
  drawSpark($("spark-humi"), history.slice(-40).map((p) => p.humi), "#9cc4ff");
  const emptyHint = data.sensor_state === "error"
    ? "还没有成功采集到温湿度（持续收到 ERR）"
    : "等待开发板上报第一帧 ENV…";
  drawChart(history, emptyHint);

  const state = data.sensor_state;
  UI.sensor.textContent = STATE_LABEL[state] || "—";
  if (state === "error" && data.sensor_error_text) {
    UI.sensor.textContent += " · " + data.sensor_error_text;
  }
  UI.sensor.className = "cell-value " +
    (state === "ok" ? "ok" : state === "stale" ? "warn" : "bad");

  const age = sample ? sample.age_ms : null;
  UI.age.textContent = ageText(age);
  UI.age.className = "cell-value " + (age == null || age > 7000 ? "warn" : "");

  const online = !!dev.online;
  const sync = data.sync || { state: "idle" };
  const pending = sync.state === "pending";
  UI.syncBtn.disabled = !online || pending || syncBusy;
  document.body.classList.toggle("offline", !online);
  if (!online) {
    UI.syncMsg.textContent = "开发板未连接，无法校时";
    UI.syncMsg.className = "sync-msg bad";
    UI.syncSub.textContent = "";
  } else if (pending) {
    UI.syncMsg.textContent = "已提交，等待开发板确认…";
    UI.syncMsg.className = "sync-msg pending";
  } else if (sync.state === "ok") {
    UI.syncMsg.textContent = `开发板已确认校时成功：${sync.device_time}`;
    UI.syncMsg.className = "sync-msg ok";
    UI.syncSub.textContent = `请求编号 ${sync.id} · 往返 ${sync.took_ms || 0} ms`;
    syncBusy = false;
    clearTimeout(syncWatchdog);
  } else if (sync.state === "fail") {
    UI.syncMsg.textContent = `校时失败：${sync.reason || "未知原因"}`;
    UI.syncMsg.className = "sync-msg bad";
    UI.syncSub.textContent = "请求编号 " + sync.id;
    syncBusy = false;
    clearTimeout(syncWatchdog);
  } else if (!syncBusy) {
    UI.syncMsg.textContent = "尚未校时";
    UI.syncMsg.className = "sync-msg";
    UI.syncSub.textContent = dev.clock ? "开发板当前时间 " + dev.clock : "";
  }
}

function offlineView(message) {
  UI.dot.classList.remove("on");
  UI.sensor.textContent = "未连接";
  UI.sensor.className = "cell-value bad";
  UI.age.textContent = "—";
  UI.syncBtn.disabled = true;
  UI.syncMsg.textContent = message;
  UI.syncMsg.className = "sync-msg bad";
  UI.syncSub.textContent = "";
  UI.link.textContent = "上位机不可达";
  UI.devclock.textContent = "—";
  UI.clock.textContent = "电脑时间 —";
  document.body.classList.add("offline");
}

async function poll() {
  clearTimeout(pollTimer);
  try {
    const res = await fetch("/api/data", { cache: "no-store" });
    if (!res.ok) throw new Error("HTTP " + res.status);
    render(await res.json());
    failures = 0;
  } catch (err) {
    failures++;
    banner(`无法连接上位机：${err.message}。请确认 gateway.py 仍在运行、手机与电脑在同一网络。正在自动重试（第 ${failures} 次）…`, true);
    offlineView("无法连接上位机：" + err.message);
  } finally {
    pollTimer = setTimeout(poll, POLL_MS);
  }
}

async function doSync() {
  if (syncBusy) return;
  syncBusy = true;
  UI.syncBtn.disabled = true;
  UI.syncMsg.textContent = "正在提交校时请求…";
  UI.syncMsg.className = "sync-msg pending";
  try {
    const res = await fetch("/api/sync", { method: "POST" });
    const body = await res.json().catch(() => ({}));
    if (res.status === 202) {
      toast("已排队（HTTP 202），等待开发板 ACK");
      syncWatchdog = setTimeout(() => {
        if (syncBusy) {
          syncBusy = false;
          UI.syncMsg.textContent = "等待开发板确认超时";
          UI.syncMsg.className = "sync-msg bad";
          toast("校时超时，请检查串口与固件");
        }
      }, 8000);
    } else {
      syncBusy = false;
      UI.syncBtn.disabled = latest ? !latest.device.online : true;
      UI.syncMsg.textContent = "校时失败：" + (body.message || body.error || res.status);
      UI.syncMsg.className = "sync-msg bad";
      toast("校时请求被拒绝");
    }
  } catch (err) {
    syncBusy = false;
    UI.syncMsg.textContent = "校时失败：" + err.message;
    UI.syncMsg.className = "sync-msg bad";
    toast("无法提交校时请求");
  }
}

UI.syncBtn.addEventListener("click", doSync);
window.addEventListener("resize", () => { if (latest) render(latest); });
window.addEventListener("visibilitychange", () => {
  if (!document.hidden) { clearTimeout(pollTimer); poll(); }
});

poll();
