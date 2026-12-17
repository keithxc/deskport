/* DeskPort browser authentication, pairing, WebRTC media negotiation and session lifecycle. */
(() => {
  'use strict';

  const ns = window.DeskPortBrowser = window.DeskPortBrowser || {};

  ns.initSession = ctx => {
    const {
      ui, video, state, t, uiError, errorMessage, errorMessages,
      normalizeCode, qualityBitrate, localStorageGet
    } = ctx;

    function serializeAuth(operation) {
      const result = state.authTail.then(operation, operation);
      state.authTail = result.catch(() => {});
      return result;
    }

    function acceptAuthentication(result) {
      if (typeof result.csrfToken !== 'string' || !result.csrfToken) throw uiError("The computer returned invalid credentials. Reload and try again.");
      state.token = result.csrfToken;
      state.pairing = result.paired ? { id: result.pairing?.id || '', name: result.pairing?.name || '' } : null;
      state.restoreFailed = false;
    }

    async function api(path, body, options = {}) {
      const headers = { 'Accept': 'application/json' };
      const requestToken = options.token === undefined ? state.token : options.token;
      if (requestToken) headers['X-DeskPort-Session'] = requestToken;
      if (body !== undefined) headers['Content-Type'] = 'application/json';
      const abort = new AbortController();
      const timer = setTimeout(() => abort.abort(), options.timeout || 15000);
      try {
        const response = await fetch(path, {
          method: body === undefined ? 'GET' : 'POST', credentials: 'same-origin', cache: 'no-store',
          headers, body: body === undefined ? undefined : JSON.stringify(body),
          signal: abort.signal, keepalive: Boolean(options.keepalive)
        });
        let data;
        try { data = await response.json(); } catch (_) { data = {}; }
        if (!response.ok || data.ok === false || data.status === false) {
          const code = data.code || (response.status === 401 ? 'unauthorized' : response.status === 429 ? 'rate-limited' : response.status === 413 ? 'too-large' : 'invalid-request');
          const error = uiError((Object.prototype.hasOwnProperty.call(errorMessages, code) ? errorMessages[code] : null) || (data.message ? { literal: data.message } : "The computer could not complete this action."));
          error.code = code;
          throw error;
        }
        return data;
      } catch (error) {
        // DOMException.code is numeric; only our UI error has already been classified.
        if (error.uiMessage !== undefined) throw error;
        const wrapped = uiError(errorMessages[error.name === 'AbortError' ? 'timeout' : 'network']);
        wrapped.code = error.name === 'AbortError' ? 'timeout' : 'network';
        throw wrapped;
      } finally { clearTimeout(timer); }
    }

    // Asks whether this connection comes from an owned Tailscale device. It never
    // creates a session; any failure keeps the ordinary access-code form.
    async function probeTailnet(currentGeneration) {
      try {
        const result = await api('/api/login/tailnet', { probe: true }, { token: '' });
        if (currentGeneration === state.generation) state.tailnet = result.tailnet === true;
      } catch {
        if (currentGeneration === state.generation) state.tailnet = false;
      }
    }

    async function restorePairing(announce = false) {
      const currentGeneration = ++state.generation;
      ctx.setPhase('restoring');
      try {
        await serializeAuth(async () => {
          if (currentGeneration !== state.generation) return;
          const result = await api('/api/resume', {}, { token: '' });
          if (currentGeneration === state.generation) acceptAuthentication(result);
        });
        if (currentGeneration === state.generation && announce) ctx.notice(state.pairing ? "Pairing restored. Select Connect to begin." : "Enter the access code shown on the computer.");
      } catch (error) {
        if (currentGeneration !== state.generation) return;
        state.token = '';
        if (error.code === 'unpaired') {
          const wasPaired = Boolean(state.pairing);
          state.pairing = null;
          state.restoreFailed = false;
          await probeTailnet(currentGeneration);
          if ((wasPaired || announce) && !state.tailnet) ctx.notice(errorMessages.unpaired, true);
        } else {
          state.restoreFailed = true;
          ctx.notice(errorMessage(error), true, true);
        }
      } finally { if (currentGeneration === state.generation) ctx.setPhase('idle'); }
    }

    function defaultDeviceName() {
      const agent = navigator.userAgent;
      const device = /iPad/.test(agent) || (navigator.platform === 'MacIntel' && navigator.maxTouchPoints > 1) ? 'iPad'
        : /iPhone/.test(agent) ? 'iPhone' : /Android/.test(agent) ? 'Android' : /Windows/.test(agent) ? 'Windows'
          : /Mac/.test(agent) ? 'Mac' : /Linux/.test(agent) ? 'Linux' : '';
      const browser = /Edg/.test(agent) ? 'Edge' : /Firefox|FxiOS/.test(agent) ? 'Firefox'
        : /Chrome|CriOS/.test(agent) ? 'Chrome' : /Safari/.test(agent) ? 'Safari' : t('Browser');
      return [device, browser].filter(Boolean).join(' ');
    }

    // The page reports its drawable area; the computer's shared workspace policy
    // chooses the desktop size, backing scale and minimums from it.
    function viewportSize() {
      const rect = ui.viewport.getBoundingClientRect();
      const width = Math.round(rect.width) || window.innerWidth;
      const height = Math.round(rect.height) || Math.max(240, window.innerHeight - 170);
      const ratio = Math.round(Math.max(0.5, Math.min(8, window.devicePixelRatio || 1)) * 100) / 100;
      return { width: Math.max(160, width), height: Math.max(120, height), ratio };
    }
    const layoutOptions = () => ({ viewport: viewportSize(), zoom: Number(ui['session-zoom'].value || ui['desktop-zoom'].value || 1) });
    const layoutKey = options => `${options.viewport.width}x${options.viewport.height}@${options.viewport.ratio}/${options.zoom}`;

    function fillZoom(choices) {
      const values = Array.isArray(choices) && choices.length ? choices : [1];
      const current = Number(ui['desktop-zoom'].value || localStorageGet('deskport.zoom') || 1);
      for (const select of [ui['desktop-zoom'], ui['session-zoom']]) {
        select.replaceChildren(...values.map(value => {
          const option = document.createElement('option');
          option.value = String(value);
          option.textContent = `${Math.round(value * 100)}%`;
          return option;
        }));
        select.value = String(values.includes(current) ? current : 1);
      }
      ui['session-zoom'].parentElement.hidden = values.length < 2;
    }

    function scheduleResize(delay = 500) {
      clearTimeout(state.sizeTimer);
      state.sizeTimer = setTimeout(() => { void resizeDesktop(); }, delay);
    }

    async function resizeDesktop() {
      // Transient bottom drawers shrink the flex viewport in windowed mode;
      // avoid reconfiguring the remote desktop just to open clipboard/shortcuts/text.
      if (state.phase !== 'streaming' || !state.capabilities.resize || document.hidden ||
          (!document.fullscreenElement && ctx.auxPanelOpen())) return;
      const options = layoutOptions();
      const key = layoutKey(options);
      if (key === state.sentSize) return;
      if (state.resizing) { scheduleResize(300); return; }
      const currentGeneration = state.generation;
      state.sentSize = key;
      const resizeBody = {
        ...options,
        ...(state.capabilities.autoMaximize && ui['auto-maximize'] ? { autoMaximize: ui['auto-maximize'].checked } : {})
      };
      state.resizing = api('/api/session/resize', resizeBody, { timeout: 15000 });
      try {
        const result = await state.resizing;
        if (currentGeneration === state.generation && result.superseded) scheduleResize(0);
      } catch (error) {
        if (currentGeneration !== state.generation) return;
        state.sentSize = '';
        ctx.notice(error.code === 'display-unavailable' ? "The computer could not resize the desktop. The current picture is kept." : errorMessage(error), true);
      } finally { state.resizing = null; }
    }

    async function applyQuality(nextQuality) {
      if (state.phase !== 'streaming' || !state.capabilities.liveQuality) return;
      if (nextQuality === state.appliedQuality && !state.qualityUpdating) return;
      if (state.qualityUpdating) { state.pendingQuality = nextQuality; return; }
      state.qualityUpdating = true;
      const currentGeneration = state.generation;
      try {
        await api('/api/session/quality', { bitrateKbps: qualityBitrate(nextQuality), fps: 60 }, { timeout: 15000 });
        if (currentGeneration === state.generation) state.appliedQuality = nextQuality;
      } catch (error) {
        if (currentGeneration !== state.generation) return;
        if (ui['session-quality']) ui['session-quality'].value = state.appliedQuality;
        ui.quality.value = state.appliedQuality;
        ctx.notice(error.code === 'busy' || error.code === 'invalid-state'
          ? "The computer could not change picture quality. The current stream is kept."
          : errorMessage(error), true);
      } finally {
        state.qualityUpdating = false;
        const queued = state.pendingQuality;
        state.pendingQuality = '';
        if (queued && queued !== state.appliedQuality && currentGeneration === state.generation && state.phase === 'streaming') {
          void applyQuality(queued);
        }
      }
    }

    function streamOptions() {
      const quality = ui.quality.value;
      const maxWidth = 1280;
      const maxHeight = 720;
      // This is a browser stream-size hint; host shared-core policy remains authoritative.
      const ratio = Math.max(0.6, Math.min(3.2, window.innerWidth / Math.max(240, window.innerHeight - 170)));
      let width = Math.min(maxWidth, maxHeight * ratio);
      let height = width / ratio;
      if (width < 640) { width = 640; height = Math.min(maxHeight, width / ratio); }
      if (height < 360) { height = 360; width = Math.min(maxWidth, height * ratio); }
      const codecs = window.RTCRtpReceiver?.getCapabilities?.('video')?.codecs;
      const videoCapabilities = codecs?.filter(codec => codec.mimeType.toLowerCase() === 'video/h264')
        .map(({ mimeType, clockRate, sdpFmtpLine }) => ({ mimeType, clockRate, sdpFmtpLine }));
      if (codecs && !videoCapabilities.length) throw uiError("No H.264 decoder is available. Use a recent Safari, Chrome or Edge.");
      const audioCodecs = window.RTCRtpReceiver?.getCapabilities?.('audio')?.codecs;
      if (state.wantAudio && audioCodecs && !audioCodecs.some(codec => codec.mimeType.toLowerCase() === 'audio/opus')) {
        throw uiError("No Opus audio decoder is available. Turn off audio in Connection options or update your browser.");
      }
      return {
        width: Math.floor(width / 4) * 4, height: Math.floor(height / 4) * 4,
        fps: 60, bitrateKbps: qualityBitrate(quality),
        audio: state.wantAudio, input: true, videoCapabilities,
        ...(state.capabilities.resize ? {
          ...layoutOptions(),
          displayPolicy: state.capabilities.extendDisplay ? Number(ui['display-mode'].value) : 0,
          ...(state.capabilities.autoMaximize && ui['auto-maximize'] ? { autoMaximize: ui['auto-maximize'].checked } : {})
        } : {})
      };
    }

    function waitForIce(peer, currentGeneration) {
      if (peer.iceGatheringState === 'complete') return Promise.resolve();
      return new Promise((resolve, reject) => {
        const finish = error => {
          clearTimeout(timer);
          peer.removeEventListener('icegatheringstatechange', changed);
          if (error) reject(error); else resolve();
        };
        const changed = () => {
          if (currentGeneration !== state.generation || peer.signalingState === 'closed') finish(uiError("Connection cancelled."));
          else if (peer.iceGatheringState === 'complete') finish();
        };
        const timer = setTimeout(() => finish(uiError("The browser could not negotiate the connection. Check the network and try again.")), 12000);
        peer.addEventListener('icegatheringstatechange', changed);
        changed();
      });
    }

    async function playRemote(unmute = false) {
      if (!video.srcObject || !['connecting', 'streaming'].includes(state.phase)) return;
      const currentGeneration = state.generation;
      const attempt = ++state.playbackAttempt;
      const current = () => currentGeneration === state.generation && attempt === state.playbackAttempt;
      if (unmute) video.muted = false;
      try { await video.play(); }
      catch (error) {
        if (!current() || error.name === 'AbortError') return;
        if (error.name === 'NotSupportedError') { void failSession(errorMessages['unsupported-codec']); return; }
        // A receive-only stream has no capture permission to unlock Safari audio.
        // Retry muted, then offer a real user gesture even when audio was disabled.
        state.audioBlocked = state.wantAudio && !video.muted;
        video.muted = true;
        try { await video.play(); }
        catch (mutedError) {
          if (!current() || mutedError.name === 'AbortError') return;
          if (mutedError.name === 'NotSupportedError') { void failSession(errorMessages['unsupported-codec']); return; }
          state.playbackBlocked = true;
          ctx.updateSound();
          return;
        }
      }
      if (!current()) return;
      state.playbackBlocked = false;
      if (!video.muted) state.audioBlocked = false;
      ctx.updateSound();
    }

    async function enableAudio() {
      if (!state.wantAudio) { ctx.notice("Audio is off for this session. Disconnect and enable it in Connection options."); return; }
      await playRemote(true);
    }

    async function updateStats() {
      const peer = state.pc;
      if (!peer || state.phase !== 'streaming') return;
      try {
        const stats = await peer.getStats();
        if (peer !== state.pc) return;
        let nextRtt = -1;
        stats.forEach(report => {
          if (report.type === 'inbound-rtp' && (report.kind === 'video' || report.mediaType === 'video')) {
            state.streamFps = Math.round(report.framesPerSecond || 0);
            if (typeof report.bytesReceived === 'number' && typeof report.timestamp === 'number') {
              if (state.lastVideoStatsAt > 0 && report.timestamp > state.lastVideoStatsAt && report.bytesReceived >= state.lastVideoBytes) {
                const seconds = (report.timestamp - state.lastVideoStatsAt) / 1000;
                state.streamBitrateMbps = ((report.bytesReceived - state.lastVideoBytes) * 8) / (seconds * 1e6);
              }
              state.lastVideoBytes = report.bytesReceived;
              state.lastVideoStatsAt = report.timestamp;
            }
          } else if (report.type === 'candidate-pair' && report.state === 'succeeded' &&
              (report.nominated || report.selected || nextRtt < 0) &&
              typeof report.currentRoundTripTime === 'number' && report.currentRoundTripTime >= 0) {
            nextRtt = Math.round(report.currentRoundTripTime * 1000);
          }
        });
        if (nextRtt >= 0) state.streamRttMs = nextRtt;
        ctx.updateStreamInfo();
      } catch (_) { /* Stats are optional and must not interrupt playback. */ }
    }

    async function heartbeat() {
      if (!state.token || state.heartbeatBusy || !['connecting', 'streaming'].includes(state.phase)) return;
      state.heartbeatBusy = true;
      const currentGeneration = state.generation;
      try {
        await api('/api/session/heartbeat', {}, { timeout: 7000 });
        if (currentGeneration === state.generation) state.heartbeatFailures = 0;
      } catch (error) {
        if (currentGeneration === state.generation && (error.code === 'unauthorized' || error.code === 'unpaired' ||
            error.code === 'taken-over' || ++state.heartbeatFailures >= 2)) {
          await endSession(errorMessage(error), true);
          if (state.pairing && (error.code === 'unauthorized' || error.code === 'unpaired')) await restorePairing(true);
        }
      } finally { state.heartbeatBusy = false; }
    }

    function clearLocalSession() {
      ++state.playbackAttempt;
      state.playbackBlocked = state.audioBlocked = false;
      state.composing = false;
      ctx.unlockKeyboard();
      ctx.setPointerHidden(false);
      ctx.cancelPendingPointer();
      clearInterval(state.heartbeatTimer);
      clearInterval(state.statsTimer);
      clearTimeout(state.connectionTimer);
      clearTimeout(state.lostTimer);
      clearTimeout(state.sizeTimer);
      clearTimeout(state.controlsTimer);
      state.heartbeatTimer = state.statsTimer = state.connectionTimer = state.lostTimer = state.sizeTimer = state.controlsTimer = 0;
      state.sentSize = '';
      state.pendingQuality = '';
      state.qualityUpdating = false;
      ctx.resetGesture();
      state.inputQueue = [];
      state.pressedKeys.clear();
      state.pressedButtons.clear();
      state.stickyModifiers.clear();
      ctx.syncStickyModifiers();
      state.channel = null;
      const peer = state.pc;
      state.pc = null;
      if (peer) { peer.onconnectionstatechange = peer.ontrack = peer.ondatachannel = null; peer.close(); }
      video.pause();
      video.srcObject = null;
      ui['resume-audio'].hidden = true;
      state.streamFps = 0;
      state.lastVideoBytes = 0;
      state.lastVideoStatsAt = 0;
      state.streamBitrateMbps = 0;
      state.streamRttMs = -1;
      ui['stream-info'].textContent = '';
      ui['remote-text'].value = '';
      if (ui['clipboard-text']) ui['clipboard-text'].value = '';
      ctx.closeAuxPanels();
    }

    async function endSession(message = "Disconnected. Connect again when needed.", error = false, unloading = false) {
      if (state.ending) return state.ending;
      const oldToken = state.token;
      const ownedMedia = state.ownsMedia;
      const wasPaired = Boolean(state.pairing);
      const reservation = state.pendingStart;
      state.pendingStart = null;
      state.ownsMedia = false;
      ctx.releaseInput();
      const currentGeneration = ++state.generation;
      state.token = '';
      ctx.setPhase('stopping');
      clearLocalSession();
      ui['access-code'].value = '';
      state.ending = (async () => {
        // Serialize cookie-mutating auth calls so an old logout cannot invalidate a new resume.
        await serializeAuth(async () => {
          // Keep Connect disabled until a cancelled start resolves. Only a successful
          // reservation belongs to this page; a busy rejection must not stop another tab.
          if (reservation) { try { await reservation.promise; } catch (_) { /* No reservation. */ } }
          const cleanupToken = reservation?.token || oldToken;
          if (currentGeneration !== state.generation || !cleanupToken || !(ownedMedia || reservation?.succeeded)) return;
          try { await api('/api/session/stop', {}, { token: cleanupToken, timeout: 4000, keepalive: unloading }); } catch (_) { /* Lease fallback. */ }
          // Paired tabs share a short session. A second tab may start after /stop,
          // so this page must never log out that tab's new stream.
          if (!wasPaired && !unloading && !state.pageLeaving && currentGeneration === state.generation) {
            try { await api('/api/logout', {}, { token: cleanupToken, timeout: 4000 }); } catch (_) { /* Pairing is retained. */ }
          }
        });
        if (currentGeneration !== state.generation) return;
        ctx.setPhase('idle');
        if (message) ctx.notice(message, error, error);
        if (!unloading) (state.pairing ? ui.connect : ui['access-code']).focus({ preventScroll: true });
      })();
      try { await state.ending; } finally { state.ending = null; }
    }

    async function failSession(message) {
      const currentGeneration = state.generation;
      await endSession(message, true);
      // A closed media connection can also mean the computer revoked this pairing.
      // Recheck credentials without automatically starting another desktop session.
      if (state.pairing && state.generation === currentGeneration + 1 && state.phase === 'idle') await restorePairing();
    }

    async function forgetPairing() {
      if (state.phase !== 'idle' || !state.pairing) return;
      const currentGeneration = ++state.generation;
      ctx.setPhase('forgetting');
      ctx.notice('');
      try {
        await serializeAuth(async () => {
          if (currentGeneration !== state.generation) return;
          // Resume when the preceding disconnect cleared the short session. A 401 session
          // expiry also gets one fresh resume; only /forget success removes local pairing UI.
          if (!state.token) {
            const result = await api('/api/resume', {}, { token: '' });
            if (currentGeneration !== state.generation) return;
            acceptAuthentication(result);
          }
          try { await api('/api/forget', {}); }
          catch (error) {
            if (error.code !== 'unauthorized') throw error;
            const result = await api('/api/resume', {}, { token: '' });
            if (currentGeneration !== state.generation) return;
            acceptAuthentication(result);
            await api('/api/forget', {});
          }
          if (currentGeneration !== state.generation) return;
          state.token = ''; state.pairing = null; state.restoreFailed = false;
          clearLocalSession();
          ui['access-code'].value = '';
        });
        if (currentGeneration === state.generation) ctx.notice("Pairing removed. Enter a new access code next time.");
      } catch (error) {
        if (currentGeneration !== state.generation) return;
        if (error.code === 'unpaired') {
          state.token = ''; state.pairing = null; state.restoreFailed = false;
          ctx.notice("The computer removed this pairing. Enter a new access code.", true);
        } else ctx.notice({ source: 'Could not confirm pairing removal. %1', args: [errorMessage(error)] }, true, true);
      } finally { if (currentGeneration === state.generation) ctx.setPhase('idle'); }
    }

    async function connect(event) {
      event.preventDefault();
      if (state.phase !== 'idle') return;
      if (!window.isSecureContext || location.protocol !== 'https:') {
        ctx.notice("Open this page at a trusted HTTPS address. A secure browser context is required.", true, true);
        return;
      }
      if (!window.RTCPeerConnection) {
        ctx.notice("This browser does not support WebRTC. Use a recent Safari, Chrome or Edge.", true, true);
        return;
      }
      const code = normalizeCode(ui['access-code'].value);
      if (!state.pairing && !state.tailnet && !/^[0-9]{6}$/.test(code)) { ctx.notice("Enter the 6-digit code from the computer or your authenticator app.", true); return; }
      const currentGeneration = ++state.generation;
      state.wantAudio = ui['request-audio'].checked;
      // Prime playback inside the user gesture; a visible fallback handles Safari rejecting it.
      video.muted = !state.wantAudio;
      video.play().catch(() => {});
      ctx.notice('');
      ctx.setPhase('authenticating');
      try {
        await serializeAuth(async () => {
          if (currentGeneration !== state.generation) return;
          const login = state.pairing ? await api('/api/resume', {}, { token: '' })
            : state.tailnet ? await api('/api/login/tailnet', {}, { token: '' })
            : await api('/api/login', {
              code, remember: ui['remember-browser'].checked,
              deviceName: ui['device-name'].value.replace(/[\u0000-\u001f\u007f]/g, '').trim().slice(0, 64) || defaultDeviceName()
            }, { token: '' });
          if (currentGeneration === state.generation) acceptAuthentication(login);
        });
        ui['access-code'].value = '';
        if (currentGeneration !== state.generation) return;
        const status = await api('/api/status');
        if (currentGeneration !== state.generation) return;
        state.reportedHostName = status.hostName || '';
        ui['host-name'].textContent = state.reportedHostName || t('Remote computer');
        if (status.sharing === false) throw uiError(errorMessages['sharing-disabled']);
        if (status.mediaAvailable === false) throw uiError(errorMessages.unsupported);
        if (status.busy) throw uiError(errorMessages.busy);
        state.capabilities = status.capabilities || {};
        fillZoom(state.capabilities.zoomChoices);
        state.appliedQuality = ui.quality.value;
        if (ui['session-quality']) {
          ui['session-quality'].value = state.appliedQuality;
          if (ui['session-quality'].parentElement) ui['session-quality'].parentElement.hidden = !state.capabilities.liveQuality;
        }
        if (ui['clipboard-toggle']) ui['clipboard-toggle'].hidden = !state.capabilities.clipboard;
        ctx.syncToolbarTabStops();
        if (ui['display-mode'].value === '2' && !state.capabilities.extendDisplay) {
          ui['display-mode'].value = '1';
          ctx.notice("This computer does not support an extended screen. Its desktop will fit this window.");
        }
        ctx.setPhase('connecting');
        const peer = new RTCPeerConnection({ iceServers: [], bundlePolicy: 'max-bundle' });
        state.pc = peer;
        const stream = new MediaStream();
        video.srcObject = stream;
        peer.ontrack = ({ track, receiver }) => {
          if (currentGeneration !== state.generation) return;
          // Minimize conferencing jitter-buffer lag for interactive desktop control.
          if (receiver) {
            try { if ('playoutDelayHint' in receiver) receiver.playoutDelayHint = 0; } catch (_) {}
            try { if ('jitterBufferTarget' in receiver) receiver.jitterBufferTarget = 0; } catch (_) {}
          }
          stream.addTrack(track);
          void playRemote();
          track.addEventListener('ended', () => {
            if (track.kind === 'video' && currentGeneration === state.generation) failSession("The computer stopped sending video. Reconnect to try again.");
          });
        };
        peer.ondatachannel = ({ channel: incoming }) => {
          if (currentGeneration !== state.generation || !['input', 'control'].includes(incoming.label)) { incoming.close(); return; }
          state.channel = incoming;
          incoming.onopen = () => { if (currentGeneration === state.generation) ctx.sendInput({ type: 'release' }, true); };
          incoming.onclose = () => { if (state.channel === incoming) state.channel = null; };
          incoming.onerror = () => { if (state.channel === incoming) state.channel = null; };
        };
        peer.onconnectionstatechange = () => {
          if (currentGeneration !== state.generation) return;
          clearTimeout(state.lostTimer);
          if (peer.connectionState === 'failed' || peer.connectionState === 'closed') failSession("The stream disconnected. Reconnect to try again.");
          else if (peer.connectionState === 'disconnected') {
            ctx.releaseInput();
            ctx.notice("Network interrupted. Waiting for the connection to recover…");
            state.lostTimer = setTimeout(() => { if (currentGeneration === state.generation) failSession("The network did not recover. Reconnect to try again."); }, 8000);
          } else if (peer.connectionState === 'connected') ctx.notice('');
        };
        const reservation = { token: state.token, succeeded: false, promise: null };
        const startOptions = streamOptions();
        state.sentSize = startOptions.viewport ? layoutKey(startOptions) : '';
        reservation.promise = api('/api/session/start', startOptions, { timeout: 30000 }).then(offer => {
          reservation.succeeded = true;
          return offer;
        });
        state.pendingStart = reservation;
        const offer = await reservation.promise;
        if (state.pendingStart === reservation) state.pendingStart = null;
        if (currentGeneration !== state.generation) return;
        state.ownsMedia = true;
        if (offer.type !== 'offer' || typeof offer.sdp !== 'string') throw uiError("The computer returned invalid media negotiation data.");
        await peer.setRemoteDescription({ type: 'offer', sdp: offer.sdp });
        // Receive desktop audio/video only; no camera or microphone permissions are requested.
        for (const transceiver of peer.getTransceivers()) {
          if (transceiver.receiver.track?.kind === 'video' || transceiver.receiver.track?.kind === 'audio') transceiver.direction = 'recvonly';
        }
        await peer.setLocalDescription(await peer.createAnswer());
        await waitForIce(peer, currentGeneration);
        if (currentGeneration !== state.generation) return;
        await api('/api/session/answer', { type: 'answer', sdp: peer.localDescription.sdp });
        if (currentGeneration !== state.generation) return;
        state.heartbeatFailures = 0;
        state.heartbeatTimer = setInterval(heartbeat, 5000);
        state.statsTimer = setInterval(updateStats, 2500);
        state.connectionTimer = setTimeout(() => {
          if (currentGeneration === state.generation && state.phase !== 'streaming') failSession("Media did not connect. Check the computer’s firewall and local network, then try again.");
        }, 20000);
      } catch (error) {
        ui['access-code'].value = '';
        if (currentGeneration === state.generation) {
          if (error.code === 'unpaired') { state.token = ''; state.pairing = null; state.restoreFailed = false; }
          // Ownership can change (device retagged or removed); fall back to the code.
          if (error.code === 'tailnet-denied' || error.code === 'tailnet-unavailable') state.tailnet = false;
          await endSession(errorMessage(error), true);
        }
      }
    }

    Object.assign(ctx, {
      api, restorePairing, defaultDeviceName, fillZoom, scheduleResize, resizeDesktop,
      applyQuality, connect, heartbeat, clearLocalSession, endSession, forgetPairing,
      failSession, playRemote, enableAudio, updateStats
    });
  };
})();
