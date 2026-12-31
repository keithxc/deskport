(() => {
  const THEME_KEY = 'deskport-theme';
  const root = document.documentElement;
  const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)');
  const darkQuery = window.matchMedia('(prefers-color-scheme: dark)');

  function osTheme() {
    return darkQuery.matches ? 'dark' : 'light';
  }

  function currentTheme() {
    return root.dataset.theme || osTheme();
  }

  function applyTheme(choice, persist) {
    const os = osTheme();
    if (!choice || choice === os) {
      delete root.dataset.theme;
      if (persist) {
        try { localStorage.removeItem(THEME_KEY); } catch (_) {}
      }
    } else {
      root.dataset.theme = choice;
      if (persist) {
        try { localStorage.setItem(THEME_KEY, choice); } catch (_) {}
      }
    }
    syncThemeButton();
  }

  function syncThemeButton() {
    const btn = document.querySelector('[data-theme-toggle]');
    if (!btn) return;
    const isDark = currentTheme() === 'dark';
    btn.setAttribute('aria-pressed', String(isDark));
    btn.title = isDark ? 'Switch to light mode' : 'Switch to dark mode';
    const sun = btn.querySelector('.icon-sun');
    const moon = btn.querySelector('.icon-moon');
    if (sun && moon) {
      sun.style.display = isDark ? 'block' : 'none';
      moon.style.display = isDark ? 'none' : 'block';
    }
  }

  const themeBtn = document.querySelector('[data-theme-toggle]');
  if (themeBtn) {
    themeBtn.addEventListener('click', () => {
      const next = currentTheme() === 'dark' ? 'light' : 'dark';
      applyTheme(next, true);
    });
    darkQuery.addEventListener('change', () => {
      let saved = null;
      try { saved = localStorage.getItem(THEME_KEY); } catch (_) {}
      if (saved === osTheme()) applyTheme(null, true);
      else syncThemeButton();
    });
    syncThemeButton();
  }

  // Close language dropdown on Escape or outside click
  const langSwitch = document.querySelector('details.lang-switch');
  if (langSwitch) {
    document.addEventListener('click', (e) => {
      if (langSwitch.open && !langSwitch.contains(e.target)) langSwitch.open = false;
    });
    document.addEventListener('keydown', (e) => {
      if (e.key === 'Escape' && langSwitch.open) {
        langSwitch.open = false;
        langSwitch.querySelector('summary')?.focus();
      }
    });
  }

  // Native top-layer mobile navigation drawer
  const menuBtn = document.querySelector('[data-menu-open]');
  if (menuBtn) {
    let drawer = null;
    function ensureDrawer() {
      if (drawer) return drawer;
      drawer = document.createElement('dialog');
      drawer.className = 'nav-drawer';
      drawer.setAttribute('closedby', 'any');
      drawer.setAttribute('aria-label', 'Navigation');

      const head = document.createElement('div');
      head.className = 'drawer-head';
      const title = document.createElement('span');
      title.textContent = 'DeskPort';
      const closeBtn = document.createElement('button');
      closeBtn.type = 'button';
      closeBtn.className = 'icon-btn';
      closeBtn.setAttribute('aria-label', 'Close menu');
      closeBtn.textContent = '✕';
      closeBtn.addEventListener('click', () => drawer.close());
      head.append(title, closeBtn);

      const list = document.createElement('div');
      list.className = 'drawer-links';
      const hub = document.querySelector('.hub-link');
      if (hub) list.append(hub.cloneNode(true));
      document.querySelectorAll('.site-header nav > a').forEach((a) => {
        const clone = a.cloneNode(true);
        clone.addEventListener('click', () => drawer.close());
        list.append(clone);
      });

      drawer.append(head, list);
      drawer.addEventListener('click', (e) => {
        if (e.target === drawer) drawer.close();
      });
      document.body.append(drawer);
      return drawer;
    }

    menuBtn.addEventListener('click', () => {
      const d = ensureDrawer();
      if (typeof d.showModal === 'function') d.showModal();
    });
  }

  // Copy buttons via Invoker Commands (--copy) with CommandEvent fallback
  const copyTimers = new WeakMap();
  let lastCopyMessage = '';

  function reportCopy(button, ok) {
    const tip = button.nextElementSibling;
    clearTimeout(copyTimers.get(button));
    button.removeAttribute('data-copied');
    button.removeAttribute('data-failed');
    let message = ok
      ? (button.dataset.copiedLabel || 'Copied')
      : (button.dataset.failedLabel || 'Copy failed');
    if (message === lastCopyMessage) message += '\u00A0';
    lastCopyMessage = message;
    if (tip) tip.textContent = '';
    void button.offsetWidth;
    button.setAttribute(ok ? 'data-copied' : 'data-failed', '');
    if (tip) requestAnimationFrame(() => { tip.textContent = message; });
    copyTimers.set(button, setTimeout(() => {
      button.removeAttribute('data-copied');
      button.removeAttribute('data-failed');
      if (tip) tip.textContent = '';
    }, 2000));
  }

  function legacyCopy(text) {
    const field = Object.assign(document.createElement('textarea'), { value: text });
    field.setAttribute('readonly', '');
    field.style.cssText = 'position:fixed;inset-block-start:0;opacity:0';
    document.body.append(field);
    field.select();
    try { return document.execCommand('copy'); } finally { field.remove(); }
  }

  async function runCopy(button, target) {
    if (!target) return;
    const text = target.matches('input, textarea') ? target.value : target.innerText.trim();
    if (!text) return;
    try {
      await navigator.clipboard.writeText(text);
      reportCopy(button, true);
    } catch {
      try {
        if (legacyCopy(text)) { reportCopy(button, true); return; }
      } catch {}
      reportCopy(button, false);
    }
  }

  if ('CommandEvent' in window) {
    document.addEventListener('command', (event) => {
      if (event.command === '--copy') runCopy(event.source, event.target);
    }, true);
  } else {
    document.addEventListener('click', (event) => {
      const button = event.target.closest('button[command="--copy"]');
      if (!button) return;
      const target = document.getElementById(button.getAttribute('commandfor'));
      if (target) runCopy(button, target);
    });
  }

  // Lazy video hydration, reduced-motion sync & IntersectionObserver fallback
  const supportsLazyMedia = Object.hasOwn(HTMLMediaElement.prototype, 'loading');

  function hydrateVideo(video) {
    if (!video || video.dataset.hydrated === '1') return;
    let changed = false;
    if (video.getAttribute('loading') === 'lazy') {
      video.removeAttribute('loading');
      changed = true;
    }
    if (video.dataset.poster) {
      video.poster = video.dataset.poster;
      delete video.dataset.poster;
    }
    if (video.preload === 'none') {
      video.preload = 'metadata';
    }
    video.querySelectorAll('source[data-src]').forEach((src) => {
      src.src = src.dataset.src;
      src.removeAttribute('data-src');
      changed = true;
    });
    if (changed) {
      video.dataset.hydrated = '1';
      video.load();
    }
  }

  function safePlay(video) {
    if (!video || reducedMotion.matches || video.dataset.userPaused === '1') return;
    hydrateVideo(video);
    const attempt = () => {
      if (reducedMotion.matches || video.dataset.userPaused === '1') return;
      const panel = video.closest('[role="tabpanel"]');
      if (panel && panel.hidden) return;
      if (!video.paused && !video.ended) return;
      const p = video.play();
      if (p && typeof p.catch === 'function') p.catch(() => {});
    };
    if (video.readyState < 2) {
      video.addEventListener('loadeddata', attempt, { once: true });
      video.addEventListener('canplay', attempt, { once: true });
    }
    attempt();
  }

  function syncPlayButton(video) {
    const id = video.id;
    if (!id) return;
    document.querySelectorAll('[data-video-toggle]').forEach((btn) => {
      const firstId = btn.dataset.videoToggle.split(',')[0].trim();
      if (firstId !== id) return;
      const playing = !video.paused && !video.ended;
      btn.setAttribute('aria-pressed', String(playing));
      btn.textContent = playing ? (btn.dataset.pauseLabel || 'Pause') : (btn.dataset.playLabel || 'Play');
    });
  }

  function syncReducedMotion(prefers) {
    document.querySelectorAll('video[data-lazy-video]').forEach((video) => {
      if (prefers) {
        video.removeAttribute('autoplay');
        video.pause();
      }
    });
  }

  document.querySelectorAll('video[data-lazy-video]').forEach((video) => {
    video.addEventListener('play', () => syncPlayButton(video));
    video.addEventListener('pause', () => syncPlayButton(video));
    if (!supportsLazyMedia && video.getAttribute('loading') === 'lazy' && video.hasAttribute('poster')) {
      video.dataset.poster = video.getAttribute('poster');
      video.removeAttribute('poster');
    }
  });
  syncReducedMotion(reducedMotion.matches);
  reducedMotion.addEventListener('change', (e) => syncReducedMotion(e.matches));

  document.querySelectorAll('[data-video-toggle]').forEach((btn) => {
    btn.addEventListener('click', () => {
      const ids = btn.dataset.videoToggle.split(',').map((s) => s.trim()).filter(Boolean);
      const vids = ids.map((id) => document.getElementById(id)).filter(Boolean);
      if (!vids.length) return;
      const shouldPlay = vids[0].paused;
      vids.forEach((video) => {
        hydrateVideo(video);
        if (shouldPlay) {
          video.dataset.userPaused = '0';
          const p = video.play();
          if (p && typeof p.catch === 'function') p.catch(() => {});
        } else {
          video.dataset.userPaused = '1';
          video.pause();
        }
      });
      btn.setAttribute('aria-pressed', String(shouldPlay));
      btn.textContent = shouldPlay ? (btn.dataset.pauseLabel || 'Pause') : (btn.dataset.playLabel || 'Play');
    });
  });

  document.querySelectorAll('[data-video-restart]').forEach((btn) => {
    btn.addEventListener('click', () => {
      const video = document.getElementById(btn.dataset.videoRestart);
      if (!video) return;
      hydrateVideo(video);
      video.currentTime = 0;
      video.dataset.userPaused = '0';
      const p = video.play();
      if (p && typeof p.catch === 'function') p.catch(() => {});
      syncPlayButton(video);
    });
  });

  document.querySelectorAll('[data-video-fs]').forEach((btn) => {
    btn.addEventListener('click', () => {
      const video = document.getElementById(btn.dataset.videoFs);
      if (!video) return;
      hydrateVideo(video);
      if (video.requestFullscreen) video.requestFullscreen().catch(() => {});
      else if (video.webkitEnterFullscreen) video.webkitEnterFullscreen();
    });
  });

  if ('IntersectionObserver' in window) {
    const io = new IntersectionObserver((entries) => {
      entries.forEach((entry) => {
        const video = entry.target;
        const panel = video.closest('[role="tabpanel"]');
        if (panel && panel.hidden) return;
        if (entry.isIntersecting) {
          hydrateVideo(video);
          safePlay(video);
        } else {
          video.pause();
        }
      });
    }, { rootMargin: '120px 0px', threshold: 0.05 });

    document.querySelectorAll('video[data-lazy-video]').forEach((v) => io.observe(v));
  }

  // Accessible single-row scrolling Tabs for the 8-Clip Live Demo Theater
  const tablist = document.querySelector('[role="tablist"]');
  if (tablist) {
    const tabs = Array.from(tablist.querySelectorAll('[role="tab"]'));
    const panels = tabs.map((t) => document.getElementById(t.dataset.panel)).filter(Boolean);

    function activateTab(tab, opts = {}) {
      tabs.forEach((t) => {
        const selected = t === tab;
        t.setAttribute('aria-selected', String(selected));
        t.tabIndex = selected ? 0 : -1;
        t.toggleAttribute('focusgroupstart', selected);
        const panel = document.getElementById(t.dataset.panel);
        if (!panel) return;
        if (selected) {
          panel.removeAttribute('hidden');
          const video = panel.querySelector('video');
          if (video) {
            hydrateVideo(video);
            if (!opts.skipPlay) safePlay(video);
            syncPlayButton(video);
          }
        } else {
          panel.hidden = 'until-found';
          const video = panel.querySelector('video');
          if (video) video.pause();
        }
      });
      if (opts.scroll !== false && typeof tab.scrollIntoView === 'function') {
        try { tab.scrollIntoView({ block: 'nearest', inline: 'nearest', container: 'nearest' }); }
        catch { tab.scrollIntoView({ block: 'nearest', inline: 'nearest' }); }
      }
      if (opts.focus) tab.focus();
    }

    // Selection by activation (media starts only when activated, not while arrowing past)
    tabs.forEach((tab, idx) => {
      tab.addEventListener('click', () => activateTab(tab, { focus: false }));
      tab.addEventListener('keydown', (e) => {
        const rtl = getComputedStyle(tablist).direction === 'rtl';
        let next = null;
        if (e.key === 'ArrowRight') next = (idx + (rtl ? -1 : 1) + tabs.length) % tabs.length;
        else if (e.key === 'ArrowLeft') next = (idx + (rtl ? 1 : -1) + tabs.length) % tabs.length;
        else if (e.key === 'Home') next = 0;
        else if (e.key === 'End') next = tabs.length - 1;
        else if (e.key === 'Enter' || e.key === ' ') {
          e.preventDefault();
          activateTab(tab, { focus: true });
          return;
        }
        if (next !== null) {
          e.preventDefault();
          tabs[next].focus();
          try { tabs[next].scrollIntoView({ block: 'nearest', inline: 'nearest', container: 'nearest' }); }
          catch { tabs[next].scrollIntoView({ block: 'nearest', inline: 'nearest' }); }
        }
      });
    });

    // Find-in-page support via hidden="until-found" beforematch
    panels.forEach((panel) => {
      panel.addEventListener('beforematch', () => {
        const owner = tabs.find((t) => t.dataset.panel === panel.id);
        if (owner) activateTab(owner, { focus: false, skipPlay: true });
      });
    });

    // Scrollability fade fallback when CSS scroll-driven animations are unsupported
    if (!CSS.supports('animation-timeline', 'scroll()') && 'IntersectionObserver' in window && tabs.length >= 2) {
      const first = tabs[0];
      const last = tabs[tabs.length - 1];
      const edgeObserver = new IntersectionObserver((entries) => {
        entries.forEach(({ target, intersectionRatio }) => {
          tablist.classList.toggle(target === first ? 'more-start' : 'more-end', intersectionRatio < 1);
        });
      }, { root: tablist, threshold: 1, rootMargin: '1px' });
      edgeObserver.observe(first);
      edgeObserver.observe(last);
    }

    const initial = tabs.find((t) => t.getAttribute('aria-selected') === 'true') || tabs[0];
    if (initial) activateTab(initial, { focus: false, scroll: false });
  }
// === DESKPORT-SEO-ACCORDION-START ===
  // Accordion Expand/Collapse All via Invoker Commands (--toggle-all) with click fallback
  function toggleAccordionAll(button, accordion) {
    if (!button || !accordion) return;
    const expand = button.getAttribute('aria-expanded') !== 'true';
    accordion.querySelectorAll(':scope > details').forEach((d) => { d.open = expand; });
    button.setAttribute('aria-expanded', String(expand));
  }

  if (Object.hasOwn(HTMLButtonElement.prototype, 'commandForElement')) {
    document.addEventListener('command', (event) => {
      if (event.command !== '--toggle-all') return;
      toggleAccordionAll(event.source, event.target);
    }, true);
  } else {
    document.addEventListener('click', (event) => {
      const btn = event.target.closest('button[command="--toggle-all"]');
      if (!btn) return;
      const accordion = document.getElementById(btn.getAttribute('commandfor'));
      toggleAccordionAll(btn, accordion);
    });
  }

  document.addEventListener('toggle', (event) => {
    if (!(event.target instanceof HTMLDetailsElement)) return;
    if (!event.target.matches('.faq-accordion > details')) return;
    const accordion = event.target.parentElement;
    const btn = accordion?.querySelector('button[command="--toggle-all"]');
    if (!btn) return;
    const items = accordion.querySelectorAll(':scope > details');
    const allOpen = Array.prototype.every.call(items, (d) => d.open);
    btn.setAttribute('aria-expanded', String(allOpen));
  }, true);
// === DESKPORT-SEO-ACCORDION-END ===
})();
