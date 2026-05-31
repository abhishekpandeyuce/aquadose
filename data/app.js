'use strict';

// ── State ─────────────────────────────────────────────────────────────────────
const S = {
  pumps:     [],
  schedules: [],
  settings:  {},
  status:    {},
  editingPumpId:  -1,
  editingSchedId: -1,
  calPumpId: -1,
  calInterval: null,
  logTab: 'dose',
  tempChart: null,
};

// ── API helpers ───────────────────────────────────────────────────────────────
async function api(method, path, body) {
  try {
    const opts = { method, headers: { 'Content-Type': 'application/json' } };
    if (body !== undefined) opts.body = JSON.stringify(body);
    const res = await fetch(path, opts);
    return await res.json();
  } catch (e) {
    console.error('API error', method, path, e);
    return { ok: false, error: String(e) };
  }
}
const GET    = (p)       => api('GET',    p);
const POST   = (p, b)    => api('POST',   p, b);
const PUT    = (p, b)    => api('PUT',    p, b);
const DELETE_ = (p)      => api('DELETE', p);

// ── Helpers ───────────────────────────────────────────────────────────────────
const $ = id => document.getElementById(id);
const toast = (msg, type = 'ok') => {
  const el = $('toast');
  el.textContent = msg;
  el.className = `toast toast-${type}`;
  el.style.display = 'block';
  setTimeout(() => { el.style.display = 'none'; }, 3000);
};

function fmtNum(v, dec = 1) {
  return (v === null || v === undefined || isNaN(v)) ? '—' : Number(v).toFixed(dec);
}

function fmtUptime(sec) {
  const d = Math.floor(sec / 86400);
  const h = Math.floor((sec % 86400) / 3600);
  const m = Math.floor((sec % 3600) / 60);
  if (d > 0) return `${d}d ${h}h`;
  if (h > 0) return `${h}h ${m}m`;
  return `${m}m ${sec % 60}s`;
}

const DAY_LABELS = ['Sun','Mon','Tue','Wed','Thu','Fri','Sat'];

// ── Tab navigation ────────────────────────────────────────────────────────────
function showTab(name) {
  document.querySelectorAll('.tab-panel').forEach(el => el.classList.remove('active'));
  document.querySelectorAll('nav button').forEach(el => el.classList.remove('active'));
  const panel = $(`tab-${name}`);
  if (panel) panel.classList.add('active');
  const btn = document.querySelector(`nav button[data-tab="${name}"]`);
  if (btn) btn.classList.add('active');

  if (name === 'pumps')     renderPumps();
  if (name === 'schedules') renderSchedules();
  if (name === 'logs')      renderLogs(S.logTab);
  if (name === 'settings')  renderSettings();
}

// ── Dashboard ─────────────────────────────────────────────────────────────────
async function updateStatus() {
  const d = await GET('/api/status');
  if (!d.ok) return;
  S.status = d;

  // Header clock
  $('header-time').textContent = d.time || '';

  // Status cards
  $('stat-rssi').textContent   = d.rssi ? `${d.rssi} dBm` : '—';
  $('stat-uptime').textContent = fmtUptime(d.uptime || 0);
  $('stat-time').textContent   = d.time ? d.time.split('T')[1] : '—';

  // Temperature widget
  const tempVal = d.temp !== null && d.temp !== undefined ? `${fmtNum(d.temp, 1)}°${d.tempUnit || 'C'}` : '—';
  $('temp-current').textContent = tempVal;
  $('temp-min-val').textContent = d.tempMin !== null ? `${fmtNum(d.tempMin, 1)}°` : '—';
  $('temp-max-val').textContent = d.tempMax !== null ? `${fmtNum(d.tempMax, 1)}°` : '—';

  // Alert banner
  const banner = $('temp-alert-banner');
  if (d.tempAlert) {
    banner.textContent = `⚠ Temperature alert: ${tempVal} (limits ${d.tempAlertMin || ''}–${d.tempAlertMax || ''}°)`;
    banner.style.display = 'block';
  } else {
    banner.style.display = 'none';
  }

  // Pump dose controls
  if (JSON.stringify(S.pumps.map(p => p.id)) !== JSON.stringify((d.pumps || []))) {
    await loadPumps();
    renderDoseControls();
  }

  // Update active badges on dose rows
  document.querySelectorAll('.dose-row').forEach(row => {
    const pid  = parseInt(row.dataset.pid);
    const pump = S.pumps.find(p => p.id === pid);
    const badge = row.querySelector('.dose-status');
    if (badge && pump) {
      badge.className = `badge ${pump.active ? 'badge-active' : 'badge-muted'}`;
      badge.textContent = pump.active ? 'Dosing' : 'Idle';
    }
  });
}

