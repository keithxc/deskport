/* DeskPort browser input transport, pointer/touch gestures, keyboard, IME and clipboard panels. */
(() => {
  'use strict';

  const ns = window.DeskPortBrowser = window.DeskPortBrowser || {};

  const keyCodes = {
    Backspace: 8, Tab: 9, Enter: 13, NumpadEnter: 13, ShiftLeft: 16, ShiftRight: 16,
    ControlLeft: 17, ControlRight: 17, AltLeft: 18, AltRight: 18, Pause: 19, CapsLock: 20,
    Escape: 27, Space: 32, PageUp: 33, PageDown: 34, End: 35, Home: 36,
    ArrowLeft: 37, ArrowUp: 38, ArrowRight: 39, ArrowDown: 40, PrintScreen: 44, Insert: 45,
    Delete: 46, MetaLeft: 91, MetaRight: 92, ContextMenu: 93, NumpadMultiply: 106,
    NumpadAdd: 107, NumpadSubtract: 109, NumpadDecimal: 110, NumpadDivide: 111,
    NumLock: 144, ScrollLock: 145, Semicolon: 186, Equal: 187, Comma: 188, Minus: 189,
    Period: 190, Slash: 191, Backquote: 192, BracketLeft: 219, Backslash: 220,
    BracketRight: 221, Quote: 222, IntlBackslash: 226
  };

  function virtualKey(code) {
    if (/^Key[A-Z]$/.test(code)) return code.charCodeAt(3);
    if (/^Digit[0-9]$/.test(code)) return code.charCodeAt(5);
    if (/^Numpad[0-9]$/.test(code)) return 96 + Number(code[6]);
    if (/^F([1-9]|1[0-9]|2[0-4])$/.test(code)) return 111 + Number(code.slice(1));
    return keyCodes[code];
  }

  ns.initInput = ctx => {
    const { ui, video, state, modifierKeyFlags, errorMessages, errorMessage } = ctx;

    function syncStickyModifiers() {
      if (!ui['shortcuts-panel']?.querySelectorAll) return;
      for (const element of ui['shortcuts-panel'].querySelectorAll('[data-sticky="true"]')) {
        element.setAttribute('aria-pressed', String(state.stickyModifiers.has(Number(element.dataset.keys))));
      }
    }

    function stickyModifierBits() {
      let flags = 0;
      for (const key of state.stickyModifiers) flags |= modifierKeyFlags[key] || 0;
      return flags;
    }

    function clearStickyModifiers(sendRelease = true) {
      if (!state.stickyModifiers.size) return;
      const held = [...state.stickyModifiers];
      state.stickyModifiers.clear();
      syncStickyModifiers();
      if (!sendRelease) return;
      let flags = 0;
      for (const key of held) flags |= modifierKeyFlags[key] || 0;
      for (const key of held.reverse()) {
        flags &= ~(modifierKeyFlags[key] || 0);
        sendInput({ type: 'key', key, down: false, modifiers: flags });
      }
    }

    function cancelPendingPointer() {
      if (state.pointerFrame && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(state.pointerFrame);
      state.pointerFrame = 0;
      state.pendingPointer = null;
      state.lastSentMove = null;
    }

    function resetGesture() {
      if (state.gesture) clearTimeout(state.gesture.holdTimer);
      state.gesture = null;
      state.pointers.clear();
      state.wheelX = state.wheelY = 0;
    }

    function sendInputNow(event, allowConnecting = false) {
      if (!state.token || (state.phase !== 'streaming' && !(allowConnecting && state.phase === 'connecting'))) return false;
      if (state.channel?.readyState === 'open' && !state.inputDraining && !state.inputQueue.length) {
        if (state.channel.bufferedAmount >= 65536) {
          // Switching transports here could deliver a key-up before its queued key-down.
          // A dropped blur release is unsafe too. Defer termination so the release
          // inside endSession cannot recursively start another teardown.
          const currentGeneration = state.generation;
          queueMicrotask(() => {
            if (currentGeneration === state.generation && ['connecting', 'streaming'].includes(state.phase)) {
              void ctx.failSession("Input congested. Disconnected to release remote keys. Reconnect to try again.");
            }
          });
          return false;
        }
        try { state.channel.send(JSON.stringify(event)); return true; } catch (_) { /* Use the authenticated HTTP fallback. */ }
      }
      // Keep HTTP input ordered and bounded. Old pointer movement may be superseded, keys may not.
      const previous = state.inputQueue[state.inputQueue.length - 1];
      if (event.type === 'release') state.inputQueue = [event];
      else if (event.type === 'move' && previous?.type === 'move') state.inputQueue[state.inputQueue.length - 1] = event;
      else if (event.type === 'relative' && previous?.type === 'relative') {
        previous.dx = Math.max(-32767, Math.min(32767, previous.dx + event.dx));
        previous.dy = Math.max(-32767, Math.min(32767, previous.dy + event.dy));
      } else if (state.inputQueue.length < 64) state.inputQueue.push(event);
      else { state.inputQueue = [{ type: 'release' }]; ctx.notice("Input congested. Keys released. Try again later.", true); }
      void drainInput();
      return true;
    }

    function flushPointer() {
      if (state.pointerFrame && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(state.pointerFrame);
      state.pointerFrame = 0;
      const next = state.pendingPointer;
      state.pendingPointer = null;
      if (!next) return;
      if (next.type === 'move') state.lastSentMove = next;
      sendInputNow(next);
    }

    function queuePointer(event) {
      if (event.type === 'move') {
        if (!state.pendingPointer && state.lastSentMove &&
            state.lastSentMove.x === event.x && state.lastSentMove.y === event.y &&
            state.lastSentMove.width === event.width && state.lastSentMove.height === event.height) return;
        state.pendingPointer = event;
      } else if (event.type === 'relative') {
        if (state.pendingPointer?.type === 'relative') {
          state.pendingPointer.dx = Math.max(-32767, Math.min(32767, state.pendingPointer.dx + event.dx));
          state.pendingPointer.dy = Math.max(-32767, Math.min(32767, state.pendingPointer.dy + event.dy));
        } else {
          if (state.pendingPointer) flushPointer();
          state.pendingPointer = { type: 'relative', dx: event.dx, dy: event.dy };
        }
      }
      // Coalesce high-rate mouse/trackpad movement per frame so 500–1000 Hz mice
      // do not trip the host's 500 pkt/s flood reset while keeping clicks exact.
      if (typeof requestAnimationFrame !== 'function') { flushPointer(); return; }
      if (!state.pointerFrame) state.pointerFrame = requestAnimationFrame(flushPointer);
    }

    function sendInput(event, allowConnecting = false) {
      if (event.type === 'release') cancelPendingPointer();
      else flushPointer();
      return sendInputNow(event, allowConnecting);
    }

    async function drainInput() {
      if (state.inputDraining) return;
      state.inputDraining = true;
      const currentGeneration = state.generation;
      try {
        while (state.inputQueue.length && currentGeneration === state.generation && state.token) {
          await ctx.api('/api/session/input', { event: state.inputQueue.shift() }, { timeout: 4000 });
        }
      } catch (error) {
        state.inputQueue = [];
        if (currentGeneration === state.generation) ctx.failSession({ source: 'Remote input disconnected. %1', args: [errorMessage(error)] });
      } finally {
        state.inputDraining = false;
        if (state.inputQueue.length && state.token) void drainInput();
      }
    }

    function releaseInput() {
      sendInput({ type: 'release' }, true);
      state.pressedKeys.clear();
      state.pressedButtons.clear();
      state.stickyModifiers.clear();
      syncStickyModifiers();
      resetGesture();
    }

    function button(number, down) {
      if (down) state.pressedButtons.add(number); else state.pressedButtons.delete(number);
      sendInput({ type: 'button', button: number, down });
    }

    function click(number) { button(number, true); button(number, false); clearStickyModifiers(true); }

    function videoMetrics() {
      const rect = ui.viewport.getBoundingClientRect();
      const width = video.videoWidth || 1920;
      const height = video.videoHeight || 1080;
      const scale = Math.min(rect.width / width, rect.height / height);
      const left = rect.left + (rect.width - width * scale) / 2;
      const top = rect.top + (rect.height - height * scale) / 2;
      return { width, height, scale, left, top, right: left + width * scale, bottom: top + height * scale };
    }

    function videoPosition(clientX, clientY) {
      const { width, height, scale, left, top } = videoMetrics();
      return {
        type: 'move', x: Math.max(0, Math.min(width - 1, Math.round((clientX - left) / scale))),
        y: Math.max(0, Math.min(height - 1, Math.round((clientY - top) / scale))), width, height
      };
    }

    function pointInsideVideo(clientX, clientY) {
      const { left, top, right, bottom } = videoMetrics();
      return clientX >= left && clientX <= right && clientY >= top && clientY <= bottom;
    }

    function scrollPixels(dx, dy) {
      // DOM positive Y scrolls down; DeskPort positive Y scrolls up. One CSS pixel = one wheel unit.
      state.wheelX += dx;
      state.wheelY -= dy;
      const x = Math.trunc(state.wheelX);
      const y = Math.trunc(state.wheelY);
      if (x || y) {
        sendInput({ type: 'scroll', x: Math.max(-32767, Math.min(32767, x)), y: Math.max(-32767, Math.min(32767, y)) });
        state.wheelX -= x;
        state.wheelY -= y;
      }
    }

    ui.viewport.addEventListener('pointerdown', event => {
      if (state.phase !== 'streaming' || event.target === ui['resume-audio'] || event.target === ui['show-controls']) return;
      event.preventDefault();
      if (document.fullscreenElement && !ctx.auxPanelOpen()) ctx.hideControls();
      ui.viewport.focus({ preventScroll: true });
      ui.viewport.setPointerCapture(event.pointerId);
      if (event.pointerType !== 'touch') {
        const pos = videoPosition(event.clientX, event.clientY);
        state.lastSentMove = pos;
        sendInput(pos);
        const number = [1, 2, 3, 4, 5][event.button];
        if (number) button(number, true);
        return;
      }
      ctx.setPointerHidden(false);
      state.pointers.set(event.pointerId, { x: event.clientX, y: event.clientY });
      if (!state.gesture) {
        state.gesture = { x: event.clientX, y: event.clientY, started: performance.now(), moved: false, multi: false, dragging: false, holdTimer: 0 };
        if (ui['touch-mode'].value === 'direct') {
          const pos = videoPosition(event.clientX, event.clientY);
          state.lastSentMove = pos;
          sendInput(pos);
          button(1, true);
          state.gesture.dragging = true;
        } else {
          state.gesture.holdTimer = setTimeout(() => {
            if (state.gesture && !state.gesture.moved && !state.gesture.multi && state.pointers.size === 1) { button(1, true); state.gesture.dragging = true; }
          }, 450);
        }
      } else {
        clearTimeout(state.gesture.holdTimer);
        state.gesture.multi = true;
        if (state.gesture.dragging) { button(1, false); state.gesture.dragging = false; }
      }
    });

    ui.viewport.addEventListener('pointermove', event => {
      if (state.phase !== 'streaming') return;
      if (event.pointerType !== 'touch') {
        ctx.setPointerHidden(event.pointerType === 'mouse' && pointInsideVideo(event.clientX, event.clientY));
        queuePointer(videoPosition(event.clientX, event.clientY));
        return;
      }
      const previous = state.pointers.get(event.pointerId);
      if (!previous || !state.gesture) return;
      event.preventDefault();
      const dx = event.clientX - previous.x;
      const dy = event.clientY - previous.y;
      state.pointers.set(event.pointerId, { x: event.clientX, y: event.clientY });
      if (Math.hypot(event.clientX - state.gesture.x, event.clientY - state.gesture.y) > 6) { state.gesture.moved = true; clearTimeout(state.gesture.holdTimer); }
      // Average across active fingers so two-finger scroll does not double speed.
      if (state.pointers.size > 1) scrollPixels((-dx * 1.5) / state.pointers.size, (-dy * 1.5) / state.pointers.size);
      else if (!state.gesture.multi) {
        if (ui['touch-mode'].value === 'direct') queuePointer(videoPosition(event.clientX, event.clientY));
        else if (dx || dy) queuePointer({ type: 'relative', dx: Math.round(dx * 1.6), dy: Math.round(dy * 1.6) });
      }
    });
    ui.viewport.addEventListener('pointerleave', () => ctx.setPointerHidden(false));

    function pointerUp(event) {
      flushPointer();
      if (event.pointerType !== 'touch') {
        const number = [1, 2, 3, 4, 5][event.button];
        if (number && state.pressedButtons.has(number)) { button(number, false); clearStickyModifiers(true); }
      } else if (state.gesture) {
        state.pointers.delete(event.pointerId);
        if (!state.pointers.size) {
          clearTimeout(state.gesture.holdTimer);
          if (state.gesture.dragging) { button(1, false); clearStickyModifiers(true); }
          else if (!state.gesture.moved && performance.now() - state.gesture.started < 450) click(state.gesture.multi ? 3 : 1);
          resetGesture();
        }
      }
      if (ui.viewport.hasPointerCapture?.(event.pointerId)) ui.viewport.releasePointerCapture(event.pointerId);
    }
    ui.viewport.addEventListener('pointerup', pointerUp);
    ui.viewport.addEventListener('pointercancel', releaseInput);
    ui.viewport.addEventListener('lostpointercapture', event => {
      if (state.pointers.has(event.pointerId) || state.pressedButtons.size) releaseInput();
    });
    ui.viewport.addEventListener('contextmenu', event => event.preventDefault());
    ui.viewport.addEventListener('wheel', event => {
      if (state.phase !== 'streaming') return;
      event.preventDefault();
      const multiplier = event.deltaMode === 1 ? 40 : event.deltaMode === 2 ? 480 : 1;
      scrollPixels(event.deltaX * multiplier, event.deltaY * multiplier);
    }, { passive: false });

    const modifiers = event => (event.shiftKey ? 1 : 0) | (event.ctrlKey ? 2 : 0) | (event.altKey ? 4 : 0) | (event.metaKey ? 8 : 0) | stickyModifierBits();
    ui.viewport.addEventListener('keydown', event => {
      if (state.phase !== 'streaming' || event.isComposing || state.composing || event.keyCode === 229) return;
      const key = virtualKey(event.code);
      if (!key) return;
      event.preventDefault();
      state.pressedKeys.add(key);
      sendInput({ type: 'key', key, down: true, modifiers: modifiers(event) });
    });
    document.addEventListener('keyup', event => {
      const key = virtualKey(event.code);
      if (!state.pressedKeys.has(key)) return;
      event.preventDefault();
      state.pressedKeys.delete(key);
      sendInput({ type: 'key', key, down: false, modifiers: modifiers(event) });
      // macOS browsers suppress keyup for chorded keys while Command (Meta) is held;
      // release any non-modifier keys still tracked as down when Meta lifts.
      if (key === 91 || key === 92) {
        for (const held of [...state.pressedKeys]) {
          if (!modifierKeyFlags[held]) {
            state.pressedKeys.delete(held);
            sendInput({ type: 'key', key: held, down: false, modifiers: modifiers(event) });
          }
        }
      }
      if (!modifierKeyFlags[key]) clearStickyModifiers(true);
    });
    ui.viewport.addEventListener('blur', () => { ctx.setPointerHidden(false); releaseInput(); });

    ui['remote-text'].addEventListener('compositionstart', () => { state.composing = true; });
    ui['remote-text'].addEventListener('compositionend', () => { state.composing = false; });
    ui['remote-text'].addEventListener('keydown', event => {
      if (event.key === 'Escape' && !event.isComposing && !state.composing && event.keyCode !== 229) {
        event.preventDefault();
        ctx.closeAuxPanels(true);
        ui.viewport.focus({ preventScroll: true });
        return;
      }
      if (event.key === 'Enter' && (event.ctrlKey || event.metaKey || !event.shiftKey)) {
        event.preventDefault();
        // Guard IME candidate confirmation (including Safari's out-of-order keyCode 229).
        if (!(event.ctrlKey || event.metaKey) && (event.isComposing || state.composing || event.keyCode === 229)) return;
        if (typeof ui['text-panel'].requestSubmit === 'function') ui['text-panel'].requestSubmit();
        else ui['text-panel'].dispatchEvent(new Event('submit', { cancelable: true }));
      }
    });
    ui['text-panel'].addEventListener('submit', event => {
      event.preventDefault();
      if (state.composing) return;
      const text = ui['remote-text'].value;
      if (!text) return;
      if (new TextEncoder().encode(text).length > 4096) { ctx.notice("Send up to 4096 bytes at a time. Split the text into smaller parts.", true); return; }
      if (sendInput({ type: 'text', text })) { ui['remote-text'].value = ''; ctx.notice("Text sent to the computer."); }
    });
    ui['paste-text'].addEventListener('click', async () => {
      try {
        const text = await navigator.clipboard.readText();
        ui['remote-text'].value = text;
        ui['remote-text'].focus();
      } catch (_) { ctx.notice("Hold the text box and choose Paste, or use the system paste shortcut."); ui['remote-text'].focus(); }
    });
    ui['clipboard-text']?.addEventListener('keydown', event => {
      if (event.key === 'Escape') {
        event.preventDefault();
        ctx.closeAuxPanels(true);
        ui.viewport.focus({ preventScroll: true });
      } else if (event.key === 'Enter' && (event.ctrlKey || event.metaKey)) {
        event.preventDefault();
        ui['clipboard-push']?.click?.();
      }
    });
    ui['clipboard-pull']?.addEventListener('click', async () => {
      if (state.phase !== 'streaming' || !state.capabilities.clipboard) return;
      const currentGeneration = state.generation;
      try {
        const result = await ctx.api('/api/session/clipboard', undefined, { timeout: 8000 });
        if (currentGeneration !== state.generation) return;
        const text = typeof result.text === 'string' ? result.text : '';
        if (!text) { ctx.notice(errorMessages['clipboard-empty'], true); return; }
        if (ui['clipboard-text']) ui['clipboard-text'].value = text;
        try {
          await navigator.clipboard.writeText(text);
          ctx.notice("Copied to this device.");
        } catch (_) {
          ui['clipboard-text']?.focus?.();
          ui['clipboard-text']?.select?.();
          ctx.notice("Computer text is ready to copy.");
        }
      } catch (error) {
        if (currentGeneration === state.generation) ctx.notice(errorMessage(error), true);
      }
    });
    ui['clipboard-push']?.addEventListener('click', async () => {
      if (state.phase !== 'streaming' || !state.capabilities.clipboard) return;
      let text = ui['clipboard-text']?.value || '';
      if (!text) {
        try { text = await navigator.clipboard.readText(); } catch (_) { text = ''; }
        if (text && ui['clipboard-text']) ui['clipboard-text'].value = text;
      }
      if (!text) {
        ctx.notice("Hold the text box and choose Paste, or use the system paste shortcut.");
        ui['clipboard-text']?.focus?.();
        return;
      }
      if (new TextEncoder().encode(text).length > 131072) {
        ctx.notice("Clipboard text is too large.", true);
        return;
      }
      const currentGeneration = state.generation;
      try {
        await ctx.api('/api/session/clipboard', { text }, { timeout: 8000 });
        if (currentGeneration === state.generation) ctx.notice("Sent to computer.");
      } catch (error) {
        if (currentGeneration === state.generation) ctx.notice(errorMessage(error), true);
      }
    });
    ui['shortcuts-panel'].addEventListener('click', event => {
      const buttonElement = event.target.closest?.('[data-keys]');
      if (!buttonElement) return;
      if (buttonElement.dataset.sticky === 'true') {
        const key = Number(buttonElement.dataset.keys);
        if (state.stickyModifiers.has(key)) {
          state.stickyModifiers.delete(key);
          sendInput({ type: 'key', key, down: false, modifiers: stickyModifierBits() });
        } else {
          state.stickyModifiers.add(key);
          sendInput({ type: 'key', key, down: true, modifiers: stickyModifierBits() });
        }
        syncStickyModifiers();
        return;
      }
      const keys = buttonElement.dataset.keys.split(',').map(Number);
      let flags = stickyModifierBits();
      const flag = key => modifierKeyFlags[key] || 0;
      keys.forEach(key => { flags |= flag(key); sendInput({ type: 'key', key, down: true, modifiers: flags }); });
      keys.reverse().forEach(key => { flags &= ~flag(key); sendInput({ type: 'key', key, down: false, modifiers: flags }); });
      clearStickyModifiers(true);
      ui.viewport.focus({ preventScroll: true });
    });

    Object.assign(ctx, {
      syncStickyModifiers, stickyModifierBits, clearStickyModifiers,
      cancelPendingPointer, resetGesture, sendInputNow, sendInput, releaseInput, click
    });
  };
})();
