#!/usr/bin/env node
// Deterministic browser-policy regressions using the production client.
// This is a DOM/API double, not Safari, Windows, native input or media acceptance.
import assert from 'node:assert/strict';
import vm from 'node:vm';
import { readFile } from 'node:fs/promises';
const sources = await Promise.all(['controls.js', 'input.js', 'session.js', 'app.js'].map(name =>
  readFile(new URL(`../app/browser/${name}`, import.meta.url), 'utf8')));
const checks = [];
const check = (name, value) => { assert.ok(value, name); checks.push(name); };
const tick = () => new Promise(resolve => setImmediate(resolve));
async function fixture({ audio = true, play = async () => {}, codecs, capabilities = { resize: true, liveQuality: true, clipboard: true, zoomChoices: [1] }, paired: initialPaired = true, clipboardApi, supportsAriaNotify = false } = {}) {
  const announcements = [];
  class Element extends EventTarget {
    constructor(id = '') { super(); this.id = id; this.dataset = {}; this.hidden = false; this.value = ''; this.checked = false;
      this.parentElement = { hidden: false }; this.paused = true; this.muted = false; this.srcObject = null;
      this.attrs = new Map(); this.popoverOpen = false; this.popoverCalls = []; }
    setAttribute(name, value) { this.attrs.set(name, String(value)); }
    getAttribute(name) { return this.attrs.get(name) ?? null; }
    removeAttribute(name) { this.attrs.delete(name); }
    contains(node) { return node === this || (this.id === 'notice-region' && (node?.id === 'notice' || node?.id === 'notice-dismiss')); }
    showPopover() { this.popoverOpen = true; this.popoverCalls.push('show'); }
    hidePopover() { this.popoverOpen = false; this.popoverCalls.push('hide'); }
    before() {}
    after() {}
    focus() { document.activeElement = this; this.focusCount = (this.focusCount || 0) + 1; }
    select() { this.selected = true; }
    click() { this.dispatchEvent(new Event('click', { cancelable: true })); }
    setPointerCapture() {}
    hasPointerCapture() { return false; }
    releasePointerCapture() {}
    requestSubmit() { this.dispatchEvent(new Event('submit', { cancelable: true })); }
    getBoundingClientRect() { return { width: 960, height: 540, left: 0, top: 0 }; }
    replaceChildren() {}
    querySelector() { return null; }
    querySelectorAll() { return []; }
    pause() { this.paused = true; }
    async play() {
      if (!this.srcObject) return;
      await play(this);
      if (this.srcObject) { this.paused = false; this.videoWidth = 960; this.videoHeight = 540; this.dispatchEvent(new Event('playing')); }
    }
  }
  const elements = new Map();
  const get = id => { if (!elements.has(id)) elements.set(id, new Element(id)); return elements.get(id); };
  get('access-code').value = '123456'; get('request-audio').checked = audio;
  get('display-mode').value = '0'; get('quality').value = 'balanced'; get('session-quality').value = 'balanced';
  get('touch-mode').value = 'trackpad';
  const document = new EventTarget(); Object.assign(document, { body: { dataset: {} }, hidden: false, fullscreenElement: null,
    activeElement: null, getElementById: get, createElement: () => new Element() });
  if (supportsAriaNotify) document.ariaNotify = text => announcements.push(text);
  const window = new EventTarget();
  const queries = [], timers = new Map(), intervals = new Map(), requests = [], peers = [], frames = [];
  const storage = new Map();
  const keyboardCalls = [];
  let nextTimer = 0, paired = initialPaired, remoteClipboard = '', failQuality = false;
  class Peer {
    constructor() { peers.push(this); this.iceGatheringState = 'complete'; this.localDescription = {}; this.receivers = []; this.statsReports = new Map(); }
    async setRemoteDescription() {
      const receiver = { playoutDelayHint: null, jitterBufferTarget: null };
      this.receivers.push(receiver);
      this.ontrack({ track: Object.assign(new EventTarget(), { kind: 'video' }), receiver });
    }
    getTransceivers() { return []; }
    async createAnswer() { return {}; }
    async setLocalDescription() {}
    async getStats() { return this.statsReports; }
    close() { this.closed = true; }
  }
  Object.assign(window, { DeskPortI18n: { t: (value, ...args) => value.replace(/%1/g, String(args[0] ?? '')), message: value => typeof value === 'string' ? value : value.literal }, isSecureContext: true, innerWidth: 960, innerHeight: 710, devicePixelRatio: 1,
    RTCPeerConnection: Peer, ResizeObserver: class { observe() {} }, visualViewport: new EventTarget(),
    matchMedia: query => { const value = Object.assign(new EventTarget(), { media: query }); queries.push(value); return value; } });
  if (codecs) window.RTCRtpReceiver = { getCapabilities: kind => ({ codecs: codecs[kind] }) };
  const fetch = async (url, options) => {
    const body = options.body && JSON.parse(options.body);
    requests.push({ url, method: options.method || 'GET', body });
    let data = { ok: true }, status = 200;
    if (url === '/api/resume' || url === '/api/login') {
      if (paired || url === '/api/login') data = { ok: true, csrfToken: 'synthetic-token', paired, pairing: paired ? { id: 'synthetic' } : null };
      else { status = 401; data = { ok: false, code: 'unpaired' }; }
    }
    if (url === '/api/login/tailnet') { status = 403; data = { ok: false, code: 'tailnet-unavailable' }; }
    if (url === '/api/status') data.capabilities = capabilities;
    if (url === '/api/session/start') Object.assign(data, { type: 'offer', sdp: 'synthetic-offer' });
    if (url === '/api/session/quality' && failQuality) { status = 409; data = { ok: false, code: 'busy' }; }
    if (url === '/api/session/clipboard') {
      if (options.method === 'POST') remoteClipboard = body.text;
      else if (remoteClipboard) data = { ok: true, text: remoteClipboard };
      else { status = 409; data = { ok: false, code: 'clipboard-empty' }; }
    }
    return { ok: status === 200, status, json: async () => data };
  };
  const navigator = {
    userAgent: 'fixture', platform: 'fixture',
    keyboard: {
      lock: async keys => { keyboardCalls.push(['lock', keys]); },
      unlock: () => { keyboardCalls.push(['unlock']); }
    },
    clipboard: clipboardApi || {
      written: '',
      async writeText(text) { this.written = text; },
      async readText() { return this.written; }
    }
  };
  const context = vm.createContext({ window, document, navigator,
    location: { protocol: 'https:' },
    localStorage: { getItem: k => storage.get(k) ?? null, setItem: (k, v) => storage.set(k, String(v)) },
    fetch, RTCPeerConnection: Peer, ResizeObserver: window.ResizeObserver, MediaStream: class { addTrack() {} },
    AbortController, TextEncoder, performance, queueMicrotask,
    requestAnimationFrame: fn => { frames.push(fn); return frames.length; },
    cancelAnimationFrame: () => { frames.length = 0; },
    setTimeout: (fn, ms) => { const id = ++nextTimer; timers.set(id, { fn, ms }); return id; },
    clearTimeout: id => timers.delete(id), setInterval: fn => { const id = ++nextTimer; intervals.set(id, fn); return id; },
    clearInterval: id => intervals.delete(id) });
  for (const script of sources) vm.runInContext(script, context);
  await tick();
  const dispatch = (target, type, props = {}) => target.dispatchEvent(Object.assign(new Event(type, { cancelable: true }), props));
  const connect = async () => { dispatch(get('login-form'), 'submit'); await tick(); await tick(); };
  const disconnect = async () => { dispatch(get('disconnect'), 'click'); await tick(); };
  const runResize = async () => { for (const [id, timer] of [...timers]) if (timer.ms <= 800) { timers.delete(id); timer.fn(); } await tick(); };
  const flushFrames = () => { while (frames.length) frames.shift()(); };
  const runAllTimers = async () => { for (const [id, timer] of [...timers]) { timers.delete(id); timer.fn(); } await tick(); };
  return { get, document, window, navigator, requests, peers, queries, storage, keyboardCalls, announcements, timers,
    connect, disconnect, dispatch, runResize, runAllTimers, flushFrames,
    setRemoteClipboard: v => { remoteClipboard = v; },
    setFailQuality: v => { failQuality = v; },
    runIntervals: async () => { for (const callback of intervals.values()) await callback(); await tick(); },
    heartbeat: async () => { for (const callback of intervals.values()) await callback(); await tick(); },
    revoke: () => { paired = false; } };
}

