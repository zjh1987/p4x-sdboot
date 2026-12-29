/* P4X AppHub web IDE - vanilla JS, no external dependencies. */
'use strict';

const $ = (sel) => document.querySelector(sel);
const $$ = (sel) => Array.from(document.querySelectorAll(sel));
const enc = encodeURIComponent;

const S = {
  info: null,
  apps: [],
  current: '',
  running: false,
  tab: 'overview',
  logSeq: 0,
  logBusy: false,
  logs: [],
  fsPath: '/sdcard/apps',
  editing: null,
  tick: 0,
};

/* ------------------------------------------------------------- utilities */

function esc(s) {
  return String(s == null ? '' : s)
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}

function fmtBytes(n) {
  n = Number(n) || 0;
  if (n < 1024) return n + ' B';
  if (n < 1024 * 1024) return (n / 1024).toFixed(1) + ' KB';
  if (n < 1024 * 1024 * 1024) return (n / 1024 / 1024).toFixed(2) + ' MB';
  return (n / 1024 / 1024 / 1024).toFixed(2) + ' GB';
}

function fmtDuration(ms) {
  const s = Math.floor((Number(ms) || 0) / 1000);
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  const sec = s % 60;
  if (h > 0) return `${h}h ${m}m ${sec}s`;
  if (m > 0) return `${m}m ${sec}s`;
  return `${sec}s`;
}

function fmtTime(ms) {
  const s = Math.floor((Number(ms) || 0) / 1000);
  const m = Math.floor(s / 60);
  const sec = s % 60;
  const h = Math.floor(m / 60);
  const mm = String(m % 60).padStart(2, '0');
  const ss = String(sec).padStart(2, '0');
  return h > 0 ? `${h}:${mm}:${ss}` : `${mm}:${ss}`;
}

function firstChar(s) {
  if (!s) return '?';
  const ch = Array.from(String(s))[0];
  return ch ? ch.toUpperCase() : '?';
}

let toastTimer = null;
function toast(msg, kind) {
  const el = $('#toast');
  el.textContent = msg;
  el.className = 'toast show' + (kind ? ' ' + kind : '');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => { el.className = 'toast'; }, 3200);
}

async function apiGet(path) {
  const res = await fetch(path, { cache: 'no-store' });
  let data = null;
  try { data = await res.json(); } catch (e) { /* not json */ }
  if (!res.ok) throw new Error((data && data.error) || `HTTP ${res.status}`);
  return data;
}

async function apiSend(method, path, body, contentType) {
  const opts = { method, headers: {} };
  if (body !== undefined && body !== null) {
    opts.body = body;
    if (contentType) opts.headers['Content-Type'] = contentType;
  }
  const res = await fetch(path, opts);
  let data = null;
  try { data = await res.json(); } catch (e) { /* not json */ }
  if (!res.ok) throw new Error((data && data.error) || `HTTP ${res.status}`);
  return data;
}

async function uploadRaw(url, blob) {
  const res = await fetch(url, { method: 'PUT', body: blob });
  let data = null;
  try { data = await res.json(); } catch (e) { /* not json */ }
  if (!res.ok) throw new Error((data && data.error) || `HTTP ${res.status}`);
  return data;
}

function joinPath(dir, name) {
  if (dir.endsWith('/')) return dir + name;
  return dir + '/' + name;
}

function dirname(path) {
  const i = path.lastIndexOf('/');
  if (i <= 0) return '/';
  return path.slice(0, i);
}

const TEXT_EXT = ['.lua', '.txt', '.json', '.md', '.info', '.html', '.htm', '.css',
  '.js', '.csv', '.log', '.conf', '.ini', '.sh', '.py', '.xml', '.yaml', '.yml'];

function isTextFile(name) {
  const lower = name.toLowerCase();
  return TEXT_EXT.some((ext) => lower.endsWith(ext));
}

/* ------------------------------------------------------------------ tabs */

function switchTab(name) {
  S.tab = name;
  $$('#tabs button').forEach((b) => b.classList.toggle('active', b.dataset.tab === name));
  $$('.tab').forEach((sec) => sec.classList.toggle('active', sec.id === 'tab-' + name));
  if (name === 'overview') { loadInfo().catch(() => {}); refreshScreen(); }
  if (name === 'apps') loadApps().catch((e) => toast(e.message, 'err'));
  if (name === 'code') loadCode().catch((e) => toast(e.message, 'err'));
  if (name === 'files') loadDir(S.fsPath).catch((e) => toast(e.message, 'err'));
  if (name === 'logs') pollLogs();
}

