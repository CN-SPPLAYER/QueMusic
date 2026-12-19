(function () {
  'use strict';

  var root = document.documentElement;
  var reduceMotion = window.matchMedia('(prefers-reduced-motion: reduce)');
  var hoverFine = window.matchMedia('(hover: hover) and (pointer: fine)');
  var THEME_KEY = 'quemusic.download.theme';

  function storeTheme(theme) {
    try {
      localStorage.setItem(THEME_KEY, theme);
    } catch (e) {}
  }

  function storedTheme() {
    try {
      var value = localStorage.getItem(THEME_KEY);
      return value === 'light' || value === 'dark' ? value : null;
    } catch (e) {
      return null;
    }
  }

  function syncThemeMeta(theme) {
    var color = theme === 'dark' ? '#0f1014' : '#f5f6f8';
    document.querySelectorAll('meta[name="theme-color"]').forEach(function (meta) {
      meta.removeAttribute('media');
      meta.setAttribute('content', color);
    });
  }

  function syncThemeButton(theme) {
    var button = document.getElementById('themeToggle');
    if (!button) return;
    var next = theme === 'dark' ? '浅色' : '深色';
    button.setAttribute('aria-label', '切换到' + next + '主题');
    button.setAttribute('title', '切换到' + next + '主题');
  }

  function applyTheme(theme, origin) {
    var update = function () {
      root.dataset.theme = theme;
      storeTheme(theme);
      syncThemeMeta(theme);
      syncThemeButton(theme);
      document.dispatchEvent(new CustomEvent('qm:themechange'));
    };

    if (document.startViewTransition && origin && !reduceMotion.matches) {
      var transition = document.startViewTransition(update);
      transition.ready.then(function () {
        var x = origin.x;
        var y = origin.y;
        var radius = Math.hypot(Math.max(x, window.innerWidth - x), Math.max(y, window.innerHeight - y));
        root.animate(
          { clipPath: ['circle(0px at ' + x + 'px ' + y + 'px)', 'circle(' + radius + 'px at ' + x + 'px ' + y + 'px)'] },
          { duration: 560, easing: 'cubic-bezier(0.2, 0.75, 0.2, 1)', pseudoElement: '::view-transition-new(root)' }
        );
      }).catch(function () {});
      return;
    }
    update();
  }

  function initTheme() {
    var theme = root.dataset.theme === 'dark' ? 'dark' : 'light';
    syncThemeMeta(theme);
    syncThemeButton(theme);

    var button = document.getElementById('themeToggle');
    if (button) {
      button.addEventListener('click', function () {
        var next = root.dataset.theme === 'dark' ? 'light' : 'dark';
        var rect = button.getBoundingClientRect();
        applyTheme(next, { x: rect.left + rect.width / 2, y: rect.top + rect.height / 2 });
      });
    }

    var media = window.matchMedia('(prefers-color-scheme: dark)');
    var onSystemChange = function (event) {
      if (storedTheme()) return;
      var system = event.matches ? 'dark' : 'light';
      if (system === root.dataset.theme) return;
      applyTheme(system, null);
    };
    if (typeof media.addEventListener === 'function') media.addEventListener('change', onSystemChange);
    else if (typeof media.addListener === 'function') media.addListener(onSystemChange);
  }

  function initNav() {
    var nav = document.getElementById('nav');
    var toTop = document.getElementById('toTop');
    var links = Array.prototype.slice.call(document.querySelectorAll('.nav__link'));
    var sectionIds = ['channels', 'changelog', 'install'];
    var ticking = false;

    function update() {
      ticking = false;
      var y = window.scrollY || window.pageYOffset;
      if (nav) nav.classList.toggle('is-scrolled', y > 8);
      if (toTop) toTop.classList.toggle('is-visible', y > 620);

      var probe = y + (nav ? nav.offsetHeight : 68) + 140;
      var activeId = '';
      sectionIds.forEach(function (id) {
        var section = document.getElementById(id);
        if (section && section.offsetTop <= probe) activeId = id;
      });
      links.forEach(function (link) {
        var href = link.getAttribute('href');
        if (!href || href.charAt(0) !== '#') return;
        link.classList.toggle('is-active', href === '#' + activeId);
      });
    }

    function requestUpdate() {
      if (ticking) return;
      ticking = true;
      window.requestAnimationFrame(update);
    }

    window.addEventListener('scroll', requestUpdate, { passive: true });
    window.addEventListener('resize', requestUpdate);
    update();

    if (toTop) {
      toTop.addEventListener('click', function () {
        window.scrollTo({ top: 0, behavior: reduceMotion.matches ? 'auto' : 'smooth' });
      });
    }
  }

  function initDrawer() {
    var button = document.getElementById('menuBtn');
    var drawer = document.getElementById('drawer');
    var scrim = document.getElementById('scrim');
    if (!button || !drawer || !scrim) return;
    var lastFocus = null;

    function setOpen(open) {
      drawer.classList.toggle('is-open', open);
      scrim.classList.toggle('is-open', open);
      button.setAttribute('aria-expanded', String(open));
      drawer.setAttribute('aria-hidden', String(!open));
      document.body.classList.toggle('no-scroll', open);
      if (open) {
        lastFocus = document.activeElement;
        var first = drawer.querySelector('a');
        if (first) first.focus();
      } else if (lastFocus && typeof lastFocus.focus === 'function') {
        lastFocus.focus();
        lastFocus = null;
      }
    }

    button.addEventListener('click', function () {
      setOpen(!drawer.classList.contains('is-open'));
    });
    scrim.addEventListener('click', function () { setOpen(false); });
    drawer.querySelectorAll('a').forEach(function (link) {
      link.addEventListener('click', function () { setOpen(false); });
    });
    document.addEventListener('keydown', function (event) {
      if (event.key === 'Escape' && drawer.classList.contains('is-open')) setOpen(false);
    });
    window.addEventListener('resize', function () {
      if (window.innerWidth > 860 && drawer.classList.contains('is-open')) setOpen(false);
    });
  }

  function initReveal() {
    var items = Array.prototype.slice.call(document.querySelectorAll('[data-reveal]'));
    if (!items.length) return;
    if (reduceMotion.matches || !('IntersectionObserver' in window)) {
      items.forEach(function (item) { item.classList.add('is-in'); });
      return;
    }
    var observer = new IntersectionObserver(function (entries) {
      entries.forEach(function (entry) {
        if (!entry.isIntersecting) return;
        entry.target.classList.add('is-in');
        observer.unobserve(entry.target);
      });
    }, { threshold: 0.12, rootMargin: '0px 0px -6% 0px' });
    items.forEach(function (item) { observer.observe(item); });
    reduceMotion.addEventListener('change', function (event) {
      if (!event.matches) return;
      items.forEach(function (item) { item.classList.add('is-in'); });
      observer.disconnect();
    });
  }

  function initTilt() {
    var cards = Array.prototype.slice.call(document.querySelectorAll('.channel[data-tilt]'));
    if (!cards.length || reduceMotion.matches || !hoverFine.matches) return;
    cards.forEach(function (card) {
      var frame = 0;
      var pending = null;

      function render() {
        frame = 0;
        if (!pending) return;
        var dx = (pending.x / pending.width - 0.5) * 2;
        var dy = (pending.y / pending.height - 0.5) * 2;
        card.style.setProperty('--mx', (pending.x) + 'px');
        card.style.setProperty('--my', (pending.y) + 'px');
        card.style.setProperty('--ry', (dx * 3.6).toFixed(2) + 'deg');
        card.style.setProperty('--rx', (-dy * 3.2).toFixed(2) + 'deg');
        pending = null;
      }

      card.addEventListener('pointerenter', function () {
        if (!hoverFine.matches || reduceMotion.matches) return;
        card.classList.add('is-tilting');
      });
      card.addEventListener('pointermove', function (event) {
        if (!hoverFine.matches || reduceMotion.matches || event.pointerType !== 'mouse') return;
        var rect = card.getBoundingClientRect();
        pending = { x: event.clientX - rect.left, y: event.clientY - rect.top, width: rect.width, height: rect.height };
        if (!frame) frame = window.requestAnimationFrame(render);
      });
      card.addEventListener('pointerleave', function () {
        card.classList.remove('is-tilting');
        card.style.removeProperty('--rx');
        card.style.removeProperty('--ry');
        card.style.removeProperty('--mx');
        card.style.removeProperty('--my');
        pending = null;
      });
    });
  }

  function initAccordion() {
    var releases = Array.prototype.slice.call(document.querySelectorAll('.release'));
    if (!releases.length) return;

    function setOpen(release, open) {
      var head = release.querySelector('.release__head');
      var body = release.querySelector('.release__body');
      release.classList.toggle('is-open', open);
      if (head) head.setAttribute('aria-expanded', String(open));
      if (body) body.inert = !open;
    }

    releases.forEach(function (release) {
      var head = release.querySelector('.release__head');
      var body = release.querySelector('.release__body');
      var initiallyOpen = release.classList.contains('is-open');
      if (body) body.inert = !initiallyOpen;
      if (!head) return;
      head.addEventListener('click', function () {
        var willOpen = !(head.getAttribute('aria-expanded') === 'true');
        releases.forEach(function (other) {
          if (other !== release) setOpen(other, false);
        });
        setOpen(release, willOpen);
      });
    });
  }

  var toastTimer = 0;
  function showToast(message) {
    var toast = document.getElementById('toast');
    if (!toast) return;
    toast.textContent = message;
    toast.classList.add('is-visible');
    window.clearTimeout(toastTimer);
    toastTimer = window.setTimeout(function () {
      toast.classList.remove('is-visible');
    }, 2200);
  }

  function copyText(text) {
    if (navigator.clipboard && window.isSecureContext) {
      return navigator.clipboard.writeText(text);
    }
    return new Promise(function (resolve, reject) {
      var area = document.createElement('textarea');
      area.value = text;
      area.setAttribute('readonly', '');
      area.style.position = 'fixed';
      area.style.opacity = '0';
      document.body.appendChild(area);
      area.select();
      try {
        var ok = document.execCommand('copy');
        document.body.removeChild(area);
        if (ok) resolve();
        else reject(new Error('copy failed'));
      } catch (e) {
        document.body.removeChild(area);
        reject(e);
      }
    });
  }

  function initCopy() {
    document.querySelectorAll('.copy-btn[data-copy]').forEach(function (button) {
      var timer = 0;
      var label = button.querySelector('.copy-btn__text');
      button.addEventListener('click', function () {
        var value = button.getAttribute('data-copy') || '';
        copyText(value).then(function () {
          button.classList.add('is-done');
          if (label) label.textContent = '已复制';
          showToast('提取码 ' + value + ' 已复制');
          window.clearTimeout(timer);
          timer = window.setTimeout(function () {
            button.classList.remove('is-done');
            if (label) label.textContent = '复制';
          }, 1900);
        }).catch(function () {
          showToast('复制失败，请手动选择提取码');
        });
      });
    });
  }

  function initVinyl() {
    var canvas = document.getElementById('vinylCanvas');
    var turntable = document.getElementById('turntable');
    var heroArt = document.getElementById('heroArt');
    if (!canvas || !turntable || !heroArt) return;
    var ctx = canvas.getContext('2d');
    if (!ctx) return;

    var BAR_COUNT = 72;
    var w = 0;
    var h = 0;
    var cx = 0;
    var cy = 0;
    var R = 0;
    var phase = 0.35;
    var running = false;
    var paused = false;
    var visible = true;
    var rafId = 0;
    var lastTs = 0;
    var bars = [];
    var targetBars = [];
    var i;

    for (i = 0; i < BAR_COUNT; i++) {
      bars.push(0.15);
      targetBars.push(0.15);
    }

    function themeBg() {
      return root.dataset.theme === 'dark' ? '#0f1014' : '#f5f6f8';
    }

    function reshape() {
      var rect = canvas.getBoundingClientRect();
      if (rect.width < 1 || rect.height < 1) return;
      var dpr = Math.min(window.devicePixelRatio || 1, 2);
      w = rect.width;
      h = rect.height;
      canvas.width = Math.round(w * dpr);
      canvas.height = Math.round(h * dpr);
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      cx = w * 0.5;
      cy = h * 0.5;
      R = Math.min(w, h) * 0.292;
    }

    function updateBars(strength) {
      for (var n = 0; n < BAR_COUNT; n++) {
        var ang = (n / BAR_COUNT) * Math.PI * 2;
        var wave = 0.48
          + 0.26 * Math.sin(ang * 3 + phase * 2.05)
          + 0.17 * Math.sin(ang * 5 - phase * 1.35 + 0.6)
          + 0.09 * Math.sin(ang * 8 + phase * 3.1);
        var value = Math.max(0.06, Math.min(1, wave)) * strength;
        targetBars[n] = value;
        bars[n] += (value - bars[n]) * 0.22;
      }
    }

    function drawDisc() {
      var beat = Math.pow(Math.max(0, Math.sin(phase * 1.62)), 5) + 0.35 * Math.pow(Math.max(0, Math.sin(phase * 2.3 + 1.7)), 7);

      var halo = ctx.createRadialGradient(cx, cy, R * 0.95, cx, cy, R * (1.55 + beat * 0.08));
      halo.addColorStop(0, 'rgba(63, 158, 245, 0.16)');
      halo.addColorStop(0.45, 'rgba(180, 140, 245, 0.08)');
      halo.addColorStop(1, 'rgba(63, 158, 245, 0)');
      ctx.save();
      ctx.fillStyle = halo;
      ctx.beginPath();
      ctx.arc(cx, cy, R * 1.66, 0, Math.PI * 2);
      ctx.fill();
      ctx.restore();

      ctx.save();
      ctx.translate(cx, cy);

      ctx.save();
      ctx.setLineDash([2, 11]);
      ctx.lineWidth = 1.2;
      ctx.strokeStyle = 'rgba(63, 158, 245, 0.22)';
      ctx.beginPath();
      ctx.arc(0, 0, R * 1.56, -phase * 0.12, Math.PI * 2 - phase * 0.12);
      ctx.stroke();
      ctx.restore();

      ctx.save();
      ctx.shadowColor = 'rgba(8, 12, 22, 0.32)';
      ctx.shadowBlur = R * 0.34;
      ctx.shadowOffsetY = R * 0.14;
      ctx.beginPath();
      ctx.arc(0, 0, R, 0, Math.PI * 2);
      ctx.fillStyle = '#0b0c10';
      ctx.fill();
      ctx.restore();

      var vinyl = ctx.createRadialGradient(-R * 0.3, -R * 0.34, R * 0.1, 0, 0, R);
      vinyl.addColorStop(0, '#242630');
      vinyl.addColorStop(0.55, '#131419');
      vinyl.addColorStop(1, '#08090c');
      ctx.beginPath();
      ctx.arc(0, 0, R, 0, Math.PI * 2);
      ctx.fillStyle = vinyl;
      ctx.fill();

      ctx.save();
      ctx.rotate(phase * 0.55);

      for (var ring = 0; ring < 26; ring++) {
        var rr = R * (0.4 + (ring / 25) * 0.565);
        ctx.beginPath();
        ctx.arc(0, 0, rr, 0, Math.PI * 2);
        ctx.strokeStyle = ring % 3 === 0 ? 'rgba(255, 255, 255, 0.055)' : 'rgba(255, 255, 255, 0.026)';
        ctx.lineWidth = ring % 3 === 0 ? 1.1 : 0.8;
        ctx.stroke();
      }

      var sheen = ctx.createLinearGradient(-R, -R, R, R);
      sheen.addColorStop(0, 'rgba(255, 255, 255, 0)');
      sheen.addColorStop(0.32, 'rgba(255, 255, 255, 0.05)');
      sheen.addColorStop(0.5, 'rgba(255, 255, 255, 0.12)');
      sheen.addColorStop(0.68, 'rgba(255, 255, 255, 0.04)');
      sheen.addColorStop(1, 'rgba(255, 255, 255, 0)');
      ctx.beginPath();
      ctx.arc(0, 0, R * 0.965, 0, Math.PI * 2);
      ctx.fillStyle = sheen;
      ctx.fill();

      ctx.beginPath();
      ctx.arc(0, 0, R * 0.78, -0.55, 0.25);
      ctx.strokeStyle = 'rgba(255, 255, 255, 0.075)';
      ctx.lineWidth = R * 0.1;
      ctx.stroke();
      ctx.beginPath();
      ctx.arc(0, 0, R * 0.78, Math.PI - 0.55, Math.PI + 0.25);
      ctx.strokeStyle = 'rgba(255, 255, 255, 0.04)';
      ctx.stroke();

      ctx.restore();

      var labelR = R * 0.36;
      var label = ctx.createLinearGradient(-labelR, -labelR, labelR, labelR);
      label.addColorStop(0, '#17b78e');
      label.addColorStop(0.52, '#3f9ef5');
      label.addColorStop(1, '#b48cf5');
      ctx.beginPath();
      ctx.arc(0, 0, labelR, 0, Math.PI * 2);
      ctx.fillStyle = label;
      ctx.fill();

      ctx.save();
      ctx.beginPath();
      ctx.arc(0, 0, labelR, 0, Math.PI * 2);
      ctx.clip();
      ctx.strokeStyle = 'rgba(255, 255, 255, 0.22)';
      ctx.lineWidth = 1.2;
      ctx.beginPath();
      ctx.arc(0, 0, labelR * 0.84, 0, Math.PI * 2);
      ctx.stroke();

      var k = labelR / 17.5;
      ctx.translate(0, 0);
      ctx.rotate(-0.12);
      ctx.scale(k, k);
      ctx.translate(-16, -16.4);
      ctx.fillStyle = '#ffffff';
      ctx.beginPath();
      ctx.ellipse(11.6, 22.4, 4.15, 3.45, -0.32, 0, Math.PI * 2);
      ctx.fill();
      ctx.beginPath();
      ctx.ellipse(21.9, 20.2, 3.55, 2.95, -0.32, 0, Math.PI * 2);
      ctx.fill();
      ctx.strokeStyle = '#ffffff';
      ctx.lineWidth = 2.1;
      ctx.lineCap = 'round';
      ctx.lineJoin = 'round';
      ctx.beginPath();
      ctx.moveTo(15.4, 21.8);
      ctx.lineTo(15.4, 9.2);
      ctx.lineTo(25, 6.8);
      ctx.lineTo(25, 19.4);
      ctx.stroke();
      ctx.restore();

      ctx.beginPath();
      ctx.arc(0, 0, R * 0.038, 0, Math.PI * 2);
      ctx.fillStyle = 'rgba(0, 0, 0, 0.5)';
      ctx.fill();
      ctx.beginPath();
      ctx.arc(0, 0, R * 0.02, 0, Math.PI * 2);
      ctx.fillStyle = themeBg();
      ctx.fill();

      ctx.restore();

      ctx.save();
      ctx.translate(cx, cy);
      var spectrum = ctx.createLinearGradient(-R * 1.5, -R * 1.5, R * 1.5, R * 1.5);
      spectrum.addColorStop(0, '#17b78e');
      spectrum.addColorStop(0.5, '#3f9ef5');
      spectrum.addColorStop(1, '#b48cf5');
      ctx.strokeStyle = spectrum;
      ctx.lineCap = 'round';
      ctx.lineWidth = Math.max(2.2, R * 0.026);
      for (var b = 0; b < BAR_COUNT; b++) {
        var angle = (b / BAR_COUNT) * Math.PI * 2 - Math.PI / 2;
        var inner = R * 1.1;
        var outer = inner + R * (0.045 + bars[b] * 0.34);
        ctx.globalAlpha = 0.38 + bars[b] * 0.55;
        ctx.beginPath();
        ctx.moveTo(Math.cos(angle) * inner, Math.sin(angle) * inner);
        ctx.lineTo(Math.cos(angle) * outer, Math.sin(angle) * outer);
        ctx.stroke();
      }
      ctx.globalAlpha = 1;
      ctx.restore();
    }

    function draw() {
      if (!w || !h) return;
      ctx.clearRect(0, 0, w, h);
      drawDisc();
    }

    function frame(ts) {
      if (!running) return;
      var dt = Math.min((ts - lastTs) / 1000 || 0, 0.05);
      lastTs = ts;
      if (!paused) {
        phase += dt;
        var beat = Math.pow(Math.max(0, Math.sin(phase * 1.62)), 5);
        updateBars(0.58 + beat * 0.42);
      }
      draw();
      rafId = window.requestAnimationFrame(frame);
    }

    function start() {
      if (running || paused || reduceMotion.matches || !visible || document.hidden) return;
      running = true;
      lastTs = performance.now();
      rafId = window.requestAnimationFrame(frame);
    }

    function stop() {
      running = false;
      if (rafId) window.cancelAnimationFrame(rafId);
      rafId = 0;
    }

    function setPaused(value) {
      paused = value;
      heroArt.classList.toggle('is-paused', paused);
      turntable.setAttribute('aria-pressed', String(paused));
      turntable.setAttribute('aria-label', paused ? '点击唱片继续声浪动画' : '点击唱片暂停声浪动画');
      if (paused) {
        stop();
        draw();
      } else {
        start();
      }
    }

    function paintStatic() {
      var count = reduceMotion.matches ? 1 : 4;
      for (var n = 0; n < count; n++) {
        updateBars(0.72);
      }
      for (var m = 0; m < BAR_COUNT; m++) bars[m] = targetBars[m];
      draw();
    }

    reshape();
    paintStatic();
    heroArt.classList.add('is-ready');

    turntable.addEventListener('click', function () {
      setPaused(!paused);
    });

    if ('ResizeObserver' in window) {
      new ResizeObserver(function () {
        reshape();
        draw();
      }).observe(canvas);
    } else {
      window.addEventListener('resize', function () {
        reshape();
        draw();
      });
    }

    if ('IntersectionObserver' in window) {
      new IntersectionObserver(function (entries) {
        visible = entries[0].isIntersecting;
        if (visible) start();
        else stop();
      }, { threshold: 0.05 }).observe(canvas);
    }

    document.addEventListener('visibilitychange', function () {
      if (document.hidden) stop();
      else start();
    });

    document.addEventListener('qm:themechange', function () {
      if (!running) draw();
      else if (paused) draw();
    });

    if (typeof reduceMotion.addEventListener === 'function') {
      reduceMotion.addEventListener('change', function (event) {
        if (event.matches) {
          stop();
          paintStatic();
        } else if (!paused) {
          start();
        }
      });
    }

    if (!reduceMotion.matches) {
      window.requestAnimationFrame(function () {
        start();
      });
    }
  }

  function boot() {
    initTheme();
    initNav();
    initDrawer();
    initReveal();
    initTilt();
    initAccordion();
    initCopy();
    initVinyl();
  }

  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', boot);
  else boot();
})();
