// Living merc portraits for the editor: the portrait blinks as in the game, a click plays one of
// the merc's A.I.M. lines with the game's mouth movement and its text, the next click turns the
// face into the death skull through the game's ten dying frames, and the next one brings it back.
//
// Pictures: the 148 x 69 portrait sheet. The game (talking head loop loc_28034) draws the 56 x 50
// face, then the eyes: state 0 the face's own, 1-3 the 46 x 23 frames at x 56, rows 0/23/46,
// pasted at face (5,5) (loc_27D64); then the mouth: 0 the face's own, 1-3 the 46 x 20 frames at
// x 102, rows 0/20/40, pasted at face (5,30) (loc_27F40). Times are milliseconds of the real clock.
// Sound, texts and the dying strip come from data\faces\<merc>.js (tools\extract-faces.mjs),
// loaded with a script element so that the page also works opened straight from disk.
window.JAFACES = (() => {
  const FACE_W = 56, FACE_H = 50, EYES = { x: 56, w: 46, h: 23, at: [5, 5] }, MOUTH = { x: 102, w: 46, h: 20, at: [5, 30] };
  const STRIP_W = 28, STRIP_H = 25, STRIP_FRAMES = 10;
  const DIE_STEP = 30;            // loc_65FB0 (the death message): a frame, then a wait of 30
  const MS_PER_CHAR = 80;         // a line without recording lasts its length times 80 ms
  const random = (n) => Math.floor(Math.random() * n);   // loc_53538: 0 .. n-1

  const loaded = new Map();
  function load(id) {
    if (!loaded.has(id)) loaded.set(id, new Promise((done) => {
      const have = () => (window.JA_FACES || {})[id];
      if (have()) { done(have()); return; }
      const s = document.createElement('script');
      s.src = `data/faces/${id}.js`;
      s.onload = () => done(have() || null);
      s.onerror = () => done(null);
      document.head.append(s);
    }));
    return loaded.get(id);
  }
  const fromB64 = (t) => Uint8Array.from(atob(t), c => c.charCodeAt(0));
  const loadImage = (url) => new Promise((done) => { const i = new Image(); i.onload = () => done(i); i.onerror = () => done(null); i.src = url; });

  let audio = null;
  function soundOf(line) {
    audio = audio || new AudioContext();
    if (!line.buffers) line.buffers = line.parts.map(b64 => {
      const pcm = fromB64(b64), buf = audio.createBuffer(1, Math.max(1, pcm.length), line.rate || 22050), ch = buf.getChannelData(0);
      for (let i = 0; i < pcm.length; i++) ch[i] = (pcm[i] - 128) / 128;   // 8-bit unsigned
      return buf;
    });
    return line.buffers;
  }

  let style = null;
  function addStyle() {
    if (style) return;
    style = document.createElement('style');
    style.textContent = `.merc-face { position: relative; cursor: pointer; }
.merc-face canvas { position: absolute; inset: 0; width: 100%; height: 100%; display: block; image-rendering: pixelated; }
.merc-face-say { position: absolute; left: 0; top: calc(100% + 6px); width: 260px; z-index: 5; background: rgba(0, 0, 0, .88); color: #e8e0c0;
  font-size: 12px; line-height: 1.35; padding: 6px 8px; border-radius: 4px; pointer-events: none; }
.merc-face-say:empty { display: none; }`;
    document.head.append(style);
  }

  let active = null;   // one living portrait at a time (the detail view)

  // host: the element that shows the still portrait (the animation is drawn over it, so it keeps
  // its size); sheet: { px, w, h, pal } of the 148 x 69 portrait; ids: merc numbers whose sound and
  // dying strip to use, the merc's own first, then the one he speaks as.
  function attach(host, sheet, ids) {
    if (active) active.stop();
    addStyle();
    const canvas = Object.assign(document.createElement('canvas'), { width: FACE_W, height: FACE_H });
    const say = Object.assign(document.createElement('div'), { className: 'merc-face-say' });
    host.classList.add('merc-face');
    host.title = 'Click: a line of the merc · again: he dies · again: back';
    host.append(canvas, say);
    const ctx = canvas.getContext('2d'), img = ctx.createImageData(FACE_W, FACE_H), pal = sheet.pal;
    const put = (sx, sy, w, h, dx, dy) => {
      for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
        const c = sheet.px[(sy + y) * sheet.w + sx + x], a = ((dy + y) * FACE_W + dx + x) * 4;
        img.data[a] = pal[c * 3]; img.data[a + 1] = pal[c * 3 + 1]; img.data[a + 2] = pal[c * 3 + 2]; img.data[a + 3] = 255;
      }
    };
    // eye: 0-12 (the blink states, loc_27E38), mouth: 0-3, dying: frame of the strip or -1
    let eye = 0, mouth = 0, dying = -1, strip = null, talking = false;
    const draw = () => {
      if (dying >= 0 && strip) { ctx.imageSmoothingEnabled = false; ctx.drawImage(strip, dying * STRIP_W, 0, STRIP_W, STRIP_H, 0, 0, FACE_W, FACE_H); return; }
      put(0, 0, FACE_W, FACE_H, 0, 0);
      const e = Math.min(eye, 3);
      if (!talking && e > 0) put(EYES.x, (e - 1) * EYES.h, EYES.w, EYES.h, ...EYES.at);
      if (mouth > 0) put(MOUTH.x, (mouth - 1) * MOUTH.h, MOUTH.w, MOUTH.h, ...MOUTH.at);
      ctx.putImageData(img, 0, 0);
    };
    draw();

    const timers = new Set();
    const later = (fn, ms) => { const t = setTimeout(() => { timers.delete(t); fn(); }, ms); timers.add(t); return t; };
    const clear = () => { for (const t of timers) clearTimeout(t); timers.clear(); };

    let mode = 'idle', sources = [], data = null;
    const ready = (async () => {
      const own = await load(ids[0]);
      const other = ids[1] != null && ids[1] !== ids[0] && (!own || !own.lines.length || !own.morf) ? await load(ids[1]) : null;
      data = { lines: own && own.lines.length ? own.lines : other ? other.lines : [], morf: (own && own.morf) || (other && other.morf) || null };
      if (data.morf) strip = await loadImage(data.morf);
    })();

    // Blinking (loc_27E38, eye mode 0): states 1-2 are a plain blink; 3-7 hold the closed eyes,
    // and 8-12 hold them longer. The long holds only start while the merc talks.
    const nextEye = (s) => {
      const r = random(2);
      switch (s) {
        case 0: return r && talking ? 3 : 1;
        case 1: return 2;
        case 2: return r && talking ? 3 : 0;
        case 7: return r ? 8 : 0;
        case 12: return 0;
        default: return s + 1;
      }
    };
    const blinkWait = () => (eye === 0 && !talking ? random(2000) + 1000 : random(300) + 100);
    const blink = () => { eye = nextEye(eye); draw(); later(blink, blinkWait()); };
    const startBlinking = () => later(blink, random(1000) + 500);
    startBlinking();

    // Talking (loc_27FB8): every 50-149 ms (the first time 25-174) a random mouth frame that may
    // follow the current one; the face's own mouth comes back at the end.
    const MOUTH_NEXT = [[1], [0, 2, 3], [1, 3], [1, 2]];
    const mouthStep = () => {
      if (!talking) return;
      let m; do m = random(4); while (!MOUTH_NEXT[mouth].includes(m));
      mouth = m; draw();
      later(mouthStep, random(100) + 50);
    };
    const stopSound = () => { for (const s of sources) { try { s.onended = null; s.stop(); } catch { /* ended */ } } sources = []; };
    const endTalking = () => { talking = false; mouth = 0; say.textContent = ''; draw(); };

    async function talk() {
      mode = 'talking';
      await ready;
      if (mode !== 'talking') return;
      if (!data.lines.length) { say.textContent = 'No recording of this merc was found.'; return; }
      const line = data.lines[random(data.lines.length)];
      const buffers = soundOf(line);
      if (audio.state === 'suspended') await audio.resume();
      if (mode !== 'talking') return;
      say.textContent = line.text;
      talking = true;
      draw();
      let at = audio.currentTime + 0.02;
      for (const buf of buffers) {
        const src = audio.createBufferSource();
        src.buffer = buf; src.connect(audio.destination); src.start(at);
        sources.push(src);
        at += buf.duration;
      }
      const last = sources[sources.length - 1];
      if (last) last.onended = () => { if (mode === 'talking') endTalking(); };
      else later(endTalking, line.text.length * MS_PER_CHAR);
      later(mouthStep, 20 + random(150) + 25);
    }

    async function die() {
      mode = 'dying';
      stopSound(); clear(); endTalking();
      await ready;
      if (mode !== 'dying') return;
      if (!strip) { say.textContent = 'No dying frames of this merc were found.'; mode = 'dead'; return; }
      let k = 0;
      const step = () => { dying = k; draw(); if (++k < STRIP_FRAMES) later(step, DIE_STEP); else mode = 'dead'; };
      step();
    }
    function revive() {
      clear(); stopSound(); endTalking();
      dying = -1; eye = 0; mode = 'idle';
      say.textContent = '';
      draw(); startBlinking();
    }

    host.onclick = () => {
      audio = audio || new AudioContext();   // made during the click, so the browser lets it play
      if (mode === 'idle') talk();
      else if (mode === 'talking') die();
      else if (mode === 'dead') revive();
    };
    const me = { stop: () => { clear(); stopSound(); talking = false; mode = 'gone'; }, state: () => ({ id: ids[0], mode, talking, eye, mouth, dying }) };
    active = me;
    return me;
  }
  return { attach, load, state: () => active && active.state() };
})();