/* -------------------------------------------------------------- overview */

async function loadInfo() {
  const info = await apiGet('/api/system/info');
  S.info = info;
  S.current = info.current || '';
  S.running = !!info.running;

  $('#ov-url').textContent = info.url || '—';
  $('#ov-net').textContent = info.link_up
    ? `以太网 ${info.speed_mbps} Mbps · MAC ${info.mac}`
    : (info.ip ? '已获取 IP' : '未连接网线');
  $('#ov-ver').textContent = info.name + ' ' + info.version;
  $('#ov-idf').textContent = info.idf || '—';
  $('#ov-lua').textContent = info.lua || '—';
  $('#ov-uptime').textContent = fmtDuration(info.uptime_ms);
  $('#ov-ip').textContent = info.ip || '—';
  $('#ov-mac').textContent = info.mac || '—';
  $('#ov-link').textContent = info.link_up ? `${info.speed_mbps} Mbps` : '未连接';
  $('#ov-gw').textContent = info.gw || '—';
  $('#ov-sd').textContent = info.sd && info.sd.mounted ? '已挂载' : '未挂载';
  $('#ov-sd').style.color = info.sd && info.sd.mounted ? 'var(--accent)' : 'var(--danger)';
  $('#ov-sd-size').textContent = info.sd && info.sd.mounted
    ? `${fmtBytes(info.sd.free_mb * 1024 * 1024)} 可用 / ${fmtBytes(info.sd.total_mb * 1024 * 1024)}`
    : '—';
  $('#ov-apps').textContent = (info.app_count != null ? info.app_count : 0) + ' 个';
  $('#ov-heap').textContent = fmtBytes(info.heap_free);
  $('#ov-psram').textContent = fmtBytes(info.psram_free);
  $('#ov-cur').textContent = info.running ? (info.current || '（未知）') : '空闲';

  const chipNet = $('#chip-net');
  chipNet.textContent = info.ip ? `IP ${info.ip}` : (info.link_up ? '等待 IP' : '未联网');
  chipNet.className = 'chip ' + (info.ip ? 'ok' : (info.link_up ? 'warn' : 'bad'));

  const chipSd = $('#chip-sd');
  const sdOk = info.sd && info.sd.mounted;
  chipSd.textContent = sdOk ? `SD ${Math.round(info.sd.free_mb / 1024)}GB 可用` : 'SD 未挂载';
  chipSd.className = 'chip ' + (sdOk ? 'ok' : 'bad');

  const chipApp = $('#chip-app');
  chipApp.textContent = info.running ? `运行中: ${info.current}` : '空闲';
  chipApp.className = 'chip ' + (info.running ? 'ok' : '');

  $('#btn-stop-app').disabled = !info.running;
}

function refreshScreen() {
  const img = $('#screen-img');
  if (!img) return;
  img.src = '/api/screen.bmp?t=' + Date.now();
}

/* ------------------------------------------------------------------ apps */

async function loadApps() {
  const r = await apiGet('/api/apps');
  S.apps = r.apps || [];
  S.current = r.current || '';
  S.running = !!r.running;
  renderApps();
}

function renderApps() {
  const box = $('#apps-list');
  box.innerHTML = '';
  if (!S.apps.length) {
    box.innerHTML = '<div class="empty">SD 卡上还没有应用。点击上方“新建应用”或上传 ZIP 开始。</div>';
    return;
  }
  for (const a of S.apps) {
    const live = a.id === S.current && S.running;
    const card = document.createElement('div');
    card.className = 'app-card' + (live ? ' running' : '');
    const icon = a.has_icon
      ? `<img src="/api/apps/icon?id=${enc(a.id)}" alt="" onerror="this.remove()">`
      : esc(firstChar(a.name));
    card.innerHTML = `
      <div class="app-head">
        <div class="app-icon">${icon}</div>
        <div class="app-title">
          <b>${esc(a.name)}</b>
          <span>${esc(a.id)} · v${esc(a.version || '0')}</span>
        </div>
      </div>
      <div class="app-desc">${esc(a.description || '（无描述）')}</div>
      <div class="app-meta">
        <span class="tag">${fmtBytes(a.size)}</span>
        <span class="tag">${a.files} 个文件</span>
        ${a.kind ? `<span class="tag">${esc(a.kind)}</span>` : ''}
        ${live ? '<span class="tag live">运行中</span>' : ''}
      </div>
      <div class="app-actions">
        <button class="btn small primary" data-act="run">运行</button>
        ${live ? '<button class="btn small danger" data-act="stop">停止</button>' : ''}
        <button class="btn small" data-act="edit">编辑入口</button>
        <button class="btn small" data-act="files">文件</button>
        <button class="btn small danger" data-act="del">删除</button>
      </div>`;
    card.querySelectorAll('button').forEach((btn) => {
      btn.addEventListener('click', () => appAction(a, btn.dataset.act).catch((e) => toast(e.message, 'err')));
    });
    box.appendChild(card);
  }
}