async function loadPumps() {
  const data = await GET('/api/pumps');
  if (Array.isArray(data)) S.pumps = data;
}

function renderDoseControls() {
  const container = $('dose-controls');
  if (!container) return;
  if (S.pumps.length === 0) {
    container.innerHTML = '<p class="empty-msg">No pumps configured. Go to Pumps tab to add one.</p>';
    return;
  }
  container.innerHTML = S.pumps.map(p => `
    <div class="dose-row" data-pid="${p.id}">
      <span class="dose-name">${p.name}</span>
      <span class="badge ${p.active ? 'badge-active' : 'badge-muted'} dose-status">${p.active ? 'Dosing' : 'Idle'}</span>
      <input type="range" class="dose-slider" min="0.1" max="100" step="0.1" value="5"
             oninput="this.nextElementSibling.textContent=parseFloat(this.value).toFixed(1)+' mL'"
             data-pid="${p.id}">
      <span class="dose-vol-label">5.0 mL</span>
      <button class="btn btn-primary btn-sm" onclick="manualDose(${p.id})" ${!p.enabled ? 'disabled' : ''}>Dose</button>
    </div>
  `).join('');
}

async function manualDose(pumpId) {
  const row    = document.querySelector(`.dose-row[data-pid="${pumpId}"]`);
  const slider = row?.querySelector('.dose-slider');
  const vol    = slider ? parseFloat(slider.value) : 1.0;
  const res    = await POST(`/api/pumps/${pumpId}/dose`, { volume: vol });
  if (res.ok) {
    toast(`Dosing ${vol.toFixed(1)} mL on ${S.pumps.find(p => p.id === pumpId)?.name || 'pump'}`, 'ok');
  } else {
    toast(res.error || 'Dose failed', 'err');
  }
}

// Dose history
async function loadRecentDoses() {
  const data = await GET('/api/logs/dose');
  const tbody = $('recent-dose-tbody');
  if (!tbody) return;
  if (!Array.isArray(data) || data.length === 0) {
    tbody.innerHTML = '<tr><td colspan="4" class="empty-msg">No doses yet</td></tr>';
    return;
  }
  tbody.innerHTML = data.slice(-10).reverse().map(d =>
    `<tr><td>${d.ts}</td><td>${d.pump}</td><td>${fmtNum(d.vol, 2)} mL</td><td>${(d.dur / 1000).toFixed(1)} s</td></tr>`
  ).join('');
}

// ── Temperature chart ─────────────────────────────────────────────────────────
async function loadTempChart() {
  const data = await GET('/api/temp/history');
  if (!Array.isArray(data) || data.length === 0) return;

  const labels = data.map(d => d.ts.split('T')[1]?.slice(0, 5) || d.ts);
  const values = data.map(d => d.t);

  const ctx = $('temp-chart');
  if (!ctx) return;

  if (S.tempChart) {
    S.tempChart.data.labels  = labels;
    S.tempChart.data.datasets[0].data = values;
    S.tempChart.update('none');
    return;
  }

  if (typeof Chart === 'undefined') return;   // Chart.js not loaded

  S.tempChart = new Chart(ctx, {
    type: 'line',
    data: {
      labels,
      datasets: [{
        label: 'Temperature (°C)',
        data:  values,
        borderColor: '#38bdf8',
        backgroundColor: 'rgba(56,189,248,.1)',
        borderWidth: 2,
        pointRadius: 2,
        tension: 0.3,
        fill: true,
      }]
    },
    options: {
      responsive: true,
      animation: false,
      scales: {
        x: { ticks: { color: '#94a3b8', maxTicksLimit: 8 }, grid: { color: '#334155' } },
        y: { ticks: { color: '#94a3b8' }, grid: { color: '#334155' } },
      },
      plugins: {
        legend: { labels: { color: '#e2e8f0' } },
      }
    }
  });
}

