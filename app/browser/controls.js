/* DeskPort browser UI controls, notifications, fullscreen toolbar and dynamic text. */
(() => {
  'use strict';

  const ns = window.DeskPortBrowser = window.DeskPortBrowser || {};

  ns.initControls = ctx => {
    const { ui, video, state, t, renderMessage, auxPanels } = ctx;

    const noticeHost = () => ui['notice-region'] || ui.notice;

    function syncNoticePopover(open) {
      const host = ui['notice-region'];
      if (!host || typeof host.showPopover !== 'function') return;
      const hasPopover = typeof host.getAttribute === 'function' && host.getAttribute('popover') === 'manual';
      if (!hasPopover) return;
      try {
        if (open) host.showPopover();
        else host.hidePopover();
      } catch {}
    }

    function scheduleNoticeDismiss() {
      clearTimeout(state.noticeTimer);
      if (!state.currentNotice || state.noticePersistent) return;
      const host = noticeHost();
      if (document.activeElement && host && typeof host.contains === 'function' && host.contains(document.activeElement)) return;
      state.noticeTimer = setTimeout(() => { hideNotice(false); }, 7000);
    }

    function hideNotice(restoreFocus = false) {
      clearTimeout(state.noticeTimer);
      state.currentNotice = '';
      state.noticePersistent = false;
      ui.notice.textContent = '';
      ui.notice.hidden = true;
      if (ui['notice-region']) ui['notice-region'].hidden = true;
      if (ui['notice-dismiss']) ui['notice-dismiss'].hidden = true;
      syncNoticePopover(false);
      const target = restoreFocus ? state.noticeReturnFocus : null;
      state.noticeReturnFocus = null;
      if (target && typeof target.focus === 'function') target.focus();
    }

    function notice(message, error = false, persistent = false) {
      clearTimeout(state.noticeTimer);
      state.currentNotice = message;
      state.noticePersistent = Boolean(persistent);
      const rendered = renderMessage(message);
      ui.notice.textContent = rendered;
      ui.notice.dataset.error = String(error);
      ui.notice.hidden = !message;
      const host = noticeHost();
      if (host && host !== ui.notice) {
        host.dataset.error = String(error);
        host.hidden = !message;
      }
      const floating = state.phase === 'connecting' || state.phase === 'streaming';
      if (ui['notice-dismiss']) ui['notice-dismiss'].hidden = !message || !floating;
      if (message) {
        if (document.activeElement && (!host || typeof host.contains !== 'function' || !host.contains(document.activeElement))) {
          state.noticeReturnFocus = document.activeElement;
        }
        if (floating) syncNoticePopover(true);
        if (rendered && typeof document.ariaNotify === 'function') {
          try { document.ariaNotify(rendered); } catch {}
        }
        scheduleNoticeDismiss();
      } else {
        syncNoticePopover(false);
        state.noticeReturnFocus = null;
      }
    }

    if (typeof document.ariaNotify === 'function' && ui.notice) {
      ui.notice.setAttribute('aria-live', 'off');
    }
    if (ui['notice-dismiss']) {
      ui['notice-dismiss'].addEventListener('click', () => hideNotice(true));
    }
    if (ui['notice-region']) {
      ui['notice-region'].addEventListener('focusin', () => clearTimeout(state.noticeTimer));
      ui['notice-region'].addEventListener('focusout', () => scheduleNoticeDismiss());
    }

    function setPointerHidden(hidden) {
      if (!ui.viewport?.dataset) return;
      if (hidden) ui.viewport.dataset.pointerHidden = 'true';
      else delete ui.viewport.dataset.pointerHidden;
    }

    function unlockKeyboard() {
      try { navigator.keyboard?.unlock?.(); } catch (_) { /* Optional. */ }
    }

    const auxPanelOpen = () => auxPanels.some(([, panel]) => ui[panel] && !ui[panel].hidden);

    function closeAuxPanels(resync = false) {
      const wasOpen = auxPanelOpen();
      for (const [toggle, panel] of auxPanels) {
        if (ui[panel]) ui[panel].hidden = true;
        ui[toggle]?.setAttribute('aria-expanded', 'false');
      }
      if (resync && wasOpen && state.phase === 'streaming') ctx.scheduleResize(200);
    }

    function setPhase(next) {
      state.phase = next;
      ui['connection-status'].dataset.state = next;
      const sessionVisible = next === 'connecting' || next === 'streaming';
      const host = noticeHost();
      // Login feedback must not cover a translated form's actions; session toasts
      // float in the top layer at top-center so they never cover toolbars or drawers.
      if (sessionVisible) {
        ui['session-panel'].after(host);
        if (ui['notice-region']) ui['notice-region'].setAttribute('popover', 'manual');
        if (ui['notice-dismiss']) ui['notice-dismiss'].hidden = !state.currentNotice;
        if (state.currentNotice) syncNoticePopover(true);
      } else {
        syncNoticePopover(false);
        if (ui['notice-region'] && typeof ui['notice-region'].removeAttribute === 'function') {
          ui['notice-region'].removeAttribute('popover');
        }
        if (ui['notice-dismiss']) ui['notice-dismiss'].hidden = true;
        ui['login-form'].before(host);
      }
      ui['login-panel'].hidden = sessionVisible;
      ui['session-panel'].hidden = !sessionVisible;
      ui.disconnect.hidden = !sessionVisible;
      document.body.dataset.session = String(sessionVisible);
      ui.connect.disabled = next !== 'idle' || state.restoreFailed;
      ui['access-code'].disabled = next !== 'idle' || Boolean(state.pairing) || state.tailnet || state.restoreFailed;
      ui['access-code'].required = !state.pairing && !state.tailnet && !state.restoreFailed;
      ui['credential-fields'].hidden = Boolean(state.pairing) || state.tailnet || state.restoreFailed;
      ui['paired-ready'].hidden = !state.pairing;
      ui['forget-pairing'].disabled = next !== 'idle';
      ui['retry-pairing'].hidden = !state.restoreFailed;
      ui['retry-pairing'].disabled = next !== 'idle';
      ui['remember-browser'].disabled = next !== 'idle';
      ui['device-name'].disabled = next !== 'idle' || !ui['remember-browser'].checked;
      document.body.dataset.paired = String(Boolean(state.pairing));
      ui.disconnect.disabled = next === 'stopping';
      if (ui['fullscreen-disconnect']) ui['fullscreen-disconnect'].disabled = next === 'stopping';
      ui['video-placeholder'].hidden = next === 'streaming';
      if (next !== 'streaming') setPointerHidden(false);
      renderDynamicText();
    }

    function updateSoundLabel() {
      ui['sound-toggle'].textContent = t(video.muted ? 'Sound off' : 'Sound on');
      ui['resume-audio'].textContent = state.playbackBlocked ? t("Tap to play video") : t("Tap to enable audio");
    }

    function updateSound() {
      updateSoundLabel();
      ui['sound-toggle'].setAttribute('aria-pressed', String(!video.muted));
      ui['resume-audio'].hidden = !(state.playbackBlocked || (state.wantAudio && state.audioBlocked));
    }

    function updateInputHint() {
      ui['input-hint'].textContent = t(ui['touch-mode'].value === 'direct'
        ? 'Tap to select · one finger to drag · two fingers to scroll'
        : 'One finger to move · tap to click · two fingers to scroll · hold to drag');
    }

    function updateFullscreenLabel() {
      ui['fullscreen-toggle'].textContent = t(document.fullscreenElement ? 'Exit full screen' : 'Full screen');
    }

    function updateStreamInfo() {
      if (!video.videoWidth) return;
      const parts = [`${video.videoWidth} × ${video.videoHeight}`];
      if (state.streamFps) parts.push(t('%1 fps', state.streamFps));
      if (state.streamBitrateMbps >= 0.05) parts.push(`${state.streamBitrateMbps.toFixed(1)} Mbps`);
      if (state.streamRttMs >= 0) parts.push(`${state.streamRttMs} ms`);
      ui['stream-info'].textContent = parts.join(' · ');
    }

    function renderDynamicText() {
      ui['connection-status'].textContent = t({
        idle: state.pairing ? 'Paired' : state.tailnet ? 'Verified by Tailscale' : 'Not connected',
        restoring: 'Checking pairing…', forgetting: 'Removing pairing…', authenticating: 'Authenticating…',
        connecting: 'Connecting…', streaming: 'Connected', stopping: 'Disconnecting…'
      }[state.phase]);
      ui['login-intro'].textContent = t(state.restoreFailed ? 'Cannot confirm pairing. Check again when the network recovers.'
        : state.pairing ? 'This browser is paired with the computer. Select Connect to begin.'
          : state.tailnet ? 'Tailscale verified your device. Select Connect; no access code is needed.'
            : 'Enter the 6-digit code from Sharing on your computer or your authenticator app.');
      ui['paired-name'].textContent = state.pairing?.name || t('This browser');
      ui['host-name'].textContent = state.reportedHostName || t('Browser connection');
      ui.notice.textContent = renderMessage(state.currentNotice);
      updateSoundLabel(); updateFullscreenLabel(); updateInputHint(); updateStreamInfo();
    }

    // Fullscreen shows only the desktop; the toolbar appears only from the compact
    // top-center pill or its narrow center hotzone so the remote menu bar stays clear.
    function showControls(sticky = false) {
      clearTimeout(state.controlsTimer);
      ui['session-panel'].dataset.controls = 'shown';
      ui['show-controls'].hidden = true;
      if (!sticky && document.fullscreenElement) state.controlsTimer = setTimeout(hideControls, 3000);
    }

    function hideControls() {
      if (!document.fullscreenElement) return;
      if (ui['session-panel'].querySelector?.('.toolbar:focus-within, .aux-panel:not([hidden])')) { showControls(); return; }
      ui['session-panel'].dataset.controls = 'hidden';
      ui['show-controls'].hidden = false;
    }

    let syncToolbarTabStops = () => {};
    const toolbarElement = ui['session-panel'].querySelector?.('.toolbar');
    if (toolbarElement) {
      toolbarElement.addEventListener('pointerenter', () => { setPointerHidden(false); showControls(true); });
      toolbarElement.addEventListener('pointerleave', () => showControls());
      // Native focusgroup handles toolbar roving focus in supporting browsers;
      // install a roving-tabindex fallback only where focusgroup is unsupported.
      if (typeof HTMLElement !== 'undefined' && !('focusGroup' in HTMLElement.prototype) && toolbarElement.querySelectorAll) {
        const allToolbarControls = () => [...toolbarElement.querySelectorAll('button, select')];
        const toolbarControls = () => allToolbarControls().filter(element =>
          !element.hidden && !element.parentElement?.hidden &&
          (!element.classList?.contains('fullscreen-only') || Boolean(document.fullscreenElement)));
        syncToolbarTabStops = active => {
          const all = allToolbarControls();
          const items = toolbarControls();
          all.forEach(item => { item.tabIndex = -1; });
          if (!items.length) return;
          const current = items.includes(active) ? active : items[0];
          current.tabIndex = 0;
        };
        syncToolbarTabStops();
        toolbarElement.addEventListener('focusin', ({ target }) => {
          if (toolbarControls().includes(target)) syncToolbarTabStops(target);
        });
        toolbarElement.addEventListener('keydown', event => {
          const items = toolbarControls();
          const index = items.indexOf(event.target);
          if (index < 0 || !items.length) return;
          const rtl = typeof getComputedStyle === 'function' && getComputedStyle(toolbarElement).direction === 'rtl';
          let next = -1;
          if (event.key === 'ArrowRight') next = (index + (rtl ? -1 : 1) + items.length) % items.length;
          else if (event.key === 'ArrowLeft') next = (index + (rtl ? 1 : -1) + items.length) % items.length;
          else if (event.key === 'Home') next = 0;
          else if (event.key === 'End') next = items.length - 1;
          if (next < 0) return;
          event.preventDefault();
          syncToolbarTabStops(items[next]);
          items[next].focus();
        });
      }
    }

    ui['fullscreen-toggle'].addEventListener('click', async () => {
      try {
        ctx.releaseInput();
        if (document.fullscreenElement) await document.exitFullscreen();
        else if (ui['session-panel'].requestFullscreen) await ui['session-panel'].requestFullscreen();
        else notice("Fullscreen is unavailable in this browser. Rotate the iPad for a larger picture.");
      } catch (_) { notice("The browser blocked fullscreen. Keep the page in front and try again."); }
    });
    ui['fullscreen-disconnect']?.addEventListener('click', () => { void ctx.endSession(); });
    document.addEventListener('fullscreenchange', () => {
      ctx.releaseInput();
      updateFullscreenLabel();
      if (document.fullscreenElement) {
        showControls();
        try { navigator.keyboard?.lock?.(['Escape', 'Tab', 'KeyW', 'KeyT', 'KeyN', 'KeyR'])?.catch?.(() => {}); } catch (_) {}
      } else {
        unlockKeyboard();
        clearTimeout(state.controlsTimer);
        delete ui['session-panel'].dataset.controls;
        ui['show-controls'].hidden = true;
      }
      syncToolbarTabStops();
      ctx.scheduleResize(300);
    });
    ui['show-controls'].addEventListener('click', () => showControls());
    ui['session-panel'].addEventListener('pointermove', event => {
      if (!document.fullscreenElement || event.pointerType !== 'mouse') return;
      if (event.clientY <= 4 && Math.abs(event.clientX - window.innerWidth / 2) <= 64) showControls();
    });

    // Moving between displays can change DPR without changing the CSS rectangle.
    // Rearm the query at each new ratio; ResizeObserver alone misses this case.
    let densityQuery;
    function watchDensity() {
      densityQuery?.removeEventListener('change', watchDensity);
      densityQuery = window.matchMedia(`(resolution: ${window.devicePixelRatio || 1}dppx)`);
      densityQuery.addEventListener('change', watchDensity);
      ctx.scheduleResize();
    }

    Object.assign(ctx, {
      notice, hideNotice, setPointerHidden, unlockKeyboard, auxPanelOpen, closeAuxPanels,
      setPhase, updateSoundLabel, updateSound, updateInputHint, updateFullscreenLabel,
      updateStreamInfo, renderDynamicText, showControls, hideControls, syncToolbarTabStops,
      watchDensity
    });
  };
})();