async function appAction(a, act) {
  if (act === 'run') {
    await apiSend('POST', '/api/apps/launch?id=' + enc(a.id));
    toast('已启动应用：' + a.name, 'ok');
    await loadApps();
    await loadInfo().catch(() => {});
  } else if (act === 'stop') {
    await apiSend('POST', '/api/apps/stop');
    toast('已停止应用', 'ok');
    await loadApps();
    await loadInfo().catch(() => {});
  } else if (act === 'edit') {
    await openEditorFor(joinPath(a.dir, a.entry));
  } else if (act === 'files') {
    switchTab('files');
    await loadDir(a.dir);
  } else if (act === 'del') {
    if (!confirm(`确定删除应用“${a.name}”(${a.id})？\n该操作会删除 SD 卡上的 /sdcard/apps/${a.id} 目录。`)) return;
    await apiSend('DELETE', '/api/apps?id=' + enc(a.id));
    toast('已删除应用 ' + a.id, 'ok');
    await loadApps();
    await loadInfo().catch(() => {});
  }
}

async function createApp() {
  const id = $('#new-id').value.trim();
  const name = $('#new-name').value.trim();
  if (!id) { toast('请填写应用 ID', 'err'); return; }
  if (!/^[A-Za-z0-9_-]+$/.test(id)) { toast('应用 ID 只能包含字母、数字、_ 和 -', 'err'); return; }
  const r = await apiSend('POST', `/api/apps/create?id=${enc(id)}&name=${enc(name || id)}`);
  $('#new-id').value = '';
  $('#new-name').value = '';
  toast('已创建应用 ' + r.id, 'ok');
  await loadApps();
  await openEditorFor(`/sdcard/apps/${r.id}/main.lua`);
}

async function installZip(file) {
  const safe = file.name.replace(/[^\w.\-]+/g, '_');
  const dest = '/sd/upload/' + safe;
  toast('正在上传 ' + file.name + ' …');
  await uploadRaw('/api/fs/upload?path=' + enc(dest), file);
  let r;
  try {
    r = await apiSend('POST', '/api/apps/install-zip?path=' + enc(dest));
  } catch (err) {
    if (String(err.message).indexOf('exists') >= 0 &&
        confirm('应用已存在，是否覆盖安装？')) {
      r = await apiSend('POST', '/api/apps/install-zip?path=' + enc(dest) + '&overwrite=1');
    } else {
      throw err;
    }
  }
  toast(`已安装应用 ${r.id}（${r.files} 个文件）`, 'ok');
  await loadApps();
  await loadInfo().catch(() => {});
}

/* ------------------------------------------------------------------ code */

