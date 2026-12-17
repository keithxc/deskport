/* DeskPort browser client bootstrap. Pairing credentials stay in HttpOnly cookies; CSRF tokens stay in memory. */
(() => {
  'use strict';

  const { t, message: renderMessage } = window.DeskPortI18n;
  const uiError = source => Object.assign(new Error(renderMessage(source)), { uiMessage: source });
  const errorMessage = error => error.uiMessage || { literal: error.message };
  const $ = id => document.getElementById(id);
  const ui = Object.fromEntries([
    'login-panel', 'login-form', 'access-code', 'connect', 'quality', 'request-audio', 'auto-maximize',
    'host-name', 'connection-status', 'disconnect', 'session-panel', 'viewport',
    'desktop-video', 'video-placeholder', 'resume-audio', 'touch-mode', 'left-click',
    'right-click', 'keyboard-toggle', 'clipboard-toggle', 'clipboard-panel', 'clipboard-text',
    'clipboard-pull', 'clipboard-push', 'shortcuts-toggle', 'shortcuts-panel', 'text-panel',
    'remote-text', 'paste-text', 'sound-toggle', 'fullscreen-toggle', 'fullscreen-disconnect',
    'input-hint', 'stream-info', 'notice-region', 'notice', 'notice-dismiss', 'login-intro', 'credential-fields',
    'remember-browser', 'device-name', 'device-name-label', 'paired-ready', 'paired-name',
    'forget-pairing', 'retry-pairing', 'display-mode', 'desktop-zoom', 'session-zoom',
    'session-quality', 'show-controls'
  ].map(id => [id, $(id)]));
  const video = ui['desktop-video'];
  const normalizeCode = value => String(value || '').replace(/[\s-]+/g, '');
  const qualityBitrate = value => value === 'smooth' ? 4500 : value === 'sharp' ? 12000 : 8000;
  const modifierKeyFlags = { 16: 1, 17: 2, 18: 4, 91: 8, 92: 8 };
  const auxPanels = [
    ['keyboard-toggle', 'text-panel'],
    ['clipboard-toggle', 'clipboard-panel'],
    ['shortcuts-toggle', 'shortcuts-panel']
  ];
  const localStorageGet = key => { try { return localStorage.getItem(key); } catch (_) { return null; } };
  const localStorageSet = (key, value) => { try { localStorage.setItem(key, value); } catch (_) { /* Optional. */ } };

  const errorMessages = {
    unauthorized: "Incorrect or expired code. Enter the current 6-digit code.",
    'code-locked': "Too many incorrect codes. Code sign-in is paused for 15 minutes. Try later or check the computer.",
    unpaired: "This browser is unpaired, its 7-day pairing expired, or the computer removed it. Enter an access code.",
    'storage-unavailable': "The computer could not save pairing changes. Try again later.",
    'rate-limited': "Too many attempts. Try again later.",
    'sharing-disabled': "Start sharing on the computer, then try again.",
    busy: "The computer is in use by another connection. End that connection and try again.",
    'taken-over': "A DeskPort client took over the computer. The browser connection has ended.",
    unsupported: "Browser streaming is unavailable. Check the computer.",
    'unsupported-codec': "This browser cannot decode the required H.264 video. Update it, use another browser, or try a smaller window.",
    'media-unavailable': "The computer cannot capture or encode video. Check sharing permissions and the encoder.",
    'invalid-request': "The computer rejected the request. Reload the page and try again.",
    timeout: "Connection timed out. Check the computer and network.",
    network: "Cannot connect. Check the network and the computer’s HTTPS certificate.",
    'tailnet-denied': "This Tailscale device does not belong to the computer’s user. Enter an access code.",
    'tailnet-unavailable': "Enter the code shown on the computer to connect from this network.",
    'clipboard-unavailable': "Clipboard is unavailable.",
    'clipboard-empty': "Copy text on the computer first, then try again.",
    'clipboard-not-text': "This computer copy is not text.",
    'too-large': "Clipboard text is too large."
  };

  const state = {
    token: '', phase: 'idle', generation: 0, pairing: null, restoreFailed: false,
    // Set when the computer confirms this browser runs on a Tailscale device owned
    // by the same user; such a browser connects without the access code.
    tailnet: false, authTail: Promise.resolve(), ending: null, ownsMedia: false,
    pendingStart: null, pageLeaving: false, pc: null, channel: null,
    heartbeatTimer: 0, connectionTimer: 0, lostTimer: 0, noticeTimer: 0, statsTimer: 0,
    heartbeatBusy: false, heartbeatFailures: 0, wantAudio: false, playbackAttempt: 0,
    playbackBlocked: false, audioBlocked: false, inputQueue: [], inputDraining: false,
    composing: false, wheelX: 0, wheelY: 0, gesture: null, pendingPointer: null,
    pointerFrame: 0, lastSentMove: null,
    // Host-reported features; older hosts report none and keep a fixed desktop.
    capabilities: {}, sizeTimer: 0, sentSize: '', resizing: null, appliedQuality: 'balanced',
    qualityUpdating: false, pendingQuality: '', controlsTimer: 0,
    lastVideoBytes: 0, lastVideoStatsAt: 0, streamBitrateMbps: 0, streamRttMs: -1,
    streamFps: 0, reportedHostName: '', currentNotice: '', noticePersistent: false,
    noticeReturnFocus: null,
    pointers: new Map(), pressedKeys: new Set(), pressedButtons: new Set(), stickyModifiers: new Set()
  };

  const ctx = {
    t, renderMessage, uiError, errorMessage, ui, video, state,
    normalizeCode, qualityBitrate, modifierKeyFlags, auxPanels, errorMessages,
    localStorageGet, localStorageSet
  };

  const ns = window.DeskPortBrowser;
  ns.initControls(ctx);
  ns.initInput(ctx);
  ns.initSession(ctx);

  ui['resume-audio'].addEventListener('click', () => { void ctx.playRemote(state.wantAudio); });
  ui['sound-toggle'].addEventListener('click', () => {
    if (video.muted || video.paused) void ctx.enableAudio();
    else { ++state.playbackAttempt; video.muted = true; state.audioBlocked = false; ctx.updateSound(); }
  });
  video.addEventListener('error', () => {
    if (!video.srcObject || !['connecting', 'streaming'].includes(state.phase)) return;
    const decoding = video.error?.code === 3 || video.error?.code === 4;
    void ctx.failSession(decoding ? errorMessages['unsupported-codec'] : "Playback stopped. Check the network and reconnect.");
  });
  video.addEventListener('playing', () => {
    if (!['connecting', 'streaming'].includes(state.phase) || !video.videoWidth) return;
    clearTimeout(state.connectionTimer);
    ctx.setPhase('streaming');
    // The page may have changed size while media was negotiating.
    ctx.scheduleResize(800);
    ctx.updateSound();
    ui.viewport.focus({ preventScroll: true });
  });
  video.addEventListener('resize', () => {
    if (video.videoWidth) ctx.updateStreamInfo();
  });

  if (window.ResizeObserver) new ResizeObserver(() => ctx.scheduleResize()).observe(ui.viewport);
  window.addEventListener('resize', () => ctx.scheduleResize());
  window.visualViewport?.addEventListener('resize', () => ctx.scheduleResize());
  ctx.watchDensity();

  for (const [source, other] of [['desktop-zoom', 'session-zoom'], ['session-zoom', 'desktop-zoom']]) {
    ui[source].addEventListener('change', () => {
      ui[other].value = ui[source].value;
      localStorageSet('deskport.zoom', ui[source].value);
      if (source === 'session-zoom') { ctx.releaseInput(); ctx.scheduleResize(0); }
    });
  }
  for (const [source, other] of [['quality', 'session-quality'], ['session-quality', 'quality']]) {
    ui[source]?.addEventListener('change', () => {
      if (ui[other]) ui[other].value = ui[source].value;
      localStorageSet('deskport.quality', ui[source].value);
      if (source === 'session-quality') void ctx.applyQuality(ui[source].value);
    });
  }
  for (const [toggle, panel] of auxPanels) {
    ui[toggle]?.addEventListener('click', () => {
      ctx.setPointerHidden(false);
      ctx.releaseInput();
      const willOpen = ui[panel].hidden;
      ctx.closeAuxPanels(!willOpen);
      ui[panel].hidden = !willOpen;
      ui[toggle].setAttribute('aria-expanded', String(willOpen));
      if (willOpen && panel === 'text-panel') ui['remote-text'].focus();
      if (willOpen && panel === 'clipboard-panel') ui['clipboard-text']?.focus?.();
    });
  }
  ui['touch-mode'].addEventListener('change', () => {
    ctx.releaseInput();
    localStorageSet('deskport.touchMode', ui['touch-mode'].value);
    ctx.updateInputHint();
  });
  ui['request-audio'].addEventListener('change', () => {
    localStorageSet('deskport.audio', ui['request-audio'].checked ? '1' : '0');
  });
  ui['left-click'].addEventListener('click', () => ctx.click(1));
  ui['right-click'].addEventListener('click', () => ctx.click(3));
  ui['access-code'].addEventListener('input', () => {
    const cleaned = normalizeCode(ui['access-code'].value);
    if (/^[0-9]{6}$/.test(cleaned) && ui['access-code'].value !== cleaned) {
      ui['access-code'].value = cleaned;
    }
  });
  ui['access-code'].addEventListener('invalid', event => {
    // Native constraint popovers follow the browser UI language, not this page's preference.
    event.preventDefault();
    ctx.notice("Enter the 6-digit code from the computer or your authenticator app.", true);
    ui['access-code'].focus({ preventScroll: true });
  });
  ui['login-form'].addEventListener('submit', ctx.connect);
  ui['remember-browser'].addEventListener('change', () => {
    ui['device-name'].disabled = !ui['remember-browser'].checked;
  });
  ui['forget-pairing'].addEventListener('click', ctx.forgetPairing);
  ui['retry-pairing'].addEventListener('click', () => { void ctx.restorePairing(true); });
  ui.disconnect.addEventListener('click', () => { void ctx.endSession(); });
  window.addEventListener('blur', () => { ctx.setPointerHidden(false); ctx.releaseInput(); });
  document.addEventListener('visibilitychange', () => {
    ctx.setPointerHidden(false);
    ctx.releaseInput();
    if (!document.hidden && state.phase === 'streaming') { void ctx.heartbeat(); void ctx.playRemote(); ctx.scheduleResize(0); }
  });
  window.addEventListener('pagehide', () => { state.pageLeaving = true; void ctx.endSession('', false, true); });
  window.addEventListener('pageshow', event => {
    // A restored page is a new browser visit, even if the browser kept its JS heap in bfcache.
    if (event.persisted) { state.pageLeaving = false; ++state.generation; state.token = ''; state.ownsMedia = false; ctx.clearLocalSession(); ui['access-code'].value = ''; void ctx.restorePairing(); }
  });
  window.addEventListener('offline', () => { if (state.token) ctx.failSession("Network offline. Reconnect after the network recovers."); });
  window.addEventListener('deskportlanguagechange', ctx.renderDynamicText);

  ui['device-name'].value = ctx.defaultDeviceName();
  ctx.fillZoom([1]);
  const savedQuality = localStorageGet('deskport.quality');
  if (['smooth', 'balanced', 'sharp'].includes(savedQuality)) {
    ui.quality.value = savedQuality;
    if (ui['session-quality']) ui['session-quality'].value = savedQuality;
  }
  const savedTouch = localStorageGet('deskport.touchMode');
  if (['trackpad', 'direct'].includes(savedTouch)) ui['touch-mode'].value = savedTouch;
  const savedAudio = localStorageGet('deskport.audio');
  if (savedAudio === '0' || savedAudio === '1') ui['request-audio'].checked = savedAudio === '1';
  const savedDisplayMode = localStorageGet('deskport.displayMode');
  ui['display-mode'].value = savedDisplayMode === '2' ? '2' : '1';
  const savedAutoMax = localStorageGet('deskport.autoMaximize');
  const isMobileBrowser = /iPhone|iPad|Android/.test(navigator.userAgent) ||
    (navigator.platform === 'MacIntel' && navigator.maxTouchPoints > 1);
  if (ui['auto-maximize']) {
    ui['auto-maximize'].checked = savedAutoMax === '0' || savedAutoMax === '1' ? savedAutoMax === '1' : isMobileBrowser;
    ui['auto-maximize'].addEventListener('change', () => {
      localStorageSet('deskport.autoMaximize', ui['auto-maximize'].checked ? '1' : '0');
    });
  }
  ui['display-mode'].addEventListener('change', () => localStorageSet('deskport.displayMode', ui['display-mode'].value));
  ctx.closeAuxPanels();
  ctx.setPhase('idle');
  if (!window.isSecureContext || location.protocol !== 'https:') ctx.notice("Use the HTTPS address shown on the computer and trust its certificate in your browser.", true, true);
  else void ctx.restorePairing();
})();