// ── Next schedule countdown ───────────────────────────────────────────────────
function updateNextDose() {
  const el = $('next-dose');
  if (!el || !S.schedules.length) return;
  const now  = new Date();
  let best = null, bestDiff = Infinity;
  for (const s of S.schedules) {
    if (!s.enabled) continue;
    for (let d = 0; d < 7; d++) {
      if (!s.days[(now.getDay() + d) % 7] && d !== 0) continue;
      if (!s.days[(now.getDay() + d) % 7]) continue;
      const candidate = new Date(now);
      candidate.setDate(candidate.getDate() + d);
      candidate.setHours(s.hour, s.minute, 0, 0);
      const diff = candidate - now;
      if (diff > 0 && diff < bestDiff) { bestDiff = diff; best = s; }
    }
  }
  if (!best) { el.textContent = '—'; return; }
  const hrs = Math.floor(bestDiff / 3600000);
  const min = Math.floor((bestDiff % 3600000) / 60000);
  const pump = S.pumps.find(p => p.id === best.pumpId);
  el.textContent = `${hrs}h ${min}m — ${pump?.name || 'pump'} ${best.volumeMl.toFixed(1)} mL @ ${String(best.hour).padStart(2,'0')}:${String(best.minute).padStart(2,'0')}`;
}

// ── Pumps tab ─────────────────────────────────────────────────────────────────
function renderPumps() {
  const tbody = $('pumps-tbody');
  if (!tbody) return;
  if (S.pumps.length === 0) {
    tbody.innerHTML = '<tr><td colspan="7" class="empty-msg">No pumps yet</td></tr>';
    return;
  }
  tbody.innerHTML = S.pumps.map(p => `
    <tr>
      <td>${p.id}</td>
      <td><strong>${p.name}</strong></td>
      <td>GPIO ${p.gpio}</td>
      <td>${fmtNum(p.calFactor, 4)} mL/s</td>
      <td>${fmtNum(p.dailyDosedMl, 2)} mL</td>
      <td><span class="badge ${p.enabled ? 'badge-ok' : 'badge-muted'}">${p.enabled ? 'ON' : 'OFF'}</span></td>
      <td style="display:flex;gap:6px;flex-wrap:wrap">
        <button class="btn btn-ghost btn-sm" onclick="testPump(${p.id})">Test</button>
        <button class="btn btn-warn btn-sm"  onclick="openCalModal(${p.id})">Cal</button>
        <button class="btn btn-ghost btn-sm" onclick="editPump(${p.id})">Edit</button>
        <button class="btn btn-danger btn-sm" onclick="deletePump(${p.id})">Del</button>
      </td>
    </tr>
  `).join('');
}

async function testPump(id) {
  await POST(`/api/pumps/${id}/test`);
  toast(`Testing pump ${id} (500ms)`, 'ok');
}

function editPump(id) {
  const p = S.pumps.find(p => p.id === id);
  if (!p) return;
  S.editingPumpId = id;
  $('pump-modal-title').textContent = 'Edit Pump';
  $('pump-name').value      = p.name;
  $('pump-gpio').value      = p.gpio;
  $('pump-cal').value       = p.calFactor;
  $('pump-enabled').checked = p.enabled;
  openModal('pump-modal');
}

function openAddPump() {
  S.editingPumpId = -1;
  $('pump-modal-title').textContent = 'Add Pump';
  $('pump-name').value      = `Pump ${S.pumps.length + 1}`;
  $('pump-gpio').value      = 15;
  $('pump-cal').value       = 1.0;
  $('pump-enabled').checked = true;
  openModal('pump-modal');
}

async function savePump() {
  const body = {
    name:      $('pump-name').value.trim(),
    gpio:      parseInt($('pump-gpio').value),
    calFactor: parseFloat($('pump-cal').value),
    enabled:   $('pump-enabled').checked,
  };
  if (!body.name) { toast('Name required', 'err'); return; }
  let res;
  if (S.editingPumpId < 0) {
    res = await POST('/api/pumps', body);
  } else {
    res = await PUT(`/api/pumps/${S.editingPumpId}`, body);
  }
  if (res.ok || res.id !== undefined || res.name) {
    closeModal('pump-modal');
    await loadPumps();
    renderPumps();
    renderDoseControls();
    toast('Pump saved', 'ok');
  } else {
    toast(res.error || 'Save failed', 'err');
  }
}