const TEMPLATES = {
  hello: `-- Hello 世界：显示文字并每秒更新计数
local root = lv_scr_act()
lv_obj_clean(root)
lv_obj_set_style_bg_color(root, 0x0F1218, 0)
lv_obj_set_style_bg_opa(root, 255, 0)

local title = lv_label_create(root)
lv_label_set_text(title, "你好，P4X AppHub！")
lv_obj_set_style_text_color(title, 0xFFFFFF, 0)
lv_obj_set_style_text_font(title, LV_FONT_P4X_24, 0)
lv_obj_align(title, LV_ALIGN_CENTER, 0, -30)

local tick = 0
local sub = lv_label_create(root)
lv_label_set_text(sub, "tick: 0")
lv_obj_set_style_text_color(sub, 0x24D6B5, 0)
lv_obj_set_style_text_font(sub, LV_FONT_MONTSERRAT_20, 0)
lv_obj_align(sub, LV_ALIGN_CENTER, 0, 20)

local t = tmr.create()
t:alarm(1000, tmr.ALARM_AUTO, function()
  tick = tick + 1
  lv_label_set_text(sub, "tick: " .. tick)
end)
`,
  clock: `-- 数字时钟（设备获取 IP 后会自动 NTP 对时，中国时区）
local root = lv_scr_act()
lv_obj_clean(root)
lv_obj_set_style_bg_color(root, 0x000000, 0)
lv_obj_set_style_bg_opa(root, 255, 0)

local time_lbl = lv_label_create(root)
lv_label_set_text(time_lbl, "00:00:00")
lv_obj_set_style_text_color(time_lbl, 0x24D6B5, 0)
lv_obj_set_style_text_font(time_lbl, LV_FONT_MONTSERRAT_48, 0)
lv_obj_align(time_lbl, LV_ALIGN_CENTER, 0, -20)

local date_lbl = lv_label_create(root)
lv_label_set_text(date_lbl, "----/--/--")
lv_obj_set_style_text_color(date_lbl, 0x8E9BB2, 0)
lv_obj_set_style_text_font(date_lbl, LV_FONT_MONTSERRAT_20, 0)
lv_obj_align(date_lbl, LV_ALIGN_CENTER, 0, 40)

local t = tmr.create()
t:alarm(500, tmr.ALARM_AUTO, function()
  local lt = sys.localtime()
  if lt then
    lv_label_set_text(time_lbl, string.format("%02d:%02d:%02d", lt.hour, lt.min, lt.sec))
    lv_label_set_text(date_lbl, string.format("%04d-%02d-%02d", lt.year, lt.month, lt.day))
  end
end)
`,
  sysinfo: `-- 系统信息面板
local root = lv_scr_act()
lv_obj_clean(root)
lv_obj_set_style_bg_color(root, 0x0F1218, 0)
lv_obj_set_style_bg_opa(root, 255, 0)

local title = lv_label_create(root)
lv_label_set_text(title, "系统信息")
lv_obj_set_style_text_color(title, 0xFFFFFF, 0)
lv_obj_set_style_text_font(title, LV_FONT_P4X_24, 0)
lv_obj_set_pos(title, 20, 16)

local body = lv_label_create(root)
lv_obj_set_style_text_color(body, 0xC7D2E5, 0)
lv_obj_set_style_text_font(body, LV_FONT_MONTSERRAT_16, 0)
lv_obj_set_pos(body, 20, 64)

local function refresh()
  local info = sys.info()
  local _, psram = sys.heap()
  lv_label_set_text(body, string.format(
    "IP: %s\\nMAC: %s\\nFirmware: %s\\nHeap: %d KB\\nPSRAM free: %d KB\\nSD: %s (%d MB free)\\nUptime: %d s",
    info.ip, info.mac, info.version,
    math.floor(info.heap_free / 1024),
    math.floor(psram / 1024),
    info.sd_mounted and "mounted" or "missing",
    info.sd_free_mb,
    math.floor(info.uptime_ms / 1000)))
end
refresh()
local t = tmr.create()
t:alarm(1000, tmr.ALARM_AUTO, refresh)
`,
  touch: `-- 触摸点击计数
local root = lv_scr_act()
lv_obj_clean(root)
lv_obj_set_style_bg_color(root, 0x0F1218, 0)
lv_obj_set_style_bg_opa(root, 255, 0)

local btn = lv_button_create(root)
lv_obj_set_size(btn, 240, 90)
lv_obj_align(btn, LV_ALIGN_CENTER, 0, 0)
lv_obj_set_style_bg_color(btn, 0x24D6B5, 0)
lv_obj_set_style_bg_opa(btn, 255, 0)
lv_obj_set_style_radius(btn, 20, 0)

local count = 0
local lbl = lv_label_create(btn)
lv_label_set_text(lbl, "点我: 0")
lv_obj_set_style_text_color(lbl, 0x06201C, 0)
lv_obj_set_style_text_font(lbl, LV_FONT_P4X_24, 0)
lv_obj_center(lbl)

lv_obj_add_event_cb(btn, function(evt)
  if evt == LV_EVENT_CLICKED then
    count = count + 1
    lv_label_set_text(lbl, "点我: " .. count)
  end
end, LV_EVENT_CLICKED)
`,
};

