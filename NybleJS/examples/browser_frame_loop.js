// Smoke/example for the main Nyble browser binary.
//   make browser-smoke            (from the repository root)
//
// Verifies requestAnimationFrame timestamps, DOM event listeners, invalidations,
// and the relayout/repaint counters exposed on Nyble.browser.

let callbacks = 0;
let resizeEvents = 0;
let lastTimestamp = -1;

window.addEventListener('resize', (event) => {
  resizeEvents++;
  if (typeof event.width !== 'number' || typeof event.height !== 'number') {
    throw new Error('resize event is missing dimensions');
  }
});

document.addEventListener('pointerdown', (event) => {
  if (typeof event.clientX !== 'number' || typeof event.clientY !== 'number') {
    throw new Error('pointer event is missing coordinates');
  }
});

function frame(timestamp) {
  callbacks++;
  if (typeof timestamp !== 'number' || timestamp < 0 || timestamp < lastTimestamp) {
    throw new Error('requestAnimationFrame timestamp is invalid');
  }
  lastTimestamp = timestamp;

  if (callbacks === 1) {
    // CPU-side damage hint; the native host culls the retained display list.
    invalidate(1, 1, 8, 8);
  }

  if (callbacks === 2) {
    // Replacing the document must not leave a stale native layout bound.
    document.write('<html><body id="replaced"><p>replaced</p></body></html>');
    if (document.body.id !== 'replaced') {
      throw new Error('document.write did not replace document.body');
    }
  }

  if (callbacks === 3) {
    if (Nyble.browser.repaints < 2) {
      throw new Error('expected at least two repaints');
    }
    if (Nyble.browser.relayouts < 2) {
      throw new Error('expected initial and document.write relayouts');
    }
    console.log(
      'browser frame loop ok: frames=' + Nyble.browser.frames +
      ' events=' + Nyble.browser.events +
      ' relayouts=' + Nyble.browser.relayouts +
      ' repaints=' + Nyble.browser.repaints +
      ' resizeEvents=' + resizeEvents
    );
    window.close();
    return;
  }

  requestAnimationFrame(frame);
}

requestAnimationFrame(frame);