async function deletePump(id) {
  if (!confirm(`Delete pump ${id}?`)) return;
  const res = await DELETE_(`/api/pumps/${id}`);
  if (res.ok) {
    await loadPumps();
    renderPumps();
    renderDoseControls();
    toast('Pump deleted', 'ok');
  } else {
    toast(res.error || 'Delete failed', 'err');
  }
}

// ── Calibration modal ──────────────────────────────────────────────────────────
function openCalModal(id) {
  S.calPumpId = id;
  const p = S.pumps.find(p => p.id === id);
  $('cal-pump-name').textContent = p?.name || `Pump ${id}`;
  $('cal-timer').textContent = '0.0 s';
  $('cal-measured').value = '';
  $('cal-start-btn').style.display = '';
  $('cal-stop-btn').style.display  = 'none';
  $('cal-save-row').style.display  = 'none';
  openModal('cal-modal');
}

async function startCal() {
  const res = await POST(`/api/pumps/${S.calPumpId}/calibrate/start`);
  if (!res.ok) { toast(res.error || 'Cal start failed', 'err'); return; }
  $('cal-start-btn').style.display = 'none';
  $('cal-stop-btn').style.display  = '';
  let elapsed = 0;
  S.calInterval = setInterval(() => {
    elapsed += 0.1;
    $('cal-timer').textContent = `${elapsed.toFixed(1)} s`;
  }, 100);
}

async function stopCal() {
  clearInterval(S.calInterval);
  const res = await POST(`/api/pumps/${S.calPumpId}/calibrate/stop`, { measured: 0 });
  // We stop the pump; user enters actual volume
  $('cal-stop-btn').style.display  = 'none';
  $('cal-save-row').style.display  = '';
}

async function saveCal() {
  const measured = parseFloat($('cal-measured').value);
  if (!measured || measured <= 0) { toast('Enter measured volume', 'err'); return; }
  const res = await POST(`/api/pumps/${S.calPumpId}/calibrate/stop`, { measured });
  if (res.ok) {
    closeModal('cal-modal');
    await loadPumps();
    renderPumps();
    toast(`Calibrated: ${res.calFactor?.toFixed(4)} mL/s`, 'ok');
  } else {
    toast(res.error || 'Cal save failed', 'err');
  }
}

// ── Schedules tab ──────────────────────────────────────────────────────────────
function renderSchedules() {
  const tbody = $('sched-tbody');
  if (!tbody) return;
  if (S.schedules.length === 0) {
    tbody.innerHTML = '<tr><td colspan="7" class="empty-msg">No schedules yet</td></tr>';
    return;
  }
  tbody.innerHTML = S.schedules.map(s => {
    const daysStr = s.days.map((on, i) => on ? `<span class="badge badge-ok">${DAY_LABELS[i].slice(0,2)}</span>` : `<span class="badge badge-muted">${DAY_LABELS[i].slice(0,2)}</span>`).join(' ');
    return `<tr>
      <td>${s.pumpName || s.pumpId}</td>
      <td>${fmtNum(s.volumeMl, 2)} mL</td>
      <td>${String(s.hour).padStart(2,'0')}:${String(s.minute).padStart(2,'0')}</td>
      <td>${daysStr}</td>
      <td><span class="badge ${s.enabled ? 'badge-ok' : 'badge-muted'}">${s.enabled ? 'ON' : 'OFF'}</span></td>
      <td>${s.oneTime ? 'Once' : 'Recurring'}</td>
      <td style="display:flex;gap:6px">
        <button class="btn btn-ghost btn-sm" onclick="editSchedule(${s.id})">Edit</button>
        <button class="btn btn-danger btn-sm" onclick="deleteSchedule(${s.id})">Del</button>
      </td>
    </tr>`;
  }).join('');
}

let schedDays = [true,true,true,true,true,true,true];