async function loadCode() {
  const res = await fetch('/api/code/read', { cache: 'no-store' });
  $('#code-editor').value = await res.text();
}

async function saveCode() {
  const code = $('#code-editor').value;
  const r = await apiSend('POST', '/api/code/save', code, 'text/plain; charset=utf-8');
  toast(`已保存（${fmtBytes(r.size)}）`, 'ok');
}

async function runCode() {
  const code = $('#code-editor').value;
  await apiSend('POST', '/api/code/run', code, 'text/plain; charset=utf-8');
  toast('DevRun 已启动，可在“概览 → 屏幕预览”查看', 'ok');
  loadInfo().catch(() => {});
}

/* ----------------------------------------------------------------- files */

async function loadDir(path) {
  const r = await apiGet('/api/fs/list?path=' + enc(path));
  S.fsPath = r.path;
  $('#fs-path').value = r.path;
  const tbody = $('#fs-table tbody');
  tbody.innerHTML = '';
  if (!r.entries.length) {
    tbody.innerHTML = '<tr><td colspan="4" class="muted">空目录</td></tr>';
    return;
  }
  for (const e of r.entries) {
    const tr = document.createElement('tr');
    const isDir = e.type === 'dir';
    tr.innerHTML = `
      <td><span class="fname ${isDir ? 'dir' : ''}" data-act="open"><span class="ficon">${isDir ? '📁' : '📄'}</span>${esc(e.name)}</span></td>
      <td class="muted">${isDir ? '文件夹' : '文件'}</td>
      <td class="muted">${isDir ? '—' : fmtBytes(e.size)}</td>
      <td><div class="inline-form">
        ${isDir ? '' : `<button class="btn small" data-act="edit">编辑</button>`}
        ${isDir ? '' : `<a class="btn small" href="/api/fs/read?path=${enc(e.path)}" download="${esc(e.name)}">下载</a>`}
        <button class="btn small" data-act="rename">重命名</button>
        <button class="btn small danger" data-act="del">删除</button>
      </div></td>`;
    tr.querySelectorAll('[data-act]').forEach((el) => {
      el.addEventListener('click', (ev) => {
        ev.preventDefault();
        fsAction(e, el.dataset.act).catch((err) => toast(err.message, 'err'));
      });
    });
    tbody.appendChild(tr);
  }
}

async function fsAction(e, act) {
  if (act === 'open') {
    if (e.type === 'dir') {
      await loadDir(e.path);
    } else if (isTextFile(e.name)) {
      await openEditorFor(e.path);
    } else {
      window.location.href = '/api/fs/read?path=' + enc(e.path);
    }
  } else if (act === 'edit') {
    await openEditorFor(e.path);
  } else if (act === 'rename') {
    const nn = prompt('新名称：', e.name);
    if (!nn || nn === e.name) return;
    if (/[\/\\]/.test(nn)) { toast('名称不能包含斜杠', 'err'); return; }
    await apiSend('POST', `/api/fs/rename?from=${enc(e.path)}&to=${enc(joinPath(S.fsPath, nn))}`);
    toast('已重命名', 'ok');
    await loadDir(S.fsPath);
  } else if (act === 'del') {
    if (!confirm(`确定删除“${e.name}”？`)) return;
    if (e.type === 'dir') {
      await apiSend('DELETE', `/api/fs/rmdir?path=${enc(e.path)}&recursive=1`);
    } else {
      await apiSend('DELETE', `/api/fs/remove?path=${enc(e.path)}`);
    }
    toast('已删除', 'ok');
    await loadDir(S.fsPath);
  }
}

async function openEditorFor(path) {
  const res = await fetch('/api/fs/read?path=' + enc(path), { cache: 'no-store' });
  if (!res.ok) {
    let msg = `HTTP ${res.status}`;
    try { const j = await res.json(); msg = j.error || msg; } catch (err) { /* ignore */ }
    throw new Error(msg);
  }
  const text = await res.text();
  S.editing = path;
  $('#fs-editor-name').textContent = '编辑 · ' + path;
  $('#fs-editor').value = text;
  $('#fs-editor-card').classList.remove('hidden');
  switchTabQuiet('files');
  $('#fs-path').value = dirname(path);
  loadDir(dirname(path)).catch(() => {});
  $('#fs-editor-card').scrollIntoView({ behavior: 'smooth', block: 'start' });
}

