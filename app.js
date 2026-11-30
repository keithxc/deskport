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
      if (saved === osTheme()) {
        applyTheme(null, true);
      } else {
        syncThemeButton();
      }
    });
    syncThemeButton();
  }

  // Close language dropdown on Escape or outside click
  const langSwitch = document.querySelector('details.lang-switch');
  if (langSwitch) {
    document.addEventListener('click', (e) => {
      if (langSwitch.open && !langSwitch.contains(e.target)) {
        langSwitch.open = false;
      }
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

  // Lazy video hydration & visibility playback control
  function hydrateVideo(video) {
    if (!video || video.dataset.hydrated === '1') return;
    let changed = false;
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
    const p = video.play();
    if (p && typeof p.catch === 'function') p.catch(() => {});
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

  document.querySelectorAll('video[data-lazy-video]').forEach((video) => {
    video.addEventListener('play', () => syncPlayButton(video));
    video.addEventListener('pause', () => syncPlayButton(video));
    if (reducedMotion.matches) {
      video.removeAttribute('autoplay');
      video.pause();
    }
  });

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

  // IntersectionObserver for viewport lazy video playback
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
    }, { rootMargin: '120px 0px', threshold: 0.25 });

    document.querySelectorAll('video[data-lazy-video]').forEach((v) => io.observe(v));
  }

  // WAI-APG ARIA Tabs for the 6-Clip Official-Bezel Demo Theater
  const tablist = document.querySelector('[role="tablist"]');
  if (tablist) {
    const tabs = Array.from(tablist.querySelectorAll('[role="tab"]'));
    function activateTab(tab, focusTab) {
      tabs.forEach((t) => {
        const selected = t === tab;
        t.setAttribute('aria-selected', String(selected));
        t.tabIndex = selected ? 0 : -1;
        const panel = document.getElementById(t.getAttribute('aria-controls'));
        if (!panel) return;
        panel.hidden = !selected;
        const video = panel.querySelector('video');
        if (video) {
          if (selected) {
            hydrateVideo(video);
            safePlay(video);
            syncPlayButton(video);
          } else {
            video.pause();
          }
        }
      });
      if (focusTab) tab.focus();
    }

    tabs.forEach((tab, idx) => {
      tab.addEventListener('click', () => activateTab(tab, false));
      tab.addEventListener('keydown', (e) => {
        let next = null;
        if (e.key === 'ArrowRight') next = (idx + 1) % tabs.length;
        else if (e.key === 'ArrowLeft') next = (idx - 1 + tabs.length) % tabs.length;
        else if (e.key === 'Home') next = 0;
        else if (e.key === 'End') next = tabs.length - 1;
        if (next !== null) {
          e.preventDefault();
          activateTab(tabs[next], true);
        }
      });
    });

    // Ensure initial selected tab's video is ready
    const initial = tabs.find((t) => t.getAttribute('aria-selected') === 'true') || tabs[0];
    if (initial) activateTab(initial, false);
  }
})();