function buildDayButtons(days) {
  schedDays = days ? [...days] : [true,true,true,true,true,true,true];
  const wrap = $('sched-days');
  wrap.innerHTML = DAY_LABELS.map((lbl, i) =>
    `<button type="button" class="day-btn ${schedDays[i] ? 'on' : ''}" data-day="${i}" onclick="toggleDay(${i})">${lbl.slice(0,2)}</button>`
  ).join('');
}

function toggleDay(i) {
  schedDays[i] = !schedDays[i];
  document.querySelector(`.day-btn[data-day="${i}"]`).classList.toggle('on', schedDays[i]);
}

function openAddSchedule() {
  S.editingSchedId = -1;
  $('sched-modal-title').textContent = 'Add Schedule';
  $('sched-pump').innerHTML = S.pumps.map(p => `<option value="${p.id}">${p.name}</option>`).join('');
  $('sched-vol').value     = '5';
  $('sched-hour').value    = '8';
  $('sched-min').value     = '0';
  $('sched-enabled').checked = true;
  $('sched-onetime').checked = false;
  buildDayButtons(null);
  openModal('sched-modal');
}

function editSchedule(id) {
  const s = S.schedules.find(s => s.id === id);
  if (!s) return;
  S.editingSchedId = id;
  $('sched-modal-title').textContent = 'Edit Schedule';
  $('sched-pump').innerHTML = S.pumps.map(p => `<option value="${p.id}" ${p.id === s.pumpId ? 'selected' : ''}>${p.name}</option>`).join('');
  $('sched-vol').value     = s.volumeMl;
  $('sched-hour').value    = s.hour;
  $('sched-min').value     = s.minute;
  $('sched-enabled').checked = s.enabled;
  $('sched-onetime').checked = s.oneTime;
  buildDayButtons(s.days);
  openModal('sched-modal');
}

async function saveSchedule() {
  const body = {
    pumpId:   parseInt($('sched-pump').value),
    volumeMl: parseFloat($('sched-vol').value),
    hour:     parseInt($('sched-hour').value),
    minute:   parseInt($('sched-min').value),
    days:     [...schedDays],
    enabled:  $('sched-enabled').checked,
    oneTime:  $('sched-onetime').checked,
  };
  if (isNaN(body.volumeMl) || body.volumeMl <= 0) { toast('Volume must be > 0', 'err'); return; }
  let res;
  if (S.editingSchedId < 0) res = await POST('/api/schedules', body);
  else                       res = await PUT(`/api/schedules/${S.editingSchedId}`, body);
  if (res.id !== undefined || res.pumpId !== undefined) {
    closeModal('sched-modal');
    await loadSchedules();
    renderSchedules();
    toast('Schedule saved', 'ok');
  } else {
    toast(res.error || 'Save failed', 'err');
  }
}

async function deleteSchedule(id) {
  if (!confirm('Delete this schedule?')) return;
  const res = await DELETE_(`/api/schedules/${id}`);
  if (res.ok) {
    await loadSchedules();
    renderSchedules();
    toast('Schedule deleted', 'ok');
  } else {
    toast(res.error || 'Delete failed', 'err');
  }
}

async function loadSchedules() {
  const data = await GET('/api/schedules');
  if (Array.isArray(data)) S.schedules = data;
}

// ── Logs tab ───────────────────────────────────────────────────────────────────
async function renderLogs(tab) {
  S.logTab = tab;
  document.querySelectorAll('.sub-tab-btn').forEach(b => {
    b.classList.toggle('active', b.dataset.log === tab);
  });

  const wrap = $('log-content');
  if (!wrap) return;

  if (tab === 'dose') {
    const data = await GET('/api/logs/dose');
    if (!Array.isArray(data) || !data.length) {
      wrap.innerHTML = '<p class="empty-msg">No dose records</p>'; return;
    }
    wrap.innerHTML = `<div class="table-wrap"><table>
      <thead><tr><th>Timestamp</th><th>Pump</th><th>Volume</th><th>Duration</th></tr></thead>
      <tbody>${data.slice().reverse().map(d =>
        `<tr><td>${d.ts}</td><td>${d.pump}</td><td>${fmtNum(d.vol, 2)} mL</td><td>${(d.dur/1000).toFixed(1)} s</td></tr>`
      ).join('')}</tbody></table></div>`;

  } else if (tab === 'temp') {
    const data = await GET('/api/logs/temp');
    if (!Array.isArray(data) || !data.length) {
      wrap.innerHTML = '<p class="empty-msg">No temperature records</p>'; return;
    }
    wrap.innerHTML = `<div class="table-wrap"><table>
      <thead><tr><th>Timestamp</th><th>Temperature</th></tr></thead>
      <tbody>${data.slice().reverse().map(d =>
        `<tr><td>${d.ts}</td><td>${fmtNum(d.t, 2)}°C</td></tr>`
      ).join('')}</tbody></table></div>`;

  } else {
    const data = await GET('/api/logs/errors');
    if (!Array.isArray(data) || !data.length) {
      wrap.innerHTML = '<p class="empty-msg">No errors</p>'; return;
    }
    wrap.innerHTML = `<div class="table-wrap"><table>
      <thead><tr><th>Timestamp</th><th>Message</th></tr></thead>
      <tbody>${data.slice().reverse().map(d =>
        `<tr><td>${d.ts}</td><td>${d.msg}</td></tr>`
      ).join('')}</tbody></table></div>`;
  }
}