function switchTabQuiet(name) {
  S.tab = name;
  $$('#tabs button').forEach((b) => b.classList.toggle('active', b.dataset.tab === name));
  $$('.tab').forEach((sec) => sec.classList.toggle('active', sec.id === 'tab-' + name));
}

async function saveEditor() {
  if (!S.editing) return;
  const text = $('#fs-editor').value;
  await uploadRaw('/api/fs/upload?path=' + enc(S.editing), new Blob([text], { type: 'text/plain' }));
  toast('已保存 ' + S.editing, 'ok');
  if (S.tab === 'files') loadDir(S.fsPath).catch(() => {});
  loadApps().catch(() => {});
}

async function uploadFilesToDir(files) {
  for (const f of files) {
    const dest = joinPath(S.fsPath, f.name);
    await uploadRaw('/api/fs/upload?path=' + enc(dest), f);
  }
  toast(`已上传 ${files.length} 个文件`, 'ok');
  await loadDir(S.fsPath);
}

/* ------------------------------------------------------------------ logs */

function appendLogLine(l) {
  const make = () => {
    const div = document.createElement('div');
    div.className = 'log-line';
    div.innerHTML = `<span class="t">${fmtTime(l.ms)}</span><span class="lv-${esc(l.level)}">${esc(l.text)}</span>`;
    return div;
  };
  const all = $('#all-logs');
  all.appendChild(make());
  while (all.children.length > 600) all.removeChild(all.firstChild);
  all.scrollTop = all.scrollHeight;

  const code = $('#code-logs');
  code.appendChild(make());
  while (code.children.length > 400) code.removeChild(code.firstChild);
  code.scrollTop = code.scrollHeight;
}

async function initLogs() {
  try {
    const r = await apiGet('/api/logs?limit=200');
    S.logSeq = r.next || 0;
    for (const l of r.lines || []) {
      S.logs.push(l);
      appendLogLine(l);
    }
  } catch (e) { /* ignore */ }
}

async function pollLogs() {
  if (S.logBusy) return;
  S.logBusy = true;
  try {
    const r = await apiGet('/api/logs?since=' + S.logSeq);
    if (r.lines && r.lines.length) {
      S.logSeq = r.next;
      for (const l of r.lines) {
        S.logs.push(l);
        appendLogLine(l);
      }
      if (S.logs.length > 800) S.logs = S.logs.slice(-800);
    }
  } catch (e) { /* device busy / rebooting */ }
  S.logBusy = false;
}

/* ------------------------------------------------------------------ init */