// A site may be configured to block even silent autoplay. Recovery needs a button
// in audio-free sessions too; no browser policy is disabled by these tests.
for (const audio of [false, true]) {
  let blocked = true;
  const f = await fixture({ audio, play: async () => { if (blocked) throw new DOMException('gesture required', 'NotAllowedError'); } });
  await f.connect();
  check(`blocked autoplay exposes a gesture with audio=${audio}`, !f.get('resume-audio').hidden && f.get('resume-audio').textContent.includes('Tap to play video'));
  check('blocked autoplay never claims streaming', f.get('connection-status').dataset.state === 'connecting');
  blocked = false; f.dispatch(f.get('resume-audio'), 'click'); await tick();
  check('user gesture recovers playback', f.get('connection-status').dataset.state === 'streaming' && f.get('resume-audio').hidden);
  await f.disconnect();
}
{
  const f = await fixture({ play: async video => { if (!video.muted) throw new DOMException('gesture required', 'NotAllowedError'); } });
  await f.connect();
  check('rejected sound preserves silent video and audio prompt', f.get('connection-status').dataset.state === 'streaming' && f.get('desktop-video').muted && !f.get('resume-audio').hidden);
  await f.disconnect();
}
{
  let rejectPlay;
  const f = await fixture({ play: () => new Promise((_, reject) => { rejectPlay = reject; }) });
  await f.connect(); await f.disconnect();
  rejectPlay(new DOMException('late policy decision', 'NotAllowedError')); await tick();
  check('late playback rejection cannot revive stopped media or prompt', f.get('connection-status').dataset.state === 'idle' && f.get('desktop-video').srcObject === null && f.get('resume-audio').hidden);
}
{
  const f = await fixture({ play: async () => { throw new DOMException('decoder unavailable', 'NotSupportedError'); } });
  await f.connect(); await tick();
  check('unsupported decoder reports codec guidance and releases reservation', f.get('connection-status').dataset.state === 'idle' && f.get('notice').textContent.includes('H.264') && f.requests.some(r => r.url === '/api/session/stop'));
}
{
  const f = await fixture(); await f.connect(); await f.runResize();
  f.window.devicePixelRatio = 2; f.dispatch(f.queries.at(-1), 'change'); await f.runResize();
  check('DPR-only change reports backing ratio without a CSS resize', f.requests.filter(r => r.url === '/api/session/resize').at(-1)?.body.viewport.ratio === 2);
  f.window.devicePixelRatio = 1; f.dispatch(f.queries.at(-1), 'change'); await f.runResize();
  check('DPR watcher rearms for the return display', f.requests.filter(r => r.url === '/api/session/resize').at(-1)?.body.viewport.ratio === 1);
  const before = f.requests.length; f.dispatch(f.queries[0], 'change'); await f.runResize();
  check('old density query no longer triggers requests', f.requests.length === before);
  f.document.hidden = true; f.window.devicePixelRatio = 2;
  f.dispatch(f.queries.at(-1), 'change'); await f.runResize();
  f.document.hidden = false; f.dispatch(f.document, 'visibilitychange'); await f.runResize();
  check('foreground return resamples density changes deferred while hidden', f.requests.filter(r => r.url === '/api/session/resize').at(-1)?.body.viewport.ratio === 2);
  f.dispatch(f.window, 'blur'); await tick();
  check('window blur sends release before further input', f.requests.some(r => r.url === '/api/session/input' && r.body.event.type === 'release'));
  f.get('remote-text').value = 'synthetic draft'; f.dispatch(f.get('remote-text'), 'compositionstart');
  await f.disconnect(); await f.connect();
  f.get('remote-text').value = 'synthetic new session'; f.dispatch(f.get('text-panel'), 'submit'); await tick();
  check('interrupted composition does not block text in next session', f.requests.some(r => r.body?.event?.text === 'synthetic new session'));
  f.get('desktop-video').error = { code: 3 };
  f.dispatch(f.get('desktop-video'), 'error'); await tick();
  check('media decode failure stops and clears the stream', f.get('desktop-video').srcObject === null && f.get('notice').textContent.includes('H.264'));
}
{
  const f = await fixture({ codecs: { video: [], audio: [] } }); await f.connect();
  check('missing H264 capability fails before reserving media', f.get('notice').textContent.includes('H.264') && !f.requests.some(r => r.url === '/api/session/start'));
}
{
  const f = await fixture({ codecs: { video: [{ mimeType: 'video/H264' }], audio: [] } }); await f.connect();
  check('missing Opus explains the explicit audio-free fallback', f.get('notice').textContent.includes('Opus') && !f.requests.some(r => r.url === '/api/session/start'));
}
{
  const f = await fixture({ audio: false, codecs: { video: [{ mimeType: 'video/H264' }], audio: [] } }); await f.connect();
  check('missing Opus still allows an explicitly silent session', f.get('connection-status').dataset.state === 'streaming');
  await f.disconnect();
}
{
  const f = await fixture(); await f.connect();
  f.peers[0].ondatachannel({ channel: { label: 'input', readyState: 'open', bufferedAmount: 65536 } });
  f.dispatch(f.window, 'blur'); await tick(); await tick();
  check('backpressured blur release terminates media instead of leaving keys held', f.get('connection-status').dataset.state === 'idle' && f.requests.some(r => r.url === '/api/session/stop'));
}
{
  // Low-latency receiver hints, pointer coalescing/dedup, macOS Meta release, two-finger scroll averaging,
  // IME-safe Enter submit, live quality & rollback, explicit clipboard, fullscreen hotzone & keyboard lock.
  const sent = [];
  const f = await fixture();
  check('initial load never pollutes localStorage with untouched defaults', f.storage.size === 0);
  await f.connect();
  check('ontrack configures low-latency WebRTC receiver hints', f.peers[0].receivers[0].playoutDelayHint === 0 && f.peers[0].receivers[0].jitterBufferTarget === 0);
  f.peers[0].ondatachannel({ channel: { label: 'input', readyState: 'open', bufferedAmount: 0, send: msg => sent.push(JSON.parse(msg)) } });
  // Coalesce bursty mouse moves per animation frame and hide redundant local cursor inside video rect.
  sent.length = 0;
  f.dispatch(f.get('viewport'), 'pointermove', { pointerType: 'mouse', clientX: 100, clientY: 100 });
  f.dispatch(f.get('viewport'), 'pointermove', { pointerType: 'mouse', clientX: 150, clientY: 120 });
  f.dispatch(f.get('viewport'), 'pointermove', { pointerType: 'mouse', clientX: 200, clientY: 140 });
  check('bursty mouse moves wait for animation frame instead of flooding', sent.length === 0 && f.get('viewport').dataset.pointerHidden === 'true');
  f.flushFrames();
  check('animation frame emits only the latest coalesced move', sent.length === 1 && sent[0].type === 'move' && sent[0].x === 200 && sent[0].y === 140);
  // Identical coordinates are deduplicated; pointerleave restores local cursor.
  f.dispatch(f.get('viewport'), 'pointermove', { pointerType: 'mouse', clientX: 200, clientY: 140 });
  f.flushFrames();
  check('duplicate mouse coordinates are deduplicated', sent.length === 1);
  f.dispatch(f.get('viewport'), 'pointerleave');
  check('leaving viewport restores local cursor', !f.get('viewport').dataset.pointerHidden);
  // macOS Command chord: releasing Meta also releases chorded non-modifier key C.
  sent.length = 0;
  f.dispatch(f.get('viewport'), 'keydown', { code: 'MetaLeft', metaKey: true });
  f.dispatch(f.get('viewport'), 'keydown', { code: 'KeyC', metaKey: true });
  f.dispatch(f.document, 'keyup', { code: 'MetaLeft', metaKey: false });
  check('releasing Meta synthesizes key-up for chorded non-modifier keys', sent.some(e => e.type === 'key' && e.key === 67 && e.down === false));
  // Two-finger touch scroll averages across active fingers rather than doubling speed.
  sent.length = 0;
  f.dispatch(f.get('viewport'), 'pointerdown', { pointerType: 'touch', pointerId: 1, clientX: 200, clientY: 200 });
  f.dispatch(f.get('viewport'), 'pointerdown', { pointerType: 'touch', pointerId: 2, clientX: 240, clientY: 200 });
  f.dispatch(f.get('viewport'), 'pointermove', { pointerType: 'touch', pointerId: 1, clientX: 200, clientY: 220 });
  f.dispatch(f.get('viewport'), 'pointermove', { pointerType: 'touch', pointerId: 2, clientX: 240, clientY: 220 });
  const totalScrollY = sent.filter(e => e.type === 'scroll').reduce((sum, e) => sum + e.y, 0);
  check('two-finger scroll averages finger deltas without doubling speed', totalScrollY === 30);
  f.dispatch(f.get('viewport'), 'pointerup', { pointerType: 'touch', pointerId: 1 });
  f.dispatch(f.get('viewport'), 'pointerup', { pointerType: 'touch', pointerId: 2 });
  // IME-safe Enter submit in remote-text.
  sent.length = 0;
  f.get('remote-text').value = '中文测试';
  f.dispatch(f.get('remote-text'), 'keydown', { key: 'Enter', isComposing: true, keyCode: 229 });
  check('IME confirming Enter (isComposing / keyCode 229) never submits prematurely', !sent.some(e => e.type === 'text'));
  f.dispatch(f.get('remote-text'), 'keydown', { key: 'Enter', shiftKey: true, isComposing: false, keyCode: 13 });
  check('Shift+Enter preserves multiline input without submitting', !sent.some(e => e.type === 'text'));
  f.dispatch(f.get('remote-text'), 'keydown', { key: 'Enter', shiftKey: false, isComposing: false, keyCode: 13 });
  check('Enter outside IME submits text cleanly', sent.some(e => e.type === 'text' && e.text === '中文测试'));
  // Explicit bidirectional clipboard push and pull.
  f.get('clipboard-text').value = 'from browser';
  f.dispatch(f.get('clipboard-push'), 'click'); await tick();
  check('explicit clipboard push sends text to host', f.requests.some(r => r.url === '/api/session/clipboard' && r.method === 'POST' && r.body.text === 'from browser'));
  f.setRemoteClipboard('from remote mac');
  f.dispatch(f.get('clipboard-pull'), 'click'); await tick();
  check('explicit clipboard pull writes host text to browser clipboard', f.navigator.clipboard.written === 'from remote mac' && f.get('clipboard-text').value === 'from remote mac');
  // Live quality switching and rollback on failure.
  f.get('session-quality').value = 'sharp';
  f.dispatch(f.get('session-quality'), 'change'); await tick();
  check('in-session quality change updates host bitrate and persists preference', f.requests.some(r => r.url === '/api/session/quality' && r.body.bitrateKbps === 12000) && f.storage.get('deskport.quality') === 'sharp');
  f.setFailQuality(true);
  f.get('session-quality').value = 'smooth';
  f.dispatch(f.get('session-quality'), 'change'); await tick();
  check('failed live quality update reverts selector cleanly', f.get('session-quality').value === 'sharp');
  // Fullscreen keyboard lock and menu-bar-safe top-center hotzone.
  f.document.fullscreenElement = f.get('session-panel');
  f.dispatch(f.document, 'fullscreenchange');
  check('entering fullscreen requests keyboard lock', f.keyboardCalls.some(c => c[0] === 'lock' && c[1].includes('Escape')));
  f.get('session-panel').dataset.controls = 'hidden';
  f.dispatch(f.get('session-panel'), 'pointermove', { pointerType: 'mouse', clientX: 40, clientY: 20 });
  check('moving mouse over remote top menu bar does not pop up fullscreen toolbar', f.get('session-panel').dataset.controls === 'hidden');
  f.dispatch(f.get('session-panel'), 'pointermove', { pointerType: 'mouse', clientX: 480, clientY: 2 });
  check('moving mouse into narrow top-center hotzone reveals fullscreen toolbar', f.get('session-panel').dataset.controls === 'shown');
  f.document.fullscreenElement = null;
  f.dispatch(f.document, 'fullscreenchange');
  check('exiting fullscreen unlocks keyboard', f.keyboardCalls.at(-1)[0] === 'unlock');
  // Stream telemetry renders bitrate and RTT alongside resolution and fps.
  f.peers[0].statsReports = new Map([
    ['v1', { type: 'inbound-rtp', kind: 'video', framesPerSecond: 60, bytesReceived: 1_000_000, timestamp: 1000 }],
    ['p1', { type: 'candidate-pair', state: 'succeeded', nominated: true, currentRoundTripTime: 0.006 }]
  ]);
  await f.runIntervals();
  f.peers[0].statsReports = new Map([
    ['v1', { type: 'inbound-rtp', kind: 'video', framesPerSecond: 60, bytesReceived: 3_500_000, timestamp: 3500 }],
    ['p1', { type: 'candidate-pair', state: 'succeeded', nominated: true, currentRoundTripTime: 0.005 }]
  ]);
  await f.runIntervals();
  check('stream telemetry reports Mbps bitrate and RTT ms', f.get('stream-info').textContent.includes('8.0 Mbps') && f.get('stream-info').textContent.includes('5 ms'));
  await f.disconnect();
}
{
  // Access code with hyphen/spaces from authenticator apps is normalized cleanly.
  const f = await fixture({ paired: false });
  f.get('access-code').value = ' 123-456 ';
  f.dispatch(f.get('access-code'), 'input');
  check('pasted hyphenated 6-digit code normalizes cleanly', f.get('access-code').value === '123456');
  await f.connect();
  check('normalized 6-digit code authenticates cleanly', f.requests.some(r => r.url === '/api/login' && r.body.code === '123456'));
  await f.disconnect();
}
{
  // Opening clipboard/shortcuts/text drawers in windowed mode must not resize the remote desktop.
  const f = await fixture();
  let vpWidth = 960, vpHeight = 540;
  f.get('viewport').getBoundingClientRect = () => ({ width: vpWidth, height: vpHeight, left: 0, top: 0 });
  await f.connect(); await f.runResize();
  const resizeCount = () => f.requests.filter(r => r.url === '/api/session/resize').length;
  const before = resizeCount();
  // Open clipboard drawer -> flex viewport shrinks, window resize fires -> must NOT call /api/session/resize.
  f.dispatch(f.get('clipboard-toggle'), 'click');
  vpHeight = 420;
  f.dispatch(f.window, 'resize');
  await f.runResize();
  check('opening windowed clipboard drawer does not trigger remote desktop resize', resizeCount() === before);
  // Closing drawer restores original viewport -> still zero remote desktop resize.
  vpHeight = 540;
  f.dispatch(f.get('clipboard-toggle'), 'click');
  await f.runResize();
  check('closing drawer with unchanged window triggers no remote desktop resize', resizeCount() === before);
  // Resizing the browser window while a drawer is open defers remote resize until the drawer closes.
  f.dispatch(f.get('shortcuts-toggle'), 'click');
  vpWidth = 1200; vpHeight = 500;
  f.dispatch(f.window, 'resize');
  await f.runResize();
  check('window resize while drawer is open is deferred until drawer closes', resizeCount() === before);
  vpHeight = 680;
  f.dispatch(f.get('shortcuts-toggle'), 'click');
  await f.runResize();
  const latest = f.requests.filter(r => r.url === '/api/session/resize').at(-1);
  check('closing drawer applies deferred window resize cleanly', resizeCount() === before + 1 && latest?.body.viewport.width === 1200 && latest?.body.viewport.height === 680);
  await f.disconnect();
}
{
  // Session toast notifications use popover="manual", keep #notice text pure,
  // announce via ariaNotify when available, pause dismissal while focused, and
  // restore focus when dismissed manually.
  const f = await fixture({ supportsAriaNotify: true });
  check('ariaNotify support suppresses duplicate aria-live announcements on #notice', f.get('notice').getAttribute('aria-live') === 'off');
  check('login phase keeps notice inline without popover="manual"', f.get('notice-region').getAttribute('popover') === null && f.get('notice-dismiss').hidden);
  await f.connect();
  check('session phase enables popover="manual" on the toast container', f.get('notice-region').getAttribute('popover') === 'manual');
  f.get('clipboard-push').focus();
  f.get('clipboard-text').value = 'toast test';
  f.dispatch(f.get('clipboard-push'), 'click'); await tick();
  check('session toast opens in top layer with dismiss button and pure text', f.get('notice-region').popoverOpen && !f.get('notice-region').hidden && !f.get('notice-dismiss').hidden && f.get('notice').textContent === 'Sent to computer.');
  check('session toast announces visible text via ariaNotify', f.announcements.at(-1) === f.get('notice').textContent);
  // Focusing inside the toast pauses auto-dismiss; blurring restarts the timer.
  f.get('notice-dismiss').focus();
  f.dispatch(f.get('notice-region'), 'focusin');
  check('focusing inside the toast pauses auto-dismiss timer', ![...f.timers.values()].some(t => t.ms === 7000));
  f.document.activeElement = f.get('viewport');
  f.dispatch(f.get('notice-region'), 'focusout');
  check('leaving toast focus schedules auto-dismiss timer again', [...f.timers.values()].some(t => t.ms === 7000));
  // Manual dismiss closes popover, hides notice, and restores prior focus.
  f.dispatch(f.get('notice-dismiss'), 'click');
  check('manual dismiss hides popover toast and restores prior focus', !f.get('notice-region').popoverOpen && f.get('notice-region').hidden && f.get('notice').hidden && f.document.activeElement === f.get('clipboard-push'));
  await f.disconnect();
  check('returning to login removes popover="manual" so inline banners stay in flow', f.get('notice-region').getAttribute('popover') === null);
}
console.log(JSON.stringify({ passed: true, count: checks.length, checks,
  scope: 'Deterministic production-JS API doubles only; no native browser/host acceptance.' }, null, 2));