function exportCsv(type) {
  window.location.href = `/api/logs/${type}/csv`;
}

// ── Settings tab ───────────────────────────────────────────────────────────────
async function loadSettings() {
  const data = await GET('/api/settings');
  S.settings = data;
}

function renderSettings() {
  const d = S.settings;
  if (!d) return;
  $('set-name').value          = d.systemName       || '';
  $('set-max-dose').value      = d.maxDailyDoseMl   || 50;
  $('set-delay').value         = d.doseDelaySec     || 5;
  $('set-ntp').value           = d.ntpServer        || 'pool.ntp.org';
  $('set-temp-enabled').checked= d.tempEnabled      !== false;
  $('set-temp-unit').value     = d.tempUnit         || 'C';
  $('set-temp-min').value      = d.tempAlertMin     || 22;
  $('set-temp-max').value      = d.tempAlertMax     || 30;
  $('set-temp-interval').value = d.tempIntervalSec  || 30;
}

async function saveSettings() {
  const body = {
    systemName:     $('set-name').value.trim(),
    maxDailyDoseMl: parseFloat($('set-max-dose').value),
    doseDelaySec:   parseInt($('set-delay').value),
    ntpServer:      $('set-ntp').value.trim(),
    tempEnabled:    $('set-temp-enabled').checked,
    tempUnit:       $('set-temp-unit').value,
    tempAlertMin:   parseFloat($('set-temp-min').value),
    tempAlertMax:   parseFloat($('set-temp-max').value),
    tempIntervalSec:parseInt($('set-temp-interval').value),
  };
  const res = await POST('/api/settings', body);
  if (res.systemName) {
    S.settings = res;
    toast('Settings saved', 'ok');
  } else {
    toast(res.error || 'Save failed', 'err');
  }
}

async function factoryReset() {
  if (!confirm('Factory reset? All config and logs will be erased and device will reboot.')) return;
  await POST('/api/reset');
  toast('Resetting…', 'ok');
}

async function reconfigureWifi() {
  if (!confirm('This will erase WiFi credentials and reboot into setup mode.')) return;
  await POST('/api/wifi/reset');
  toast('Rebooting…', 'ok');
}

// ── Modal helpers ──────────────────────────────────────────────────────────────
function openModal(id)  { $(id).classList.add('open'); }
function closeModal(id) { $(id).classList.remove('open'); }

// Close modal on overlay click
document.addEventListener('click', e => {
  if (e.target.classList.contains('modal-overlay')) {
    e.target.classList.remove('open');
  }
});

// ── Auto-refresh ───────────────────────────────────────────────────────────────
setInterval(async () => {
  await updateStatus();
  await loadRecentDoses();
  updateNextDose();
}, 5000);

setInterval(async () => {
  await loadTempChart();
}, 30000);

// ── Boot ───────────────────────────────────────────────────────────────────────
async function boot() {
  await loadPumps();
  await loadSchedules();
  await loadSettings();
  await updateStatus();
  renderDoseControls();
  updateNextDose();
  await loadRecentDoses();

  // Try to load Chart.js and render chart
  if (typeof Chart !== 'undefined') {
    await loadTempChart();
  }

  showTab('dashboard');
}

document.addEventListener('DOMContentLoaded', boot);