function bindEvents() {
  $$('#tabs button').forEach((b) => b.addEventListener('click', () => switchTab(b.dataset.tab)));

  $('#ov-url').addEventListener('click', async () => {
    const t = $('#ov-url').textContent;
    if (!t || t === '—') return;
    try { await navigator.clipboard.writeText(t); toast('已复制地址 ' + t, 'ok'); } catch (e) { /* ignore */ }
  });

  $('#btn-stop-app').addEventListener('click', async () => {
    try {
      await apiSend('POST', '/api/apps/stop');
      toast('已停止应用', 'ok');
      loadInfo().catch(() => {});
    } catch (e) { toast(e.message, 'err'); }
  });

  $('#btn-rescan').addEventListener('click', async () => {
    try {
      const r = await apiSend('POST', '/api/apps/rescan');
      toast(`已重新扫描：${r.count} 个应用`, 'ok');
      loadInfo().catch(() => {});
      loadApps().catch(() => {});
    } catch (e) { toast(e.message, 'err'); }
  });

  $('#btn-reboot').addEventListener('click', async () => {
    if (!confirm('确定重启设备？重启后会回到多系统启动菜单。')) return;
    try {
      await apiSend('POST', '/api/system/reboot');
      toast('设备正在重启…');
    } catch (e) { toast(e.message, 'err'); }
  });

  $('#btn-create-app').addEventListener('click', () => createApp().catch((e) => toast(e.message, 'err')));
  $('#btn-apps-refresh').addEventListener('click', () => loadApps().catch((e) => toast(e.message, 'err')));
  $('#btn-pick-zip').addEventListener('click', () => $('#zip-file').click());
  $('#zip-file').addEventListener('change', (ev) => {
    const f = ev.target.files[0];
    ev.target.value = '';
    if (f) installZip(f).catch((e) => toast('安装失败: ' + e.message, 'err'));
  });

  $('#btn-code-reload').addEventListener('click', () => loadCode().then(() => toast('已重新载入')).catch((e) => toast(e.message, 'err')));
  $('#btn-code-save').addEventListener('click', () => saveCode().catch((e) => toast(e.message, 'err')));
  $('#btn-code-run').addEventListener('click', () => runCode().catch((e) => toast(e.message, 'err')));
  $('#code-template').addEventListener('change', (ev) => {
    const key = ev.target.value;
    ev.target.value = '';
    if (!key || !TEMPLATES[key]) return;
    const ed = $('#code-editor');
    if (ed.value.trim() && !confirm('用模板替换当前编辑器内容？')) return;
    ed.value = TEMPLATES[key];
    ed.focus();
  });
  $('#btn-code-log-clear').addEventListener('click', () => { $('#code-logs').innerHTML = ''; });
  $('#btn-logs-clear').addEventListener('click', () => { $('#all-logs').innerHTML = ''; });

  $('#btn-fs-up').addEventListener('click', () => {
    const p = $('#fs-path').value.trim() || S.fsPath;
    const up = dirname(p);
    loadDir(up.length < 6 ? '/sdcard' : up).catch((e) => toast(e.message, 'err'));
  });
  $('#btn-fs-go').addEventListener('click', () => loadDir($('#fs-path').value.trim()).catch((e) => toast(e.message, 'err')));
  $('#fs-path').addEventListener('keydown', (ev) => {
    if (ev.key === 'Enter') loadDir($('#fs-path').value.trim()).catch((e) => toast(e.message, 'err'));
  });
  $('#btn-fs-refresh').addEventListener('click', () => loadDir($('#fs-path').value.trim() || S.fsPath).catch((e) => toast(e.message, 'err')));
  $('#btn-fs-mkdir').addEventListener('click', async () => {
    const name = prompt('新文件夹名称：');
    if (!name) return;
    if (/[\/\\]/.test(name)) { toast('名称不能包含斜杠', 'err'); return; }
    try {
      await apiSend('POST', '/api/fs/mkdir?path=' + enc(joinPath(S.fsPath, name)));
      toast('已创建文件夹', 'ok');
      loadDir(S.fsPath).catch(() => {});
    } catch (e) { toast(e.message, 'err'); }
  });
  $('#btn-fs-upload').addEventListener('click', () => $('#fs-upload-input').click());
  $('#fs-upload-input').addEventListener('change', (ev) => {
    const files = Array.from(ev.target.files || []);
    ev.target.value = '';
    if (files.length) uploadFilesToDir(files).catch((e) => toast('上传失败: ' + e.message, 'err'));
  });
  $('#btn-fs-save').addEventListener('click', () => saveEditor().catch((e) => toast(e.message, 'err')));
  $('#btn-fs-close').addEventListener('click', () => {
    $('#fs-editor-card').classList.add('hidden');
    S.editing = null;
  });

  // Ctrl+S inside editors saves.
  document.addEventListener('keydown', (ev) => {
    if ((ev.ctrlKey || ev.metaKey) && ev.key.toLowerCase() === 's') {
      if (document.activeElement === $('#code-editor')) {
        ev.preventDefault();
        saveCode().catch((e) => toast(e.message, 'err'));
      } else if (document.activeElement === $('#fs-editor')) {
        ev.preventDefault();
        saveEditor().catch((e) => toast(e.message, 'err'));
      }
    }
  });
}

function startTimers() {
  setInterval(() => {
    if (S.tab === 'overview' && $('#screen-auto').checked) refreshScreen();
  }, 2000);

  setInterval(() => {
    pollLogs();
    if (S.tab === 'overview' || S.tab === 'apps') {
      loadInfo().catch(() => {});
    }
  }, 1500);
}

async function main() {
  bindEvents();
  await initLogs();
  await loadInfo().catch((e) => toast('无法连接设备: ' + e.message, 'err'));
  await loadApps().catch(() => {});
  await loadCode().catch(() => {});
  refreshScreen();
  startTimers();
}

main();
